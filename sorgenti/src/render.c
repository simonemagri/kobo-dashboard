/* Traduzione in C della funzione draw() dell'anteprima (kobo/index.html). Coordinate identiche. */
#include "model.h"
#include "raster.h"
#include "render_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

/* Lo sfondo delle card nell'anteprima e' #ebebeb. Fra i 16 grigi il piu' vicino e' 0xEE, ma sulla carta
   elettronica e' un solo gradino sotto il bianco e tende a sparire; 0xDD (due gradini) resta visibile e il
   testo #555 sopra mantiene un contrasto di circa 5,5:1. */
#define BG 0xDD
#define M 44.0
#define R 984.0
#define LIMIT 1384.0                      /* fondo dell'area contenuti */

/* ---------------------------------------------------------------- date, senza libc locale */
static const char *const GG[7] = { "luned\xC3\xAC", "marted\xC3\xAC", "mercoled\xC3\xAC", "gioved\xC3\xAC", "venerd\xC3\xAC", "sabato", "domenica" };
static const char *const MM[12] = { "gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre" };
static int mdays(int y, int m) {
  static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  return m == 2 && (y % 4 == 0 && (y % 100 || y % 400 == 0)) ? 29 : d[m - 1];
}
static bool okdate(int d) {
  int y = d / 10000, m = d / 100 % 100, g = d % 100;
  return y >= 1970 && y <= 2199 && m >= 1 && m <= 12 && g >= 1 && g <= mdays(y, m);
}
static int serial(int d) {                /* giorni dal 1 marzo dell'anno 0 */
  int y = d / 10000, m = d / 100 % 100, g = d % 100;
  if (m <= 2) { y--; m += 12; }
  return y * 365 + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + g - 1;
}
static int wday(int d) { return (serial(d) + 2) % 7; } /* 0 = lunedi' */
static int next_day(int d) {
  int y = d / 10000, m = d / 100 % 100, g = d % 100;
  if (++g > mdays(y, m)) { g = 1; if (++m > 12) { m = 1; y++; } }
  return y * 10000 + m * 100 + g;
}
static void d_dm(char *o, size_t n, int d) { snprintf(o, n, "%d %.3s", d % 100, MM[d / 100 % 100 - 1]); }
static void d_wd(char *o, size_t n, int d) { snprintf(o, n, "%.3s %d", GG[wday(d)], d % 100); }

/* ---------------------------------------------------------------- forme e testo */
/* angolo continuo: la curva parte prima e si chiude piu' piatta di un arco */
/* riquadri disegnati, per la versione scura dello standby: 0 card chiara, 1 card nera, 2 bottone nero (scelto) */
static struct { int x, y, w, h, e, tipo; } RQ[96]; static int nrq;
static void sq(double x, double y, double w, double h, double r, int col) {
  if (nrq < 96 && (col == BG || col == 0)) {
    bool dentro = false;
    for (int i = 0; i < nrq; i++) dentro |= x >= RQ[i].x && y >= RQ[i].y && x + w <= RQ[i].x + RQ[i].w + 1 && y + h <= RQ[i].y + RQ[i].h + 1;
    if (!dentro) { RQ[nrq].x = (int)x; RQ[nrq].y = (int)y; RQ[nrq].w = (int)(w + .99); RQ[nrq].h = (int)(h + .99); RQ[nrq].e = (int)(r * 1.3 + 2); RQ[nrq++].tipo = col == BG ? 0 : w > 300 && h > 100 ? 1 : 2; }
  }
  double e = r * 1.3;
  if (e > w / 2) e = w / 2;
  if (e > h / 2) e = h / 2;
  double k = e * .3;
  kr_new(); kr_move(x + e, y); kr_line(x + w - e, y);
  kr_curve(x + w - k, y, x + w, y + k, x + w, y + e); kr_line(x + w, y + h - e);
  kr_curve(x + w, y + h - k, x + w - k, y + h, x + w - e, y + h); kr_line(x + e, y + h);
  kr_curve(x + k, y + h, x, y + h - k, x, y + h - e); kr_line(x, y + e);
  kr_curve(x, y + k, x + k, y, x + e, y); kr_close(); kr_fill(col, false);
}
static void card(double x, double y, double w, double h, int col) { sq(x, y, w, h, 54, col); }
/* freccia: v = -1 a sinistra, 1 a destra; h = mezza altezza */
static void freccia(double x, double y, double h, int v, double s, int col) {
  double k = s * .7071, a = x - v * h / 2, b = x + v * h / 2;
  kr_new(); kr_move(a - v * k / 2, y - h + k / 2); kr_line(a + v * k / 2, y - h - k / 2); kr_line(b + v * k, y);
  kr_line(a + v * k / 2, y + h + k / 2); kr_line(a - v * k / 2, y + h - k / 2); kr_line(b - v * k, y); kr_close(); kr_fill(col, false);
}
static void ring(double x, double y, double r) { kr_circle(x, y, r + 2.5, 0); kr_circle(x, y, r - 2.5, 255); }

/* pallino delle fatte: stesso ingombro dell'anello, pieno, con la spunta bianca (due tratti a 45 gradi) */
static void ring_done(double x, double y, double r) {
  double R2 = r + 2.5, d = R2 * .085, ax = x - .44 * R2, ay = y - .02 * R2, bx = x - .13 * R2, by = y + .29 * R2, cx = x + .45 * R2, cy = y - .29 * R2;
  kr_circle(x, y, R2, 0);
  kr_new(); kr_move(ax + d, ay - d); kr_line(bx, by - 2 * d); kr_line(cx - d, cy - d); kr_line(cx + d, cy + d);
  kr_line(bx, by + 2 * d); kr_line(ax - d, ay + d); kr_close(); kr_fill(255, false);
}

typedef struct { kr_str l[10]; int n; } lines;
/* accorcia q finche' con l'ellissi sta in w */
static void ellipsis(kr_str *q, double w, double size, int wt) {
  while (q->n > 0) {
    int n = q->n;
    while (n > 0 && (q->s[n - 1] == ' ' || q->s[n - 1] == ',' || q->s[n - 1] == ':' || q->s[n - 1] == ';' || q->s[n - 1] == '-')) n--;
    if (n > KR_MAXCP - 1) n = KR_MAXCP - 1;
    q->n = n; q->s[n] = 0x2026;
    if (kr_width(q->s, n + 1, size, wt) <= w) break;
    if (n == 0) return;                   /* neppure i puntini ci stanno: riga vuota */
    q->n = n - 1;
  }
  if (q->n >= 0 && q->n < KR_MAXCP) { q->s[q->n] = 0x2026; if (kr_width(q->s, q->n + 1, size, wt) <= w) q->n++; }
}
/* a capo per parole, al massimo max righe; brk = spezza anche le parole troppo lunghe */
static void wrap(lines *L, const kr_str *s, double w, double size, int wt, int max, bool brk) {
  if (max > 10) max = 10;
  if (max < 1) max = 1;
  L->n = 0;
  kr_str cur; cur.n = 0;
  bool more = false;
  int i = 0;
  for (;;) {
    while (i < s->n && s->s[i] == ' ') i++;
    if (i >= s->n) break;
    int j = i;
    while (j < s->n && s->s[j] != ' ') j++;
    kr_str t = cur;
    if (t.n && t.n < KR_MAXCP) t.s[t.n++] = ' ';
    for (int k = i; k < j && t.n < KR_MAXCP; k++) t.s[t.n++] = s->s[k];
    if (kr_width(t.s, t.n, size, wt) > w) {
      if (cur.n) { if (L->n == max) { more = true; break; } L->l[L->n++] = cur; cur.n = 0; if (L->n == max) { more = true; break; } continue; }
      if (brk) {
        while (t.n > 1 && kr_width(t.s, t.n, size, wt) > w) t.n--;
        j = i + t.n;
        L->l[L->n++] = t; i = j;
        if (L->n == max) { while (i < s->n && s->s[i] == ' ') i++; more = i < s->n; break; }
        continue;
      }
    }
    cur = t; i = j;
  }
  /* riga unica: se la parola che non entra ci sta per almeno 4 lettere si taglia li' ("Storia, interr...") */
  if (more && max == 1 && L->n == 1) {
    int j = i;
    while (j < s->n && s->s[j] != ' ') j++;
    kr_str t = L->l[0];
    if (t.n < KR_MAXCP) t.s[t.n++] = ' ';
    int b0 = t.n;
    for (int k = i; k < j && t.n < KR_MAXCP; k++) t.s[t.n++] = s->s[k];
    ellipsis(&t, w, size, wt);
    if (t.n - 1 - b0 >= 4) { L->l[0] = t; more = false; }
  }
  if (!more && cur.n && L->n < max) L->l[L->n++] = cur;
  for (int k = 0; k < L->n; k++)
    if ((more && k == L->n - 1) || kr_width(L->l[k].s, L->l[k].n, size, wt) > w) ellipsis(&L->l[k], w, size, wt);
}
static int text_k(const kr_str *s, double x, double y, double w, double size, int wt, int max, int col, int align, bool fatta) {
  lines L;
  if (fatta) col = col > 128 ? 0xAA : 0x55;
  wrap(&L, s, w, size, wt, max, false);
  for (int i = 0; i < L.n; i++) {
    double yy = y + i * size * 1.16;
    kr_text(L.l[i].s, L.l[i].n, x, yy, size, wt, align, col);
    if (fatta && L.l[i].n) { /* una riga per ogni riga di testo, a meta' delle minuscole, su pixel interi */
      kr_rect(x, (int)(yy - size * .3), kr_width(L.l[i].s, L.l[i].n, size, wt), size >= 44 ? 4 : 3, col > 128 ? 255 : 0);
#ifdef KD_TRACE
      kr_boxes[kr_nboxes - 1].kind = 2;
#endif
    }
  }
  return L.n;
}
static int text(const char *u, double x, double y, double w, double size, int wt, int max, int col) {
  kr_str s; kr_clean(&s, u, 256);
  return text_k(&s, x, y, w, size, wt, max, col, KR_LEFT, false);
}
static double width(const char *u, double size, int wt) { kr_str s; kr_clean(&s, u, 256); return kr_width(s.s, s.n, size, wt); }
static void right(const char *u, double x, double y, double size, int wt, int col) {
  kr_str s; kr_clean(&s, u, 256);
  kr_text(s.s, s.n, x, y, size, wt, KR_RIGHT, col);
}
/* corpo piu' grande possibile (fino a size) perche' il testo stia in w */
static double fit(const char *u, double size, double min, int wt, double w) {
  while (size > min && width(u, size, wt) > w) size -= 1;
  return size;
}
static double dmin(double a, double b) { return a < b ? a : b; }
static double dmax(double a, double b) { return a > b ? a : b; }
static const char *cap(char *b, size_t n, const char *s) {
  snprintf(b, n, "%s", s);
  if (b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 32);
  return b;
}

/* ---------------------------------------------------------------- voci */
typedef const kd_item *it;
typedef struct { it v[KD_MAX_ITEMS]; int n; } vec;
typedef enum { K_FARE, K_JOB, K_SCUOLA, K_EVENTO } tipo;
typedef struct { const kd_model *m; const kd_config *c; uint8_t *px; int t, n; double z; vec a, b, d, e; } ctx;

static tipo kind(it a) {
  if (a->job || a->cat == CAT_FOTO || a->cat == CAT_VIDEO) return K_JOB;
  if (a->cat == CAT_SCUOLA) return K_SCUOLA;
  if (a->cat == CAT_APPUNTAMENTI || a->cat == CAT_LAVORO || a->cat == CAT_PERSONALE) return K_EVENTO;
  return K_FARE;
}
static int date(it a) { return okdate(a->date) ? a->date : 0; }
static int icon_of(it a) { /* un lavoro senza foto/video prende la valigetta, non un buco */
  int c = (int)a->cat;
  if (c < 0 || c > 7) c = 0;
  return kind(a) == K_JOB && (c == CAT_NONE || c == CAT_FARE) ? CAT_LAVORO : c;
}
static bool cat_on(const ctx *x, it a) { int c = icon_of(a); return c > 0 && c < 8 && x->c->cat_on[c]; }
static void push(vec *v, it a) { if (v->n < KD_MAX_ITEMS) v->v[v->n++] = a; }
static int cmp(it a, it b) {
  int x = date(a), y = date(b);
  return x != y ? (x < y ? -1 : 1) : strncmp(a->sort, b->sort, sizeof a->sort);
}
static void sortv(vec *v) {               /* inserimento: stabile, e i dati arrivano gia' ordinati */
  for (int i = 1; i < v->n; i++) { it a = v->v[i]; int j = i; while (j > 0 && cmp(v->v[j - 1], a) > 0) { v->v[j] = v->v[j - 1]; j--; } v->v[j] = a; }
}
/* ---- ordine e zone: stato dell'ultima resa */
static bool keep;
static bool ORD[KD_MAX_ITEMS];            /* "done" usato per ordinare nell'ultima resa completa */
static int ord_n = -1; static uint64_t ord_h;
static kd_hit HITS[64]; static int n_hits;
static int pag_v, pag_n = 1, mese_v;
void kd_render_month(int o) { mese_v = o < -12 ? -12 : o > 24 ? 24 : o; }
int kd_render_month_now(void) { return mese_v; }
void kd_render_page(int p) { pag_v = p < 0 ? 0 : p; }
int kd_render_page_now(int *tot) { if (tot) *tot = pag_n; return pag_v; }
void kd_render_keep_order(bool k) { keep = k; }
int kd_hits(kd_hit *out, int max) {
  int n = 0;
  while (out && n < n_hits && n < max) { out[n] = HITS[n]; n++; }
  return n;
}
static void hit(double x, double y0, double y1, double w, kd_action a, int item) {
  int t = (int)(y0 + .5), b = (int)(y1 + .5);
  if (n_hits < 64) HITS[n_hits++] = (kd_hit){ (int)x, t, (int)w, b - t, a, item };
}
static uint64_t mix(uint64_t h, const char *s, size_t n) { for (size_t i = 0; i < n && s[i]; i++) h = (h ^ (uint8_t)s[i]) * 1099511628211ull; return (h ^ 0xFF) * 1099511628211ull; }
static void prepare_order(const ctx *x) {
  uint64_t h = 1469598103934665603ull ^ (uint64_t)(uint32_t)x->t;
  for (int i = 0; i < x->n; i++) {
    it a = &x->m->items[i];
    h = mix(mix(h, a->id, sizeof a->id), a->title, sizeof a->title);
    h = (h ^ (uint32_t)a->date) * 1099511628211ull;
  }
  if (keep && ord_n == x->n && ord_h == h) return;
  for (int i = 0; i < x->n; i++) ORD[i] = x->m->items[i].done;
  ord_n = x->n; ord_h = h;
}
/* sposta in fondo le fatte, senza cambiare l'ordine relativo */
static void done_last(const ctx *x, vec *v) {
  int n = 0, k = 0; it tmp[KD_MAX_ITEMS];
  for (int i = 0; i < v->n; i++) if (ORD[v->v[i] - x->m->items]) tmp[k++] = v->v[i]; else v->v[n++] = v->v[i];
  memcpy(v->v + n, tmp, (size_t)k * sizeof *tmp);
}
/* un evento foto/video del calendario gia' presente come lavoro su Todoist non va mostrato due volte */
static bool doppio(const ctx *x, it a) {
  if (a->job || kind(a) != K_JOB) return false;
  for (int i = 0; i < x->n; i++) {
    it b = &x->m->items[i];
    if (b->job && b->date == a->date && ((a->time[0] && !strncmp(a->time, b->time, sizeof a->time)) || !strncmp(a->title, b->title, sizeof a->title))) return true;
  }
  return false;
}
static bool shown_job(const ctx *x, it a) { return a->job || (cat_on(x, a) && !doppio(x, a)); }
static void title_of(kr_str *s, it a) {
  kr_clean(s, a->title, sizeof a->title);
  for (int i = 0; i < s->n; i++) if (s->s[i] != ' ') return;
  kr_clean(s, "(senza titolo)", 64);
}
static int text_it(it a, double x, double y, double w, double size, int wt, int max, int col) {
  kr_str s; title_of(&s, a);
  return text_k(&s, x, y, w, size, wt, max, col, KR_LEFT, a->done);
}
static void time_of(char *o, size_t n, it a) { snprintf(o, n, "%.*s", (int)sizeof a->time - 1, a->time); }

