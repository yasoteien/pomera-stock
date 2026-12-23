#!/usr/bin/python3 -I
"""Bring the calendar notes of the stock mode into ~/Documents/Pomera_memo.
Runs as the user, before the editor starts. The internal memory is only read.
  new there                         -> copied
  changed there, untouched here     -> updated
  changed here (or on both sides)   -> ours stays; the other is kept in "内蔵メモリの日記（別版）/"
usage: memo_import.py SRC DST BASE   (BASE: what was imported last time)"""
import os, sys
src, dst, base = sys.argv[1:4]
def rd(p):
    try:
        with open(p, 'rb') as f: return f.read()
    except FileNotFoundError: return None
def wr(p, b):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p + '.tmp~', 'wb') as f: f.write(b); f.flush(); os.fsync(f.fileno())
    os.replace(p + '.tmp~', p)
new = upd = both = 0
for d, _, fs in os.walk(src):
    for n in fs:
      try:
        s = os.path.join(d, n); r = os.path.relpath(s, src); o, h, b = rd(s), rd(os.path.join(dst, r)), rd(os.path.join(base, r))
        if o is None or o == b: continue            # nothing new since the last import
        if h is None and b is None: wr(os.path.join(dst, r), o); new += 1
        elif h == o: pass
        elif h is not None and h == b: wr(os.path.join(dst, r), o); upd += 1
        else:
            p = os.path.join(os.path.dirname(dst), 'Pomera', '内蔵メモリの日記（別版）', r); q, k = p, 1
            while rd(q) not in (None, o): k += 1; q = f'{os.path.splitext(p)[0]}_{k}{os.path.splitext(p)[1]}'
            wr(q, o); both += 1
        wr(os.path.join(base, r), o)
      except OSError as e: print(f'日記を取り込めませんでした: {n}: {e.strerror}', file=sys.stderr)
if new or upd or both:
    print(f'カレンダーの日記を内蔵メモリから取り込みました（新規 {new}、更新 {upd}）' + (f'。両方で書き換えられた {both} 件は「内蔵メモリの日記（別版）」フォルダに置きました' if both else ''))
