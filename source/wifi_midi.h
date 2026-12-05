/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef POCKET_WIFI_MIDI_H
#define POCKET_WIFI_MIDI_H
#include "rtp_midi.h"

bool wifi_midi_endpoint(const char *text);
bool wifi_midi_start(const char *text, RtpCallbacks callbacks);
void wifi_midi_stop(void);
bool wifi_midi_open(void);
const char *wifi_midi_detail(void);
const char *wifi_midi_poll(void);

#endif
