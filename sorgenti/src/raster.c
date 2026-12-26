#include "raster.h"
#include "model.h"
#include "../assets/assets.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Le uscite su PC e su Kobo devono coincidere: niente FMA implicite, solo operazioni IEEE esatte. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#ifndef KD_TRACE                          /* font incorporati e gia' provati: sul Kobo niente abort() */
#define STBTT_assert(x) ((void)0)
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static uint8_t *PX;
void kr_target(uint8_t *px) { PX = px; }

#ifdef KD_TRACE                           /* solo nei test: elenco dei riquadri d'inchiostro disegnati */
kr_box kr_boxes[KR_MAXBOX]; int kr_nboxes;
static void trace(int k, double x0, double y0, double x1, double y1) {
  if (kr_nboxes < KR_MAXBOX) kr_boxes[kr_nboxes++] = (kr_box){ k, (float)x0, (float)y0, (float)x1, (float)y1 };
}
#endif

static inline void blend(uint8_t *p, int gray, int cov /*0..255*/) {
  int d = (gray - *p) * cov;
  *p = (uint8_t)(*p + (d >= 0 ? (d + 127) / 255 : -((-d + 127) / 255)));
}

/* ---------------------------------------------------------------- forme */
#define MAXE 1024
#define SUB 16                            /* sotto-righe per pixel; in orizzontale la copertura e' esatta */
typedef struct { float x0, y0, x1, y1; int dir; } edge;
static edge E[MAXE];
static int nE;
static double sx, sy, cx, cy;

