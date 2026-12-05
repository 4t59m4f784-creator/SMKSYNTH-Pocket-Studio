/* SPDX-License-Identifier: GPL-3.0-only */
/* NDSP queue adapted from AveyCole's FM13DS OberVave reference. */
#include <3ds.h>
#include <citro2d.h>
#include <dirent.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "ui.h"
#include "wifi_midi.h"
#include "wordmark_t3x.h"
#include "interface_font_bcfnt.h"

enum { FRAMES = 512, BUFFERS = 3, EVENTS = 128 };
#define ROOT "sdmc:/3ds/smksynth"
typedef struct { uint8_t part, note, velocity, source; } Event;
typedef struct { bool changed, armed; uint32_t project; } RecordRequest;
static Song document, pending, audio_song, read_buffer;
static MixerState pending_mix;
static bool mix_dirty, clock_dirty, arrangement_dirty;
static uint8_t sound_edits[PATTERNS];
typedef struct {
    bool arp;
    uint8_t pattern;
    union { RecordedNote note; RecordedArp rendered; };
} SequenceEdit;
static SequenceEdit sequence_edits[RECORD_QUEUE];
static RecordedArp arp_from_audio[RECORD_QUEUE];
static unsigned sequence_edit_count, arp_from_audio_count;
static bool record_dirty, record_armed;
static uint32_t record_project;
static Ui ui;
static Player audio_player;
static LightLock handoff;
static LightEvent wake_audio;
static bool song_dirty, transport_dirty, requested_play, requested_panic;
static bool launch_dirty;
static int launch_pattern;
static Event events[EVENTS];
static bool xy_dirty;
static int xy_part=-1, xy_cutoff, xy_resonance;
static unsigned event_count;
static bool midi_clear, midi_overflow, wifi_requested;
static uint64_t wifi_retry_at;
static MidiExpression pending_expression;
static Diagnostics audio_diag;
static Meter latest;
static C2D_TextBuf text_buffer;
static C2D_Font ui_font;
static C2D_SpriteSheet wordmark;
static Thread audio_thread;
static ndspWaveBuf wave[BUFFERS];
static int16_t *linear_pcm;
static atomic_bool running_audio;
static bool graphics_ready;
static Result ndsp_result;
static unsigned free_initial_kib;

static unsigned app_free_kib(void)
{
    u32 size=osGetMemRegionSize(MEMREGION_APPLICATION);
    u32 used=osGetMemRegionUsed(MEMREGION_APPLICATION);
    return used<=size ? (size-used)/1024u : UINT32_MAX;
}

static uint32_t rgba(uint32_t c)
{
    return C2D_Color32(c >> 16, c >> 8, c, 255);
}

void gfx_rect(int x,int y,int w,int h,uint32_t color)
{
    C2D_DrawRectSolid(x,y,0,w,h,rgba(color));
}

static void print_text(int x,int y,int w,const char *value,uint32_t color,bool centered)
{
    C2D_Text text;
    if (ui_font) C2D_TextFontParse(&text,ui_font,text_buffer,value);
    else C2D_TextParse(&text,text_buffer,value);
    C2D_TextOptimize(&text);
    float size=ui_font?0.49f:0.42f, scale=size, width=0;
    if (w>0) {
        float height;
        C2D_TextGetDimensions(&text,size,size,&width,&height);
        if (width>w) { scale*=w/width; width=w; }
        if (centered) x+=(int)((w-width)/2);
    }
    C2D_DrawText(&text,C2D_WithColor,x,y-1,0,scale,size,rgba(color));
}

void gfx_text(int x,int y,const char *value,uint32_t color)
{
    print_text(x,y,0,value,color,false);
}

void gfx_fit(int x,int y,int w,const char *value,uint32_t color,bool centered)
{
    print_text(x,y,w,value,color,centered);
}

void gfx_logo(int x,int y)
{
    if (wordmark) C2D_DrawImageAt(C2D_SpriteSheetGetImage(wordmark,0),x,y,0,NULL,1,1);
    else gfx_text(x,y+4,"SMKSYNTH",0xe2e8f0);
}

