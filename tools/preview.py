#!/usr/bin/env python3
"""Build a standalone HTML preview from the same sequencer, UI and DSP as the 3DS."""
import argparse
import base64
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--zig', default='zig')
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
subprocess.run(['python3', 'tools/prepare.py'], cwd=root, check=True)
wasm = root / 'generated/pocket.wasm'
exports = ['init', 'draw', 'render', 'touch', 'release', 'button', 'timing', 'analog']
subprocess.run([
    args.zig, 'cc', '-target', 'wasm32-wasi', '-mexec-model=reactor', '-O2',
    '-fno-strict-aliasing', '-Isource', '-Igenerated', '-Igenerated/firmware/src',
    '-Igenerated/firmware/gen', 'preview/bridge.c', 'source/dsp.c', 'source/song.c',
    'source/player.c', 'source/scope.c', 'source/ui.c', '-Wl,--strip-all',
    *[f'-Wl,--export=pocket_{name}' for name in exports],
    '-o', str(wasm)], cwd=root, check=True)
def encode(path):
    return base64.b64encode(path.read_bytes()).decode()
source = (root / 'preview/index.html').read_text()
args.output.write_text(source.replace('{{WASM}}',encode(wasm)).replace(
    '{{LOGO}}',encode(root / 'generated/wordmark.png')))
