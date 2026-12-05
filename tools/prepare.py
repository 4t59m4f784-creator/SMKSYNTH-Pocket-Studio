#!/usr/bin/env python3
"""Prepare the pinned SMKSYNTH host DSP and the official Pocket artwork."""
from pathlib import Path
import shutil
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parents[1]
out = root / 'generated'
out.mkdir(exist_ok=True)
shutil.copytree(root / 'upstream' / 'firmware', out / 'firmware', dirs_exist_ok=True)
shutil.copytree(root / 'upstream' / 'tests', out / 'tests', dirs_exist_ok=True)

def revise(name, pairs):
    path = out / 'firmware/src' / name
    text = path.read_text()
    for before, after in pairs:
        assert text.count(before) == 1, (name, before)
        text = text.replace(before, after)
    path.write_text(text)

# The mixer and FX callback is sixteen samples at a time on Pocket.
revise('obv_engine.h', [
    ('fx_block(&live, quarter_len());', 'fx_block(&live, quarter_len(), n);'),
    ('        seq_tick();                             /* (may swap the pattern in) */',
     '        /* Pocket Studio dispatches musical events on its own clock. */'),
    ('mix_g[p] += (target - g0) / 2;', '''if (target != g0) {
            int32_t delta = (target - g0) / 24;
            mix_g[p] += delta ? delta : (target > g0 ? 1 : -1);
        }'''),
])
revise('obv_fx.h', [
    ('static void fx_block(const patch_t *p, uint32_t quarter)',
     'static void fx_block(const patch_t *p, uint32_t quarter, uint32_t frames)'),
    ('dly_active > HALF_FRAMES) dly_active -= HALF_FRAMES', 'dly_active > frames) dly_active -= frames'),
    ('rev_active > HALF_FRAMES) rev_active -= HALF_FRAMES', 'rev_active > frames) rev_active -= frames'),
])
revise('obv_seq.h', [
    ('static int seq_phase(uint32_t *ph) { *ph = seq_beat_cnt; return ctl_seq_run && seq_was; }',
     'static int seq_phase(uint32_t *ph) { *ph = pocket_beat_phase; return pocket_running; }'),
    ('static int seq_starting(void) { return ctl_seq_run && (!seq_was || ctl_seq_restart); }',
     'static int seq_starting(void) { return pocket_starting; }'),
])

# devkitARM newlib defines int32_t and uint32_t with a different C base type.
revise('smk_midi_layout.h', [
    ('int a=225-(int)(270u*value/(max?max:1)),px,py,qx,qy;',
     'int a=225-(int)(270u*value/(max?max:1)); int32_t px,py,qx,qy;'),
])
revise('obv_endless.h', [('  unsigned pitch;', '  uint32_t pitch;')])

fav = (root / 'assets/favorites-pfv2.bin').read_bytes()
rows = []
for i in range(8):
    slot = fav[20 + i * 86:20 + (i + 1) * 86]
    patch = bytearray(slot[:80])
    if i == 2:
        patch[63:73] = b'ANALOG PAD'
    rows.append('{' + ','.join(map(str, patch)) + '}')
(out / 'favorites.inc').write_text(',\n'.join(rows) + '\n')

brand = Image.open(root / 'assets/logo.png').convert('RGBA')
logo = brand.crop((47, 398, 1212, 627))
logo.resize((110, 22), Image.Resampling.LANCZOS).save(out / 'wordmark.png')

# Crop the leading neon S from the same original artwork as the Pocket and MPC wordmark.
# Feather the background edges without changing the proportions, color or glyph.
symbol = brand.crop((69, 415, 232, 616)).convert('RGB')
alpha = Image.new('L', symbol.size)
alpha.putdata([
    min(255, 255 * min(x, y, symbol.width-1-x, symbol.height-1-y) // 12)
    for y in range(symbol.height) for x in range(symbol.width)
])
for size, height in ((48, 43), (24, 22)):
    width = round(symbol.width * height / symbol.height)
    icon = Image.new('RGB', (size, size), '#080b12')
    icon.paste(symbol.resize((width, height), Image.Resampling.LANCZOS),
               ((size-width)//2, (size-height)//2),
               alpha.resize((width, height), Image.Resampling.LANCZOS))
    icon.save(out / f'icon-{size}.png')

banner = Image.new('RGB',(256,128),'#080b12')
draw = ImageDraw.Draw(banner)
draw.rounded_rectangle((5,5,250,122), radius=9, fill='#0e121c',outline='#253043')
draw.line((18,79,238,79),fill='#253043')
art = logo.resize((215,42), Image.Resampling.LANCZOS)
banner.paste(art,(20,25),art)
draw.text((74,88),'POCKET STUDIO  /  C4.2',fill='#e2e8f0')
banner.save(out / 'banner.png')
