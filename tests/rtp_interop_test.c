/* SPDX-License-Identifier: GPL-3.0-only */
#include "rtp_midi.h"
#include "smk_rtp_midi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* The two products' state machines exchange wire packets. A fake transport
 * provides deterministic loss and invalid sources without real-time sleeps. */
static RtpMidi pocket;
static SmkRtpMidi keyboard;
static uint64_t clock100;
static unsigned releases, events, sync_starts;
static uint8_t last[3], next_expected[64];
static size_t expected_size;
static bool drop;

static const SmkRtpPeer pocket_peer[]={{0x7f000001,35000},{0x7f000001,35001}};

static void pocket_send(void *context,RtpPort port,const uint8_t *packet,size_t size)
{
    (void)context;
    if (port==RTP_DATA && size==36 && packet[2]=='C' && packet[3]=='K' && !packet[8])
        sync_starts++;
    if (drop) return;
    smk_rtp_receive(&keyboard,port,pocket_peer[port],packet,size,clock100/10,clock100+250);
}

static void keyboard_send(void *context,unsigned port,SmkRtpPeer peer,const uint8_t *packet,size_t size)
{
    (void)context;
    if (!smk_rtp_same_peer(peer,pocket_peer[port])) {
        assert(port==0 && size==16 && packet[2]=='N' && packet[3]=='O');
        return;
    }
    if (expected_size) {
        assert(expected_size==size && memcmp(packet,next_expected,size)==0);
        expected_size=0;
    }
    if (!drop) rtp_midi_receive(&pocket,port,packet,size,clock100);
}

static void event(void *context,uint8_t status,uint8_t first,uint8_t second)
{
    (void)context;
    last[0]=status;
    last[1]=first;
    last[2]=second;
    events++;
}

static void release(void *context)
{
    (void)context;
    releases++;
}

int main(void)
{
    const RtpCallbacks callbacks={pocket_send,event,release,NULL};
    keyboard=(SmkRtpMidi){.send=keyboard_send,.identity=9};
    drop=true;
    rtp_midi_start(&pocket,callbacks,7,17,clock100);
    assert(pocket.state==RTP_INVITE_CONTROL && !keyboard.connected);
    drop=false;
    clock100=10000;
    rtp_midi_poll(&pocket,clock100);
    assert(pocket.state==RTP_CONNECTED && keyboard.connected);
    assert(!pocket.syncing && pocket.clock_offset==-250);

    const uint8_t other_invite[]={255,255,'I','N',0,0,0,2,0,0,0,18,0,0,0,8};
    smk_rtp_receive(&keyboard,0,(SmkRtpPeer){0x7f000001,51000},other_invite,
                    sizeof other_invite,clock100/10,clock100);
    assert(keyboard.remote_identity==7 && keyboard.connected);

    const uint8_t note_on[]={0x80,97,0x28,0x0a,0,0,0x28,0x0a,0,0,0,9,3,0x93,60,100};
    memcpy(next_expected,note_on,sizeof note_on);
    expected_size=sizeof note_on;
    smk_rtp_message(&keyboard,0x93,60,100,clock100+250);
    assert(!expected_size && events==1 && last[0]==0x93 && last[1]==60 && last[2]==100);
    rtp_midi_receive(&pocket,RTP_DATA,note_on,sizeof note_on,clock100);
    assert(events==1);
    drop=true;
    smk_rtp_message(&keyboard,0x83,60,0,clock100+250);
    drop=false;
    smk_rtp_message(&keyboard,0xe3,0,64,clock100+250);
    assert(releases==1 && events==2 && last[0]==0xe3);

    /* Multi-message packet with a zero delta and running status. */
    const uint8_t burst[]={0x80,97,0x28,0x0d,0,0,0x28,0x0a,0,0,0,9,6,0x90,61,51,0,62,52};
    rtp_midi_receive(&pocket,RTP_DATA,burst,sizeof burst,clock100);
    assert(events==4 && last[0]==0x90 && last[1]==62 && last[2]==52);
    uint8_t truncated[sizeof burst];
    memcpy(truncated,burst,sizeof burst);
    truncated[3]++;
    rtp_midi_receive(&pocket,RTP_DATA,truncated,sizeof truncated-1,clock100);
    assert(events==4);

    const unsigned initial_syncs=sync_starts;
    const uint16_t sequence=pocket.sequence;
    for (unsigned period=0;period<24;period++) {
        clock100+=2499;
        rtp_midi_poll(&pocket,clock100);
        assert(sync_starts==initial_syncs+period);
        clock100++;
        rtp_midi_poll(&pocket,clock100);
        assert(sync_starts==initial_syncs+period+1 && !pocket.syncing);
    }
    assert(events==4 && releases==1 && pocket.sequence==sequence);
    drop=true;
    clock100+=2500;
    rtp_midi_poll(&pocket,clock100);
    const unsigned waiting=sync_starts;
    assert(pocket.syncing);
    clock100+=9999;
    rtp_midi_poll(&pocket,clock100);
    assert(sync_starts==waiting);
    drop=false;
    clock100++;
    rtp_midi_poll(&pocket,clock100);
    assert(sync_starts==waiting+1 && !pocket.syncing && events==4);
    puts("Idle synchronization: four CK exchanges per second, no MIDI, bounded retry.");

    smk_rtp_stop(&keyboard);
    assert(pocket.state==RTP_FAILED && releases==2);
    rtp_midi_start(&pocket,callbacks,8,18,clock100+20);
    assert(pocket.state==RTP_CONNECTED && keyboard.connected);
    drop=true;
    clock100+=170000;
    rtp_midi_poll(&pocket,clock100);
    assert(pocket.state==RTP_FAILED && releases==3);
    drop=false;
    smk_rtp_poll(&keyboard,clock100/10+60000);
    assert(!keyboard.connected);
    puts("RTP-MIDI: two-port session, retry, CK, note delivery, duplicate/loss recovery, running status, BY and timeout passed.");
}
