"""End-to-end NDS HD checks. Uses only project-generated test cartridges."""
import csv
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'build/hmds.exe'
SAMPLE = ROOT / 'samples/nds-2d-layers.nds'
if str(ROOT / 'tools') not in sys.path:
    sys.path.append(str(ROOT / 'tools'))
import nds_2d_matrix as matrix


def run(work, rom, *flags, code=0, scale=6):
    env = os.environ.copy()
    env.pop('HMDS_HD_PACK', None)
    args = [EXE, '--play', rom, '--play-frames', '10', '--sav-none',
            '--nds-hd', str(scale), '--play-shot', 'out.bmp', *flags]
    shot = work / 'out.bmp'
    shot.unlink(missing_ok=True)
    proc = subprocess.run(args, capture_output=True, env=env, cwd=work, timeout=45)
    if proc.returncode != code:
        raise RuntimeError((proc.returncode, proc.stdout[-600:], proc.stderr[-600:]))
    return shot.read_bytes()


def scan(work, rom, name):
    path = work / (name + '.csv')
    pixels = run(work, rom, '--nds-hd-scan', path)
    with path.open(encoding='utf8') as f:
        match = re.fullmatch(r'# ndshd-v1 rom=([0-9A-F]{16}) frame=10 collisions=0 overflow=0 transparent=0\n', f.readline())
        assert match
        return match[1], list(csv.DictReader(f)), pixels


def variant(work, name, entry=1, palette=0x001F7C00, tile=0x11111111):
    data = matrix.build('fill')
    for before, after in [(0x10001, entry | (entry << 16)), (0x001F7C00, palette), (0x11111111, tile)]:
        token = struct.pack('<I', before)
        i = data.rindex(token, 0x8000)
        data = data[:i] + struct.pack('<I', after) + data[i+4:]
    path = work / (name + '.nds')
    path.write_bytes(data)
    return path


def check(work):
    native = run(work, SAMPLE)
    rid, rows, image = scan(work, SAMPLE, '图块')
    assert image == native
    assert hashlib.sha256(image).hexdigest() == '985851a3886dfd9e6c0930ad88ac191c17d8fa2ad856e9a76429699e729c217c'
    assert rid == '5BB7EEB17CEE3755'
    assert sorted((row['bg'], row['screen'], int(row['pixels'])) for row in rows) == [
        ('0', '1', 24576), ('1', '1', 24576)]
    assert len(set(r['key'] for r in rows)) == 2
    path = work / '图块.csv'
    path.write_bytes(b'keep')
    run(work, SAMPLE, '--nds-hd-scan', path, code=2)
    assert path.read_bytes() == b'keep'
    print('PASS 6x bitmap, two visible layers, ROM fingerprint and exclusive creation')
    variants = {}
    for name, flags in [('base', {}), ('x', {'entry': 0x401}), ('y', {'entry': 0x801}),
                        ('xy', {'entry': 0xc01}), ('color', {'palette': 0x03e07c00}),
                        ('back', {'palette': 0x001f03e0}), ('half', {'tile': 0x11110000})]:
        rom = variant(work, name, **flags)
        ident, table, pixels = scan(work, rom, name)
        assert len(table) == 1, (name, table[:3])
        row = table[0]
        assert int(row['pixels']) == (24576 if name == 'half' else 49152)
        variants[name] = (ident, row, pixels, rom)
    assert len(set(x[0] for x in variants.values())) == len(variants)
    for name in ('x', 'y', 'xy', 'back'):
        r = variants[name][1]
        assert r['key'] == variants['base'][1]['key']
        assert (int(r['hflip']), int(r['vflip'])) == ('x' in name, 'y' in name)
    for name in ('color', 'half'):
        assert variants[name][1]['key'] != variants['base'][1]['key']
    print('PASS flips, palette, transparent index, visible pixel count and ROM isolation')

    check_pack(work, rid, rows, image, variants)


