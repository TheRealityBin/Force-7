#!/usr/bin/env python3
"""Ace Combat 3: Electrosphere — PC recomp build script.

Builds the Windows game from YOUR OWN disc images. Nothing from the game is shipped with this project:
the game code is read from the discs and statically recompiled to C on your machine, then compiled.

  python build.py --jp1 "AC3 (Japan) (Disc 1).bin" --jp2 "AC3 (Japan) (Disc 2).bin" --usa "AC3 (USA).bin"

Any subset works (the Japanese version needs disc 1; disc 2 is used at runtime only).
Needs: Python 3.8+, and a MinGW-w64 gcc (e.g. w64devkit or MSYS2) on PATH. On Linux, cross-compile with
  --cc x86_64-w64-mingw32-gcc
Output goes to dist/ (AC3Launcher.exe, ac3.exe, ac3_us.exe, data files). Run AC3Launcher.exe.
"""
import argparse, os, sys, struct, shutil, subprocess, json, concurrent.futures as cf

ROOT = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(ROOT, 'tools')); sys.path.insert(0, os.path.join(ROOT, 'recomp'))
from iso import Disc                      # noqa: E402
from font_from_disc import build_fnt      # noqa: E402

VERSIONS = {
    # prefix, main program on disc, overlay prefixes, heap base, text range, overlay ends
    'jp':  dict(main='ACE3.BIN', packed=False, pfx='jp', ovl=('jpo1', 'jpo2'), base=0x800cc018,
                text=(0x80025000, 0x800b0200), ovl_hi=(0x800ddaa0, 0x80112ed8),
                roots=('jp_extra_roots.txt', 'ovl1_extra.txt', 'ovl2_extra.txt'), exe='ac3.exe', define=''),
    'usa': dict(main='ACE.BIN', packed=True, pfx='us', ovl=('uso1', 'uso2'), base=0x800ca908,
                text=(0x80025000, 0x800ae9f0), ovl_hi=None,
                roots=('us_extra_roots.txt', 'uso1_extra.txt', 'uso2_extra.txt'), exe='ac3_us.exe', define='-DGAME_US'),
}
RUNTIME = ['runtime.c', 'bios.c', 'hw.c', 'interp.c', 'gte.c', 'gpu_soft.c', 'mdec.c', 'subtitles.c', 'card.c',
           'gpu_hd.c', 'spu.c', 'subs_draw.c', 'iso.c', 'texrepl.c']

def log(*a): print('[build]', *a, flush=True)

def psy_unpack(b):
    """USA ACE.BIN 'PS-Y' -> PS-X EXE (same as src/formats/psy.c)."""
    h = struct.unpack_from('<16I', b, 0)
    if h[0] != 0x592d5350: raise ValueError('ACE.BIN is not PS-Y compressed')
    usz, off = h[4], h[5] & ~3; i = off; out = bytearray()
    nb = b[i]; i += 1; mask = (1 << nb) - 1; maxlen = 1 << (16 - nb)
    while True:
        f = b[i]; i += 1
        if not f: break
        while True:
            bit = f & 1; f >>= 1
            if not f: break
            if bit: out.append(b[i]); i += 1
            else:
                v = (b[i] << 8) | b[i + 1]; i += 2
                d = v & mask or mask + 1; l = v >> nb or maxlen
                for _ in range(l): out.append(out[-d])
    if len(out) != usz: raise ValueError('PS-Y size mismatch')
    hdr = bytearray(0x800); hdr[0:8] = b'PS-X EXE'
    struct.pack_into('<4I', hdr, 0x10, h[7], h[8], h[9], len(out)); struct.pack_into('<I', hdr, 0x30, h[15])
    return bytes(hdr) + bytes(out)

def disc_files(path):
    d = Disc(path); files = {p.strip('/').upper(): (l, s) for p, l, s in d.walk()}
    return d, files

def bpb_entry(d, files, i):
    bl, bs = files['ACE.BPH']; bph = d.read(bl, bs); n = struct.unpack_from('<I', bph, 16)[0]
    s, o = struct.unpack_from('<II', bph, 20 + 8 * i); size = (s & 0x1fffffff) * 4
    pl, _ = files['ACE.BPB']; return d.read(pl + o, size)

def extract(ver, disc, work, want_font):
    cfg = VERSIONS[ver]; d, files = disc_files(disc)
    if cfg['main'] not in files: raise SystemExit(f'{cfg["main"]} not found on {disc} - is this the right disc?')
    main = d.read(*files[cfg['main']])
    if cfg['packed']: main = psy_unpack(main)
    os.makedirs(work, exist_ok=True)
    open(f'{work}/main.exe', 'wb').write(main)
    for k in (1, 2): open(f'{work}/ovl{k}.bin', 'wb').write(bpb_entry(d, files, k))
    if want_font:
        cont = bpb_entry(d, files, 112); n = struct.unpack_from('<I', cont, 0)[0]
        offs = list(struct.unpack_from(f'<{n}I', cont, 4)) + [len(cont)]
        tim = cont[offs[6]:offs[7]]
        open(f'{work}/hudfont.fnt', 'wb').write(build_fnt(tim))
    log(ver, 'extracted main program', len(main), 'bytes, overlays, font' if want_font else '')

