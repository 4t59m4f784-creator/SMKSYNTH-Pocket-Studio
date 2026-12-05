/* SPDX-License-Identifier: GPL-3.0-only */
#include "studio.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { LEGACY_PATTERNS = 8, LEGACY_NOTES = 60, LEGACY_BASE = 36, OLD_STEPS = 64, OLD_ARP_CAPACITY = 512 };
typedef struct {
    uint8_t patch[PATCH], engine, preset, mix[7];
    uint8_t notes[OLD_STEPS][LEGACY_NOTES], gates[OLD_STEPS], hits[OLD_STEPS][LANES];
} LegacyPart;
typedef struct { uint8_t length, fx[FX_PARAMS]; LegacyPart part[PARTS]; } LegacyPattern;
typedef struct {
    char name[24];
    uint8_t bpm, master, selected, swing;
    LegacyPattern pattern[LEGACY_PATTERNS];
} LegacySong;
typedef struct {
    uint8_t patch[PATCH], engine, preset, mix[7];
    uint8_t notes[OLD_STEPS][NOTES], gates[OLD_STEPS], hits[OLD_STEPS][LANES];
    char personal[NAME_BYTES];
    uint16_t duration[OLD_STEPS][NOTES], arp_count;
    ArpNote arp[OLD_ARP_CAPACITY];
} OldPart;
enum {
    SONG_BYTES = offsetof(Song,next_color) + 1,
    OLD_TAIL = offsetof(Song,pattern_color) - offsetof(Song,title),
    V2_PART = offsetof(OldPart,personal) + NAME_BYTES,
    V3_PART = offsetof(OldPart,arp_count),
    V4_PART = sizeof(OldPart),
    V2_TITLE = 28 + PATTERNS * (12 + PARTS * V2_PART),
    V3_TITLE = 28 + PATTERNS * (12 + PARTS * V3_PART),
    V4_TITLE = 28 + PATTERNS * (12 + PARTS * V4_PART),
    V2_SIZE = V2_TITLE + OLD_TAIL,
    V3_SIZE = V3_TITLE + OLD_TAIL,
    V4_SIZE = V4_TITLE + OLD_TAIL
};
_Static_assert(sizeof(LegacySong) == 144284, "C1 file layout");
_Static_assert(V2_PART==8889 && V2_SIZE==572815,"C2/C3 file layout");
_Static_assert(V3_SIZE==1621455 && V4_SIZE==1818191,"C3.1–C3.4 file layout");
static const uint8_t signature[12] = {'S','M','K','S','O','N','G',0,5,0,0,0};
static const uint8_t preset_signature[12] = {'S','M','K','P','R','E','S','T',1,0,0,0};

static void add(Part *part, int step, int pitch, int vel, int gate)
{
    part->notes[step][pitch - BASE_NOTE] = vel;
    part->gates[step] = gate;
}

static void defaults(Song *song, bool demo)
{
    memset(song, 0, sizeof *song);
    if (demo) strcpy(song->title, "Midnight Circuit");
    song->bpm = 114;
    song->master = 72;
    for (unsigned p = 0; p < PATTERNS; ++p) {
        Pattern *pattern = &song->pattern[p];
        pattern->length = demo && p < 2 ? 32 : 16;
        const uint8_t fx[FX_PARAMS] = {38, 45, 25, 3, 43, 65, 32, 72, 60, 16, 46};
        memcpy(pattern->fx, fx, sizeof fx);
        for (unsigned i = 0; i < PARTS; ++i) {
            Part *part = &pattern->part[i];
            dsp_patch(part, i == 3 ? DRUM_X : ANALOG, i == 3 ? 1 : (int[]){0, 2, 1}[i]);
            part->mix[LEVEL] = (uint8_t[]){84, 66, 65, 83}[i];
            part->mix[PAN] = (uint8_t[]){64, 49, 82, 64}[i];
            part->mix[CHORUS] = i == 1 ? 75 : 0;
            part->mix[DELAY] = i == 2 ? 65 : 0;
            part->mix[REVERB] = i == 3 ? 12 : 48;
            memset(part->gates, 13, sizeof part->gates);
        }
        if (!demo || p >= 2) continue;
        song_assign_color(song,p);
        Part *bass = &pattern->part[0], *pad = &pattern->part[1], *lead = &pattern->part[2];
        Part *drums = &pattern->part[3];
        dsp_set(lead, pattern, 0, 0, 0, 0, 4); /* Oscillator 1: Supersaw. */
        for (int s = 0; s < 32; ++s) {
            const int root = s < 16 ? 45 : (p ? 41 : 48);
            if (s % 4 != 1) add(bass, s, root + (s % 4 == 3 ? 7 : 0), s % 4 ? 88 : 105, 12);
            if (s % 4 == 0) {
                add(pad, s, root + 12, 75, 16);
                add(pad, s, root + (root == 45 ? 15 : 16), 69, 16);
                add(pad, s, root + 19, 66, 16);
            }
            if (s % 8 == 2 || s % 8 == 5 || s % 16 == 15)
                add(lead, s, root + (s % 8 == 5 ? 26 : 24), 86, 14);
            if (s % 4 == 0 || (p && s % 16 == 11)) drums->hits[s][0] = 108;
            if (s % 8 == 4) drums->hits[s][1] = 94;
            if (!(s % 2)) drums->hits[s][3] = s % 4 ? 88 : 68;
            if (s % 16 == 14) drums->hits[s][4] = 76;
        }
    }
}

