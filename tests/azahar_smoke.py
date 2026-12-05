"""Local Azahar HLE smoke harness. The stub DSP component is only for emulation."""
from ctypes import *
import hashlib, os, struct, sys, wave
from pathlib import Path
from PIL import Image

core, rom, scratch, dest = map(lambda x: Path(x).resolve(),sys.argv[1:5])
scratch.mkdir(parents=True,exist_ok=True)
dest.mkdir(parents=True,exist_ok=True)
class Variable(Structure):
    _fields_=[('key',c_char_p),('value',c_char_p)]
class Game(Structure):
    _fields_=[('path',c_char_p),('data',c_void_p),('size',c_size_t),('meta',c_char_p)]
env_type = CFUNCTYPE(c_bool,c_uint,c_void_p)
video_type = CFUNCTYPE(None,c_void_p,c_uint,c_uint,c_size_t)
audio_type = CFUNCTYPE(None,c_int16,c_int16)
batch_type = CFUNCTYPE(c_size_t,POINTER(c_int16),c_size_t)
poll_type = CFUNCTYPE(None)
state_type = CFUNCTYPE(c_int16,c_uint,c_uint,c_uint,c_uint)

dll=CDLL(str(core))
directory=os.fsencode(scratch)
variables={b'citra_graphics_api':b'Software',b'citra_is_new_3ds':b'New 3DS',
           b'citra_enable_touch_touchscreen':b'enabled',b'citra_layout_option':b'default',
           b'citra_audio_emulation':b'hle',b'citra_use_cpu_jit':b'enabled'}
last_frame=None
samples=bytearray()
pixel_format=0
keys=set()
pointer=None
@env_type
def environment(cmd, data):
    global pixel_format
    if cmd==15:
        v=cast(data,POINTER(Variable)).contents
        if v.key in variables:
            v.value=variables[v.key]
            return True
        return False
    if cmd in (9,31):
        cast(data,POINTER(c_char_p))[0]=directory
        return True
    if cmd==10:
        pixel_format=cast(data,POINTER(c_uint))[0]
        return True
    if cmd==74:
        cast(data,POINTER(c_bool))[0]=True
        return True
    if cmd==52:
        cast(data,POINTER(c_uint))[0]=2
        return True
    if cmd in (16, 11, 37, 35, 67):
        return True
    return False
@video_type
def video(data,w,h,pitch):
    global last_frame
    if data and data!=c_void_p(-1).value:
        last_frame=Image.frombytes('RGB',(w,h),string_at(data,h*pitch),'raw','BGRX',pitch)
@audio_type
def audio(l,r):
    samples.extend(struct.pack('<hh',l,r))
@batch_type
def batch(ptr,frames):
    samples.extend(string_at(ptr,frames*4))
    return frames
@poll_type
def poll(): pass
@state_type
def state(port,device,index,code):
    if device==1: return int(code in keys)
    if device==6 and pointer:
        if code==0: return int(pointer[0]/400*65534-32767)
        if code==1: return int(pointer[1]/480*65534-32767)
        if code==2: return 1
    return 0
for name, cb in [('environment',environment),('video_refresh',video),('audio_sample',audio),
                 ('audio_sample_batch',batch),('input_poll',poll),('input_state',state)]:
    getattr(dll,'retro_set_'+name)(cb)

def run(n):
    for _ in range(n): dll.retro_run()

def button(key):
    keys.add(key);run(6);keys.remove(key);run(8)

def touch(x,y):
    global pointer
    pointer=(40+x,240+y)
    run(6)
    pointer=None
    run(8)

def capture(name):
    if last_frame is None: raise RuntimeError('No frame')
    last_frame.save(dest/(name+'.png'))

