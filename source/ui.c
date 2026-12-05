/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    BG = 0x080b12, CARD = 0x0e121c, WELL = 0x101827, LINE = 0x253043,
    MUTED = 0x9babc1, INK = 0xe2e8f0, RED = 0xff2c20, BLUE = 0x60b0ff,
    SOUND_KEYS_Y = 176, MIX_MASTER = 4, TAB_COUNT = SYS + 1
};
static const uint32_t colors[PARTS] = {BLUE, 0xff9628, 0x6edc96, 0xff6096};
static const char *const tabs[] = {"PLAY","SOUND","STEP","DRUM","MIX","KEYS","CHORD","SONG","SYS"};
static const char *const groups[] = {"OSC","FILTER","ENV","LFO","MOD","FX"};
static const char *const subgroups[6][4] = {
    {"OSCILLATOR 1","OSCILLATOR 2","OSC MODULATION","SUPER / SUB"},
    {"FILTER","FILTER MOD"}, {"AMP ENVELOPE","FILTER ENVELOPE"},
    {"LFO","DESTINATIONS","ROUTING"}, {"VOICING","EXPRESSION","ARPEGGIATOR"},
    {"CHORUS","DELAY","REVERB"}
};
static const char *const pitch_names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};

typedef enum { DRAW, PRESS, DRAG } Pass;
typedef struct {
    Ui *ui;
    View *view;
    int w, x, y;
    uint32_t color;
    Pass pass;
    bool consumed, touch;
    float disparity;
} Panel;

static Pattern *current(Ui *ui) { return &ui->song->pattern[ui->song->selected]; }
static Part *part(Ui *ui) { return &current(ui)->part[ui->selected]; }
static View *bottom(Ui *ui) { return &ui->view[ui->swap ? 0 : 1]; }
static bool home(const Ui *ui) { return ui->view[0].page == PLAY && ui->view[1].page == PLAY; }

static void chord_change_page(Ui *ui,Page page);
static void project_list(Ui *ui);
static void section_focus(Ui *ui,int index);

static bool launcher_page(Page page)
{
    return page==PATTERN || page==ARRANGE || page==PROJECTS;
}

static void environment_page(Ui *ui,Page page)
{
    if (page==PATTERN || page==ARRANGE) ui->song_workspace=page;
    ui->view[0].page=ui->view[1].page=page;
}

static void refresh_pattern_content(Ui *ui,int index)
{
    const Pattern *pattern=&ui->song->pattern[index];
    if (pattern_has_events(pattern,0,pattern->length)) ui->populated_patterns|=1u<<index;
    else ui->populated_patterns&=~(1u<<index);
}

void ui_reset_project_view(Ui *ui)
{
    ui->song->song_mode=0;
    ui->song_workspace=PATTERN;
    ui->pattern_focus=ui->song->selected;
    ui->launch_target=ui->observed_pattern=-1;
    ui->section_pick=ui->arrange_first=0;
    for (int i=0;i<PATTERNS;i++) refresh_pattern_content(ui,i);
    environment_page(ui,PLAY);
}

static void open_page(Panel *p,Page page)
{
    if (p->view->page==BUILD_CHORDS && p->ui->chord_dirty && page!=BUILD_CHORDS) {
        chord_change_page(p->ui,page);
        return;
    }
    if (page==ARRANGE) {
        Ui *ui=p->ui;
        page=ui->song_workspace;
        if (ui->running) {
            const bool song_playing=ui->seen_running && ui->meter.playing ?
                ui->meter.section>=0 : ui->song->song_mode;
            page=song_playing ? ARRANGE : PATTERN;
            if (page==ARRANGE && ui->seen_running && ui->meter.playing)
                section_focus(ui,ui->meter.section);
        }
    }
    if (launcher_page(page)) { environment_page(p->ui,page); return; }
    if (p->view->page==PLAY || launcher_page(p->view->page) || page==PLAY)
        p->ui->view[p->ui->swap ? 1 : 0].page=PLAY;
    p->view->page=page;
}

static int event_step(Ui *ui) { return ui->meter.active == ui->song->selected ? ui->meter.step : -1; }

static void rect(Panel *p,int x,int y,int w,int h,uint32_t color)
{
    if (p->pass == DRAW && w > 0 && h > 0) gfx_rect(x,y,w,h,color);
}

static void text(Panel *p,int x,int y,const char *s,uint32_t color)
{
    if (p->pass == DRAW) gfx_text(x,y,s,color);
}

static void fit(Panel *p,int x,int y,int w,const char *s,uint32_t color,bool centered)
{
    if (p->pass == DRAW && w>0) gfx_fit(x,y,w,s,color,centered);
}

static void frame(Panel *p,int x,int y,int w,int h,uint32_t fill,uint32_t edge)
{
    rect(p,x,y,w,h,edge);
    rect(p,x+1,y+1,w-2,h-2,fill);
}

static bool hit(Panel *p,int x,int y,int w,int h,bool drag)
{
    if (p->pass == DRAW || p->consumed || (p->pass == DRAG && !drag)) return false;
    if (p->x < x || p->y < y || p->x >= x+w || p->y >= y+h) return false;
    p->consumed = true;
    return true;
}

static bool button(Panel *p,int x,int y,int w,int h,const char *s,bool on)
{
    frame(p,x,y,w,h,on ? WELL : CARD,on ? p->color : LINE);
    fit(p,x+3,y+(h-12)/2,w-6,s,on ? INK : MUTED,true);
    return hit(p,x,y,w,h,false);
}

static void label_num(Panel *p,int x,int y,const char *label,int n,uint32_t color)
{
    char s[44];
    snprintf(s,sizeof s,"%s%d",label,n);
    text(p,x,y,s,color);
}

static void led(Panel *p,int x,int y,bool on)
{
    rect(p,x+1,y,5,7,on ? 0x412025 : 0x221924);
    rect(p,x,y+1,7,5,on ? 0x412025 : 0x221924);
    rect(p,x+1,y+1,5,5,on ? 0xff562e : 0x30212b);
    rect(p,x+2,y+2,3,3,on ? 0xffc378 : 0x30212b);
}

static void note_name(char *name,int note)
{
    const char *pitch = pitch_names[(unsigned)note % 12u];
    *name++ = pitch[0];
    if (pitch[1]) *name++ = pitch[1];
    int octave=note/12-1;
    if (octave<0) { *name++='-'; octave=-octave; }
    *name++=(char)('0'+octave);
    *name = 0;
}

void ui_message(Ui *ui,const char *message)
{
    ui->status = message;
    ui->status_frames = 150;
}

void ui_init(Ui *ui,Song *song)
{
    memset(ui,0,sizeof *ui);
    ui->midi_by_channel=true;
    ui->song = song;
    ui_reset_project_view(ui);
    ui->view[0].scroll = ui->view[1].scroll = 43;
    ui->key_base = 48;
    ui->project_id=ui->slot=-1;
    ui->meter.section=-1;
    ui->chord_key = 9;
    ui->velocity = 96;
    ui->gate = 13;
    ui->drum = 3;
    ui->meter.step = ui->meter.queued = -1;
}

static void edit_changed(Ui *ui,SongEdit edit,int pattern,int track)
{
    ui->dirty=true;
    ui_platform_edit(edit,pattern,track);
}

static void clock_changed(Ui *ui)
{
    edit_changed(ui,EDIT_CLOCK,0,0);
}

static void arrangement_changed(Ui *ui)
{
    edit_changed(ui,EDIT_ARRANGEMENT,0,0);
}

static void sound_changed(Ui *ui,SongEdit edit)
{
    edit_changed(ui,edit,ui->song->selected,ui->selected);
}

static void mixer_changed(Ui *ui)
{
    ui->dirty=true;
    ui_platform_mixer();
}

void ui_recorded_arp(Ui *ui,const RecordedArp *event)
{
    if (ui->record_project!=event->project) return;
    Pattern *pattern=&ui->song->pattern[event->pattern];
    Part *part=&pattern->part[event->part];
    if (part->engine!=ANALOG || event->note.tick>=pattern->length*ARP_TICKS) return;
    if (!arp_note_put(part,event->note)) {
        ui_message(ui,"ARP recording is full on this track");
        return;
    }
    song_assign_color(ui->song,event->pattern);
    ui->populated_patterns|=1u<<event->pattern;
    ui->dirty=true;
    ui_platform_arp_edit(event);
}

static void record_note_edits(Ui *ui,const RecordedNote *notes,unsigned count)
{
    if (!count) return;
    for (unsigned i=0;i<count;i++) {
        song_write_recorded_note(ui->song,&notes[i]);
        if (notes[i].velocity) {
            song_assign_color(ui->song,notes[i].pattern);
            ui->populated_patterns|=1u<<notes[i].pattern;
        }
    }
    ui->dirty=true;
    ui_platform_note_edits(notes,count);
}

static void sequence_cell_changed(Ui *ui,int track,int step,int pitch,bool drums,int arp_velocity)
{
    const Part *part=&current(ui)->part[track];
    const RecordedNote edit={
        .pattern=ui->song->selected,.part=track,.step=step,.pitch=pitch,.drum=drums,
        .velocity=drums ? part->hits[step][pitch] : part->notes[step][pitch],
        .duration=drums ? 0 : part->duration[step][pitch],
        .gate=drums ? 0 : part->gates[step],
        .edit_arp_cell=!drums,.arp_velocity=arp_velocity
    };
    if (edit.velocity) song_assign_color(ui->song,edit.pattern);
    refresh_pattern_content(ui,edit.pattern);
    ui->dirty=true;
    ui_platform_note_edits(&edit,1);
}

enum { MIDI_PRESSED = 1, MIDI_SUSTAINED };

static void finish_midi_take(Ui *ui,MidiLiveNote *note)
{
    if (!note->recording) return;
    note->recording=false;
    if (note->project!=ui->record_project) return;
    const uint32_t elapsed=ui->meter.record_ticks-note->started;
    note->take.duration=elapsed>MAX_DURATION ? MAX_DURATION : elapsed ? elapsed : 1;
    record_note_edits(ui,&note->take,1);
}

static void midi_note_off(Ui *ui,unsigned channel,unsigned pitch)
{
    MidiLiveNote *note=&ui->midi_notes[channel][pitch];
    if (!note->state) return;
    finish_midi_take(ui,note);
    note->state=0;
    if (!--ui->midi_owners[note->part][pitch])
        ui_platform_note_from(NOTE_MIDI,note->part,pitch,0);
}

void ui_midi_release(Ui *ui)
{
    ui->midi_expression=(MidiExpression){0};
    for (unsigned channel=0;channel<16;channel++) {
        for (unsigned pitch=0;pitch<NOTES;pitch++) midi_note_off(ui,channel,pitch);
        ui->midi_sustain[channel]=false;
    }
}

