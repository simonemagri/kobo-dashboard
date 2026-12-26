#include "modif.h"
#include "textutil.h"
#include "../third_party/cJSON/cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint32_t crc(const void *p, size_t n) {
  const uint8_t *b = p; uint32_t c = ~0u;
  while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); }
  return ~c;
}
static bool loc(const char *id) { return !strncmp(id, MOD_LOC, sizeof MOD_LOC - 1); }
static void vuota(modif *m) { memset(m, 0, sizeof *m); memcpy(m->magia, "KDM1", 4); m->dim = sizeof *m; }
static void via(modif *m, int i) { memmove(&m->v[i], &m->v[i + 1], (size_t)(--m->n - i) * sizeof m->v[0]); memset(&m->v[m->n], 0, sizeof m->v[0]); }
#define FINE(a) (a)[sizeof(a) - 1] = 0
void mod_avvio(modif *m, const void *file, size_t n) {
  vuota(m);
  if (!file || n != sizeof *m) return;
  memcpy(m, file, n);
  if (memcmp(m->magia, "KDM1", 4) || m->dim != sizeof *m || m->crc != crc(m, offsetof(modif, crc)) || m->n < 0 || m->n > MOD_MAX) { vuota(m); return; }
  for (int i = 0; i < m->n; i++) {
    mod_voce *v = &m->v[i];
    FINE(v->id); FINE(v->titolo); FINE(v->prima); FINE(v->ora); FINE(v->dove); FINE(v->paga); FINE(v->note);
    if (v->stato == MOD_INVIO) { v->stato = MOD_ATTESA; v->forse = 1; }
  }
}
static void unisci(mod_voce *a, const mod_voce *b) {
  if (b->campi & M_TITOLO) strcpy(a->titolo, b->titolo);          /* "prima" resta quello di partenza */
  if (b->campi & M_TITOLO && !(a->campi & M_TITOLO)) strcpy(a->prima, b->prima);
  if (b->campi & M_DATA) { a->data = b->data; strcpy(a->ora, b->ora); }
  if (b->campi & M_CAT) a->cat = b->cat;
  if (b->campi & M_DOVE) strcpy(a->dove, b->dove);
  if (b->campi & M_PAGA) strcpy(a->paga, b->paga);
  if (b->campi & M_NOTE) strcpy(a->note, b->note);
  a->campi |= b->campi;
}
bool mod_metti(modif *m, const mod_voce *v) {
  if (v->id[0]) for (int i = 0; i < m->n; i++) if (m->v[i].stato == MOD_ATTESA && !m->v[i].forse && !strcmp(m->v[i].id, v->id)) { unisci(&m->v[i], v); return true; }
  if (m->n >= MOD_MAX) return false;
  mod_voce *a = &m->v[m->n++];
  *a = *v;
  a->stato = MOD_ATTESA; a->forse = 0;
  a->op = v->id[0] ? MOD_CAMBIA : MOD_CREA;
  if (!v->id[0]) { m->seq = (m->seq + 1) & 0xFFFFFF; snprintf(a->id, sizeof a->id, MOD_LOC "%d", (int)m->seq); }
  return true;
}
/* si puo' mandare: la modifica di una voce non ancora creata, o gia' in volo, aspetta */
static bool pronta(const modif *m, int i) {
  const mod_voce *v = &m->v[i];
  if (v->stato != MOD_ATTESA || (v->op == MOD_CAMBIA && loc(v->id))) return false;
  for (int j = 0; j < m->n; j++) if (j != i && !strcmp(m->v[j].id, v->id) && (m->v[j].stato == MOD_INVIO || (j < i && m->v[j].stato == MOD_ATTESA))) return false;
  return true;
}
int mod_attesa(const modif *m) { int n = 0; for (int i = 0; i < m->n; i++) n += pronta(m, i); return n; }
int mod_prendi(modif *m, mod_voce *out, int max) {
  int n = 0;
  for (int i = 0; i < m->n && n < max; i++) if (pronta(m, i)) { m->v[i].stato = MOD_INVIO; out[n++] = m->v[i]; }
  return n;
}
void mod_esito(modif *m, const char *id, int esito, const char *nuovo) {
  char k[40];
  snprintf(k, sizeof k, "%s", id);
  int i = 0;
  while (i < m->n && !(m->v[i].stato == MOD_INVIO && !strcmp(m->v[i].id, k))) i++;
  if (i == m->n) return;
  if (esito == INV_NO) {
    bool creata = m->v[i].op == MOD_CREA;
    via(m, i);
    if (creata) for (int j = 0; j < m->n; j++) if (!strcmp(m->v[j].id, k)) via(m, j--);
    return;
  }
  if (esito != INV_OK) { m->v[i].stato = MOD_ATTESA; if (esito == INV_AMBIGUO) m->v[i].forse = 1; return; }
  m->v[i].stato = MOD_INVIATA;
  if (m->v[i].op == MOD_CREA && nuovo && nuovo[0]) for (int j = 0; j < m->n; j++) if (!strcmp(m->v[j].id, k)) snprintf(m->v[j].id, sizeof m->v[j].id, "%s", nuovo);
}
void mod_pulisci(modif *m) { for (int i = 0; i < m->n; i++) if (m->v[i].stato == MOD_INVIATA) via(m, i--); }
int mod_salva(modif *m, coda_scrivi w) { m->dim = sizeof *m; m->crc = crc(m, offsetof(modif, crc)); return w(m, sizeof *m); }