void ui_platform_song(void)
{
    LightLock_Lock(&handoff);
    pending = document;
    song_dirty = true;
    mix_dirty=clock_dirty=arrangement_dirty=false;
    memset(sound_edits,0,sizeof sound_edits);
    sequence_edit_count=0;
    LightLock_Unlock(&handoff);
}

void ui_platform_edit(SongEdit edit,int pattern,int track)
{
    LightLock_Lock(&handoff);
    song_copy_edit(&pending,&document,edit,pattern,track);
    switch (edit) {
    case EDIT_PATCH: sound_edits[pattern]|=1u<<track; break;
    case EDIT_EFFECTS: sound_edits[pattern]|=SOUND_EFFECTS; break;
    case EDIT_CLOCK: clock_dirty=true; break;
    case EDIT_ARRANGEMENT: arrangement_dirty=true; break;
    case EDIT_PATTERN: {
        sound_edits[pattern]=SOUND_PATTERN;
        if (mix_dirty) song_read_mixer(&pending_mix,&document);
        unsigned keep=0;
        for (unsigned i=0;i<sequence_edit_count;i++)
            if (sequence_edits[i].pattern!=pattern) sequence_edits[keep++]=sequence_edits[i];
        sequence_edit_count=keep;
        break;
    }
    }
    LightLock_Unlock(&handoff);
}

void ui_platform_mixer(void)
{
    LightLock_Lock(&handoff);
    song_read_mixer(&pending_mix,&document);
    mix_dirty=true;
    LightLock_Unlock(&handoff);
}

void ui_platform_record(bool armed,uint32_t project)
{
    LightLock_Lock(&handoff);
    record_dirty=true;
    record_armed=armed;
    record_project=project;
    LightLock_Unlock(&handoff);
}

void ui_platform_note_edits(const RecordedNote *notes,unsigned count)
{
    LightLock_Lock(&handoff);
    if (sequence_edit_count+count>RECORD_QUEUE) {
        LightLock_Unlock(&handoff);
        ui_platform_song();
        return;
    }
    for (unsigned i=0;i<count;i++) sequence_edits[sequence_edit_count++]=(SequenceEdit){
        .pattern=notes[i].pattern,.note=notes[i]
    };
    LightLock_Unlock(&handoff);
}

void ui_platform_arp_edit(const RecordedArp *event)
{
    LightLock_Lock(&handoff);
    if (sequence_edit_count==RECORD_QUEUE) {
        LightLock_Unlock(&handoff);
        ui_platform_song();
        return;
    }
    sequence_edits[sequence_edit_count++]=(SequenceEdit){
        .arp=true,.pattern=event->pattern,.rendered=*event
    };
    LightLock_Unlock(&handoff);
}

void ui_platform_queue(int pattern)
{
    LightLock_Lock(&handoff);
    launch_pattern=pattern;
    launch_dirty=true;
    LightLock_Unlock(&handoff);
}

void ui_platform_play(bool play)
{
    LightLock_Lock(&handoff);
    requested_play = play;
    transport_dirty = true;
    LightLock_Unlock(&handoff);
}

void ui_platform_note_from(NoteSource source,int part,int note,int velocity)
{
    LightLock_Lock(&handoff);
    if (source==NOTE_MIDI && (midi_overflow || event_count>=EVENTS-32)) {
        midi_overflow=true;
        LightLock_Unlock(&handoff);
        return;
    }
    if (event_count == EVENTS) {
        requested_panic = true;
        requested_play = false;
        transport_dirty = true;
        event_count = 0;
    }
    events[event_count++] = (Event){part,note,velocity,source};
    LightLock_Unlock(&handoff);
}

static void release_wifi_notes(void *context)
{
    (void)context;
    LightLock_Lock(&handoff);
    unsigned keep=0;
    for (unsigned i=0;i<event_count;i++)
        if (events[i].source!=NOTE_MIDI) events[keep++]=events[i];
    event_count=keep;
    midi_clear=true;
    midi_overflow=true;
    LightLock_Unlock(&handoff);
    ui_midi_release(&ui);
    midi_overflow=false;
}

static void wifi_note(void *context,uint8_t status,uint8_t first,uint8_t second)
{
    (void)context;
    if (!midi_overflow) ui_midi_event(&ui,status,first,second);
}

