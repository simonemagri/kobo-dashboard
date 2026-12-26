#include "textutil.h"
#include <stdlib.h>
#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int kd_ieqn(const char *a, const char *b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (lower((unsigned char)a[i]) != lower((unsigned char)b[i])) return 0;
    if (!a[i]) return 1;
  }
  return 1;
}
int kd_ieq(const char *a, const char *b) { return kd_ieqn(a, b, (size_t)-1); }

/* decodifica severa (niente sequenze lunghe, surrogati, oltre 10FFFF); 0 = byte non valido */
static size_t dec(const char *s, const char *end, uint32_t *cp) {
  const unsigned char *p = (const unsigned char *)s;
  size_t n = (size_t)(end - s);
  if (!n) return 0;
  if (p[0] < 0x80) { *cp = p[0]; return 1; }
  size_t l = p[0] >= 0xF0 ? 4 : p[0] >= 0xE0 ? 3 : 2;
  if (p[0] < 0xC2 || p[0] > 0xF4 || n < l) return 0;
  uint32_t c = p[0] & (0xFFu >> (l + 1));
  for (size_t i = 1; i < l; i++) {
    if ((p[i] & 0xC0) != 0x80) return 0;
    c = c << 6 | (p[i] & 0x3F);
  }
  if ((l == 3 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (l == 4 && (c < 0x10000 || c > 0x10FFFF))) return 0;
  *cp = c;
  return l;
}
static size_t enc(uint32_t c, char o[4]) {
  if (c < 0x80) { o[0] = (char)c; return 1; }
  if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
  if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
  o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
  return 4;
}
size_t kd_js_space(const char *p, const char *end) {   /* stesso insieme di \s in JavaScript */
  uint32_t c;
  size_t l = dec(p, end, &c);
  if (!l) return 0;
  if ((c >= 9 && c <= 13) || c == 32 || c == 0xA0 || c == 0xFEFF || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
      c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000) return l;
  return 0;
}
bool kd_utf8_clean(char *dst, size_t cap, const char *src, size_t n) {
  if (!cap) return n == 0;
  const char *p = src, *end = src + n;
  size_t o = 0;
  bool sp = false;
  while (p < end) {
    uint32_t c;
    size_t l = dec(p, end, &c);
    if (!l) { p++; continue; }
    size_t s = kd_js_space(p, end);
    if (s) { sp = o > 0; p += s; continue; }
    if (c < 32 || (c >= 0x7F && c < 0xA0)) { p += l; continue; }
    if (o + sp + l + 1 > cap) { dst[o] = 0; return false; }
    if (sp) { dst[o++] = ' '; sp = false; }
    memcpy(dst + o, p, l);
    o += l;
    p += l;
  }
  dst[o] = 0;
  return true;
}
size_t kd_utf8_upper(const char *p, const char *end, char out[4], size_t *used) {
  uint32_t c;
  size_t l = dec(p, end, &c);
  *used = l;
  if (!l) return 0;
  if (c == 0xDF) { out[0] = out[1] = 'S'; return 2; }
  if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) || (c >= 0x430 && c <= 0x44F)) c -= 32;
  else if (c == 0xFF) c = 0x178;
  else if (c == 0xB5) c = 0x39C;
  else if (c >= 0x450 && c <= 0x45F) c -= 80;
  else if ((c >= 0x100 && c <= 0x137 && c != 0x131) || (c >= 0x14A && c <= 0x177)) c &= ~1u;
  else if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) { if (!(c & 1)) c--; }
  return enc(c, out);
}