void ui_midi_event(Ui *ui,uint8_t status,uint8_t first,uint8_t second)
{
    if (first>=NOTES || second>=128) return;
    const unsigned channel=status & 15;
    const unsigned command=status & 0xf0;
    const int part=ui->midi_by_channel ? (int)channel : ui->selected;
    if (command==0xe0) {
        if (part<PARTS) ui->midi_expression.bend[part]=(first | (second<<7))-8192;
        return;
    }
    if (command==0xb0) {
        if (first==1 && part<PARTS) ui->midi_expression.mod[part]=second;
        if (first==64) {
            ui->midi_sustain[channel]=second>=64;
            if (second<64)
                for (unsigned n=0;n<NOTES;n++)
                    if (ui->midi_notes[channel][n].state==MIDI_SUSTAINED)
                        midi_note_off(ui,channel,n);
        } else if (first==120 || first==123) {
            for (unsigned n=0;n<NOTES;n++) midi_note_off(ui,channel,n);
            ui->midi_sustain[channel]=false;
        }
        return;
    }
    MidiLiveNote *note=&ui->midi_notes[channel][first];
    if (command==0x80 || (command==0x90 && !second)) {
        if (note->state!=MIDI_PRESSED) return;
        if (ui->midi_sustain[channel]) note->state=MIDI_SUSTAINED;
        else midi_note_off(ui,channel,first);
        return;
    }
    if (command!=0x90 || (ui->midi_by_channel && channel>=PARTS)) return;
    midi_note_off(ui,channel,first);
    note->part=part;
    note->state=MIDI_PRESSED;
    ++ui->midi_owners[part][first];
    ui_platform_note_from(NOTE_MIDI,part,first,second);

    if (!ui->rec) return;
    const bool timed=ui->running && ui->meter.playing;
    const int pattern=timed ? ui->meter.record_pattern : ui->song->selected;
    const int step=timed ? ui->meter.record_step : 0;
    const int sounding=timed ? ui->meter.active : ui->song->selected;
    const Part *track=&ui->song->pattern[pattern].part[part];
    if (step<0 || step>=ui->song->pattern[pattern].length ||
        dsp_arp_enabled(&ui->song->pattern[sounding].part[part])) return;
    const bool drum=track->engine==DRUM_X;
    if (drum && (first<60 || first>=60+LANES)) return;
    note->take=(RecordedNote){pattern,part,step,drum ? first-60 : first,
                              second,drum,drum ? 0 : ui->gate};
    note->started=ui->meter.record_ticks;
    note->project=ui->record_project;
    note->recording=timed && !drum;
    record_note_edits(ui,&note->take,1);
}

static void finish_recording(Ui *ui)
{
    for (unsigned channel=0;channel<16;channel++)
        for (unsigned pitch=0;pitch<NOTES;pitch++)
            finish_midi_take(ui,&ui->midi_notes[channel][pitch]);
    if (!ui->recording_notes) return;
    ui->recording_notes=false;
    const uint32_t elapsed=ui->meter.record_ticks-ui->recorded_at;
    const unsigned duration=elapsed>MAX_DURATION ? MAX_DURATION : elapsed ? elapsed : 1;
    Part *track=&ui->song->pattern[ui->recorded_pattern].part[ui->live_part];
    RecordedNote notes[CHORD_NOTES];
    unsigned count=0;
    for (int i=0;i<ui->nlive;i++) {
        const int pitch=ui->live[i];
        const int velocity=track->notes[ui->recorded_step][pitch];
        if (velocity) notes[count++]=(RecordedNote){ui->recorded_pattern,ui->live_part,
            ui->recorded_step,pitch,velocity,false,duration};
    }
    record_note_edits(ui,notes,count);
}

static void toggle_rec(Ui *ui)
{
    if (ui->rec) finish_recording(ui);
    ui->rec=!ui->rec;
    ui_platform_record(ui->rec,ui->record_project);
}

void ui_release(Ui *ui)
{
    if (ui->xy_engaged && !ui->xy_hold) {
        ui->xy_engaged=false;
        ui_platform_xy(-1,0,0);
    }
    ui->xy_origin=false;
    if (ui->hold) return;
    finish_recording(ui);
    for (int i = 0; i < ui->nlive; ++i)
        ui_platform_note_from(ui->live_source,ui->live_part,ui->live[i],0);
    ui->nlive = 0;
    ui->touch_output=ui->key_output=false;
}

static void release_now(Ui *ui)
{
    bool hold = ui->hold;
    ui->hold = false;
    ui_release(ui);
    ui->hold = hold;
}

static void clear_preview(Ui *ui)
{
    for (int i=0;i<ui->npreview;i++)
        ui_platform_note_from(NOTE_PREVIEW,ui->preview_part,ui->preview[i],0);
    ui->npreview=ui->preview_frames=0;
}

static void reset_xy(Ui *ui)
{
    ui->xy_engaged=ui->xy_origin=false;
    ui_platform_xy(-1,0,0);
}

static void capture_trail(Ui *ui);

void ui_tick(Ui *ui)
{
    if (ui->running && ui->meter.playing && ui->meter.section<0) {
        if (ui->meter.active!=ui->observed_pattern && ui->launch_target==ui->meter.active)
            ui->launch_target=-1;
        if (ui->meter.active!=ui->observed_pattern && ui->observed_pattern>=0) {
            ui->song->selected=ui->meter.active;
            ui_platform_edit(EDIT_CLOCK,0,0);
        }
        ui->observed_pattern=ui->meter.active;
    }
    if (home(ui)) capture_trail(ui);
    if (ui->status_frames) ui->status_frames--;
    if (ui->preview_frames && !--ui->preview_frames) clear_preview(ui);
    if (ui->meter.playing && ui->running) ui->seen_running=true;
    else if (ui->seen_running) { finish_recording(ui); ui->running=ui->seen_running=false; ui->launch_target=-1; }
}

static void stop_all(Ui *ui)
{
    release_now(ui);
    clear_preview(ui);
    reset_xy(ui);
    ui_midi_release(ui);
    ui->hold = ui->rec = ui->running = false;
    ui->launch_target=ui->observed_pattern=-1;
    ui_platform_record(false,ui->record_project);
    ui_platform_panic();
}

static bool plays_song(const Ui *ui,Page page)
{
    if (page==ARRANGE) return true;
    if (page==PLAY || page==PATTERN) return false;
    return ui->song->song_mode;
}

static void play(Ui *ui,Page page)
{
    if (!ui->running) {
        const bool song_mode=plays_song(ui,page);
        if (song_mode && !ui->song->sections) {
            ui_message(ui,"Add a section before starting SONG");
            return;
        }
        ui->song_workspace=song_mode ? ARRANGE : PATTERN;
        if (ui->song->song_mode!=song_mode) {
            ui->song->song_mode=song_mode;
            ui_platform_edit(EDIT_ARRANGEMENT,0,0);
        }
    }
    if (ui->running) {
        finish_recording(ui);
        if (ui->meter.playing && ui->meter.section<0) {
            ui->song->selected=ui->meter.active;
            ui_platform_edit(EDIT_CLOCK,0,0);
        }
    }
    ui->launch_target=ui->observed_pattern=-1;
    ui->seen_running=false;
    ui->running = !ui->running;
    ui_platform_play(ui->running);
}

static void select_part(Ui *ui,int n)
{
    if (n == ui->selected) return;
    release_now(ui);
    clear_preview(ui);
    reset_xy(ui);
    ui->selected = n;
    if (part(ui)->engine == DRUM_X) ui->drum = n;
    for (unsigned i=0;i<2;i++) ui->view[i].bank = ui->view[i].row = 0;
}

static void select_pattern(Ui *ui,int n)
{
    if (n==ui->song->selected) return;
    if (!ui->running) { release_now(ui); clear_preview(ui); reset_xy(ui); }
    ui->song->selected = n;
    for (unsigned i=0;i<2;i++) ui->view[i].bar = 0;
    ui_platform_edit(EDIT_CLOCK,0,0);
}

static void launch_pattern(Ui *ui,int index)
{
    ui->pattern_focus=index;
    if (!ui->running) { select_pattern(ui,index); return; }
    if (ui->song->song_mode || ui->meter.section>=0) return;
    const int active=ui->meter.playing ? ui->meter.active : ui->song->selected;
    ui->launch_target=(index==active || index==ui->launch_target) ? -1 : index;
    ui_platform_queue(ui->launch_target);
}

static void notes_from(Ui *ui,int p,const int *notes,const uint8_t *velocity,int count,bool record,NoteSource source)
{
    release_now(ui);
    ui->touch_output=ui->handling_touch;
    ui->key_output=ui->handling_ok;
    ui->live_part = p;
    ui->live_source=source;
    bool capture=record && ui->rec;
    const bool timed=ui->running && ui->meter.playing;
    const int pattern=timed ? ui->meter.record_pattern : ui->song->selected;
    const int step=timed ? ui->meter.record_step : 0;
    Part *track=&ui->song->pattern[pattern].part[p];
    const int sounding=timed ? ui->meter.active : ui->song->selected;
    if (step<0 || step>=ui->song->pattern[pattern].length ||
        dsp_arp_enabled(&ui->song->pattern[sounding].part[p])) capture=false;
    if (capture && timed && track->engine==ANALOG) {
        ui->recording_notes=true;
        ui->recorded_pattern=pattern;
        ui->recorded_step=step;
        ui->recorded_at=ui->meter.record_ticks;
    }
    RecordedNote edits[CHORD_NOTES];
    unsigned edits_count=0;
    for (int i=0;i<count;i++) {
        ui->live[i] = notes[i];
        int vel=velocity ? velocity[i] : ui->velocity;
        ui_platform_note_from(source,p,notes[i],vel);
        if (!capture) continue;
        if (track->engine == ANALOG && notes[i] >= BASE_NOTE && notes[i] < BASE_NOTE+NOTES) {
            edits[edits_count++]=(RecordedNote){pattern,p,step,notes[i]-BASE_NOTE,vel,false,ui->gate};
        } else if (track->engine == DRUM_X && notes[i] >= 60 && notes[i] < 60+LANES) {
            edits[edits_count++]=(RecordedNote){pattern,p,step,notes[i]-60,ui->velocity,true,0};
        }
    }
    ui->nlive = count;
    record_note_edits(ui,edits,edits_count);
}

static void note(Ui *ui,int p,const int *notes,int count,bool record)
{
    notes_from(ui,p,notes,NULL,count,record,NOTE_KEYS);
}