/* ---------------------------------------------------------------- blocchi */
static void list(const ctx *c, const vec *a, double x, double y, double w, double end, double z, bool with_date, double cx, double cw) {
  char b[40];
  int i = 0;
  for (; i < a->n; i++) {
    bool ultimo = i == a->n - 1;
    if (y + z * 1.5 > end - (ultimo ? 0 : z * .9)) break;
    if (a->v[i]->done) ring_done(x + z * .42, y + z * .5, z * .4); else ring(x + z * .42, y + z * .5, z * .4);
    /* due righe solo se la seconda (con le discendenti) resta dentro e lascia posto a "e altre N" */
    int righe = y + z * 2.28 <= (ultimo ? end + 8 : end - 32) ? 2 : 1;
    int n = text_it(a->v[i], x + z * 1.4, y + z * .86, w - z * 1.4 - (with_date ? dmax(150, z * 2.75) : 0), z, 600, righe, 0);
    int d = date(a->v[i]);
    if (with_date && d) {
      if (d <= c->t) snprintf(b, sizeof b, "oggi"); else d_dm(b, sizeof b, d);
      right(b, x + w, y + z * .86, z * .68, 500, 0x55);
    }
    double sotto = y + dmax(1, n) * z * 1.16 + z * .5;
    if (a->v[i]->id[0]) hit(cx, y - z * .25, sotto - z * .25, a->v[i]->done ? cw : 150, HIT_TASK, (int)(a->v[i] - c->m->items));
    if (a->v[i]->id[0] && !a->v[i]->done) hit(cx + 150, y - z * .25, sotto - z * .25, cw - 150, HIT_MODIFICA, (int)(a->v[i] - c->m->items));
    y = sotto;
  }
  if (i < a->n) {
    int k = 0; bool fatte;                /* conta quelle da fare; se restano solo fatte, lo dice */
    for (int j = i; j < a->n; j++) k += !a->v[j]->done;
    fatte = !k; if (fatte) k = a->n - i;
    if (k == 1) snprintf(b, sizeof b, "e un\xE2\x80\x99""altra%s", fatte ? " fatta" : ""); else snprintf(b, sizeof b, "e altre %d%s", k, fatte ? " fatte" : "");
    text(b, x, dmin(y + z * .75, end), w, 30, 500, 1, 0x55);
  }
  if (!a->n) text("Niente per oggi", x, y + z * .86, w, z * .8, 500, 1, 0x55);
}
static void mini(it a, double x, double y, double w, double z) {
  char h[16]; double hw = 0;
  kr_icon(icon_of(a), x, y - z * .86, z, 0);
  time_of(h, sizeof h, a);
  if (h[0]) {
    double s = fit(h, z * .86, z * .5, 500, w * .5);
    hw = width(h, s, 500) + 16;
    right(h, x + w, y, s, 500, 0x44);
  }
  text_it(a, x + z * 1.45, y, w - z * 1.45 - hw, z, 500, 1, 0);
}
static void job(const ctx *c, it a, double x, double y, double w, double z) {
  char ph[20], b[48], h[16]; int d = date(a);
  snprintf(ph, sizeof ph, "%.*s", (int)sizeof a->phase - 1, a->phase);
  if (!strcmp(ph, "Riprese") && d >= c->t) ph[0] = 0;
  double fw = 0;
  if (ph[0]) { fw = width(ph, z * .8, 500) + 24; right(ph, x + w, y, z * .8, 500, 0x55); }
  int ic = kind(a) == K_JOB && (a->cat == CAT_NONE || a->cat == CAT_FARE) ? 0 : icon_of(a);
  kr_icon(ic, x, y - z * .86, z, 0);
  double o = ic ? z * 1.4 : 0;
  d_dm(b, sizeof b, d);
  if (!ph[0]) {
    if (d == c->t) snprintf(b, sizeof b, "oggi");
    time_of(h, sizeof h, a);
    if (h[0]) { size_t l = strlen(b); snprintf(b + l, sizeof b - l, "  %s", h); }
  }
  right(b, x + w - fw, y, z * .8, 500, 0x55);
  text_it(a, x + o, y, w - o - fw - (width(b, z * .8, 500) + 24), z, 500, 1, 0);
}
static void more(int n, double x, double y, double size, int wt, int col) { char b[16]; snprintf(b, sizeof b, "+%d", n); right(b, x, y, size, wt, col); }

