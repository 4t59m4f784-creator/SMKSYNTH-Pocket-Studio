/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SMK_RTP_MIDI_H
#define SMK_RTP_MIDI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t address;
    uint16_t port;
} SmkRtpPeer;

typedef void (*SmkRtpSend)(void *context, unsigned socket, SmkRtpPeer peer,
                           const uint8_t *packet, size_t size);

typedef struct {
    SmkRtpSend send;
    void *context;
    SmkRtpPeer control, data;
    uint32_t identity, remote_identity, token;
    uint32_t last_control_ms, last_heard_ms;
    uint16_t sequence;
    bool invited, connected;
} SmkRtpMidi;

static inline uint32_t smk_rtp_read32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0]<<24 | (uint32_t)bytes[1]<<16 |
           (uint32_t)bytes[2]<<8 | bytes[3];
}

static inline void smk_rtp_write32(uint8_t *bytes,uint32_t value)
{
    bytes[0]=value>>24;
    bytes[1]=value>>16;
    bytes[2]=value>>8;
    bytes[3]=value;
}

static inline bool smk_rtp_same_peer(SmkRtpPeer a,SmkRtpPeer b)
{
    return a.address==b.address && a.port==b.port;
}

static inline void smk_rtp_reset(SmkRtpMidi *session)
{
    session->invited=false;
    session->connected=false;
}

static inline void smk_rtp_poll(SmkRtpMidi *session,uint32_t milliseconds)
{
    if (session->connected && milliseconds-session->last_heard_ms>=60000u)
        smk_rtp_reset(session);
    else if (session->invited && !session->connected &&
             milliseconds-session->last_control_ms>=12000u)
        smk_rtp_reset(session);
}

static inline void smk_rtp_reply(SmkRtpMidi *session,unsigned socket,SmkRtpPeer peer,
                                 uint32_t token,uint8_t first,uint8_t second)
{
    const char name[]="SMKSYNTH SMK-37 Pro";
    uint8_t packet[16+sizeof name]={255,255,first,second};
    smk_rtp_write32(packet+4,2);
    smk_rtp_write32(packet+8,token);
    smk_rtp_write32(packet+12,session->identity);
    for (unsigned i=0;i<sizeof name;i++) packet[16+i]=name[i];
    session->send(session->context,socket,peer,packet,first=='O' ? sizeof packet : 16);
}

static inline void smk_rtp_receive(SmkRtpMidi *session,unsigned socket,SmkRtpPeer peer,
                                   const uint8_t *packet,size_t size,uint32_t milliseconds,
                                   uint64_t ticks)
{
    if (socket>1 || size<4 || packet[0]!=255 || packet[1]!=255) return;
    smk_rtp_poll(session,milliseconds);
    if (packet[2]=='C' && packet[3]=='K') {
        if (size!=36 || !socket || !session->connected ||
            !smk_rtp_same_peer(peer,session->data) ||
            smk_rtp_read32(packet+4)!=session->remote_identity) return;
        if (packet[8]==2) {
            session->last_heard_ms=milliseconds;
        } else if (packet[8]==0) {
            uint8_t response[36];
            for (unsigned i=0;i<sizeof response;i++) response[i]=packet[i];
            response[8]=1;
            smk_rtp_write32(response+4,session->identity);
            smk_rtp_write32(response+20,(uint32_t)(ticks>>32));
            smk_rtp_write32(response+24,(uint32_t)ticks);
            session->last_heard_ms=milliseconds;
            session->send(session->context,socket,peer,response,sizeof response);
        }
        return;
    }
    if (packet[2]=='R' && packet[3]=='S') {
        if (!socket && size>=10 && session->connected &&
            smk_rtp_same_peer(peer,session->control) &&
            smk_rtp_read32(packet+4)==session->remote_identity)
            session->last_heard_ms=milliseconds;
        return;
    }
    if (size<16 || smk_rtp_read32(packet+4)!=2) return;
    const uint32_t token=smk_rtp_read32(packet+8);
    const uint32_t remote=smk_rtp_read32(packet+12);
    const bool same_session=session->invited && peer.address==session->control.address &&
                            token==session->token && remote==session->remote_identity;
    if (packet[2]=='B' && packet[3]=='Y') {
        if (same_session && smk_rtp_same_peer(peer,socket ? session->data : session->control))
            smk_rtp_reset(session);
        return;
    }
    if (packet[2]!='I' || packet[3]!='N') return;
    if (socket==0) {
        if (session->invited && (!same_session || !smk_rtp_same_peer(peer,session->control))) {
            smk_rtp_reply(session,socket,peer,token,'N','O');
            return;
        }
        session->control=peer;
        session->remote_identity=remote;
        session->token=token;
        session->last_control_ms=milliseconds;
        session->invited=true;
    } else {
        if (!same_session || (session->connected && !smk_rtp_same_peer(peer,session->data))) {
            smk_rtp_reply(session,socket,peer,token,'N','O');
            return;
        }
        session->data=peer;
        if (!session->connected) session->sequence=(uint16_t)ticks;
        session->last_heard_ms=milliseconds;
        session->connected=true;
    }
    smk_rtp_reply(session,socket,peer,token,'O','K');
}

static inline void smk_rtp_message(SmkRtpMidi *session,uint8_t status,uint8_t first,uint8_t second,
                                   uint64_t ticks)
{
    if (!session->connected || status<0x80 || status>=0xf0) return;
    const uint8_t count=status>=0xc0 && status<0xe0 ? 2 : 3;
    const uint16_t seq=session->sequence++;
    uint8_t packet[16]={0x80,97,seq>>8,seq};
    smk_rtp_write32(packet+4,(uint32_t)ticks);
    smk_rtp_write32(packet+8,session->identity);
    packet[12]=count;
    packet[13]=status;
    packet[14]=first&127;
    packet[15]=second&127;
    session->send(session->context,1,session->data,packet,13+count);
}

static inline void smk_rtp_stop(SmkRtpMidi *session)
{
    if (session->invited)
        smk_rtp_reply(session,0,session->control,session->token,'B','Y');
    smk_rtp_reset(session);
}

#endif
