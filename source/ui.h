/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef POCKET_UI_H
#define POCKET_UI_H
#include "studio.h"

enum { SCOPE_TRAILS_2D = 4, SCOPE_TRAILS = 8, TRAIL_POINTS = 32 };

typedef enum { PLAY, SOUND, STEP, DRUM, MIX, KEYS, CHORD, ARRANGE, SYS, PATTERN, BROWSER, PROJECTS, XY, BUILD_CHORDS, CUSTOM_CHORDS } Page;
typedef struct {
    Page page, back;
    int sound_focus, mix_column;
    int group, bank, row, scroll, bar, drum_bank, lane, mix_mode, preset_base, cursor;
} View;
typedef struct {
    unsigned average_us, max_us, underruns, free_kib, linear_kib, fps;
    bool ndsp, new3ds, fast_requested, core2, preview;
} Diagnostics;
enum { PROJECT_SLOTS=64 };
typedef enum { MODAL_NONE, MODAL_TEXT, MODAL_PROJECT, MODAL_DIRTY, MODAL_CHORD,
    MODAL_PRESET, MODAL_OVERWRITE, MODAL_PATCH, MODAL_DELETE, MODAL_LENGTH, MODAL_COLOR } Modal;
typedef enum { TEXT_NEW, TEXT_SAVE, TEXT_SAVE_AS, TEXT_RENAME_PROJECT, TEXT_PATTERN,
    TEXT_SECTION, TEXT_CHORD, TEXT_PRESET, TEXT_RENAME_PRESET } TextAction;
typedef struct {
    uint32_t started, project;
    RecordedNote take;
    uint8_t part, state;
    bool recording;
} MidiLiveNote;

typedef struct {
    Song *song;
    Meter meter;
    Diagnostics diag;
    View view[2];
    Page song_workspace;
    int16_t trails[SCOPE_TRAILS][TRAIL_POINTS];
    unsigned trail_head, trail_count, trail_time;
    bool swap, running, seen_running, rec, hold;
    int selected, drum, key_base, key_cursor, chord_key, velocity, gate, slot;
    int live_part, touch_origin_y;
    MidiExpression midi_expression;
    MidiLiveNote midi_notes[16][NOTES];
    uint8_t midi_owners[PARTS][NOTES];
    bool midi_sustain[16], midi_by_channel;
    bool midi_toggle, midi_edit, midi_direct;
    const char *midi_state, *midi_detail;
    char midi_endpoint[22];
    bool recording_notes;
    int recorded_pattern, recorded_step;
    uint32_t recorded_at, record_project;
    int analog_direction;
    uint32_t analog_since, analog_next;
    uint8_t live[CHORD_NOTES], preview[CHORD_NOTES];
    int live_source, preview_part, npreview, preview_frames;
    int project_id, project_pick, project_page, section_pick, chord_pick;
    bool dirty, chord_dirty, chord_copied, preset_personal;
    bool xy_hold, xy_engaged, xy_origin;
    int xy_cutoff, xy_resonance;
    int pending_action, pending_id, preset_target;
    int length_target, length_focus;
    uint16_t populated_patterns;
    int pattern_focus, launch_target, observed_pattern, arrange_first;
    int color_pattern, color_choice;
    bool touch_down, touch_blocked, handling_touch, touch_output, handling_ok, key_output;
    Modal modal, text_back;
    TextAction text_action;
    int caret, text_set;
    char entry[NAME_BYTES], name_input[NAME_BYTES];
    char projects[PROJECT_SLOTS][NAME_BYTES];
    Preset presets[2][PERSONAL];
    ChordPad chord_edit, chord_copy;
    int nlive;
    unsigned status_frames;
    const char *status;
} Ui;

typedef enum {
    INPUT_PLAY, INPUT_SWAP, INPUT_OK, INPUT_BACK, INPUT_REC, INPUT_ERASE,
    INPUT_TAB_PREV, INPUT_TAB_NEXT, INPUT_PART_PREV, INPUT_PART_NEXT,
    INPUT_LEFT, INPUT_RIGHT, INPUT_UP, INPUT_DOWN, INPUT_DEC, INPUT_INC
} Input;

void ui_init(Ui *, Song *);
void ui_tick(Ui *);
void ui_midi_event(Ui *, uint8_t status, uint8_t first, uint8_t second);
void ui_midi_release(Ui *);
bool ui_panorama_visible(const Ui *, bool lower);
void ui_draw(Ui *, int width, bool lower);
void ui_draw_eye(Ui *, int width, float disparity);
void ui_touch(Ui *, int x, int y, bool drag);
void ui_release(Ui *);
void ui_touch_up(Ui *);
void ui_reset_project_view(Ui *);
void ui_key(Ui *, Input);
void ui_analog(Ui *, int direction, uint32_t now);
void ui_release_key(Ui *, Input);
void ui_message(Ui *, const char *);
void ui_platform_song(void);
void ui_platform_edit(SongEdit edit,int pattern,int track);
void ui_platform_record(bool armed,uint32_t project);
void ui_platform_note_edits(const RecordedNote *notes,unsigned count);
void ui_platform_arp_edit(const RecordedArp *event);
void ui_recorded_arp(Ui *ui,const RecordedArp *event);
void ui_platform_mixer(void);
void ui_platform_play(bool play);
void ui_platform_queue(int pattern);
void ui_platform_note(int part,int note,int velocity);
void ui_platform_panic(void);
bool ui_platform_store(int slot, bool write);
bool ui_platform_rename_project(int slot, const char *name);
void ui_platform_project_list(char names[PROJECT_SLOTS][NAME_BYTES]);
bool ui_platform_preset(Engine engine, int slot, Preset *preset, bool write);
void ui_platform_note_from(NoteSource source,int part,int note,int velocity);
void ui_platform_xy(int part,int cutoff,int resonance);
bool ui_platform_report(void);
#ifdef __wasm__
#define PREVIEW_IMPORT(name) __attribute__((import_module("env"), import_name(#name)))
#else
#define PREVIEW_IMPORT(name)
#endif
PREVIEW_IMPORT(gfx_rect) void gfx_rect(int x,int y,int w,int h,uint32_t color);
PREVIEW_IMPORT(gfx_text) void gfx_text(int x,int y,const char *text,uint32_t color);
PREVIEW_IMPORT(gfx_fit) void gfx_fit(int x,int y,int w,const char *text,uint32_t color,bool centered);
PREVIEW_IMPORT(gfx_logo) void gfx_logo(int x,int y);
#undef PREVIEW_IMPORT

#endif
