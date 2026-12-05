/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef POCKET_RTP_MIDI_H
#define POCKET_RTP_MIDI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { RTP_CONTROL, RTP_DATA } RtpPort;
typedef enum { RTP_IDLE, RTP_INVITE_CONTROL, RTP_INVITE_DATA, RTP_CONNECTED, RTP_FAILED } RtpState;

typedef struct {
    void (*send)(void *context, RtpPort port, const uint8_t *bytes, size_t size);
    void (*event)(void *context, uint8_t status, uint8_t data1, uint8_t data2);
    void (*release)(void *context);
    void *context;
} RtpCallbacks;

typedef struct {
    RtpCallbacks callbacks;
    RtpState state;
    uint32_t ssrc, peer, token;
    uint64_t last_send, last_receive, sync_at, sync_origin;
    int64_t clock_offset;
    uint16_t sequence;
    uint8_t attempts;
    bool have_sequence, syncing;
} RtpMidi;

/* Time is monotonic and expressed in 100 microsecond units. The caller owns
 * the UDP sockets and filters both peer addresses before handing off packets. */
void rtp_midi_start(RtpMidi *, RtpCallbacks, uint32_t ssrc, uint32_t token, uint64_t now);
void rtp_midi_poll(RtpMidi *, uint64_t now);
void rtp_midi_receive(RtpMidi *, RtpPort port, const uint8_t *, size_t, uint64_t now);
void rtp_midi_stop(RtpMidi *);

#endif