static void preview_notes(Ui *ui,const uint8_t *notes,const uint8_t *velocity,int count,int frames)
{
    clear_preview(ui);
    if (part(ui)->engine!=ANALOG) return;
    ui->preview_part=ui->selected;
    ui->preview_frames=frames;
    for (int i=0;i<count;i++) {
        ui->preview[i]=notes[i];
        ui_platform_note_from(NOTE_PREVIEW,ui->selected,notes[i],velocity[i]);
    }
    ui->npreview=count;
}

static const char *track_name(const Part *track,char stock[11])
{
    if (track->personal[0]) return track->personal;
    dsp_name(track,stock);
    return stock;
}

static void open_presets(Ui *ui,View *v);
static bool preset_modified(Ui *ui,const Part *track);
static void refresh_presets(Ui *ui,Engine engine);
static void text_begin(Ui *ui,TextAction action,const char *initial,Modal back);
static void request_project(Ui *ui,int action,int id);
static void project_list(Ui *ui);
static void request_preset(Ui *ui,int target);
static void chord_select(Ui *ui,int target);
static void chord_commit(Ui *ui);
static void chord_begin(Ui *ui);
static void chord_note(Ui *ui,int pitch);
static void chord_change_page(Ui *ui,Page page);
static void section_delete(Ui *ui);

static void header(Panel *p)
{
    Ui *ui = p->ui;
    rect(p,0,0,p->w,27,CARD);
    if (p->pass == DRAW) gfx_logo(8,4);
    fit(p,128,8,p->w-208,song_title(ui->song),MUTED,false);
    if (ui->dirty) text(p,p->w-76,8,"*",p->color);
    static const char *const pages[]={"PATTERNS","PRESETS","PROJECTS","XY PAD","BUILD CHORDS","CHORD PADS"};
    Page page=p->view->page;
    const char *name=page<=SYS ? tabs[page] : pages[page-PATTERN];
    fit(p,p->w-68,8,63,name,p->color,true);
    rect(p,0,26,p->w,1,LINE);
    const char *transport=ui->running ? "STOP" : plays_song(ui,page) ? "PLAY SONG" : "PLAY";
    if (button(p,7,29,47,23,transport,ui->running)) play(ui,page);
    if (button(p,57,29,35,23,"REC",ui->rec)) toggle_rec(ui);

    int bpm = ui->song->bpm;
    if (button(p,98,29,21,23,"-",false)) --bpm;
    label_num(p,124,35,"BPM ",bpm,INK);
    if (button(p,177,29,22,23,"+",false)) ++bpm;
    bpm=bound(bpm,40,240);
    if (bpm != ui->song->bpm) {
        ui->song->bpm=bpm;
        clock_changed(ui);
    }
    char label[20];
    snprintf(label,sizeof label,"P%02d%s",ui->song->selected+1,ui->meter.queued >= 0 ? " >" : "");
    if (button(p,207,29,50,23,label,p->view->page == PATTERN)) open_page(p,PATTERN);
    if (button(p,p->w-56,29,49,23,"PANIC",false)) stop_all(ui);

}

static void footer(Panel *p)
{
    const int w = (p->w-8)/TAB_COUNT;
    for (int i=0;i<TAB_COUNT;i++)
        if (button(p,4+i*w,211,w-2,25,tabs[i],p->view->page == (Page)i))
            open_page(p,(Page)i);
}

static void waveform(Panel *p,int x,int middle,int w,int height,const int16_t *samples,
                     int count,int peak,uint32_t color)
{
    int previous = middle;
    for (int i=0;i<count;i++) {
        int value=middle - samples[i]*height/peak;
        int left=x+i*w/count, right=x+(i+1)*w/count;
        if (i && value != previous)
            rect(p,left,value<previous?value:previous,1,1+abs(value-previous),color);
        rect(p,left,value,right-left,1,color);
        previous=value;
    }
}

static void scope(Panel *p,int x,int y,int w,int h)
{
    frame(p,x,y,w,h,0x0b1724,LINE);
    text(p,x+7,y+4,"MASTER SCOPE",MUTED);
    for (int i=1;i<5;i++) rect(p,x+i*w/5,y+17,1,h-22,0x192a3c);
    const int middle=y+(h+13)/2;
    rect(p,x+2,middle,w-4,1,0x2a3a50);
    const ScopeTrace *trace=&p->ui->meter.scope;
    if (trace->locked) text(p,x+w-50,y+4,"LOCK",BLUE);
    waveform(p,x+2,middle,w-4,(h-22)/2,trace->samples,SCOPE_SIZE,
             trace->scale ? trace->scale : 1,BLUE);
}

static void timeline(Panel *p)
{
    Ui *ui=p->ui;
    const bool active=ui->meter.playing;
    const int step=active ? ui->meter.step : -1;
    const int index=active ? ui->meter.active : ui->song->selected;
    const Pattern *pattern=&ui->song->pattern[index];
    const int bar=step<0 ? 0 : step/16;
    const int left=77, width=p->w-left-10;
    frame(p,7,190,p->w-14,44,CARD,LINE);
    char info[14];
    snprintf(info,sizeof info,"P%02d  %d/%d",index+1,bar+1,(pattern->length+15)/16);
    text(p,14,195,info,INK);

    for (int t=0;t<PARTS;t++) {
        const Part *track=&pattern->part[t];
        const int y=195+t*8;
        rect(p,65,y,6,6,colors[t]);
        for (int i=0;i<16;i++) {
            int position=bar*16+i;
            bool has_event=false;
            if (position < pattern->length) {
                if (track->engine==DRUM_X) {
                    for (int n=0;n<LANES;n++) if (track->hits[position][n]) { has_event=true; break; }
                } else {
                    for (int n=0;n<NOTES;n++) if (track->notes[position][n]) { has_event=true; break; }
                    const unsigned arp_index=arp_note_at(track,position*ARP_TICKS);
                    if (arp_index<track->arp_count && track->arp[arp_index].tick<(position+1)*ARP_TICKS) has_event=true;
                }
            }
            const int x=left+i*width/16;
            const int cell=left+(i+1)*width/16-x;
            const uint32_t color=track->mix[MUTE] ? (colors[t]&0xfcfcfc)>>2 : colors[t];
            rect(p,x,y,cell-2,6,has_event ? color : (i%4==0 ? LINE : WELL));
        }
    }
    if (step>=0) {
        const int cursor=left+(step%16)*width/16;
        rect(p,cursor,194,1,34,INK);
    }
}

bool ui_panorama_visible(const Ui *ui,bool lower)
{
    return home(ui) && lower==ui->swap && (!lower || ui->modal==MODAL_NONE);
}

static void capture_trail(Ui *ui)
{
    const ScopeTrace *trace=&ui->meter.scope;
    if (!trace->scale) ui->trail_count=0;
    if (trace->scale && ui->meter.chunks-ui->trail_time>=128) {
        ui->trail_time=ui->meter.chunks;
        int16_t *trail=ui->trails[ui->trail_head];
        for (int i=0;i<TRAIL_POINTS;i++)
            trail[i]=(int16_t)(trace->samples[i*(SCOPE_SIZE-1)/(TRAIL_POINTS-1)]*1024/trace->scale);
        ui->trail_head=(ui->trail_head+1)%SCOPE_TRAILS;
        if (ui->trail_count<SCOPE_TRAILS) ui->trail_count++;
    }
}
 
static void panorama(Panel *p)
{
    Ui *ui=p->ui;
    const ScopeTrace *trace=&ui->meter.scope;
    const int left=7, width=p->w-14;
    rect(p,0,0,p->w,240,BG);
    rect(p,0,0,p->w,30,CARD);
    gfx_logo(10,5);
    text(p,128,9,"POCKET STUDIO",INK);
    text(p,p->w-77,9,"MASTER",MUTED);
    rect(p,0,29,p->w,1,LINE);
    frame(p,left,36,width,148,0x0b1724,LINE);
    for (int i=1;i<8;i++) rect(p,left+i*width/8,48,1,124,0x132437);
    for (int y=57;y<176;y+=23) rect(p,left+2,y,width-4,1,0x132437);
    rect(p,left+2,121,width-4,1,0x284462);

    static const uint32_t shades[SCOPE_TRAILS]={
        0x2c699a,0x28608d,0x245677,0x204d6d,0x1d425e,0x1a3a52,0x172f46,0x14283d
    };
    const bool stereo=p->disparity!=0.0f;
    int layers=stereo ? SCOPE_TRAILS : SCOPE_TRAILS_2D;
    for (int age=bound(ui->trail_count,0,layers)-1;age>=0;age--) {
        const int slot=(ui->trail_head+SCOPE_TRAILS-1-age)%SCOPE_TRAILS;
        const int depth=(age+1)*(stereo ? 1 : 2);
        const float shift=p->disparity*depth/SCOPE_TRAILS;
        const int x_offset=(int)(shift+(shift<0.0f ? -0.5f : 0.5f));
        // The horizontal inset grows with age and exceeds the maximum per-eye shift.
        const int inset=3+depth*7/2;
        waveform(p,left+inset+x_offset,121-depth*11/2,width-2*inset,43-depth*3,
                 ui->trails[slot],TRAIL_POINTS,1024,shades[stereo ? age : 2*age]);
    }
    waveform(p,left+3,121,width-6,44,trace->samples,SCOPE_SIZE,
             trace->scale ? trace->scale : 1,0x8cd8ff);
    if (trace->locked) text(p,p->w-54,41,"LOCK",BLUE);
    timeline(p);
}

static void keyboard(Panel *p,int y,int h,int octaves,bool record);

static void shift_octave(Ui *ui,int delta)
{
    int base=bound(ui->key_base+12*delta,0,108);
    if (base==ui->key_base) return;
    if (bottom(ui)->page!=BUILD_CHORDS && ui->live_source!=NOTE_CHORD) release_now(ui);
    ui->key_base=base;
}

static void mini_keyboard(Panel *p,int y,int h,bool record)
{
    Ui *ui=p->ui;
    if (part(ui)->engine==DRUM_X) {
        keyboard(p,y,h,2,record);
        return;
    }
    if (button(p,7,y,47,18,"OCT -",false)) shift_octave(ui,-1);
    if (button(p,58,y,47,18,"OCT +",false)) shift_octave(ui,1);
    label_num(p,112,y+4,"C",ui->key_base/12-1,MUTED);
    keyboard(p,y+20,h-20,2,record);
}