def recompile(ver, work, gen):
    cfg = VERSIONS[ver]; rc = os.path.join(ROOT, 'recomp'); os.makedirs(gen, exist_ok=True)
    py = sys.executable
    def run(*a): subprocess.run([py, '-I', *a], cwd=rc, check=True, stdout=subprocess.DEVNULL)
    lo, hi = cfg['text']; tmp = os.path.join(work, 'funcs')
    os.makedirs(tmp, exist_ok=True)
    run('discover.py', f'{work}/main.exe', f'{lo:08x}', f'{hi:08x}', f'{tmp}/main.json', cfg['roots'][0])
    run('recompile.py', f'{tmp}/main.json', gen, cfg['pfx'])
    for k in (1, 2):
        size = os.path.getsize(f'{work}/ovl{k}.bin')
        ohi = cfg['ovl_hi'][k - 1] if cfg['ovl_hi'] else cfg['base'] + size
        img = f'{work}/ovl{k}.bin@{cfg["base"]:08x}'
        run('discover.py', img, f'{cfg["base"]:08x}', f'{ohi:08x}', f'{tmp}/ovl{k}.json', cfg['roots'][k])
        run('recompile.py', f'{tmp}/ovl{k}.json', gen, cfg['ovl'][k - 1])
    log(ver, 'recompiled to C in', gen)

def compile_game(ver, gen, objdir, out_exe, cc, jobs):
    cfg = VERSIONS[ver]; os.makedirs(objdir, exist_ok=True)
    srcs = sorted(os.path.join(gen, f) for f in os.listdir(gen) if f.endswith('.c'))
    srcs += [os.path.join(ROOT, 'src/runtime', f) for f in RUNTIME]
    srcs += [os.path.join(ROOT, 'src/formats/psy.c'), os.path.join(ROOT, 'src/platform/win32_main.c')]
    flags = ['-O2', '-w', '-I' + os.path.join(ROOT, 'src/runtime'), '-I' + gen, '-D_WIN32_WINNT=0x0601'] + ([cfg['define']] if cfg['define'] else [])
    def one(s):
        o = os.path.join(objdir, os.path.basename(s)[:-2] + '.o')
        if os.path.exists(o) and os.path.getmtime(o) > os.path.getmtime(s): return o
        subprocess.run([cc, *flags, '-c', s, '-o', o], check=True); return o
    log(ver, f'compiling {len(srcs)} files with {cc} ({jobs} jobs)...')
    with cf.ThreadPoolExecutor(jobs) as ex: objs = list(ex.map(one, srcs))
    subprocess.run([cc, '-o', out_exe, *objs, '-mwindows', '-lgdi32', '-lwinmm', '-lopengl32', '-static'], check=True)
    log(ver, 'built', out_exe)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--jp1'); ap.add_argument('--jp2'); ap.add_argument('--usa')
    ap.add_argument('--out', default=os.path.join(ROOT, 'dist')); ap.add_argument('--work', default=os.path.join(ROOT, 'work'))
    ap.add_argument('--cc', default='gcc'); ap.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    a = ap.parse_args()
    if not (a.jp1 or a.usa): ap.error('give at least --jp1 (Japanese disc 1) or --usa')
    os.makedirs(a.out, exist_ok=True)
    for ver, disc in (('jp', a.jp1), ('usa', a.usa)):
        if not disc: continue
        work = os.path.join(a.work, ver)
        extract(ver, disc, work, want_font=(ver == 'jp'))
        gen = os.path.join(work, 'gen'); recompile(ver, work, gen)
        compile_game(ver, gen, os.path.join(work, 'obj'), os.path.join(a.out, VERSIONS[ver]['exe']), a.cc, a.jobs)
    # launcher
    subprocess.run([a.cc, '-O2', '-w', '-o', os.path.join(a.out, 'AC3Launcher.exe'), os.path.join(ROOT, 'src/launcher/launcher.c'),
                    os.path.join(ROOT, 'src/builder/gen_core.c'), '-mwindows', '-lcomdlg32', '-lcomctl32', '-lshell32', '-static'], check=True)
    # data: font from the user's disc, subtitle tables, language pack template
    os.makedirs(os.path.join(a.out, 'assets/font'), exist_ok=True); os.makedirs(os.path.join(a.out, 'lang'), exist_ok=True)
    if a.jp1: shutil.copy(os.path.join(a.work, 'jp', 'hudfont.fnt'), os.path.join(a.out, 'assets/font/hudfont.fnt'))
    if a.jp1:   # English text images: rendered from the user's own disc textures in the game font
        cmd = [sys.executable, '-I', os.path.join(ROOT, 'tools/textpack.py'), os.path.join(ROOT, 'lang/text.tsv'),
               os.path.join(a.out, 'lang/text_en.act'), '--disc', f'jp1={a.jp1}', '--font', os.path.join(a.work, 'jp', 'hudfont.fnt')]
        if a.jp2: cmd += ['--disc', f'jp2={a.jp2}']
        subprocess.run(cmd, check=True); log('rendered English text images')
    for f in ('subtitles.tsv', 'clips_jp.tsv', 'custom_pack_template.tsv', 'text.tsv', 'custom_text_template.tsv'):
        shutil.copy(os.path.join(ROOT, 'lang', f), os.path.join(a.out, 'lang', f))
    # pre-fill the launcher with the discs used for the build
    ini = os.path.join(a.out, 'ac3.ini')
    if not os.path.exists(ini):
        with open(ini, 'w') as f:
            f.write('[game]\nversion=%s\n' % ('jp' if a.jp1 else 'usa'))
            if a.jp1: f.write(f'disc1={os.path.abspath(a.jp1)}\n')
            if a.jp2: f.write(f'disc2={os.path.abspath(a.jp2)}\n')
            if a.usa: f.write(f'usa_disc={os.path.abspath(a.usa)}\n')
    shutil.copy(os.path.join(ROOT, 'README.md'), os.path.join(a.out, 'README.md')) if os.path.exists(os.path.join(ROOT, 'README.md')) else None
    log('done ->', a.out)

if __name__ == '__main__':
    main()
