/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Song song, saved;
static Pattern pattern;
static Ui ui;
static unsigned notifications, edits[EDIT_PATTERN+1];

void ui_platform_song(void) { notifications++; }
void ui_platform_edit(SongEdit edit,int pattern,int track)
{ assert((unsigned)pattern<PATTERNS && (unsigned)track<PARTS); edits[edit]++; }
static unsigned note_notifications, note_ons, launch_notifications;
static Player *live_player;
void ui_platform_record(bool armed,uint32_t project)
{ if (live_player) player_record(live_player,armed,project); }
void ui_platform_note_edits(const RecordedNote *notes,unsigned count)
{ (void)notes; note_notifications+=count; }
void ui_platform_arp_edit(const RecordedArp *event) { (void)event; }
static unsigned mixer_notifications;
void ui_platform_mixer(void) { mixer_notifications++; }
void ui_platform_panic(void) {}
void ui_platform_queue(int pattern) { launch_notifications++; if (live_player) player_queue_pattern(live_player,pattern); }
void ui_platform_play(bool play) { if (live_player) player_play(live_player,play); }
void ui_platform_note_from(NoteSource from,int part,int note,int velocity)
{ if (velocity) note_ons++; if (live_player) player_note_from(live_player,from,part,note,velocity); }
void ui_platform_xy(int part,int cutoff,int reso) { (void)part; (void)cutoff; (void)reso; }
bool ui_platform_store(int slot,bool write) { (void)slot; (void)write; return false; }
bool ui_platform_rename_project(int slot,const char *name) { (void)slot; (void)name; return false; }
static bool list_projects;
void ui_platform_project_list(char names[PROJECT_SLOTS][NAME_BYTES])
{
    if (!list_projects) return;
    const int slots[]={4,9,11,20,29,33,40,47,55,62};
    for (unsigned i=0;i<sizeof slots/sizeof slots[0];i++)
        snprintf(names[slots[i]],NAME_BYTES,"Saved %02u",i+1);
}
bool ui_platform_preset(Engine engine,int slot,Preset *preset,bool write)
{ (void)engine; (void)slot; (void)preset; (void)write; return false; }
bool ui_platform_report(void) { return false; }

typedef struct { int x,y,w,h; uint32_t color; } Rect;
static Rect flat[4096], left[4096], right[4096];
static Rect *rects;
static unsigned drawn;
static int titles, names, project_cards;
void gfx_rect(int x,int y,int w,int h,uint32_t color)
{
    assert(drawn<sizeof flat/sizeof flat[0]);
    if (rects) rects[drawn++]=(Rect){x,y,w,h,color};
}
void gfx_text(int x,int y,const char *value,uint32_t color)
{
    (void)x; (void)y; (void)color;
    if (!strcmp(value,"NAME")) names++;
    if (!strncmp(value,"Saved ",6)) project_cards++;
    if (!strcmp(value,"SAVE PRESET") || !strcmp(value,"SAVE PROJECT")) titles++;
}
void gfx_fit(int x,int y,int w,const char *value,uint32_t color,bool centered)
{ (void)w; (void)centered; gfx_text(x,y,value,color); }
void gfx_logo(int x,int y) { (void)x; (void)y; }

