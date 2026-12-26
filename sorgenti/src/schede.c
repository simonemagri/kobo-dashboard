#include "schede.h"
#include "textutil.h"
#include "../third_party/cJSON/cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
bool sk_e_scheda(const char *t) { return kd_ieqn(t, "Kobo scheda:", 12); }
static bool id_ok(const char *s) {
  size_t n = strlen(s);
  if (!n || n > 40) return false;
  for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '-' || *s == '_')) return false;
  return true;
}
bool sk_leggi_testa(const char *f, sk_testa *t, const char **testo) {
  memset(t, 0, sizeof *t);
  while (*f == ' ' || *f == '\n' || *f == '\r' || *f == '\t') f++;
  size_t n = strcspn(f, "\r\n");
  cJSON *o = *f == '{' && n < 2000 ? cJSON_ParseWithLength(f, n) : NULL;
  const cJSON *i = cJSON_GetObjectItemCaseSensitive(o, "id"), *m = cJSON_GetObjectItemCaseSensitive(o, "materia"), *k = cJSON_GetObjectItemCaseSensitive(o, "titolo"),
              *p = cJSON_GetObjectItemCaseSensitive(o, "parte"), *q = cJSON_GetObjectItemCaseSensitive(o, "parti"), *w = cJSON_GetObjectItemCaseSensitive(o, "inviata");
  bool ok = cJSON_IsString(i) && id_ok(i->valuestring) && cJSON_IsString(k);
  if (ok) {
    strcpy(t->id, i->valuestring);
    kd_utf8_clean(t->titolo, sizeof t->titolo, k->valuestring, strlen(k->valuestring));
    if (cJSON_IsString(m)) kd_utf8_clean(t->materia, sizeof t->materia, m->valuestring, strlen(m->valuestring));
    if (!t->materia[0]) strcpy(t->materia, "Altro");
    if (!t->titolo[0]) strcpy(t->titolo, "Senza titolo");
    t->parte = cJSON_IsNumber(p) ? p->valueint : 1;
    t->parti = cJSON_IsNumber(q) ? q->valueint : 1;
    t->inviata = cJSON_IsNumber(w) && w->valuedouble > 0 && w->valuedouble < 9e15 ? (int64_t)w->valuedouble : 0;
    ok = t->parti >= 1 && t->parti <= 32 && t->parte >= 1 && t->parte <= t->parti;
  }
  cJSON_Delete(o);
  if (testo) { f += n; if (*f == '\r') f++; if (*f == '\n') f++; *testo = f; }
  return ok;
}
void sk_aggiungi(sk_raccolta *r, const char *attivita, const char *d) {
  sk_testa t; const char *x;
  if (r->n >= SK_PEZZI || strlen(attivita) >= sizeof r->p[0].attivita || !sk_leggi_testa(d, &t, &x)) return;
  char *c = strdup(x);
  if (!c) return;
  sk_pezzo *p = &r->p[r->n++];
  p->t = t; p->testo = c; strcpy(p->attivita, attivita);
}
void sk_vuota(sk_raccolta *r) { for (int i = 0; i < r->n; i++) free(r->p[i].testo); memset(r, 0, sizeof *r); }
char *sk_unisci(const sk_raccolta *r, const char *id, sk_testa *t) {
  int meglio = -1;
  for (int i = 0; i < r->n; i++) {
    const sk_testa *a = &r->p[i].t;
    if (strcmp(a->id, id) || (meglio >= 0 && a->inviata <= r->p[meglio].t.inviata)) continue;
    int c = 0;
    for (int k = 1; k <= a->parti; k++) for (int j = 0; j < r->n; j++) if (!strcmp(r->p[j].t.id, id) && r->p[j].t.inviata == a->inviata && r->p[j].t.parti == a->parti && r->p[j].t.parte == k) { c++; break; }
    if (c == a->parti) meglio = i;
  }
  if (meglio < 0) return NULL;
  *t = r->p[meglio].t; t->parte = t->parti = 1;
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "id", t->id); cJSON_AddStringToObject(o, "materia", t->materia); cJSON_AddStringToObject(o, "titolo", t->titolo); cJSON_AddNumberToObject(o, "inviata", (double)t->inviata);
  char *h = cJSON_PrintUnformatted(o), *f = NULL;
  cJSON_Delete(o);
  size_t n = h ? strlen(h) + 2 : 0;
  const int parti = r->p[meglio].t.parti;
  for (int giro = 0; h && giro < 2; giro++) {
    size_t k = 0;
    if (giro) { if (n > SK_BYTE || !(f = malloc(n + 1))) break; k = (size_t)sprintf(f, "%s\n", h); }
    for (int q = 1; q <= parti; q++) for (int j = 0; j < r->n; j++) {
      const sk_pezzo *p = &r->p[j];
      if (strcmp(p->t.id, id) || p->t.inviata != t->inviata || p->t.parti != parti || p->t.parte != q) continue;
      size_t l = strlen(p->testo);
      while (l && (p->testo[l - 1] == '\n' || p->testo[l - 1] == '\r')) l--;
      if (giro) { memcpy(f + k, p->testo, l); k += l; f[k++] = '\n'; f[k] = 0; } else n += l + 1;
      break;                                             /* un pezzo doppio vale una volta */
    }
  }
  cJSON_free(h);
  return f;
}
/* ---- Wi-Fi ---- */
int sk_reti(const char *t, kd_rete *out, int max) {
  int n = 0, liv[32];
  if (max > 32) max = 32;
  for (const char *p = t; *p;) {
    size_t l = strcspn(p, "\n");
    char r[300]; snprintf(r, sizeof r, "%.*s", (int)(l < 299 ? l : 299), p);
    p += l; if (*p) p++;
    char *c[5]; int k = 0; c[k++] = r;
    for (char *q = r; *q && k < 5; q++) if (*q == '\t') { *q = 0; c[k++] = q + 1; }
    if (k < 5 || strlen(c[0]) != 17) continue;
    int f = atoi(c[1]), s = atoi(c[2]);
    if (f < 2400 || f > 2500) continue;
    char nome[33]; size_t m = 0;                          /* nomi con accenti: \xc3\xa8 */
    for (char *q = c[4]; *q && *q != '\r'; q++) {
      if (m >= 32) break;
      unsigned v;
      if (q[0] == '\\' && q[1] == 'x' && sscanf(q + 2, "%2x", &v) == 1 && q[3]) { nome[m++] = (char)v; q += 3; }
      else if (q[0] == '\\' && (q[1] == '\\' || q[1] == '"')) nome[m++] = *++q;
      else nome[m++] = *q;
    }
    nome[m] = 0;
    if (!nome[0]) continue;
    if (s >= 0) s = s > 100 ? s - 256 : s / 2 - 100;      /* driver che danno una percentuale o un numero senza segno */
    kd_rete e; memset(&e, 0, sizeof e);
    strcpy(e.nome, nome); e.segnale = s >= -62 ? 3 : s >= -76 ? 2 : 1;
    e.chiusa = strstr(c[3], "WPA") || strstr(c[3], "WEP") || strstr(c[3], "RSN"); e.azienda = e.chiusa && !strstr(c[3], "PSK");
    int i = 0;
    while (i < n && strcmp(out[i].nome, nome)) i++;
    if (i < n) { if (s <= liv[i]) continue; memmove(&out[i], &out[i + 1], (size_t)(n - i - 1) * sizeof *out); memmove(&liv[i], &liv[i + 1], (size_t)(n - i - 1) * sizeof *liv); n--; }
    for (i = n; i > 0 && liv[i - 1] < s; i--) ;
    if (i >= max) continue;
    if (n == max) n--;
    memmove(&out[i + 1], &out[i], (size_t)(n - i) * sizeof *out); memmove(&liv[i + 1], &liv[i], (size_t)(n - i) * sizeof *liv);
    out[i] = e; liv[i] = s; n++;
  }
  return n;
}
