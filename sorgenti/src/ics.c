/* Lettore iCalendar (RFC 5545) limitato a quello che serve: eventi fra from e to, con ricorrenze semplici.
   Tutti i tempi interni sono "secondi di orologio" (giorno*86400+secondi) nel fuso dell'evento. */
#include "textutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FR_NONE, FR_DAILY, FR_WEEKLY, FR_MONTHLY, FR_YEARLY };
enum { DST_NO, DST_EU, DST_US };
typedef struct { int off; int8_t dst; bool wall; } zone;   /* wall: gia' ora di Roma (Roma stessa, fusi uguali o ignoti) */
typedef struct { int64_t t; bool date, ok; zone z; } stamp;
typedef struct { int freq, interval, count, wkst; bool has_until, unsupported; stamp until; uint32_t bymonth, mdpos, mdneg; uint8_t bydaymask; struct { int8_t n, wd; } nday[16]; int nn; int setpos[8]; int npos; } rule;
typedef struct {
  const char *uid, *summary, *desc, *rrule;
  stamp start, end, recid;
  int64_t dur;
  bool cancelled;
  int ex0, exn;
} event;
typedef struct { const char *uid; int64_t key; bool date; } ovr;      /* istanza sostituita da un RECURRENCE-ID */
typedef struct { event *ev; int n, cap; stamp *ex; int nex, capex; } store;

static const zone ROME = {60, DST_EU, true}, UTC0 = {0, DST_NO, false};

static int64_t fdiv(int64_t a, int64_t b) { return a / b - (a % b < 0); }
static int us_sunday(int y, int m, int nth) { int d = kd_days_from_civil(y, m, 1); return d + (7 - (d + 4) % 7) % 7 + 7 * (nth - 1); }
static int64_t to_utc(int64_t wall, zone z) {
  int64_t std = wall - z.off * 60LL;
  if (z.dst == DST_EU) return kd_eu_dst(std - 3600) ? std - 3600 : std;
  if (z.dst == DST_US) {                               /* seconda domenica di marzo, prima di novembre, ore 02:00 locali */
    int y, m, d;
    kd_civil_from_days((int)fdiv(wall, 86400), &y, &m, &d);
    if (wall >= us_sunday(y, 3, 2) * 86400LL + 7200 && wall < us_sunday(y, 11, 1) * 86400LL + 7200) return std - 3600;
  }
  return std;
}
static int64_t to_rome(int64_t wall, zone z, bool date) { return date || z.wall ? wall : kd_utc_to_rome(to_utc(wall, z)); }