static void pattern_test(void)
{
    song_new(&song,"Pattern tests");
    pattern=song.pattern[0];
    assert(!pattern_has_events(&pattern,0,STEPS));
    assert(pattern_resize(&pattern,32,false) && pattern.length==32);
    assert(!pattern_has_events(&pattern,0,STEPS));
    Pattern *p=&song.pattern[0];
    p->part[0].notes[0][48]=110;
    p->part[0].notes[0][55]=72;
    p->part[0].gates[0]=16;
    p->part[3].hits[15][7]=101;
    p->part[2].notes[18][90]=11;  /* Hidden legacy data outside the old length. */
    assert(pattern_has_events(p,0,16));
    pattern=*p;
    assert(pattern_resize(&pattern,32,false));
    assert(pattern.part[0].notes[0][55]==72 && pattern.part[3].hits[15][7]==101);
    assert(!pattern_has_events(&pattern,16,64) && pattern.part[2].gates[18]==13);
    for (int original=16;original<STEPS;original+=16) {
        p->length=original;
        for (int next=original+16;next<=STEPS;next+=16) {
            pattern=*p;
            assert(pattern_resize(&pattern,next,true));
            for (int step=original;step<next;step++) {
                const int src=step%original;
                for (int t=0;t<PARTS;t++) {
                    const Part *a=&pattern.part[t], *b=&p->part[t];
                    assert(!memcmp(a->notes[step],b->notes[src],sizeof a->notes[step]));
                    assert(!memcmp(a->hits[step],b->hits[src],sizeof a->hits[step]));
                    assert(a->gates[step]==b->gates[src]);
                }
            }
            pattern.part[0].notes[original][48]=0;
            assert(pattern.part[0].notes[0][48]==110);
        }
    }
    *p=pattern;
    const int length=p->length;
    assert(!pattern_resize(p,65,true) && !memcmp(p,&pattern,sizeof *p));
    assert(length==STEPS && pattern_resize(p,16,false) && !pattern_has_events(p,16,STEPS));
    assert(pattern_resize(p,64,false) && !pattern_has_events(p,16,STEPS));

    p->length=16;
    song.bpm=120;
    song.sections=2;
    song.section[0]=(Section){.pattern=0,.repeats=4};
    song.section[1]=(Section){.pattern=1,.repeats=2,.bpm=60};
    unsigned steps;
    assert(song_duration_ms(&song,&steps)==16000 && steps==96);
    assert(pattern_resize(p,64,true));
    assert(song_duration_ms(&song,&steps)==40000 && steps==288);
    assert(song_valid(&song));
    puts("Pattern copy: all 16-step increments through 128, independent notes, polyphony, drum velocities, gates, shrink, and Song duration.");
}

static void ui_test(void)
{
    song_init(&song);
    ui_init(&ui,&song);
    assert(ui.view[0].page==PLAY && ui.view[1].page==PLAY);
    ui_key(&ui,INPUT_ERASE);
    assert(ui.view[1].page==PATTERN);
    ui.running=true;
    ui_key(&ui,INPUT_ERASE);
    assert(ui.modal==MODAL_NONE);
    ui.running=false;
    ui_key(&ui,INPUT_ERASE);
    assert(ui.modal==MODAL_LENGTH);
    memcpy(&pattern,&song.pattern[0],sizeof pattern);
    ui_key(&ui,INPUT_RIGHT);
    ui_key(&ui,INPUT_BACK);
    assert(ui.modal==MODAL_NONE && !memcmp(&pattern,&song.pattern[0],sizeof pattern));
    ui_key(&ui,INPUT_ERASE);
    for (int i=0;i<5;i++) ui_key(&ui,INPUT_RIGHT);
    ui_key(&ui,INPUT_DOWN);
    ui_key(&ui,INPUT_OK);
    assert(song.pattern[0].length==128 && notifications==0 && edits[EDIT_PATTERN]==1 && ui.dirty);
    ui_key(&ui,INPUT_ERASE);
    assert(ui.modal==MODAL_LENGTH && ui.length_target==16);
    ui_key(&ui,INPUT_BACK);
    assert(song.pattern[0].length==128);

    ui.modal=MODAL_TEXT;
    const TextAction actions[]={TEXT_SAVE,TEXT_PRESET};
    for (unsigned t=0;t<sizeof actions/sizeof actions[0];t++) {
        for (int width=320;width<=400;width+=80) {
            titles=names=0;
            ui.text_action=actions[t];
            ui_draw(&ui,width,true);
            assert(titles==1 && names==0);
        }
    }
    puts("C3 input: length from PLAY with Y/A, D-pad repeat, cancel, playback guard and save title at both widths.");
}