static void performance(Panel *p)
{
    Ui *ui = p->ui;
    const int width=(p->w-18)/2;
    for (int i=0;i<PARTS;i++) {
        int x=7+(i%2)*(width+4), y=56+(i/2)*42;
        Part *track = &current(ui)->part[i];
        frame(p,x,y,width,39,CARD,ui->selected==i?colors[i]:LINE);
        rect(p,x+1,y+1,3,37,colors[i]);
        char name[11], id[2] = {(char)('A'+i),0};
        dsp_name(track,name);
        text(p,x+8,y+4,id,colors[i]);
        fit(p,x+22,y+4,width-28,track_name(track,name),INK,false);
        text(p,x+8,y+21,track->engine==DRUM_X?"DRUM-X":"ANALOG",MUTED);
        for (int l=0;l<4;l++) led(p,x+57+l*9,y+23,ui->meter.voices[i]>l);
        if (button(p,x+width-47,y+18,20,19,"M",track->mix[MUTE])) {
            track->mix[MUTE] ^= 1; mixer_changed(ui);
        }
        if (button(p,x+width-24,y+18,20,19,"S",track->mix[SOLO])) {
            track->mix[SOLO] ^= 1; mixer_changed(ui);
        }
        if (hit(p,x,y,width,39,false)) select_part(ui,i);
    }
    if (p->touch) mini_keyboard(p,142,62,true);
    else scope(p,7,142,p->w-14,62);
}

static bool slider(Panel *p,int x,int y,int w,int h,const char *label,const char *shown,int *v,int max)
{
    frame(p,x,y,w,h,CARD,LINE);
    char number[16];
    if (!shown) {
        snprintf(number,sizeof number,"%d",*v);
        shown=number;
    }
    if (*label) {
        int split=w/2;
        fit(p,x+5,y+4,split-7,label,MUTED,false);
        fit(p,x+split+2,y+4,w-split-7,shown,INK,true);
    } else fit(p,x+5,y+4,w-10,shown,INK,true);
    rect(p,x+6,y+h-9,w-12,3,WELL);
    rect(p,x+6,y+h-9,(w-12)*(*v)/(max?max:1),3,p->color);
    if (!hit(p,x,y,w,h,true)) return false;
    int value = bound((p->x-x-5)*max/(w-11),0,max);
    if (value==*v) return false;
    *v=value;
    return true;
}

static void output_param(Panel *p,int i,int delta)
{
    Ui *ui = p->ui;
    View *v=p->view;
    Part *track=part(ui);
    Parameter def=dsp_param(track->engine,v->group,v->bank,i,v->lane);
    if (!def.name) return;
    int value=dsp_value(track,current(ui),v->group,v->bank,i,v->lane);
    if (def.choices) delta=delta>0 ? 1 : -1;
    int next=bound(value+delta,0,def.max);
    if (value==next) return;
    dsp_set(track,current(ui),v->group,v->bank,i,v->lane,next);
    sound_changed(ui,track->engine==ANALOG && v->group==5 ? EDIT_EFFECTS : EDIT_PATCH);
}

static void leave_sound(Ui *ui,View *view)
{
    release_now(ui);
    ui->hold=false;
    view->page=PLAY;
}

static void hold_button(Panel *p,int x,int y,int w,int h)
{
    Ui *ui=p->ui;
    if (button(p,x,y,w,h,"HOLD",ui->hold)) {
        ui->hold=!ui->hold;
        if (!ui->hold) ui_release(ui);
    }
}

static void sound(Panel *p)
{
    Ui *ui=p->ui;
    View *v=p->view;
    Part *track=part(ui);
    const bool touch=p->touch;
    const int part_y=touch?6:56, part_h=touch?28:24;
    const int group_y=touch?39:83, group_h=touch?25:23;
    const int bank_y=touch?69:110, bank_h=touch?24:21;
    const int param_y=touch?98:134, param_h=touch?35:32;

    if (touch && button(p,7,part_y,42,part_h,"BACK",false)) {
        leave_sound(ui,v);
        return;
    }

    char name[11],identity[NAME_BYTES+6];
    snprintf(identity,sizeof identity,"%c  %s%s",'A'+ui->selected,track_name(track,name),
             preset_modified(ui,track) ? " *" : "");
    if (button(p,touch?53:7,part_y,touch?100:129,part_h,identity,false)) {
        open_presets(ui,v);
    }
    if (button(p,touch?157:140,part_y,touch?61:71,part_h,track->engine==DRUM_X?"DRUM-X":"ANALOG",true)) {
        request_preset(ui,256);
    }
    if (button(p,p->w-98,part_y,91,part_h,"SAVE PRESET",false)) {
        refresh_presets(ui,track->engine);
        ui->preset_target=-1;
        ui->status_frames=0;
        snprintf(ui->name_input,NAME_BYTES,"%s",track_name(track,name));
        ui->modal=MODAL_PRESET;
    }

    if (track->engine==ANALOG) {
        int width=(p->w-14)/6;
        for (int i=0;i<6;i++) if (button(p,7+i*width,group_y,width-2,group_h,groups[i],v->group==i)) {
            v->group=i; v->bank=0; v->sound_focus=2;
        }

        if (v->sound_focus==2) rect(p,8+v->group*width,group_y+group_h-3,width-4,2,p->color);
        const int count=dsp_groups(ANALOG,v->group);
        if(v->bank>=count) v->bank=0;
        if (button(p,7,bank_y,28,bank_h,"<",v->sound_focus==1)) { v->bank=(v->bank+count-1)%count; v->sound_focus=1; }
        text(p,42,bank_y+(bank_h-12)/2,subgroups[v->group][v->bank],INK);
        if (button(p,p->w-(touch?100:35),bank_y,28,bank_h,">",v->sound_focus==1)) { v->bank=(v->bank+1)%count; v->sound_focus=1; }
        if (touch) hold_button(p,p->w-67,bank_y,60,bank_h);
    } else {
        if (button(p,7,group_y,83,group_h,"INSTRUMENT",v->bank==0)) { v->bank=0; v->sound_focus=2; }
        if (button(p,93,group_y,47,group_h,"KIT",v->bank==1)) { v->bank=1; v->sound_focus=2; }
        if (v->sound_focus==2) rect(p,v->bank?94:8,group_y+group_h-3,v->bank?45:81,2,p->color);
        if (button(p,144,group_y,30,group_h,"<",v->sound_focus==1)) { v->lane=(v->lane+LANES-1)%LANES; v->sound_focus=1; }
        text(p,182,group_y+(group_h-12)/2,lane_names[v->lane],INK);
        if (button(p,p->w-40,group_y,33,group_h,">",v->sound_focus==1)) { v->lane=(v->lane+1)%LANES; v->sound_focus=1; }
        text(p,8,bank_y+(bank_h-12)/2,v->bank?"KIT SHAPING":lane_names[v->lane],INK);
        if (!touch && button(p,p->w-68,bank_y,61,bank_h,"AUDITION",false)) {
            int n=60+v->lane; note(ui,ui->selected,&n,1,false);
        }
    }

    const int width=(p->w-18)/2;
    for (int i=0;i<4;i++) {
        int x=7+(i%2)*(width+4), y=param_y+(i/2)*(param_h+3);
        Parameter def=dsp_param(track->engine,v->group,v->bank,i,v->lane);
        if (!def.name) continue;
        int value=dsp_value(track,current(ui),v->group,v->bank,i,v->lane);
        if (slider(p,x,y,width,param_h,def.name,def.choices?def.choices[bound(value,0,def.max)]:0,&value,def.max)) {
            v->row=i; v->sound_focus=0;
            dsp_set(track,current(ui),v->group,v->bank,i,v->lane,value);
            sound_changed(ui,track->engine==ANALOG && v->group==5 ? EDIT_EFFECTS : EDIT_PATCH);
        }
        if (!v->sound_focus && i==v->row) rect(p,x+1,y+1,2,param_h-2,p->color);
    }
    if (touch) mini_keyboard(p,SOUND_KEYS_Y,58,false);
}

static void browser(Panel *p)
{
    Ui *ui=p->ui;
    View *v=p->view;
    Part *track=part(ui);
    int count=ui->preset_personal ? PERSONAL : track->engine==DRUM_X ? KITS : FAVORITES+FACTORIES;
    int max_base=((count-1)/8)*8;
    if (button(p,7,56,29,22,"<",false)) v->preset_base=bound(v->preset_base-8,0,max_base);
    if (button(p,41,56,75,22,"FACTORY",!ui->preset_personal)) { ui->preset_personal=false; v->preset_base=0; }
    if (button(p,120,56,80,22,"PERSONAL",ui->preset_personal)) { ui->preset_personal=true; v->preset_base=0; }
    if (button(p,p->w-93,56,29,22,">",false)) v->preset_base=bound(v->preset_base+8,0,max_base);
    if (button(p,p->w-60,56,53,22,"BACK",false)) v->page=v->back;
    int w=(p->w-18)/2;
    for (int i=0;i<8 && v->preset_base+i<count;i++) {
        int index=v->preset_base+i;
        const char *name=ui->preset_personal ? ui->presets[track->engine][index].name :
            dsp_preset_name(track->engine,index);
        if (!*name) continue;
        bool active=ui->preset_personal ? !strcmp(name,track->personal) : !track->personal[0] && index==track->preset;
        if (button(p,7+(i%2)*(w+4),82+(i/2)*28,w,25,name,active))
            request_preset(ui,ui->preset_personal ? index+128 : index);
    }
    if (ui->preset_personal && button(p,7,195,118,15,"RENAME SELECTED",false)) {
        for (int i=0;i<PERSONAL;i++) if (track->personal[0] && !strcmp(track->personal,ui->presets[track->engine][i].name)) {
            ui->preset_target=i;
            text_begin(ui,TEXT_RENAME_PRESET,track->personal,MODAL_NONE);
            break;
        }
    }
}

static int drum_part(Ui *ui)
{
    if (part(ui)->engine==DRUM_X) return ui->selected;
    if (current(ui)->part[ui->drum].engine==DRUM_X) return ui->drum;
    for (int i=0;i<PARTS;i++) if (current(ui)->part[i].engine==DRUM_X) return i;
    return -1;
}

