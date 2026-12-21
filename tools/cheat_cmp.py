#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""第 64 轮：把 C++ 解析结果（--cheat-export 输出）与参考 JSON（tools/usrcheat.py export）逐项对拍。
用法: python tools/cheat_cmp.py <export.txt> <ref.json>
"""
import json, sys

exp, ref = [], []
for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
    line = line.rstrip('\n')
    if not line: continue
    idx, name, codes = line.split('|', 2)
    cs = []
    for pair in codes.split(','):
        if not pair: continue
        a, v = pair.split(':')
        cs.append((int(a, 16), int(v, 16)))
    exp.append((int(idx), name, cs))

d = json.load(open(sys.argv[2], encoding='utf-8'))
for it in d['items']:
    ref.append((it['name'], [(a & 0x0FFFFFFF, v) for a, v in it['codes']]))

print('C++ 条目=%d  参考 JSON 条目=%d' % (len(exp), len(ref)))
refset = {}
for name, cs in ref:
    refset.setdefault(tuple(cs), []).append(name)
hit = miss = 0
misses = []
for idx, name, cs in exp:
    key = tuple(cs)
    if key in refset:
        hit += 1
        refset[key].pop(0)
        if not refset[key]: del refset[key]
    else:
        miss += 1
        misses.append((idx, name, cs))
print('按"码序列"匹配：命中 %d / 未命中 %d' % (hit, miss))
if refset:
    left = [(n, cs) for cs, ns in refset.items() for n in ns]
    print('JSON 中未被匹配的条目 %d 个，前 5：' % len(left))
    for n, cs in left[:5]: print('   %-24s %s' % (n, [(hex(a), hex(v)) for a, v in cs[:3]]))
if misses:
    print('C++ 中未匹配的条目 %d 个，前 5：' % len(misses))
    for i, n, cs in misses[:5]: print('   [%d] %-22s %s' % (i, n, [(hex(a), hex(v)) for a, v in cs[:3]]))