static void applica(const mod_voce *v, kd_item *t) {
  if (v->campi & M_CAT) {
    t->job = v->cat == CAT_FOTO || v->cat == CAT_VIDEO || v->cat == CAT_LAVORO;
    t->cat = v->cat == CAT_LAVORO ? CAT_NONE : (kd_cat)v->cat;
  }
  if (v->campi & M_TITOLO) { if (t->job) kd_brief(v->titolo, "", t->title, sizeof t->title); else strcpy(t->title, v->titolo); }
  if (v->campi & M_DATA) { t->date = v->data; strcpy(t->time, v->ora); t->sort[0] = 0; }
  if (v->campi & M_DOVE) strcpy(t->dove, v->dove);
  if (v->campi & M_PAGA) strcpy(t->paga, v->paga);
  if (v->campi & M_NOTE) strcpy(t->note, v->note);
  kd_normalize(t);
}
int mod_fondi(const modif *m, kd_item *it, int n, int max) {
  for (int k = 0; k < m->n; k++) {
    const mod_voce *v = &m->v[k];
    int i = 0;
    while (i < n && strcmp(it[i].id, v->id)) i++;
    if (i < n) { applica(v, &it[i]); continue; }
    if (v->op != MOD_CREA) continue;                      /* cancellata altrove */
    kd_item t;
    memset(&t, 0, sizeof t);
    strcpy(t.id, v->id);
    t.cat = CAT_FARE;
    applica(v, &t);
    kd_push(it, max, &n, &t);
  }
  return n;
}