static void service_wifi_connection(uint64_t now)
{
    if (ui.midi_direct) {
        ui.midi_direct=false;
        wifi_midi_stop();
        snprintf(ui.midi_endpoint,sizeof ui.midi_endpoint,"192.168.4.1");
        wifi_requested=true;
        wifi_retry_at=0;
    }
    if (ui.midi_edit) {
        ui.midi_edit=false;
        SwkbdState keyboard;
        char endpoint[sizeof ui.midi_endpoint]={0};
        swkbdInit(&keyboard,SWKBD_TYPE_NORMAL,2,sizeof endpoint-1);
        swkbdSetHintText(&keyboard,"SMK IP or IP:port");
        swkbdSetInitialText(&keyboard,ui.midi_endpoint);
        if (swkbdInputText(&keyboard,endpoint,sizeof endpoint)==SWKBD_BUTTON_RIGHT) {
            if (wifi_midi_endpoint(endpoint)) {
                wifi_midi_stop();
                memcpy(ui.midi_endpoint,endpoint,sizeof endpoint);
                wifi_retry_at=0;
            } else ui_message(&ui,"Enter an IPv4 address, optionally with :port");
        }
    }
    if (ui.midi_toggle) {
        ui.midi_toggle=false;
        if (wifi_requested) {
            wifi_requested=false;
            wifi_midi_stop();
        } else if (ui.midi_endpoint[0]) {
            wifi_requested=true;
            wifi_retry_at=0;
        } else {
            ui.midi_edit=true;
        }
    }
    if (!wifi_requested) {
        ui.midi_state="MIDI OFF";
        return;
    }
    if (!wifi_midi_open() && now>=wifi_retry_at) {
        const RtpCallbacks callbacks={.event=wifi_note,.release=release_wifi_notes};
        wifi_retry_at=now+3000;
        if (!wifi_midi_start(ui.midi_endpoint,callbacks)) {
            ui.midi_state="NET ERROR";
            return;
        }
    }
    if (wifi_midi_open()) {
        ui.midi_state=wifi_midi_poll();
        if (!wifi_midi_open()) wifi_retry_at=now+3000;
        if (midi_overflow) release_wifi_notes(NULL);
    }
}

static void service_wifi(uint64_t now)
{
    service_wifi_connection(now);
    ui.midi_detail=wifi_requested ? wifi_midi_detail() : NULL;
    LightLock_Lock(&handoff);
    pending_expression=ui.midi_expression;
    LightLock_Unlock(&handoff);
}

void ui_platform_note(int part,int note,int velocity)
{
    ui_platform_note_from(NOTE_KEYS,part,note,velocity);
}

void ui_platform_xy(int part,int cutoff,int resonance)
{
    LightLock_Lock(&handoff);
    xy_part=part;
    xy_cutoff=cutoff;
    xy_resonance=resonance;
    xy_dirty=true;
    LightLock_Unlock(&handoff);
}

void ui_platform_panic(void)
{
    LightLock_Lock(&handoff);
    requested_panic = true;
    requested_play = false;
    transport_dirty = true;
    event_count = 0;
    LightLock_Unlock(&handoff);
}

static void ensure_dirs(void)
{
    mkdir("sdmc:/3ds",0777);
    mkdir(ROOT,0777);
    mkdir(ROOT "/songs",0777);
    mkdir(ROOT "/logs",0777);
    mkdir(ROOT "/presets",0777);
}

static void song_path(char path[80],int slot)
{
    snprintf(path,80,ROOT "/songs/%s-%02d.smksong",slot<4?"slot":"project",slot+1);
}

bool ui_platform_store(int slot,bool write)
{
    if ((unsigned)slot>=PROJECT_SLOTS) return false;
    char path[80];
    song_path(path,slot);
    if (write) return song_save(&document,path);
    if (!song_load(&read_buffer,path)) return false;
    document=read_buffer;
    return true;
}

