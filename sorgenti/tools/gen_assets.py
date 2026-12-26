#!/usr/bin/env python3
"""Genera assets/fonts.c, assets/icons.c e assets/assets.h.
Fonte: assets/src/RedHat{Display,Text}-vf.ttf (github.com/google/fonts, ofl/redhatdisplay e ofl/redhattext).
Uso: python3 -I tools/gen_assets.py      Serve: fontTools."""
import io, os
from fontTools import subset
from fontTools.pens.recordingPen import DecomposingRecordingPen, RecordingPen
from fontTools.svgLib.path import parse_path
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

A = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets')
FONTS = [('Display', w) for w in (500, 600, 700, 800)] + [('Text', w) for w in (500, 600, 700)]
UNI = (list(range(0x20, 0x7f)) + list(range(0xa1, 0x180)) + [0x218, 0x219, 0x21a, 0x21b, 0x2032, 0x2033,
       0x2013, 0x2014, 0x2015, 0x2018, 0x2019, 0x201a, 0x201c, 0x201d, 0x201e, 0x2020, 0x2021, 0x2022, 0x2026,
       0x2030, 0x2039, 0x203a, 0x2044, 0x20ac, 0x2122, 0x2212, 0x2260, 0x1e9e, 0xfb01, 0xfb02])
# stessi path SVG dell'anteprima, nell'ordine di kd_cat
ICONS = [('', ''),
 ('foto', 'M2 9h7l3-4h8l3 4h7v18H2zM16 12a6 6 0 1 0 .01 0zM16 15.200a2.800 2.800 0 1 1-.01 0z'),
 ('video', 'M2 8h19v16H2zM23 14l7-5v14l-7-5z'),
 ('appuntamenti', 'M16 2a14 14 0 1 0 .01 0zM14 7h4v8l6 4-2 3.300-8-5.300z'),
 ('lavoro', 'M11 4h10v5h9v18H2V9h9zM14 7v2h4V7zM2 16v2h28v-2z'),
 ('personale', 'M16 3a6.500 6.500 0 1 0 .01 0zM3 29c0-8 5-12 13-12s13 4 13 12z'),
 ('scuola', 'M4 3h20a4 4 0 0 1 4 4v22H8a4 4 0 0 1-4-4zM8 23a2 2 0 0 0 0 4h17v-4zM10 8v3h12V8zM10 13v3h8v-3z'),
 ('fare', 'M16 4a12 12 0 1 0 .01 0zM16 8a8 8 0 1 1-.01 0z'),
 # icone di servizio e del meteo, vedi IC_* in raster.h
 ('aggiorna', 'M25.99 9.00A12.2 12.2 0 1 1 12.84 4.22L11.70 -0.03L19.82 5.79L14.81 11.56L13.72 7.50A8.8 8.8 0 1 0 23.21 10.95z'),
 ('luce', 'M9.80 16.00a6.2 6.2 0 1 0 12.4 0a6.2 6.2 0 1 0 -12.4 0zM25.30 14.50L30.00 14.50L30.00 17.50L25.30 17.50zM23.64 21.52L26.96 24.84L24.84 26.96L21.52 23.64zM17.50 25.30L17.50 30.00L14.50 30.00L14.50 25.30zM10.48 23.64L7.16 26.96L5.04 24.84L8.36 21.52zM6.70 17.50L2.00 17.50L2.00 14.50L6.70 14.50zM8.36 10.48L5.04 7.16L7.16 5.04L10.48 8.36zM14.50 6.70L14.50 2.00L17.50 2.00L17.50 6.70zM21.52 8.36L24.84 5.04L26.96 7.16L23.64 10.48z'),
 ('orario', 'M6 4h20a3 3 0 0 1 3 3v18a3 3 0 0 1-3 3H6a3 3 0 0 1-3-3V7a3 3 0 0 1 3-3zM6.5 11.5h5v4.500h-5zM13.5 11.5h5v4.500h-5zM20.5 11.5h5v4.500h-5zM6.5 18.8h5v4.500h-5zM13.5 18.8h5v4.500h-5zM20.5 18.8h5v4.500h-5z'),
 ('nuvola', 'M9 25a6.300 6.300 0 0 1-.8-12.500A8.600 8.600 0 0 1 24.600 13.400A5.900 5.900 0 0 1 24 25z'),
 ('pioggia', 'M9 19.500a5.800 5.800 0 0 1-.7-11.500A8.200 8.200 0 0 1 24 8.600A5.500 5.500 0 0 1 23.600 19.500zM9.5 22.500h2.800l-2.200 6.500h-2.800zM15.5 22.500h2.800l-2.200 6.500h-2.800zM21.5 22.500h2.800l-2.200 6.500h-2.800z'),
 ('neve', 'M9 19.500a5.800 5.800 0 0 1-.7-11.500A8.200 8.200 0 0 1 24 8.600A5.500 5.500 0 0 1 23.600 19.500zM7.50 25.50a2 2 0 1 0 4 0a2 2 0 1 0 -4 0zM14.00 28.00a2 2 0 1 0 4 0a2 2 0 1 0 -4 0zM20.50 25.50a2 2 0 1 0 4 0a2 2 0 1 0 -4 0z'),
 ('nebbia', 'M4 7h24v3H4zM7 13.500h21v3H7zM4 20h20v3H4zM8 26.500h18v3H8z'),
 ('temporale', 'M9 19.500a5.800 5.800 0 0 1-.7-11.500A8.200 8.200 0 0 1 24 8.600A5.500 5.500 0 0 1 23.600 19.500zM16.500 21l-6 6h4l-2 5 8-7h-4.300l2.300-4z'),
 ('presa', 'M10 2h3.200v7h-3.200zM18.800 2h3.200v7h-3.200zM7 10.500h18v5a9 9 0 0 1-7.400 8.850V30h-3.200v-5.650A9 9 0 0 1 7 15.500z'),
 ('pomodoro', 'M16 10.200C13.500 8 3.500 7.800 3.500 18.500 3.500 25.500 9 30 16 30S28.500 25.500 28.500 18.500C28.500 7.800 18.500 8 16 10.200zM14.300 8.300C12.500 4.800 9 4 7 5.200 9 5.600 10.300 6.600 11.300 7.900zM17.700 8.300C19.500 4.800 23 4 25 5.200 23 5.600 21.700 6.600 20.700 7.900zM14.900 2h2.300v5.800h-2.300z')]

