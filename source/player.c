/* SPDX-License-Identifier: GPL-3.0-only */
#include "studio.h"
#include <string.h>

enum { STEP_CLOCK = 60 * SAMPLE_RATE, OUTPUT_KNEE = 24576, OUTPUT_CEILING = 32112 };

static void release_track(Player *p,int part)
{
    if (!(p->held_tracks&(1u<<part))) return;
    p->held_tracks&=~(1u<<part);
    p->next_release[part]=0;
    for (int n=0;n<NOTES;n++) {
        if (!p->held[part][n]) continue;
        p->held[part][n]=0;
        if (!p->live[part][n]) dsp_note(part,n,0);
    }
}

static void release_arp_track(Player *p,int part)
{
    if (!(p->arp_tracks&(1u<<part))) return;
    p->arp_tracks&=~(1u<<part);
    for (int note=0;note<NOTES;note++) {
        if (!p->arp_release[part][note]) continue;
        dsp_arp_playback(part,note,0);
        p->arp_release[part][note]=0;
    }
}

static void publish_arp(Player *p,RecordedArp event)
{
    if (p->recorded_count<RECORD_QUEUE) p->recorded[p->recorded_count++]=event;
}

static void finish_arp(Player *p,int part,uint32_t now)
{
    RecordedArp *event=&p->capture[part];
    if (!event->note.velocity) return;
    event->note.duration=bound(now-p->capture_tick[part],1,STEPS*ARP_TICKS);
    publish_arp(p,*event);
    event->note.velocity=0;
}

void player_record(Player *p,bool armed,uint32_t project)
{
    if (project!=p->record_project) {
        memset(p->capture,0,sizeof p->capture);
        p->recorded_count=0;
    } else if (!armed && p->recording) {
        for (int t=0;t<PARTS;t++) finish_arp(p,t,p->last_arp_tick);
    }
    if (armed && !p->recording) {
        const Pattern *pattern=&p->song->pattern[p->pattern];
        for (int t=0;t<PARTS;t++)
            if (p->performance_keys[t] && dsp_arp_enabled(&pattern->part[t])) release_track(p,t);
    }
    p->record_project=project;
    p->recording=armed;
}

static void release(Player *p)
{
    for (int t=0;t<PARTS;t++) {
        release_track(p,t);
        release_arp_track(p,t);
    }
}

static void switch_engine(Player *p,int track,Engine engine)
{
    if (p->engines[track]==engine) return;
    release_track(p,track);
    release_arp_track(p,track);
    p->performance_keys[track]=0;
    for (int n=0;n<NOTES;n++) if (p->live[track][n]) {
        dsp_note(track,n,0);
        p->live[track][n]=0;
    }
    p->engines[track]=engine;
}

static void apply_sound(Player *p)
{
    const Pattern *pattern=&p->song->pattern[p->pattern];
    for (int t=0;t<PARTS;t++) switch_engine(p,t,pattern->part[t].engine);
    dsp_apply(pattern,p->song->master);
    dsp_performance(p->mute,p->xy_part,p->xy_cutoff,p->xy_resonance);
}

static void set_section(Player *p)
{
    p->bpm=p->song->bpm;
    p->mute=p->transpose=0;
    if (p->arranging && p->section < p->song->sections) {
        const Section *r=&p->song->section[p->section];
        p->pattern=r->pattern;
        if (r->bpm) p->bpm=r->bpm;
        p->mute=r->mute;
        p->transpose=r->transpose;
    }
}

void player_init(Player *p,const Song *song)
{
    memset(p,0,sizeof *p);
    dsp_init();
    p->song=song;
    p->pattern=song->selected;
    p->queued_pattern=-1;
    p->meter.step=p->meter.queued=p->meter.section=-1;
    p->xy_part=-1;
    set_section(p);
    apply_sound(p);
}

void player_apply(Player *p,const Song *song)
{
    p->song=song;
    if (!p->playing) {
        p->pattern=song->selected;
        set_section(p);
    } else if (!p->arranging) p->bpm=song->bpm;
    apply_sound(p);
}

void player_apply_mix(Player *p)
{
    dsp_apply_mix(&p->song->pattern[p->pattern],p->song->master,p->mute);
}

void player_apply_edit(Player *p,bool clock,unsigned sound,bool mixer)
{
    if (clock) {
        if (!p->playing && p->pattern!=p->song->selected) {
            p->pattern=p->song->selected;
            set_section(p);
            apply_sound(p);
            return;
        }
        if (!p->playing) set_section(p);
        else if (!p->arranging) p->bpm=p->song->bpm;
    }
    if (sound&SOUND_PATTERN) {
        apply_sound(p);
        return;
    }
    const Pattern *pattern=&p->song->pattern[p->pattern];
    for (int t=0;t<PARTS;t++) if (sound&(1u<<t)) {
        switch_engine(p,t,pattern->part[t].engine);
        dsp_apply_part(&pattern->part[t],t);
    }
    if (sound&SOUND_EFFECTS) dsp_apply_effects(pattern);
    if (mixer) player_apply_mix(p);
    if (sound&SOUND_TRACKS) dsp_performance(p->mute,p->xy_part,p->xy_cutoff,p->xy_resonance);
}