void ui_platform_project_list(char names[PROJECT_SLOTS][NAME_BYTES])
{
    bool present[PROJECT_SLOTS]={0};
    DIR *directory=opendir(ROOT "/songs");
    if (!directory) return;
    for (struct dirent *file; (file=readdir(directory));) {
        const char *entry=file->d_name;
        bool legacy=!strncmp(entry,"slot-",5);
        if (!legacy && strncmp(entry,"project-",8)) continue;
        const char *number=entry+(legacy ? 5 : 8);
        if (number[0]<'0' || number[0]>'9' || number[1]<'0' || number[1]>'9') continue;
        int slot=(number[0]-'0')*10+number[1]-'0'-1;
        if ((unsigned)slot>=PROJECT_SLOTS || legacy!=(slot<4)) continue;
        if (!strcmp(number+2,".smksong") || !strcmp(number+2,".smksong.bak"))
            present[slot]=true;
    }
    closedir(directory);
    for (int slot=0;slot<PROJECT_SLOTS;slot++) if (present[slot]) {
        char path[80];
        song_path(path,slot);
        song_title_at(path,names[slot]);
    }
}

bool ui_platform_rename_project(int slot,const char *name)
{
    char path[80];
    song_path(path,slot);
    if (!song_load(&read_buffer,path)) return false;
    snprintf(read_buffer.title,NAME_BYTES,"%s",name);
    return song_save(&read_buffer,path);
}

bool ui_platform_preset(Engine engine,int slot,Preset *preset,bool write)
{
    char path[80];
    snprintf(path,sizeof path,ROOT "/presets/%s-%02d.smkpreset",engine==DRUM_X?"drum":"analog",slot+1);
    return write ? preset_save(preset,engine,path) : preset_load(preset,engine,path);
}

static void load_settings(void)
{
    FILE *file=fopen(ROOT "/settings.ini","r");
    if (!file) return;
    char line[80], endpoint[sizeof ui.midi_endpoint];
    int value;
    while (fgets(line,sizeof line,file)) {
        if (sscanf(line,"slot=%d",&value)==1) ui.slot=bound(value,-1,PROJECT_SLOTS-1);
        else if (sscanf(line,"midi_routing=%d",&value)==1) ui.midi_by_channel=value!=0;
        else if (sscanf(line,"midi_endpoint=%21s",endpoint)==1 && wifi_midi_endpoint(endpoint))
            snprintf(ui.midi_endpoint,sizeof ui.midi_endpoint,"%s",endpoint);
    }
    fclose(file);
}

static void save_settings(void)
{
    FILE *file=fopen(ROOT "/settings.tmp","w");
    if (!file) return;
    bool ok=fprintf(file,"slot=%d\nmidi_routing=%d\nmidi_endpoint=%s\n",
                    ui.project_id,ui.midi_by_channel,ui.midi_endpoint)>0;
    if(fclose(file)!=0) ok=false;
    if(ok && rename(ROOT "/settings.tmp",ROOT "/settings.ini")!=0) {
        remove(ROOT "/settings.ini");
        rename(ROOT "/settings.tmp",ROOT "/settings.ini");
    }
}

bool ui_platform_report(void)
{
    FILE *file=fopen(ROOT "/logs/diagnostics.txt","w");
    if (!file) return false;
    Diagnostics *d=&ui.diag;
    int ok=fprintf(file,
        "SMKSYNTH Pocket Studio C4.2\nNDSP result: 0x%08lx\nNew 3DS: %d\n"
        "Speedup requested: %d\nAudio on core 2: %d\nSource sample rate: %d\n"
        "Buffer: %d frames, count %d\nBudget: %u us\nAverage: %u us\nMaximum: %u us\n"
        "Source buffers rendered: %u\nNDSP queue underruns: %u\nLimited frames: %u\n"
        "Voices A/B/C/D: %u %u %u %u\nApp region used KiB: %lu\nLinear available KiB: %u\nUI FPS: %u\n",
        (unsigned long)ndsp_result,d->new3ds,d->fast_requested,d->core2,SAMPLE_RATE,
        FRAMES,BUFFERS,1000000u*FRAMES/SAMPLE_RATE,d->average_us,d->max_us,
        ui.meter.chunks/(FRAMES/QUANTUM),d->underruns,ui.meter.clips,ui.meter.voices[0],
        ui.meter.voices[1],ui.meter.voices[2],ui.meter.voices[3],
        (unsigned long)(osGetMemRegionUsed(MEMREGION_APPLICATION)/1024u),d->linear_kib,d->fps);
    if (d->free_kib==UINT32_MAX || free_initial_kib==UINT32_MAX) {
        if (fprintf(file,"App region free KiB: unavailable (region counters inconsistent)\n")<0) ok=-1;
    } else if (fprintf(file,"App region free KiB: %u (start: %u)\n",d->free_kib,free_initial_kib)<0) ok=-1;
    return fclose(file)==0 && ok>0;
}