void kr_new(void) { nE = 0; sx = sy = cx = cy = 0; }
static void seg(double x0, double y0, double x1, double y1) {
  if (y0 == y1 || nE >= MAXE) return;
  if (y0 < y1) E[nE++] = (edge){ (float)x0, (float)y0, (float)x1, (float)y1, 1 };
  else         E[nE++] = (edge){ (float)x1, (float)y1, (float)x0, (float)y0, -1 };
}
void kr_close(void) { seg(cx, cy, sx, sy); cx = sx; cy = sy; }
void kr_move(double x, double y) { sx = cx = x; sy = cy = y; }
void kr_line(double x, double y) { seg(cx, cy, x, y); cx = x; cy = y; }
void kr_curve(double x1, double y1, double x2, double y2, double x, double y) {
  const int N = 24;
  double ax = cx, ay = cy;
  for (int i = 1; i <= N; i++) {
    double t = (double)i / N, u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
    if (i == N) kr_line(x, y);
    else kr_line(a * ax + b * x1 + c * x2 + d * x, a * ay + b * y1 + c * y2 + d * y);
  }
}
typedef struct { float x; int dir; } cross;
static float acc[KD_W + 3];               /* differenze: la somma progressiva da' la copertura */
/* aggiunge un tratto [a,b) alla riga con copertura parziale agli estremi */
static void span(float a, float b) {
  if (a < 0) a = 0;
  if (b > KD_W) b = KD_W;
  if (!(b > a)) return;
  int ia = (int)a, ib = (int)b;
  float fa = a - (float)ia, fb = b - (float)ib;
  acc[ia] += 1 - fa; acc[ia + 1] += fa;
  acc[ib] -= 1 - fb; acc[ib + 1] -= fb;
}
void kr_fill(int gray, bool evenodd) {
  if (!PX || !nE) return;
  float top = E[0].y0, bot = E[0].y1;
  for (int i = 1; i < nE; i++) { if (E[i].y0 < top) top = E[i].y0; if (E[i].y1 > bot) bot = E[i].y1; }
  if (top < 0) top = 0;
  if (bot > KD_H) bot = KD_H;
  if (!(bot > top)) return;
#ifdef KD_TRACE
  float l = 1e9f, r = -1e9f;
  for (int i = 0; i < nE; i++) { l = fminf(l, fminf(E[i].x0, E[i].x1)); r = fmaxf(r, fmaxf(E[i].x0, E[i].x1)); }
  trace(1, l, top, r, bot);
#endif
  int y0 = (int)top, y1 = (int)ceilf(bot);
  for (int y = y0; y < y1; y++) {
    cross c[64];
    memset(acc, 0, sizeof acc);
    /* righe attraversate solo da lati verticali (il corpo delle card): basta un campione */
    bool semplice = true;
    for (int i = 0; i < nE && semplice; i++)
      if (E[i].y1 > (float)y && E[i].y0 < (float)(y + 1) && (E[i].x0 != E[i].x1 || E[i].y0 > (float)y || E[i].y1 < (float)(y + 1))) semplice = false;
    int passi = semplice ? 1 : SUB;
    for (int s = 0; s < passi; s++) {
      float yy = (float)y + ((float)s + 0.5f) / SUB;
      int n = 0;
      for (int i = 0; i < nE; i++) if (yy >= E[i].y0 && yy < E[i].y1 && n < 64) {
        float t = (yy - E[i].y0) / (E[i].y1 - E[i].y0);
        cross k = { E[i].x0 + t * (E[i].x1 - E[i].x0), E[i].dir };
        int j = n++;
        while (j > 0 && c[j - 1].x > k.x) { c[j] = c[j - 1]; j--; }
        c[j] = k;
      }
      int w = 0;
      for (int i = 0; i + 1 < n; i++) {
        w += evenodd ? 1 : c[i].dir;
        if (evenodd ? (w & 1) : w != 0) span(c[i].x, c[i + 1].x);
      }
    }
    float a = 0, scala = 255.0f / (float)passi;
    uint8_t *row = PX + (size_t)y * KD_W;
    for (int x = 0; x < KD_W; x++) {
      a += acc[x];
      int v = (int)(a * scala + 0.5f);
      if (v >= 255) row[x] = (uint8_t)gray; else if (v > 0) blend(row + x, gray, v);
    }
  }
}
void kr_rect(double x, double y, double w, double h, int gray) {
  kr_new(); kr_move(x, y); kr_line(x + w, y); kr_line(x + w, y + h); kr_line(x, y + h); kr_close(); kr_fill(gray, false);
}
void kr_circle(double x, double y, double r, int gray) {
  const double k = r * 0.5522847498;
  kr_new(); kr_move(x + r, y);
  kr_curve(x + r, y + k, x + k, y + r, x, y + r);
  kr_curve(x - k, y + r, x - r, y + k, x - r, y);
  kr_curve(x - r, y - k, x - k, y - r, x, y - r);
  kr_curve(x + k, y - r, x + r, y - k, x + r, y);
  kr_close(); kr_fill(gray, false);
}
void kr_icon(int cat, double x, double y, double size, int gray) {
  if (cat <= 0 || cat >= IC_N) return;
  const double k = size / 32;
  const float *p = kd_icons[cat];
  kr_new();
  for (;;) {
    int op = (int)*p++;
    if (op == 0)      { kr_move(x + k * p[0], y + k * p[1]); p += 2; }
    else if (op == 1) { kr_line(x + k * p[0], y + k * p[1]); p += 2; }
    else if (op == 2) { kr_curve(x + k * p[0], y + k * p[1], x + k * p[2], y + k * p[3], x + k * p[4], y + k * p[5]); p += 6; }
    else if (op == 3) kr_close();
    else break;
  }
  kr_fill(gray, true);
}

/* ---------------------------------------------------------------- font */
#define NF 7
static stbtt_fontinfo FI[NF];
static int ready;
int kr_init(void) {
  if (ready) return 0;
  for (int i = 0; i < NF; i++)
    if (!stbtt_InitFont(&FI[i], kd_fonts[i].ttf, 0)) return -1;
  ready = 1;
  return 0;
}
static int face(double size, int weight) {
  if (size >= 56) return weight >= 800 ? 3 : weight >= 700 ? 2 : weight >= 600 ? 1 : 0;
  return weight >= 700 ? 6 : weight >= 600 ? 5 : 4;
}
static int kern(int f, int a, int b) {
  const kd_font_asset *k = &kd_fonts[f];
  return (a < k->nglyph && b < k->nglyph) ? k->km[k->rc[a] * k->ncol + k->cc[b]] : 0;
}