static void stereo_test(void)
{
    ui_init(&ui,&song);
    ui.view[0].page=ui.view[1].page=PLAY;
    ui.meter.scope.scale=1000;
    for (int f=0;f<SCOPE_TRAILS;f++) {
        for (int i=0;i<SCOPE_SIZE;i++) ui.meter.scope.samples[i]=(i%10)*170-765+f;
        ui.meter.chunks+=128;
        ui_tick(&ui);
    }
    const unsigned head=ui.trail_head;
    assert(ui.trail_count==8 && ui_panorama_visible(&ui,false));
    rects=flat; drawn=0;
    ui_draw_eye(&ui,400,0.0f);
    const unsigned flat_count=drawn;
    for (int depth=2;depth<=4;depth+=2) {
        rects=left; drawn=0;
        ui_draw_eye(&ui,400,-depth);
        const unsigned n=drawn;
        rects=right; drawn=0;
        ui_draw_eye(&ui,400,depth);
        assert(n==drawn && n>flat_count && ui.trail_head==head);
        unsigned moved=0;
        for (unsigned i=0;i<n;i++) {
            const Rect a=left[i], b=right[i];
            assert(a.w==b.w && a.h==b.h && a.y==b.y && a.color==b.color);
            if (a.x==b.x) continue;
            assert(a.x>7 && b.x+b.w<393 && b.x-a.x>0 && b.x-a.x<=2*depth);
            assert(a.color!=0x8cd8ff);  /* The current waveform is on the screen plane. */
            moved++;
        }
        assert(moved>0);
    }
    rects=NULL;
    ui_key(&ui,INPUT_SWAP);
    assert(ui_panorama_visible(&ui,true) && !ui_panorama_visible(&ui,false));
    ui_key(&ui,INPUT_SWAP);
    assert(!ui_panorama_visible(&ui,true) && ui_panorama_visible(&ui,false));
    ui_key(&ui,INPUT_TAB_NEXT);
    assert(!ui_panorama_visible(&ui,true) && !ui_panorama_visible(&ui,false));
    puts("Stereo drawing: zero/mid/max, clipping, single audio snapshot and SELECT.");
}

static void recording_test(void)
{
    song_new(&song,"Recording test");
    song.chord[0]=(ChordPad){.count=3,.note={48,52,67},.velocity={95,90,88}};
    ui_init(&ui,&song);
    ui.view[1].page=CUSTOM_CHORDS;
    ui.running=ui.rec=ui.hold=true;
    ui.meter.playing=true;
    ui.meter.step=4;
    ui.meter.record_step=5;
    ui.meter.record_ticks=4*NOTE_TICKS+13;
    const unsigned full_before=notifications, note_before=note_notifications;
    ui_key(&ui,INPUT_OK);
    ui_release_key(&ui,INPUT_OK);
    assert(ui.recording_notes);
    ui.meter.record_ticks+=80;
    ui_key(&ui,INPUT_REC);
    assert(!ui.recording_notes);
    assert(notifications==full_before && note_notifications==note_before+6);
    Part *part=&song.pattern[0].part[0];
    assert(!part->notes[4][48]);
    for (int i=0;i<3;i++) {
        int note=song.chord[0].note[i];
        assert(part->notes[5][note]==song.chord[0].velocity[i]);
        assert(part->duration[5][note]==80);
        assert(!part->notes[6][note]);
    }
    assert(pattern_resize(&song.pattern[0],32,true));
    assert(part->duration[21][67]==80);
    char path[]="/tmp/pocket-record-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0);
    close(fd);
    unlink(path);
    assert(song_save(&song,path) && song_load(&saved,path));
    unlink(path);
    assert(saved.pattern[0].part[0].duration[5][67]==80);

    song.bpm=120;
    song.swing=25;
    static Player player;
    int16_t pcm[QUANTUM*2];
    player_init(&player,&song);
    player_play(&player,true);
    bool rounded=false, held_on_later_step=false, released=false;
    for (int i=0;i<8000 && !released;i++) {
        player_render(&player,pcm,QUANTUM);
        if (player.meter.step==4 && player.meter.record_step==5) rounded=true;
        if (player.meter.step==8 && player.held[0][48] && player.held[0][52] && player.held[0][67])
            held_on_later_step=true;
        if (player.meter.step==10 && !player.held[0][48] && !player.held[0][52] && !player.held[0][67])
            released=true;
    }
    assert(rounded && held_on_later_step && released);
    assert(!player.held_tracks);
    puts("Live recording: nearest step with swing, HOLD duration, independent notes and save/load.");
}