static bool valid_length(int length)
{
    return length>=16 && length<=STEPS && length%16==0;
}

unsigned arp_note_at(const Part *part,unsigned tick)
{
    unsigned first=0,end=part->arp_count;
    while (first<end) {
        unsigned mid=(first+end)/2;
        if (part->arp[mid].tick<tick) first=mid+1;
        else end=mid;
    }
    return first;
}

bool arp_note_put(Part *part,ArpNote note)
{
    unsigned at=arp_note_at(part,note.tick);
    while (at<part->arp_count && part->arp[at].tick==note.tick && part->arp[at].pitch<note.pitch)
        at++;
    if (at==part->arp_count || part->arp[at].tick!=note.tick || part->arp[at].pitch!=note.pitch) {
        if (part->arp_count==ARP_CAPACITY) return false;
        memmove(&part->arp[at+1],&part->arp[at],(part->arp_count-at)*sizeof note);
        part->arp_count++;
    }
    part->arp[at]=note;
    return true;
}

int arp_cell_velocity(const Part *part,int step,int pitch)
{
    const unsigned end=(step+1)*ARP_TICKS;
    for (unsigned i=arp_note_at(part,step*ARP_TICKS);i<part->arp_count && part->arp[i].tick<end;i++)
        if (part->arp[i].pitch==pitch) return part->arp[i].velocity;
    return 0;
}

void arp_cell_set(Part *part,int step,int pitch,int velocity)
{
    const unsigned end=(step+1)*ARP_TICKS;
    unsigned i=arp_note_at(part,step*ARP_TICKS);
    while (i<part->arp_count && part->arp[i].tick<end) {
        if (part->arp[i].pitch!=pitch) { i++; continue; }
        if (velocity) { part->arp[i++].velocity=velocity; continue; }
        part->arp_count--;
        memmove(&part->arp[i],&part->arp[i+1],(part->arp_count-i)*sizeof part->arp[0]);
        part->arp[part->arp_count]=(ArpNote){0};
    }
}

void song_copy_edit(Song *to,const Song *from,SongEdit edit,int pattern,int track)
{
    Pattern *dst=&to->pattern[pattern];
    const Pattern *src=&from->pattern[pattern];
    switch (edit) {
    case EDIT_PATCH:
        memcpy(dst->part[track].patch,src->part[track].patch,PATCH);
        dst->part[track].engine=src->part[track].engine;
        dst->part[track].preset=src->part[track].preset;
        break;
    case EDIT_EFFECTS:
        memcpy(dst->fx,src->fx,sizeof dst->fx);
        break;
    case EDIT_CLOCK:
        to->bpm=from->bpm;
        to->swing=from->swing;
        to->selected=from->selected;
        break;
    case EDIT_ARRANGEMENT:
        to->sections=from->sections;
        to->loop=from->loop;
        to->song_mode=from->song_mode;
        memcpy(to->section,from->section,sizeof to->section);
        break;
    case EDIT_PATTERN:
        *dst=*src;
        break;
    }
}

void song_write_recorded_note(Song *song,const RecordedNote *note)
{
    Part *part=&song->pattern[note->pattern].part[note->part];
    if (note->drum) part->hits[note->step][note->pitch]=note->velocity;
    else {
        part->notes[note->step][note->pitch]=note->velocity;
        part->duration[note->step][note->pitch]=note->duration;
        if (note->gate) part->gates[note->step]=note->gate;
        if (note->edit_arp_cell) arp_cell_set(part,note->step,note->pitch,note->arp_velocity);
    }
}