/* ---------------------------------------------------------------- viste */
static void meteo(const ctx *c, double x) {
  const kd_weather *w = &c->m->weather; char b[24], p[64], q[64];
  card(x, M, 480, 290, 0);
  snprintf(p, sizeof p, "%.*s", (int)sizeof w->place - 1, w->valid && w->place[0] ? w->place : c->c->place);
  if (!w->valid) {
    text(p, x + 40, M + 72, 400, 38, 600, 1, 255);
    text("Meteo non disponibile", x + 40, M + 160, 400, 42, 600, 2, 0xCC);
    return;
  }
#define CL(v) ((v) < -99 ? -99 : (v) > 99 ? 99 : (v))
#define SG(v) ((v) < 0 ? "\xE2\x88\x92" : ""), abs(CL(v))
  double r = 0, k;
  text(p, x + 40, M + 72, 400, 38, 600, 1, 255);
  snprintf(b, sizeof b, "max %s%d\xC2\xB0", SG(w->tmax)); right(b, x + 440, M + 150, 32, 500, 255); r = width(b, 32, 500);
  snprintf(b, sizeof b, "min %s%d\xC2\xB0", SG(w->tmin)); right(b, x + 440, M + 192, 32, 500, 0xCC); r = dmax(r, width(b, 32, 500));
  snprintf(b, sizeof b, "%s%d\xC2\xB0", SG(w->temp));
  k = 440 - r - 20 - 36;
  text(b, x + 36, M + 192, k + 1, fit(b, 118, 60, 700, k), 700, 1, 255);
  snprintf(q, sizeof q, "%.*s", (int)sizeof w->text - 1, w->text);
  text(q, x + 40, M + 248, 400, 32, 500, 1, 255);
}
/* nuvola sbarrata: la barra ha un bordo del colore dello sfondo */
static void barra(double x, double y, double s, double w, int col) {
  double k = w * .7071 / 2, a = s * .10, b = s * .90;
  kr_new(); kr_move(x + a - k, y + a + k); kr_line(x + a + k, y + a - k); kr_line(x + b + k, y + b - k); kr_line(x + b - k, y + b + k); kr_close(); kr_fill(col, false);
}
static void nuvola_no(double x, double y, double s, int col, int bg) { kr_icon(IC_NUVOLA, x, y, s, col); barra(x, y, s, s * .24, bg); barra(x, y, s, s * .09, col); }
static void cielo(int code, double x, double y, double s, int col, int bg) {
  if (code <= 1) kr_icon(IC_LUCE, x, y, s, col);
  else if (code == 2) { kr_icon(IC_LUCE, x + s * .34, y - s * .06, s * .66, col); kr_icon(IC_NUVOLA, x - s * .13, y + s * .06, s * 1.06, bg); kr_icon(IC_NUVOLA, x - s * .06, y + s * .13, s * .92, col); }
  else kr_icon(code == 3 ? IC_NUVOLA : code < 50 ? IC_NEBBIA : code >= 95 ? IC_TEMPORALE : (code >= 71 && code <= 77) || code == 85 || code == 86 ? IC_NEVE : IC_PIOGGIA, x, y, s, col);
}
/* ic -1 e -2: frecce indietro e avanti */
static void bottone(double x, double y, int ic, bool nero, kd_action a) { sq(x, y, 92, 92, 30, nero ? 0 : BG); if (ic < 0) freccia(x + 46, y + 46, 17, ic == -1 ? -1 : 1, 8, 0); else kr_icon(ic, x + 18, y + 18, 56, nero ? 255 : 0); hit(x - 8, 36, 172, 108, a, -1); }
static void giorno(ctx *c) {
  char b[32], g[16]; const kd_config *k = c->c; int t = c->t;
  double W = k->show_meteo ? 480 : R;
  card(M, M, W, 290, BG);
  text(cap(b, sizeof b, GG[wday(t)]), M + 40, M + 76, W - 80, 46, 700, 1, 0);
  snprintf(g, sizeof g, "%d", t % 100);
  text(g, M + 34, M + 246, 400, 196, 800, 1, 0);
  const char *ms = MM[t / 100 % 100 - 1];
  double av = W - 40 - 34 - width(g, 196, 800) - 4;
  const char *stato = c->m->standby ? "Standby" : c->m->scura ? "Offline" : NULL;
  if (!stato && c->m->ora[0]) { snprintf(b, sizeof b, "%.*s", (int)sizeof c->m->ora - 1, c->m->ora); right(b, M + W - 40, M + 76, 46, 600, 0); }
  if (stato) { double sw = width(stato, 28, 600) + 40; sq(M + W - 32 - sw, M + 34, sw, 52, 26, 0); text(stato, M + W - 12 - sw, M + 70, sw, 28, 600, 1, 255); }
  right(ms, M + W - 40, M + 246, fit(ms, 38, 26, 500, av), 500, 0x44);
  hit(M, M, M + 290, W, HIT_VIEW_MESE, -1);
  if (k->show_meteo) { meteo(c, M + 504); hit(M + 504, M, M + 290, 480, HIT_VIEW_METEO, -1); }

  vec *oggi = &c->a, *poi = &c->b, *T = &c->d, *les = &c->e;
  oggi->n = poi->n = T->n = les->n = 0;
  for (int i = 0; i < c->n; i++) {
    it a = &c->m->items[i]; int d = date(a); tipo q = kind(a);
    if (!d) continue;
    if (q == K_FARE) { push(d <= t ? T : poi, a); continue; }
    if (d < t) continue;
    if (q == K_SCUOLA) { if (k->show_scuola) push(d == t ? les : poi, a); }
    else if (q == K_JOB ? k->show_lavori && shown_job(c, a) : cat_on(c, a)) push(d == t ? oggi : poi, a);
  }
  sortv(oggi); sortv(poi); sortv(T); done_last(c, T); sortv(les);
  /* in basso Scuola di oggi (se c'e') accanto a Poi; sopra i Lavori di oggi; il resto a Da fare */
  double end = LIMIT; const double H = 300;
  if (k->show_poi || les->n) {
    double y = end - H; bool two = k->show_poi && les->n; double w = two ? 480 : R;
    if (les->n) {
      card(M, y, w, H, BG);
      text("Scuola", M + 36, y + 58, w - 72 - 80, 36, 700, 1, 0);
      if (c->m->studio) { freccia(M + w - 46, y + 46, 12, 1, 6, 0x55); hit(M, y, y + H, w, HIT_STUDIO, -1); }
      if (les->n > 4) more(les->n - 4, M + w - (c->m->studio ? 76 : 36), y + 58, 34, 600, 0x55);
      for (int i = 0; i < les->n && i < 4; i++) mini(les->v[i], M + 36, y + 112 + i * 54, w - 72, 31);
    }
    if (k->show_poi) {
      double x = two ? M + 504 : M, dw = two ? 92 : 140, z = two ? 28 : 32; int last = 0;
      card(x, y, w, H, BG);
      text("Poi", x + 36, y + 58, w - 72, 36, 700, 1, 0);
      freccia(x + w - 46, y + 46, 12, 1, 6, 0x55);
      hit(x, y, y + H, w, HIT_VIEW_POI, -1);
      for (int i = 0; i < poi->n && i < 4; i++) {
        double q = y + 112 + i * 54; int d = date(poi->v[i]);
        if (d != last) { d_wd(b, sizeof b, d); text(b, x + 36, q, dw + 8, fit(b, z * .88, 16, 500, dw), 500, 1, 0x55); last = d; }
        mini(poi->v[i], x + 36 + dw + 10, q, w - 82 - dw, z);
      }
      if (!poi->n) text("Niente in arrivo", x + 36, y + 112, w - 72, 30, 500, 1, 0x55);
    }
    end = y - 24;
  }
  if (oggi->n) {
    int n = oggi->n < 3 ? oggi->n : 3; double h = 88 + n * 56, y = end - h; bool tutti = true;
    for (int i = 0; i < oggi->n; i++) if (kind(oggi->v[i]) != K_JOB) tutti = false;
    card(M, y, R, h, BG);
    text(tutti ? "Lavori" : "In programma", M + 36, y + 58, 600, 36, 700, 1, 0);
    if (oggi->n > 3) more(oggi->n - 3, M + R - 36, y + 58, 34, 600, 0x55);
    for (int i = 0; i < n; i++) {
      it a = oggi->v[i]; double q = y + 114 + i * 56;
      mini(a, M + 36, q, R - 72, 36);
      if (a->job && a->id[0]) { hit(M, q - 40, q + 16, 150, HIT_TASK, (int)(a - c->m->items)); hit(M + 150, q - 40, q + 16, R - 150, HIT_LAVORO, (int)(a - c->m->items)); }
    }
    end = y - 24;
  }
  if (c->m->rie) {                         /* come una notifica: nera, si toglie toccandola */
    double y = end - 168; char r[120]; int f = c->m->rie_fatte, l = c->m->rie_lavori, p = c->m->rie_pomo; size_t z;
    sq(M, y, R, 168, 54, 0);
    text("Questa settimana", M + 40, y + 58, 700, 32, 600, 1, 0xBB);
    snprintf(r, sizeof r, "%d %s", f, f == 1 ? "cosa fatta" : "cose fatte");
    if (l > 0) { z = strlen(r); snprintf(r + z, sizeof r - z, "%s%d %s", p > 0 ? ", " : " e ", l, l == 1 ? "lavoro" : "lavori"); }
    if (p > 0) { z = strlen(r); snprintf(r + z, sizeof r - z, " e %d %s", p, p == 1 ? "pomodoro" : "pomodori"); }
    z = strlen(r); snprintf(r + z, sizeof r - z, "%s", f + l + p == 0 ? ". Riposo meritato." : f + l >= 10 ? ". Bravissimo!" : ". Bravo!");
    text(r, M + 40, y + 122, R - 80, fit(r, 44, 30, 700, R - 80), 700, 1, 255);
    hit(M, y, y + 168, R, HIT_RIEPILOGO, -1);
    end = y - 24;
  }
  double y = M + 314;
  card(M, y, R, end - y, BG);
  text("Da fare", M + 40, y + 66, 500, 42, 700, 1, 0);
  int da_fare = 0;
  for (int i = 0; i < T->n; i++) da_fare += !T->v[i]->done;
  bool ore = k->orario.n > 0;
  snprintf(g, sizeof g, "%d", da_fare); right(g, M + R - (ore ? 112 : 40), y + 66, 42, 700, 0x55);
  if (ore) { kr_icon(IC_ORARIO, M + R - 84, y + 29, 46, 0); hit(M + R - 104, y, y + 84, 104, HIT_VIEW_ORARIO, -1); }
  double f = (end - y - 130) / (T->n > 1 ? T->n : 1) / 1.66;
  list(c, T, M + 40, y + 100, R - 80, end - 30, dmax(36, dmin(46, f)) * c->z, false, M, R);
}
static void titolo(void) { hit(M, 36, 172, R, HIT_VIEW_GIORNO, -1); }
static void lista(ctx *c) {
  char b[48], q[16]; int t = c->t; vec *a = &c->a; a->n = 0;
  for (int i = 0; i < c->n; i++) { /* prima le voci con data */
    it x = &c->m->items[i]; int d = date(x); tipo k = kind(x);
    if (!d || k == K_SCUOLA) continue;
    if (k == K_FARE || (d >= t && (k == K_JOB ? shown_job(c, x) : cat_on(c, x)))) push(a, x);
  }
  sortv(a);
  for (int i = 0; i < c->n; i++) if (!date(&c->m->items[i]) && kind(&c->m->items[i]) != K_SCUOLA) push(a, &c->m->items[i]);
  done_last(c, a);
  titolo();
  text("Da fare", M + 8, 136, 640, 100, 800, 1, 0);
  d_dm(q, sizeof q, t); snprintf(b, sizeof b, "%.3s %s", GG[wday(t)], q);
  right(b, M + R - 8, 136, 40, 500, 0x55);
  card(M, 180, R, 1204, BG);
  list(c, a, M + 44, 226, R - 88, 1350, 54 * c->z, true, M, R);
}
/* tutto quello che arriva da domani, in un'unica lista a pagine; in fondo le voci senza data */
static void d_lunga(char *o, size_t n, int d, int t) {
  char g[16];
  if (serial(d) - serial(t) > 300) snprintf(o, n, "%s %d %s %d", cap(g, sizeof g, GG[wday(d)]), d % 100, MM[d / 100 % 100 - 1], d / 10000);
  else snprintf(o, n, "%s %d %s", cap(g, sizeof g, GG[wday(d)]), d % 100, MM[d / 100 % 100 - 1]);
}
static void poi_lista(ctx *c) {
  char b[64], h[16]; const int t = c->t, dom = next_day(t); vec *a = &c->a; a->n = 0;
  const double z = 38 * c->z, X = M + 44, W = R - 88, su = 214;
  for (int i = 0; i < c->n; i++) {
    it x = &c->m->items[i]; tipo k = kind(x);
    if (date(x) > t && (k == K_FARE || (k == K_SCUOLA ? c->c->show_scuola : k == K_JOB ? shown_job(c, x) : cat_on(c, x)))) push(a, x);
  }
  sortv(a);
  for (int i = 0; i < c->n; i++) if (!date(&c->m->items[i])) push(a, &c->m->items[i]);
  hit(M, 36, 172, 860, HIT_VIEW_GIORNO, -1);
  freccia(M + 26, 102, 26, -1, 11, 0);
  { double px = M + R - 46; sq(px - 46, 58, 92, 92, 30, BG); kr_rect(px - 22, 100, 44, 8, 0); kr_rect(px - 4, 82, 8, 44, 0); hit(px - 54, 36, 172, 108, HIT_SCRIVI, SCRIVI_NUOVA); }
  text("Poi", M + 66, 136, 500, 100, 800, 1, 0);
  card(M, 180, R, 1204, BG);
  pag_n = 1;
  if (!a->n) { pag_v = 0; text("Niente in arrivo", X, 254, W, 40, 500, 1, 0x55); return; }
  /* giro 0: ci sta tutto in una pagina? giro 1: quante pagine, con il posto per le frecce. giro 2: disegna */
  for (int giro = 0; giro < 3; giro++) {
    const double giu = pag_n > 1 || giro == 1 ? 1284 : 1362; double y = su; int p = 0, last = -1;
    if (giro == 2 && pag_v >= pag_n) pag_v = pag_n - 1;
    for (int i = 0; i < a->n; i++) {
      it v = a->v[i]; int d = date(v); bool fare = kind(v) == K_FARE && v->id[0], scu = kind(v) == K_SCUOLA && v->id[0], tocca = fare || (v->job && v->id[0]); kr_str s; lines L; double hw = 0, s2 = z * .86;
      time_of(h, sizeof h, v);
      if (h[0]) { s2 = fit(h, z * .86, z * .5, 500, W * .4); hw = width(h, s2, 500) + 20; }
      title_of(&s, v); wrap(&L, &s, W - z * 1.5 - hw, z, 500, 2, false);
      double riga = 62 * c->z + (L.n > 1 ? z * 1.16 : 0), testa = d != last ? 58 + (y > su ? 18 : 0) : 0;
      if (y > su && y + testa + riga > giu) { p++; y = su; last = -1; testa = 58; }
      if (d != last) {
        if (y > su) y += 18;
        if (giro == 2 && p == pag_v) {
          if (d) d_lunga(b, sizeof b, d, t);
          text(!d ? "Senza data" : d == dom ? "Domani" : b, X, y + 34, 640, 32, 700, 1, 0);
          if (d == dom) { b[0] = (char)(b[0] + 32); right(b, X + W, y + 34, 30, 500, 0x55); }
          kr_rect(X, y + 48, W, 2, 0xB5);
        }
        y += 58; last = d;
      }
      if (giro == 2 && p == pag_v) {
        double q = y + 44 * c->z;
        if (fare) { if (v->done) ring_done(X + z * .42, q - z * .36, z * .4); else ring(X + z * .42, q - z * .36, z * .4); }
        else kr_icon(icon_of(v), X, q - z * .86, z, 0);
        if (tocca) hit(M, y, y + riga, fare && v->done ? R : 150, HIT_TASK, (int)(v - c->m->items));
        if (tocca && !(fare && v->done)) hit(M + 150, y, y + riga, R - 150, fare ? HIT_MODIFICA : HIT_LAVORO, (int)(v - c->m->items));
        if (scu) hit(M, y, y + riga, R, HIT_MODIFICA, (int)(v - c->m->items));
        if (h[0]) right(h, X + W, q, s2, 500, 0x44);
        text_it(v, X + z * 1.5, q, W - z * 1.5 - hw, z, 500, 2, 0);
      }
      y += riga;
    }
    if (giro < 2) pag_n = p + 1;
    if (!giro && pag_n == 1) giro = 1;
  }
  if (pag_n > 1) {
    kr_str s; snprintf(b, sizeof b, "%d di %d", pag_v + 1, pag_n); kr_clean(&s, b, 32);
    kr_text(s.s, s.n, KD_W / 2.0, 1345, 32, 600, KR_CENTER, 0x55);
    if (pag_v) { sq(X, 1298, 150, 72, 30, 0); freccia(X + 75, 1334, 14, -1, 7, 255); hit(M, 1286, 1384, R / 2, HIT_PAG_SU, -1); }
    if (pag_v < pag_n - 1) { sq(X + W - 150, 1298, 150, 72, 30, 0); freccia(X + W - 75, 1334, 14, 1, 7, 255); hit(M + R / 2, 1286, 1384, R / 2, HIT_PAG_GIU, -1); }
  }
}
/* ---- meteo della settimana */
static void meteo_sett(ctx *c) {
  const kd_weather *w = &c->m->weather; char b[40]; const double X = M + 40, W = R - 80;
  hit(M, 36, 172, R, HIT_VIEW_GIORNO, -1);
  freccia(M + 26, 102, 26, -1, 11, 0);
  snprintf(b, sizeof b, "%.*s", (int)sizeof b - 1, w->valid && w->place[0] ? w->place : c->c->place);
  text(b, M + 66, 136, R - 70, fit(b, 100, 60, 800, R - 80), 800, 1, 0);
  bool sole = w->valid && w->alba[0] && w->tramonto[0];
  card(M, 180, R, sole ? 372 : 300, 0);
  if (!w->valid) { text(c->m->busy ? "Sto scaricando il meteo" : "Meteo non disponibile", X, 344, W, 44, 600, 1, 255); return; }
  cielo(w->code, X + 4, 244, 168, 255, 0);
  snprintf(b, sizeof b, "%s%d\xC2\xB0", SG(w->temp)); text(b, X + 226, 372, 360, 170, 700, 1, 255);
  snprintf(b, sizeof b, "max %s%d\xC2\xB0", SG(w->tmax)); right(b, X + W, 294, 38, 500, 255);
  snprintf(b, sizeof b, "min %s%d\xC2\xB0", SG(w->tmin)); right(b, X + W, 344, 38, 500, 0xCC);
  if (w->rain >= 0) { snprintf(b, sizeof b, "pioggia %d%%", w->rain); right(b, X + W, 436, 34, 500, 255); }
  snprintf(b, sizeof b, "%.*s", (int)sizeof b - 1, w->text); text(b, X + 226, 436, 400, 38, 600, 1, 255);
  if (sole) {
    kr_rect(X, 468, W, 2, 0x55);
    snprintf(b, sizeof b, "alba %.*s", (int)sizeof w->alba - 1, w->alba); text(b, X, 524, 400, 38, 600, 1, 255);
    snprintf(b, sizeof b, "tramonto %.*s", (int)sizeof w->tramonto - 1, w->tramonto); right(b, X + W, 524, 38, 600, 255);
  }
  const double S0 = sole ? 576 : 504;
  card(M, S0, R, LIMIT - S0, BG);
  int n = w->n_days < 0 ? 0 : w->n_days > 7 ? 7 : w->n_days, lo = 99, hi = -99;
  if (!n) { text(c->m->busy ? "Sto scaricando la settimana" : "Settimana non ancora scaricata", X, S0 + 86, W, 40, 500, 1, 0x55); return; }
  for (int i = 0; i < n; i++) { if (CL(w->days[i].tmin) < lo) lo = CL(w->days[i].tmin); if (CL(w->days[i].tmax) > hi) hi = CL(w->days[i].tmax); }
  double H = (LIMIT - S0 - 40) / 7, u = hi > lo ? 268.0 / (hi - lo) : 0;
  for (int i = 0; i < n; i++) {
    const kd_day *d = &w->days[i]; double y = S0 + 20 + i * H, q = y + H / 2 + 14, x0 = X + 508, a, e;
    if (!okdate(d->date)) continue;
    if (d->date == c->t) snprintf(b, sizeof b, "Oggi"); else { char g[16]; d_wd(b, sizeof b, d->date); cap(g, sizeof g, b); strcpy(b, g); }
    text(b, X, q, 170, 40, d->date == c->t ? 700 : 500, 1, 0);
    cielo(d->code, X + 184, y + H / 2 - 32, 64, 0, BG);
    if (d->rain >= 0) { snprintf(b, sizeof b, "%d%%", d->rain); right(b, X + 366, q, 34, 500, 0x55); }
    snprintf(b, sizeof b, "%s%d\xC2\xB0", SG(d->tmin)); right(b, X + 480, q, 40, 500, 0x55);
    snprintf(b, sizeof b, "%s%d\xC2\xB0", SG(d->tmax)); right(b, X + W, q, 40, 700, 0);
    a = x0 + (CL(d->tmin) - lo) * u; e = x0 + (CL(d->tmax) - lo) * u + 22;
    sq(x0, y + H / 2 - 7, 290, 14, 7, 0xAA); if (e - a >= 14) sq(a, y + H / 2 - 7, e - a, 14, 7, 0);
    if (i < n - 1) kr_rect(X, y + H - 1, W, 2, 0xBB);
  }
}
/* ---- orario della settimana: ore uguali di fila unite */
static void orario(ctx *c) {
  const kd_orario *o = &c->c->orario; int n = o->n < 0 ? 0 : o->n > KD_ORE ? KD_ORE : o->n;
  const double X0 = M + 92, S = 8, CW = (R - 92 + S) / 6, Y0 = 232; char b[32];
  hit(M, 36, 172, R, HIT_VIEW_GIORNO, -1);
  freccia(M + 26, 102, 26, -1, 11, 0);
  text("Orario", M + 66, 136, 600, 100, 800, 1, 0);
  if (!n) { card(M, 180, R, 1204, BG); text("Orario non ancora caricato", M + 44, 254, 880, 40, 500, 1, 0x55); return; }
  const double CH = (LIMIT - Y0 + S) / n;
  for (int g = 0; g < 6; g++) { kr_str s; snprintf(b, sizeof b, "%.3s", GG[g]); kr_clean(&s, b, 8); kr_text(s.s, s.n, X0 + g * CW + (CW - S) / 2, 212, 32, 700, KR_CENTER, 0); }
  for (int i = 0; i < n; i++) { snprintf(b, sizeof b, "%.*s", (int)sizeof o->ora[i] - 1, o->ora[i]); text(b, M, Y0 + i * CH + 34, 88, fit(b, 32, 20, 700, 82), 700, 1, 0); }
  for (int g = 0; g < 6; g++) for (int i = 0; i < n;) {
    int k = i + 1; const char *m = o->m[g][i];
    if (!m[0]) { i++; continue; }
    while (k < n && !strncmp(o->m[g][k], m, sizeof o->m[g][k])) k++;
    double x = X0 + g * CW, y = Y0 + i * CH, w = CW - S, h = (k - i) * CH - S, z = 28; const int col = 0; kr_str s; lines L; char t[32]; bool ok = false;
    sq(x, y, w, h, 22, BG);
    snprintf(t, sizeof t, "%.*s", (int)sizeof o->m[g][i] - 1, m);
    char *tr = strchr(t, '-'); const char *due = NULL;         /* "Comuni-cazione": il trattino dice dove spezzare, se serve */
    if (tr) { char u[32]; size_t p = (size_t)(tr - t); memcpy(u, t, p); strcpy(u + p, tr + 1); if (width(u, 26, 500) <= w - 14) { strcpy(t, u); z = fit(t, 28, 26, 500, w - 14); } else { *tr = 0; due = tr + 1; } }
    if (due) {
      char u[36]; snprintf(u, sizeof u, "%s-", t); z = dmin(fit(u, 28, 20, 500, w - 14), fit(due, 28, 20, 500, w - 14));
      double q = y + h / 2 - z * 1.16 / 2 + z * .35;
      kr_clean(&s, u, 32); kr_text(s.s, s.n, x + w / 2, q, z, 500, KR_CENTER, col); kr_clean(&s, due, 32); kr_text(s.s, s.n, x + w / 2, q + z * 1.16, z, 500, KR_CENTER, col);
      ok = true;
    }
    if (!ok) {
      kr_clean(&s, t, 32); while (z > 22) { wrap(&L, &s, w - 14, z, 500, 3, false); bool sta = true; for (int j = 0; j < L.n; j++) for (int p = 0; p < L.l[j].n; p++) if (L.l[j].s[p] == 0x2026) sta = false; if (sta) break; z -= 1; }
      wrap(&L, &s, w - 14, z, 500, 3, false);
      for (int j = 0; j < L.n; j++) kr_text(L.l[j].s, L.l[j].n, x + w / 2, y + h / 2 - (L.n - 1) * z * 1.16 / 2 + z * .35 + j * z * 1.16, z, 500, KR_CENTER, col);
    }
    i = k;
  }
}
/* ---- luce: una colonna da riempire col dito, 10 livelli */
#define LUCE_X 356
#define LUCE_Y 210
#define LUCE_W 360
#define LUCE_H 960
static void luce(ctx *c) {
  int l = c->m->light < 0 ? 0 : c->m->light > 10 ? 10 : c->m->light, taglio = LUCE_Y + (10 - l) * LUCE_H / 10; char b[24]; kr_str s;
  hit(M, 36, 172, R, HIT_VIEW_POI, -1);
  freccia(M + 26, 102, 26, -1, 11, 0);
  text("Luce", M + 66, 136, 500, 100, 800, 1, 0);
  if (c->m->version[0]) { snprintf(b, sizeof b, "versione %.*s", (int)sizeof c->m->version - 1, c->m->version); right(b, M + R - 8, 132, 30, 500, 0x55); }
  sq(LUCE_X, LUCE_Y, LUCE_W, LUCE_H, 110, 0);
  for (int y = LUCE_Y; y < taglio; y++) for (int x = LUCE_X; x < LUCE_X + LUCE_W; x++) { uint8_t *p = c->px + (size_t)y * KD_W + x; *p = (uint8_t)(255 - (255 - *p) * (255 - BG) / 255); }
  kr_icon(IC_LUCE, KD_W / 2.0 - 48, LUCE_Y + LUCE_H - 150, 96, l >= 2 ? 255 : 0);
  for (int i = 1; i <= 10; i++) hit(LUCE_X - 60, LUCE_Y + (10 - i) * LUCE_H / 10, LUCE_Y + (11 - i) * LUCE_H / 10, LUCE_W + 120, HIT_LUCE, i);
  if (l) snprintf(b, sizeof b, "%d%%", l * 10); else snprintf(b, sizeof b, "Spenta");
  kr_clean(&s, b, 16); kr_text(s.s, s.n, KD_W / 2.0, 1246, 56, 700, KR_CENTER, 0);
  if (l) { sq(KD_W / 2.0 - 130, 1282, 260, 88, 40, BG); kr_clean(&s, "Spegni", 16); kr_text(s.s, s.n, KD_W / 2.0, 1339, 38, 600, KR_CENTER, 0); hit(KD_W / 2 - 150, 1272, 1384, 300, HIT_LUCE, 0); }
}
/* ---- spento: resta sullo schermo senza consumare */
static void spento(ctx *c) {
  char b[24]; kr_str s; int t = c->t;
  memset(c->px, 0, (size_t)KD_W * KD_H);
  if (!okdate(t)) return;
  bool f = c->m->frase[0] != 0; double k = f ? .78 : 1, y0 = f ? 60 : 0;
  kr_clean(&s, cap(b, sizeof b, GG[wday(t)]), 24); kr_text(s.s, s.n, KD_W / 2.0, y0 + 400 * k, 120 * k, 700, KR_CENTER, 255);
  snprintf(b, sizeof b, "%d", t % 100); kr_clean(&s, b, 8); kr_text(s.s, s.n, KD_W / 2.0, y0 + 920 * k, 640 * k, 800, KR_CENTER, 255);
  kr_clean(&s, MM[t / 100 % 100 - 1], 24); kr_text(s.s, s.n, KD_W / 2.0, y0 + 1090 * k, 120 * k, 500, KR_CENTER, 255);
  if (f) {
    lines L; double z = 50;
    kr_clean(&s, c->m->frase, sizeof c->m->frase); wrap(&L, &s, 800, z, 500, 4, false);
    for (int i = 0; i < L.n; i++) kr_text(L.l[i].s, L.l[i].n, KD_W / 2.0, 1160 + (3 - L.n) * 18 + i * z * 1.28, z, 500, KR_CENTER, 0xCC);
  }
}
/* ---- pomodoro: studio bianco su nero, pausa nero su bianco, cosi' il cambio si vede da lontano. Ogni minuto cambiano
   solo il numero e una tacca; a schermo intero ogni 5 minuti */