void player_queue_pattern(Player *p,int pattern)
{
    if (!p->playing || p->arranging) return;
    p->queued_pattern=(unsigned)pattern<PATTERNS && pattern!=p->pattern ? pattern : -1;
}

void player_play(Player *p,bool playing)
{
    if (playing==p->playing || (playing && p->song->song_mode && !p->song->sections)) return;
    if (!playing)
        for (int t=0;t<PARTS;t++) finish_arp(p,t,p->last_arp_tick);
    release(p);
    p->playing=playing;
    p->started=false;
    p->queued_pattern=-1;
    p->song_frames=0;
    p->arranging=playing && p->song->song_mode && p->song->sections;
    p->section=p->repeat=0;
    p->pattern=p->song->selected;
    p->phase=p->fraction=0;
    if (playing) { p->elapsed_steps=0; p->meter.record_ticks=0; p->last_arp_tick=UINT32_MAX; }
    p->step=0;
    set_section(p);
    apply_sound(p);
}

void player_note_from(Player *p,NoteSource source,int part,int note,int velocity)
{
    if ((unsigned)source>=NOTE_SOURCES || (unsigned)part>=PARTS || (unsigned)note>=NOTES) return;
    uint8_t *flags=&p->live[part][note], mask=1u<<source;
    const uint8_t performance=(1u<<NOTE_KEYS)|(1u<<NOTE_CHORD)|(1u<<NOTE_MIDI);
    const bool had_key=(*flags & performance)!=0;
    if (velocity) {
        const Part *track=&p->song->pattern[p->pattern].part[part];
        if (!had_key && !p->performance_keys[part] && (mask & performance) && dsp_arp_enabled(track)) {
            release_arp_track(p,part);
            if (p->recording) release_track(p,part);
        }
        const bool engaged=*flags || p->held[part][note];
        *flags|=mask;
        if (!had_key && (mask & performance)) p->performance_keys[part]++;
        if (!engaged || track->engine==DRUM_X)
            dsp_note(part,note,velocity);
    } else {
        const bool engaged=*flags || p->held[part][note];
        *flags&=~mask;
        if (had_key && !(*flags & performance)) p->performance_keys[part]--;
        if (engaged && !*flags && !p->held[part][note]) dsp_note(part,note,0);
    }
}

void player_note(Player *p,int part,int note,int velocity)
{
    player_note_from(p,NOTE_KEYS,part,note,velocity);
}

void player_xy(Player *p,int part,int cutoff,int resonance)
{
    p->xy_part=(unsigned)part < PARTS ? part : -1;
    p->xy_cutoff=cutoff;
    p->xy_resonance=resonance;
    dsp_performance(p->mute,p->xy_part,cutoff,resonance);
}

void player_panic(Player *p)
{
    player_play(p,false);
    memset(p->live,0,sizeof p->live);
    memset(p->performance_keys,0,sizeof p->performance_keys);
    player_xy(p,-1,0,0);
    dsp_panic();
}

static void enter_step(Player *p,const Pattern *pattern)
{
    for (int t=0;t<PARTS;t++) {
        const Part *track=&pattern->part[t];
        if (p->mute & (1u<<t)) continue;
        if (track->engine==DRUM_X) {
            for (int lane=0;lane<LANES;lane++) {
                int velocity=track->hits[p->step][lane];
                if (velocity) dsp_note(t,60+lane,velocity);
            }
            continue;
        }
        if (p->recording && p->performance_keys[t] && dsp_arp_enabled(track)) continue;
        for (int n=0;n<NOTES;n++) {
            int velocity=track->notes[p->step][n], pitch=n+p->transpose;
            if (velocity && (unsigned)pitch<NOTES) {
                if (!p->live[t][pitch]) {
                    if (p->held[t][pitch]) dsp_note(t,pitch,0);
                    dsp_note(t,pitch,velocity);
                }
                const uint32_t duration=track->duration[p->step][n] ?
                    track->duration[p->step][n] : track->gates[p->step];
                const uint32_t end=p->elapsed_steps*NOTE_TICKS+duration;
                if (!(p->held_tracks&(1u<<t)) || end<p->next_release[t])
                    p->next_release[t]=end;
                p->held[t][pitch]=1;
                p->release_tick[t][pitch]=end;
                p->held_tracks|=1u<<t;
            }
        }
    }
}