typedef struct { bool project, clock, mixer; unsigned sound; } AppliedEdit;

static AppliedEdit try_exchange(Event *queue,unsigned *count,bool *panic,bool *clear_midi,bool *transport,bool *play,int xy[4],RecordRequest *record,int *launch,MidiExpression *expression)
{
    if (LightLock_TryLock(&handoff) != 0) return (AppliedEdit){0};
    const AppliedEdit edit={song_dirty,clock_dirty,mix_dirty,sound_edits[audio_player.pattern]};
    if (song_dirty) audio_song=pending;
    if (clock_dirty) song_copy_edit(&audio_song,&pending,EDIT_CLOCK,0,0);
    if (arrangement_dirty) song_copy_edit(&audio_song,&pending,EDIT_ARRANGEMENT,0,0);
    for (int p=0;p<PATTERNS;p++) {
        unsigned sound=sound_edits[p];
        if (!sound) continue;
        sound_edits[p]=0;
        if (sound&SOUND_PATTERN) {
            song_copy_edit(&audio_song,&pending,EDIT_PATTERN,p,0);
            continue;
        }
        if (sound&SOUND_EFFECTS) song_copy_edit(&audio_song,&pending,EDIT_EFFECTS,p,0);
        for (int t=0;t<PARTS;t++)
            if (sound&(1u<<t)) song_copy_edit(&audio_song,&pending,EDIT_PATCH,p,t);
    }
    if (mix_dirty) song_write_mixer(&audio_song,&pending_mix);
    song_dirty=mix_dirty=clock_dirty=arrangement_dirty=false;
    for (unsigned i=0;i<sequence_edit_count;i++) {
        const SequenceEdit *entry=&sequence_edits[i];
        if (entry->arp) {
            const RecordedArp *event=&entry->rendered;
            arp_note_put(&audio_song.pattern[event->pattern].part[event->part],event->note);
        } else song_write_recorded_note(&audio_song,&entry->note);
    }
    sequence_edit_count=0;
    *record=(RecordRequest){record_dirty,record_armed,record_project};
    record_dirty=false;
    *count=event_count;
    memcpy(queue,events,event_count*sizeof *events);
    event_count=0;
    *panic=requested_panic;
    *expression=pending_expression;
    *clear_midi=midi_clear;
    midi_clear=false;
    *transport=transport_dirty;
    *play=requested_play;
    if (launch_dirty) *launch=launch_pattern;
    launch_dirty=false;
    xy[0]=xy_dirty; xy[1]=xy_part; xy[2]=xy_cutoff; xy[3]=xy_resonance;
    xy_dirty=false;
    requested_panic=false;
    transport_dirty=false;
    LightLock_Unlock(&handoff);
    return edit;
}

static void render(int16_t *out)
{
    Event queue[EVENTS];
    unsigned count=0;
    bool panic=false,clear_midi=false,transport=false,play=false;
    int xy[4]={0};
    RecordRequest record={0};
    int launch=-2;
    static MidiExpression expression;
    const AppliedEdit edit=try_exchange(queue,&count,&panic,&clear_midi,&transport,&play,xy,&record,&launch,&expression);
    if (record.changed) player_record(&audio_player,record.armed,record.project);
    if (edit.project) player_apply(&audio_player,&audio_song);
    else if (edit.clock || edit.sound || edit.mixer)
        player_apply_edit(&audio_player,edit.clock,edit.sound,edit.mixer);
    if (panic) player_panic(&audio_player);
    if (clear_midi)
        for (int part=0;part<PARTS;part++)
            for (int pitch=0;pitch<NOTES;pitch++)
                player_note_from(&audio_player,NOTE_MIDI,part,pitch,0);
    if (transport) player_play(&audio_player,play);
    if (launch!=-2) player_queue_pattern(&audio_player,launch);
    if (xy[0]) player_xy(&audio_player,xy[1],xy[2],xy[3]);
    for (unsigned i=0;i<count;i++)
        player_note_from(&audio_player,queue[i].source,queue[i].part,queue[i].note,queue[i].velocity);
    dsp_midi_expression(&expression);
    player_render(&audio_player,out,FRAMES);
}

