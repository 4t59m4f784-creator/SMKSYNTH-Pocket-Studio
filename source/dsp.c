/* SPDX-License-Identifier: GPL-3.0-only */
/* Single instance of SMKSYNTH's host DSP. Based on the MPC Core.c adapter. */
#include "studio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BOARD_SMK37 1
#define OBV_HOST 1
#define OBV_WASM 1
#define printf(...) ((void)0)
static MidiExpression pocket_midi;
static unsigned pocket_beat_phase;
static int pocket_starting, pocket_running;
#include "firmware/src/obervave.c"
#undef printf
static void platform_poll(void) {}

_Static_assert(NV == 8 && CTL == QUANTUM && FS == SAMPLE_RATE, "DSP topology");
_Static_assert(PATCH_BYTES == PATCH && NPART == PARTS && NPROG == FACTORIES, "Patch topology");
const char *const kit_names[KITS] = {"808", "909", "606", "707", "DRUM-X"};
const char *const lane_names[LANES] = {"KICK","SNARE","CLAP","HAT CL","HAT OP","TOM","RIM","BELL"};

static const uint8_t favorites[FAVORITES][PATCH] = {
#include "favorites.inc"
};

void dsp_init(void)
{
    pocket_midi=(MidiExpression){0};
    arp_qr=arp_qw=0;
    fx_used=0;
    memset(fx_mem,0,sizeof fx_mem);
    engine_init();
    mout_blocked = 1;
    ctl_cc7 = 112;
}

static const factory_t *factory(int index)
{
    if ((unsigned)index < NFACT) return &FACTORY[index];
    if ((unsigned)index < NFACT + NVIBE) return &FACT_VIBE[index - NFACT];
    return &FACT_INIT;
}

const char *dsp_preset_name(Engine engine, int index)
{
    static char name[11];
    if (engine == DRUM_X) return kit_names[bound(index, 0, KITS - 1)];
    if (index >= FAVORITES) return factory(index - FAVORITES)->name;
    memcpy(name, favorites[bound(index, 0, FAVORITES - 1)] + NPARAM, 10);
    name[10] = 0;
    return name;
}

void dsp_name(const Part *part, char name[11])
{
    memcpy(name, part->patch + NPARAM, 10);
    name[10] = 0;
    for (int i = 9; i >= 0 && name[i] == ' '; --i) name[i] = 0;
}

void dsp_patch(Part *part, Engine engine, int index)
{
    patch_t patch;
    index = bound(index, 0, engine == DRUM_X ? KITS - 1 : FACTORIES + FAVORITES - 1);
    if (engine == DRUM_X) obv_drums_preset(&patch, index);
    else if (index < FAVORITES) memcpy(patch.v, favorites[index], PATCH);
    else patch_from_factory(&patch, factory(index - FAVORITES));
    obv_patch_sanitize(&patch);
    part->personal[0] = 0;
    part->engine = engine;
    part->preset = index;
    memcpy(part->patch, patch.v, PATCH);
}

static const int8_t params[][4][4] = {
    {{P_O1_WAVE,P_O1_PW,P_O1_LVL,P_NOISE},{P_O2_WAVE,P_O2_PW,P_O2_LVL,P_O2_SEMI},
     {P_SYNC,P_XMOD,P_ENV_O2,P_O2_FINE},{80,81,82,83}},
    {{P_CUTOFF,P_RESO,P_FTYPE,P_FMORPH},{P_FENV_AMT,P_KEYTRK,P_DRIVE,P_VEL_FLT}},
    {{P_AA,P_AD,P_AS,P_AR},{P_FA,P_FD,P_FS,P_FR}},
    {{P_LFO_SHAPE,P_LFO_RATE,P_LFO_DELAY,P_LFO_PHASE},{P_LFO_PITCH,P_LFO_PWM,P_LFO_FLT,P_LFO_AMP},
     {P_LFO_PITCH_TO,P_LFO_PWM_TO,P_MOD_DEPTH,P_VINTAGE}},
    {{P_MODE,P_UNI_N,P_UNI_DET,P_GLIDE},{P_SPREAD,P_BEND,P_VOLUME,P_VEL_AMP},
     {P_ARP_MODE,P_ARP_DIV,P_ARP_OCT,P_ARP_GATE}},
    {{P_CHO_RATE,P_CHO_DEPTH,P_CHO_MIX,-1},{P_DLY_TIME,P_DLY_FB,P_DLY_TONE,P_DLY_MIX},
     {P_REV_SIZE,P_REV_DAMP,P_REV_PRE,P_REV_MIX}}
};

int dsp_groups(int engine, int group)
{
    static const uint8_t counts[] = {4, 2, 2, 3, 3, 3};
    return engine == DRUM_X ? 2 : counts[group];
}

