/* SPDX-License-Identifier: GPL-3.0-only */
#include "studio.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Song project, recovered;
static Player player;
static int16_t pcm[512*2];

static void save_test(void)
{
    char path[] = "/tmp/smksong-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0);
    close(fd);
    unlink(path);
    assert(song_valid(&project));
    assert(song_save(&project,path));
    assert(song_load(&recovered,path));
    assert(!memcmp(&recovered,&project,sizeof project));
    project.bpm=119;
    assert(song_save(&project,path));
    FILE *file=fopen(path,"r+b");
    assert(file);
    assert(fseek(file,900,SEEK_SET)==0 && fputc(255,file)!=EOF);
    assert(fclose(file)==0);
    assert(song_load(&recovered,path));
    assert(recovered.bpm==114);
    project=recovered;
    recovered.pattern[0].part[0].notes[0][0]=255;
    assert(!song_valid(&recovered));
    assert(!song_save(&recovered,path));
    char backup[100];
    snprintf(backup,sizeof backup,"%s.bak",path);
    unlink(path);
    unlink(backup);
    puts("SD model: all project fields round-trip, bad CRC rejected, backup recovered, invalid velocity rejected.");
}

static unsigned render(unsigned blocks,int *peak,unsigned *stereo)
{
    unsigned voiced=0;
    for (unsigned b=0;b<blocks;b++) {
        player_render(&player,pcm,512);
        for (unsigned t=0;t<PARTS;t++)
            if (player.meter.voices[t]) voiced |= 1u << t;
        for (unsigned i=0;i<512;i++) {
            const int a=abs(pcm[i*2]), c=abs(pcm[i*2+1]);
            if (pcm[i*2]!=pcm[i*2+1]) (*stereo)++;
            if (a>*peak) *peak=a;
            if (c>*peak) *peak=c;
        }
    }
    return voiced;
}

static void scope_test(void)
{
    static ScopeState scope;
    ScopeTrace trace = {0};
    const double tones[] = {46.25, 110.0, 440.0, 1174.66, 2093.0};
    for (unsigned tone = 0; tone < sizeof tones / sizeof tones[0]; ++tone) {
        ScopeTrace initial = {0};
        double phase = 1.2;
        for (unsigned block = 0; block < 18; ++block) {
            for (unsigned i = 0; i < 512; ++i) {
                int16_t value = (int16_t)(9000.0 * sin(phase) + 1800.0 * sin(2.0 * phase));
                pcm[2*i] = pcm[2*i+1] = value;
                phase += 6.283185307179586 * tones[tone] / SAMPLE_RATE;
            }
            scope_push(&scope, &trace, pcm, 512);
            if (block == 8) initial = trace;
        }
        assert(initial.locked && trace.locked);
        unsigned distance = 0, crossings = 0;
        for (unsigned i = 0; i < SCOPE_SIZE; ++i) {
            distance += abs(initial.samples[i] - trace.samples[i]);
            if (i && trace.samples[i-1] < 0 && trace.samples[i] >= 0) crossings++;
        }
        assert(distance < SCOPE_SIZE * 1400);
        assert(crossings >= 1 && crossings <= 2);
    }

    /* An aperiodic input releases the display after the brief hold. */
    uint32_t rng = 1;
    for (unsigned block = 0; block < 18; ++block) {
        for (unsigned i = 0; i < 512; ++i) {
            rng = rng * 1664525u + 1013904223u;
            pcm[2*i] = pcm[2*i+1] = (int16_t)((int)(rng >> 18) - 8192);
        }
        scope_push(&scope, &trace, pcm, 512);
    }
    assert(!trace.locked && trace.scale > 650);
    memset(pcm, 0, sizeof pcm);
    for (unsigned block = 0; block < 6; ++block) scope_push(&scope, &trace, pcm, 512);
    assert(!trace.locked && !trace.scale);
    puts("Scope: phase alignment on five pitches, fallback on noise and clear on silence passed.");
}

