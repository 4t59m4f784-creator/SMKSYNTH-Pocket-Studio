/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef POCKET_STUDIO_H
#define POCKET_STUDIO_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "scope.h"

enum {
    PARTS = 4, PATTERNS = 16, STEPS = 128, NOTES = 128, BASE_NOTE = 0,
    NOTE_TICKS = 16, MAX_DURATION = STEPS * NOTE_TICKS,
    ARP_TICKS = 96, ARP_CAPACITY = 1024, RECORD_QUEUE = 128,
    PATCH = 80, LANES = 8, FX_PARAMS = 11, QUANTUM = 16, SAMPLE_RATE = 44100,
    FACTORIES = 99, FAVORITES = 8, KITS = 5,
    SONG_ROWS = 64, CHORD_PADS = 16, PATTERN_COLORS = 8, CHORD_NOTES = 8, NAME_BYTES = 32, PERSONAL = 16
};
typedef enum { ANALOG, DRUM_X } Engine;
typedef enum { LEVEL, PAN, MUTE, SOLO, CHORUS, DELAY, REVERB } MixField;
typedef struct {
    uint16_t tick, duration;
    uint8_t pitch, velocity;
} ArpNote;
typedef struct {
    uint8_t patch[PATCH];
    uint8_t engine, preset, mix[7];
    uint8_t notes[STEPS][NOTES]; /* Zero is empty, [1..127] is velocity. */
    uint8_t gates[STEPS];       /* Shared by notes at one step, in 1/16-step units. */
    uint8_t hits[STEPS][LANES];
    char personal[NAME_BYTES];
    uint16_t duration[STEPS][NOTES]; /* Zero uses the legacy step gate. */
    uint16_t arp_count;
    ArpNote arp[ARP_CAPACITY];
} Part;
typedef struct {
    uint8_t length;
    uint8_t fx[FX_PARAMS];
    Part part[PARTS];
} Pattern;
typedef struct {
    char name[NAME_BYTES];
    uint8_t pattern, repeats, mute, bpm;
    int8_t transpose;
} Section;
typedef struct {
    char name[NAME_BYTES];
    uint8_t count, note[CHORD_NOTES], velocity[CHORD_NOTES];
} ChordPad;
typedef struct {
    char name[NAME_BYTES];
    uint8_t patch[PATCH], kit;
} Preset;
typedef struct {
    char name[24];
    uint8_t bpm, master, selected, swing;
    Pattern pattern[PATTERNS];
    char title[NAME_BYTES], pattern_name[PATTERNS][NAME_BYTES];
    uint8_t sections, loop, song_mode;
    Section section[SONG_ROWS];
    ChordPad chord[CHORD_PADS];
    uint8_t pattern_color[PATTERNS], next_color;
} Song;
typedef struct {
    uint8_t master;
    uint8_t track[PATTERNS][PARTS][REVERB+1];
} MixerState;

typedef enum { EDIT_PATCH, EDIT_EFFECTS, EDIT_CLOCK, EDIT_ARRANGEMENT, EDIT_PATTERN } SongEdit;
enum { SOUND_TRACKS=(1u<<PARTS)-1, SOUND_EFFECTS=1u<<PARTS, SOUND_PATTERN=1u<<(PARTS+1) };

typedef struct {
    uint8_t pattern, part, step, pitch, velocity;
    bool drum;
    uint16_t duration;
    uint8_t gate, arp_velocity;
    bool edit_arp_cell;
} RecordedNote;
typedef struct {
    ArpNote note;
    uint32_t project;
    uint8_t pattern, part;
} RecordedArp;
typedef struct {
    uint8_t part, note, velocity;
    unsigned frames;
} DspArpEvent;

