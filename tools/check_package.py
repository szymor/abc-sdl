#!/usr/bin/env python3
"""Check a release package before it is published (REPAIR_PLAN R9).

    tools/check_package.py linux|windows|android PACKAGE

PACKAGE is the .tar.gz, .zip or .apk. The check fails when
  * a file is outside the platform's allowlist (nothing from the disc, or
    derived from it, may ship: PORTING_GUIDELINES rule 2);
  * an addon file is not in the repository's addon/ or not listed in
    addon/README.md (each one needs its author and licence there);
  * THIRD-PARTY-NOTICES.txt is missing, lacks the game-content note, or does
    not name a shipped binary (.exe, .dll, .so) on a "Files:" line.
It prints every problem, then the package listing on failure.
"""
import fnmatch
import os
import re
import sys
import tarfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

ALLOW = {
    'linux': ['abc-sdl', 'README.md', 'LICENSE', 'THIRD-PARTY-NOTICES.txt',
              'README-linux.txt', 'addon/*'],
    'windows': ['abc-sdl.exe', '*.dll', 'README.md', 'LICENSE',
                'THIRD-PARTY-NOTICES.txt', 'README-windows.txt', 'addon/*'],
    'android': ['AndroidManifest.xml', 'classes*.dex', 'resources.arsc',
                'res/*', 'META-INF/*', 'kotlin/*', 'DebugProbesKt.bin',
                'lib/*/*.so', 'assets/THIRD-PARTY-NOTICES.txt',
                'assets/addon/*', 'assets/dexopt/*'],
}
ADDON_PREFIX = {'linux': 'addon/', 'windows': 'addon/', 'android': 'assets/addon/'}
NOTICES = {'linux': 'THIRD-PARTY-NOTICES.txt', 'windows': 'THIRD-PARTY-NOTICES.txt',
           'android': 'assets/THIRD-PARTY-NOTICES.txt'}
BINARY = re.compile(r'\.(exe|dll|so)$', re.I)


def listing(path):
    """File names (no directories) relative to the package's top folder,
    and a reader for one of them."""
    if path.endswith(('.tar.gz', '.tgz')):
        t = tarfile.open(path)
        members = {m.name: m for m in t.getmembers() if m.isfile()}
        names = list(members)
        read = lambda n: t.extractfile(members[n]).read()
    else:
        z = zipfile.ZipFile(path)
        names = [n for n in z.namelist() if not n.endswith('/')]
        read = z.read
    strip = ''
    if not path.endswith('.apk'):
        tops = {n.split('/', 1)[0] for n in names}
        if len(tops) == 1 and all('/' in n for n in names):
            strip = tops.pop() + '/'
    return {n[len(strip):]: n for n in names}, read


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ALLOW:
        sys.exit(__doc__)
    platform, package = sys.argv[1], sys.argv[2]
    files, read = listing(package)
    problems = []

    for rel in sorted(files):
        if not any(fnmatch.fnmatchcase(rel, pat) for pat in ALLOW[platform]):
            problems.append(f'not allowed in a {platform} package: {rel}')

    addon_readme = open(os.path.join(ROOT, 'addon', 'README.md'), encoding='utf-8').read()
    prefix = ADDON_PREFIX[platform]
    for rel in sorted(f for f in files if f.startswith(prefix)):
        sub = rel[len(prefix):]
        if sub == 'README.md':
            continue
        if not os.path.isfile(os.path.join(ROOT, 'addon', sub)):
            problems.append(f'addon file not in the repository: {sub}')
        elif f'`{sub}`' not in addon_readme:
            problems.append(f'addon file without author/licence in addon/README.md: {sub}')

    notices_name = NOTICES[platform]
    if notices_name not in files:
        problems.append(f'missing {notices_name}')
    else:
        text = read(files[notices_name]).decode('utf-8', 'replace')
        if 'OPTIMUS NEXUS' not in text or 'contains none of them' not in text:
            problems.append('notices lack the game-content note')
        named = set()
        for line in text.splitlines():
            if line.startswith('Files: '):
                for item in line[len('Files: '):].split(','):
                    if item.strip():
                        named.add(item.strip().split()[0].lower())
        for rel in sorted(files):
            if BINARY.search(rel) and os.path.basename(rel).lower() not in named:
                problems.append(f'binary not named in the notices: {rel}')

    if problems:
        print('\n'.join(problems), file=sys.stderr)
        print(f'\n{package} contains:', file=sys.stderr)
        for rel in sorted(files):
            print(f'  {rel}', file=sys.stderr)
        sys.exit(1)
    print(f'{os.path.basename(package)}: {len(files)} files, allowlist, addon and notices ok')


if __name__ == '__main__':
    main()