def kern_rows(f, order):
    """Applica come HarfBuzz tutte le tabelle PairPos della funzione 'kern', sommandole."""
    T = f['GPOS'].table
    idx = sorted({i for r in T.FeatureList.FeatureRecord if r.FeatureTag == 'kern' for i in r.Feature.LookupListIndex})
    adv = lambda v: (getattr(v, 'XAdvance', 0) or 0) if v is not None else 0
    rows = {g: [0] * len(order) for g in order}
    for i in idx:
        lk = T.LookupList.Lookup[i]
        subs = [s.ExtSubTable if lk.LookupType == 9 else s for s in lk.SubTable]
        prep = []
        for s in subs:
            cov = set(s.Coverage.glyphs)
            if s.Format == 1:
                prep.append((cov, {g: {p.SecondGlyph: adv(p.Value1) for p in ps.PairValueRecord}
                                   for g, ps in zip(s.Coverage.glyphs, s.PairSet)}, None))
            else:
                prep.append((cov, None, s))
        for a in order:
            for j, b in enumerate(order):
                for cov, one, s in prep:
                    if a not in cov: continue
                    if one is not None:
                        if b in one[a]: rows[a][j] += one[a][b]; break
                    else:
                        c1 = s.ClassDef1.classDefs.get(a, 0); c2 = s.ClassDef2.classDefs.get(b, 0)
                        rows[a][j] += adv(s.Class1Record[c1].Class2Record[c2].Value1); break
    return rows

def carr(data, per=20):
    data = list(data)
    return '\n'.join(','.join(map(str, data[i:i + per])) + ',' for i in range(0, len(data), per))