static void ndsp_tick(void *unused)
{
    (void)unused;
    LightEvent_Signal(&wake_audio);
}

static void audio_main(void *unused)
{
    (void)unused;
    unsigned next=0, max_us=0, underruns=0;
    unsigned average_q8=0;
    while (atomic_load_explicit(&running_audio,memory_order_acquire)) {
        if (wave[next].status==NDSP_WBUF_DONE && wave[(next+1)%BUFFERS].status==NDSP_WBUF_DONE &&
            wave[(next+2)%BUFFERS].status==NDSP_WBUF_DONE) ++underruns;
        while (wave[next].status==NDSP_WBUF_DONE) {
            uint64_t start=svcGetSystemTick();
            render(wave[next].data_pcm16);
            unsigned elapsed=(unsigned)((svcGetSystemTick()-start)*1000000ull/SYSCLOCK_ARM11);
            average_q8=average_q8?(average_q8*31u+elapsed*256u)/32u:elapsed*256u;
            if (elapsed>max_us) max_us=elapsed;
            DSP_FlushDataCache(wave[next].data_pcm16,FRAMES*4);
            ndspChnWaveBufAdd(0,&wave[next]);
            next=(next+1)%BUFFERS;
        }
        if (LightLock_TryLock(&handoff)==0) {
            latest=audio_player.meter;
            const unsigned count=audio_player.recorded_count;
            if (count && arp_from_audio_count+count<=RECORD_QUEUE) {
                memcpy(arp_from_audio+arp_from_audio_count,audio_player.recorded,count*sizeof *arp_from_audio);
                arp_from_audio_count+=count;
                audio_player.recorded_count=0;
            }
            audio_diag.average_us=average_q8/256u;
            audio_diag.max_us=max_us;
            audio_diag.underruns=underruns;
            LightLock_Unlock(&handoff);
        }
        LightEvent_Wait(&wake_audio);
    }
}

static bool audio_start(bool new3ds)
{
    ndsp_result=ndspInit();
    if (R_FAILED(ndsp_result)) return false;
    linear_pcm=linearAlloc(FRAMES*BUFFERS*4);
    if (!linear_pcm) { ndspExit(); return false; }
    memset(linear_pcm,0,FRAMES*BUFFERS*4);
    DSP_FlushDataCache(linear_pcm,FRAMES*BUFFERS*4);
    LightEvent_Init(&wake_audio,RESET_ONESHOT);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0,NDSP_INTERP_POLYPHASE);
    ndspChnSetRate(0,SAMPLE_RATE);
    ndspChnSetFormat(0,NDSP_FORMAT_STEREO_PCM16);
    static float mix[12]={1.0f,1.0f};
    ndspChnSetMix(0,mix);
    for (unsigned i=0;i<BUFFERS;i++) {
        wave[i].data_pcm16=linear_pcm+i*FRAMES*2;
        wave[i].nsamples=FRAMES;
        ndspChnWaveBufAdd(0,&wave[i]);
    }
    ndspSetCallback(ndsp_tick,NULL);
    s32 priority=0x30;
    svcGetThreadPriority(&priority,CUR_THREAD_HANDLE);
    atomic_store_explicit(&running_audio,true,memory_order_release);
    if (new3ds) audio_thread=threadCreate(audio_main,NULL,64*1024,priority-1,2,false);
    audio_diag.core2=audio_thread!=NULL;
    if (!audio_thread) audio_thread=threadCreate(audio_main,NULL,64*1024,priority-1,-2,false);
    if (audio_thread) return true;
    atomic_store_explicit(&running_audio,false,memory_order_release);
    ndspSetCallback(NULL,NULL);
    ndspChnWaveBufClear(0);
    ndspExit();
    linearFree(linear_pcm);
    return false;
}