static void centro(const char *u, double y, double z, int wt, int col) { kr_str s; kr_clean(&s, u, 64); kr_text(s.s, s.n, KD_W / 2.0, y, z, wt, KR_CENTER, col); }
static void pomodoro(ctx *c) {
  const kd_model *m = c->m; int t = c->t, fase = m->pomo_fase; bool pausa = fase == 2; char b[48], g[16];
  int fg = pausa ? 0 : 255, bg = 255 - fg, mezzo = pausa ? 0x77 : 0x99, tot = m->pomo_tot < 1 ? 25 : m->pomo_tot > 60 ? 60 : m->pomo_tot, n = m->pomo_min < 0 ? 0 : m->pomo_min > 99 ? 99 : m->pomo_min;
  memset(c->px, bg, (size_t)KD_W * KD_H);
  if (okdate(t)) { snprintf(b, sizeof b, "%s %d %s", cap(g, sizeof g, GG[wday(t)]), t % 100, MM[t / 100 % 100 - 1]); centro(b, 130, 44, 600, mezzo); }
  centro(m->pomo_fermo ? "In sospeso" : pausa ? "Pausa" : fase ? "Studio" : "Pomodoro", 340, 84, 700, fg);
  snprintf(b, sizeof b, "%d", n); centro(b, 760, 500, 800, m->pomo_fermo ? mezzo : fg);
  centro(n == 1 ? "minuto" : "minuti", 860, 48, 500, mezzo);
  /* una tacca al minuto: piene quelle che mancano */
  double pw = tot <= 10 ? 60 : 800.0 / tot, w = pw * .62, x0 = KD_W / 2.0 - (pw * tot - (pw - w)) / 2;
  for (int i = 0; i < tot; i++) { if (i < n) sq(x0 + i * pw, 940, w, 56, w / 3, fg); else sq(x0 + i * pw, 962, w, 12, 5, mezzo); }
  if (m->pomo_fatti > 0) {
    int k = m->pomo_fatti > 8 ? 8 : m->pomo_fatti; double q = KD_W / 2.0 - (k * 60 - 16) / 2.0;
    for (int i = 0; i < k; i++) kr_icon(IC_POMODORO, q + i * 60, 1060, 44, fg);
    if (m->pomo_fatti > 8) { snprintf(b, sizeof b, "+%d", m->pomo_fatti - 8); kr_str s; kr_clean(&s, b, 8); kr_text(s.s, s.n, q + k * 60 + 4, 1096, 36, 600, KR_LEFT, fg); }
  }
  /* tasti: pieno quello principale, col solo bordo l'altro */
  const char *via = !fase ? "Inizia" : m->pomo_fermo ? "Riprendi" : "Ferma"; double y = 1230, h = 120;
  sq(KD_W / 2.0 - 340, y, 330, h, 44, fg); { kr_str s; kr_clean(&s, via, 16); kr_text(s.s, s.n, KD_W / 2.0 - 175, y + 75, 44, 700, KR_CENTER, bg); }
  sq(KD_W / 2.0 + 10, y, 330, h, 44, fg); sq(KD_W / 2.0 + 15, y + 5, 320, h - 10, 40, bg); { kr_str s; kr_clean(&s, "Esci", 16); kr_text(s.s, s.n, KD_W / 2.0 + 175, y + 75, 44, 600, KR_CENTER, fg); }
  hit(KD_W / 2 - 360, y - 20, y + h + 20, 360, HIT_POMO_VIA, -1); hit(KD_W / 2, y - 20, y + h + 20, 360, HIT_POMO_FINE, -1);
}
/* ---- scheda di un lavoro */
static double riga_l(const char *nome, const char *v, double y, int max, bool linea) {
  if (!v[0]) return y;
  if (linea) kr_rect(M + 44, y, R - 88, 2, 0xB5);
  text(nome, M + 44, y + 52, 400, 32, 500, 1, 0x55);
  int n = text(v, M + 44, y + 108, R - 88, 46, 600, max, 0);
  return y + 108 + (n - 1) * 46 * 1.16 + 40;
}
/* come riga_l, ma se si puo' scrivere ha la freccia e resta anche vuota */
static double campo(const char *nome, const char *v, double y, int max, bool linea, bool mod) {
  if (!mod) return riga_l(nome, v, y, max, linea);
  if (linea) kr_rect(M + 44, y, R - 88, 2, 0xB5);
  text(nome, M + 44, y + 52, 400, 32, 500, 1, 0x55);
  int n = v[0] ? text(v, M + 44, y + 108, R - 150, 46, 600, max, 0) : text("Aggiungi", M + 44, y + 108, R - 150, 46, 500, 1, 0x77);
  double f = y + 108 + (n - 1) * 46 * 1.16 + 40;
  freccia(M + R - 54, (y + f) / 2, 13, 1, 6, 0x77);
  return f;
}
/* ---- tastiera */
#define TY 690.0
#define TP 138.0
#define TH 124.0
static void tasto(double x, int r, double w, int cod, const char *u, double z, int wt, bool nero) {
  double y = TY + r * TP;
  sq(x, y, w, TH, 26, nero ? 0 : BG);
  hit(x - 5, y - 7, y + TH + 7, w + 10, HIT_TASTO, cod);
  if (u) { kr_str s; kr_clean(&s, u, 32); kr_text(s.s, s.n, x + w / 2, y + TH / 2 + z * .35, z, wt, KR_CENTER, nero ? 255 : 0); }
}
static void riga_t(const char *u, int r, double x, double w, bool su) {
  for (; *u; x += w + 10) {
    char b[5] = ""; int c = (unsigned char)*u, k = c < 0x80 ? 1 : c < 0xE0 ? 2 : 3;
    if (k == 2) c = (c & 31) << 6 | (u[1] & 63); else if (k == 3) c = (c & 15) << 12 | (u[1] & 63) << 6 | (u[2] & 63);
    if (su && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xF9))) { c -= 32; if (k == 1) b[0] = (char)c; else { b[0] = (char)(0xC0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); } }
    else memcpy(b, u, (size_t)k);
    tasto(x, r, w, c, b, 50, 500, false); u += k;
  }
}
static void scrivi(ctx *c) {
  const kd_scrivi *s = &c->m->scrivi; const bool nuova = s->modo == SCRIVI_NUOVA || s->modo == SCRIVI_MODIFICA; char b[48];
  static const char *const T[] = { "", "Nuova", "Dove", "Compenso", "Note", "Modifica", "Password", "Appunto" };
  hit(M, 36, 172, R, HIT_ANNULLA, -1);
  freccia(M + 26, 102, 26, -1, 11, 0);
  text(T[s->modo > 0 && s->modo < 8 ? s->modo : 0], M + 66, 136, 700, 100, 800, 1, 0);
  /* testo: si vedono sempre le ultime righe, dove si sta scrivendo */
  const double wifi = s->modo == SCRIVI_WIFI, ch = nuova ? 170 : wifi ? 350 : 478, W = R - 96, z = 50; const int righe = nuova ? 2 : 7;
  card(M, 180, R, ch, BG);
  kr_str q; kr_clean(&q, s->testo, sizeof s->testo);
  size_t tl = strlen(s->testo);
  if (tl && s->testo[tl - 1] == ' ' && q.n < KR_MAXCP && (!q.n || q.s[q.n - 1] != ' ')) q.s[q.n++] = ' ';
  int in[KR_MAXCP + 1], n = 0, i = 0; in[n++] = 0;
  for (int sp = -1; i < q.n; i++) {
    if (q.s[i] == ' ') sp = i;
    else if (kr_width(q.s + in[n - 1], i + 1 - in[n - 1], z, 500) > W) { in[n] = sp >= in[n - 1] ? sp + 1 : i; if (in[n] <= in[n - 1]) in[n] = in[n - 1] + 1; n++; }
  }
  in[n] = q.n;
  int da = n > righe ? n - righe : 0; double y = nuova ? 246 : 262, cx = M + 48;
  for (int r = da; r < n; r++, y += 62) {
    int l = in[r + 1] - in[r];
    kr_text(q.s + in[r], l, M + 48, y, z, 500, KR_LEFT, 0);
    if (r == n - 1) cx = M + 48 + dmin(W + 8, kr_width(q.s + in[r], l, z, 500));
  }
  y -= 62;
  if (!q.n) text(nuova ? "Per esempio: Festa alle 23" : s->modo == SCRIVI_DOVE ? "Luogo o indirizzo" : s->modo == SCRIVI_PAGA ? "Per esempio 150 \xE2\x82\xAC" : s->modo == SCRIVI_WIFI ? "Password della rete" : "Scrivi una nota", M + 66, nuova ? 246 : 262, 860, z, 500, 1, 0x88);
  kr_rect(cx + 4, y - 44, 5, 58, 0);
  if (nuova) for (int g = 0; g < 5; g++) {
    static const struct { int cat; const char *n; } K[5] = { { CAT_FARE, "Da fare" }, { CAT_FOTO, "Foto" }, { CAT_VIDEO, "Video" }, { CAT_LAVORO, "Lavoro" }, { CAT_SCUOLA, "Scuola" } };
    const double w = (R - 40) / 5, x = M + g * (w + 10), tw = width(K[g].n, 32, 600), ix = x + (w - tw - 46) / 2; const bool su = (int)s->cat == K[g].cat;
    sq(x, 362, w, 98, 34, su ? 0 : BG);
    if (g) kr_icon(K[g].cat, ix, 394, 34, su ? 255 : 0); else { kr_circle(ix + 17, 411, 15, su ? 255 : 0); kr_circle(ix + 17, 411, 10, su ? 0 : BG); }
    text(K[g].n, ix + 46, 422, w, 32, 600, 1, su ? 255 : 0);
    hit(x - 5, 357, 465, w + 10, HIT_CAT, K[g].cat);
  }
  if (nuova && s->fisso) text("Si ripete: il giorno si cambia da Todoist", M + 48, 552, W, 36, 500, 1, 0x55);
  else if (nuova) for (int g = 0, d = c->t; g < 8; g++, d = next_day(d)) {
    double w = (R - 30) / 4, x = M + g % 4 * (w + 10), k = 474 + g / 4 * 108; bool su = g == s->giorno; kr_str e;
    if (g == 0) strcpy(b, "Oggi"); else if (g == 1) strcpy(b, "Domani"); else if (g == SENZA_DATA) strcpy(b, "Senza data"); else if (g == ALTRO_GIORNO && okdate(s->data)) d_dm(b, sizeof b, s->data); else d_wd(b, sizeof b, d);
    sq(x, k, w, 98, 34, su ? 0 : BG); kr_clean(&e, b, 24); kr_text(e.s, e.n, x + w / 2, k + 62, 36, su ? 700 : 500, KR_CENTER, su ? 255 : 0);
    hit(x - 5, k - 5, k + 101, w + 10, HIT_GIORNO_NUOVA, g);
  }
  const double w = (R - 90) / 10, p = w + 10; const bool su = s->maiusc;
  riga_t("1234567890", 0, M, w, false);
  if (s->modo == SCRIVI_WIFI) { char t[80]; snprintf(t, sizeof t, "%.32s", c->m->rete); text(t, M + 48, 500, W, 34, 500, 1, 0x55); }
  if (s->simboli && s->modo == SCRIVI_WIFI) { riga_t("<>[]{}|~`^", -1, M, w, false); riga_t("$/-'\\_=+*%", 1, M, w, false); riga_t("():;!?\"@&", 2, M + p / 2, w, false); riga_t("#", 3, M + p * 4.5, w, false); }
  else if (s->simboli) { riga_t("\xC3\xA0\xC3\xA8\xC3\xA9\xC3\xAC\xC3\xB2\xC3\xB9\xE2\x82\xAC/-'", 1, M, w, su); riga_t("():;!?\"@&", 2, M + p / 2, w, false); riga_t("+#%*=_\xC2\xB0", 3, M + p * 1.5, w, false); }
  else { riga_t("qwertyuiop", 1, M, w, su); riga_t("asdfghjkl", 2, M + p / 2, w, su); riga_t("zxcvbnm", 3, M + p * 1.5, w, su); }
  { const double t = w * 1.5 + 5, a = M + t / 2, o = TY + 3 * TP + TH / 2; const int g = su ? 255 : 0;                /* maiuscola */
    tasto(M, 3, t, TASTO_MAIUSC, NULL, 0, 0, su);
    kr_new(); kr_move(a, o - 28); kr_line(a + 30, o + 4); kr_line(a + 13, o + 4); kr_line(a + 13, o + 28); kr_line(a - 13, o + 28); kr_line(a - 13, o + 4); kr_line(a - 30, o + 4); kr_close(); kr_fill(g, false);
    const double x = M + R - t, f = x + t / 2; tasto(x, 3, t, TASTO_CANC, NULL, 0, 0, false);                         /* cancella */
    kr_new(); kr_move(f - 38, o); kr_line(f - 14, o - 26); kr_line(f + 34, o - 26); kr_line(f + 34, o + 26); kr_line(f - 14, o + 26); kr_close(); kr_fill(0, false);
    for (int v = -1; v < 2; v += 2) { kr_new(); kr_move(f - 3, o - v * 14); kr_line(f + 3, o - v * 14); kr_line(f + 25, o + v * 14); kr_line(f + 19, o + v * 14); kr_close(); kr_fill(255, false); }
  }
  const double t = p * 1.5 - 10, sv = p * 2.5 - 10;
  tasto(M, 4, t, TASTO_SIMBOLI, s->simboli ? "abc" : "\xC3\xA0\xC3\xA8?!", 38, 600, false);
  tasto(M + p * 1.5, 4, w, ',', ",", 50, 600, false); tasto(M + p * 2.5, 4, p * 4 - 10, ' ', "spazio", 34, 500, false); tasto(M + p * 6.5, 4, w, '.', ".", 50, 600, false);
  const bool si = s->modo == SCRIVI_WIFI ? q.n >= 8 : !nuova || q.n > 0; const double k = TY + 4 * TP; kr_str e;
  sq(M + p * 7.5, k, sv, TH, 26, si ? 0 : BG); kr_clean(&e, s->modo == SCRIVI_WIFI ? "Collega" : "Salva", 8); kr_text(e.s, e.n, M + p * 7.5 + sv / 2, k + 77, 42, 700, KR_CENTER, si ? 255 : 0x88);
  if (si) hit(M + p * 7.5 - 5, k - 7, k + TH + 7, sv + 10, HIT_SALVA, -1);
}
static void lavoro(ctx *c) {
  int i = c->m->aperto; char b[64], h[16];
  hit(M, 36, 172, R, HIT_VIEW_POI, -1);
  freccia(M + 26, 102, 26, -1, 11, 0);
  if (i < 0 || i >= c->n || !date(&c->m->items[i])) { text("Lavoro", M + 66, 136, 700, 100, 800, 1, 0); card(M, 180, R, 1204, BG); text("Questo lavoro non c\xE2\x80\x99\xC3\xA8 pi\xC3\xB9", M + 44, 254, 880, 40, 500, 1, 0x55); return; }
  it a = &c->m->items[i]; int d = date(a); kr_str s; title_of(&s, a);
  double z = 100; while (z > 56 && kr_width(s.s, s.n, z, 800) > R - 80) z -= 2;
  text_k(&s, M + 66, 136, R - 70, z, 800, 1, 0, KR_LEFT, false);
  card(M, 180, R, 250, 0);
  int ic = kind(a) == K_JOB && (a->cat == CAT_NONE || a->cat == CAT_FARE) ? CAT_LAVORO : icon_of(a);
  if (d == c->t) snprintf(b, sizeof b, "Oggi"); else if (d == next_day(c->t)) snprintf(b, sizeof b, "Domani"); else d_lunga(b, sizeof b, d, c->t);
  text(b, M + 44, 270, 740, fit(b, 60, 40, 700, 740), 700, 1, 255);
  time_of(h, sizeof h, a);
  if (h[0]) snprintf(b, sizeof b, "ore %s", h); else snprintf(b, sizeof b, "orario da definire");
  text(b, M + 44, 366, 740, 60, h[0] ? 700 : 500, 1, h[0] ? 255 : 0xAA);
  kr_icon(ic, M + R - (a->id[0] ? 210 : 164), 240, 120, 255);
  if (a->id[0]) { freccia(M + R - 54, 305, 13, 1, 6, 0xAA); hit(M, 176, 434, R, HIT_MODIFICA, i); }
  card(M, 454, R, 750, BG);
  bool mod = a->id[0] != 0;                              /* si possono scrivere solo quelli di Todoist */
  double y0 = 464, y = campo("Dove", a->dove, y0, 2, false, mod); bool v = a->dove[0] || mod;
  if (mod) hit(M, y0 - 10, y, R, HIT_SCRIVI, SCRIVI_DOVE);
  y0 = y; y = campo("Compenso", a->paga, y, 1, v, mod); v = v || a->paga[0];
  if (mod) { hit(M, y0, y, R, HIT_SCRIVI, SCRIVI_PAGA); bool corta = strlen(a->note) < sizeof a->note - 5;      /* troppo lunga per lo schermo: riscriverla da qui ne perderebbe un pezzo */
    if (corta) hit(M, y, 1204, R, HIT_SCRIVI, SCRIVI_NOTE);
    if (!a->note[0]) campo("Note", "", y, 1, true, true); else if (corta) freccia(M + R - 54, y + 74, 13, 1, 6, 0x77); }
  if (a->note[0]) { int m = (int)((1190 - y - 60) / 46); if (m > 8) m = 8; if (v) kr_rect(M + 44, y, R - 88, 2, 0xB5); text("Note", M + 44, y + 52, 400, 32, 500, 1, 0x55); text(a->note, M + 44, y + 100, R - 88 - (mod ? 50 : 0), 38, 500, m, 0); v = true; }
  if (!v) text("Nessun dettaglio: scrivi luogo e compenso nella descrizione", M + 44, 530, R - 88, 38, 500, 2, 0x55);
  if (a->id[0]) {
    sq(M, 1232, R, 132, 54, a->done ? BG : 0); kr_clean(&s, a->done ? "Fatto. Tocca per annullare" : "Segna come fatto", 48);
    kr_text(s.s, s.n, KD_W / 2.0, 1314, 46, 700, KR_CENTER, a->done ? 0 : 255); hit(M, 1220, 1376, R, HIT_TASK, i);
  }
}
/* ---- studio: impaginazione di un testo Markdown semplice */
#define PAR_MAX 7000
typedef struct { float x, y, w; int off; int16_t pag, len; uint8_t z, wt; } parola_t;     /* z: 0 testo, 1-3 titoli */
static parola_t PA[PAR_MAX]; static int npa, npag, pagv, pag_da;
static struct { float x, y; int16_t pag; uint8_t liv; char num[6]; } PU[900]; static int npu;
static const double MIS[3] = { 38, 44, 52 };
#define LX 66.0
#define LW 940.0
#define LY0 196.0
#define LY1 1290.0
int kd_leggi_pagina(int *tot) { if (tot) *tot = npag; return pagv; }
int kd_leggi_inizio(int p) { for (int i = 0; i < npa; i++) if (PA[i].pag >= p) return i; return 0; }
int kd_parola_a(int x, int y) {
  int m = -1; double md = 1e9;
  for (int i = 0; i < npa; i++) if (PA[i].pag == pagv) {
    double dy = y - (PA[i].y - 14), dx = x < PA[i].x ? PA[i].x - x : x > PA[i].x + PA[i].w ? x - PA[i].x - PA[i].w : 0, d = dx + (dy < 0 ? -dy : dy) * 3;
    if (dy < 45 && dy > -45 && dx < 70 && d < md) { md = d; m = i; }
  }
  return m;
}
#define PESO(liv, z, wt) ((liv) == 1 || ((liv) && (z) >= 56) ? 800 : (wt) ? 700 : 500)   /* da 56 px il font grande ha solo il nero */
static double pz(int z, double b) { return z == 1 ? b * 1.4 : z == 2 ? b * 1.2 : z == 3 ? b * 1.05 : b; }
/* testo di una parola senza i segni del Markdown */
static void parola(const char *t, const parola_t *p, kr_str *o) {
  char b[128]; int k = 0;
  for (int i = 0; i < p->len && k < 120; i++) { char ch = t[p->off + i]; if (ch == '*' || ch == '`') continue; b[k++] = ch; }
  b[k] = 0; kr_clean(o, b, 124);
}
static const char *imp_t; static double imp_b;
void kd_leggi_scorda(void) { imp_t = NULL; }
static void impagina(const char *t, double base) {
  if (t == imp_t && base == imp_b && t) return;           /* girare pagina non rifa' i conti */
  imp_t = t; imp_b = base;
  double y = LY0; int pag = 0; npa = npu = 0; bool vuota = true;
  for (int i = 0; t[i] && npa < PAR_MAX;) {
    int f = i; while (t[f] && t[f] != '\n') f++;
    int a = i, e = f, rientro = 0, liv = 0; i = t[f] ? f + 1 : f;
    while (a < e && (t[a] == ' ' || t[a] == '\t')) { rientro += t[a] == '\t' ? 2 : 1; a++; }
    while (e > a && (t[e - 1] == ' ' || t[e - 1] == '\r')) e--;
    if (a == e) { if (!vuota) y += base * .5; vuota = true; continue; }
    bool linea = e - a >= 3; for (int k = a; k < e; k++) if (!strchr("-=*_ |:", t[k])) linea = false;
    if (linea) continue;                                 /* --- e righe delle tabelle */
    while (a < e && t[a] == '#') { liv++; a++; }
    if (liv > 3) liv = 3;
    if (liv) while (a < e && t[a] == ' ') a++;
    char num[6] = ""; bool punto = false;
    if (!liv) {
      if (a + 1 < e && strchr("-*+", t[a]) && t[a + 1] == ' ') { punto = true; a += 2; if (e - a > 3 && t[a] == '[' && t[a + 2] == ']') a += 3; }
      else { int k = a; while (k < e && t[k] >= '0' && t[k] <= '9' && k - a < 3) k++; if (k > a && k + 1 < e && (t[k] == '.' || t[k] == ')') && t[k + 1] == ' ') { snprintf(num, sizeof num, "%.*s.", k - a, t + a); punto = true; a = k + 2; } }
      if (a < e && t[a] == '>') a++;
      while (a < e && t[a] == ' ') a++;
    }
    const double z = pz(liv, base), alt = z * (liv ? 1.2 : 1.42);
    double x0 = LX + (rientro / 2 > 3 ? 3 : rientro / 2) * base * .9 + (punto ? base * (num[0] ? 1.35 : .85) : 0), x = x0;
    if (liv && y > LY0) y += z * .5;
    if (y + alt * (liv ? 3 : 1) > LY1 && y > LY0) { pag++; y = LY0; }
    double yb = y + z; bool grassetto = false; kr_str q;
    if (punto && npu < 900) { PU[npu].x = (float)(x0 - base * (num[0] ? 1.35 : .85)); PU[npu].y = (float)yb; PU[npu].pag = (int16_t)pag; PU[npu].liv = (uint8_t)(rientro / 2); memcpy(PU[npu].num, num, 6); npu++; }
    for (int k = a; k < e && npa < PAR_MAX;) {
      while (k < e && (t[k] == ' ' || t[k] == '|' || t[k] == '\t')) k++;
      int g = k; bool gr = grassetto; int segni = 0;
      while (g < e && t[g] != ' ' && t[g] != '|' && t[g] != '\t' && g - k < 100) { if (t[g] == '*' && g + 1 < e && t[g + 1] == '*') { grassetto = !grassetto; gr |= grassetto; g += 2; segni += 2; continue; } if (t[g] == '*' || t[g] == '`') segni++; g++; }
      if (g - k <= segni) { k = g > k ? g : k + 1; continue; }
      parola_t *p = &PA[npa]; p->off = k; p->len = (int16_t)(g - k); p->z = (uint8_t)liv; p->wt = (uint8_t)(liv || gr);
      parola(t, p, &q); k = g;
      if (!q.n) continue;
      double w = kr_width(q.s, q.n, z, PESO(liv, z, p->wt));
      while (w > LW && p->len > 8) { p->len = (int16_t)(p->len * 3 / 4); while (p->len > 1 && (t[p->off + p->len] & 0xC0) == 0x80) p->len--; parola(t, p, &q); w = kr_width(q.s, q.n, z, p->wt ? 700 : 500); k = p->off + p->len; }
      if (x > x0 && x + w > LX + LW) { x = x0; yb += alt; if (yb - z + alt > LY1) { pag++; yb = LY0 + z; } }
      p->x = (float)x; p->y = (float)yb; p->w = (float)w; p->pag = (int16_t)pag; npa++;
      x += w + z * .26;
    }
    y = yb - z + alt + (liv ? z * .15 : base * .12); vuota = false;
    if (y + base > LY1) { pag++; y = LY0; vuota = true; }
  }
  npag = npa ? PA[npa - 1].pag + 1 : 1;
}
static uint32_t imp_h(const char *t, const parola_t *p) { uint32_t h = 2166136261u; for (int i = 0; i < p->len; i++) { char c = t[p->off + i]; if (c != '*' && c != '`') h = (h ^ (uint8_t)c) * 16777619u; } return h; }
int kd_riporta(const char *prima, const char *dopo, kd_segno *s, int n) {
  if (kr_init()) return n;
  static uint32_t A[PAR_MAX]; int na, k = 0;
  kd_leggi_scorda(); impagina(prima, MIS[1]); na = npa;
  for (int i = 0; i < na; i++) A[i] = imp_h(prima, &PA[i]);
  kd_leggi_scorda(); impagina(dopo, MIS[1]);
  static uint32_t B[PAR_MAX];
  for (int i = 0; i < npa; i++) B[i] = imp_h(dopo, &PA[i]);
  for (int i = 0; i < n; i++) {
    int l = s[i].b - s[i].a + 1, m = -1;
    if (s[i].a < 0 || s[i].b >= na || l < 1) continue;
    for (int j = 0; j + l <= npa; j++) if (B[j] == A[s[i].a] && !memcmp(&B[j], &A[s[i].a], (size_t)l * sizeof *A) && (m < 0 || abs(j - s[i].a) < abs(m - s[i].a))) m = j;   /* la piu' vicina a dov'era */
    if (m < 0) continue;
    kd_segno q = s[i]; q.a = m; q.b = m + l - 1; s[k++] = q;
  }
  kd_leggi_scorda();
  return k;
}
static void matita_i(double x, double y, double s, int col) {      /* matita a 45 gradi */
  double u = s / 32;
  kr_new(); kr_move(x + 4 * u, y + 28 * u); kr_line(x + 6 * u, y + 20 * u); kr_line(x + 21 * u, y + 5 * u); kr_line(x + 27 * u, y + 11 * u); kr_line(x + 12 * u, y + 26 * u); kr_close(); kr_fill(col, false);
}
static void centra(const char *u, double x, double y, double z, int wt, int col) { kr_str s; kr_clean(&s, u, 80); kr_text(s.s, s.n, x, y, z, wt, KR_CENTER, col); }
static void testata(const char *t, kd_action a) { hit(M, 36, 172, R, a, -1); freccia(M + 26, 102, 26, -1, 11, 0); text(t, M + 66, 136, R - 70, fit(t, 100, 56, 800, R - 80), 800, 1, 0); }
static void frecce_pag(void) {
  char b[32]; if (pag_n < 2) return;
  snprintf(b, sizeof b, "%d di %d", pag_v + 1, pag_n); centra(b, KD_W / 2.0, 1345, 32, 600, 0x55);
  if (pag_v) { sq(M + 44, 1298, 150, 72, 30, 0); freccia(M + 119, 1334, 14, -1, 7, 255); hit(M, 1286, 1384, R / 2, HIT_PAG_SU, -1); }
  if (pag_v < pag_n - 1) { sq(M + R - 194, 1298, 150, 72, 30, 0); freccia(M + R - 119, 1334, 14, 1, 7, 255); hit(M + R / 2, 1286, 1384, R / 2, HIT_PAG_GIU, -1); }
}
static void studio(ctx *c) {
  const kd_studio *s = c->m->studio; char b[32];
  testata("Studio", HIT_VIEW_GIORNO);
  card(M, 180, R, 1204, BG);
  if (!s || !s->n) { text("Nessuna scheda", M + 44, 262, 880, 44, 600, 1, 0); text("Mandale dal Piano di studi: arrivano al prossimo aggiornamento.", M + 44, 326, R - 88, 36, 500, 3, 0x55); return; }
  int nm = 0; for (int i = 0; i < s->n; i++) nm += !i || strcmp(s->s[i].materia, s->s[i - 1].materia);
  double h = dmin(130, 1180.0 / nm), y = 192; int k = 0;
  for (int i = 0; i < s->n; k++) {
    int j = i; while (j < s->n && !strcmp(s->s[j].materia, s->s[i].materia)) j++;
    if (k) kr_rect(M + 44, y, R - 88, 2, 0xB5);
    text(s->s[i].materia, M + 44, y + h / 2 + 16, 700, 46, 600, 1, 0);
    snprintf(b, sizeof b, "%d %s", j - i, j - i == 1 ? "scheda" : "schede"); right(b, M + R - 84, y + h / 2 + 14, 34, 500, 0x55);
    freccia(M + R - 54, y + h / 2, 13, 1, 6, 0x77);
    hit(M, y, y + h, R, HIT_MATERIA, i); y += h; i = j;
  }
}
static void schede(ctx *c) {
  const kd_studio *s = c->m->studio; char b[48]; pag_n = 1;
  if (!s || s->aperta < 0 || s->aperta >= s->n) { studio(c); return; }
  const char *ma = s->s[s->aperta].materia; int a = s->aperta, e = a; while (a && !strcmp(s->s[a - 1].materia, ma)) a--; while (e < s->n && !strcmp(s->s[e].materia, ma)) e++;
  testata(ma, HIT_INDIETRO); card(M, 180, R, 1204, BG);
  const int per = e - a > 8 ? 7 : 8; pag_n = (e - a + per - 1) / per; if (pag_v >= pag_n) pag_v = pag_n - 1;
  double y = 192;
  for (int i = a + pag_v * per; i < e && i < a + (pag_v + 1) * per; i++, y += 148) {
    if (i > a + pag_v * per) kr_rect(M + 44, y, R - 88, 2, 0xB5);
    kr_str q; lines L; kr_clean(&q, s->s[i].titolo, 118); wrap(&L, &q, R - 160, 42, 600, 2, false); bool due = L.n > 1, sg = s->s[i].segni > 0;
    text_k(&q, M + 44, y + (due ? sg ? 48 : 66 : sg ? 68 : 89), R - 160, 42, 600, 2, 0, KR_LEFT, false);
    if (sg) { snprintf(b, sizeof b, "%d %s", s->s[i].segni, s->s[i].segni == 1 ? "frase sottolineata" : "frasi sottolineate"); text(b, M + 44, y + (due ? 134 : 114), 700, 30, 500, 1, 0x55); }
    freccia(M + R - 54, y + 74, 13, 1, 6, 0x77); hit(M, y, y + 148, R, HIT_SCHEDA, i);
  }
  frecce_pag();
}
static void leggi(ctx *c) {
  const kd_studio *s = c->m->studio; char b[160]; kr_str q;
  if (!s || s->aperta < 0 || s->aperta >= s->n) { studio(c); return; }
  const char *t = s->s[s->aperta].testo; const double base = MIS[s->misura < 0 || s->misura > 2 ? 1 : s->misura];
  impagina(t, base); pagv = npa ? PA[s->parola < 0 ? 0 : s->parola >= npa ? npa - 1 : s->parola].pag : 0;
  pag_da = kd_leggi_inizio(pagv);
  hit(M, 52, 150, R, HIT_INDIETRO, -1); freccia(M + 22, 104, 17, -1, 8, 0); text(s->s[s->aperta].titolo, M + 60, 118, R - 70, 40, 700, 1, 0); kr_rect(M, 152, R, 2, 0xB5);
  /* sfondo della frase scelta, sottolineature */
  for (int k = 0; k < s->ns; k++) for (int i = s->segni[k].a; i <= s->segni[k].b && i < npa; i++) if (i >= 0 && PA[i].pag == pagv) {
    int j = i; while (j < s->segni[k].b && j + 1 < npa && PA[j + 1].pag == pagv && PA[j + 1].y == PA[i].y) j++;
    double x = PA[i].x, w = PA[j].x + PA[j].w - x, z = pz(PA[i].z, base);
    if (k == s->sel) sq(x - 8, PA[i].y - z * .92, w + 16, z * 1.32, 14, 0xCC);
    kr_rect(x, (int)(PA[i].y + z * .16), w, 5, 0);
    if (j == s->segni[k].b && s->segni[k].nota[0]) kr_circle(x + w + 11, PA[i].y - z * .62, 8, 0);        /* c'e' un appunto */
    i = j;
  }
  for (int i = 0; i < npa; i++) if (PA[i].pag == pagv) {
    double z = pz(PA[i].z, base); bool su = s->matita && i == s->primo;
    if (su) sq(PA[i].x - 8, PA[i].y - z * .9, PA[i].w + 16, z * 1.25, 14, 0);
    parola(t, &PA[i], &q); kr_text(q.s, q.n, PA[i].x, PA[i].y, z, PESO(PA[i].z, z, PA[i].wt), KR_LEFT, su ? 255 : 0);
  }
  for (int i = 0; i < npu; i++) if (PU[i].pag == pagv) { if (PU[i].num[0]) text(PU[i].num, PU[i].x, PU[i].y, 200, base, 600, 1, 0x44); else if (PU[i].liv) { kr_circle(PU[i].x + base * .25, PU[i].y - base * .32, base * .15, 0); kr_circle(PU[i].x + base * .25, PU[i].y - base * .32, base * .15 - 3.5, 255); } else kr_circle(PU[i].x + base * .25, PU[i].y - base * .32, base * .14, 0); }
  hit(0, 160, 1306, KD_W, HIT_TESTO, -1);
  /* barra in basso */
  const double y = 1318;
  if (s->sel >= 0 && s->sel < s->ns) {
    const char *nota = s->segni[s->sel].nota; const double w = (R - 20) / 3;
    if (nota[0]) { double h = 150; sq(M, 1306 - h, R, h, 40, 0); text(nota, M + 36, 1306 - h + 56, R - 72, 38, 500, 2, 255); }
    const char *N[3] = { nota[0] ? "Cambia appunto" : "Appunto", "Togli riga", "Chiudi" }; const int A[3] = { LEGGI_NOTA, LEGGI_TOGLI, LEGGI_FATTO };
    for (int i = 0; i < 3; i++) { double x = M + i * (w + 10); sq(x, y, w, 96, 34, i ? BG : 0); centra(N[i], x + w / 2, y + 61, 36, 600, i ? 0 : 255); hit(x - 5, 1306, 1430, w + 10, HIT_LEGGI, A[i]); }
    return;
  }
  if (s->matita) {
    sq(M, y, R, 96, 34, 0); matita_i(M + 30, y + 24, 48, 255); text(s->primo < 0 ? s->ns ? "Prima parola, o riga da togliere" : "Tocca la prima parola" : "Ora tocca l\xE2\x80\x99ultima", M + 100, y + 61, 600, 38, 600, 1, 255);
    right("Fine", M + R - 40, y + 61, 38, 700, 255); hit(M, 1306, 1430, R, HIT_LEGGI, LEGGI_MATITA);
    return;
  }
  sq(M, y, 150, 96, 34, BG); centra("Aa", M + 75, y + 64, 46, 700, 0); hit(M - 5, 1306, 1430, 160, HIT_LEGGI, LEGGI_MISURA);
  sq(M + 160, y, 150, 96, 34, BG); matita_i(M + 210, y + 22, 52, 0); hit(M + 155, 1306, 1430, 160, HIT_LEGGI, LEGGI_MATITA);
  snprintf(b, sizeof b, "%d di %d", pagv + 1, npag); centra(b, KD_W / 2.0 + 60, y + 61, 36, 600, 0x55);
  if (s->ns) { snprintf(b, sizeof b, "%d %s", s->ns, s->ns == 1 ? "frase" : "frasi"); double w = width(b, 36, 600) + 60; sq(M + R - w, y, w, 96, 34, BG); centra(b, M + R - w / 2, y + 61, 36, 600, 0); hit(M + R - w - 5, 1306, 1430, w + 10, HIT_LEGGI, LEGGI_SEGNI); }
}
static void segni(ctx *c) {
  const kd_studio *s = c->m->studio; pag_n = 1;
  if (!s || s->aperta < 0 || s->aperta >= s->n) { studio(c); return; }
  const char *t = s->s[s->aperta].testo; impagina(t, MIS[1]);
  testata("Sottolineate", HIT_INDIETRO); card(M, 180, R, 1204, BG);
  if (!s->ns) { text("Ancora niente", M + 44, 262, 800, 42, 500, 1, 0x55); return; }
  for (int giro = 0; giro < 3; giro++) {
    const double giu = pag_n > 1 || giro == 1 ? 1284 : 1362; double y = 196; int p = 0;
    if (giro == 2 && pag_v >= pag_n) pag_v = pag_n - 1;
    for (int k = 0; k < s->ns; k++) {
      char f[420]; int n = 0; kr_str q; lines L, N;
      for (int i = s->segni[k].a; i <= s->segni[k].b && i < npa; i++) for (int u = -1; u < PA[i].len && n < 410; u++) { char ch = u < 0 ? ' ' : t[PA[i].off + u]; if (u < 0 && !n) continue; if (ch != '*' && ch != '`') f[n++] = ch; }
      f[n] = 0; kr_clean(&q, f, 400); wrap(&L, &q, R - 88, 40, 600, 4, false); N.n = 0;
      if (s->segni[k].nota[0]) { kr_str m; kr_clean(&m, s->segni[k].nota, 120); wrap(&N, &m, R - 120, 34, 500, 2, false); }
      double h = 34 + L.n * 47 + (N.n ? N.n * 40 + 12 : 0) + 18;
      if (y > 196 && y + h > giu) { p++; y = 196; }
      if (giro == 2 && p == pag_v) {
        if (y > 196) kr_rect(M + 44, y, R - 88, 2, 0xB5);
        for (int i = 0; i < L.n; i++) kr_text(L.l[i].s, L.l[i].n, M + 44, y + 62 + i * 47, 40, 600, KR_LEFT, 0);
        double ny = y + 62 + L.n * 47 + 2; if (N.n) kr_rect(M + 44, ny - 32, 5, N.n * 40 + 2, 0x55);
        for (int i = 0; i < N.n; i++) kr_text(N.l[i].s, N.l[i].n, M + 66, ny + i * 40, 34, 500, KR_LEFT, 0x55);
        hit(M, y, y + h, R, HIT_SEGNO, k);
      }
      y += h;
    }
    if (giro < 2) pag_n = p + 1;
    if (!giro && pag_n == 1) giro = 1;
  }
  frecce_pag();
}
/* ---- Wi-Fi e tendina */
static void wifi_i(double cx, double by, double s, int liv, int col, int spento) {   /* ventaglio: punto e due archi */
  kr_circle(cx, by - s * .09, s * .09, liv >= 1 ? col : spento);
  for (int k = 1; k <= 2; k++) {
    double r1 = s * (.10 + .27 * k), r0 = r1 - s * .13; kr_new();
    for (int i = 0; i <= 12; i++) { double a = 3.14159265 * (1.25 + .5 * i / 12); double x = cx + r1 * cos(a), y = by - s * .06 + r1 * sin(a); if (i) kr_line(x, y); else kr_move(x, y); }
    for (int i = 12; i >= 0; i--) { double a = 3.14159265 * (1.25 + .5 * i / 12); kr_line(cx + r0 * cos(a), by - s * .06 + r0 * sin(a)); }
    kr_close(); kr_fill(liv > k ? col : spento, false);
  }
}
static void wifi_v(ctx *c) {
  testata("Wi-Fi", HIT_VIEW_GIORNO); card(M, 180, R, 1204, BG);
  const kd_model *m = c->m; double y = 192;
  if (!m->nreti && !m->wifi_nota[0]) text("Cerco le reti vicine\xE2\x80\xA6", M + 44, 262, 800, 42, 500, 1, 0x55);
  for (int i = 0; i < m->nreti && i < 8; i++, y += 142) {
    const kd_rete *r = &m->reti[i]; bool ok = !strcmp(r->nome, m->rete);
    if (i) kr_rect(M + 44, y, R - 88, 2, 0xB5);
    wifi_i(M + 80, y + 96, 72, r->segnale, 0, 0xB5);
    text(r->nome, M + 144, y + 68, R - 220, 46, ok ? 700 : 600, 1, 0);
    text(ok ? "Collegato" : r->nota ? "Salvata" : r->azienda ? "Chiede utente e password: qui non si pu\xC3\xB2" : r->chiusa ? "Protetta da password" : "Aperta", M + 144, y + 112, R - 220, 32, 500, 1, 0x55);
    if (!ok && !r->azienda) freccia(M + R - 54, y + 71, 13, 1, 6, 0x77);
    hit(M, y, y + 142, R, HIT_RETE, i);
  }
  if (m->wifi_nota[0]) text(m->wifi_nota, M + 44, 1346, R - 88, 36, 700, 1, 0);
  else if (m->nreti) text("Solo reti a 2,4 GHz. Quella di casa resta salvata.", M + 44, 1346, R - 88, 32, 500, 1, 0x55);
}
#define MENU_H 838.0
static void tendina(ctx *c) {
  const kd_model *m = c->m; char b[64]; n_hits = 0;
  sq(0, -60, KD_W, MENU_H + 68, 64, 0); sq(0, -60, KD_W, MENU_H + 60, 60, 255);        /* bordo nero solo sotto: si stacca dalla pagina senza ombre */
  if (m->ora[0]) text(m->ora, M + 8, 84, 300, 46, 700, 1, 0);
  if (m->battery >= 0) { snprintf(b, sizeof b, "%d%%", m->battery > 100 ? 100 : m->battery); right(b, M + R - 8, 84, 46, 700, 0); if (m->charging) kr_icon(IC_PRESA, M + R - 24 - width(b, 46, 700) - 46, 46, 42, 0); }
  if (m->version[0]) { snprintf(b, sizeof b, "versione %s", m->version); centra(b, KD_W / 2.0, 80, 28, 500, 0x77); }
  const double w = (R - 40) / 3, h = 214;
  const struct { const char *t; char s[40]; int ic; bool nero; kd_action a; } B[6] = {
    { "Wi-Fi", "", -1, !m->offline && !m->scura && m->rete[0], HIT_VIEW_WIFI }, { "Aggiorna", "", IC_AGGIORNA, m->busy, HIT_REFRESH }, { "Pomodoro", "25 + 5 minuti", IC_POMODORO, m->pomo_fase > 0, HIT_VIEW_POMODORO },
    { "Studio", "", CAT_SCUOLA, false, HIT_STUDIO }, { "Scuro", "", -3, m->scura, HIT_SCURO }, { "Standby", "", -2, m->standby, HIT_STANDBY } };
  for (int i = 0; i < 6; i++) {
    double x = M + i % 3 * (w + 20), y = 120 + i / 3 * (h + 20); int col = B[i].nero ? 255 : 0; char s[48];
    sq(x, y, w, h, 50, B[i].nero ? 0 : BG);
    if (B[i].ic == -1) wifi_i(x + 62, y + 88, 62, 3, col, col); else if (B[i].ic == -2) { kr_circle(x + 60, y + 62, 28, col); kr_circle(x + 73, y + 52, 24, B[i].nero ? 0 : BG); } else if (B[i].ic == -3) { kr_circle(x + 62, y + 60, 28, col); kr_circle(x + 62, y + 60, 22, B[i].nero ? 0 : BG); kr_new(); for (int k = 0; k <= 12; k++) { double an = 3.14159265 * (.5 + k / 12.0), X = x + 62 + 24 * cos(an), Y = y + 60 + 24 * sin(an); if (k) kr_line(X, Y); else kr_move(X, Y); } kr_close(); kr_fill(col, false); } else kr_icon(B[i].ic, x + 34, y + 32, 58, col);
    text(B[i].t, x + 34, y + 146, w - 50, 42, 700, 1, col);
    snprintf(s, sizeof s, "%s", B[i].s);
    if (!i) snprintf(s, sizeof s, "%s", m->scura ? "A riposo" : m->offline ? "Senza rete" : m->rete[0] ? m->rete : "Non collegato");
    else if (i == 1) { if (m->updated[0]) snprintf(s, sizeof s, "%salle %s", m->busy ? "in corso, " : "", m->updated); if (m->busy) snprintf(s, sizeof s, "in corso"); }
    else if (i == 3) snprintf(s, sizeof s, "%d %s", m->studio ? m->studio->n : 0, m->studio && m->studio->n == 1 ? "scheda" : "schede");
    else if (i == 5) snprintf(s, sizeof s, "Blocca il tocco"); else if (i == 4) snprintf(s, sizeof s, "%s", m->scura ? "Acceso, offline" : "Offline, a riposo");
    text(s, x + 34, y + 188, w - 50, 28, 500, 1, B[i].nero ? 0xCC : 0x55);
    hit(x - 10, y - 10, y + h + 10, w + 20, B[i].a, -1);
  }
  /* luce: barra orizzontale, si tocca dove si vuole */
  const double y = 600, lh = 132, t = M + (m->light < 0 ? 0 : m->light > 10 ? 10 : m->light) * R / 10;
  sq(M, y, R, lh, 50, 0);
  for (int yy = (int)y; yy < y + lh; yy++) for (int x = (int)t; x < M + R; x++) { uint8_t *p = c->px + (size_t)yy * KD_W + x; *p = (uint8_t)(255 - (255 - *p) * (255 - BG) / 255); }
  kr_icon(IC_LUCE, M + 32, y + 36, 60, m->light > 0 ? 255 : 0);
  if (m->light > 0) snprintf(b, sizeof b, "%d%%", m->light * 10); else snprintf(b, sizeof b, "Luce spenta");
  if (m->light >= 9) right(b, M + R - 36, y + 80, 42, 700, 255); else right(b, M + R - 36, y + 80, 42, 700, 0);
  hit(M, y - 8, y + lh + 14, 110, HIT_LUCE, 0);
  for (int i = 1; i <= 10; i++) { double a = i == 1 ? M + 110 : M + (i - 1) * R / 10 + 14, e = M + i * R / 10 + 14; if (i == 10) e = M + R; hit(a, y - 8, y + lh + 14, e - a, HIT_LUCE, i); }
  kr_rect(KD_W / 2.0 - 60, MENU_H - 38, 120, 8, 0x99);
  hit(0, 750, KD_H, KD_W, HIT_MENU_CHIUDI, -1);
}
static void mese(ctx *c) {
  char b[48]; int t = c->t, m0 = t / 10000 * 12 + t / 100 % 100 - 1 + mese_v, y0 = m0 / 12, m = m0 % 12 + 1, first = y0 * 10000 + m * 100 + 1;
  int off = wday(first), n = mdays(y0, m), rows = (off + n + 6) / 7; double W = R / 7, H = rows > 5 ? 100 : 114;
  vec *ev = &c->a; ev->n = 0;
  for (int i = 0; i < c->n; i++) {
    it a = &c->m->items[i]; tipo k = kind(a);
    if (!date(a) || k == K_FARE) continue;
    if (k == K_SCUOLA ? c->c->show_scuola : cat_on(c, a) && !doppio(c, a)) push(ev, a);
  }
  sortv(ev);
  hit(M, 36, 164, 760, HIT_VIEW_GIORNO, -1);
  freccia(M + 26, 98, 26, -1, 11, 0);
  cap(b, sizeof b, MM[m - 1]); double zm = fit(b, 100, 60, 800, 560), wm = width(b, zm, 800);
  text(b, M + 66, 132, 580, zm, 800, 1, 0);
  snprintf(b, sizeof b, "%d", y0); text(b, M + 66 + wm + 18, 132, 130, 40, 500, 1, 0x55);
  if (mese_v > -12) bottone(M + R - 200, 54, -1, false, HIT_MESE_PRIMA);
  if (mese_v < 24) bottone(M + R - 92, 54, -2, false, HIT_MESE_DOPO);
  for (int i = 0; i < 7; i++) { uint16_t l = (uint16_t)"LMMGVSD"[i]; kr_text(&l, 1, M + i * W + W / 2, 190, 28, 600, KR_CENTER, i > 4 ? 0x88 : 0x55); }
  /* primo giorno mostrato: "off" giorni prima dell'1 */
  int pm = m == 1 ? 12 : m - 1, py = m == 1 ? y0 - 1 : y0;
  int k = off ? py * 10000 + pm * 100 + mdays(py, pm) - off + 1 : first;
  for (int i = 0; i < rows * 7; i++, k = next_day(k)) {
    double x = M + (i % 7) * W + W / 2, y = 208 + (i / 7) * H; bool out = k / 100 % 100 != m, on = k == t, past = k < t; kr_str s;
    if (on) kr_circle(x, y + 34, 34, 0);
    snprintf(b, sizeof b, "%d", k % 100); kr_clean(&s, b, 8);
    kr_text(s.s, s.n, x, y + 48, 40, on ? 700 : 600, KR_CENTER, on ? 255 : out || past ? 0x99 : 0);
    int u[3], nu = 0;
    for (int j = 0; j < ev->n && nu < 3; j++) if (date(ev->v[j]) == k) {
      int ic = icon_of(ev->v[j]); bool gia = false;
      for (int p = 0; p < nu; p++) if (u[p] == ic) gia = true;
      if (!gia) u[nu++] = ic;
    }
    for (int j = 0; j < nu; j++) kr_icon(u[j], x - (nu * 34 - 6) / 2.0 + j * 34, y + (rows > 5 ? 70 : 73), 28, past ? 0x99 : 0);
  }
  double y = 222 + rows * H, q = y + 68;
  card(M, y, R, LIMIT - y, BG);
  /* mese in corso: da oggi in avanti, anche oltre la fine del mese; altri mesi: solo i loro eventi */
  int mx = (int)((LIMIT - y - 50) / 76), from = 0, da = mese_v ? first : t, fino = ev->n, altri = 0;
  while (from < ev->n && date(ev->v[from]) < da) from++;
  if (mese_v) { fino = from; while (fino < ev->n && date(ev->v[fino]) / 100 == first / 100) fino++; }
  int cnt = fino - from; if (cnt > mx) { altri = cnt - mx + 1; cnt = mx - 1; }
  for (int i = 0; i < cnt; i++, q += 76) {
    it a = ev->v[from + i]; char h[16];
    sq(M + 32, q - 40, 54, 54, 16, 0); kr_icon(icon_of(a), M + 43, q - 29, 32, 255);
    if (date(a) == t) snprintf(b, sizeof b, "oggi"); else d_dm(b, sizeof b, date(a));
    time_of(h, sizeof h, a);
    if (h[0]) { size_t l = strlen(b); snprintf(b + l, sizeof b - l, "  %s", h); }
    right(b, M + R - 36, q, 30, 500, 0x55);
    text_it(a, M + 108, q, dmin(590, R - 36 - 108 - 24 - width(b, 30, 500)), 38, 500, 1, 0);
    if (i < cnt - 1) kr_rect(M + 108, q + 30, R - 144, 2, 0xB5);
  }
  if (altri) { if (altri == 1) snprintf(b, sizeof b, "e un altro"); else snprintf(b, sizeof b, "e altri %d", altri); text(b, M + 108, q, 700, 34, 500, 1, 0x55); }
  if (!cnt) text(mese_v ? "Niente in questo mese" : "Niente in arrivo", M + 40, q, 900, 38, 500, 1, 0x55);
}
static void lavori(ctx *c) {
  vec *a = &c->a; a->n = 0;
  for (int i = 0; i < c->n; i++) { /* i lavori di Todoist non spuntati restano anche se la data e' passata */
    it x = &c->m->items[i];
    if (date(x) && kind(x) == K_JOB && (x->job || (date(x) >= c->t && shown_job(c, x)))) push(a, x);
  }
  sortv(a);
  int n = a->n < 11 ? a->n : 11;
  titolo();
  text("Lavori", M + 8, 136, 760, 100, 800, 1, 0);
  card(M, 180, R, (n ? n : 1) * 108 + 24, BG);
  for (int i = 0; i < n; i++) {
    job(c, a->v[i], M + 44, 254 + i * 108, R - 88, 44);
    if (i < n - 1) kr_rect(M + 44, 294 + i * 108, R - 88, 2, 0xB5);
  }
  if (!n) text("Nessun lavoro segnato", M + 44, 254, 900, 40, 500, 1, 0x55);
  if (a->n > 11) more(a->n - 11, M + R - 8, 136, 50, 700, 0x55);
}
static void settimana(ctx *c) {
  const double H = 178, S = 193; int d = c->t; vec *a = &c->a; char b[32];
  for (int i = 0; i < 7; i++, d = next_day(d)) {
    double y = M + i * S - 4; int k = i ? 0 : 255;
    a->n = 0;
    for (int j = 0; j < c->n; j++) {
      it x = &c->m->items[j]; int e = date(x); tipo q = kind(x);
      if (!e || !(e == d || (!i && q == K_FARE && e < d))) continue;
      if (q == K_FARE || (q == K_SCUOLA ? c->c->show_scuola : q == K_JOB ? shown_job(c, x) : cat_on(c, x))) push(a, x);
    }
    sortv(a); done_last(c, a);
    card(M, y, R, H, i ? BG : 0);
    if (!i) hit(M, y, y + H, R, HIT_VIEW_GIORNO, -1); /* qui non c'e' titolo: vale la card di oggi */
    snprintf(b, sizeof b, "%.3s", GG[wday(d)]); b[0] = (char)(b[0] - 32);
    text(b, M + 40, y + 58, 130, 34, 600, 1, i ? 0x55 : 0xCC);
    snprintf(b, sizeof b, "%d", d % 100); text(b, M + 38, y + 136, 140, 78, 800, 1, k);
    int n = a->n < 3 ? a->n : 3; double o = y + H / 2 + 12 - (n ? n - 1 : -1) * 25;
    if (!a->n) { text("Libero", M + 190, o, 500, 34, 500, 1, 0x77); continue; }
    for (int j = 0; j < n; j++) {
      kr_str s, r; char h[20]; time_of(h, sizeof h - 1, a->v[j]);
      if (h[0]) strcat(h, " ");
      kr_clean(&s, h, sizeof h); title_of(&r, a->v[j]);
      for (int p = 0; p < r.n && s.n < KR_MAXCP; p++) s.s[s.n++] = r.s[p];
      text_k(&s, M + 190, o + j * 50, a->n > 3 && j == 2 ? 640 : 750, 36 * dmin(c->z, 1.1), 600, 1, k, KR_LEFT, a->v[j]->done);
    }
    if (a->n > 3) more(a->n - 3, M + R - 40, o + 100, 34, 700, k);
  }
}

