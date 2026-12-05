/* SPDX-License-Identifier: GPL-3.0-only */
#include "rtp_midi.h"
#include <string.h>

/* In R3, keep UDP traffic flowing between notes to test latency after idle.
 * CK exchanges do not emit MIDI or touch the sequencer clock. */
enum { RETRY = 10000, SYNC_INTERVAL = 2500, SYNC_RETRY = 10000, SESSION_TIMEOUT = 160000 };
enum { INVITE = 0x494e, ACCEPT = 0x4f4b, REJECT = 0x4e4f,
       GOODBYE = 0x4259, SYNC = 0x434b, FEEDBACK = 0x5253 };

static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)read16(p) << 16 | read16(p + 2);
}

static uint64_t read64(const uint8_t *p)
{
    return (uint64_t)read32(p) << 32 | read32(p + 4);
}

static void write32(uint8_t *p, uint32_t value)
{
    p[0] = value >> 24;
    p[1] = value >> 16;
    p[2] = value >> 8;
    p[3] = value;
}

static void write64(uint8_t *p, uint64_t value)
{
    write32(p, value >> 32);
    write32(p + 4, value);
}

static void session_command(RtpMidi *midi, RtpPort port, uint16_t command)
{
    static const char name[] = "SMKSYNTH Pocket Studio";
    uint8_t packet[16 + sizeof name];
    write32(packet, UINT32_C(0xffff0000) | command);
    write32(packet + 4, 2);
    write32(packet + 8, midi->token);
    write32(packet + 12, midi->ssrc);
    memcpy(packet + 16, name, sizeof name);
    midi->callbacks.send(midi->callbacks.context, port, packet,
                         command == INVITE ? sizeof packet : 16);
}

static void invite(RtpMidi *midi, uint64_t now)
{
    midi->last_send = now;
    midi->attempts++;
    session_command(midi, midi->state == RTP_INVITE_CONTROL ? RTP_CONTROL : RTP_DATA, INVITE);
}

static void synchronize(RtpMidi *midi, uint8_t count, uint64_t first, uint64_t second, uint64_t third)
{
    uint8_t packet[36] = {0};
    write32(packet, UINT32_C(0xffff0000) | SYNC);
    write32(packet + 4, midi->ssrc);
    packet[8] = count;
    write64(packet + 12, first);
    write64(packet + 20, second);
    write64(packet + 28, third);
    midi->callbacks.send(midi->callbacks.context, RTP_DATA, packet, sizeof packet);
}

static void begin_sync(RtpMidi *midi, uint64_t now)
{
    midi->sync_at = midi->sync_origin = now;
    midi->syncing = true;
    synchronize(midi, 0, now, 0, 0);
}

static void finish(RtpMidi *midi, RtpState state)
{
    if (midi->state == RTP_CONNECTED)
        midi->callbacks.release(midi->callbacks.context);
    midi->state = state;
}

void rtp_midi_start(RtpMidi *midi, RtpCallbacks callbacks, uint32_t ssrc, uint32_t token, uint64_t now)
{
    *midi = (RtpMidi){.callbacks = callbacks, .state = RTP_INVITE_CONTROL,
                      .ssrc = ssrc, .token = token};
    invite(midi, now);
}

void rtp_midi_stop(RtpMidi *midi)
{
    if (midi->state == RTP_CONNECTED || midi->state == RTP_INVITE_DATA)
        session_command(midi, RTP_CONTROL, GOODBYE);
    finish(midi, RTP_IDLE);
}

void rtp_midi_poll(RtpMidi *midi, uint64_t now)
{
    if (midi->state == RTP_INVITE_CONTROL || midi->state == RTP_INVITE_DATA) {
        if (now - midi->last_send < RETRY) return;
        if (midi->attempts < 12) invite(midi, now);
        else finish(midi, RTP_FAILED);
    } else if (midi->state == RTP_CONNECTED) {
        if (now - midi->last_receive >= SESSION_TIMEOUT) finish(midi, RTP_FAILED);
        else if (now - midi->sync_at >= (midi->syncing ? SYNC_RETRY : SYNC_INTERVAL))
            begin_sync(midi, now);
    }
}

