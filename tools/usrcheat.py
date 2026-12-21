# -*- coding: utf-8 -*-
"""
usrcheat.dat 解析器（R4 / DS 金手指数据库）
格式依据 Kaitai Struct 规范（gist: edo9300/usrcheat.ksy）：
  header : magic "R4 CheatCode"(12) + u4 gameListOffset + comment[0xF0]
  entry  : game_code u4 + crc32 u4 + file_offset u64            (共 0x10)
  block  : game_name strz + align4 + u32(cheat_count b28 | active_flag b4)
           + master_codes 4*8B + cheat_array[]
  item   : u32(cheat_length b24 | cheat_flags b4 | cheat_type b4)
           + name strz + description strz + align4
           + [type&1==0] u4 num + (u4 addr,u4 val)*num
           + [type&1==1] children[cheat_length]

用法：
  python tools/usrcheat.py info   [dat]
  python tools/usrcheat.py list   [dat] [max]
  python tools/usrcheat.py find   [dat] <文字>
  python tools/usrcheat.py game   [dat] <游戏码 如 ABCJ>
  python tools/usrcheat.py export [dat] <游戏码> <out.md> [out.json]
"""
import json
import struct
import sys


class R:
    def __init__(self, data):
        self.d = data
        self.n = len(data)

    def u32(self, o):
        return struct.unpack_from('<I', self.d, o)[0]

    def u64(self, o):
        return struct.unpack_from('<Q', self.d, o)[0]

    def strz(self, o):
        e = self.d.find(b'\x00', o)
        if e < 0:
            e = self.n
        return self.d[o:e].decode('utf-8', 'replace'), e + 1

    @staticmethod
    def align4(o):
        return (o + 3) & ~3


def parse_header(r):
    magic = r.d[0:12]
    if magic != b'R4 CheatCode':
        raise SystemExit('不是 R4 usrcheat.dat（magic=%r）' % magic)
    gl_off = r.u32(12)
    comment, _ = r.strz(16)
    return {'magic': magic.decode('ascii', 'replace'), 'gameListOffset': gl_off, 'comment': comment}


def parse_games(r, gl_off):
    games = []
    o = gl_off
    guard = 0
    while o + 16 <= r.n:
        code = r.u32(o)
        crc = r.u32(o + 4)
        foff = r.u64(o + 8)
        if foff == 0:
            break
        cbytes = struct.pack('<I', code)
        games.append({
            'code': cbytes.decode('ascii', 'replace'),
            'crc32': crc,
            'offset': foff,
            'entry': o,
        })
        o += 16
        guard += 1
        if guard > 200000:
            break
    return games


def parse_block(r, off, end):
    """解析一个游戏的 cheat_data 块，返回 (name, count, active, master, items)"""
    name, p = r.strz(off)
    p = r.align4(p)
    if p + 4 > r.n:
        return name, 0, 0, [], []
    hdr = r.u32(p)
    count = hdr & 0x0FFFFFFF
    active = (hdr >> 28) & 0xF
    p += 4
    master = []
    for _ in range(4):                       # master_codes：4 × (addr,value)
        if p + 8 > r.n:
            break
        master.append((r.u32(p), r.u32(p + 4)))
        p += 8
    items, _ = parse_items(r, p, end, count, 0)
    return name, count, active, master, items


def parse_items(r, p, end, limit, depth):
    items = []
    if depth > 16:
        return items, p
    for _ in range(limit):
        if p + 4 > r.n or p >= end:
            break
        hdr = r.u32(p)
        length = hdr & 0xFFFFFF
        flags = (hdr >> 24) & 0xF
        itype = (hdr >> 28) & 0xF
        p += 4
        nm, p = r.strz(p)
        desc, p = r.strz(p)
        p = r.align4(p)
        node = {
            'name': nm,
            'desc': desc,
            'type': itype,
            'flags': flags,
            'folder': bool(itype & 1),
            'onehot': bool(flags & 1),
            'codes': [],
            'children': [],
        }
        if itype & 1:
            kids, p = parse_items(r, p, end, length, depth + 1)
            node['children'] = kids
        else:
            # ★ num_cheat_data 计的是 **u4 字数**（1 条码 = addr+value = 2 个字），不是码对数
            if p + 4 <= r.n:
                num = r.u32(p)
                p += 4
                words = []
                for _k in range(num):
                    if p + 4 > r.n:
                        break
                    words.append(r.u32(p))
                    p += 4
                for i in range(0, len(words) - 1, 2):
                    node['codes'].append((words[i], words[i + 1]))
        items.append(node)
    return items, p