def check_pack(work, rid, rows, image, variants):
    from nds_hd_sample import make_png
    root = work / '图块包'

    def setup(rom, key, pattern='tile', factor=6):
        folder = root / rom
        folder.mkdir(exist_ok=True, parents=True)
        manifest = folder / 'tiles.txt'
        manifest.write_bytes((key + '\n').encode('ascii'))
        path = folder / (key + '.png')
        path.write_bytes(make_png(factor, pattern))
        return manifest, path

    def display(rom=SAMPLE, scale=6):
        return run(work, rom, '--nds-hd-pack', root, scale=scale)

    def pixel(bmp, x, y):
        w, h = struct.unpack_from('<ii', bmp, 18)
        assert h < 0
        i = 54 + 4 * (w * (y - h // 2) + x)
        return bmp[i:i+3]

    key = next(r['key'] for r in rows if r['bg'] == '1')
    manifest, tex = setup(rid, key, 'border')
    out = display()
    assert out != image
    assert out[:54+1536*1152*4] == image[:54+1536*1152*4]
    for y in range(1152):
        i = 54 + ((1152+y)*1536+768)*4
        assert out[i:i+768*4] == image[i:i+768*4]  # upper BG hides the other half
    assert pixel(out, 20, 20) == pixel(image, 20, 20)
    assert pixel(out, 0, 0) != pixel(image, 0, 0)
    b, g, r = pixel(out, 2, 2)
    assert 100 <= b <= 110 and 190 <= g <= 201 and 16 <= r <= 26, (b,g,r)
    assert display(scale=1) == run(work, SAMPLE, scale=1)
    for scale in (2, 3, 4, 5, 6):
        tex.write_bytes(make_png(8-scale, 'glyph'))
        assert display(scale=scale) != run(work, SAMPLE, scale=scale), scale
    print('PASS BG occlusion, screen isolation, alpha 0/128/255, 1x native, 2x-6x cross-scale glyphs')
    tex.write_bytes(make_png(6, 'tile'))
    saved = manifest.read_bytes()
    for bad in (saved*2, b'../x.png\n', b'0'*16+b'\n', b'', saved + b'ABC\n'):
        manifest.write_bytes(bad)
        assert display() == image
    manifest.write_bytes(saved)
    damaged = bytearray(tex.read_bytes())
    damaged[-15] ^= 1
    for bad in (damaged, damaged[:55], b'z' * 65537, make_png(7, 'tile')):
        tex.write_bytes(bad)
        assert display() == image
    tex.unlink()
    assert display() == image
    tex.write_bytes(make_png(6, 'tile'))
    assert display(variants['base'][3]) == variants['base'][2]
    print('PASS missing, corrupt, oversized, duplicate, invalid key and wrong-ROM fallback')
    # Compare all 2,304 subpixels of an asymmetric replacement under four transforms.
    swatches = {}
    for name in ('base', 'x', 'y', 'xy', 'half'):
        ident, row, original, rom = variants[name]
        setup(ident, row['key'])
        result = display(rom)
        assert original != result
        swatches[name] = result
    for y in range(48):
        for x in range(48):
            want = pixel(swatches['base'], x, y)
            for flip in ('x','y','xy'):
                assert pixel(swatches[flip], 47-x if 'x' in flip else x, 47-y if 'y' in flip else y) == want
            if x < 24:
                assert pixel(swatches['half'], x, y) == pixel(variants['half'][2], x, y)
    print('PASS exact subpixel flips and transparent source mask')
    check_atlas(work, rid, rows, image)


def check_atlas(work, rid, rows, image):
    import zlib
    from nds_hd_sample import make_png

    def make_atlas_png(tile_bytes_list, size=48):
        # Decode simple 8-bit RGBA uncompressed/zlib PNG rows from make_png output
        def decode_simple(png_b):
            idat = bytearray()
            i = 8
            while i < len(png_b):
                n = struct.unpack_from('>I', png_b, i)[0]
                t = png_b[i+4:i+8]
                if t == b'IDAT':
                    idat.extend(png_b[i+8:i+8+n])
                i += 12 + n
            raw = zlib.decompress(bytes(idat))
            stride = 1 + size * 4
            return [raw[y*stride+1:(y+1)*stride] for y in range(size)]

        tiles = [decode_simple(b) for b in tile_bytes_list]
        aw = size * len(tiles)
        ah = size
        rows_out = bytearray()
        for y in range(ah):
            rows_out.append(0)
            for t in tiles:
                rows_out.extend(t[y])

        def chunk(tag, data):
            return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF)

        ihdr = struct.pack('>IIBBBBB', aw, ah, 8, 6, 0, 0, 0)
        return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', ihdr) + chunk(b'IDAT', zlib.compress(bytes(rows_out), 9)) + chunk(b'IEND', b'')

    key = next(r['key'] for r in rows if r['bg'] == '1')
    loose_root = work / 'atlas_cmp_loose'
    (loose_root / rid).mkdir(parents=True, exist_ok=True)
    (loose_root / rid / 'tiles.txt').write_bytes((key + '\n').encode('ascii'))
    t_png = make_png(6, 'border')
    (loose_root / rid / (key + '.png')).write_bytes(t_png)
    loose_out = run(work, SAMPLE, '--nds-hd-pack', loose_root, scale=6)

    atlas_root = work / 'atlas_cmp_pack'
    folder = atlas_root / rid
    folder.mkdir(parents=True, exist_ok=True)
    atlas_png = make_atlas_png([make_png(6, 'tile'), t_png], 48)
    (folder / 'atlas_00.png').write_bytes(atlas_png)
    manifest = folder / 'atlas.txt'
    manifest.write_bytes(f'{key} 0 48 0 48\n'.encode('ascii'))
    atlas_out = run(work, SAMPLE, '--nds-hd-pack', atlas_root, scale=6)
    assert atlas_out == loose_out and atlas_out != image

    # Out-of-bounds rect, duplicate key, bad size, corrupt atlas PNG must fall back to native
    for bad in (
        f'{key} 0 96 0 48\n'.encode('ascii'),
        f'{key} 0 48 0 48\n{key} 0 0 0 48\n'.encode('ascii'),
        f'{key} 0 0 0 50\n'.encode('ascii'),
        b'',
    ):
        manifest.write_bytes(bad)
        assert run(work, SAMPLE, '--nds-hd-pack', atlas_root, scale=6) == image
    manifest.write_bytes(f'{key} 0 48 0 48\n'.encode('ascii'))
    dmg = bytearray(atlas_png)
    dmg[-15] ^= 1
    (folder / 'atlas_00.png').write_bytes(bytes(dmg))
    assert run(work, SAMPLE, '--nds-hd-pack', atlas_root, scale=6) == image
    print('PASS HD 2.0 atlas exact parity and corrupt/oob/duplicate fallback')


if __name__ == '__main__':
    if not __debug__:
        raise SystemExit('Needs assertions enabled')
    with tempfile.TemporaryDirectory(dir=ROOT / 'build', prefix='hd-check-') as d:
        check(Path(d))