/* ---------------------------------------------------------------- avviso e piede */
/* titolo = prima riga, o cio' che precede ": " / ". " se breve; il resto e' il testo */
static void avviso(const char *msg) {
  char t[164], p[164]; size_t cut = 0, skip = 0;
  snprintf(t, sizeof t, "%.159s", msg); p[0] = 0;
  char *nl = strchr(t, '\n');
  if (nl) { cut = (size_t)(nl - t); skip = 1; }
  else for (size_t i = 1; t[i] && i <= 44; i++) if ((t[i] == ':' || t[i] == '.') && t[i + 1] == ' ') { cut = i; skip = 2; break; }
  if (skip) { snprintf(p, sizeof p, "%s", t + cut + skip); t[cut] = 0; }
  else if (strlen(t) > 60) { memcpy(p, t, sizeof p); snprintf(t, sizeof t, "Avviso"); }
  lines A, B[4]; int nb = 0, rows = 0; kr_str s;
  const double tz = 68, bz = 42, w = R - 160;
  kr_clean(&s, t, sizeof t); wrap(&A, &s, w, tz, 800, 4, true);
  for (char *q = p; q && nb < 4;) {
    char *e = strchr(q, '\n');
    if (e && nb < 3) *e++ = 0; else e = NULL;
    kr_clean(&s, q, sizeof p); wrap(&B[nb], &s, w, bz, 500, 10, true); rows += B[nb].n; nb++;
    q = e;
  }
  double ht = A.n * tz * 1.16, hb = rows * bz * 1.4, gap = A.n && rows ? 26 : 0, h = ht + gap + hb + 150, y = (KD_FOOTER_Y - h) / 2;
  card(M, y, R, h, BG);
  double q = y + 75 + tz * .8;
  for (int i = 0; i < A.n; i++, q += tz * 1.16) kr_text(A.l[i].s, A.l[i].n, KD_W / 2.0, q, tz, 800, KR_CENTER, 0);
  q = y + 75 + ht + gap + bz * .95;
  for (int j = 0; j < nb; j++) for (int i = 0; i < B[j].n; i++, q += bz * 1.4) kr_text(B[j].l[i].s, B[j].l[i].n, KD_W / 2.0, q, bz, 500, KR_CENTER, 0x33);
}
/* standby: sfondo grigio, card nere, testo bianco. Si parte dal disegno normale e si cambiano i grigi zona per zona */
static void scuro(uint8_t *px) {
  static uint8_t zona[KD_W];                 /* 0 sfondo, 1-3 dentro un riquadro (tipo + 1), 4-6 fuori dalla curva del suo angolo */
  for (int y = 0; y < KD_H; y++) {
    uint8_t *p = px + (size_t)y * KD_W;
    memset(zona, 0, sizeof zona);
    for (int i = 0; i < nrq; i++) if (y >= RQ[i].y && y < RQ[i].y + RQ[i].h) {
      int a = RQ[i].x < 0 ? 0 : RQ[i].x, b = RQ[i].x + RQ[i].w - 1, d = y - RQ[i].y, g = RQ[i].h - 1 - d, pieno = RQ[i].tipo ? 0 : BG;
      if (b >= KD_W) b = KD_W - 1;
      memset(zona + a, RQ[i].tipo + 1, (size_t)(b - a + 1));
      int lim = d >= RQ[i].e && g >= RQ[i].e ? 3 : RQ[i].e;      /* lungo i lati solo il pixel sfumato */
      for (int x = a; x <= b && x - a < lim && p[x] > pieno; x++) zona[x] = (uint8_t)(RQ[i].tipo + 4);     /* dal bordo fino al primo punto della card */
      for (int x = b; x >= a && b - x < lim && p[x] > pieno; x--) zona[x] = (uint8_t)(RQ[i].tipo + 4);
    }
    for (int x = 0; x < KD_W; x++) {
      int v = p[x];
      switch (zona[x]) {
        case 1: v = v < BG ? 255 - v * 255 / BG : 0; break;
        case 2: break;
        case 3: v = 255 - v; break;
        case 4: v = (v - BG) * BG / (255 - BG); break;
        case 6: v = 255 - (255 - BG) * v / 255; break;
        default: v = v * BG / 255;
      }
      p[x] = (uint8_t)v;
    }
  }
}
static void piede(const kd_model *m, bool msg) {
  char b[80];
  if (m->standby) snprintf(b, sizeof b, "Bloccato: premi il tasto per riaprire");
  else if (m->updated[0]) snprintf(b, sizeof b, "Aggiornato alle %.*s", (int)sizeof m->updated - 1, m->updated);
  else snprintf(b, sizeof b, "%s", msg ? "" : "In attesa dei dati");
  if (m->offline) { size_t l = strlen(b); snprintf(b + l, sizeof b - l, "%s", l ? " \xC2\xB7 senza rete" : "Senza rete"); }
  if (m->offline) nuvola_no(M + 6, 1402, 34, 0x22, 255);
  text(b, M + (m->offline ? 50 : 8), 1426, 640, 26, 500, 1, 0x55);
  if (m->battery >= 0) { snprintf(b, sizeof b, "batteria %d%%", m->battery > 100 ? 100 : m->battery); right(b, M + R - 8, 1426, 26, 500, 0x55); if (m->charging) kr_icon(IC_PRESA, M + R - 8 - width(b, 26, 500) - 38, 1402, 28, 0); }
}