static void arp_recording_test(void)
{
    song_new(&song,"Rendered arp");
    song.bpm=120;
    song.swing=20;
    song.chord[0]=(ChordPad){.count=3,.note={48,52,55},.velocity={68,91,104}};
    ui_init(&ui,&song);
    ui.view[1].page=CUSTOM_CHORDS;
    Pattern *pattern=&song.pattern[0];
    Part *part=&pattern->part[0];
    /* A legacy note should not enter the running arp during the live take. */
    part->notes[0][72]=100;
    part->duration[0][72]=80;
    dsp_set(part,pattern,4,2,0,0,1);   /* Up */
    dsp_set(part,pattern,4,2,1,0,6);   /* 1/32 triplet */
    dsp_set(part,pattern,4,2,3,0,80);  /* Gate */
    static Player player;
    int16_t pcm[QUANTUM*2];
    player_init(&player,&song);
    live_player=&player;
    ui_key(&ui,INPUT_PLAY);
    ui_key(&ui,INPUT_REC);
    const unsigned full_before=notifications, note_before=note_notifications;
    ui_touch(&ui,18,90,false);
    for (int i=0;i<1600;i++) {
        player_render(&player,pcm,QUANTUM);
        for (unsigned n=0;n<player.recorded_count;n++) ui_recorded_arp(&ui,&player.recorded[n]);
        player.recorded_count=0;
    }
    ui_release(&ui);
    player_render(&player,pcm,QUANTUM);
    for (unsigned n=0;n<player.recorded_count;n++) ui_recorded_arp(&ui,&player.recorded[n]);
    player.recorded_count=0;
    ui_key(&ui,INPUT_REC);
    ui_key(&ui,INPUT_PLAY);
    live_player=NULL;
    assert(notifications==full_before && note_notifications==note_before);
    assert(part->arp_count>10 && part->notes[0][72] && !part->notes[0][48]);
    assert(part->arp[0].tick==0 && part->arp[0].pitch==48);
    assert(part->arp[1].pitch==52 && part->arp[1].velocity==91 && part->arp[1].tick>0 &&
           part->arp[1].tick<ARP_TICKS);
    assert(part->arp[2].pitch==55 && part->arp[2].velocity==104);
    assert(part->arp[0].duration>0 && part->arp[0].duration<part->arp[1].tick);
    assert(arp_cell_velocity(part,0,48)==68);
    assert(arp_cell_velocity(part,0,52)==91);
    assert(arp_note_put(part,(ArpNote){16,8,48,77})); /* Another C in the same step. */
    assert(arp_cell_velocity(part,0,48)==68 && part->arp[1].tick==16);
    assert(pattern_resize(pattern,32,true) && pattern_has_events(pattern,16,32));
    unsigned repeat=arp_note_at(part,16*ARP_TICKS);
    assert(part->arp[repeat].tick==16*ARP_TICKS && part->arp[repeat+1].tick==16*ARP_TICKS+16);
    assert(pattern_resize(pattern,16,false) && !pattern_has_events(pattern,16,32));

    char path[]="/tmp/pocket-arp-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0);
    close(fd);
    unlink(path);
    assert(song_save(&song,path) && song_load(&saved,path));
    unlink(path);
    assert(saved.pattern[0].part[0].arp_count==part->arp_count);
    assert(!memcmp(saved.pattern[0].part[0].arp,part->arp,part->arp_count*sizeof part->arp[0]));

    /* Sequence playback must not feed the engine's arp again. */
    part->notes[0][72]=0;
    player_init(&player,&song);
    player_play(&player,true);
    bool sounded[3]={0};
    unsigned captured=0;
    player_record(&player,true,0);
    for (int i=0;i<1600;i++) {
        player_render(&player,pcm,QUANTUM);
        for (unsigned n=0;n<3;n++) sounded[n]|=player.arp_release[0][song.chord[0].note[n]]!=0;
        captured+=player.recorded_count;
    }
    assert(sounded[0] && sounded[1] && sounded[2] && !captured && !player.held_tracks);
    player_play(&player,false);
    assert(!player.arp_tracks);
    arp_cell_set(part,0,48,120);
    assert(arp_cell_velocity(part,0,48)==120);
    arp_cell_set(part,0,48,0);
    assert(!arp_cell_velocity(part,0,48) && arp_cell_velocity(part,0,52));
    puts("ARP REC: chord pads, fast triplets, sub-step timing, actual gates, direct playback and project round-trip.");
}