/* ---- date ---- */
int kd_days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
void kd_civil_from_days(int z, int *y, int *m, int *d) {
  z += 719468;
  int era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
  int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  *d = doy - (153 * mp + 2) / 5 + 1;
  *m = mp < 10 ? mp + 3 : mp - 9;
  *y = yoe + era * 400 + (*m <= 2);
}
bool kd_date_ok(int y, int m, int d) {
  static const int8_t len[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1) return false;
  return d <= len[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0));
}
int kd_ymd_to_days(int v) { return kd_days_from_civil(v / 10000, v / 100 % 100, v % 100); }
int kd_days_to_ymd(int n) { int y, m, d; kd_civil_from_days(n, &y, &m, &d); return y * 10000 + m * 100 + d; }
int kd_ymd_add(int v, int n) { return kd_days_to_ymd(kd_ymd_to_days(v) + n); }
static int last_sunday(int y, int m) {                 /* marzo e ottobre: 31 giorni */
  int n = kd_days_from_civil(y, m, 31);
  return n - ((n + 4) % 7 + 7) % 7;                    /* 1970-01-01 era giovedi' (4) */
}
int kd_eu_dst(int64_t utc) {                           /* CET-1CEST,M3.5.0,M10.5.0/3: cambio alle 01:00 UTC */
  int64_t day = utc / 86400 - (utc % 86400 < 0);
  if (day < -200000 || day > 200000) return 0;
  int y, m, d;
  kd_civil_from_days((int)day, &y, &m, &d);
  return utc >= last_sunday(y, 3) * 86400LL + 3600 && utc < last_sunday(y, 10) * 86400LL + 3600;
}
int64_t kd_utc_to_rome(int64_t utc) { return utc + 3600 + 3600 * kd_eu_dst(utc); }
int kd_parse_uint(const char *p, int digits) {
  int v = 0;
  for (int i = 0; i < digits; i++) {
    if (p[i] < '0' || p[i] > '9') return -1;
    v = v * 10 + p[i] - '0';
  }
  return v;
}

/* ---- elementi ---- */
static int cmp(const kd_item *a, const kd_item *b) {
  int da = a->date > 0 ? a->date : 99999999, db = b->date > 0 ? b->date : 99999999;
  if (da != db) return da < db ? -1 : 1;
  int c = strcmp(a->sort, b->sort);
  if (!c && a->cat == CAT_SCUOLA && b->cat == CAT_SCUOLA) c = strcmp(a->time, b->time);
  return c;
}
void kd_push(kd_item *out, int max, int *n, const kd_item *it) {
  if (*n < max) { out[(*n)++] = *it; return; }
  int w = -1;
  for (int i = 0; i < *n; i++) if (w < 0 || cmp(&out[i], &out[w]) >= 0) w = i;
  if (w >= 0 && cmp(it, &out[w]) < 0) out[w] = *it;
}
void kd_sort(kd_item *it, int n) {                     /* stabile: a parita' resta l'ordine d'arrivo */
  if (!it || n < 2) return;
  kd_item *t = malloc((size_t)n * sizeof *t);
  if (!t) {                                            /* senza memoria: inserimento, piu' lento ma corretto */
    for (int i = 1; i < n; i++) {
      kd_item x = it[i];
      int j = i;
      for (; j > 0 && cmp(&x, &it[j - 1]) < 0; j--) it[j] = it[j - 1];
      it[j] = x;
    }
    return;
  }
  kd_item *a = it, *b = t;
  for (int w = 1; w < n; w = w > n / 2 ? n : w * 2) {
    for (int lo = 0; lo < n;) {
      int mid = n - lo > w ? lo + w : n, hi = n - mid > w ? mid + w : n;
      for (int i = lo, j = mid, k = lo; k < hi; k++) b[k] = i < mid && (j >= hi || cmp(&a[j], &a[i]) >= 0) ? a[i++] : a[j++];
      lo = hi;
    }
    kd_item *s = a; a = b; b = s;
  }
  if (a != it) memcpy(it, a, (size_t)n * sizeof *t);
  free(t);
}
void kd_normalize(kd_item *it) {
  bool hm = strlen(it->time) == 5 && it->time[2] == ':';
  int h = hm ? kd_parse_uint(it->time, 2) : -1, m = hm ? kd_parse_uint(it->time + 3, 2) : -1;
  hm = h >= 0 && m >= 0 && m < 60;
  if (hm && h < 5 && it->date > 0) {
    it->date = kd_ymd_add(it->date, -1);
    h += 24;
    it->time[0] = (char)('0' + h / 10);
    it->time[1] = (char)('0' + h % 10);
  }
  memset(it->sort, 0, sizeof it->sort);
  if (it->cat == CAT_SCUOLA) memcpy(it->sort, "07", 3);
  else if (hm) memcpy(it->sort, it->time, 6);
}