void song_assign_color(Song *song,int pattern)
{
    if (song->pattern_color[pattern]) return;
    song->pattern_color[pattern]=song->next_color+1;
    song->next_color=(song->next_color+1)%PATTERN_COLORS;
}

static void migrate_colors(Song *song)
{
    for (int p=0;p<PATTERNS;p++) {
        const Pattern *pattern=&song->pattern[p];
        if (pattern_has_events(pattern,0,pattern->length)) {
            song->pattern_color[p]=p%PATTERN_COLORS+1;
            song->next_color=(song->next_color+1)%PATTERN_COLORS;
        }
    }
}

bool pattern_has_events(const Pattern *pattern,int first,int end)
{
    for (int track=0;track<PARTS;track++) {
        const Part *part=&pattern->part[track];
        if (arp_note_at(part,bound(first,0,STEPS)*ARP_TICKS)<
            arp_note_at(part,bound(end,0,STEPS)*ARP_TICKS)) return true;
        for (int step=bound(first,0,STEPS);step<bound(end,0,STEPS);step++) {
            for (int n=0;n<NOTES;n++) if (part->notes[step][n]) return true;
            for (int d=0;d<LANES;d++) if (part->hits[step][d]) return true;
        }
    }
    return false;
}

bool pattern_resize(Pattern *pattern,int length,bool repeat)
{
    const int original=pattern->length;
    if (!valid_length(original) || !valid_length(length)) return false;
    if (length==original) return true;
    if (repeat && length>original) {
        for (int track=0;track<PARTS;track++) {
            const Part *part=&pattern->part[track];
            unsigned count=0;
            for (int offset=0;offset<length;offset+=original)
                count+=arp_note_at(part,(offset+original<length ? original : length-offset)*ARP_TICKS);
            if (count>ARP_CAPACITY) return false;
        }
    }
    for (int track=0;track<PARTS;track++) {
        Part *part=&pattern->part[track];
        if (repeat && length>original) {
            /* Source rows are exclusively in the untouched original prefix. */
            for (int step=original;step<length;step++) {
                int from=step%original;
                memcpy(part->notes[step],part->notes[from],sizeof part->notes[step]);
                memcpy(part->hits[step],part->hits[from],sizeof part->hits[step]);
                part->gates[step]=part->gates[from];
                memcpy(part->duration[step],part->duration[from],sizeof part->duration[step]);
            }
        }
        const unsigned keep=arp_note_at(part,(length<original ? length : original)*ARP_TICKS);
        memset(&part->arp[keep],0,(part->arp_count-keep)*sizeof part->arp[0]);
        part->arp_count=keep;
        if (repeat && length>original) {
            for (int offset=original;offset<length;offset+=original) {
                for (unsigned i=0;i<keep && part->arp[i].tick+offset*ARP_TICKS<length*ARP_TICKS;i++) {
                    ArpNote event=part->arp[i];
                    event.tick+=offset*ARP_TICKS;
                    part->arp[part->arp_count++]=event;
                }
            }
        }
        const int clear_from=repeat && length>original ? length : length<original ? length : original;
        memset(part->notes+clear_from,0,(STEPS-clear_from)*sizeof part->notes[0]);
        memset(part->hits+clear_from,0,(STEPS-clear_from)*sizeof part->hits[0]);
        memset(part->gates+clear_from,13,STEPS-clear_from);
        memset(part->duration+clear_from,0,(STEPS-clear_from)*sizeof part->duration[0]);
    }
    pattern->length=length;
    return true;
}

unsigned song_duration_ms(const Song *song,unsigned *steps)
{
    unsigned duration=0;
    *steps=0;
    for (int i=0;i<song->sections;i++) {
        const Section *section=&song->section[i];
        const unsigned count=song->pattern[section->pattern].length*section->repeats;
        const unsigned bpm=section->bpm ? section->bpm : song->bpm;
        *steps+=count;
        duration+=(15000u*count+bpm/2)/bpm;
    }
    return duration;
}

void song_read_mixer(MixerState *mix,const Song *song)
{
    mix->master=song->master;
    for (int p=0;p<PATTERNS;p++)
        for (int t=0;t<PARTS;t++)
            memcpy(mix->track[p][t],song->pattern[p].part[t].mix,sizeof mix->track[p][t]);
}