static void receive_session(RtpMidi *midi, RtpPort port, const uint8_t *packet, size_t size, uint64_t now)
{
    const uint16_t command = read16(packet + 2);
    if (command == SYNC) {
        if (port != RTP_DATA || size != 36 || midi->state != RTP_CONNECTED ||
            read32(packet + 4) != midi->peer) return;
        const uint64_t first = read64(packet + 12);
        const uint64_t second = read64(packet + 20);
        if (packet[8] == 0) {
            midi->last_receive = now;
            synchronize(midi, 1, first, now, 0);
        } else if (packet[8] == 1 && midi->syncing && first == midi->sync_origin) {
            midi->last_receive = now;
            midi->syncing = false;
            midi->clock_offset = (int64_t)((first + (now - first) / 2) - second);
            synchronize(midi, 2, first, second, now);
        }
        return;
    }
    if (size < 16 || read32(packet + 4) != 2 || read32(packet + 8) != midi->token) return;
    const uint32_t peer = read32(packet + 12);
    if (command == GOODBYE && midi->state == RTP_CONNECTED && peer == midi->peer) {
        finish(midi, RTP_FAILED);
        return;
    }
    const bool control = midi->state == RTP_INVITE_CONTROL && port == RTP_CONTROL;
    const bool data = midi->state == RTP_INVITE_DATA && port == RTP_DATA;
    if ((!control && !data) || (data && peer != midi->peer)) return;
    if (command == REJECT) finish(midi, RTP_FAILED);
    if (command != ACCEPT) return;
    if (control) {
        midi->peer = peer;
        midi->state = RTP_INVITE_DATA;
        midi->attempts = 0;
        invite(midi, now);
    } else {
        midi->state = RTP_CONNECTED;
        midi->last_receive = now;
        begin_sync(midi, now);
    }
}

static bool read_delta(const uint8_t **cursor, const uint8_t *end)
{
    for (int i = 0; i < 4 && *cursor < end; i++) {
        if (!(*(*cursor)++ & 128)) return true;
    }
    return false;
}

static bool midi_commands(RtpMidi *midi, const uint8_t *cursor, const uint8_t *end,
                          bool has_delta, bool deliver)
{
    uint8_t running = 0;
    while (cursor < end) {
        if (has_delta && !read_delta(&cursor, end)) return false;
        if (cursor == end) return false;
        uint8_t status = *cursor;
        if (status & 128) {
            cursor++;
            if (status >= 0xf8) { has_delta = true; continue; }
            if (status == 0xf0 || status == 0xf7) {
                while (cursor < end && *cursor < 0x80) cursor++;
                if (cursor == end || (*cursor != 0xf7 && *cursor != 0xf0)) return false;
                cursor++;
                running = 0;
                has_delta = true;
                continue;
            }
            running = status < 0xf0 ? status : 0;
        } else {
            status = running;
        }
        if (!status || status == 0xf4 || status == 0xf5) return false;
        const unsigned count = (status == 0xf6) ? 0 :
            ((status >= 0xc0 && status < 0xe0) || status == 0xf1 || status == 0xf3) ? 1 : 2;
        if ((size_t)(end - cursor) < count) return false;
        uint8_t first = count ? *cursor++ : 0;
        uint8_t second = count == 2 ? *cursor++ : 0;
        if ((first | second) & 128) return false;
        if (deliver && status < 0xf0)
            midi->callbacks.event(midi->callbacks.context, status, first, second);
        has_delta = true;
    }
    return true;
}

static void receive_data(RtpMidi *midi, const uint8_t *packet, size_t size, uint64_t now)
{
    if (midi->state != RTP_CONNECTED || size < 13 || (packet[0] & 0xc0) != 0x80 ||
        (packet[1] & 127) != 97 || read32(packet + 8) != midi->peer) return;
    size_t header = 12 + (packet[0] & 15) * 4u;
    if (header >= size) return;
    if (packet[0] & 0x10) {
        if (size - header < 4) return;
        header += 4 + read16(packet + header + 2) * 4u;
    }
    if (packet[0] & 0x20) {
        const size_t padding = packet[size - 1];
        if (!padding || padding >= size) return;
        size -= padding;
    }
    if (header >= size) return;
    const uint8_t flags = packet[header++];
    size_t length = flags & 15;
    if (flags & 0x80) {
        if (header >= size) return;
        length = (length << 8) | packet[header++];
    }
    if (length > size - header) return;
    const uint16_t sequence = read16(packet + 2);
    const uint16_t distance = sequence - midi->sequence;
    if (midi->have_sequence && (!distance || distance >= 0x8000)) return;
    const uint8_t *commands = packet + header;
    if (!midi_commands(midi, commands, commands + length, flags & 0x20, false)) return;
    if (midi->have_sequence && distance > 1)
        midi->callbacks.release(midi->callbacks.context);
    midi->have_sequence = true;
    midi->sequence = sequence;
    midi->last_receive = now;
    midi_commands(midi, commands, commands + length, flags & 0x20, true);
    uint8_t feedback[12] = {0};
    write32(feedback, UINT32_C(0xffff0000) | FEEDBACK);
    write32(feedback + 4, midi->ssrc);
    feedback[8] = sequence >> 8;
    feedback[9] = sequence;
    midi->callbacks.send(midi->callbacks.context, RTP_CONTROL, feedback, sizeof feedback);
}

void rtp_midi_receive(RtpMidi *midi, RtpPort port, const uint8_t *packet, size_t size, uint64_t now)
{
    if (size < 4) return;
    if (read16(packet) == 0xffff) receive_session(midi, port, packet, size, now);
    else if (port == RTP_DATA) receive_data(midi, packet, size, now);
}