/* ---- brief(): traduzione riga per riga della funzione JavaScript dell'anteprima ---- */
static size_t eol_len(const char *p, const char *end) { /* fine riga per ^ $ . in JavaScript */
  if (p < end && (*p == '\n' || *p == '\r')) return 1;
  if (end - p >= 3 && !memcmp(p, "\xE2\x80", 2) && ((unsigned char)p[2] == 0xA8 || (unsigned char)p[2] == 0xA9)) return 3;
  return 0;
}
static const char *skip_sp(const char *p, const char *end) {
  size_t l;
  while (p < end && (l = kd_js_space(p, end))) p += l;
  return p;
}
static bool is_dash(const char *p, const char *end, size_t *l) {
  if (p < end && *p == '-') { *l = 1; return true; }
  if (end - p >= 3 && !memcmp(p, "\xE2\x80\x93", 3)) { *l = 3; return true; }
  return false;
}
void kd_brief(const char *title, const char *desc, char *out, size_t len) {
  if (!len) return;
  out[0] = 0;
  if (!title) title = "";
  if (desc) {                                          /* /^Kobo:\s*(.+)$/im */
    const char *end = desc + strlen(desc);
    for (const char *p = desc; p < end;) {
      if (end - p >= 5 && kd_ieqn(p, "Kobo:", 5)) {
        const char *s = skip_sp(p + 5, end), *e = s;
        while (e < end && !eol_len(e, end)) e++;
        if (e > s) { kd_utf8_clean(out, len, s, (size_t)(e - s)); if (out[0]) return; }
      }
      size_t l = 0;
      while (p < end && !(l = eol_len(p, end))) p++;
      p += l;
    }
  }
  size_t n = strlen(title);
  char *q = malloc(n + 8);
  if (!q) { kd_utf8_clean(out, len, title, n); return; }
  char *o = q;
  const char *p = title, *end = title + n;
  while (p < end) {                                    /* replace(/\s*\(.*?\)/g,'') */
    const char *s = skip_sp(p, end);
    if (s < end && *s == '(') {
      const char *e = s;
      while (e < end && *e != ')' && !eol_len(e, end)) e++;
      if (e < end && *e == ')') { p = e + 1; continue; }
      memcpy(o, p, (size_t)(e - p));                   /* nessuna chiusura su questa riga: resta com'e' */
      o += e - p;
      p = e;
      continue;
    }
    if (s > p) { memcpy(o, p, (size_t)(s - p)); o += s - p; p = s; }
    else *o++ = *p++;
  }
  char *qe = o, *cut = q;
  for (; cut < qe; cut++) {                            /* split(/[,:]|\s[-–]\s/)[0] */
    if (*cut == ',' || *cut == ':') break;
    size_t a = kd_js_space(cut, qe), b;
    if (a && is_dash(cut + a, qe, &b) && kd_js_space(cut + a + b, qe)) break;
  }
  qe = cut;
  const char *b = q;
  static const char *const pre[] = {"foto", "video", "shooting"};
  for (int i = 0; i < 3; i++) {
    size_t l = strlen(pre[i]);
    if ((size_t)(qe - b) > l && kd_ieqn(b, pre[i], l) && kd_js_space(b + l, qe)) { b = skip_sp(b + l, qe); break; }
  }
  const char *head = "";
  if (qe - b > 12 && kd_ieqn(b, "diciottesimo", 12) && kd_js_space(b + 12, qe)) {
    b = skip_sp(b + 12, qe);
    if (qe - b > 5 && kd_ieqn(b, "amic", 4) && (b[4] == 'a' || b[4] == 'o' || b[4] == 'A' || b[4] == 'O') && kd_js_space(b + 5, qe)) b = skip_sp(b + 5, qe);
    head = "18° ";
  }
  b = *head ? b : skip_sp(b, qe);
  if (*head) {                                         /* "18° " + resto, poi trim */
    size_t h = strlen(head);
    char *t = malloc(h + (size_t)(qe - b) + 1);
    if (t) { memcpy(t, head, h); memcpy(t + h, b, (size_t)(qe - b)); kd_utf8_clean(out, len, t, h + (size_t)(qe - b)); free(t); }
  } else if (b < qe) {                                 /* cap() */
    char up[4];
    size_t used, u = kd_utf8_upper(b, qe, up, &used);
    char *t = malloc(4 + (size_t)(qe - b));
    if (t) {
      memcpy(t, up, u);
      memcpy(t + u, b + used, (size_t)(qe - b) - used);
      kd_utf8_clean(out, len, t, u + (size_t)(qe - b) - used);
      free(t);
    }
  }
  free(q);
  if (!out[0]) kd_utf8_clean(out, len, title, n);
}