typedef struct {
    const char *name;
    const char *const *choices;
    int max;
} Parameter;
typedef struct {
    uint8_t voices[PARTS], peaks[PARTS];
    ScopeTrace scope;
    int step, active, queued, section, repeat;
    int record_pattern, record_step;
    uint32_t record_ticks;
    bool playing;
    unsigned chunks, clips, song_elapsed_ms;
} Meter;
typedef struct { int16_t bend[PARTS]; uint8_t mod[PARTS]; } MidiExpression;
typedef enum { NOTE_KEYS, NOTE_CHORD, NOTE_PREVIEW, NOTE_MIDI, NOTE_SOURCES } NoteSource;
typedef struct {
    int pattern, step, section, repeat, bpm, transpose, mute, queued_pattern;
    bool playing, started, arranging;
    unsigned phase;
    uint64_t song_frames;
    uint32_t fraction, elapsed_steps;
    uint32_t release_tick[PARTS][NOTES], next_release[PARTS];
    uint8_t held[PARTS][NOTES], live[PARTS][NOTES], held_tracks, engines[PARTS];
    int xy_part, xy_cutoff, xy_resonance;
    uint32_t arp_release[PARTS][NOTES], next_arp_release[PARTS];
    uint8_t arp_tracks, performance_keys[PARTS];
    uint32_t last_arp_tick, record_project;
    bool recording;
    RecordedArp capture[PARTS], recorded[RECORD_QUEUE];
    uint32_t capture_tick[PARTS];
    unsigned recorded_count;
    const Song *song;
    Meter meter;
    ScopeState scope;
} Player;

extern const char *const kit_names[KITS];
extern const char *const lane_names[LANES];
void dsp_init(void);
void dsp_patch(Part *part, Engine engine, int index);
const char *dsp_preset_name(Engine engine, int index);
void dsp_name(const Part *part, char name[11]);
Parameter dsp_param(int engine, int group, int bank, int row, int lane);
int dsp_value(const Part *part, const Pattern *pattern, int group, int bank, int row, int lane);
void dsp_set(Part *part, Pattern *pattern, int group, int bank, int row, int lane, int value);
int dsp_groups(int engine, int group);
void dsp_apply(const Pattern *pattern, int master);
void dsp_apply_part(const Part *part,int track);
void dsp_apply_effects(const Pattern *pattern);
void dsp_apply_mix(const Pattern *pattern, int master, unsigned section_mute);
void dsp_performance(int mute, int part, int cutoff, int resonance);
void dsp_note(int part, int note, int velocity);
void dsp_midi_expression(const MidiExpression *expression);
void dsp_panic(void);
bool dsp_arp_enabled(const Part *part);
void dsp_arp_playback(int part,int note,int velocity);
bool dsp_arp_event(DspArpEvent *event);
void dsp_render(int32_t *out, Meter *meter, unsigned quarter, unsigned phase, bool running, bool start);

void song_copy_edit(Song *to,const Song *from,SongEdit edit,int pattern,int track);
void song_write_recorded_note(Song *song,const RecordedNote *note);
unsigned arp_note_at(const Part *part,unsigned tick);
bool arp_note_put(Part *part,ArpNote note);
int arp_cell_velocity(const Part *part,int step,int pitch);
void arp_cell_set(Part *part,int step,int pitch,int velocity);
void song_assign_color(Song *song,int pattern);
bool pattern_has_events(const Pattern *pattern, int first, int end);
bool pattern_resize(Pattern *pattern, int length, bool repeat);
unsigned song_duration_ms(const Song *song, unsigned *steps);
void song_read_mixer(MixerState *mix, const Song *song);
void song_write_mixer(Song *song, const MixerState *mix);
void song_init(Song *song);
void song_new(Song *song, const char *title);
const char *song_title(const Song *song);
bool song_decode(Song *song, const void *data, size_t len);
bool preset_valid(const Preset *preset, Engine engine);
bool preset_load(Preset *preset, Engine engine, const char *path);
bool preset_save(const Preset *preset, Engine engine, const char *path);
bool song_valid(const Song *song);
bool song_save(const Song *song, const char *path);
bool song_title_at(const char *path,char name[NAME_BYTES]);
bool song_load(Song *song, const char *path);
void player_init(Player *player, const Song *song);
void player_apply(Player *player, const Song *song);
void player_apply_mix(Player *player);
void player_apply_edit(Player *player,bool clock,unsigned sound,bool mixer);
void player_play(Player *player, bool playing);
void player_queue_pattern(Player *player,int pattern);
void player_note(Player *player, int part, int note, int velocity);
void player_note_from(Player *player, NoteSource source, int part, int note, int velocity);
void player_xy(Player *player, int part, int cutoff, int resonance);
void player_panic(Player *player);
void player_record(Player *player,bool armed,uint32_t project);
void player_render(Player *player, int16_t *pcm, unsigned frames);

static inline int bound(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}
#endif