static void gate_notes(Player *p,uint32_t tick)
{
    for (int t=0;t<PARTS;t++) {
        if (!(p->held_tracks&(1u<<t)) || tick<p->next_release[t]) continue;
        uint32_t next=UINT32_MAX;
        for (int pitch=0;pitch<NOTES;pitch++) {
            if (!p->held[t][pitch]) continue;
            const uint32_t end=p->release_tick[t][pitch];
            if (end>tick) {
                if (end<next) next=end;
                continue;
            }
            p->held[t][pitch]=0;
            if (!p->live[t][pitch]) dsp_note(t,pitch,0);
        }
        if (next==UINT32_MAX) p->held_tracks&=~(1u<<t);
        p->next_release[t]=next;
    }
}

static void play_recorded_arp(Player *p,const Pattern *pattern,uint32_t tick,unsigned offset)
{
    const unsigned lowest=p->last_arp_tick==UINT32_MAX || p->last_arp_tick<tick-offset ?
        0 : p->last_arp_tick-(tick-offset)+1;
    const unsigned step_base=p->step*ARP_TICKS;
    for (int t=0;t<PARTS;t++) {
        if ((p->arp_tracks&(1u<<t)) && tick>=p->next_arp_release[t]) {
            uint32_t earliest=UINT32_MAX;
            for (int n=0;n<NOTES;n++) {
                const uint32_t end=p->arp_release[t][n];
                if (!end) continue;
                if (end>tick) {
                    if (end<earliest) earliest=end;
                } else {
                    dsp_arp_playback(t,n,0);
                    p->arp_release[t][n]=0;
                }
            }
            p->next_arp_release[t]=earliest;
            if (earliest==UINT32_MAX) p->arp_tracks&=~(1u<<t);
        }
        const Part *part=&pattern->part[t];
        if (!part->arp_count || part->engine!=ANALOG || (p->mute&(1u<<t)) ||
            (p->performance_keys[t] && dsp_arp_enabled(part))) continue;
        for (unsigned i=arp_note_at(part,step_base+lowest);
             i<part->arp_count && part->arp[i].tick<=step_base+offset;i++) {
            const ArpNote *note=&part->arp[i];
            const int pitch=note->pitch+p->transpose;
            if ((unsigned)pitch>=NOTES) continue;
            if (p->arp_release[t][pitch]) dsp_arp_playback(t,pitch,0);
            dsp_arp_playback(t,pitch,note->velocity);
            const uint32_t end=tick+note->duration;
            p->arp_release[t][pitch]=end;
            if (!(p->arp_tracks&(1u<<t)) || end<p->next_arp_release[t])
                p->next_arp_release[t]=end;
            p->arp_tracks|=1u<<t;
        }
    }
}

static void capture_arp(Player *p,unsigned offset,uint32_t tick,uint32_t limit)
{
    DspArpEvent event;
    while (dsp_arp_event(&event)) {
        const int t=event.part;
        if (!event.velocity || p->capture[t].note.velocity) finish_arp(p,t,tick);
        if (!event.velocity || !p->recording || !p->playing || !p->performance_keys[t]) continue;
        const int pitch=event.note-p->transpose;
        if ((unsigned)pitch>=NOTES) continue;
        const unsigned duration=bound(event.frames*ARP_TICKS/(limit/(p->bpm*4u)),1,STEPS*ARP_TICKS);
        const RecordedArp take={
            .note={p->step*ARP_TICKS+offset,duration,pitch,event.velocity},
            .project=p->record_project,.pattern=p->pattern,.part=t
        };
        p->capture_tick[t]=tick;
        p->capture[t]=take;
        publish_arp(p,take);
    }
}

static int next_section(const Player *p)
{
    if (p->section+1<p->song->sections) return p->section+1;
    return p->song->loop && p->song->sections ? 0 : -1;
}

static void boundary(Player *p)
{
    const int old_pattern=p->pattern, old_section=p->section;
    p->step=0;
    if (p->arranging) {
        if (p->section>=p->song->sections || ++p->repeat>=p->song->section[p->section].repeats) {
            int next=next_section(p);
            if (next<0) { player_play(p,false); return; }
            if (next==0) p->song_frames=0;
            p->section=next;
            p->repeat=0;
        }
        set_section(p);
    } else if (p->queued_pattern>=0) {
        p->pattern=p->queued_pattern;
        p->queued_pattern=-1;
    }
    if (old_pattern!=p->pattern || old_section!=p->section) release(p);
    apply_sound(p);
}

static uint32_t step_length(const Player *p)
{
    uint32_t swing = (STEP_CLOCK / 100u) * p->song->swing;
    return p->step & 1 ? STEP_CLOCK - swing : STEP_CLOCK + swing;
}

