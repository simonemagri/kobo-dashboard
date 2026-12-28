#include "textutil.h"
#include "../third_party/cJSON/cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void kd_config_defaults(kd_config *c) {
  memset(c, 0, sizeof *c);
  strcpy(c->place, "Ferrara");
  c->lat = 44.84;
  c->lon = 11.62;
  c->view = VIEW_GIORNO;
  c->every_min = 60;
  c->text_scale = 1.0;
  c->show_meteo = c->show_lavori = c->show_scuola = c->show_poi = true;
  for (int i = 0; i < 8; i++) c->cat_on[i] = i != CAT_PERSONALE;
  strcpy(c->agg_url, "https://raw.githubusercontent.com/simonemagri/kobo-dashboard/main");
  c->night_from = 1;
  c->night_to = 6;
}

/* numero decimale con punto o virgola, indipendente dalla lingua di sistema */
static bool number(const char *s, double lim, double *out) {
  double v = 0, k = 1;
  int nd = 0;
  bool neg = *s == '-', dot = false;
  if (*s == '-' || *s == '+') s++;
  for (; *s; s++) {
    if ((*s == '.' || *s == ',') && !dot) { dot = true; continue; }
    if (*s < '0' || *s > '9' || ++nd > 15) return false;
    if (dot) v += (*s - '0') * (k /= 10); else v = v * 10 + (*s - '0');
  }
  if (!nd || v > lim) return false;
  *out = neg ? -v : v;
  return true;
}
static bool printable(const char *s) {                 /* niente spazi o controlli: finira' in un'intestazione HTTP */
  for (; *s; s++) if ((unsigned char)*s <= 32 || (unsigned char)*s > 126) return false;
  return true;
}

