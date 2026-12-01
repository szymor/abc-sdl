#!/usr/bin/env python3
"""Write the THIRD-PARTY-NOTICES.txt shipped in a package (REPAIR_PLAN R9).

    tools/make_notices.py --platform linux|windows|android --out FILE
                          [--ffmpeg PREFIX] [--components DIR]

Always included: the port's own licence, the game-content note, and the
parts compiled into the program or shipped in addon/ (ymfm, the Freedoom
GENMIDI bank, the igloo photo).

--ffmpeg PREFIX   (repeatable) a decode-only FFmpeg built by tools/ndk-build-ffmpeg.sh or
                  tools/build-ffmpeg-windows.sh: its version, configure line
                  and LGPL text come from PREFIX/share.
--components DIR  one sub-folder per shipped library, gathered by CI from
                  MSYS2 packages or SDL's Android archives:
                      VERSION   one line
                      SPDX      licence identifier(s), one line
                      FILES     the shipped file names, one per line
                      anything else: licence texts, copied in full.

Every shipped binary must appear on a "Files:" line;
tools/check_package.py checks that against the package contents.
"""
import argparse
import os
import sys
import textwrap

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULE = '=' * 76
CONTENT_NOTE = """\
"Moje Pierwsze ABC" © 1996 OPTIMUS NEXUS / „WiT & Luk”. Its pictures,
sounds, music, films and program belong to their owners. This package
contains none of them: abc-sdl reads them from your own copy of the CD at
run time. abc-sdl is an independent reimplementation, not affiliated with
or endorsed by the owners."""


def read(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().rstrip() + '\n'


def section(out, title, lines, texts):
    out.append(RULE)
    out.append(title)
    out.append(RULE)
    out.extend(lines)
    for name, text in texts:
        out.append('')
        out.append(f'--- {name} ---')
        out.append(text.rstrip())
    out.append('')


def ffmpeg_section(prefixes, platform):
    infos = []
    for prefix in prefixes:
        info = {}
        for line in read(os.path.join(prefix, 'share', 'abc-ffmpeg.txt')).splitlines():
            key, _, value = line.partition(': ')
            info[key] = value.strip()
        infos.append(info)
    if len({i['version'] for i in infos}) != 1:
        sys.exit('FFmpeg builds of different versions')
    info = infos[0]
    prefix = prefixes[0]
    if platform == 'windows':
        bin_dir = os.path.join(prefix, 'bin')
        files = sorted(f for f in os.listdir(bin_dir) if f.lower().endswith('.dll'))
        if not files:
            sys.exit(f'no FFmpeg DLLs in {bin_dir}')
        how = ('Shipped as the DLLs below. To use your own build, compile FFmpeg '
               f'{info["version"]} with the same configure options and replace them.')
    else:
        files = ['libmain.so (FFmpeg linked statically)']
        how = ('Linked statically into libmain.so. The complete source of abc-sdl and '
               'its build scripts (tools/ndk-build-ffmpeg.sh) are published, so you '
               'can rebuild the app with a modified FFmpeg.')
    lines = [
        f'Version: {info["version"]}',
        'Licence: LGPL-2.1-or-later (no GPL, version3 or nonfree parts)',
        f'Source: {info["source"]}',
        *[f'Configure: {i["configure"]}' for i in infos],
        *textwrap.wrap(how, 76),
        'Files: ' + ', '.join(files),
    ]
    texts = [('COPYING.LGPLv2.1', read(os.path.join(prefix, 'share', 'COPYING.LGPLv2.1')))]
    return 'FFmpeg (libavformat, libavcodec, libavutil, libswscale, libswresample)', lines, texts


def component_sections(base):
    result = []
    for name in sorted(os.listdir(base)):
        d = os.path.join(base, name)
        if not os.path.isdir(d):
            continue
        meta = {}
        for key in ('VERSION', 'SPDX', 'FILES'):
            p = os.path.join(d, key)
            meta[key] = read(p).strip() if os.path.exists(p) else ''
        files = [f for f in meta['FILES'].splitlines() if f.strip()]
        texts = [(f, read(os.path.join(d, f))) for f in sorted(os.listdir(d))
                 if f not in ('VERSION', 'SPDX', 'FILES') and os.path.isfile(os.path.join(d, f))]
        if not files:
            sys.exit(f'component {name}: no FILES')
        if not texts:
            sys.exit(f'component {name}: no licence text (SPDX: {meta["SPDX"] or "?"})')
        lines = [f'Version: {meta["VERSION"] or "?"}',
                 f'Licence: {meta["SPDX"] or "see below"}',
                 'Files: ' + ', '.join(files)]
        result.append((name, lines, texts))
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--platform', required=True, choices=('linux', 'windows', 'android'))
    ap.add_argument('--out', required=True)
    ap.add_argument('--ffmpeg', action='append', default=[],
                    help='FFmpeg install prefix (repeat for each Android ABI)')
    ap.add_argument('--components')
    a = ap.parse_args()

    program = {'linux': 'abc-sdl', 'windows': 'abc-sdl.exe',
               'android': 'libmain.so, classes.dex'}[a.platform]
    out = ['abc-sdl: notices', '']
    section(out, 'Game content', CONTENT_NOTE.splitlines(), [])
    section(out, 'abc-sdl', [
        'A C/SDL3 reimplementation of the 1996 CD-ROM "Moje Pierwsze ABC".',
        'Licence: MIT',
        f'Files: {program}',
    ], [('LICENSE', read(os.path.join(ROOT, 'LICENSE')))])
    section(out, 'ymfm (Yamaha FM emulator, compiled into the program)', [
        'Licence: BSD-3-Clause',
        f'Files: {program}',
    ], [('LICENSE', read(os.path.join(ROOT, 'third_party', 'ymfm', 'LICENSE')))])
    section(out, 'Freedoom GENMIDI instrument bank (compiled into the program)', [
        'Licence: BSD-3-Clause',
        f'Files: {program}',
    ], [('Freedoom licence', read(os.path.join(ROOT, 'third_party', 'licenses',
                                                 'freedoom-genmidi.txt')))])
    section(out, 'Igloo photo (addon)', ['Licence: CC-BY-3.0', 'Files: igloo.bmp'],
            [('Attribution', read(os.path.join(ROOT, 'third_party', 'licenses',
                                               'igloo-photo.txt')))])
    if a.ffmpeg:
        section(out, *ffmpeg_section(a.ffmpeg, a.platform))
    if a.platform == 'android':
        section(out, 'C++ runtime (LLVM libc++, linked statically into libmain.so)', [
            'Licence: Apache-2.0 WITH LLVM-exception (no notice required for',
            'binary forms)',
            'Files: libmain.so',
        ], [])
    if a.components:
        for comp in component_sections(a.components):
            section(out, *comp)
    if a.platform == 'linux':
        section(out, 'Libraries used from your system (not included)', [
            'SDL3 3.4 or newer, SDL3_mixer, FFmpeg (libavformat, libavcodec,',
            'libavutil, libswscale, libswresample) and the C/C++ runtime come from',
            'your distribution under their own licences.',
        ], [])
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out))
    print(f'wrote {a.out}')


if __name__ == '__main__':
    main()