/* cache dei glifi: chiave = font, glifo, corpo in 1/64 px, frazione di pixel in quarti */
typedef struct { uint64_t key; uint8_t *bits; int w, h, x, y; } gl;
#define NC 1024                           /* potenza di due */
#define CACHE_MAX (3u << 20)
static gl GC[NC];
static size_t gc_bytes;
static int gc_n;
static void gc_flush(void) {
  for (int i = 0; i < NC; i++) free(GC[i].bits);
  memset(GC, 0, sizeof GC); gc_bytes = 0; gc_n = 0;
}
static const gl *glyph(int f, int g, double size, int sub) {
  uint64_t s64 = (uint64_t)(size * 64 + 0.5), key = 1 | ((uint64_t)sub << 1) | ((uint64_t)f << 3) | ((uint64_t)g << 6) | (s64 << 22);
  uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 40) & (NC - 1);
  while (GC[h].key) { if (GC[h].key == key) return &GC[h]; h = (h + 1) & (NC - 1); }
  if (gc_n >= NC * 3 / 4 || gc_bytes > CACHE_MAX) {
    gc_flush();
    h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 40) & (NC - 1);
  }
  float sc = stbtt_ScaleForMappingEmToPixels(&FI[f], (float)size);
  int x0, y0, x1, y1;
  stbtt_GetGlyphBitmapBoxSubpixel(&FI[f], g, sc, sc, (float)sub * 0.25f, 0, &x0, &y0, &x1, &y1);
  gl *e = &GC[h];
  e->w = x1 - x0; e->h = y1 - y0; e->x = x0; e->y = y0; e->bits = NULL;
  if (e->w > 0 && e->h > 0 && e->w <= KD_W && e->h <= KD_H) {
    e->bits = calloc((size_t)e->w, (size_t)e->h);
    if (!e->bits) return NULL;            /* memoria finita: il glifo manca ma non si blocca nulla */
    stbtt_MakeGlyphBitmapSubpixel(&FI[f], e->bits, e->w, e->h, e->w, sc, sc, (float)sub * 0.25f, 0, g);
    gc_bytes += (size_t)e->w * (size_t)e->h;
  }
  e->key = key; gc_n++;
  return e;
}

/* scorre i glifi con legature fi/fl e crenatura; se draw e' falso misura soltanto */
static double run(const uint16_t *s, int n, double x, int y, double size, int weight, int gray, bool draw) {
  int f = face(size, weight), prev = 0;
  double sc = size / 1000.0;              /* unitsPerEm dei due font = 1000 */
  long pen = 0;
#ifdef KD_TRACE
  double l = 1e9, tt = 1e9, rr = -1e9, bb = -1e9;
#endif
  for (int i = 0; i < n; i++) {
    int cp = s[i];
    if (cp == 'f' && i + 1 < n && (s[i + 1] == 'i' || s[i + 1] == 'l')) cp = s[++i] == 'i' ? 0xFB01 : 0xFB02;
    int g = stbtt_FindGlyphIndex(&FI[f], cp), adv, lsb;
    if (!g) continue;
    if (prev) pen += kern(f, prev, g);
    if (draw && cp != ' ') {
      double gx = x + (double)pen * sc + 0.125;
      int ix = (int)floor(gx), sub = (int)((gx - ix) * 4);
      const gl *b = glyph(f, g, size, sub);
#ifdef KD_TRACE
      if (b && b->bits) { l = fmin(l, ix + b->x); tt = fmin(tt, y + b->y); rr = fmax(rr, ix + b->x + b->w); bb = fmax(bb, y + b->y + b->h); }
#endif
      if (b && b->bits) for (int r = 0; r < b->h; r++) {
        int yy = y + b->y + r;
        if (yy < 0 || yy >= KD_H) continue;
        for (int c = 0; c < b->w; c++) {
          int xx = ix + b->x + c, v = b->bits[r * b->w + c];
          if (v && xx >= 0 && xx < KD_W) blend(PX + (size_t)yy * KD_W + xx, gray, v);
        }
      }
    }
    stbtt_GetGlyphHMetrics(&FI[f], g, &adv, &lsb);
    pen += adv; prev = g;
  }
#ifdef KD_TRACE
  if (draw && rr > l) trace(0, l, tt, rr, bb);
#endif
  return (double)pen * sc;
}
double kr_width(const uint16_t *s, int n, double size, int weight) { return run(s, n, 0, 0, size, weight, 0, false); }
void kr_text(const uint16_t *s, int n, double x, double y, double size, int weight, int align, int gray) {
  if (!PX || n <= 0) return;
  if (align) x -= kr_width(s, n, size, weight) * (align == KR_CENTER ? 0.5 : 1);
  run(s, n, x, (int)floor(y + 0.5), size, weight, gray, true);
}