/* ---- verso Todoist ---- */
static void quando(const mod_voce *v, char *o, size_t n) {
  if (!v->data) { snprintf(o, n, "no date"); return; }
  int d = v->data, h = 0, mi = 0;
  bool ora = sscanf(v->ora, "%2d:%2d", &h, &mi) == 2;
  struct tm tm = { .tm_year = d / 10000 - 1900, .tm_mon = d / 100 % 100 - 1, .tm_mday = d % 100 + (ora ? h / 24 : 0), .tm_hour = 12 };
  time_t t = timegm(&tm);                                 /* le 24:30 di sabato sono le 00:30 di domenica */
  gmtime_r(&t, &tm);
  int k = snprintf(o, n, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
  if (ora) snprintf(o + k, n - (size_t)k, " at %02d:%02d", h % 24, mi);
}
static bool chiave(const char *r, size_t n, const char *k) { size_t l = strlen(k); return n >= l && kd_ieqn(r, k, l); }
typedef struct { char *s; size_t n, cap; } testo;
static void riga(testo *t, const char *a, const char *b, size_t nb) {
  size_t na = strlen(a), serve = t->n + na + nb + 3;
  if (serve > t->cap) { char *q = realloc(t->s, serve * 2); if (!q) return; t->s = q; t->cap = serve * 2; }
  if (t->n) t->s[t->n++] = '\n';
  memcpy(t->s + t->n, a, na); t->n += na;
  memcpy(t->s + t->n, b, nb); t->n += nb;
  t->s[t->n] = 0;
}
/* cambia solo le righe toccate dalla tastiera; tutto il resto della descrizione resta com'e' */
static char *descrizione(const char *d, const mod_voce *v, const char *kobo) {
  testo t = { calloc(1, 64), 0, 64 };
  if (!t.s) return NULL;
  bool fd = false, fp = false, fk = false;
  for (const char *p = d; *p;) {
    size_t n = strcspn(p, "\n");
    const char *q = p;
    while (q < p + n && (*q == ' ' || *q == '\t')) q++;
    size_t m = (size_t)(p + n - q);
    bool dv = chiave(q, m, "Luogo:") || chiave(q, m, "Dove:"), pg = chiave(q, m, "Compenso:") || chiave(q, m, "Paga:"), kb = chiave(q, m, "Kobo:"), or = chiave(q, m, "Ora:");
    if (dv && v->campi & M_DOVE) { if (!fd && v->dove[0]) riga(&t, "Luogo: ", v->dove, strlen(v->dove)); fd = true; }
    else if (pg && v->campi & M_PAGA) { if (!fp && v->paga[0]) riga(&t, "Compenso: ", v->paga, strlen(v->paga)); fp = true; }
    else if (kb && kobo) { if (!fk) riga(&t, "Kobo: ", kobo, strlen(kobo)); fk = true; }
    else if (dv || pg || kb || or || !(v->campi & M_NOTE)) riga(&t, "", p, n);
    p += n; if (*p) p++;
  }
  if (kobo && !fk) riga(&t, "Kobo: ", kobo, strlen(kobo));
  if (v->campi & M_DOVE && !fd && v->dove[0]) riga(&t, "Luogo: ", v->dove, strlen(v->dove));
  if (v->campi & M_PAGA && !fp && v->paga[0]) riga(&t, "Compenso: ", v->paga, strlen(v->paga));
  if (v->campi & M_NOTE && v->note[0]) riga(&t, "", v->note, strlen(v->note));
  return t.s;
}
char *mod_json(const mod_voce *v, const char *attivita) {
  cJSON *a = NULL, *o = cJSON_CreateObject();
  const cJSON *l;
  const char *cont = "", *desc = "", *kobo = NULL;
  char nuovo[400], *d = NULL, *out = NULL;
  if (!o) return NULL;
  if (v->op == MOD_CAMBIA) {
    a = attivita ? cJSON_Parse(attivita) : NULL;
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(a, "content"), *e = cJSON_GetObjectItemCaseSensitive(a, "description");
    if (!cJSON_IsString(c)) goto fine;
    cont = c->valuestring;
    if (cJSON_IsString(e)) desc = e->valuestring;
  }
  if (v->campi & M_TITOLO) {
    char pulito[160];
    size_t np = strlen(v->prima), nc = strlen(cont);
    kd_utf8_clean(pulito, sizeof pulito, cont, nc);
    const char *f = cont[0] == '[' ? strstr(cont, "](") : NULL;
    bool job = false;                                    /* un lavoro con il nome accorciato tiene il titolo lungo: cambia la riga "Kobo:" */
    cJSON_ArrayForEach(l, cJSON_GetObjectItemCaseSensitive(a, "labels")) if (cJSON_IsString(l) && kd_ieq(l->valuestring, "lavoro")) job = true;
    if (v->op == MOD_CAMBIA && job && (strcmp(pulito, v->prima) || strstr(desc, "Kobo:"))) kobo = v->titolo;
    else if (f && (size_t)(f - cont) - 1 == np && !strncmp(cont + 1, v->prima, np) && strlen(f) < 200) { snprintf(nuovo, sizeof nuovo, "[%s%s", v->titolo, f); cJSON_AddStringToObject(o, "content", nuovo); }
    else cJSON_AddStringToObject(o, "content", v->titolo);
  }
  if (v->campi & M_CAT) {
    static const char *const VIA[] = { "lavoro", "foto", "video", "scuola", "verifica", "appuntamento", "appuntamenti", "personale" };
    cJSON *n = cJSON_AddArrayToObject(o, "labels");
    cJSON_ArrayForEach(l, cJSON_GetObjectItemCaseSensitive(a, "labels")) {
      if (!cJSON_IsString(l)) continue;
      bool via_ = false;
      for (int i = 0; i < 8; i++) via_ |= kd_ieq(l->valuestring, VIA[i]);
      if (!via_) cJSON_AddItemToArray(n, cJSON_CreateString(l->valuestring));
    }
    if (v->cat == CAT_FOTO || v->cat == CAT_VIDEO || v->cat == CAT_LAVORO) cJSON_AddItemToArray(n, cJSON_CreateString("lavoro"));
    if (v->cat == CAT_FOTO) cJSON_AddItemToArray(n, cJSON_CreateString("foto"));
    if (v->cat == CAT_VIDEO) cJSON_AddItemToArray(n, cJSON_CreateString("video"));
    if (v->cat == CAT_SCUOLA) cJSON_AddItemToArray(n, cJSON_CreateString("scuola"));
  }
  if (v->campi & M_DATA && !(v->op == MOD_CREA && !v->data)) {
    char q[40];
    quando(v, q, sizeof q);
    cJSON_AddStringToObject(o, "due_string", q);
    cJSON_AddStringToObject(o, "due_lang", "en");
  }
  if (kobo || v->campi & (M_DOVE | M_PAGA | M_NOTE)) {
    if (!(d = descrizione(desc, v, kobo))) goto fine;
    cJSON_AddStringToObject(o, "description", d);
  }
  out = cJSON_PrintUnformatted(o);
fine:
  free(d); cJSON_Delete(a); cJSON_Delete(o);
  return out;
}
static bool id_buono(const char *s, size_t len) {
  size_t n = strlen(s);
  if (!n || n >= len) return false;
  for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '_')) return false;
  return true;
}
int mod_id(const char *json, char *id, size_t len) {
  cJSON *a = json ? cJSON_Parse(json) : NULL;
  const cJSON *i = cJSON_GetObjectItemCaseSensitive(a, "id");
  bool ok = cJSON_IsString(i) && id_buono(i->valuestring, len);
  if (ok) strcpy(id, i->valuestring); else id[0] = 0;
  cJSON_Delete(a);
  return ok ? 0 : -1;
}
int mod_trova(const char *json, const mod_voce *v, char *id, size_t len, char *cursor, size_t cur_len) {
  cJSON *a = json ? cJSON_Parse(json) : NULL;
  const cJSON *l = cJSON_GetObjectItemCaseSensitive(a, "results"), *t, *c = cJSON_GetObjectItemCaseSensitive(a, "next_cursor");
  int r = cJSON_IsArray(l) ? 0 : -1;
  cursor[0] = 0;
  if (!r && cJSON_IsString(c)) { if (strlen(c->valuestring) >= cur_len) r = -1; else strcpy(cursor, c->valuestring); }
  if (!r) cJSON_ArrayForEach(t, l) {
    const cJSON *q = cJSON_GetObjectItemCaseSensitive(t, "content"), *i = cJSON_GetObjectItemCaseSensitive(t, "id");
    if (cJSON_IsString(q) && !strcmp(q->valuestring, v->titolo) && cJSON_IsString(i) && id_buono(i->valuestring, len)) { strcpy(id, i->valuestring); r = 1; break; }
  }
  cJSON_Delete(a);
  return r;
}
