/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui.h"
#include <string.h>

#define EXPORT __attribute__((visibility("default")))
static Song song, copy, incoming;
static Player player;
static Ui ui;
static int16_t pcm[512*2];
static bool ready;
static uint8_t storage[sizeof(Song)];

__attribute__((import_module("env"),import_name("preview_screen"))) extern void preview_screen(int);
__attribute__((import_module("env"),import_name("preview_storage"))) extern int preview_storage(int slot, int write, void *data, unsigned size);
__attribute__((import_module("env"),import_name("preview_log"))) extern int preview_log(const Diagnostics *diag);

void ui_platform_song(void) { copy=song; player_apply(&player,&copy); }
void ui_platform_edit(SongEdit edit,int pattern,int track)
{
    song_copy_edit(&copy,&song,edit,pattern,track);
    unsigned sound=0;
    if (pattern==player.pattern) {
        if (edit==EDIT_PATCH) sound=1u<<track;
        else if (edit==EDIT_EFFECTS) sound=SOUND_EFFECTS;
        else if (edit==EDIT_PATTERN) sound=SOUND_PATTERN;
    }
    if (edit==EDIT_CLOCK || sound) player_apply_edit(&player,edit==EDIT_CLOCK,sound,false);
}
void ui_platform_mixer(void)
{
    MixerState mix;
    song_read_mixer(&mix,&song);
    song_write_mixer(&copy,&mix);
    player_apply_mix(&player);
}
void ui_platform_record(bool armed,uint32_t project) { player_record(&player,armed,project); }
void ui_platform_note_edits(const RecordedNote *notes,unsigned count)
{
    for (unsigned i=0;i<count;i++) song_write_recorded_note(&copy,&notes[i]);
}
void ui_platform_arp_edit(const RecordedArp *event)
{
    arp_note_put(&copy.pattern[event->pattern].part[event->part],event->note);
}
static void sync_ui(void)
{
    ui.meter=player.meter;
    for (unsigned i=0;i<player.recorded_count;i++) ui_recorded_arp(&ui,&player.recorded[i]);
    player.recorded_count=0;
}
void ui_platform_play(bool play) { player_play(&player,play); }
void ui_platform_queue(int pattern) { player_queue_pattern(&player,pattern); }
void ui_platform_note(int p,int n,int v) { player_note(&player,p,n,v); }
void ui_platform_note_from(NoteSource source,int p,int n,int v) { player_note_from(&player,source,p,n,v); }
void ui_platform_xy(int part,int cutoff,int resonance) { player_xy(&player,part,cutoff,resonance); }
void ui_platform_panic(void) { player_panic(&player); }
static bool read_project(int slot)
{
    int n=preview_storage(slot,0,storage,sizeof storage);
    return n>0 && song_decode(&incoming,storage,n);
}

bool ui_platform_store(int slot,bool write)
{
    if (write) return preview_storage(slot,1,&song,sizeof song)>0;
    if (!read_project(slot)) return false;
    song=incoming;
    return true;
}

void ui_platform_project_list(char names[PROJECT_SLOTS][NAME_BYTES])
{
    for (int i=0;i<PROJECT_SLOTS;i++)
        if (read_project(i)) strcpy(names[i],song_title(&incoming));
}

bool ui_platform_rename_project(int slot,const char *name)
{
    if (!read_project(slot)) return false;
    strcpy(incoming.title,name);
    return preview_storage(slot,1,&incoming,sizeof incoming)>0;
}

bool ui_platform_preset(Engine engine,int slot,Preset *preset,bool write)
{
    const int key=PROJECT_SLOTS+engine*PERSONAL+slot;
    int n=preview_storage(key,write,preset,sizeof *preset);
    return write ? n>0 : n==sizeof *preset && preset_valid(preset,engine);
}

bool ui_platform_report(void) { return preview_log(&ui.diag)!=0; }

EXPORT void pocket_init(void)
{
    if (ready) return;
    ready=true;
    song_init(&song);
    ui_init(&ui,&song);
    ui.diag.preview=true;
    for (int engine=0;engine<=DRUM_X;engine++) for (int i=0;i<PERSONAL;i++)
        if (!ui_platform_preset(engine,i,&ui.presets[engine][i],false))
            memset(&ui.presets[engine][i],0,sizeof(Preset));
    copy=song;
    player_init(&player,&copy);
}

EXPORT void pocket_draw(unsigned fps)
{
    sync_ui();
    ui.diag.fps=fps;
    ui_tick(&ui);
    preview_screen(0);
    ui_draw(&ui,400,false);
    preview_screen(1);
    ui_draw(&ui,320,true);
}

EXPORT uintptr_t pocket_render(void)
{
    player_render(&player,pcm,512);
    return (uintptr_t)pcm;
}

EXPORT void pocket_timing(unsigned elapsed)
{
    Diagnostics *d=&ui.diag;
    d->average_us = (d->average_us*15+elapsed)/16;
    if (elapsed>d->max_us) d->max_us=elapsed;
}

EXPORT void pocket_touch(int x,int y,int drag) { sync_ui(); ui_touch(&ui,x,y,drag!=0); }
EXPORT void pocket_release(void) { sync_ui(); ui_touch_up(&ui); }
EXPORT void pocket_button(int code,int down)
{
    if (code<INPUT_PLAY || code>INPUT_INC) return;
    sync_ui();
    if (down) ui_key(&ui,(Input)code);
    else ui_release_key(&ui,(Input)code);
}

EXPORT void pocket_analog(int direction,uint32_t now) { ui_analog(&ui,direction,now); }