static void small_edits_test(void)
{
    song_new(&song,"Live edits");
    ui_init(&ui,&song);
    const unsigned full=notifications, notes=note_notifications, patches=edits[EDIT_PATCH];
    View *view=&ui.view[1];
    Pattern *pattern=&song.pattern[0];
    Part *lead=&pattern->part[0];

    view->page=SOUND;
    view->group=1;
    ui_touch(&ui,115,110,false);
    ui_touch(&ui,55,110,true);
    ui_touch(&ui,205,110,false);
    ui_analog(&ui,1,10);
    ui_analog(&ui,0,11);
    assert(edits[EDIT_PATCH]>=patches+3);
    view->group=5;
    ui_touch(&ui,112,110,false);
    assert(edits[EDIT_EFFECTS]==1);
    ui.selected=3;
    view->bank=1;
    const unsigned drum_edits=edits[EDIT_PATCH];
    ui_touch(&ui,115,110,false);
    assert(edits[EDIT_PATCH]==drum_edits+1);

    ui.selected=0;
    view->page=STEP;
    ui_touch(&ui,56,91,false);
    assert(note_notifications==notes+1 && lead->notes[0][50]);
    ui_analog(&ui,1,20);
    ui_analog(&ui,0,21);
    assert(note_notifications==notes+2 && lead->notes[0][50]==97);
    view->page=DRUM;
    ui_touch(&ui,56,91,false);
    assert(note_notifications==notes+3 && pattern->part[3].hits[0][0]);
    view->page=PLAY;
    ui_touch(&ui,186,40,false);
    assert(edits[EDIT_CLOCK]==1 && song.bpm==115);
    view->page=PATTERN;
    ui_touch(&ui,283,204,false);
    assert(edits[EDIT_CLOCK]==2 && song.swing);
    view->page=ARRANGE;
    ui_touch(&ui,100,188,false);
    assert(edits[EDIT_ARRANGEMENT]==1 && song.sections==1);
    assert(notifications==full);

    saved=song;
    static Player player;
    int16_t pcm[QUANTUM*2];
    player_init(&player,&saved);
    player_play(&player,true);
    player_note(&player,0,60,100);
    player_render(&player,pcm,QUANTUM);
    const unsigned elapsed=player.elapsed_steps;
    player_xy(&player,0,80,45);
    dsp_set(lead,pattern,1,0,0,0,105);
    song_copy_edit(&saved,&song,EDIT_PATCH,0,0);
    player_apply_edit(&player,false,1,false);
    player_render(&player,pcm,QUANTUM);
    assert(player.live[0][60] && player.held[0][50] && player.playing &&
           player.elapsed_steps==elapsed && player.xy_part==0);
    assert(dsp_value(&saved.pattern[0].part[0],&saved.pattern[0],1,0,0,0)==105);
    song.bpm=150;
    song.swing=17;
    song.selected=1;
    song_copy_edit(&saved,&song,EDIT_CLOCK,0,0);
    player_apply_edit(&player,true,0,false);
    assert(player.bpm==150 && player.pattern==0 && player.playing);
    player_play(&player,false);
    assert(player.pattern==1);
    puts("Small edits: touch/analog synth, FX, drum/step, tempo, swing and arrangement without whole-project updates.");
}