void song_write_mixer(Song *song,const MixerState *mix)
{
    song->master=mix->master;
    for (int p=0;p<PATTERNS;p++)
        for (int t=0;t<PARTS;t++)
            memcpy(song->pattern[p].part[t].mix,mix->track[p][t],sizeof mix->track[p][t]);
}

void song_init(Song *song) { defaults(song, true); }

void song_new(Song *song, const char *title)
{
    defaults(song, false);
    snprintf(song->title, NAME_BYTES, "%s", title);
}

const char *song_title(const Song *song)
{
    return song->title[0] ? song->title : "Untitled";
}

static bool name_ok(const char *name, size_t size)
{
    return memchr(name, 0, size) != NULL;
}

bool preset_valid(const Preset *preset, Engine engine)
{
    return name_ok(preset->name, NAME_BYTES) && preset->name[0] &&
           (engine == ANALOG || (engine == DRUM_X && preset->kit < KITS));
}

bool song_valid(const Song *song)
{
    if (song->next_color>=PATTERN_COLORS) return false;
    if (!name_ok(song->title, NAME_BYTES) || song->sections > SONG_ROWS ||
        song->loop > 1 || song->song_mode > 1 || song->bpm < 40 || song->bpm > 240 ||
        song->master > 100 || song->selected >= PATTERNS || song->swing > 50) return false;
    for (int i=0;i<song->sections;i++) {
        const Section *r=&song->section[i];
        if (!name_ok(r->name,NAME_BYTES) || r->pattern>=PATTERNS || !r->repeats ||
            r->repeats>32 || r->mute>15 || (r->bpm && (r->bpm<40 || r->bpm>240)) ||
            r->transpose < -24 || r->transpose > 24) return false;
    }
    for (int i=0;i<CHORD_PADS;i++) {
        const ChordPad *pad=&song->chord[i];
        if (!name_ok(pad->name,NAME_BYTES) || pad->count>CHORD_NOTES) return false;
        for (int n=0;n<pad->count;n++)
            if (pad->note[n]>=NOTES || !pad->velocity[n] || pad->velocity[n]>127 ||
                (n && pad->note[n]<=pad->note[n-1])) return false;
    }
    for (unsigned i = 0; i < PATTERNS; ++i) {
        if (song->pattern_color[i]>PATTERN_COLORS || !name_ok(song->pattern_name[i],NAME_BYTES)) return false;
        const Pattern *p = &song->pattern[i];
        if (!valid_length(p->length)) return false;
        for (unsigned t = 0; t < PARTS; ++t) {
            const Part *q = &p->part[t];
            if (!name_ok(q->personal,NAME_BYTES) || q->engine > DRUM_X || q->preset >= (q->engine == DRUM_X ? KITS : FAVORITES + FACTORIES))
                return false;
            for (unsigned m = 0; m < sizeof q->mix; ++m)
                if (q->mix[m] > (m == MUTE || m == SOLO ? 1 : 127)) return false;
            if (q->arp_count>ARP_CAPACITY) return false;
            for (unsigned a=0;a<q->arp_count;a++) {
                const ArpNote *note=&q->arp[a];
                if (note->tick>=p->length*ARP_TICKS || !note->duration || note->duration>STEPS*ARP_TICKS ||
                    note->pitch>=NOTES || !note->velocity || note->velocity>127) return false;
                if (a && (note->tick<q->arp[a-1].tick ||
                    (note->tick==q->arp[a-1].tick && note->pitch<=q->arp[a-1].pitch))) return false;
            }
            for (unsigned s = 0; s < STEPS; ++s) {
                if (q->gates[s] < 1 || q->gates[s] > 16) return false;
                for (unsigned n = 0; n < NOTES; ++n) if (q->notes[s][n] > 127 || q->duration[s][n] > MAX_DURATION) return false;
                for (unsigned d = 0; d < LANES; ++d) if (q->hits[s][d] > 127) return false;
            }
        }
    }
    return true;
}