/* 0 ok; -1 file illeggibile; -2 file troppo grande o UTF-16; -3 nome Wi-Fi, password o token non validi (il resto e' applicato) */
int kd_config_load(kd_config *c, const char *path) {
  enum { MAX = 65536 };
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  char *b = malloc(MAX + 1);
  if (!b) { fclose(f); return -1; }
  size_t n = fread(b, 1, MAX + 1, f);
  int bad = ferror(f);
  fclose(f);
  int rc = 0;
  if (bad) rc = -1;
  else if (n > MAX || (n >= 2 && (!memcmp(b, "\xFF\xFE", 2) || !memcmp(b, "\xFE\xFF", 2)))) rc = -2;
  if (rc) { memset(b, 0, MAX + 1); free(b); return rc; }
  b[n] = 0;
  static const struct { const char *key; kd_cat cat; } cals[4] = {
    {"CALENDARIO_FOTO", CAT_FOTO}, {"CALENDARIO_VIDEO", CAT_VIDEO}, {"CALENDARIO_APPUNTAMENTI", CAT_APPUNTAMENTI}, {"CALENDARIO_LAVORO", CAT_LAVORO}};
  const char *url[4] = {0};
  bool seen_cal = false;
  char *p = b, *end = b + n;
  if (n >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
  while (p < end) {
    char *e = p;
    while (e < end && *e && *e != '\n' && *e != '\r') e++;
    char *next = e + 1, *k = p, *eq;
    *e = 0;                                            /* e <= end: c'e' posto per il NUL */
    p = next;
    while (*k == ' ' || *k == '\t') k++;
    if (*k == '#' || !(eq = strchr(k, '='))) continue;
    char *ke = eq, *v = eq + 1, *ve = e;
    while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
    *ke = 0;
    while (*v == ' ' || *v == '\t') v++;
    while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t')) ve--;
    *ve = 0;
    size_t l = (size_t)(ve - v);
    if (kd_ieq(k, "WIFI_NOME")) {
      if (l > 32) { rc = -3; l = 0; }
      memcpy(c->wifi_ssid, v, l); c->wifi_ssid[l] = 0;
    } else if (kd_ieq(k, "WIFI_PASSWORD")) {
      if (l && (l < 8 || l > 64)) { rc = -3; l = 0; }  /* WPA: 8-63 caratteri oppure 64 esadecimali */
      memcpy(c->wifi_pass, v, l); c->wifi_pass[l] = 0;
    } else if (kd_ieq(k, "TODOIST_TOKEN")) {
      if (l >= sizeof c->token || !printable(v)) { rc = -3; l = 0; }
      memcpy(c->token, v, l); c->token[l] = 0;
    } else if (kd_ieq(k, "AGGIORNAMENTI")) {
      c->agg_url[0] = 0;                               /* "no" o indirizzo non valido = mai */
      if (l < sizeof c->agg_url && printable(v) && kd_ieqn(v, "https://", 8)) strcpy(c->agg_url, v);
    } else if (kd_ieq(k, "TOCCO")) {
      c->touch_mode = kd_ieq(v, "specchiaX") ? 1 : kd_ieq(v, "specchiaY") ? 2 : kd_ieq(v, "ruota") ? 3 : 0;
    } else if (kd_ieq(k, "CITTA")) {
      char t[sizeof c->place];
      kd_utf8_clean(t, sizeof t, v, l);
      if (t[0]) strcpy(c->place, t);
    } else if (kd_ieq(k, "LAT")) number(v, 90, &c->lat);
    else if (kd_ieq(k, "LON")) number(v, 180, &c->lon);
    else for (int i = 0; i < 4; i++) if (kd_ieq(k, cals[i].key)) {
      seen_cal = true;
      url[i] = l < sizeof c->ics_url[0] && printable(v) && (kd_ieqn(v, "https://", 8) || kd_ieqn(v, "webcal://", 9)) ? v : NULL;
    }
  }
  if (seen_cal) {
    c->n_ics = 0;
    memset(c->ics_url, 0, sizeof c->ics_url);
    for (int i = 0; i < 4; i++) if (url[i]) {
      strcpy(c->ics_url[c->n_ics], url[i]);
      c->ics_cat[c->n_ics++] = cals[i].cat;
    }
  }
  memset(b, 0, MAX + 1);
  __asm__ volatile("" : : "r"(b) : "memory");          /* la pulizia non deve essere eliminata dal compilatore */
  free(b);
  return rc;
}

static bool num(const cJSON *j, double *v) {           /* numero JSON, o stringa numerica come nell'anteprima */
  if (cJSON_IsNumber(j)) { *v = j->valuedouble; return isfinite(*v); }
  return cJSON_IsString(j) && strlen(j->valuestring) < 12 && number(j->valuestring, 1e6, v);
}
static bool integer(const cJSON *j, int lo, int hi, int *out) {
  double v;
  if (!num(j, &v) || v != floor(v) || v < lo || v > hi) return false;
  *out = (int)v;
  return true;
}
/* 0 ok, -1 JSON non valido, -2 valore non ammesso. In caso d'errore c resta intatta. Chiavi ignote ignorate. */
int kd_config_apply_json(kd_config *c, const char *json) {
  if (!json) return -1;
  cJSON *r = cJSON_ParseWithOpts(json, NULL, 1);
  if (!cJSON_IsObject(r)) { cJSON_Delete(r); return -1; }
  static const char *const views[] = {"giorno", "lista", "settimana", "lavori", "mese"};
  static const char *const cats[] = {"", "c_foto", "c_video", "c_appuntamenti", "c_lavoro", "c_personale", "c_scuola", "c_fare"};
  kd_config t = *c;
  bool ok = true;
  for (const cJSON *j = r->child; j && ok; j = j->next) {
    const char *k = j->string ? j->string : "";
    bool *flag = !strcmp(k, "meteo") ? &t.show_meteo : !strcmp(k, "lavori") ? &t.show_lavori :
                 !strcmp(k, "scuola") || !strcmp(k, "verifiche") ? &t.show_scuola : !strcmp(k, "poi") ? &t.show_poi : NULL;
    for (int i = 1; i < 8; i++) if (!strcmp(k, cats[i])) flag = &t.cat_on[i];
    double v;
    if (flag) { ok = cJSON_IsBool(j); *flag = cJSON_IsTrue(j); }
    else if (!strcmp(k, "view")) {
      ok = false;
      for (int i = 0; i < 5; i++) if (cJSON_IsString(j) && !strcmp(j->valuestring, views[i])) { t.view = (kd_view)i; ok = true; }
    } else if (!strcmp(k, "assistenza")) { ok = cJSON_IsBool(j); if (ok) t.assistenza = cJSON_IsTrue(j);
    } else if (!strcmp(k, "citta")) { ok = cJSON_IsString(j); if (ok) { char n[sizeof t.place]; kd_utf8_clean(n, sizeof n, j->valuestring, strlen(j->valuestring)); if (n[0]) strcpy(t.place, n); } }
    else if (!strcmp(k, "lat")) { ok = cJSON_IsNumber(j) && fabs(j->valuedouble) <= 90; if (ok) t.lat = j->valuedouble; }
    else if (!strcmp(k, "lon")) { ok = cJSON_IsNumber(j) && fabs(j->valuedouble) <= 180; if (ok) t.lon = j->valuedouble; }
    else if (!strcmp(k, "every")) ok = integer(j, 5, 720, &t.every_min);
    else if (!strcmp(k, "size")) {
      ok = num(j, &v) && (fabs(v - 1) < 1e-6 || fabs(v - 1.2) < 1e-6);
      if (ok) t.text_scale = v > 1.1 ? 1.2 : 1.0;
    } else if (!strcmp(k, "night")) {
      ok = cJSON_IsArray(j) && cJSON_GetArraySize(j) == 2 && integer(j->child, 0, 23, &t.night_from) && integer(j->child->next, 0, 23, &t.night_to);
    }
  }
  cJSON_Delete(r);
  if (!ok) return -2;
  *c = t;
  return 0;
}

/* un elenco separato da virgole nella riga i-esima dell'orario; "-" o vuoto = niente */
static int voci(const char *s, const char *e, char *out, size_t passo, int max) {
  int n = 0;
  while (s <= e && n < max) {
    const char *f = s;
    while (f < e && *f != ',') f++;
    const char *a = s, *b = f;
    while (a < b && (*a == ' ' || *a == '\t')) a++;
    while (b > a && (b[-1] == ' ' || b[-1] == '\t')) b--;
    if (b - a == 1 && *a == '-') b = a;
    kd_utf8_clean(out + (size_t)n * passo, passo, a, (size_t)(b - a));
    n++;
    s = f + 1;
  }
  return n;
}
int kd_parse_orario(const char *t, kd_orario *o) {
  static const char *const G[6] = {"lun", "mar", "mer", "gio", "ven", "sab"};
  kd_orario q;
  memset(&q, 0, sizeof q);
  bool uno = false;
  for (const char *p = t ? t : ""; *p;) {
    const char *e = p + strcspn(p, "\r\n"), *d = memchr(p, ':', (size_t)(e - p));
    while (*p == ' ' || *p == '\t') p++;
    if (d) {
      if (kd_ieqn(p, "ore", 3)) q.n = voci(d + 1, e, q.ora[0], sizeof q.ora[0], KD_ORE);
      else for (int g = 0; g < 6; g++) if (kd_ieqn(p, G[g], 3)) uno |= voci(d + 1, e, q.m[g][0], sizeof q.m[0][0], KD_ORE) > 0;
    }
    p = e + strspn(e, "\r\n");
  }
  while (q.n && !q.ora[q.n - 1][0]) q.n--;
  if (!q.n || !uno) return 0;
  *o = q;
  return q.n;
}