static void mixer_test(void)
{
    song_init(&song);
    ui_init(&ui,&song);
    ui.view[1].page=MIX;
    const unsigned full_updates=notifications;
    const unsigned mixer_updates=mixer_notifications;
    ui_touch(&ui,65,95,false);
    ui_touch(&ui,106,95,true);
    ui_touch(&ui,96,66,false);
    ui_touch(&ui,67,107,false);
    ui_touch(&ui,173,107,false);
    ui_touch(&ui,266,107,false);
    ui_touch(&ui,197,67,false);
    assert(mixer_notifications>=mixer_updates+6 && notifications==full_updates);
    assert(ui.dirty);

    static Player player;
    static int16_t samples[512*2];
    saved=song;
    song.pattern[0].part[0].duration[0][45]=80;
    saved.pattern[0].part[0].duration[0][45]=80;
    player_init(&player,&saved);
    player_play(&player,true);
    MixerState mix;
    for (int i=0;i<1536;i++) {
        song.master=40+i%55;
        song.pattern[0].part[0].mix[CHORUS]=i%128;
        song.pattern[0].part[0].mix[DELAY]=(2*i)%128;
        song.pattern[0].part[0].mix[REVERB]=(3*i)%128;
        song.pattern[1].part[3].mix[LEVEL]=i%128;
        song_read_mixer(&mix,&song);
        song_write_mixer(&saved,&mix);
        player_apply_mix(&player);
        player_render(&player,samples,512);
        assert(player.playing && saved.pattern[0].part[0].duration[0][45]==80);
    }
    assert(saved.master==song.master && saved.pattern[1].part[3].mix[LEVEL]==song.pattern[1].part[3].mix[LEVEL]);
    printf("Live mixer: %zu B instead of %zu B per edit, 1536 consecutive updates.\n",
           sizeof(MixerState),sizeof(Song));
}

static void tap(Ui *ui,int x,int y)
{
    ui_touch(ui,x,y,false);
    ui_touch_up(ui);
}

static void launcher_test(void)
{
    song_init(&song);
    song.song_mode=1;
    ui_init(&ui,&song);
    assert(!song.song_mode && ui.view[0].page==PLAY && ui.view[1].page==PLAY);
    assert(song.pattern_color[0]==1 && song.pattern_color[1]==2 && !song.pattern_color[2]);
    const unsigned launches=launch_notifications;
    const unsigned ons=note_ons;
    ui_touch(&ui,55,224,false); /* The tab occupies the new keyboard's coordinates. */
    assert(ui.view[1].page==SOUND && ui.touch_blocked);
    ui_touch(&ui,63,219,true);
    ui_touch(&ui,67,217,true);
    ui_touch_up(&ui);
    assert(note_ons==ons);
    tap(&ui,62,221);
    assert(note_ons==ons+1 && !ui.nlive);
    ui_key(&ui,INPUT_BACK);
    tap(&ui,247,40);
    assert(ui.view[1].page==PATTERN);

    assert(pattern_resize(&song.pattern[0],128,true));
    song.bpm=240;
    static Player player;
    int16_t pcm[512*2];
    player_init(&player,&song);
    live_player=&player;
    ui_key(&ui,INPUT_PLAY);
    player_render(&player,pcm,512);
    ui.meter=player.meter;
    ui_tick(&ui);
    tap(&ui,92,85);
    assert(ui.launch_target==1 && player.queued_pattern==1);
    tap(&ui,167,85);
    assert(ui.launch_target==2 && player.queued_pattern==2);
    tap(&ui,167,85);
    assert(ui.launch_target<0 && player.queued_pattern<0);
    tap(&ui,92,85);
    tap(&ui,22,85);
    assert(ui.launch_target<0 && player.queued_pattern<0);
    tap(&ui,92,85);
    assert(ui.launch_target==1);
    tap(&ui,206,186);
    assert(ui.modal==MODAL_COLOR);
    tap(&ui,166,105);
    tap(&ui,70,192);
    assert(song.pattern_color[1]==2 && ui.launch_target==1);
    tap(&ui,206,186);
    tap(&ui,166,105);
    tap(&ui,247,192);
    assert(song.pattern_color[1]==3 && ui.launch_target==1 && player.queued_pattern==1);
    assert(launch_notifications==launches+6 && player.playing);
    for (int i=0;i<1200 && player.meter.step<127;i++) player_render(&player,pcm,512);
    assert(player.meter.active==0 && player.meter.step==127 && player.meter.queued==1);
    for (int i=0;i<16 && player.meter.active==0;i++) player_render(&player,pcm,512);
    assert(player.meter.active==1 && player.meter.queued==-1);
    ui.meter=player.meter;
    ui_tick(&ui);
    assert(ui.launch_target==-1);
    tap(&ui,17,85);
    assert(player.queued_pattern==0);
    ui_key(&ui,INPUT_PLAY);
    assert(!player.playing && player.queued_pattern<0);
    live_player=NULL;
    ui.meter=player.meter;
    ui.meter.playing=false;

    ui_key(&ui,INPUT_RIGHT);
    tap(&ui,143,186); tap(&ui,143,186); /* COPY and confirm P02 to P03. */
    assert(song.pattern_color[2]==3 && song.pattern[2].part[0].notes[0][45]);
    tap(&ui,156,63);
    assert(ui.view[0].page==ARRANGE && ui.view[1].page==ARRANGE);
    tap(&ui,18,86);
    tap(&ui,48,188);
    assert(song.sections==1 && song.section[0].pattern==0);
    for (int i=0;i<13;i++) tap(&ui,80,173);
    assert(song.sections==14 && ui.section_pick==13 && ui.arrange_first==12);
    ui_key(&ui,INPUT_UP);
    assert(ui.section_pick==7 && ui.arrange_first==0);
    ui_key(&ui,INPUT_SWAP);
    ui_key(&ui,INPUT_DOWN);
    assert(ui.section_pick==13 && ui.arrange_first==12 && ui.swap);
    tap(&ui,15,87);
    assert(ui.section_pick==12);
    assert(launch_notifications==launches+7);

    char path[]="/tmp/pocket-c4-XXXXXX";
    const int fd=mkstemp(path);
    assert(fd>=0);
    close(fd);
    unlink(path);
    assert(song_save(&song,path) && song_load(&saved,path));
    unlink(path);
    assert(saved.pattern[0].length==128 && saved.pattern_color[1]==3 && saved.pattern_color[2]==3);
    puts("C4 launcher: queue/replace/cancel/STOP, 128-step playback, colors, copy, arrangement, swap and touch isolation.");
}