static int parameter_id(int engine, int group, int bank, int row, int lane)
{
    if (engine == ANALOG) return params[group][bank][row];
    const int sound[] = {DP_LEVEL[lane], DP_PITCH[lane], DP_DECAY[lane], P_O2_SEMI};
    const int kit[] = {DP_MORPH, DP_TONE, DP_LENGTH, DP_FOLD};
    return bank ? kit[row] : sound[row];
}

Parameter dsp_param(int engine, int group, int bank, int row, int lane)
{
    int id = parameter_id(engine, group, bank, row, lane);
    if (id < 0) return (Parameter){0};
    if (id >= PATCH) {
        static const char *const sub_wave[] = {"SQUARE", "SAW"};
        static const char *const sub_oct[] = {"-1 OCT", "-2 OCT"};
        const Parameter sub[] = {{"SUPER MIX",0,127},{"SUB WAVE",sub_wave,1},
                                 {"SUB OCT",sub_oct,1},{"SUB LEVEL",0,100}};
        return sub[id - PATCH];
    }
    if (engine == DRUM_X) {
        static const char *const lane_group[] = {"LEVEL","PITCH","DECAY","KIT TUNE"};
        static const char *const kit_group[] = {"MORPH","TONE","LENGTH","FOLD"};
        return (Parameter){bank ? kit_group[row] : lane_group[row],0,
            bank ? 127 : (row == 3 ? 48 : 127)};
    }
    const pdef_t *p = &PDEF[id];
    const char *const *choices = 0;
    int max = p->max;
    switch (p->kind) {
    case K_WAVE: choices = WAVE_NAME; if (id == P_O2_WAVE) max = W_BOTH; break;
    case K_FTYPE: choices = FTYPE_NAME; break;
    case K_MODE: choices = MODE_NAME; break;
    case K_LSHAPE: choices = LSHAPE_NAME; break;
    case K_LPHASE: choices = LPHASE_NAME; break;
    case K_TO: choices = TO_NAME; break;
    case K_ARP: choices = ARP_NAME; break;
    case K_DIV: choices = DIV_NAME; break;
    case K_DDIV: choices = DDIV_NAME; break;
    }
    return (Parameter){p->name,choices,max};
}

int dsp_value(const Part *part, const Pattern *pattern, int group, int bank, int row, int lane)
{
    int id = parameter_id(part->engine, group, bank, row, lane);
    if (id < 0) return 0;
    if (id >= PATCH) {
        patch_t patch;
        memcpy(patch.v, part->patch, PATCH);
        switch (id) {
        case 80: return patch_super_mix(&patch,0);
        case 81: return patch_sub_wave(&patch);
        case 82: return patch_sub_oct(&patch);
        default: return patch_sub_level(&patch);
        }
    }
    if (part->engine == ANALOG && id >= P_CHO_RATE) return pattern->fx[id - P_CHO_RATE];
    return part->patch[id];
}

void dsp_set(Part *part, Pattern *pattern, int group, int bank, int row, int lane, int value)
{
    int id = parameter_id(part->engine, group, bank, row, lane);
    Parameter param = dsp_param(part->engine, group, bank, row, lane);
    if (id < 0) return;
    value = bound(value, 0, param.max);
    if (id >= PATCH) {
        patch_t patch;
        memcpy(patch.v, part->patch, PATCH);
        if (id == 80) patch_super_mix_set(&patch, 0, value);
        else patch_sub_set(&patch, id == 81 ? (unsigned)value : patch_sub_wave(&patch),
                           id == 82 ? (unsigned)value : patch_sub_oct(&patch),
                           id == 83 ? (unsigned)value : patch_sub_level(&patch));
        memcpy(part->patch, patch.v, PATCH);
    } else if (part->engine == ANALOG && id >= P_CHO_RATE) pattern->fx[id - P_CHO_RATE] = value;
    else part->patch[id] = value;
}

static unsigned base_mute;
static uint8_t base_filter[PARTS][2];
static bool melodic[PARTS];

void dsp_performance(int mute,int part,int cutoff,int resonance)
{
    ctl_mix_off=base_mute | (unsigned)mute;
    for (int i=0;i<PARTS;i++) {
        if (!melodic[i]) continue;
        live_p[i].v[P_CUTOFF]=i==part ? bound(cutoff,0,PDEF[P_CUTOFF].max) : base_filter[i][0];
        live_p[i].v[P_RESO]=i==part ? bound(resonance,0,PDEF[P_RESO].max) : base_filter[i][1];
    }
}

