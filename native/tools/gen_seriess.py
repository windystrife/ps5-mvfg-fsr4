"""Generate native/one/seriess_rows.h for the Series S settings (F4z2; ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2,
appendix A) and the full list (F4z3; THIET-KE-F4Z3-FULL-GFX.md v2, 2 and 3.2): the 99 rows of native/one/seriess.json
- bits 0..44 the F4z2 rows (SS_NROWS, the v2 table), bits 45..98 every other member of the block in offset order
(SS3_NROWS, the v3 table) - checked against native/one/gfxrows.json (the game's own member names, offsets and types). The payload builds the piece's table from these rows (seriess_build.h), the
module reads them back by bit (gfxset.inc, menu.inc). Run from the repo root:
    python3 native/tools/gen_seriess.py           (writes the header)
    python3 native/tools/gen_seriess.py --check   (exits 1 when the committed header differs)
Refuses: a name the game does not have, a block offset that is not gfxrows off - 0x808 or whose member does not fit in
0x450..0x5df (a 4-byte one 4-aligned),
a type that does not match the game's, a kind that is not op x 2 + (1 for a bool), a bit used twice or above 63, a
value above its row's max, a `follow` row not right after its `after` row, a `set` row without `cost`, a manual row
without choices, a choice that is not a value of its type.
F4z3 (T14): rows 0..44 must be bits 0..44 and the rest bits 45.. in offset order; `key` null only on a row that is not
manual; `tier` (A / B) only on a manual row of bit >= 45, and every manual row of bit >= 45 has one; `refuse` (fork /
ps5) only on a row that is not manual; `dir` up only on a manual int row; `lx` (the Series X value, xml) only on a
bool / int / float row, at most max, equal to l1 unless `lx_set`; `lx_set` only on GrassLod and
ShadowAlphaTintedShadows; never `lx` on an Rt* row unless lx == l1 == 0, never `lx_set` on Rt* / Bvh* /
WaterReflectionRes*.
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
GAME_TYPE = {'quality': ('quality', 'uint'), 'bool': ('bool',), 'float': ('float',), 'int': ('int', 'uint', 'mode')}
PAGES = {None: 0, 'shadows': 1, 'lighting': 2, 'draw': 3, 'effects': 4, 'textures': 5, 'more': 6}
TIERS = {None: 0, 'A': 1, 'B': 2}
REFUSE = {None: 0, 'fork': 1, 'ps5': 2}
V2_BITS = 45                          # bits 0..44: the F4z2 table (SS_NROWS); never changes
LX_SET_OK = ('GrassLod', 'ShadowAlphaTintedShadows')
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
        if not isinstance(bit, int) or not 0 <= bit <= 127 or bit in seen_bits or bit != i:
            die('%s: bit %r (0..127, once, the row\'s place in the file)' % (what, bit))
        if bit >= V2_BITS and out_rows and out_rows[-1]['bit'] >= V2_BITS and off <= out_rows[-1]['off']:
            die('%s: rows from bit %d on go in offset order' % (what, V2_BITS))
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
        key = r.get('key')
        if key is None and manual:
            die('%s: a manual row needs its key' % what)
        tier = r.get('tier')
        if tier not in TIERS:
            die('%s: tier %r' % (what, tier))
        if tier and (not manual or bit < V2_BITS):
            die('%s: tier only on a manual row of bit >= %d' % (what, V2_BITS))
        if manual and bit >= V2_BITS and not tier:
            die('%s: a manual row of bit >= %d needs its tier' % (what, V2_BITS))
        refuse = r.get('refuse')
        if refuse not in REFUSE or (refuse and manual):
            die('%s: refuse %r (fork / ps5, only on a row that is not manual)' % (what, refuse))
        d = r.get('dir', 'down')
        if d not in ('down', 'up') or (d == 'up' and (not manual or t != 'int')):
            die('%s: dir %r (up only on a manual int row)' % (what, d))
        lx = None if r.get('lx') is None else num(r['lx'], what + ' lx')
        lx_set = bool(r.get('lx_set'))
        if lx is not None:
            if t not in ('bool', 'int', 'float'):
                die('%s: lx on a %s row (the Series X xml has numbers and switches only)' % (what, t))
            if lx > mx:
                die('%s: lx %#x above max %#x' % (what, lx, mx))
            if not lx_set and lx != l1:
                die('%s: lx %#x is not l1 (only GrassLod / ShadowAlphaTintedShadows set a value)' % (what, lx))
            if name.startswith('Rt') and not (lx == 0 and l1 == 0):
                die('%s: lx on an Rt* row' % what)
        if lx_set and (lx is None or name not in LX_SET_OK):
            die('%s: lx_set only on %s, with lx' % (what, ' / '.join(LX_SET_OK)))
        if lx_set and (name.startswith('Rt') or name.startswith('Bvh') or name.startswith('WaterReflectionRes')):
            die('%s: lx_set on a row that is never raised' % what)
        choices = r.get('choices') or []
        if manual and not choices:
            die('%s: manual without choices' % what)
        if len(choices) > MAX_CHOICES:
            die('%s: more than %d choices' % (what, MAX_CHOICES))
        cvals = [choice_value(t, c, what) for c in choices]
        for cv in cvals:
            if cv > mx:
                die('%s: choice %#x above max' % (what, cv))
        label = r.get('label') or (key or name).replace('_', ' ').upper()
        if '"' in label or '\\' in label:
            die('%s: label %r' % (what, label))
        out_rows.append(dict(name=name, key=key, label=label, tier=TIERS[tier], dir_up=int(d == 'up'), refuse=REFUSE[refuse],
                             lx=lx, lx_set=int(lx_set), bit=bit, off=off, gfx_off=g['off'], kind=kind, type=t, l1=l1,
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
    nv2 = sum(1 for r in out_rows if r['bit'] < V2_BITS)
    if nv2 != V2_BITS or any(r['bit'] >= V2_BITS for r in out_rows[:V2_BITS]):
        die('the first %d rows must be bits 0..%d (the F4z2 table)' % (V2_BITS, V2_BITS - 1))

    L = ['/* seriess_rows.h - GENERATED by native/tools/gen_seriess.py from native/one/seriess.json and',
         ' * native/one/gfxrows.json; do not edit. The Series S settings\' rows (F4z2, THIET-KE-F4Z2-SERIES-S.md v2,',
         ' * appendix A; F4z3, THIET-KE-F4Z3-FULL-GFX.md v2): one per member, its bit fixed (the piece\'s OLD[bit] and',
         ' * MASK bit), its offset in the settings block (the piece) and from the manager (the module), the Series S value',
         ' * (l1), the lower level\'s (l2), the Series X value (lx; lx_set: set both ways), the highest value the piece',
         ' * touches (max), and the page / label / choices of the Game graphics page. The first SS_NROWS rows (bits',
         ' * 0..44) are the F4z2 table, unchanged; SS3_NROWS is every member of the block (the full list, v3). */',
         '#pragma once',
         '#include <stdint.h>',
         '',
         '#define SS_NROWS %d' % V2_BITS,
         '#define SS3_NROWS %d' % len(out_rows),
         '#define SS_OP_NOTE 1',
         '#define SS_OP_LOWER 2',
         '#define SS_OP_RAISE 3',
         '#define SS_OP_SET 4',
         '#define SS_OP_FOLLOW 5',
         '#define SS_MAX_CHOICES %d' % MAX_CHOICES,
         '#define SS_NO_BIT 0xffu',
         '',
         'enum { SS_T_QUALITY, SS_T_BOOL, SS_T_FLOAT, SS_T_INT };',
         'enum { SS_PAGE_NONE, SS_PAGE_SHADOWS, SS_PAGE_LIGHTING, SS_PAGE_DRAW, SS_PAGE_EFFECTS, SS_PAGE_TEXTURES, SS_PAGE_MORE };',
         'enum { SS_TIER_NONE, SS_TIER_A, SS_TIER_B };    /* B: no reader found in the PS5 game (test switch) */',
         'enum { SS_REFUSE_NONE, SS_REFUSE_FORK, SS_REFUSE_PS5 };',
         '',
         'struct ss_row {',
         '    const char *name; /* the game\'s member */',
         '    const char *key;  /* larp / kittygasm\'s settings.ini key; NULL: a member with no key */',
         '    const char *label; /* the Game graphics page\'s row label (seriess.json "label", else the key in capitals) */',
         '    uint8_t bit, kind, type, page;',
         '    uint16_t off;     /* in the settings block (gfxrows off - 0x808) */',
         '    uint16_t gfx_off; /* from the settings manager (gfxrows off) */',
         '    uint8_t has_l1, has_l2, manual, nchoices;',
         '    uint32_t l1, l2, max;',
         '    uint8_t parent, after; /* bits, SS_NO_BIT: none */',
         '    const char *choice[SS_MAX_CHOICES];',
         '    uint32_t choice_val[SS_MAX_CHOICES];',
         '    uint8_t tier, dir_up, refuse; /* dir_up: a higher number is cheaper (own choices raise) */',
         '    uint8_t has_lx, lx_set;',
         '    uint32_t lx;',
         '};',
         '',
         'static const struct ss_row k_ss_rows[SS3_NROWS] = {']
    for r in out_rows:
        ch = ', '.join('"%s"' % c for c in r['choices']) or '0'
        cv = ', '.join('0x%xu' % v for v in r['cvals']) or '0'
        key = '"%s"' % r['key'] if r['key'] else '0'
        L.append('    {"%s", %s, "%s", %d, %d, %s, %d, 0x%x, 0x%x, %d, %d, %d, %d, 0x%xu, 0x%xu, 0x%xu, 0x%x, 0x%x, {%s}, {%s}, '
                 '%d, %d, %d, %d, %d, 0x%xu},'
                 % (r['name'], key, r['label'], r['bit'], r['kind'], TYPES[r['type']], r['page'], r['off'], r['gfx_off'],
                    r['l1'] is not None, r['l2'] is not None, int(r['manual']), len(r['choices']),
                    r['l1'] or 0, r['l2'] or 0, r['max'], r['parent_bit'], r['after'], ch, cv,
                    r['tier'], r['dir_up'], r['refuse'], r['lx'] is not None, r['lx_set'], r['lx'] or 0))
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
