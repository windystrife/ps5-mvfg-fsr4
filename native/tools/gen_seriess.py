"""Generate native/one/seriess_rows.h for the Series S settings (F4z2; ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2,
appendix A): the 45 rows of native/one/seriess.json, checked against native/one/gfxrows.json (the game's own
member names, offsets and types). The payload builds the piece's table from these rows (seriess_build.h), the
module reads them back by bit (gfxset.inc, menu.inc). Run from the repo root:
    python3 native/tools/gen_seriess.py           (writes the header)
    python3 native/tools/gen_seriess.py --check   (exits 1 when the committed header differs)
Refuses: a name the game does not have, a block offset that is not gfxrows off - 0x808 or whose member does not fit in
0x450..0x5df (a 4-byte one 4-aligned),
a type that does not match the game's, a kind that is not op x 2 + (1 for a bool), a bit used twice or above 63, a
value above its row's max, a `follow` row not right after its `after` row, a `set` row without `cost`, a manual row
without choices, a choice that is not a value of its type.
"""
import json
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'one', 'seriess.json')
GFX = os.path.join(ROOT, 'one', 'gfxrows.json')
OUT = os.path.join(ROOT, 'one', 'seriess_rows.h')

BLOCK_AT = 0x808          # the current block inside the settings manager (gfxrows offsets are from the manager)
OFF_LO, OFF_HI = 0x450, 0x5df
OPS = {'note': 1, 'lower': 2, 'raise': 3, 'set': 4, 'follow': 5}
TYPES = {'quality': 'SS_T_QUALITY', 'bool': 'SS_T_BOOL', 'float': 'SS_T_FLOAT', 'int': 'SS_T_INT'}
GAME_TYPE = {'quality': ('quality', 'uint'), 'bool': ('bool',), 'float': ('float',), 'int': ('int', 'uint')}
PAGES = {None: 0, 'shadows': 1, 'lighting': 2, 'draw': 3, 'effects': 4}
LEVELS = {'low': 0, 'medium': 1, 'high': 2, 'ultra': 3}
MAX_CHOICES = 8


def die(msg):
    sys.stderr.write('gen_seriess: %s\n' % msg)
    sys.exit(2)


def num(v, what):
    if isinstance(v, bool) or v is None:
        die('%s: not a number: %r' % (what, v))
    if isinstance(v, int):
        return v & 0xffffffff
    if isinstance(v, str) and v.lower().startswith('0x'):
        return int(v, 16) & 0xffffffff
    die('%s: not a number: %r' % (what, v))


def f32(s):
    return struct.unpack('<I', struct.pack('<f', float(s)))[0]


def choice_value(t, c, what):
    c = str(c).strip().lower()
    if t == 'quality':
        if c not in LEVELS:
            die('%s: choice %r is not a level' % (what, c))
        return LEVELS[c]
    if t == 'bool':
        if c not in ('off', 'on'):
            die('%s: choice %r is not off / on' % (what, c))
        return 1 if c == 'on' else 0
    if t == 'float':
        return f32(c)
    if t == 'int':
        return int(c) & 0xffffffff
    die('%s: type %r' % (what, t))