/* Match the 3DS output level without changing project mixer levels. The
   linked soft knee keeps extreme peaks within PCM16 and preserves panning. */
static void output_frame(Player *p,const int32_t *in,int16_t *out)
{
    int left=bound(in[0],-32767,32767)*5/2;
    int right=bound(in[1],-32767,32767)*5/2;
    int peak=left<0 ? -left : left;
    int other=right<0 ? -right : right;
    if (other>peak) peak=other;
    if (peak>OUTPUT_KNEE) {
        int excess=peak-OUTPUT_KNEE, range=OUTPUT_CEILING-OUTPUT_KNEE;
        int limited=OUTPUT_KNEE+range*excess/(range+excess);
        int gain=(limited<<14)/peak;
        left=left*gain/16384;
        right=right*gain/16384;
        p->meter.clips++;
    }
    out[0]=(int16_t)left;
    out[1]=(int16_t)right;
}

void player_render(Player *p, int16_t *pcm, unsigned frames)
{
    int32_t mix[QUANTUM * 2];
    for (unsigned at = 0; at + QUANTUM <= frames; at += QUANTUM) {
        const Pattern *pattern = &p->song->pattern[p->pattern];
        uint32_t arp_tick=0, arp_offset=0, length=STEP_CLOCK;
        const bool start = p->playing && !p->started;
        if (start) {
            p->started = true;
            enter_step(p, pattern);
        }
        if (p->playing) {
            uint32_t limit = step_length(p);
            if (p->fraction >= limit) {
                const uint32_t end=(p->elapsed_steps+1)*ARP_TICKS-1;
                if (p->last_arp_tick!=end) {
                    play_recorded_arp(p,pattern,end,ARP_TICKS-1);
                    p->last_arp_tick=end;
                }
                p->fraction -= limit;
                p->elapsed_steps++;
                gate_notes(p,p->elapsed_steps*NOTE_TICKS);
                if (++p->step >= pattern->length) {
                    boundary(p);
                    pattern=&p->song->pattern[p->pattern];
                }
                if (p->playing) enter_step(p,pattern);
                limit = step_length(p);
            }
            if (p->playing) {
                p->meter.record_ticks=p->elapsed_steps*NOTE_TICKS+
                    bound(p->fraction*NOTE_TICKS/limit,0,NOTE_TICKS-1);
                gate_notes(p,p->meter.record_ticks);
                length=limit;
                arp_offset=p->fraction*ARP_TICKS/limit;
                arp_tick=p->elapsed_steps*ARP_TICKS+arp_offset;
                if (arp_tick!=p->last_arp_tick) {
                    play_recorded_arp(p,pattern,arp_tick,arp_offset);
                    p->last_arp_tick=arp_tick;
                }
                p->fraction+=(unsigned)p->bpm*4u*QUANTUM;
            }
        }
        unsigned quarter=SAMPLE_RATE*60u/(unsigned)p->bpm;
        dsp_render(mix, &p->meter, quarter, p->phase % quarter, p->playing, start);
        capture_arp(p,arp_offset,arp_tick,length);
        if (p->playing && p->arranging) p->song_frames+=QUANTUM;
        if (p->playing) p->phase = (p->phase + QUANTUM) % quarter;
        for (unsigned i=0;i<QUANTUM*2;i+=2)
            output_frame(p,mix+i,pcm+at*2+i);
        p->meter.chunks++;
    }
    scope_push(&p->scope, &p->meter.scope, pcm, frames - frames % QUANTUM);
    p->meter.step = p->playing ? p->step : -1;
    p->meter.active = p->pattern;
    p->meter.section=p->playing && p->arranging ? p->section : -1;
    p->meter.repeat=p->repeat;
    p->meter.song_elapsed_ms=(unsigned)(p->song_frames*10u/(SAMPLE_RATE/100u));
    int next=next_section(p);
    p->meter.queued=p->arranging ? (next>=0 ? p->song->section[next].pattern : -1)
                                 : p->queued_pattern;
    p->meter.record_step=p->meter.step;
    p->meter.record_pattern=p->pattern;
    if (p->playing && p->fraction*2u>=step_length(p)) {
        const Pattern *pattern=&p->song->pattern[p->pattern];
        if (p->step+1<pattern->length) p->meter.record_step++;
        else if (!p->arranging) {
            p->meter.record_pattern=p->queued_pattern<0 ? p->pattern : p->queued_pattern;
            p->meter.record_step=0;
        } else if (p->section<p->song->sections &&
                   p->repeat+1<p->song->section[p->section].repeats)
            p->meter.record_step=0;
        else if (next>=0) {
            p->meter.record_pattern=p->song->section[next].pattern;
            p->meter.record_step=0;
        }
    }
    p->meter.playing = p->playing;
}