c = ['/* GENERATO da tools/gen_assets.py - non modificare. Red Hat Display/Text, licenza OFL 1.1 */', '#include "assets.h"']
recs, tot = [], 0
for fam, wt in FONTS:
    f = TTFont(os.path.join(A, 'src', f'RedHat{fam}-vf.ttf'))
    f = instancer.instantiateVariableFont(f, {'wght': wt}, overlap=instancer.OverlapMode.KEEP_AND_SET_FLAGS)
    o = subset.Options(); o.layout_features = ['kern']; o.hinting = False; o.notdef_outline = False; o.name_IDs = []
    o.drop_tables += ['STAT', 'GDEF', 'meta', 'gasp', 'DSIG']
    s = subset.Subsetter(o); s.populate(unicodes=UNI); s.subset(f)
    b = io.BytesIO(); f.save(b); b.seek(0); f = TTFont(b)
    order = f.getGlyphOrder(); rows = kern_rows(f, order)
    # comprime: righe uguali e colonne uguali diventano classi
    rk, rc = {}, []
    for g in order: rc.append(rk.setdefault(tuple(rows[g]), len(rk)))
    ck, cc = {}, []
    for col in zip(*rk): cc.append(ck.setdefault(col, len(ck)))
    mat = [v for row in zip(*ck) for v in row]
    assert max(rc) < 256 and max(cc) < 256 and all(-32768 < v < 32768 for v in mat)
    for t in ('GPOS', 'GSUB', 'post', 'name', 'OS/2'):
        if t in f: del f[t]
    b = io.BytesIO(); f.save(b, reorderTables=False); d = b.getvalue(); n = f'{fam.lower()}{wt}'
    c += [f'static const unsigned char ttf_{n}[]={{', carr(d), '};', f'static const unsigned char rc_{n}[]={{', carr(rc), '};',
          f'static const unsigned char cc_{n}[]={{', carr(cc), '};', f'static const short km_{n}[]={{', carr(mat), '};']
    recs.append(f'{{ttf_{n},{len(d)},{len(order)},rc_{n},cc_{n},km_{n},{len(ck)}}}')
    tot += len(d) + len(rc) + len(cc) + 2 * len(mat)
    print(fam, wt, 'ttf', len(d), 'glifi', len(order), 'kern', len(rk), 'x', len(ck))
c += [f'const kd_font_asset kd_fonts[{len(FONTS)}]={{', ',\n'.join(recs), '};']
open(os.path.join(A, 'fonts.c'), 'w').write('\n'.join(c) + '\n')

ic = ['/* GENERATO da tools/gen_assets.py: icone 32x32. 0=M x y, 1=L x y, 2=C x1 y1 x2 y2 x y, 3=Z, 4=fine */', '#include "assets.h"']
for n, p in ICONS:
    r = RecordingPen(); v = []
    if p: parse_path(p, r)
    for op, a in r.value:
        k = {'moveTo': 0, 'lineTo': 1, 'curveTo': 2, 'closePath': 3, 'endPath': 3}[op]
        v += [str(k)] + [f'{round(x, 4)}f' if x != int(x) else f'{int(x)}' for q in a for x in q]
    ic.append(f'static const float ic_{n or "none"}[]={{{",".join(v + ["4"])}}};')
ic.append('const float *const kd_icons[18]={' + ','.join('ic_' + (n or 'none') for n, _ in ICONS) + '};')
open(os.path.join(A, 'icons.c'), 'w').write('\n'.join(ic) + '\n')
open(os.path.join(A, 'assets.h'), 'w').write('''/* GENERATO da tools/gen_assets.py */
#ifndef KD_ASSETS_H
#define KD_ASSETS_H
typedef struct { const unsigned char *ttf; int len, nglyph; const unsigned char *rc, *cc; const short *km; int ncol; } kd_font_asset;
/* 0-3 Display 500,600,700,800 ; 4-6 Text 500,600,700 */
extern const kd_font_asset kd_fonts[7];
extern const float *const kd_icons[18]; /* indice = kd_cat */
#endif
''')
print('totale byte', tot)