static void sequence(Panel *p,bool drums)
{
    Ui *ui=p->ui;
    View *v=p->view;
    Pattern *pat=current(ui);
    int track_index=drums?drum_part(ui):ui->selected;
    if (track_index < 0 || (!drums && part(ui)->engine==DRUM_X)) {
        text(p,8,68,drums?"Select DRUM-X for a part in SOUND.":"Select an ANALOG part for melodic steps.",INK);
        if (button(p,7,90,70,30,"SOUND",false)) v->page=SOUND;
        if (!drums && button(p,81,90,70,30,"DRUM-X",false)) v->page=DRUM;
        return;
    }
    Part *track=&pat->part[track_index];
    p->color=colors[track_index];
    char label[11];
    label[0]=(char)('A'+track_index); label[1]=0;
    if (button(p,7,55,21,22,label,true)) select_part(ui,track_index);
    if (button(p,31,55,24,22,"<",false)) v->bar=bound(v->bar-1,0,pat->length/16-1);
    label_num(p,60,60,"BAR ",v->bar+1,INK);
    if (button(p,99,55,24,22,">",false)) v->bar=bound(v->bar+1,0,pat->length/16-1);
    if (drums) {
        if (button(p,130,55,64,22,kit_names[track->preset],false)) {
            select_part(ui,track_index);
            v->back=DRUM; v->page=BROWSER; v->preset_base=0;
        }
        if (button(p,199,55,49,22,"EDIT",false)) {
            select_part(ui,track_index);
            v->page=SOUND; v->bank=0;
        }
    } else {
        if (button(p,130,55,36,22,"LOW",false)) v->scroll=bound(v->scroll-7,0,NOTES-8);
        if (button(p,170,55,39,22,"HIGH",false)) v->scroll=bound(v->scroll+7,0,NOTES-8);
        label_num(p,214,60,"G ",ui->gate,INK);
        if (hit(p,210,55,38,22,false)) ui->gate=ui->gate==16?4:ui->gate+1;
    }
    const int step=bound(v->bar*16+v->cursor,0,pat->length-1);
    const int selected_pitch=v->scroll+7-v->row;
    int velocity=drums ? track->hits[step][v->row] : track->notes[step][selected_pitch];
    if (!drums && !velocity) velocity=arp_cell_velocity(track,step,selected_pitch);
    label_num(p,p->w-66,60,"VEL ",velocity ? velocity : ui->velocity,INK);
    if (hit(p,p->w-70,55,63,22,false)) ui->velocity=ui->velocity>=120?48:ui->velocity+12;
    if (v->bar>=pat->length/16) v->bar=pat->length/16-1;

    const int left=49, span=p->w-left-7, top=88, rh=14;
    int playing=event_step(ui);
    for (int s=0;s<16;s++) {
        int x=left+s*span/16, w=left+(s+1)*span/16-x;
        if (s%4==0) label_num(p,x+2,77,"",s+1,MUTED);
        for (int r=0;r<8;r++) {
            int y=top+r*rh, pitch=v->scroll+7-r;
            int step=v->bar*16+s;
            uint8_t *cell=drums?&track->hits[step][r]:&track->notes[step][pitch];
            uint32_t empty=s%4==0?0x202d42:0x131e2d;
            const int value=*cell || drums ? *cell : arp_cell_velocity(track,step,pitch);
            uint32_t fill=value?p->color:empty;
            if (value && value<82) fill=(fill&0xfefefe)>>1;
            frame(p,x,y,w,rh,fill,playing==step?INK:BG);
            if (v->cursor==s && v->row==r) rect(p,x+2,y+rh-3,w-4,1,p->color);
            if (hit(p,x,y,w,rh,false)) {
                v->cursor=s; v->row=r;
                *cell=value?0:ui->velocity;
                if (!drums) {
                    track->duration[step][pitch]=0;
                    if (value) arp_cell_set(track,step,pitch,0);
                }
                if (*cell) {
                    const int n=drums?60+r:BASE_NOTE+pitch;
                    if (drums) v->lane=r;
                    else track->gates[step]=ui->gate;
                    note(ui,track_index,&n,1,false);
                }
                sequence_cell_changed(ui,track_index,step,drums?r:pitch,drums,0);
            }
        }
    }
    for (int r=0;r<8;r++) {
        int y=top+r*rh;
        char n[8];
        note_name(n,BASE_NOTE+v->scroll+7-r);
        text(p,8,y+1,drums?lane_names[r]:n,MUTED);
        if (hit(p,5,y,44,rh,false)) {
            const int midi=drums?60+r:BASE_NOTE+v->scroll+7-r;
            v->row=r;
            if (drums) v->lane=r;
            note(ui,track_index,&midi,1,false);
        }
    }
}

static void mixer(Panel *p)
{
    Ui *ui=p->ui;
    View *v=p->view;
    if (button(p,7,55,57,23,"LEVEL",v->mix_mode==0)) v->mix_mode=0;
    if (button(p,68,55,59,23,"SENDS",v->mix_mode==1)) { v->mix_mode=1; v->mix_column=0; }
    int master=ui->song->master;
    char master_text[8];
    snprintf(master_text,sizeof master_text,"%d%%",master);
    if (slider(p,p->w-157,55,150,26,"MASTER",master_text,&master,100)) {
        v->mix_column=MIX_MASTER;
        ui->song->master=master; mixer_changed(ui);
    }
    if (v->mix_column==MIX_MASTER) rect(p,p->w-156,56,2,24,p->color);
    const char *const sends[]={"CHORUS","DELAY","REVERB"};
    const int send_w=(p->w-44)/3;
    if (v->mix_mode) for (int j=0;j<3;j++)
        fit(p,33+j*(send_w+2),82,send_w,sends[j],MUTED,true);
    for (int i=0;i<PARTS;i++) {
        Part *track=&current(ui)->part[i];
        int y=v->mix_mode ? 97+i*27 : 84+i*30;
        p->color=colors[i];
        char id[2]={(char)('A'+i),0};
        if (button(p,7,y,23,27,id,i==ui->selected)) select_part(ui,i);
        if (!v->mix_mode) {
            const int w=(p->w-100)/2;
            int vol=track->mix[LEVEL], pan=track->mix[PAN];
            char display[12];
            snprintf(display,sizeof display,"%d%%",(vol*100+63)/127);
            if (slider(p,33,y,w,27,"VOL",display,&vol,127)) {
                select_part(ui,i); v->mix_column=0; track->mix[LEVEL]=vol; mixer_changed(ui);
            }
            snprintf(display,sizeof display,"%+d",pan-64);
            if (slider(p,36+w,y,w,27,"PAN",display,&pan,127)) {
                select_part(ui,i); v->mix_column=1; track->mix[PAN]=pan; mixer_changed(ui);
            }
            if (button(p,p->w-59,y,24,26,"M",track->mix[MUTE])) {
                select_part(ui,i); v->mix_column=2; track->mix[MUTE]^=1; mixer_changed(ui);
            }
            if (button(p,p->w-32,y,24,26,"S",track->mix[SOLO])) {
                select_part(ui,i); v->mix_column=3; track->mix[SOLO]^=1; mixer_changed(ui);
            }
            const int focused[]={33,36+w,p->w-59,p->w-32};
            if (i==ui->selected && v->mix_column<4)
                rect(p,focused[v->mix_column]+1,y+1,2,24,p->color);
            rect(p,35,y+26,w*ui->meter.peaks[i]/255,2,colors[i]);
        } else {
            for (int j=0;j<3;j++) {
                int val=track->mix[CHORUS+j], x=33+j*(send_w+2);
                char percent[8];
                snprintf(percent,sizeof percent,"%d%%",(val*100+63)/127);
                if (slider(p,x,y,send_w,24,"",percent,&val,127)) {
                    select_part(ui,i); v->mix_column=j;
                    track->mix[CHORUS+j]=val; mixer_changed(ui);
                }
                if (i==ui->selected && v->mix_column==j) rect(p,x+1,y+1,2,22,p->color);
            }
        }
    }
}

static bool is_live(const Ui *ui,int pitch)
{
    for (int i=0;i<ui->nlive;i++) if (ui->live[i]==pitch) return true;
    return false;
}

static bool key_marked(const Ui *ui,int pitch,bool build)
{
    if (!build) return is_live(ui,pitch);
    const ChordPad *pad=&ui->chord_edit;
    for (int i=0;i<pad->count;i++) if (pad->note[i]==pitch) return true;
    return false;
}

static void key_press(Ui *ui,int pitch,bool build,bool record)
{
    if ((unsigned)pitch>=NOTES) return;
    if (build) chord_note(ui,pitch);
    else if (!is_live(ui,pitch)) note(ui,ui->selected,&pitch,1,record);
}

static void keyboard(Panel *p,int y,int h,int octaves,bool record)
{
    Ui *ui=p->ui;
    const int width=p->w-14;
    const bool build=p->view->page==BUILD_CHORDS;
    if (!build && part(ui)->engine==DRUM_X) {
        for (int i=0;i<LANES;i++) {
            int w=(width-6)/4,n=60+i;
            if (button(p,7+(i%4)*(w+2),y+(i/4)*(h/2),w,h/2-2,lane_names[i],is_live(ui,n)))
                note(ui,ui->selected,&n,1,record);
        }
        return;
    }
    static const int white[]={0,2,4,5,7,9,11}, dark[]={1,3,-1,6,8,10,-1};
    const int count=octaves*7, black_h=3*h/5, black_w=octaves==1 ? 21 : 13;
    for (int i=0;i<count;i++) {
        int left=7+i*width/count, right=7+(i+1)*width/count;
        int n=ui->key_base+(i/7)*12+white[i%7];
        frame(p,left,y,right-left,h,n>=NOTES?CARD:key_marked(ui,n,build)?p->color:0xced7e5,0x374658);
        if (i%7==0) { char label[8]; note_name(label,n); fit(p,left+2,y+h-15,right-left-4,label,BG,true); }
        if (!build && n==ui->key_base+ui->key_cursor) rect(p,left+2,y+h-6,right-left-4,3,p->color);
    }
    /* Dark keys take priority in the area they share with the white keys. */
    for (int i=0;i<count;i++) {
        if (dark[i%7]<0) continue;
        int left=7+(i+1)*width/count-black_w/2, n=ui->key_base+(i/7)*12+dark[i%7];
        frame(p,left,y,black_w,black_h,key_marked(ui,n,build)?p->color:0x151e2c,BG);
        if (hit(p,left,y,black_w,black_h,!build)) key_press(ui,n,build,record);
    }
    for (int i=0;i<count;i++) {
        int left=7+i*width/count, right=7+(i+1)*width/count;
        int n=ui->key_base+(i/7)*12+white[i%7];
        if (hit(p,left,y,right-left,h,!build)) key_press(ui,n,build,record);
    }
}

static void keys(Panel *p)
{
    Ui *ui=p->ui;
    if (button(p,7,55,53,27,"OCT -",false)) shift_octave(ui,-1);
    if (button(p,64,55,53,27,"OCT +",false)) shift_octave(ui,1);
    hold_button(p,121,55,49,27);
    if (button(p,p->w-70,55,63,27,"XY PAD",false)) open_page(p,XY);
    char name[11];
    fit(p,178,62,p->w-251,track_name(part(ui),name),INK,false);
    keyboard(p,88,112,2,true);
}