static zone find_zone(const char *id, size_t n) {
  static const struct { const char *name; int off; int8_t dst; } tab[] = {
    {"Europe/London", 0, DST_EU}, {"Europe/Dublin", 0, DST_EU}, {"Europe/Lisbon", 0, DST_EU}, {"Atlantic/Canary", 0, DST_EU},
    {"Europe/Athens", 120, DST_EU}, {"Europe/Helsinki", 120, DST_EU}, {"Europe/Bucharest", 120, DST_EU}, {"Europe/Sofia", 120, DST_EU},
    {"Europe/Kiev", 120, DST_EU}, {"Europe/Kyiv", 120, DST_EU}, {"Europe/Riga", 120, DST_EU}, {"Europe/Vilnius", 120, DST_EU}, {"Europe/Tallinn", 120, DST_EU},
    {"Atlantic/Reykjavik", 0, DST_NO}, {"Europe/Istanbul", 180, DST_NO}, {"Europe/Moscow", 180, DST_NO},
    {"America/New_York", -300, DST_US}, {"America/Toronto", -300, DST_US}, {"America/Chicago", -360, DST_US}, {"America/Denver", -420, DST_US}, {"America/Los_Angeles", -480, DST_US},
    {"Asia/Dubai", 240, DST_NO}, {"Asia/Kolkata", 330, DST_NO}, {"Asia/Shanghai", 480, DST_NO}, {"Asia/Tokyo", 540, DST_NO},
    {"UTC", 0, DST_NO}, {"GMT", 0, DST_NO}};
  for (size_t i = 0; i < sizeof tab / sizeof *tab; i++) {  /* suffisso: accetta anche "/mozilla.org/.../Europe/London" */
    size_t l = strlen(tab[i].name);
    if (n >= l && kd_ieqn(id + n - l, tab[i].name, l) && (n == l || id[n - l - 1] == '/')) return (zone){tab[i].off, tab[i].dst, false};
  }
  return ROME;
}
/* valore data/ora di lunghezza n */
static stamp parse_stamp(const char *v, size_t n, zone z) {
  stamp s = {0, false, false, z};
  if (n < 8) return s;
  int y = kd_parse_uint(v, 4), m = kd_parse_uint(v + 4, 2), d = kd_parse_uint(v + 6, 2);
  if (y < 0 || m < 0 || d < 0 || !kd_date_ok(y, m, d)) return s;
  s.t = kd_days_from_civil(y, m, d) * 86400LL;
  if (n == 8) { s.date = s.ok = true; s.z = ROME; return s; }
  if (n < 13 || (v[8] != 'T' && v[8] != 't')) return s;
  int hh = kd_parse_uint(v + 9, 2), mm = kd_parse_uint(v + 11, 2), ss = n >= 15 ? kd_parse_uint(v + 13, 2) : 0;
  if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss > 60) return s;
  s.t += hh * 3600 + mm * 60 + (ss > 0 ? ss : 0);
  if (v[n - 1] == 'Z' || v[n - 1] == 'z') s.z = UTC0;
  s.ok = true;
  return s;
}
static int64_t parse_duration(const char *p) {         /* -1 se non valida */
  int64_t tot = 0, v = 0;
  bool any = false;
  if (*p == '+') p++;
  if (*p != 'P' && *p != 'p') return -1;
  for (p++; *p; p++) {
    if (*p >= '0' && *p <= '9') { v = v * 10 + *p - '0'; if (v > 10000000) return -1; continue; }
    int u = *p == 'W' ? 604800 : *p == 'D' ? 86400 : *p == 'H' ? 3600 : *p == 'M' ? 60 : *p == 'S' ? 1 : 0;
    if (!u && *p != 'T') return -1;
    tot += v * u;
    any |= u != 0;
    v = 0;
    if (tot > 4000LL * 86400) return -1;
  }
  return any ? tot : -1;
}
static int weekday(const char *p) {                    /* 0 = lunedi' */
  static const char *const w[] = {"MO", "TU", "WE", "TH", "FR", "SA", "SU"};
  for (int i = 0; i < 7; i++) if (kd_ieqn(p, w[i], 2)) return i;
  return -1;
}
static int wd_of(int day) { return (int)(((day + 3) % 7 + 7) % 7); }
static bool sint(const char **p, int *v) {
  bool neg = **p == '-';
  int n = 0, x = 0;
  if (**p == '-' || **p == '+') (*p)++;
  while (**p >= '0' && **p <= '9' && n < 7) { x = x * 10 + *(*p)++ - '0'; n++; }
  *v = neg ? -x : x;
  return n > 0;
}
static void parse_rule(const char *s, zone z, rule *r) {
  memset(r, 0, sizeof *r);
  r->interval = 1;
  while (*s) {
    const char *e = s + strcspn(s, ";"), *v = memchr(s, '=', (size_t)(e - s));
    if (v) {
      size_t k = (size_t)(v - s);
      v++;
#define KEY(x) (k == sizeof x - 1 && kd_ieqn(s, x, k))
      if (KEY("FREQ")) {
        size_t n = (size_t)(e - v);
        r->freq = n == 5 && kd_ieqn(v, "DAILY", 5) ? FR_DAILY : n == 6 && kd_ieqn(v, "WEEKLY", 6) ? FR_WEEKLY : n == 7 && kd_ieqn(v, "MONTHLY", 7) ? FR_MONTHLY : n == 6 && kd_ieqn(v, "YEARLY", 6) ? FR_YEARLY : FR_NONE;
      } else if (KEY("INTERVAL")) { if (!sint(&v, &r->interval) || r->interval < 1) r->unsupported = true; }
      else if (KEY("COUNT")) { if (!sint(&v, &r->count) || r->count < 1) r->unsupported = true; }
      else if (KEY("WKST")) { int w = weekday(v); r->wkst = w < 0 ? 0 : w; }
      else if (KEY("UNTIL")) { r->until = parse_stamp(v, (size_t)(e - v), z); r->has_until = r->until.ok; if (!r->until.ok) r->unsupported = true; }
      else if (KEY("BYDAY") || KEY("BYMONTHDAY") || KEY("BYMONTH") || KEY("BYSETPOS")) {
        bool day = KEY("BYDAY"), md = KEY("BYMONTHDAY"), mo = KEY("BYMONTH");
        while (v < e) {
          int x = 0;
          bool have = sint(&v, &x), good = false;
          if (day) {
            int w = e - v >= 2 ? weekday(v) : -1;
            if (w >= 0 && !have) { r->bydaymask |= (uint8_t)(1 << w); good = true; }
            else if (w >= 0 && x && x >= -53 && x <= 53 && r->nn < 16) { r->nday[r->nn].n = (int8_t)x; r->nday[r->nn++].wd = (int8_t)w; good = true; }
            v += 2;
          } else if (have && md && x && x >= -31 && x <= 31) { if (x > 0) r->mdpos |= 1u << x; else r->mdneg |= 1u << -x; good = true; }
          else if (have && mo && x >= 1 && x <= 12) { r->bymonth |= 1u << x; good = true; }
          else if (have && !md && !mo && x && r->npos < 8) { r->setpos[r->npos++] = x; good = true; }
          if (!good || (v < e && *v != ',')) { r->unsupported = true; break; }
          v++;
        }
      } else r->unsupported = true;                    /* BYWEEKNO, BYYEARDAY, BYHOUR...: solo la prima data */
#undef KEY
    }
    s = *e ? e + 1 : e;
  }
  if (!r->freq) r->unsupported = true;
}
static int month_len(int y, int m) { return kd_days_from_civil(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - kd_days_from_civil(y, m, 1); }
/* il giorno d soddisfa la regola? (BYSETPOS escluso) */
static bool match(const rule *r, int d0, int d) {
  int y0, m0, g0, y, m, g;
  kd_civil_from_days(d, &y, &m, &g);
  kd_civil_from_days(d0, &y0, &m0, &g0);
  int wd = wd_of(d);
  bool bd = r->bydaymask || r->nn, bm = r->mdpos || r->mdneg;
  if (r->freq == FR_DAILY) { if ((d - d0) % r->interval) return false; }
  else if (r->freq == FR_WEEKLY) {
    int a = d0 - (wd_of(d0) - r->wkst + 7) % 7, b = d - (wd - r->wkst + 7) % 7;
    if ((b - a) / 7 % r->interval) return false;
    if (!bd && wd != wd_of(d0)) return false;
  } else if (r->freq == FR_MONTHLY) {
    if (((y - y0) * 12 + m - m0) % r->interval) return false;
    if (!bd && !bm && g != g0) return false;
  } else {
    if ((y - y0) % r->interval) return false;
    if (!bd && !bm && (g != g0 || (!r->bymonth && m != m0))) return false;
  }
  if (r->bymonth && !(r->bymonth >> m & 1)) return false;
  int ml = month_len(y, m);
  if (bm && !(r->mdpos >> g & 1) && !(r->mdneg >> (ml - g + 1) & 1)) return false;
  if (bd && !(r->bydaymask >> wd & 1)) {
    bool ok = false, year = r->freq == FR_YEARLY && !r->bymonth;
    int pos = year ? d - kd_days_from_civil(y, 1, 1) : g - 1, len = year ? kd_days_from_civil(y + 1, 1, 1) - kd_days_from_civil(y, 1, 1) : ml;
    for (int i = 0; i < r->nn; i++)
      if (r->nday[i].wd == wd && (r->freq < FR_MONTHLY || r->nday[i].n == pos / 7 + 1 || r->nday[i].n == -((len - 1 - pos) / 7 + 1))) ok = true;
    if (!ok) return false;
  }
  return true;
}
static bool setpos_ok(const rule *r, int d0, int d, long *budget) {
  if (!r->npos || r->freq == FR_DAILY) return true;
  int y, m, g, a, b;
  kd_civil_from_days(d, &y, &m, &g);
  if (r->freq == FR_WEEKLY) { a = d - (wd_of(d) - r->wkst + 7) % 7; b = a + 7; }
  else if (r->freq == FR_MONTHLY) { a = d - g + 1; b = a + month_len(y, m); }
  else { a = kd_days_from_civil(y, 1, 1); b = kd_days_from_civil(y + 1, 1, 1); }
  int before = 0, tot = 0;
  for (int i = a; i < b; i++) if (match(r, d0, i)) { tot++; if (i <= d) before++; }
  *budget -= b - a;
  for (int i = 0; i < r->npos; i++) if (r->setpos[i] == before || r->setpos[i] == before - tot - 1) return true;
  return false;
}

/* srotola le righe piegate (CRLF + spazio) e termina ogni riga con NUL; ritorna la fine */
static char *unfold(const char *s, char *b) {
  char *o = b;
  while (*s) {
    if (*s == '\r' || *s == '\n') {
      const char *e = s + 1 + (*s == '\r' && s[1] == '\n');
      if (*e == ' ' || *e == '\t') { s = e + 1; continue; }
      *o++ = 0;
      s = e;
    } else *o++ = *s++;
  }
  *o++ = 0;
  return o;
}
static void unescape(const char *s, char *out, size_t cap) {  /* \n \, \; \\ */
  char t[1024];
  size_t o = 0;
  for (; *s && o < sizeof t - 1; s++) {
    if (*s == '\\' && s[1]) { s++; t[o++] = *s == 'n' || *s == 'N' ? '\n' : *s; }
    else t[o++] = *s;
  }
  if (cap == sizeof t) { memcpy(out, t, o); out[o] = 0; }     /* descrizione: conserva gli a capo per la riga Kobo: */
  else kd_utf8_clean(out, cap, t, o);
}
static bool add_ex(store *s, stamp x) {
  if (s->nex == s->capex) {
    int c = s->capex ? s->capex * 2 : 64;
    stamp *p = realloc(s->ex, (size_t)c * sizeof *p);
    if (!p) return false;
    s->ex = p; s->capex = c;
  }
  s->ex[s->nex++] = x;
  return true;
}
static bool add_ev(store *s, const event *e) {
  if (s->n == s->cap) {
    int c = s->cap ? s->cap * 2 : 64;
    event *p = realloc(s->ev, (size_t)c * sizeof *p);
    if (!p) return false;
    s->ev = p; s->cap = c;
  }
  s->ev[s->n++] = *e;
  return true;
}
static int ovr_cmp(const void *a, const void *b) {
  const ovr *x = a, *y = b;
  int c = strcmp(x->uid, y->uid);
  return c ? c : x->key < y->key ? -1 : x->key > y->key;
}

typedef struct { kd_item *out; int max, n, from, to; kd_cat cat; } sink;
/* un'istanza, gia' in ora di Roma */
static void emit(sink *k, const event *e, int64_t t, int64_t dur, bool date) {
  int d0 = (int)fdiv(t, 86400), days = 1, a = kd_ymd_to_days(k->from), b = kd_ymd_to_days(k->to);
  if (date) days = (int)((dur + 86399) / 86400);
  else if (dur >= 86400) days = (int)(fdiv(t + dur - 5 * 3600 - 1, 86400) - d0 + 1);  /* oltre 24 ore: anche i giorni seguenti */
  if (days < 1) days = 1;
  if (d0 > b + 1 || d0 + days <= a) return;
  kd_item it;
  memset(&it, 0, sizeof it);
  it.cat = k->cat;
  char s[640];
  unescape(e->summary, s, sizeof s);
  if (k->cat == CAT_FOTO || k->cat == CAT_VIDEO) {
    char d[1024];
    unescape(e->desc, d, sizeof d);
    kd_brief(s, d, it.title, sizeof it.title);
  } else kd_utf8_clean(it.title, sizeof it.title, s, strlen(s));
  if (!it.title[0]) strcpy(it.title, "Senza titolo");
  for (int i = d0 < a ? a - d0 : 0; i < days && d0 + i <= b + 1; i++) {
    kd_item x = it;
    x.date = kd_days_to_ymd(d0 + i);
    if (!date && i == 0) {
      int r = (int)(t - d0 * 86400LL);
      snprintf(x.time, sizeof x.time, "%02d:%02d", r / 3600 % 24, r / 60 % 60);
    }
    kd_normalize(&x);
    if (x.date >= k->from && x.date <= k->to) kd_push(k->out, k->max, &k->n, &x);
  }
}
static void expand(sink *k, const store *s, const event *e, const ovr *ov, int nov, long *budget) {
  zone z = e->start.z;
  bool date = e->start.date;
  int64_t dur = e->dur;
  if (e->end.ok) dur = to_rome(e->end.t, e->end.z, e->end.date) - to_rome(e->start.t, z, date);
  if (dur < 0) dur = 0;
  if (dur > 4000LL * 86400) dur = 4000LL * 86400;
  rule r;
  bool rec = false;
  if (e->rrule && !e->recid.ok) { parse_rule(e->rrule, z, &r); rec = !r.unsupported; }
  int d0 = (int)fdiv(e->start.t, 86400), tod = (int)(e->start.t - d0 * 86400LL);
  int lo = kd_ymd_to_days(k->from) - (int)(dur / 86400) - 2, hi = kd_ymd_to_days(k->to) + 2;
  int64_t until = rec && r.has_until ? to_rome(r.until.t, r.until.z, r.until.date) : 0;
  int cnt = 0, d = d0;
  if (rec && !r.count && lo > d0) d = lo;              /* senza COUNT non serve contare dall'inizio */
  for (; d <= hi; d++) {
    if (d != d0) {
      if (!rec || --*budget < 0) return;
      if (!match(&r, d0, d) || !setpos_ok(&r, d0, d, budget)) continue;
    }
    if (rec && r.count && ++cnt > r.count) return;
    int64_t w = d * 86400LL + tod, t = to_rome(w, z, date);
    if (rec && r.has_until && d != d0) {
      if (r.until.date || date ? fdiv(date ? w : t, 86400) > fdiv(until, 86400) : t > until) return;
    }
    if (d < lo) continue;
    bool skip = false;
    for (int i = 0; i < e->exn && !skip; i++) {
      const stamp *x = &s->ex[e->ex0 + i];
      skip = x->date || date ? fdiv(x->t, 86400) == d : to_rome(x->t, x->z, false) == t;
    }
    if (!e->recid.ok && nov && !skip) {
      ovr q = {e->uid, date ? w : t, false}, day = {e->uid, d * 86400LL, false};
      skip = bsearch(&q, ov, (size_t)nov, sizeof q, ovr_cmp) != NULL;
      if (!skip && !date) { const ovr *f = bsearch(&day, ov, (size_t)nov, sizeof q, ovr_cmp); skip = f && f->date; }
    }
    if (!skip) emit(k, e, t, dur, date);
  }
}
/* Ritorna il numero di elementi (>=0) o -1 se il testo non e' un calendario. from/to compresi, AAAAMMGG. */
int kd_parse_ics(const char *ics, kd_cat cat, int from, int to, kd_item *out, int max) {
  if (!ics || !kd_date_ok(from / 10000, from / 100 % 100, from % 100) || !kd_date_ok(to / 10000, to / 100 % 100, to % 100)) return -1;
  if (to < from) return 0;
  if (kd_ymd_to_days(to) - kd_ymd_to_days(from) > 800) to = kd_ymd_add(from, 800);
  size_t len = strlen(ics);
  char *b = malloc(len + 2);
  if (!b) return -1;
  char *end = unfold(ics, b);
  store s = {0};
  sink k = {out, max, 0, from, to, cat};
  event e;
  bool cal = false, oom = false, in_ev = false;
  int depth = 0;                                       /* blocchi annidati dentro VEVENT (VALARM...) */
  memset(&e, 0, sizeof e);
  for (char *p = b, *nx; p < end && !oom; p = nx) {
    nx = p + strlen(p) + 1;
    if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    char *v = p;                                       /* fine nome e parametri: primo ':' fuori dalle virgolette */
    for (bool q = false; *v && (q || *v != ':'); v++) if (*v == '"') q = !q;
    if (!*v) continue;
    *v++ = 0;
    size_t nl = strcspn(p, ";");
    char *par = p[nl] ? p + nl + 1 : p + nl;
    p[nl] = 0;
    for (size_t l = strlen(v); l && (v[l - 1] == ' ' || v[l - 1] == '\t'); ) v[--l] = 0;
    if (kd_ieq(p, "BEGIN")) {
      if (kd_ieq(v, "VCALENDAR")) cal = true;
      if (in_ev) depth++;
      else if (kd_ieq(v, "VEVENT") && cal) { in_ev = true; depth = 0; memset(&e, 0, sizeof e); e.uid = e.summary = e.desc = ""; e.dur = -1; e.ex0 = s.nex; }
      continue;
    }
    if (kd_ieq(p, "END")) {
      if (in_ev && depth > 0) depth--;
      else if (in_ev && kd_ieq(v, "VEVENT")) {
        in_ev = false;
        if (e.dur < 0) e.dur = e.start.date ? 86400 : 0;
        e.exn = s.nex - e.ex0;
        if (e.start.ok) oom = !add_ev(&s, &e);
      }
      continue;
    }
    if (!in_ev || depth) continue;
    zone z = ROME;
    bool start = kd_ieq(p, "DTSTART"), fin = kd_ieq(p, "DTEND"), rid = kd_ieq(p, "RECURRENCE-ID"), ex = kd_ieq(p, "EXDATE");
    if (start || fin || rid || ex) {
      for (char *q = par; *q;) {                       /* TZID=...; anche fra virgolette */
        char *qe = q;
        for (bool in = false; *qe && (in || *qe != ';'); qe++) if (*qe == '"') in = !in;
        if (kd_ieqn(q, "TZID=", 5)) {
          char *a = q + 5, *z2 = qe;
          if (*a == '"') a++;
          if (z2 > a && z2[-1] == '"') z2--;
          z = find_zone(a, (size_t)(z2 - a));
        }
        q = *qe ? qe + 1 : qe;
      }
      if (start) e.start = parse_stamp(v, strlen(v), z);
      else if (fin) e.end = parse_stamp(v, strlen(v), z);
      else if (rid) e.recid = parse_stamp(v, strlen(v), z);
      else for (char *q = v; *q;) {
        size_t l = strcspn(q, ",");
        stamp x = parse_stamp(q, l, z);
        if (x.ok && !add_ex(&s, x)) oom = true;
        q += l + (q[l] == ',');
      }
    } else if (kd_ieq(p, "UID")) e.uid = v;
    else if (kd_ieq(p, "SUMMARY")) e.summary = v;
    else if (kd_ieq(p, "DESCRIPTION")) e.desc = v;
    else if (kd_ieq(p, "RRULE")) e.rrule = v;
    else if (kd_ieq(p, "DURATION")) e.dur = parse_duration(v);
    else if (kd_ieq(p, "STATUS")) e.cancelled = kd_ieq(v, "CANCELLED");
  }
  int nov = 0;
  ovr *ov = s.n ? malloc((size_t)s.n * sizeof *ov) : NULL;
  if (s.n && !ov) oom = true;
  if (!oom) {
    for (int i = 0; i < s.n; i++) {
      const event *x = &s.ev[i];
      if (x->recid.ok && *x->uid) ov[nov++] = (ovr){x->uid, to_rome(x->recid.t, x->recid.z, x->recid.date), x->recid.date};
    }
    if (nov) qsort(ov, (size_t)nov, sizeof *ov, ovr_cmp);
    long budget = 6000000;                             /* giorni esaminati in tutto: nessun ciclo infinito */
    for (int i = 0; i < s.n; i++) if (!s.ev[i].cancelled) expand(&k, &s, &s.ev[i], ov, nov, &budget);
  }
  free(ov);
  free(s.ev);
  free(s.ex);
  free(b);
  return !cal || oom ? -1 : k.n;
}