void dsp_apply_mix(const Pattern *pattern,int master,unsigned section_mute)
{
    unsigned solo = 0, mute = 0;
    for (unsigned i = 0; i < PARTS; ++i) {
        const Part *p = &pattern->part[i];
        ctl_mix_lvl[i] = p->mix[LEVEL];
        ctl_mix_pan[i] = (int8_t)p->mix[PAN] - 64;
        ctl_mix_cho[i] = p->mix[CHORUS];
        ctl_mix_dly[i] = p->mix[DELAY];
        ctl_mix_rev[i] = p->mix[REVERB];
        if (p->mix[SOLO]) solo |= 1u << i;
        if (p->mix[MUTE]) mute |= 1u << i;
    }
    base_mute = mute | (solo ? ~solo & 15u : 0u);
    ctl_mix_off=base_mute | section_mute;
    ctl_m_vol=master;
}

void dsp_apply_part(const Part *part,int track)
{
    patch_t *patch=&live_p[track];
    memcpy(patch->v,part->patch,P_CHO_RATE);
    const int tail=P_CHO_RATE+FX_PARAMS;
    memcpy(patch->v+tail,part->patch+tail,PATCH-tail);
    if (part->engine==DRUM_X) {
        obv_patch_set_engine(patch,OBV_DRUMS);
        patch->v[73]=part->preset;
    } else if (obv_patch_engine(patch)!=OBV_ANALOG) {
        obv_patch_set_engine(patch,OBV_ANALOG);
    }
    for (unsigned i=0;i<P_CHO_RATE;i++)
        patch->v[i]=bound(patch->v[i],0,obv_param_max(patch,i));
    melodic[track]=part->engine==ANALOG;
    base_filter[track][0]=patch->v[P_CUTOFF];
    base_filter[track][1]=patch->v[P_RESO];
}

void dsp_apply_effects(const Pattern *pattern)
{
    for (unsigned i=0;i<FX_PARAMS;i++)
        live.v[P_CHO_RATE+i]=bound(pattern->fx[i],0,PDEF[P_CHO_RATE+i].max);
}

void dsp_apply(const Pattern *pattern, int master)
{
    for (int i=0;i<PARTS;i++) dsp_apply_part(&pattern->part[i],i);
    dsp_apply_mix(pattern,master,0);
    dsp_performance(0,-1,0,0);
    dsp_apply_effects(pattern);
}

void dsp_note(int part, int note, int velocity)
{
    mout_suppress = 1;
    if (velocity) ev_note_on((unsigned)part, (unsigned)note, (unsigned)velocity);
    else ev_note_off((unsigned)part, (unsigned)note);
    mout_suppress = 0;
}

void dsp_midi_expression(const MidiExpression *expression)
{
    pocket_midi=*expression;
}

bool dsp_arp_enabled(const Part *part)
{
    return part->engine==ANALOG && part->patch[P_ARP_MODE]!=A_OFF;
}

void dsp_arp_playback(int part,int note,int velocity)
{
    const uint8_t previous=seq_note_source;
    seq_note_source=1;
    mout_suppress=1;
    if (velocity) voice_trigger(part,note,velocity);
    else voice_release(part,note,1);
    mout_suppress=0;
    seq_note_source=previous;
}

bool dsp_arp_event(DspArpEvent *event)
{
    if (arp_qr==arp_qw) return false;
    const arpev_t *entry=&arp_q[arp_qr % AQ];
    const arp_t *state=&arp[entry->part];
    *event=(DspArpEvent){entry->part,entry->note,entry->on ? entry->vel : 0,
        live_p[entry->part].v[P_ARP_GATE]==127 ? state->period : state->gate_at};
    arp_qr++;
    return true;
}

void dsp_panic(void)
{
    ctl_panic = 2;
    engine_events();
    memset(fx_mem, 0, sizeof fx_mem);
}

void dsp_render(int32_t *out, Meter *meter, unsigned quarter, unsigned phase, bool running, bool start)
{
    ctl_ext_quarter = quarter;
    pocket_beat_phase = phase;
    pocket_running = running;
    pocket_starting = start;
    memset(out, 0, sizeof(int32_t) * QUANTUM * 2);
    engine_audio(out, QUANTUM);
    memset(meter->voices, 0, sizeof meter->voices);
    memset(meter->peaks, 0, sizeof meter->peaks);
    for (unsigned i = 0; i < NV; ++i) {
        const voice_t *v = &vc[i];
        if (v->ae.stage == E_IDLE && !v->gate) continue;
        meter->voices[v->part]++;
        int amplitude = bound(ui_vlevel[i] >> 7, 0, 255);
        if (amplitude > meter->peaks[v->part]) meter->peaks[v->part] = amplitude;
    }
    for (unsigned p = 0; p < PARTS; ++p) {
        for (unsigned l = 0; l < LANES; ++l) {
            if (drum_hit[p][l].core.active) meter->voices[p]++;
            unsigned a = drum_peak[p][l] >> 7;
            if (a > meter->peaks[p]) meter->peaks[p] = a;
        }
    }
}