static void chord(Panel *p)
{
    Ui *ui=p->ui;
    View *v=p->view;
    if (button(p,7,179,97,27,"BUILD CHORDS",false)) {
        chord_begin(ui);
        v->row=0;
        open_page(p,BUILD_CHORDS);
    }
    if (button(p,108,179,113,27,"CUSTOM PADS",false)) open_page(p,CUSTOM_CHORDS);
    hold_button(p,225,179,p->w-232,27);
    if (part(ui)->engine==DRUM_X) {
        text(p,8,65,"Choose an ANALOG track with ZL / ZR.",INK);
        return;
    }
    if (button(p,7,55,28,26,"<",false)) ui->chord_key=(ui->chord_key+11)%12;
    if (button(p,39,55,31,26,">",false)) ui->chord_key=(ui->chord_key+1)%12;
    text(p,76,62,pitch_names[ui->chord_key],p->color);
    if (button(p,103,55,59,26,"MAJOR",v->bank%2==0)) v->bank&=2;
    if (button(p,166,55,57,26,"MINOR",v->bank%2==1)) v->bank|=1;
    if (button(p,p->w-91,55,84,26,"7TH",v->bank>=2)) v->bank^=2;
    static const int scale[2][7]={{0,2,4,5,7,9,11},{0,2,3,5,7,8,10}};
    static const char *const degree[2][7]={
        {"I","ii","iii","IV","V","vi","vii dim"},{"i","ii dim","III","iv","v","VI","VII"}
    };
    int w=(p->w-20)/4;
    for (int i=0;i<7;i++) {
        int n[4];
        for (int j=0;j<4;j++) {
            int k=i+2*j;
            n[j]=48+ui->chord_key+scale[v->bank%2][k%7]+12*(k/7);
        }
        if (button(p,7+i%4*(w+2),91+i/4*42,w,38,degree[v->bank%2][i],is_live(ui,n[0])))
            notes_from(ui,ui->selected,n,NULL,v->bank>=2?4:3,true,NOTE_CHORD);
    }

}

static void open_length(Ui *ui)
{
    if (ui->running || ui->meter.playing) {
        ui_message(ui,"Stop playback to change length");
        return;
    }
    const int length=current(ui)->length;
    ui->length_target=length==STEPS ? 16 : length+16;
    ui->length_focus=0;
    ui->modal=MODAL_LENGTH;
}

static void apply_length(Ui *ui,bool repeat)
{
    if (ui->running || ui->meter.playing) return;
    if (!pattern_resize(current(ui),ui->length_target,repeat)) {
        ui_message(ui,repeat ? "Too many ARP notes to repeat" : "Invalid pattern length");
        return;
    }
    for (int i=0;i<2;i++)
        ui->view[i].bar=bound(ui->view[i].bar,0,(ui->length_target-1)/16);
    ui->modal=MODAL_NONE;
    refresh_pattern_content(ui,ui->song->selected);
    edit_changed(ui,EDIT_PATTERN,ui->song->selected,0);
    ui_message(ui,repeat ? "Pattern repeated" : "Pattern length updated");
}

static const uint32_t pattern_colors[PATTERN_COLORS]={
    0x62666e,0x50435f,0x75694c,0x455d60,0x745b54,0x62654a,0x68444c,0x424d60
};
static const char *const pattern_color_names[PATTERN_COLORS]={
    "SLATE","VIOLET","SAND","PETROL","COPPER","OLIVE","WINE","STEEL"
};

static uint32_t pattern_fill(const Ui *ui,int index)
{
    if (!(ui->populated_patterns&(1u<<index))) return WELL;
    const int id=ui->song->pattern_color[index];
    return pattern_colors[id ? id-1 : index%PATTERN_COLORS];
}

static void launcher_tabs(Panel *p,Page page)
{
    const int w=(p->w-14)/3;
    if (button(p,7,54,w-3,21,"PATTERNS",page==PATTERN)) environment_page(p->ui,PATTERN);
    if (button(p,7+w,54,w-3,21,"ARRANGE",page==ARRANGE)) environment_page(p->ui,ARRANGE);
    if (button(p,7+2*w,54,w-3,21,"PROJECTS",page==PROJECTS)) {
        project_list(p->ui);
        environment_page(p->ui,PROJECTS);
    }
}

static void pattern_card(Panel *p,int x,int y,int w,int h,int index,const char *state,uint32_t edge,uint32_t fill)
{
    const Ui *ui=p->ui;
    char title[24], steps[11];
    snprintf(title,sizeof title,"P%02d",index+1);
    snprintf(steps,sizeof steps,"%u ST",ui->song->pattern[index].length);
    frame(p,x,y,w,h,fill,edge);
    fit(p,x+4,y+(h<28?1:2),30,title,INK,false);
    if (state) fit(p,x+33,y+(h<28?1:2),w-37,state,INK,true);
    else fit(p,x+33,y+(h<28?1:2),w-37,steps,INK,true);
    const char *name=ui->song->pattern_name[index];
    if (!(ui->populated_patterns&(1u<<index))) name="EMPTY";
    fit(p,x+4,y+(h<28?10:14),w-8,*name?name:"UNTITLED",INK,false);
}

static void pattern_bank(Panel *p,int top,bool select_only)
{
    Ui *ui=p->ui;
    const int w=(p->w-14)/4;
    const int queued=ui->launch_target;
    for (int i=0;i<PATTERNS;i++) {
        const int x=7+i%4*w,y=top+i/4*24;
        const bool playing=!select_only && ui->meter.playing && ui->meter.section<0 && ui->meter.active==i;
        const bool next=!select_only && i==queued;
        const uint32_t edge=playing ? INK : next ? 0xeab568 : i==ui->pattern_focus ? BLUE : LINE;
        pattern_card(p,x,y,w-3,23,i,playing?"PLAY":next?"NEXT":NULL,edge,pattern_fill(ui,i));
        if (hit(p,x,y,w-3,23,false)) {
            if (select_only) ui->pattern_focus=i;
            else launch_pattern(ui,i);
        }
    }
}

static void apply_color(Ui *ui)
{
    const int index=ui->color_pattern;
    if (ui->song->pattern_color[index]!=ui->color_choice+1) {
        ui->song->pattern_color[index]=ui->color_choice+1;
        ui->dirty=true;
    }
    ui->modal=MODAL_NONE;
}

static void color_panel(Panel *p)
{
    Ui *ui=p->ui;
    frame(p,8,9,p->w-16,221,CARD,LINE);
    text(p,17,19,"PATTERN COLOR",INK);
    pattern_card(p,17,41,p->w-34,34,ui->color_pattern,"PREVIEW",LINE,pattern_colors[ui->color_choice]);
    const int w=(p->w-34)/4;
    for (int i=0;i<PATTERN_COLORS;i++) {
        const int x=17+i%4*w,y=91+i/4*34;
        frame(p,x,y,w-3,30,pattern_colors[i],i==ui->color_choice ? INK : LINE);
        fit(p,x+3,y+8,w-9,pattern_color_names[i],INK,true);
        if (hit(p,x,y,w-3,30,false)) ui->color_choice=i;
    }
    int half=(p->w-36)/2;
    if (button(p,17,177,half-3,31,"CANCEL",false)) ui->modal=MODAL_NONE;
    if (button(p,19+half,177,half-3,31,"APPLY",true)) apply_color(ui);
}

static void pattern_overview(Panel *p)
{
    const Ui *ui=p->ui;
    const int index=ui->meter.playing ? ui->meter.active : ui->song->selected;
    const int next=ui->meter.section<0 ? ui->launch_target : ui->meter.queued;
    const int w=(p->w-18)/2;
    text(p,8,59,ui->meter.playing ? "NOW PLAYING" : "SELECTED",MUTED);
    text(p,11+w,59,"QUEUED NEXT",MUTED);
    pattern_card(p,7,76,w,38,index,ui->meter.playing?"PLAY":NULL,INK,pattern_fill(ui,index));
    if (next>=0) pattern_card(p,11+w,76,w,38,next,"NEXT",0xeab568,pattern_fill(ui,next));
    else { frame(p,11+w,76,w,38,WELL,LINE); fit(p,16+w,89,w-10,"-",MUTED,true); }
    char info[50];
    snprintf(info,sizeof info,"%03d / %u STEPS",ui->meter.playing ? ui->meter.step+1 : 0,ui->song->pattern[index].length);
    text(p,8,118,info,INK);
    fit(p,12+w,118,w-6,"AT PATTERN END",MUTED,false);
    for (int t=0;t<PARTS;t++) {
        char patch[11], name[18];
        snprintf(name,sizeof name,"%c  %s",'A'+t,track_name(&ui->song->pattern[index].part[t],patch));
        fit(p,8+t*(p->w-16)/PARTS,136,(p->w-20)/PARTS,name,colors[t],false);
    }
    scope(p,7,153,p->w-14,50);
}

static void patterns(Panel *p)
{
    Ui *ui=p->ui;
    View *v=p->view;
    if (v==&ui->view[0] && ui->view[1].page==PATTERN) { pattern_overview(p); return; }
    launcher_tabs(p,PATTERN);
    if (p->consumed) return;
    pattern_bank(p,78,false);
    const int w=(p->w-14)/5;
    if (button(p,7,177,w-3,21,"EDIT",false)) {
        select_pattern(ui,ui->pattern_focus);
        open_page(p,part(ui)->engine==DRUM_X ? DRUM : STEP);
    }
    if (button(p,7+w,177,w-3,21,"LENGTH",false)) {
        if (!ui->running && !ui->meter.playing) select_pattern(ui,ui->pattern_focus);
        open_length(ui);
    }
    if (button(p,7+2*w,177,w-3,21,v->cursor?"CONFIRM":"COPY",false)) {
        if (!v->cursor) {
            v->cursor=ui->pattern_focus+1;
            ui_message(ui,"Confirm COPY to the next slot");
        } else {
            const int from=v->cursor-1, to=(v->cursor)%PATTERNS;
            ui->song->pattern[to]=ui->song->pattern[from];
            ui->song->pattern_color[to]=ui->song->pattern_color[from];
            memcpy(ui->song->pattern_name[to],ui->song->pattern_name[from],NAME_BYTES);
            refresh_pattern_content(ui,to);
            edit_changed(ui,EDIT_PATTERN,to,0);
            v->cursor=0;
            ui_message(ui,"Pattern copied");
        }
    }
    if (button(p,7+3*w,177,w-3,21,"COLOR",false)) {
        ui->color_pattern=ui->pattern_focus;
        int id=ui->song->pattern_color[ui->color_pattern];
        ui->color_choice=id ? id-1 : ui->song->next_color;
        ui->modal=MODAL_COLOR;
    }
    if (button(p,7+4*w,177,w-3,21,"NAME",false)) {
        select_pattern(ui,ui->pattern_focus);
        text_begin(ui,TEXT_PATTERN,ui->song->pattern_name[ui->pattern_focus],MODAL_NONE);
    }
    int swing=ui->song->swing;
    if (ui->status_frames) fit(p,8,199,p->w-116,ui->status,MUTED,false);
    else fit(p,8,199,p->w-116,"PATTERN MODE   |   SYNC END",MUTED,false);
    if (hit(p,p->w-105,199,98,11,true)) {
        swing=bound((p->x-(p->w-105))*50/97,0,50);
        if (swing!=ui->song->swing) { ui->song->swing=swing; clock_changed(ui); }
    }
    char swing_text[18];
    snprintf(swing_text,sizeof swing_text,"SWING %d",swing);
    fit(p,p->w-102,199,95,swing_text,MUTED,true);
}