static void audio_stop(void)
{
    if (!audio_thread) return;
    atomic_store_explicit(&running_audio,false,memory_order_release);
    LightEvent_Signal(&wake_audio);
    threadJoin(audio_thread,U64_MAX);
    threadFree(audio_thread);
    ndspSetCallback(NULL,NULL);
    ndspChnWaveBufClear(0);
    ndspExit();
    linearFree(linear_pcm);
}

static void apt_event(APT_HookType hook,void *unused)
{
    (void)unused;
    if (hook==APTHOOK_ONSUSPEND || hook==APTHOOK_ONSLEEP) {
        wifi_midi_stop();
        ui.hold=ui.rec=false;
        ui_platform_record(false,ui.record_project);
        ui_release(&ui);
        ui.running=false;
        ui_platform_panic();
    }
}

static const struct { u32 mask; Input input; } bindings[]={
    {KEY_START,INPUT_PLAY},{KEY_SELECT,INPUT_SWAP},{KEY_A,INPUT_OK},{KEY_B,INPUT_BACK},
    {KEY_X,INPUT_REC},{KEY_Y,INPUT_ERASE},{KEY_L,INPUT_TAB_PREV},{KEY_R,INPUT_TAB_NEXT},
    {KEY_ZL,INPUT_PART_PREV},{KEY_ZR,INPUT_PART_NEXT},
    {KEY_DUP,INPUT_UP},{KEY_DDOWN,INPUT_DOWN},{KEY_DLEFT,INPUT_LEFT},{KEY_DRIGHT,INPUT_RIGHT}
};

static void input_frame(void)
{
    static touchPosition last;
    hidScanInput();
    u32 down=hidKeysDown(), up=hidKeysUp(), held=hidKeysHeld();
    for (unsigned i=0;i<sizeof bindings/sizeof bindings[0];i++) {
        if (down&bindings[i].mask) ui_key(&ui,bindings[i].input);
        if (up&bindings[i].mask) ui_release_key(&ui,bindings[i].input);
    }
    circlePosition stick;
    hidCircleRead(&stick);
    int axis=abs(stick.dx)>=abs(stick.dy) ? stick.dx : stick.dy;
    ui_analog(&ui,(axis>40)-(axis<-40),(uint32_t)osGetTime());
    if (held&KEY_TOUCH) {
        touchPosition touch;
        hidTouchRead(&touch);
        if ((down&KEY_TOUCH) || touch.px!=last.px || touch.py!=last.py)
            ui_touch(&ui,touch.px,touch.py,!(down&KEY_TOUCH));
        last=touch;
    }
    if (up&KEY_TOUCH) ui_touch_up(&ui);
}