/* ---------------------------------------------------------------- UTF-8 */
/* decodifica tollerante: byte errati -> -1 e si avanza di uno */
static int dec(const unsigned char *p, size_t left, int *len) {
  int c = p[0], n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
  *len = 1;
  if (!n || (size_t)n > left) return -1;
  if (n == 1) return c;
  int v = c & (0xFF >> (n + 1));
  for (int i = 1; i < n; i++) { if ((p[i] & 0xC0) != 0x80) return -1; v = v << 6 | (p[i] & 0x3F); }
  *len = n;
  return v;
}
/* lettere scomposte (base + accento), come arrivano a volte dai calendari Apple */
static int compose(int b, int m) {
  static const struct { uint16_t m; const char *base; uint16_t to[24]; } T[] = {
    { 0x300, "AEIOUaeiou", { 0xC0,0xC8,0xCC,0xD2,0xD9,0xE0,0xE8,0xEC,0xF2,0xF9 } },
    { 0x301, "AEIOUYaeiouyCcNnSsZz", { 0xC1,0xC9,0xCD,0xD3,0xDA,0xDD,0xE1,0xE9,0xED,0xF3,0xFA,0xFD,0x106,0x107,0x143,0x144,0x15A,0x15B,0x179,0x17A } },
    { 0x302, "AEIOUaeiou", { 0xC2,0xCA,0xCE,0xD4,0xDB,0xE2,0xEA,0xEE,0xF4,0xFB } },
    { 0x303, "ANOano", { 0xC3,0xD1,0xD5,0xE3,0xF1,0xF5 } },
    { 0x308, "AEIOUaeiouyY", { 0xC4,0xCB,0xCF,0xD6,0xDC,0xE4,0xEB,0xEF,0xF6,0xFC,0xFF,0x178 } },
    { 0x30A, "AaUu", { 0xC5,0xE5,0x16E,0x16F } },
    { 0x30C, "CcSsZzEeRrNn", { 0x10C,0x10D,0x160,0x161,0x17D,0x17E,0x11A,0x11B,0x158,0x159,0x147,0x148 } },
    { 0x327, "CcSs", { 0xC7,0xE7,0x15E,0x15F } } };
  for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (T[i].m == m && b < 128) {
    const char *p = strchr(T[i].base, b);
    return p && *p ? T[i].to[p - T[i].base] : 0;
  }
  return 0;
}
void kr_clean(kr_str *o, const char *u, size_t maxb) {
  o->n = 0;
  if (!u || kr_init()) return;
  size_t len = 0;
  while (len < maxb && u[len]) len++;
  bool last = false;                      /* l'ultimo carattere letto e' davvero l'ultimo scritto */
  for (size_t i = 0; i < len && o->n < KR_MAXCP;) {
    int l, c = dec((const unsigned char *)u + i, len - i, &l);
    i += (size_t)l;
    if (c >= 0x300 && c < 0x370) {
      int k = last && o->n ? compose(o->s[o->n - 1], c) : 0;
      if (k) o->s[o->n - 1] = (uint16_t)k;
      continue;
    }
    last = false;
    if (c == 9 || c == 10 || c == 11 || c == 12 || c == 13 || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000) c = ' ';
    else if (c == 0x2010 || c == 0x2011 || c == 0x2012) c = '-';
    else if (c == 0x2BC || c == 0x201B) c = 0x2019;
    if (c < 0x20 || c > 0xFFFF || !stbtt_FindGlyphIndex(&FI[0], c) || !stbtt_FindGlyphIndex(&FI[4], c)) continue;
    o->s[o->n++] = (uint16_t)c; last = true;
  }
}