static void diagnostics(Panel *p)
{
    Ui *ui=p->ui;
    Diagnostics *d=&ui->diag;
    int w=(p->w-16)/2;
    frame(p,7,55,w,90,CARD,LINE);
    frame(p,9+w,55,w,90,CARD,LINE);
    const int x=16+w;
    text(p,13,59,"AUDIO   44.1 kHz / 512",INK);
    label_num(p,13,76,"AVG us  ",d->average_us,MUTED);
    label_num(p,13,91,"MAX us  ",d->max_us,MUTED);
    label_num(p,13,106,"XRUNS   ",d->underruns,d->underruns?RED:MUTED);
    label_num(p,13,121,"LIMITS  ",ui->meter.clips,MUTED);
    text(p,x,59,d->preview?"BROWSER  /  STEREO":d->ndsp?"NDSP  /  STEREO":"NDSP  /  UNAVAILABLE",d->ndsp||d->preview?INK:RED);
    label_num(p,x,76,"FPS     ",d->fps,MUTED);
    if (d->free_kib==UINT32_MAX) text(p,x,91,"APP KiB n/a",MUTED);
    else label_num(p,x,91,"APP KiB ",d->free_kib,MUTED);
    label_num(p,x,106,"LIN KiB ",d->linear_kib,MUTED);
    text(p,x,121,d->preview?"WEBASSEMBLY":d->new3ds?(d->core2?"NEW 3DS / CORE 2": "NEW 3DS / CORE AUTO"):"NEW 3DS MODE OFF",MUTED);
    if (button(p,7,146,114,23,"PROJECT MANAGER",false)) {
        project_list(ui);
        open_page(p,PROJECTS);
    }
    if (button(p,p->w-76,146,69,23,"LOG TO SD",false))
        ui_message(ui,ui_platform_report()?"Diagnostics saved":"Could not write log");
    if (!d->preview) {
        if (button(p,124,146,p->w-203,23,"DIRECT WIFI",false))
            ui->midi_direct=true;
        if (button(p,7,172,105,23,ui->midi_endpoint[0] ? ui->midi_endpoint : "MIDI WI-FI IP",false))
            ui->midi_edit=true;
        if (button(p,115,172,81,23,ui->midi_state ? ui->midi_state : "MIDI OFF",false))
            ui->midi_toggle=true;
        if (button(p,199,172,p->w-206,23,ui->midi_by_channel ? "A1 B2 C3 D4" : "CURRENT PART",false)) {
            ui->midi_expression=(MidiExpression){0};
            ui->midi_by_channel=!ui->midi_by_channel;
        }
        if (ui->status_frames) fit(p,8,198,p->w-16,ui->status,MUTED,false);
        else if (ui->midi_detail && *ui->midi_detail) fit(p,8,198,p->w-16,ui->midi_detail,MUTED,false);
        else {
            char summary[64];
            snprintf(summary,sizeof summary,"VOICES %u / %u / %u / %u    CPU AVG %u%%",
                     ui->meter.voices[0],ui->meter.voices[1],ui->meter.voices[2],ui->meter.voices[3],
                     d->average_us*100u/11610u);
            fit(p,8,198,p->w-16,summary,MUTED,false);
        }
        return;
    }
    char voices[48];
    snprintf(voices,sizeof voices,"VOICES   A %u   B %u   C %u   D %u",
             ui->meter.voices[0],ui->meter.voices[1],ui->meter.voices[2],ui->meter.voices[3]);
    text(p,8,174,voices,INK);
    if (ui->status_frames) text(p,8,190,ui->status,MUTED);
    else {
        char load[65];
        snprintf(load,sizeof load,"AVG %u%%  /  PEAK %u%%   |   11.61 ms",
                 d->average_us*100u/11610u,d->max_us*100u/11610u);
        text(p,8,190,load,MUTED);
    }
}

#include "ui_workflows.inc"
#include "ui_performance.inc"

static void panel(Panel *p)
{
    rect(p,0,0,p->w,240,BG);
    if (p->touch && p->ui->modal!=MODAL_NONE) { modal_panel(p); return; }
    const Page page=p->view->page;
    const View *view=p->view;
    if (!(p->touch && page==SOUND)) {
        header(p);
        footer(p);
    }
    if (p->consumed && (p->view->page!=page || bottom(p->ui)!=view) && p->pass!=DRAW) return;
    switch (p->view->page) {
    case PLAY: performance(p); break;
    case SOUND: sound(p); break;
    case STEP: sequence(p,false); break;
    case DRUM: sequence(p,true); break;
    case MIX: mixer(p); break;
    case KEYS: keys(p); break;
    case CHORD: chord(p); break;
    case SYS: diagnostics(p); break;
    case PATTERN: patterns(p); break;
    case BROWSER: browser(p); break;
    case ARRANGE: arrangement(p); break;
    case PROJECTS: project_panel(p); break;
    case XY: xy_pad(p); break;
    case BUILD_CHORDS: custom_chords(p,true); break;
    case CUSTOM_CHORDS: custom_chords(p,false); break;
    }
}

static void draw_screen(Ui *ui,int width,bool lower,float disparity)
{
    View *v=&ui->view[(lower?1:0) ^ ui->swap];
    Panel p={ui,v,width,0,0,colors[ui->selected],DRAW,false,lower,disparity};
    if (!lower && bottom(ui)->page==BUILD_CHORDS) {
        View summary={.page=BUILD_CHORDS};
        p.view=&summary;
        rect(&p,0,0,width,240,BG);
        header(&p);
        chord_summary(&p);
    } else if (ui_panorama_visible(ui,lower)) panorama(&p);
    else panel(&p);
}

void ui_draw(Ui *ui,int width,bool lower)
{
    draw_screen(ui,width,lower,0.0f);
}

void ui_draw_eye(Ui *ui,int width,float disparity)
{
    draw_screen(ui,width,false,disparity);
}

void ui_touch(Ui *ui,int x,int y,bool drag)
{
    if (drag && (!ui->touch_down || ui->touch_blocked)) return;
    if (!drag) {
        ui->touch_down=true;
        ui->touch_blocked=false;
        ui->touch_origin_y=y;
    }
    View *view=bottom(ui);
    if (ui_panorama_visible(ui,true)) return;
    if (drag && ui->modal==MODAL_NONE && view->page==SOUND && (y>=SOUND_KEYS_Y)!=(ui->touch_origin_y>=SOUND_KEYS_Y)) return;
    const Page page=view->page;
    const Modal modal=ui->modal;
    ui->handling_touch=true;
    panel(&(Panel){ui,view,320,x,y,colors[ui->selected],drag?DRAG:PRESS,false,true,0});
    ui->handling_touch=false;
    if (view!=bottom(ui) || page!=bottom(ui)->page || modal!=ui->modal)
        ui->touch_blocked=true;
}

void ui_touch_up(Ui *ui)
{
    ui->touch_down=ui->touch_blocked=false;
    if (ui->touch_output) { ui->touch_output=false; ui_release(ui); }
}

static void cell_key(Ui *ui,View *v,bool erase)
{
    bool drums=v->page==DRUM;
    const int index=drums?drum_part(ui):ui->selected;
    if (index<0 || (!drums && part(ui)->engine==DRUM_X)) return;
    Part *track=&current(ui)->part[index];
    const int s=v->bar*16+v->cursor,r=bound(v->row,0,7);
    const int pitch=v->scroll+7-r;
    uint8_t *cell=drums?&track->hits[s][r]:&track->notes[s][pitch];
    if (s>=current(ui)->length) return;
    const bool existing=*cell || (!drums && arp_cell_velocity(track,s,pitch));
    *cell=erase||existing?0:ui->velocity;
    if (!drums) {
        track->duration[s][pitch]=0;
        if (existing) arp_cell_set(track,s,pitch,0);
    }
    if (*cell) {
        int n=drums?60+r:BASE_NOTE+pitch;
        if (!drums) track->gates[s]=ui->gate;
        note(ui,index,&n,1,false);
    }
    sequence_cell_changed(ui,index,s,drums?r:pitch,drums,0);
}

static int wrap(int value,int count)
{
    return (value%count+count)%count;
}

static void step_track(Ui *ui,View *view,int d)
{
    int visible=view->page==DRUM ? drum_part(ui) : ui->selected;
    select_part(ui,wrap((visible<0 ? ui->selected : visible)+d,PARTS));
    if (view->page==STEP || view->page==DRUM)
        view->page=part(ui)->engine==DRUM_X ? DRUM : STEP;
}

static void switch_tab(Ui *ui,View *view,int d)
{
    Page from=view->page==BROWSER ? view->back : view->page;
    if (from==XY) from=KEYS;
    if (from==BUILD_CHORDS || from==CUSTOM_CHORDS) from=CHORD;
    if (from==PROJECTS) from=SYS;
    if (from>SYS) from=PLAY;
    if (view->page==SOUND || (view->page==BROWSER && view->back==SOUND)) {
        release_now(ui);
        ui->hold=false;
    }
    Panel panel={.ui=ui,.view=view};
    open_page(&panel,(Page)wrap((int)from+d,TAB_COUNT));
}

static void move_sound(Ui *ui,View *view,int dx,int dy)
{
    if (dy<0) {
        if (!view->sound_focus && view->row>=2) view->row-=2;
        else view->sound_focus=bound(view->sound_focus+1,0,2);
    } else if (dy>0) {
        if (view->sound_focus) view->sound_focus--;
        else {
            int next=2+view->row%2;
            if (dsp_param(part(ui)->engine,view->group,view->bank,next,view->lane).name)
                view->row=next;
        }
    }
    if (!dx) return;
    if (!view->sound_focus) {
        int next=view->row/2*2+bound(view->row%2+dx,0,1);
        if (dsp_param(part(ui)->engine,view->group,view->bank,next,view->lane).name) view->row=next;
    } else if (view->sound_focus==1) {
        if (part(ui)->engine==DRUM_X) view->lane=wrap(view->lane+dx,LANES);
        else view->bank=wrap(view->bank+dx,dsp_groups(ANALOG,view->group));
        view->row=0;
    } else if (part(ui)->engine==DRUM_X) {
        view->bank=bound(view->bank+dx,0,1);
        view->row=0;
    } else {
        view->group=wrap(view->group+dx,6);
        view->bank=view->row=0;
    }
}