static uint32_t crc32(const void *data, size_t bytes)
{
    uint32_t crc = ~0u;
    const uint8_t *p = data;
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= p[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static bool save_file(const void *data, size_t size, const uint8_t *magic, const char *path)
{
    char temporary[256], backup[256];
    if (snprintf(temporary, sizeof temporary, "%s.tmp", path) >= (int)sizeof temporary ||
        snprintf(backup, sizeof backup, "%s.bak", path) >= (int)sizeof backup) return false;
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    uint32_t crc = crc32(data, size);
    const uint8_t sum[4] = {crc, crc >> 8, crc >> 16, crc >> 24};
    bool ok = fwrite(magic, 1, 12, file) == 12 &&
              fwrite(sum, 1, sizeof sum, file) == sizeof sum &&
              fwrite(data, 1, size, file) == size && fflush(file) == 0 &&
              fsync(fileno(file)) == 0;
    if (fclose(file) != 0) ok = false;
    if (ok && access(path, F_OK) == 0) {
        remove(backup);
        if (rename(path, backup) != 0) ok = false;
    }
    if (ok && rename(temporary, path) == 0) return true;
    if (access(path, F_OK) != 0) rename(backup, path);
    remove(temporary);
    return false;
}

static unsigned checksum(const uint8_t *header)
{
    uint32_t crc=0;
    for (unsigned i=0;i<4;i++) crc|=(uint32_t)header[12+i]<<(8*i);
    return crc;
}

bool song_save(const Song *song,const char *path)
{
    return song_valid(song) && save_file(song,SONG_BYTES,signature,path);
}

bool song_decode(Song *song,const void *data,size_t len)
{
    if (len==SONG_BYTES || len==sizeof *song) {
        if (len==SONG_BYTES) memset(song,0,sizeof *song);
        memcpy(song,data,len);
        return song_valid(song);
    }
    if (len==V2_SIZE || len==V3_SIZE || len==V4_SIZE || len==V4_SIZE+1) {
        const unsigned part_bytes=len==V2_SIZE ? V2_PART : len==V3_SIZE ? V3_PART : V4_PART;
        const unsigned pattern_bytes=12+PARTS*part_bytes;
        const uint8_t *bytes=data;
        memset(song,0,sizeof *song);
        memcpy(song,bytes,28);
        for (int p=0;p<PATTERNS;p++) {
            const uint8_t *old=bytes+28+p*pattern_bytes;
            Pattern *pattern=&song->pattern[p];
            memcpy(pattern,old,12);
            for (int t=0;t<PARTS;t++) {
                const uint8_t *src=old+12+t*part_bytes;
                Part *dst=&pattern->part[t];
                memcpy(dst->patch,src+offsetof(OldPart,patch),sizeof dst->patch);
                dst->engine=src[offsetof(OldPart,engine)];
                dst->preset=src[offsetof(OldPart,preset)];
                memcpy(dst->mix,src+offsetof(OldPart,mix),sizeof dst->mix);
                memcpy(dst->notes,src+offsetof(OldPart,notes),sizeof(((OldPart *)0)->notes));
                memset(dst->gates,13,sizeof dst->gates);
                memcpy(dst->gates,src+offsetof(OldPart,gates),sizeof(((OldPart *)0)->gates));
                memcpy(dst->hits,src+offsetof(OldPart,hits),sizeof(((OldPart *)0)->hits));
                memcpy(dst->personal,src+offsetof(OldPart,personal),sizeof dst->personal);
                if (part_bytes>=V3_PART)
                    memcpy(dst->duration,src+offsetof(OldPart,duration),sizeof(((OldPart *)0)->duration));
                if (part_bytes==V4_PART) {
                    memcpy(&dst->arp_count,src+offsetof(OldPart,arp_count),sizeof dst->arp_count);
                    memcpy(dst->arp,src+offsetof(OldPart,arp),sizeof(((OldPart *)0)->arp));
                }
                if (dst->arp_count>OLD_ARP_CAPACITY || pattern->length>OLD_STEPS) return false;
            }
        }
        memcpy(song->title,bytes+28+PATTERNS*pattern_bytes,OLD_TAIL);
        migrate_colors(song);
        return song_valid(song);
    }
    if (len!=sizeof(LegacySong)) return false;
    const LegacySong *old=data;
    if (!name_ok(old->name,sizeof old->name) || old->selected>=LEGACY_PATTERNS) return false;
    song_new(song,old->name);
    song->selected=old->selected;
    song->bpm=old->bpm;
    song->master=old->master;
    song->swing=old->swing;
    for (int p=0;p<LEGACY_PATTERNS;p++) {
        const LegacyPattern *before=&old->pattern[p];
        Pattern *after=&song->pattern[p];
        after->length=before->length;
        memcpy(after->fx,before->fx,sizeof after->fx);
        for (int t=0;t<PARTS;t++) {
            const LegacyPart *src=&before->part[t];
            Part *dst=&after->part[t];
            memcpy(dst->patch,src->patch,PATCH);
            dst->engine=src->engine;
            dst->preset=src->preset;
            memcpy(dst->mix,src->mix,sizeof dst->mix);
            memcpy(dst->gates,src->gates,sizeof src->gates);
            memcpy(dst->hits,src->hits,sizeof src->hits);
            for (int i=0;i<OLD_STEPS;i++)
                memcpy(dst->notes[i]+LEGACY_BASE,src->notes[i],LEGACY_NOTES);
        }
    }
    migrate_colors(song);
    return song_valid(song);
}

static bool read_song(Song *song,const char *path)
{
    uint8_t header[16];
    static uint8_t old[V4_SIZE];
    FILE *file=fopen(path,"rb");
    if (!file) return false;
    bool header_ok=fread(header,1,sizeof header,file)==sizeof header &&
        memcmp(header,signature,8)==0 && !header[9] && !header[10] && !header[11];
    const unsigned version=header_ok ? header[8] : 0;
    void *data=version==5 ? (void *)song : old;
    size_t size=version==1 ? sizeof(LegacySong) : version==2 ? V2_SIZE : version==3 ? V3_SIZE : version==4 ? V4_SIZE : SONG_BYTES;
    if (version==5) memset(song,0,sizeof *song);
    bool ok=version>=1 && version<=5 && fread(data,1,size,file)==size &&
        fgetc(file)==EOF && !ferror(file) && checksum(header)==crc32(data,size);
    fclose(file);
    return ok && (version==5 ? song_valid(song) : song_decode(song,data,size));
}

bool song_load(Song *song,const char *path)
{
    if (read_song(song,path)) return true;
    char backup[256];
    return snprintf(backup,sizeof backup,"%s.bak",path)<(int)sizeof backup && read_song(song,backup);
}

static bool read_preset(Preset *preset,Engine engine,const char *path)
{
    FILE *file=fopen(path,"rb");
    if (!file) return false;
    uint8_t header[16];
    bool ok=fread(header,1,sizeof header,file)==sizeof header &&
        memcmp(header,preset_signature,10)==0 && header[10]==engine && !header[11] &&
        fread(preset,1,sizeof *preset,file)==sizeof *preset && fgetc(file)==EOF &&
        !ferror(file) && checksum(header)==crc32(preset,sizeof *preset) && preset_valid(preset,engine);
    fclose(file);
    return ok;
}

bool preset_load(Preset *preset,Engine engine,const char *path)
{
    if (read_preset(preset,engine,path)) return true;
    char backup[256];
    return snprintf(backup,sizeof backup,"%s.bak",path)<(int)sizeof backup &&
        read_preset(preset,engine,backup);
}

bool preset_save(const Preset *preset,Engine engine,const char *path)
{
    uint8_t magic[12];
    memcpy(magic,preset_signature,sizeof magic);
    magic[10]=engine;
    return preset_valid(preset,engine) && save_file(preset,sizeof *preset,magic,path);
}

static bool read_title(const char *path,char name[NAME_BYTES])
{
    FILE *file=fopen(path,"rb");
    if (!file) return false;
    uint8_t header[16];
    bool ok=fread(header,1,sizeof header,file)==sizeof header && !memcmp(header,signature,8);
    size_t bytes=0;
    if (ok && header[8]==1) bytes=sizeof(((LegacySong *)0)->name);
    if (ok && (header[8]>=2 && header[8]<=5) &&
        !fseek(file,header[8]==2 ? V2_TITLE : header[8]==3 ? V3_TITLE : header[8]==4 ? V4_TITLE : offsetof(Song,title),SEEK_CUR)) bytes=NAME_BYTES;
    ok=bytes && fread(name,1,bytes,file)==bytes && name_ok(name,bytes);
    fclose(file);
    return ok;
}

bool song_title_at(const char *path,char name[NAME_BYTES])
{
    memset(name,0,NAME_BYTES);
    if (!read_title(path,name)) {
        char backup[256];
        if (snprintf(backup,sizeof backup,"%s.bak",path)>=(int)sizeof backup || !read_title(backup,name)) {
            name[0]=0;
            return false;
        }
    }
    if (!*name) strcpy(name,"Untitled");
    return true;
}