int kd_render(const kd_model *m, const kd_config *c, uint8_t *px) {
  n_hits = nrq = 0;
  if (!m || !c || !px || kr_init()) return -1;
  memset(px, 255, (size_t)KD_W * KD_H);
  ctx *x = calloc(1, sizeof *x);
  if (!x) return -1;
  kr_target(px);
  x->m = m; x->c = c; x->px = px; x->t = m->today;
  x->n = !m->items || m->n < 0 ? 0 : m->n > KD_MAX_ITEMS ? KD_MAX_ITEMS : m->n;
  x->z = c->text_scale >= 1 && c->text_scale <= 1.2 ? c->text_scale : c->text_scale > 1.2 ? 1.2 : 1;
  bool msg = m->message[0] != 0;
  prepare_order(x);
  bool nero = c->view == VIEW_SPENTO || c->view == VIEW_POMODORO;      /* pagine senza piede ne' avvisi */
  /* tendina: si apre dal trattino in alto, da ogni pagina tranne tastiera e schermate nere */
  bool maniglia = !nero && !msg && !m->standby && c->view != VIEW_SCRIVI && okdate(m->today);
  if (maniglia) hit(336, 0, 60, 400, HIT_MENU, -1);
  if (nero) { if (c->view == VIEW_SPENTO) spento(x); else pomodoro(x); }
  else if (msg) avviso(m->message);
  else if (!okdate(m->today)) { avviso("Manca la data\nIl Kobo deve collegarsi al Wi-Fi per sapere che giorno \xC3\xA8."); msg = true; }
  else switch (c->view) {
    case VIEW_LISTA: lista(x); break;
    case VIEW_SETTIMANA: settimana(x); break;
    case VIEW_LAVORI: lavori(x); break;
    case VIEW_MESE: mese(x); break;
    case VIEW_POI: poi_lista(x); break;
    case VIEW_METEO: meteo_sett(x); break;
    case VIEW_ORARIO: orario(x); break;
    case VIEW_LUCE: luce(x); break;
    case VIEW_LAVORO: lavoro(x); break;
    case VIEW_SCRIVI: scrivi(x); break;
    case VIEW_STUDIO: studio(x); break;
    case VIEW_SCHEDE: schede(x); break;
    case VIEW_LEGGI: leggi(x); break;
    case VIEW_SEGNI: segni(x); break;
    case VIEW_WIFI: wifi_v(x); break;
    default: giorno(x);
  }
  if (!nero && c->view != VIEW_LEGGI) piede(m, msg);
  if ((m->standby || m->scura) && !nero && !msg && c->view != VIEW_LEGGI) scuro(px);      /* la lettura resta chiara: si legge meglio */
  if (maniglia && !m->menu) kr_rect(KD_W / 2.0 - 50, 16, 100, 8, 0x99);
  if (maniglia && m->menu) tendina(x);
  kr_target(NULL);
  free(x);
  /* 16 livelli dell'e-ink, senza retino */
  uint8_t q16[256];
  for (int i = 0; i < 256; i++) q16[i] = (uint8_t)((i + 8) / 17 * 17);
  for (size_t i = 0; i < (size_t)KD_W * KD_H; i++) px[i] = q16[px[i]];
  return 0;
}

int kd_write_pgm(const char *path, const uint8_t *px, int w, int h) {
  if (!path || !px || w <= 0 || h <= 0) return -1;
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  size_t n = (size_t)w * (size_t)h;
  bool ok = fprintf(f, "P5\n%d %d\n255\n", w, h) > 0 && fwrite(px, 1, n, f) == n;
  if (fclose(f)) ok = false;
  return ok ? 0 : -1;
}