def main():
    rows = json.load(open(SRC, encoding='utf-8'))
    game = {r['name']: r for r in json.load(open(GFX, encoding='utf-8'))}
    seen_bits, seen_names, out_rows = set(), set(), []
    for i, r in enumerate(rows):
        name = r.get('name')
        what = 'row %d (%s)' % (i, name)
        if name not in game:
            die('%s: not a member of the game\'s settings (gfxrows.json)' % what)
        if name in seen_names:
            die('%s: twice' % what)
        seen_names.add(name)
        g = game[name]
        t = r.get('type')
        if t not in TYPES:
            die('%s: type %r' % (what, t))
        if g['type'] not in GAME_TYPE[t]:
            die('%s: type %s, the game\'s is %s' % (what, t, g['type']))
        off = num(r['block_off'], what + ' block_off')
        if off != g['off'] - BLOCK_AT:
            die('%s: block_off %#x, the game\'s member is at %#x - 0x808 = %#x' % (what, off, g['off'], g['off'] - BLOCK_AT))
        width = 1 if t == 'bool' else 4
        if not OFF_LO <= off or off + width > OFF_HI + 1:
            die('%s: block_off %#x (+%d) outside %#x..%#x' % (what, off, width, OFF_LO, OFF_HI))
        if width == 4 and off % 4:
            die('%s: a 4-byte member at %#x, not 4-aligned' % (what, off))
        op = r.get('op')
        if op not in OPS:
            die('%s: op %r' % (what, op))
        kind = OPS[op] * 2 + (1 if t == 'bool' else 0)
        if r.get('kind') != kind:
            die('%s: kind %r, op %s of a %s is %d' % (what, r.get('kind'), op, t, kind))
        if op in ('raise', 'follow') and t == 'bool':
            die('%s: %s of a bool' % (what, op))
        bit = r.get('bit')
        if not isinstance(bit, int) or not 0 <= bit <= 63 or bit in seen_bits:
            die('%s: bit %r (0..63, once)' % (what, bit))
        seen_bits.add(bit)
        mx = num(r['max'], what + ' max')
        l1 = None if r.get('l1') is None else num(r['l1'], what + ' l1')
        l2 = None if r.get('l2') is None else num(r['l2'], what + ' l2')
        for lv, nm in ((l1, 'l1'), (l2, 'l2')):
            if lv is not None and lv > mx:
                die('%s: %s %#x above max %#x' % (what, nm, lv, mx))
        if op == 'note' and (l1 is not None or l2 is not None):
            die('%s: a note row has no value' % what)
        if op == 'set' and not r.get('cost'):
            die('%s: a set row needs its cost table' % what)
        after = 0xff
        if op == 'follow':
            prev = out_rows[-1] if out_rows else None
            if not prev or prev['name'] != r.get('after'):
                die('%s: follow must come right after %r' % (what, r.get('after')))
            after = prev['bit']
        manual = bool(r.get('manual'))
        choices = r.get('choices') or []
        if manual and not choices:
            die('%s: manual without choices' % what)
        if len(choices) > MAX_CHOICES:
            die('%s: more than %d choices' % (what, MAX_CHOICES))
        cvals = [choice_value(t, c, what) for c in choices]
        for cv in cvals:
            if cv > mx:
                die('%s: choice %#x above max' % (what, cv))
        label = r.get('label') or r['key'].replace('_', ' ').upper()
        if '"' in label or '\\' in label:
            die('%s: label %r' % (what, label))
        out_rows.append(dict(name=name, key=r['key'], label=label, bit=bit, off=off, gfx_off=g['off'], kind=kind, type=t, l1=l1,
                             l2=l2, max=mx, page=PAGES.get(r.get('page'), None), manual=manual, choices=choices,
                             cvals=cvals, parent=r.get('parent'), after=after))
        if out_rows[-1]['page'] is None:
            die('%s: page %r' % (what, r.get('page')))
    by_name = {r['name']: r for r in out_rows}
    for r in out_rows:
        p = r['parent']
        if p is not None and p not in by_name:
            die('%s: parent %r is not a row' % (r['name'], p))
        r['parent_bit'] = 0xff if p is None else by_name[p]['bit']

    L = ['/* seriess_rows.h - GENERATED by native/tools/gen_seriess.py from native/one/seriess.json and',
         ' * native/one/gfxrows.json; do not edit. The Series S settings\' rows (F4z2, THIET-KE-F4Z2-SERIES-S.md v2,',
         ' * appendix A): one per member, its bit fixed (the piece\'s OLD[bit] and MASK bit), its offset in the',
         ' * settings block (the piece) and from the manager (the module), the Series S value (l1), the lower level\'s',
         ' * (l2), the highest value the piece touches (max), and the page / label / choices of the Game graphics page. */',
         '#pragma once',
         '#include <stdint.h>',
         '',
         '#define SS_NROWS %d' % len(out_rows),
         '#define SS_OP_NOTE 1',
         '#define SS_OP_LOWER 2',
         '#define SS_OP_RAISE 3',
         '#define SS_OP_SET 4',
         '#define SS_OP_FOLLOW 5',
         '#define SS_MAX_CHOICES %d' % MAX_CHOICES,
         '#define SS_NO_BIT 0xffu',
         '',
         'enum { SS_T_QUALITY, SS_T_BOOL, SS_T_FLOAT, SS_T_INT };',
         'enum { SS_PAGE_NONE, SS_PAGE_SHADOWS, SS_PAGE_LIGHTING, SS_PAGE_DRAW, SS_PAGE_EFFECTS };',
         '',
         'struct ss_row {',
         '    const char *name; /* the game\'s member */',
         '    const char *key;  /* larp / kittygasm\'s settings.ini key */',
         '    const char *label; /* the Game graphics page\'s row label (seriess.json "label", else the key in capitals) */',
         '    uint8_t bit, kind, type, page;',
         '    uint16_t off;     /* in the settings block (gfxrows off - 0x808) */',
         '    uint16_t gfx_off; /* from the settings manager (gfxrows off) */',
         '    uint8_t has_l1, has_l2, manual, nchoices;',
         '    uint32_t l1, l2, max;',
         '    uint8_t parent, after; /* bits, SS_NO_BIT: none */',
         '    const char *choice[SS_MAX_CHOICES];',
         '    uint32_t choice_val[SS_MAX_CHOICES];',
         '};',
         '',
         'static const struct ss_row k_ss_rows[SS_NROWS] = {']
    for r in out_rows:
        ch = ', '.join('"%s"' % c for c in r['choices']) or '0'
        cv = ', '.join('0x%xu' % v for v in r['cvals']) or '0'
        L.append('    {"%s", "%s", "%s", %d, %d, %s, %d, 0x%x, 0x%x, %d, %d, %d, %d, 0x%xu, 0x%xu, 0x%xu, 0x%x, 0x%x, {%s}, {%s}},'
                 % (r['name'], r['key'], r['label'], r['bit'], r['kind'], TYPES[r['type']], r['page'], r['off'], r['gfx_off'],
                    r['l1'] is not None, r['l2'] is not None, int(r['manual']), len(r['choices']),
                    r['l1'] or 0, r['l2'] or 0, r['max'], r['parent_bit'], r['after'], ch, cv))
    L.append('};')
    text = '\n'.join(L) + '\n'
    if '--check' in sys.argv:
        cur = open(OUT, encoding='utf-8').read() if os.path.exists(OUT) else ''
        if cur != text:
            sys.stderr.write('gen_seriess: %s is not what seriess.json makes - run python3 native/tools/gen_seriess.py\n'
                             % OUT)
            sys.exit(1)
        print('gen_seriess: header matches (%d rows)' % len(out_rows))
        return
    open(OUT, 'w', encoding='utf-8', newline='\n').write(text)
    print('wrote', OUT, len(out_rows), 'rows')


if __name__ == '__main__':
    main()
