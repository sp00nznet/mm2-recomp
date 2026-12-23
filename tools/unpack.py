#!/usr/bin/env python3
"""unpack.py DISC [GAMEDIR]: lay out the Micro Machines 2: Special Edition CD.

DISC is the CUE of a BIN/CUE image, an ISO, or the folder or drive of a disc;
only a CUE has the music. GAMEDIR/cd is the disc as it is (drive D:). GAMEDIR/mm2 is what its installer
puts in C:\\MM2: MM2\\*\\*.SHR unpacked, and CFG's batch files. GAMEDIR/disc.cue and
its BINs are the CD audio.

A .SHR: 38h bytes of header (entry count at 0Eh, u16), then per file a 30h-byte
header (name[13], attributes at 0Eh, packed size at 14h, DOS date and time at
18h/1Ah) and one PKWARE DCL stream. No size or checksum is stored, so the check
is that every stream ends with its end code on its last byte, and the entries
end with the file; DOS4GW.EXE must also equal the disc's loose copy.
"""
import os
import re
import shutil
import struct
import sys

_PC = os.environ.get('PCRECOMP') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'pcrecomp')
sys.path.insert(0, os.path.join(_PC, 'tools', 'assets'))
from is3extract import explode                              # noqa: E402
from iso_peek import Reader, walk                           # noqa: E402


def shr(data):
    """[(name, bytes)] of one .SHR archive; ValueError if anything doesn't add up."""
    count, p, out = struct.unpack_from('<H', data, 0x0E)[0], 0x38, []
    for _ in range(count):
        name = data[p:p + 13].split(b'\0')[0].decode('ascii')
        size = struct.unpack_from('<I', data, p + 0x14)[0]
        body = data[p + 0x30:p + 0x30 + size]
        if not name or set(name) & set('/\\:') or name.startswith('.') or len(body) != size:
            raise ValueError('bad entry at %#x' % p)
        raw = explode(body)
        try:                                                # one byte less must not decode
            explode(body[:-1])
        except ValueError:
            pass
        else:
            raise ValueError('%s: the stream ends before its stored size' % name)
        out.append((name, raw))
        p += 0x30 + size
    if p != len(data):
        raise ValueError('%d bytes after the last entry' % (len(data) - p))
    return out


class BinReader:
    """iso_peek's Reader on a raw BIN: 2352-byte sectors (mode 1, or mode 2 form 1) holding 2048 of data."""

    def __init__(self, path, mode):
        self.fh, self.head = open(path, 'rb'), 24 if 'MODE2' in mode else 16

    def read(self, off, size):
        first, last = off // 2048, (off + size + 2047) // 2048
        self.fh.seek(first * 2352)
        raw = self.fh.read((last - first) * 2352)
        data = b''.join(raw[i + self.head:i + self.head + 2048] for i in range(0, len(raw), 2352))
        return data[off - first * 2048:][:size]


def put(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def main():
    src, game = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else 'game'
    bins = []
    if os.path.isdir(src):
        files = [os.path.relpath(os.path.join(d, n), src).replace('\\', '/') for d, _, ns in os.walk(src) for n in ns]
        read = {f.upper(): (lambda f=f: open(os.path.join(src, f), 'rb').read()) for f in files}
    else:
        if src.lower().endswith('.cue'):
            cue = open(src, encoding='utf-8', errors='replace').read()
            bins = [os.path.basename(b) for b in re.findall(r'FILE\s+"([^"]+)"', cue)]
            mode = re.search(r'TRACK\s+01\s+(\S+)', cue)
            if not bins or not mode:
                sys.exit('unpack: %s names no BIN with a data track' % src)
            first = os.path.join(os.path.dirname(src), bins[0])
            r = Reader(first) if '/2048' in mode[1] else BinReader(first, mode[1])
        else:
            r = Reader(src)
        read = {p.upper(): (lambda o=o, s=s: r.read(o, s)) for p, o, s in walk(r)}
    if 'MM2/MM2.SHR' not in read:
        sys.exit('unpack: %s is not the Micro Machines 2 CD (no MM2\\MM2.SHR)' % src)
    n = 0
    for p, get in sorted(read.items()):
        parts = p.split('/')
        if '..' in parts or ':' in p or '\\' in p or p.startswith('PSYCHO/'):   # Psycho Pinball: another game
            continue
        data = get()
        put(os.path.join(game, 'cd', *parts), data)
        if p.startswith('CFG/') and p.endswith(('.BAT', '.BIN')):
            put(os.path.join(game, 'mm2', parts[1]), data)
        if p.startswith('MM2/') and p.endswith('.SHR'):
            for name, raw in shr(data):
                if name == 'DOS4GW.EXE' and 'PSYCHO/DOS4GW.EXE' in read and raw != read['PSYCHO/DOS4GW.EXE']():
                    raise ValueError('DOS4GW.EXE differs from the loose copy')
                put(os.path.join(game, 'mm2', *parts[1:-1], name), raw)
                n += 1
            os.makedirs(os.path.join(game, 'mm2', *parts[1:-1]), exist_ok=True)
    print('%d files unpacked in %s' % (n, os.path.join(game, 'mm2')))

    for b in bins:                       # the music: linked where the disk allows, else copied
        a, to = os.path.join(os.path.dirname(src), b), os.path.join(game, b)
        if os.path.exists(to):
            continue
        try:
            os.link(a, to)
        except OSError:
            shutil.copyfile(a, to)
    if bins:
        put(os.path.join(game, 'disc.cue'), re.sub(r'(FILE\s+")[^"]*[\\/]', r'\1', cue).encode('utf-8'))
        print('CD audio: %d BIN files in %s' % (len(bins), game))
    else:
        print('No CUE given: the game will have no music (its music is the CD\'s audio tracks)')


if __name__ == '__main__':
    main()