static void song_workflow_test(void)
{
    song_init(&song);
    song.bpm=240;
    song.sections=3;
    song.section[0]=(Section){.pattern=1,.repeats=2};
    song.section[1]=(Section){.pattern=0,.repeats=1};
    song.section[2]=(Section){.pattern=1,.repeats=1};
    assert(pattern_resize(&song.pattern[0],16,false));
    assert(pattern_resize(&song.pattern[1],16,false));
    ui_init(&ui,&song);
    tap(&ui,253,225); /* SONG tab opens PATTERNS. */
    assert(ui.view[1].page==PATTERN);
    tap(&ui,150,64);
    assert(ui.view[1].page==ARRANGE);
    tap(&ui,92,195);
    assert(ui.section_pick==1);
    tap(&ui,92,195);
    assert(ui.section_pick==2);
    tap(&ui,29,195);
    assert(ui.section_pick==1);

    static Player player;
    int16_t pcm[512*2];
    player_init(&player,&song);
    live_player=&player;
    tap(&ui,25,39);
    assert(player.playing && player.arranging && player.pattern==1 && player.section==0);
    bool repeated=false, next=false, last=false, returned=false;
    tap(&ui,157,224);
    assert(ui.view[1].page==MIX);
    for (int i=0;i<420 && player.playing;i++) {
        player_render(&player,pcm,512);
        if (player.section==0 && player.repeat==1) repeated=true;
        if (player.section==1) { assert(repeated && player.pattern==0); next=true; }
        if (player.section==2) { assert(next && player.pattern==1); last=true; }
        ui.meter=player.meter;
        ui_tick(&ui);
        if (next && !returned) {
            uint32_t frames=player.song_frames;
            tap(&ui,253,225);
            assert(ui.view[0].page==ARRANGE && ui.view[1].page==ARRANGE && ui.section_pick==1);
            assert(player.playing && player.arranging && player.song_frames==frames);
            returned=true;
        }
    }
    assert(repeated && next && last && returned && !player.playing && !ui.running);
    tap(&ui,157,224);
    tap(&ui,253,225);
    assert(ui.view[1].page==ARRANGE);
    tap(&ui,43,64);
    ui_key(&ui,INPUT_PLAY);
    assert(player.playing && !player.arranging);
    player_render(&player,pcm,512);
    ui.meter=player.meter;
    ui_tick(&ui);
    tap(&ui,150,64);
    assert(ui.view[1].page==ARRANGE);
    tap(&ui,157,224);
    tap(&ui,253,225);
    assert(ui.view[0].page==PATTERN && ui.view[1].page==PATTERN && player.playing);
    ui_key(&ui,INPUT_PLAY);
    live_player=NULL;

    list_projects=true;
    tap(&ui,259,63);
    assert(ui.view[1].page==PROJECTS && ui.project_pick==4);
    project_cards=0;
    ui_draw(&ui,320,true);
    assert(project_cards==8);
    tap(&ui,45,174);
    assert(ui.project_page==1 && ui.project_pick==55);
    project_cards=0;
    ui_draw(&ui,320,true);
    assert(project_cards==2);
    ui_key(&ui,INPUT_RIGHT);
    assert(ui.project_pick==62);
    tap(&ui,18,174);
    assert(ui.project_page==0 && ui.project_pick==4);
    list_projects=false;
    puts("C4.2: SONG returns to the playing mode without restarting transport, or the last workspace while stopped.");
}