int main(void)
{
    free_initial_kib=app_free_kib();
    bool new3ds=false;
    APT_CheckNew3DS(&new3ds);
    if (new3ds) osSetSpeedupEnable(true);
    gfxInitDefault();
    gfxSet3D(false);
    if (C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
        if (C2D_Init(C2D_DEFAULT_MAX_OBJECTS*2)) graphics_ready=true;
        else C3D_Fini();
    }
    if (!graphics_ready) {
        consoleInit(GFX_BOTTOM,NULL);
        puts("Pocket Studio: graphics initialization failed.\nPress START to exit.");
        while (aptMainLoop()) { gspWaitForVBlank(); hidScanInput(); if (hidKeysDown()&KEY_START) break; }
        gfxExit();
        return 1;
    }
    C2D_Prepare();
    C3D_RenderTarget *top=C2D_CreateScreenTarget(GFX_TOP,GFX_LEFT);
    C3D_RenderTarget *bottom=C2D_CreateScreenTarget(GFX_BOTTOM,GFX_LEFT);
    text_buffer=C2D_TextBufNew(8192);
    ui_font=C2D_FontLoadFromMem(interface_font_bcfnt,interface_font_bcfnt_size);
    wordmark=C2D_SpriteSheetLoadFromMem(wordmark_t3x,wordmark_t3x_size);
    if (!top || !bottom || !text_buffer) {
        if (wordmark) C2D_SpriteSheetFree(wordmark);
        if (text_buffer) C2D_TextBufDelete(text_buffer);
        if (ui_font) C2D_FontFree(ui_font);
        C2D_Fini(); C3D_Fini(); gfxExit();
        return 1;
    }

    C3D_RenderTarget *right=new3ds ? C2D_CreateScreenTarget(GFX_TOP,GFX_RIGHT) : NULL;

    LightLock_Init(&handoff);
    ensure_dirs();
    song_init(&document);
    ui_init(&ui,&document);
    load_settings();
    if (ui_platform_store(ui.slot,false)) { ui.project_id=ui.slot; ui_message(&ui,"Project restored"); }
    ui_reset_project_view(&ui);
    for (int engine=0;engine<=DRUM_X;engine++) for (int i=0;i<PERSONAL;i++)
        if (!ui_platform_preset(engine,i,&ui.presets[engine][i],false))
            memset(&ui.presets[engine][i],0,sizeof(Preset));
    audio_song=document;
    player_init(&audio_player,&audio_song);
    ui.diag.ndsp=audio_start(new3ds);
    ui.diag.new3ds=new3ds;
    ui.diag.fast_requested=new3ds;
    ui.diag.core2=audio_diag.core2;
    if (!ui.diag.ndsp) ui_message(&ui,"NDSP unavailable. Open SYS.");
    aptHookCookie hook;
    aptHook(&hook,apt_event,NULL);

    uint64_t last_fps=osGetTime();
    unsigned frames=0;
    bool stereo=false;
    while (aptMainLoop()) {
        RecordedArp takes[RECORD_QUEUE];
        unsigned takes_count=0;
        if (LightLock_TryLock(&handoff)==0) {
            ui.meter=latest;
            takes_count=arp_from_audio_count;
            memcpy(takes,arp_from_audio,takes_count*sizeof *takes);
            arp_from_audio_count=0;
            ui.diag.average_us=audio_diag.average_us;
            ui.diag.max_us=audio_diag.max_us;
            ui.diag.underruns=audio_diag.underruns;
            LightLock_Unlock(&handoff);
        }
        for (unsigned i=0;i<takes_count;i++) ui_recorded_arp(&ui,&takes[i]);
        if (!ui.diag.ndsp) ui.meter.step=ui.meter.queued=-1;
        input_frame();
        if ((hidKeysHeld()&(KEY_START|KEY_SELECT))==(KEY_START|KEY_SELECT)) break;
        uint64_t now=osGetTime();
        service_wifi(now);
        if (now-last_fps>=1000) {
            ui.diag.fps=(unsigned)(1000*frames/(now-last_fps));
            ui.diag.linear_kib=linearSpaceFree()/1024;
            ui.diag.free_kib=app_free_kib();
            last_fps=now;
            frames=0;
        }
        ui_tick(&ui);

        const float depth=right && ui_panorama_visible(&ui,false) ? osGet3DSliderState() : 0.0f;
        const bool render_stereo=depth>0.0f;
        if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) continue;
        if (render_stereo!=stereo) {
            gfxSet3D(render_stereo);
            stereo=render_stereo;
        }
        // Four pixels per eye at maximum. UI and the newest trace remain at screen depth.
        const float disparity=depth>1.0f ? 4.0f : depth*4.0f;
        C2D_TextBufClear(text_buffer);
        C2D_TargetClear(top,rgba(0x080b12));
        C2D_SceneBegin(top);
        if (stereo) {
            ui_draw_eye(&ui,400,-disparity);
            C2D_TargetClear(right,rgba(0x080b12));
            C2D_SceneBegin(right);
            ui_draw_eye(&ui,400,disparity);
        } else ui_draw(&ui,400,false);
        C2D_TargetClear(bottom,rgba(0x080b12));
        C2D_SceneBegin(bottom);
        ui_draw(&ui,320,true);
        C3D_FrameEnd(0);
        ++frames;
    }
    aptUnhook(&hook);
    wifi_midi_stop();
    audio_stop();
    save_settings();
    if (wordmark) C2D_SpriteSheetFree(wordmark);
    C2D_TextBufDelete(text_buffer);
    if (ui_font) C2D_FontFree(ui_font);
    C2D_Fini();
    C3D_Fini();
    gfxSet3D(false);
    gfxExit();
    return 0;
}