static void move_grid(Ui *ui,View *view,int dx,int dy)
{
    const int length=current(ui)->length;
    int step=bound(view->bar*16+view->cursor+dx,0,length-1);
    view->bar=step/16;
    view->cursor=step%16;
    int next=view->row+dy;
    if (view->page==STEP && (next<0 || next>7))
        view->scroll=bound(view->scroll-dy,0,NOTES-8);
    view->row=bound(next,0,7);
}

static void move_mixer(Ui *ui,View *view,int dx,int dy)
{
    if (view->mix_column==MIX_MASTER) {
        if (dy>0) view->mix_column=0;
    } else if (dy<0 && ui->selected==0) {
        view->mix_column=MIX_MASTER;
    } else {
        select_part(ui,bound(ui->selected+dy,0,PARTS-1));
        view->mix_column=bound(view->mix_column+dx,0,view->mix_mode?2:3);
    }
}

static void ui_adjust(Ui *ui,int step)
{
    View *v=bottom(ui);
    Panel panel={.ui=ui,.view=v};
    const int d=step>0 ? 1 : -1;
    switch (v->page) {
    case SOUND:
        if (v->sound_focus) move_sound(ui,v,d,0);
        else output_param(&panel,v->row,step);
        return;
    case PLAY: {
        int bpm=bound(ui->song->bpm+step,40,240);
        if (bpm==ui->song->bpm) return;
        ui->song->bpm=bpm;
        clock_changed(ui);
        return;
    }
    case STEP: case DRUM: {
        const int track=v->page==DRUM ? drum_part(ui) : ui->selected;
        if (track<0 || (v->page==STEP && part(ui)->engine!=ANALOG)) return;
        Part *part=&current(ui)->part[track];
        int index=bound(v->bar*16+v->cursor,0,current(ui)->length-1);
        uint8_t *cell=v->page==DRUM ? &part->hits[index][v->row] :
            &part->notes[index][v->scroll+7-v->row];
        const int pitch=v->scroll+7-v->row;
        const int current_velocity=*cell || v->page==DRUM ? *cell : arp_cell_velocity(part,index,pitch);
        if (!current_velocity) {
            ui->velocity=bound(ui->velocity+step,1,127);
            return;
        }
        int velocity=bound(current_velocity+step,1,127);
        if (velocity==current_velocity) return;
        if (*cell) *cell=velocity;
        if (v->page==STEP) arp_cell_set(part,index,pitch,velocity);
        sequence_cell_changed(ui,track,index,v->page==DRUM?v->row:pitch,v->page==DRUM,velocity);
        return;
    }
    case MIX: {
        static const MixField fields[]={LEVEL,PAN,MUTE,SOLO};
        uint8_t *value;
        int max;
        if (v->mix_column==MIX_MASTER) {
            value=&ui->song->master; max=100;
        } else if (v->mix_mode) {
            value=&part(ui)->mix[CHORUS+v->mix_column]; max=127;
        } else {
            value=&part(ui)->mix[fields[v->mix_column]];
            max=v->mix_column>=2 ? 1 : 127;
        }
        int next=bound(*value+step,0,max);
        if (next==*value) return;
        *value=next;
        mixer_changed(ui);
        return;
    }
    case PATTERN: {
        int next=bound(ui->song->swing+step,0,50);
        if (next==ui->song->swing) return;
        ui->song->swing=next;
        clock_changed(ui);
        return;
    }
    case ARRANGE: section_value(ui,v->row,d); return;
    case CHORD: ui->chord_key=wrap(ui->chord_key+d,12); return;
    case SYS: ui->slot=bound(ui->slot+d,0,3); return;
    default: return;
    }
}

void ui_analog(Ui *ui,int direction,uint32_t now)
{
    if (ui->modal!=MODAL_NONE) { ui->analog_direction=0; return; }
    if (direction!=ui->analog_direction) {
        ui->analog_direction=direction;
        ui->analog_since=now;
        ui->analog_next=now+320;
        if (direction) ui_adjust(ui,direction);
    } else if (direction && (int32_t)(now-ui->analog_next)>=0) {
        uint32_t held=now-ui->analog_since;
        int step=held>=1250 ? 6 : held>=650 ? 3 : 1;
        ui_adjust(ui,direction*step);
        ui->analog_next=now+(held>=1250 ? 40 : held>=650 ? 65 : 90);
    }
}

static void handle_key(Ui *ui,Input input)
{
    View *v=bottom(ui);
    if (ui->touch_down && (input==INPUT_SWAP || input==INPUT_BACK || input==INPUT_TAB_PREV || input==INPUT_TAB_NEXT)) {
        if (ui->touch_output && !ui->touch_blocked) { ui->touch_output=false; ui_release(ui); }
        ui->touch_blocked=true;
    }
    if (ui->modal!=MODAL_NONE) {
        if (input==INPUT_PLAY && ui->modal==MODAL_COLOR) { play(ui,v->page); return; }
        if (input==INPUT_BACK) modal_cancel(ui);
        else if (ui->modal==MODAL_LENGTH) length_key(ui,input);
        else if (ui->modal==MODAL_COLOR) {
            const int dx=(input==INPUT_RIGHT)-(input==INPUT_LEFT);
            const int dy=(input==INPUT_DOWN)-(input==INPUT_UP);
            ui->color_choice=bound(ui->color_choice+dx+dy*4,0,PATTERN_COLORS-1);
            if (input==INPUT_OK) apply_color(ui);
        }
        else if (ui->modal==MODAL_TEXT) {
            if (input==INPUT_LEFT || input==INPUT_RIGHT)
                ui->caret=caret_shift(ui->entry,ui->caret,input==INPUT_LEFT?-1:1);
            if (input==INPUT_ERASE) text_erase(ui);
            if (input==INPUT_OK) text_finish(ui);
        }
        return;
    }
    switch(input) {
    case INPUT_PLAY: play(ui,v->page); return;
    case INPUT_SWAP: ui->swap=!ui->swap; return;
    case INPUT_BACK:
        if (v->page==BUILD_CHORDS) chord_change_page(ui,CUSTOM_CHORDS);
        else if (v->page==XY) { reset_xy(ui); v->page=KEYS; }
        else if (v->page==BROWSER) v->page=v->back;
        else if (v->page==SOUND) leave_sound(ui,v);
        else if (launcher_page(v->page) && v->page!=PATTERN) environment_page(ui,PATTERN);
        else open_page(&(Panel){.ui=ui,.view=v},PLAY);
        return;
    case INPUT_REC: toggle_rec(ui); return;
    case INPUT_TAB_PREV: switch_tab(ui,v,-1); return;
    case INPUT_TAB_NEXT: switch_tab(ui,v,1); return;
    case INPUT_PART_PREV: step_track(ui,v,-1); return;
    case INPUT_PART_NEXT: step_track(ui,v,1); return;
    case INPUT_DEC: ui_adjust(ui,-1); return;
    case INPUT_INC: ui_adjust(ui,1); return;
    default: break;
    }

    const int dx=(input==INPUT_RIGHT)-(input==INPUT_LEFT);
    const int dy=(input==INPUT_DOWN)-(input==INPUT_UP);
    switch (v->page) {
    case KEYS:
        if (dx) ui->key_cursor=bound(ui->key_cursor+dx,0,23);
        if (dy) shift_octave(ui,-dy);
        if (input==INPUT_OK) {
            int n=part(ui)->engine==DRUM_X?60+ui->key_cursor%LANES:ui->key_base+ui->key_cursor;
            key_press(ui,n,false,true);
        }
        break;
    case STEP: case DRUM:
        move_grid(ui,v,dx,dy);
        if (input==INPUT_OK || input==INPUT_ERASE) cell_key(ui,v,input==INPUT_ERASE);
        break;
    case SOUND:
        move_sound(ui,v,dx,dy);
        if (input==INPUT_OK) {
            open_presets(ui,v);
        }
        break;
    case MIX:
        move_mixer(ui,v,dx,dy);
        if (input==INPUT_OK && v->mix_column==MIX_MASTER) {
            v->mix_mode^=1;
            v->mix_column=0;
        } else if (input==INPUT_OK && !v->mix_mode && v->mix_column>=2) {
            part(ui)->mix[v->mix_column==2 ? MUTE : SOLO]^=1;
            mixer_changed(ui);
        }
        break;
    case PLAY:
        if (dx) select_part(ui,ui->selected/2*2+bound(ui->selected%2+dx,0,1));
        if (dy) select_part(ui,bound(ui->selected/2+dy,0,1)*2+ui->selected%2);
        if (input==INPUT_ERASE) open_page(&(Panel){.ui=ui,.view=v},PATTERN);
        if (input==INPUT_OK) open_page(&(Panel){.ui=ui,.view=v},KEYS);
        break;
    case PATTERN:
        if (dx || dy) ui->pattern_focus=bound(ui->pattern_focus+dx+dy*4,0,PATTERNS-1);
        if (input==INPUT_OK) launch_pattern(ui,ui->pattern_focus);
        if (input==INPUT_ERASE) {
            if (!ui->running && !ui->meter.playing) select_pattern(ui,ui->pattern_focus);
            open_length(ui);
        }
        break;
    case CHORD:
        if (dx) ui->chord_key=wrap(ui->chord_key+dx,12);
        if (dy) v->bank^=1;
        break;
    case PROJECTS:
        if (dx || dy) move_project(ui,dx ? dx : dy*2);
        if (input==INPUT_OK && (unsigned)ui->project_pick<PROJECT_SLOTS &&
            ui->projects[ui->project_pick][0])
            request_project(ui,PROJECT_OPEN,ui->project_pick);
        break;
    case ARRANGE:
        if (ui->song->sections) {
            if (dx || dy) section_focus(ui,ui->section_pick+dx+dy*6);
        } else {
            if (dx || dy) ui->pattern_focus=bound(ui->pattern_focus+dx+dy*4,0,PATTERNS-1);
            if (input==INPUT_OK) section_add(ui,false);
        }
        break;
    case BUILD_CHORDS: case CUSTOM_CHORDS: {
        int at=v->page==BUILD_CHORDS ? ui->chord_pick : v->cursor;
        if (dx || dy) {
            at=bound(at+dx+dy*4,0,CHORD_PADS-1);
            if (v->page==BUILD_CHORDS) chord_select(ui,at); else v->cursor=at;
        }
        if (input==INPUT_OK && v->page==CUSTOM_CHORDS) play_chord(ui,at);
        break;
    }
    case SYS:
        if (input==INPUT_OK) { project_list(ui); environment_page(ui,PROJECTS); }
        break;
    default: break;
    }
}

void ui_key(Ui *ui,Input input)
{
    ui->handling_ok=input==INPUT_OK;
    handle_key(ui,input);
    ui->handling_ok=false;
}

void ui_release_key(Ui *ui,Input input)
{
    if (input==INPUT_OK && ui->key_output) { ui->key_output=false; ui_release(ui); }
}