static void legacy_test(void)
{
    enum { OLD_PART=PATCH+9+64*(60+1+LANES), OLD_PATTERN=12+4*OLD_PART };
    static uint8_t legacy[28+8*OLD_PATTERN];
    song_init(&project);
    memcpy(legacy,"Old session",12);
    legacy[24]=120;
    legacy[25]=72;
    legacy[26]=1;
    for (int i=0;i<8;i++) {
        uint8_t *bytes=legacy+28+i*OLD_PATTERN;
        const Pattern *pat=&project.pattern[i];
        *bytes++=pat->length;
        memcpy(bytes,pat->fx,FX_PARAMS);
        bytes+=FX_PARAMS;
        for (int t=0;t<PARTS;t++) {
            const Part *track=&pat->part[t];
            memcpy(bytes,track->patch,PATCH+9);
            bytes+=PATCH+9;
            for (int step=0;step<64;step++) {
                memcpy(bytes,track->notes[step]+36,60);
                bytes+=60;
            }
            memcpy(bytes,track->gates,64);
            bytes+=64;
            memcpy(bytes,track->hits,64*LANES);
            bytes+=64*LANES;
        }
    }
    assert(song_decode(&recovered,legacy,sizeof legacy));
    assert(!strcmp(song_title(&recovered),"Old session"));
    assert(recovered.selected==1 && recovered.pattern[0].part[0].notes[0][45]==105);
    assert(recovered.sections==0 && recovered.chord[0].count==0);
    assert(!song_decode(&recovered,legacy,sizeof legacy-1));
    puts("Migration: C1 notes and patch data restored, C2 banks initialized independently.");
}

static void arrangement_test(void)
{
    song_new(&project,"Étoile 2");
    project.bpm=240;
    project.song_mode=1;
    project.sections=2;
    project.section[0]=(Section){.pattern=4,.repeats=2,.transpose=5};
    project.section[1]=(Section){.pattern=7,.repeats=1,.bpm=200,.mute=2};
    project.pattern[4].part[0].notes[0][60]=100;
    project.chord[0]=(ChordPad){.name="Les étoiles",.count=3,.note={0,48,127},.velocity={80,96,100}};
    char path[]="/tmp/smksong-arrange-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0 && close(fd)==0 && unlink(path)==0);
    assert(song_save(&project,path) && song_load(&recovered,path));
    char title[NAME_BYTES];
    assert(song_title_at(path,title) && !strcmp(title,"Étoile 2"));
    assert(!memcmp(&project,&recovered,sizeof project));
    assert(unlink(path)==0);
    player_init(&player,&project);
    player_play(&player,true);
    player_render(&player,pcm,512);
    assert(player.meter.active==4 && player.meter.section==0 && player.held[0][65]);
    player_note_from(&player,NOTE_CHORD,0,65,96);
    player_note_from(&player,NOTE_KEYS,0,65,89);
    player_note_from(&player,NOTE_KEYS,0,65,0);
    assert(player.live[0][65]==(1u<<NOTE_CHORD));
    player_xy(&player,0,80,40);
    int cutoff=dsp_value(&project.pattern[4].part[0],&project.pattern[4],1,0,0,0);
    bool repeated=false, advanced=false;
    for (int i=0;i<600 && player.playing;i++) {
        player_render(&player,pcm,512);
        if (player.meter.section==0 && player.meter.repeat==1) repeated=true;
        if (player.meter.section==1) {
            advanced=true;
            assert(player.meter.active==7 && player.bpm==200 && player.mute==2);
            assert(player.live[0][65]==(1u<<NOTE_CHORD) && player.xy_part==0);
        }
    }
    assert(repeated && advanced && !player.playing);
    assert(dsp_value(&project.pattern[4].part[0],&project.pattern[4],1,0,0,0)==cutoff);
    player_panic(&player);
    assert(!player.live[0][65] && player.xy_part==-1);
    project.loop=1;
    player_play(&player,true);
    bool wrapped=false;
    for (int i=0;i<600;i++) {
        player_render(&player,pcm,512);
        if (i>250 && player.meter.section==0) wrapped=true;
    }
    assert(wrapped && player.playing);
    player_panic(&player);
    puts("Song: boundary, repeats, loop, transpose and tempo/mute overrides. HOLD survived XY and compatible sections.");
}

