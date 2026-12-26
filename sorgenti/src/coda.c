#include "coda.h"
#include <stdio.h>
#include <string.h>

static uint32_t crc(const void *p, size_t n) {
  const uint8_t *b = p; uint32_t c = ~0u;
  while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); }
  return ~c;
}
static void vuota(coda *c) { memset(c, 0, sizeof *c); memcpy(c->magia, "KDS1", 4); c->dim = sizeof *c; }

static int voce_stato(const coda *c, const char *id, int st) { for (int i = 0; i < c->nv; i++) if (c->v[i].stato == st && !strcmp(c->v[i].id, id)) return i; return -1; }
static int fatta(const coda *c, const char *id) { for (int i = 0; i < c->nf; i++) if (!strcmp(c->f[i].id, id)) return i; return -1; }
static void via_voce(coda *c, int i) { memmove(&c->v[i], &c->v[i + 1], (size_t)(--c->nv - i) * sizeof c->v[0]); memset(&c->v[c->nv], 0, sizeof c->v[0]); }
static void via_fatta(coda *c, int i) { memmove(&c->f[i], &c->f[i + 1], (size_t)(--c->nf - i) * sizeof c->f[0]); memset(&c->f[c->nf], 0, sizeof c->f[0]);
  memmove(&c->incerta[i], &c->incerta[i + 1], (size_t)(c->nf - i)); c->incerta[c->nf] = 0; }