dll.retro_init()
if len(sys.argv)>5 and sys.argv[5]=='hle':
    firmware=bytearray(0x302)
    struct.pack_into('<4sIH4xB',firmware,0x100,b'DSP1',len(firmware),0,1)
    struct.pack_into('<III',firmware,0x120,0x300,0,2)
    firmware[0x130:0x150]=hashlib.sha256(bytes(2)).digest()
    sd=scratch/'Azahar'/'sdmc'/'3ds'
    sd.mkdir(parents=True,exist_ok=True)
    if not (sd/'dspfirm.cdc').exists():
        (sd/'dspfirm.cdc').write_bytes(firmware)
dll.retro_load_game.restype=c_bool
game=Game(os.fsencode(rom),None,0,None)
assert dll.retro_load_game(byref(game))
print('Loaded',rom.name, 'pixel format',pixel_format,flush=True)
for _ in range(24):
    run(12)
    if last_frame and last_frame.getpixel((10,10))!=(0,0,0): break
assert last_frame and last_frame.getpixel((10,10))!=(0,0,0), "Boot screen did not render"
run(12)
print('Image',last_frame.size if last_frame else None, 'samples',len(samples)//4,flush=True)
capture('01-panorama-play')
home_frame=last_frame.copy()
button(2)
capture('01-panorama-after-select')
assert last_frame.crop((7,36,393,184)).tobytes()!=home_frame.crop((7,36,393,184)).tobytes()
button(2)
assert last_frame.crop((7,36,393,184)).tobytes()==home_frame.crop((7,36,393,184)).tobytes()
# Y opens PATTERNS on PLAY; A picks LENGTH, right selects 64, and down selects REPEAT.
button(1)
button(8)
capture('01-pattern-length')
button(7)
button(5)
button(8)
button(0)
button(3)  # START
run(45)
capture('02-performance-playing')
button(11)  # SOUND
capture('02-sound')
touch(269,18)
capture('03-save-preset')
touch(135,85)
capture('04-keyboard-text')
touch(115,213)
touch(261,207)
button(2)
capture('05-swapped')
button(2)
button(11)  # STEP
touch(140,113)
capture('06-sequencer')
touch(225,221)
capture('07-chords')
touch(45,192)
touch(15,192)
touch(60,192)
touch(60,149)
touch(103,190)
touch(202,149)
capture('08-build-chords')
touch(130,65)
capture('09-custom-chords')
touch(277,64)
touch(33,96)
touch(228,63)
touch(155,62)
touch(245,113)
capture('10-xy')
touch(257,223)
touch(161,63)
touch(161,63)
touch(48,65)
capture('11-song')
button(3)
run(32)
button(3)
touch(293,223)
touch(44,158)
capture('12-projects')
touch(85,187)
capture('13-save-project')
touch(254,213)
project=scratch/'Azahar'/'sdmc'/'3ds'/'smksynth'/'songs'/'project-05.smksong'
# The v3 project is larger. Wait for the atomic rename before issuing more touches.
for _ in range(24):
    if project.exists(): break
    run(8)
assert project.exists()
run(16)
touch(283,187)
touch(280,158)
capture('14-diagnostics')
run(45)
sd_root=scratch/'Azahar'/'sdmc'/'3ds'/'smksynth'
project=sd_root/'songs'/'project-05.smksong'
log=sd_root/'logs'/'diagnostics.txt'
assert project.read_bytes()[:9] == b'SMKSONG\0\x03'
assert 'NDSP result: 0x00000000' in log.read_text()
print('SD project and diagnostics validated.',flush=True)
with wave.open(str(dest/'emulator-output.wav'),'wb') as f:
    f.setparams((2,2,32768,0,'NONE','none'))
    f.writeframes(samples)
s=struct.unpack('<'+'h'*(len(samples)//2),samples)
print('Audio frames',len(s)//2,'peak',max(map(abs,s),default=0),'nonzero',sum(v!=0 for v in s),
      'stereo differences',sum(a!=b for a,b in zip(s[::2],s[1::2])),flush=True)
assert max(map(abs,s),default=0)>100
assert any(a!=b for a,b in zip(s[::2],s[1::2]))
dll.retro_unload_game()
dll.retro_deinit()