def load(path):
    r = R(open(path, 'rb').read())
    h = parse_header(r)
    games = parse_games(r, h['gameListOffset'])
    offs = sorted({g['offset'] for g in games})
    for g in games:
        nxt = [o for o in offs if o > g['offset']]
        g['end'] = nxt[0] if nxt else r.n
    return r, h, games


def fmt_codes(codes):
    return '  '.join('%08X %08X' % (a, v) for a, v in codes)


def walk(nodes, indent=0, out=None):
    pad = '  ' * indent
    for it in nodes:
        if it['folder']:
            tag = 'ONE-HOT' if it['onehot'] else 'folder'
            out.append('%s[%s] %s%s' % (pad, tag, it['name'], ('  // ' + it['desc']) if it['desc'] else ''))
            walk(it['children'], indent + 1, out)
        else:
            out.append('%s- %s%s' % (pad, it['name'], ('  // ' + it['desc']) if it['desc'] else ''))
            for c in it['codes']:
                out.append('%s    %08X %08X' % (pad, c[0], c[1]))


def main():
    a = sys.argv[1:]
    if not a:
        print(__doc__)
        return
    cmd = a[0]
    dat = a[1] if len(a) > 1 else 'r49/usrcheat.dat'
    r, h, games = load(dat)
    print('# dat=%s size=%d 库名=%r 游戏数=%d' % (dat, r.n, h['comment'], len(games)))

    if cmd == 'info':
        print('# magic=%s gameListOffset=0x%X' % (h['magic'], h['gameListOffset']))
        withcheat = [g for g in games if g['end'] > g['offset']]
        print('# 有数据块的游戏 = %d' % len(withcheat))

    elif cmd == 'list':
        mx = int(a[2]) if len(a) > 2 else 40
        for g in games[:mx]:
            nm = ''
            try:
                nm, _, _, _, _ = parse_block(r, g['offset'], g['end'])
            except Exception as e:
                nm = '<err %s>' % e
            print('  %-4s crc=%08X off=0x%06X  %s' % (g['code'], g['crc32'], g['offset'], nm))

    elif cmd == 'find':
        kw = a[2] if len(a) > 2 else ''
        for g in games:
            try:
                nm, cnt, act, _, items = parse_block(r, g['offset'], g['end'])
            except Exception:
                continue
            if kw in nm or kw.lower() in g['code'].lower():
                print('  %-4s crc=%08X 条目=%d  %s' % (g['code'], g['crc32'], cnt, nm))

    elif cmd == 'game':
        code = (a[2] if len(a) > 2 else 'ABCJ').upper()
        hit = [g for g in games if g['code'] == code]
        if not hit:
            print('未找到游戏码 %s' % code)
            return
        for g in hit:
            nm, cnt, act, master, items = parse_block(r, g['offset'], g['end'])
            print('=== %s  crc=%08X  条目数=%d  active=%d ===' % (g['code'], g['crc32'], cnt, act))
            print('游戏名: %s' % nm)
            print('master_codes: %s' % fmt_codes(master))
            out = []
            walk(items, 0, out)
            for line in out:
                print(line)

    elif cmd == 'export':
        code = (a[2] if len(a) > 2 else 'ABCJ').upper()
        outmd = a[3] if len(a) > 3 else None
        outjson = a[4] if len(a) > 4 else None
        hit = [g for g in games if g['code'] == code]
        if not hit:
            print('未找到游戏码 %s' % code)
            return
        g = hit[0]
        nm, cnt, act, master, items = parse_block(r, g['offset'], g['end'])
        if outjson:
            json.dump({'code': g['code'], 'crc32': g['crc32'], 'name': nm,
                       'count': cnt, 'active': act, 'master': master, 'items': items},
                      open(outjson, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
            print('已写 %s' % outjson)
        if outmd:
            lines = ['# 金手指清单 — %s（%s）' % (nm, g['code']), '',
                     '- crc32: `%08X`' % g['crc32'], '- 条目数: %d' % cnt,
                     '- master_codes: `%s`' % fmt_codes(master), '']
            walk(items, 0, lines)
            open(outmd, 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
            print('已写 %s' % outmd)

    else:
        print(__doc__)


if __name__ == '__main__':
    main()