void coda_avvio(coda *c, const void *file, size_t n) {
  vuota(c);
  if (file && n == sizeof *c) {
    memcpy(c, file, n);
    bool ok = !memcmp(c->magia, "KDS1", 4) && c->dim == sizeof *c && c->crc == crc(c, offsetof(coda, crc)) &&
              c->nv >= 0 && c->nv <= CODA_MAX && c->nf >= 0 && c->nf <= FATTE_MAX;
    if (!ok) { vuota(c); return; }
  }
  for (int i = 0; i < c->nv; i++) c->v[i].id[sizeof c->v[i].id - 1] = 0;
  for (int i = 0; i < c->nf; i++) {
    kd_item *k = &c->f[i];
    k->id[sizeof k->id - 1] = k->title[sizeof k->title - 1] = k->time[sizeof k->time - 1] = k->sort[sizeof k->sort - 1] = k->phase[sizeof k->phase - 1] = 0;
  }
  /* spento a meta' invio: ripetere una chiusura normale non fa danni, ripetere una ricorrente chiuderebbe anche la volta dopo */
  for (int i = 0; i < c->nv; i++) if (c->v[i].stato == ST_INVIO) { coda_voce v = c->v[i]; int prima = c->nv; coda_esito(c, &v, INV_AMBIGUO); if (c->nv < prima) i--; }
}
void coda_giorno(coda *c, int oggi) {
  if (oggi <= 0 || c->giorno == oggi) return;
  c->giorno = oggi;
  for (int i = 0; i < c->nf; i++) if (!c->f[i].job || c->f[i].date < oggi) { via_fatta(c, i); i--; }   /* un lavoro futuro resta barrato fino al suo giorno */
}
bool coda_tocca(coda *c, const kd_item *it, int oggi) {
  if (!it->id[0] || strlen(it->id) >= sizeof c->v[0].id) return false;
  coda_giorno(c, oggi);
  int f = fatta(c, it->id), a = voce_stato(c, it->id, ST_ATTESA);
  if (it->job) {                                                      /* lavoro: solo un segno sullo schermo, niente a Todoist */
    if (f >= 0) { via_fatta(c, f); return true; }
    if (c->nf >= FATTE_MAX) return false;
    c->f[c->nf] = *it;
    c->incerta[c->nf] = 0;
    c->f[c->nf++].done = true;
    return true;
  }
  if (f < 0) {
    if (c->nf >= FATTE_MAX) return false;
    if (a >= 0 && c->v[a].op == OP_RIAPRI) { if (c->v[a].forse) c->v[a].op = OP_CHIUDI; else via_voce(c, a); }  /* non ancora partita: basta toglierla */
    else if (a < 0) {
      if (c->nv >= CODA_MAX) return false;
      coda_voce *v = &c->v[c->nv++];
      memset(v, 0, sizeof *v);
      strcpy(v->id, it->id);
      v->op = OP_CHIUDI;
      v->ricorrente = it->recurring;
    }
    c->f[c->nf] = *it;
    c->incerta[c->nf] = 0;
    c->f[c->nf++].done = true;
    return true;
  }
  if (c->incerta[f]) return false;
  if (a >= 0 && c->v[a].op == OP_CHIUDI) { if (c->v[a].forse) c->v[a].op = OP_RIAPRI; else via_voce(c, a); via_fatta(c, f); return true; }
  if (c->f[f].recurring || it->recurring) return false;               /* gia' inviata: Todoist l'ha spostata alla prossima volta */
  if (a < 0) {
    if (c->nv >= CODA_MAX) return false;
    coda_voce *v = &c->v[c->nv++];
    memset(v, 0, sizeof *v);
    strcpy(v->id, it->id);
    v->op = OP_RIAPRI;
  }
  via_fatta(c, f);
  return true;
}
/* le voci appena scritte sul Kobo hanno un id provvisorio: la spunta parte quando arriva quello vero */
static bool provv(const char *id) { return !strncmp(id, "loc-", 4); }
int coda_attesa(const coda *c) { int n = 0; for (int i = 0; i < c->nv; i++) n += c->v[i].stato == ST_ATTESA && !provv(c->v[i].id); return n; }
int coda_prendi(coda *c, coda_voce *out, int max) {
  int n = 0;
  for (int i = 0; i < c->nv && n < max; i++) if (c->v[i].stato == ST_ATTESA && !provv(c->v[i].id)) {
    bool in_volo = false;                                             /* stessa attivita' gia' in volo: aspetta il giro dopo */
    for (int j = 0; j < c->nv; j++) if (j != i && c->v[j].stato == ST_INVIO && !strcmp(c->v[j].id, c->v[i].id)) in_volo = true;
    if (in_volo) continue;
    c->v[i].stato = ST_INVIO;
    out[n++] = c->v[i];
  }
  return n;
}
void coda_esito(coda *c, const coda_voce *v, int esito) {
  int i = voce_stato(c, v->id, ST_INVIO);
  if (i < 0) return;
  bool ric = c->v[i].ricorrente;
  int op = c->v[i].op;
  if (esito == INV_OK) { via_voce(c, i); return; }
  if (esito == INV_AMBIGUO && ric) {                                  /* non si ripete: lo decide coda_verifica */
    via_voce(c, i);
    int f = fatta(c, v->id);
    if (f >= 0 && op == OP_CHIUDI) c->incerta[f] = 1;
    return;
  }
  int a = voce_stato(c, v->id, ST_ATTESA);
  if (a >= 0) {                                                       /* nel frattempo l'utente ha cambiato idea */
    bool contraria = c->v[a].op != op;
    if (esito == INV_AMBIGUO || c->v[i].forse) c->v[a].forse = 1;
    else if (contraria) { via_voce(c, a > i ? a : i); via_voce(c, a > i ? i : a); return; }  /* mai eseguita: si annullano */
    via_voce(c, i);                                                   /* vale l'ultima volonta' */
    return;
  }
  c->v[i].stato = ST_ATTESA;
  if (esito == INV_AMBIGUO) c->v[i].forse = 1;
}
bool coda_incerte(const coda *c) { for (int i = 0; i < c->nf; i++) if (c->incerta[i]) return true; return false; }
void coda_verifica(coda *c, const kd_item *it, int n) {
  for (int k = 0; k < c->nf; k++) if (c->incerta[k]) {
    bool ancora = false;                                              /* c'e' ancora con la stessa data: non era passata */
    for (int i = 0; i < n; i++) if (!strcmp(it[i].id, c->f[k].id) && it[i].date == c->f[k].date) ancora = true;
    if (ancora) { via_fatta(c, k); k--; } else c->incerta[k] = 0;
  }
}
int coda_fondi(const coda *c, kd_item *it, int n, int max, int oggi) {
  int n0 = n;
  for (int i = 0; i < n0; i++) {
    it[i].done = false;
  }
  if (oggi <= 0 || c->giorno != oggi) return n;
  for (int k = 0; k < c->nf; k++) {
    const kd_item *f = &c->f[k];
    int i = 0;
    while (i < n0 && !(it[i].id[0] && !strcmp(it[i].id, f->id))) i++;
    bool spostata = i < n0 && f->recurring && it[i].date > oggi && it[i].date != f->date;
    if (i < n0 && !spostata) { it[i].done = true; continue; }
    if (f->job) continue;                                             /* tolto da Todoist: sparisce */
    if (n < max) { it[n] = *f; it[n++].done = true; }
  }
  return n;
}
void coda_rinomina(coda *c, const char *id, const char *nuovo) {
  char k[40];
  snprintf(k, sizeof k, "%s", id);
  for (int i = 0; i < c->nv; i++) if (!strcmp(c->v[i].id, k)) { if (nuovo[0]) snprintf(c->v[i].id, sizeof c->v[i].id, "%s", nuovo); else via_voce(c, i--); }
  for (int i = 0; i < c->nf; i++) if (!strcmp(c->f[i].id, k)) { if (nuovo[0]) snprintf(c->f[i].id, sizeof c->f[i].id, "%s", nuovo); else via_fatta(c, i--); }
}
int coda_salva(coda *c, coda_scrivi w) {
  c->dim = sizeof *c;
  c->crc = crc(c, offsetof(coda, crc));
  return w(c, sizeof *c);
}