static void midi_recording_test(void)
{
    static Player player;
    song_new(&song,"External MIDI");
    ui_init(&ui,&song);
    assert(ui.midi_by_channel);
    ui.midi_by_channel=false; /* explicit CURRENT PART test below */
    player_init(&player,&song);
    live_player=&player;
    ui.running=ui.meter.playing=true;
    ui.meter.record_pattern=0;
    ui.meter.record_step=3;
    ui.meter.record_ticks=50;
    ui.rec=true;
    player_note_from(&player,NOTE_KEYS,0,60,65);
    ui_midi_event(&ui,0x90,60,103);
    ui_midi_event(&ui,0x91,60,93);
    assert(player.live[0][60]==((1u<<NOTE_KEYS)|(1u<<NOTE_MIDI)));
    ui.selected=1;
    ui.meter.record_ticks=57;
    ui_midi_event(&ui,0x80,60,0);
    assert(player.live[0][60]&(1u<<NOTE_MIDI));
    ui_midi_event(&ui,0xb1,64,127);
    ui_midi_event(&ui,0x91,60,0);
    assert(player.live[0][60]&(1u<<NOTE_MIDI));
    ui.meter.record_ticks=70;
    ui_midi_event(&ui,0xb1,64,0);
    assert(player.live[0][60]==(1u<<NOTE_KEYS));
    assert(song.pattern[0].part[0].notes[3][60]==93);
    assert(song.pattern[0].part[0].duration[3][60]==20);
    ui.midi_by_channel=true;
    ui_midi_event(&ui,0x90,65,101);
    ui_midi_event(&ui,0x91,65,101);
    ui_midi_event(&ui,0x92,65,101);
    ui_midi_event(&ui,0x93,65,101);
    assert(player.live[2][65] && player.live[3][65]);
    ui_midi_event(&ui,0x95,67,101);
    assert(player.live[0][65] && player.live[1][65] && !player.live[1][67]);
    ui_midi_release(&ui);
    assert(player.live[0][60]==(1u<<NOTE_KEYS) && !player.live[0][65] && !player.live[1][65]);
    live_player=NULL;
    puts("External MIDI: channel ownership, sustain, recording across part changes, and isolated release.");
}

int main(int argc,char **argv)
{
    pattern_test();
    ui_test();
    stereo_test();
    recording_test();
    arp_recording_test();
    mixer_test();
    small_edits_test();
    launcher_test();
    song_workflow_test();
    midi_recording_test();
    if (argc==2) {
        assert(song_load(&saved,argv[1]));
        static Player player;
        static int16_t pcm[512*2];
        assert(saved.sections==2 && saved.chord[0].count==3);
        player_init(&player,&saved);
        player_play(&player,true);
        unsigned voices=0, sections=0;
        for (int i=0;i<800;i++) {
            player_render(&player,pcm,512);
            for (int t=0;t<PARTS;t++) if (player.meter.voices[t]) voices|=1u<<t;
            if (player.meter.section>=0) sections|=1u<<player.meter.section;
        }
        assert(voices==15 && sections==3);
        puts("Project from the previous release: played both sections and all four tracks.");
    }
}