static void preset_test(void)
{
    char path[]="/tmp/smkpreset-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0 && close(fd)==0 && unlink(path)==0);
    Preset original={.name="Écho 2",.kit=2}, loaded;
    memcpy(original.patch,project.pattern[0].part[3].patch,PATCH);
    assert(preset_save(&original,DRUM_X,path));
    assert(!preset_load(&loaded,ANALOG,path));
    assert(preset_load(&loaded,DRUM_X,path));
    assert(!memcmp(&loaded,&original,sizeof loaded));
    strcpy(original.name,"Écho 3");
    assert(preset_save(&original,DRUM_X,path) && preset_load(&loaded,DRUM_X,path));
    assert(!strcmp(loaded.name,"Écho 3"));
    char backup[100];
    snprintf(backup,sizeof backup,"%s.bak",path);
    assert(unlink(path)==0 && unlink(backup)==0);
    puts("Personal presets: engine isolation, UTF-8 round trip and overwrite passed.");
}

int main(void)
{
    scope_test();
    song_init(&project);
    save_test();
    player_init(&player,&project);

    Pattern *pattern=&project.pattern[0];
    for (int i=0;i<FAVORITES+FACTORIES;i++) {
        Part *voice=&pattern->part[0];
        dsp_patch(voice,ANALOG,i);
        assert(*dsp_preset_name(ANALOG,i));
        player_apply(&player,&project);
        player_note(&player,0,60,90);
        player_render(&player,pcm,512);
        player_note(&player,0,60,0);
        player_panic(&player);
    }
    const int notes[]={36,38,39,42,46,45,37,56};
    for (int kit=0;kit<KITS;kit++) {
        dsp_patch(&pattern->part[3],DRUM_X,kit);
        player_apply(&player,&project);
        int peak=0; unsigned stereo=0;
        for (int lane=0;lane<LANES;lane++) {
            player_note(&player,3,notes[lane],108);
            render(4,&peak,&stereo);
        }
        assert(peak>200);
        printf("DRUM-X %s peak: %d\n",kit_names[kit],peak);
        player_panic(&player);
    }

    song_init(&project);
    player_apply(&player,&project);
    Part *voice=&project.pattern[0].part[2];
    dsp_set(voice, &project.pattern[0], 0, 3, 0, 0, 109);
    dsp_set(voice, &project.pattern[0], 0, 3, 3, 0, 75);
    assert(dsp_value(voice,&project.pattern[0],0,3,0,0)==109);
    assert(dsp_value(voice,&project.pattern[0],0,3,3,0)==75);
    player_apply(&player,&project);
    player_play(&player,true);
    int peak=0; unsigned stereo=0;
    clock_t start=clock();
    unsigned mask=render(200,&peak,&stereo);
    double avg=(clock()-start)*1e6/(200.0*CLOCKS_PER_SEC);
    assert(mask==15 && peak>12000 && peak<32112 && stereo>100);
    assert(player.meter.step>=0 && player.meter.active==0);
    player_queue_pattern(&player,1);
    render(1,&peak,&stereo);
    assert(player.meter.active==0 && player.meter.queued==1);
    render(400,&peak,&stereo);
    assert(player.meter.active==1 && player.meter.queued==-1);
    player_play(&player,false);
    render(2,&peak,&stereo);
    assert(player.meter.step==-1);
    player_panic(&player);
    render(4,&peak,&stereo);
    for (unsigned t=0;t<PARTS;t++) assert(player.meter.voices[t]==0);
    printf("Four-part demo: track mask=%u peak=%d, stereo frames=%u, limits=%u, host average=%.1f us / 512.\n",
           mask,peak,stereo,player.meter.clips,avg);
    puts("All 107 Analog program slots, 5 kits, step transport, queued patterns and panic passed.");
    legacy_test();
    arrangement_test();
    preset_test();
}
