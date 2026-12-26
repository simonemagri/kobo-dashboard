#include "textutil.h"
#include "schede.h"
#include "../third_party/cJSON/cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *str(const cJSON *o, const char *k) {
  const cJSON *j = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsString(j) ? j->valuestring : "";
}
/* "AAAA-MM-GG" oppure "AAAA-MM-GGTHH:MM[:SS[.ffffff]][Z|+HH:MM]" -> data e ora di Roma */
static bool due_date(const char *s, int *ymd, char time[12]) {
  *ymd = 0;
  time[0] = 0;
  if (strlen(s) < 10 || s[4] != '-' || s[7] != '-') return false;
  int y = kd_parse_uint(s, 4), m = kd_parse_uint(s + 5, 2), d = kd_parse_uint(s + 8, 2);
  if (y < 0 || m < 0 || d < 0 || !kd_date_ok(y, m, d)) return false;
  *ymd = y * 10000 + m * 100 + d;
  s += 10;
  if (!*s) return true;
  if ((*s != 'T' && *s != ' ') || strlen(s) < 6 || s[3] != ':') return true;   /* ora illeggibile: resta la data */
  int hh = kd_parse_uint(s + 1, 2), mm = kd_parse_uint(s + 4, 2), ss = 0;
  if (hh < 0 || hh > 23 || mm < 0 || mm > 59) return true;
  s += 6;
  if (*s == ':' && s[1] && s[2]) { ss = kd_parse_uint(s + 1, 2); if (ss < 0 || ss > 60) ss = 0; s += 3; }
  if (*s == '.') for (s++; *s >= '0' && *s <= '9';) s++;
  int off = 0;
  bool abs = *s == 'Z' || *s == 'z';
  if ((*s == '+' || *s == '-') && strlen(s) >= 5) {
    int oh = kd_parse_uint(s + 1, 2), om = kd_parse_uint(s + (s[3] == ':' ? 4 : 3), 2);
    if (oh >= 0 && oh < 15 && om >= 0 && om < 60) { abs = true; off = (oh * 60 + om) * (*s == '-' ? -1 : 1); }
  }
  if (abs) {
    int64_t t = kd_utc_to_rome(kd_ymd_to_days(*ymd) * 86400LL + hh * 3600 + mm * 60 + ss - off * 60);
    *ymd = kd_days_to_ymd((int)(t / 86400 - (t % 86400 < 0)));
    int r = (int)((t % 86400 + 86400) % 86400);
    hh = r / 3600;
    mm = r / 60 % 60;
  }
  snprintf(time, 12, "%02d:%02d", hh % 100, mm % 100);
  return true;
}
static size_t starts(const char *s, const char *word) { size_t n = strlen(word); return kd_ieqn(s, word, n) ? n : 0; }
/* "Verifica di matematica" -> "Matematica, verifica" (funzione kind() dell'anteprima) */
static void school_title(const char *t, char *out, size_t cap) {
  static const char *const w[] = {"verifica", "interrogazione", "consegna"};
  const char *end = t + strlen(t);
  for (int i = 0; i < 3; i++) {
    size_t n = starts(t, w[i]), l;
    if (!n || !kd_js_space(t + n, end)) continue;
    const char *p = t + n;
    while ((l = kd_js_space(p, end))) p += l;
    if (kd_ieqn(p, "di", 2) && kd_js_space(p + 2, end)) p += 2;
    else if (kd_ieqn(p, "d'", 2)) p += 2;
    else if (kd_ieqn(p, "d\xE2\x80\x99", 4)) p += 4;
    while ((l = kd_js_space(p, end))) p += l;
    if (p >= end) break;
    char body[136], up[4];
    size_t used, u = kd_utf8_upper(p, end, up, &used);
    if (!used) break;
    size_t room = cap - strlen(w[i]) - 3;              /* il tipo di prova deve restare leggibile */
    kd_utf8_clean(body, sizeof body < room - 4 ? sizeof body : room - 4, p + used, (size_t)(end - p) - used);
    bool sp = kd_js_space(p + used, end) > 0;
    snprintf(out, cap, "%.*s%s%s, %s", (int)u, up, sp ? " " : "", body, w[i]);
    return;
  }
  kd_utf8_clean(out, cap, t, (size_t)(end - t));
}
static bool is_test(const char *t) {                   /* /^(verifica|interrogazione)\b/i */
  size_t n = starts(t, "verifica");
  if (!n) n = starts(t, "interrogazione");
  char c = t[n];
  return n && !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_');
}
static void line_value(const char *d, const char *key, char *out, size_t cap) {  /* riga "Ora: ..." */
  size_t n = strlen(key);
  for (const char *p = d; p && *p;) {
    while (*p == ' ' || *p == '\t') p++;
    const char *e = p + strcspn(p, "\r\n");
    if (kd_ieqn(p, key, n)) {
      kd_utf8_clean(out, cap, p + n, (size_t)(e - p) - n);
      size_t l = strlen(out);                          /* "9:05" -> "09:05" */
      if (l == 4 && out[1] == ':' && kd_parse_uint(out, 1) >= 0 && kd_parse_uint(out + 2, 2) >= 0) { memmove(out + 1, out, 5); out[0] = '0'; }
      return;
    }
    p = e + strspn(e, "\r\n");
  }
}
kd_orario kd_orario_letto;
void (*kd_scheda_qui)(const char *id, const char *descrizione);
/* "[Titolo](https://...)" -> "Titolo" */
static void togli_link(char *s) {
  char *o = s;
  while (*s) {
    char *m = *s == '[' ? strchr(s, ']') : NULL, *f = m && m[1] == '(' ? strchr(m + 2, ')') : NULL;
    if (f && m > s + 1) { size_t n = (size_t)(m - s) - 1; memmove(o, s + 1, n); o += n; s = f + 1; }
    else *o++ = *s++;
  }
  *o = 0;
}
/* scheda del lavoro: "Luogo:" o "Dove:", "Compenso:" o "Paga:"; le righe "Kobo:" e "Ora:" si saltano, il resto sono note */
static void dettagli(const char *d, kd_item *it) {
  char nota[1024];
  size_t k = 0;
  line_value(d, "Luogo:", it->dove, sizeof it->dove);
  if (!it->dove[0]) line_value(d, "Dove:", it->dove, sizeof it->dove);
  line_value(d, "Compenso:", it->paga, sizeof it->paga);
  if (!it->paga[0]) line_value(d, "Paga:", it->paga, sizeof it->paga);
  static const char *const via[] = {"Luogo:", "Dove:", "Compenso:", "Paga:", "Kobo:", "Ora:"};
  for (const char *p = d; *p;) {
    size_t n = strcspn(p, "\r\n");
    const char *q = p, *e = p + n;
    while (q < e && (*q == ' ' || *q == '\t')) q++;
    bool salta = q == e;
    for (int i = 0; i < 6; i++) if (kd_ieqn(q, via[i], strlen(via[i]))) salta = true;
    if (!salta && k + 2 < sizeof nota) {
      if (k) nota[k++] = ' ';
      size_t m = (size_t)(e - q);
      if (m > sizeof nota - 1 - k) m = sizeof nota - 1 - k;
      memcpy(nota + k, q, m); k += m;
    }
    p = e + strspn(e, "\r\n");
  }
  kd_utf8_clean(it->note, sizeof it->note, nota, k);
}
int kd_parse_completate(const char *json, int *cose, int *lavori, char *cursor, size_t cur_len) {
  if (cursor && cur_len) cursor[0] = 0;
  cJSON *r = json ? cJSON_Parse(json) : NULL;
  const cJSON *l = cJSON_GetObjectItemCaseSensitive(r, "items"), *t, *q;
  if (!cJSON_IsArray(l)) l = cJSON_GetObjectItemCaseSensitive(r, "results");
  if (!cJSON_IsArray(l)) { cJSON_Delete(r); return -1; }
  const char *nc = str(r, "next_cursor");
  if (cursor && strlen(nc) < cur_len) strcpy(cursor, nc);
  cJSON_ArrayForEach(t, l) {
    if (!cJSON_IsObject(t) || sk_e_scheda(str(t, "content"))) continue;
    bool job = false;
    cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(t, "labels")) if (cJSON_IsString(q) && kd_ieq(q->valuestring + (q->valuestring[0] == '@'), "lavoro")) job = true;
    ++*(job ? lavori : cose);
  }
  cJSON_Delete(r);
  return 0;
}
/* Ritorna il numero di elementi (>=0) o -1 se non e' una risposta Todoist valida.
   cfg_json viene scritto SOLO se la pagina contiene "Kobo config": chi legge piu' pagine lo inizializza a "" una volta.
   cursor viene sempre scritto ("" = ultima pagina). section_ctx per ora non serve (NULL ammesso). */
int kd_parse_todoist(const char *json, const char *section_ctx, kd_item *out, int max, char *cfg, size_t cfg_len, char *cursor, size_t cur_len) {
  (void)section_ctx;
  if (cursor && cur_len) cursor[0] = 0;
  cJSON *r = json ? cJSON_Parse(json) : NULL;
  const cJSON *list = cJSON_IsArray(r) ? r : cJSON_GetObjectItemCaseSensitive(r, "results"), *t, *l;
  if (!cJSON_IsArray(list)) { cJSON_Delete(r); return -1; }
  const char *nc = str(r, "next_cursor");
  if (cursor && strlen(nc) >= cur_len) { cJSON_Delete(r); return -1; }   /* meglio un errore che meta' elenco */
  if (cursor) strcpy(cursor, nc);
  int n = 0;
  bool got_cfg = false;
  cJSON_ArrayForEach(t, list) {
    if (!cJSON_IsObject(t) || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(t, "checked")) || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(t, "is_deleted"))) continue;
    cJSON *cj = cJSON_GetObjectItemCaseSensitive(t, "content");
    if (cJSON_IsString(cj)) togli_link(cj->valuestring);
    const char *content = str(t, "content"), *desc = str(t, "description");
    char title[160];
    kd_utf8_clean(title, sizeof title, content, strlen(content));
    if (kd_ieq(title, "Kobo config")) {
      const char *a = strchr(desc, '{'), *b = strrchr(desc, '}');  /* tollera testo o ``` attorno */
      if (!got_cfg && cfg && a && b > a && (size_t)(b - a) + 2 <= cfg_len) {
        memcpy(cfg, a, (size_t)(b - a) + 1);
        cfg[b - a + 1] = 0;
        got_cfg = true;
      }
      continue;
    }
    if (sk_e_scheda(title)) { const char *q = str(t, "id"); if (kd_scheda_qui) kd_scheda_qui(q, desc); continue; }
    if (kd_ieq(title, "Kobo orario")) { kd_parse_orario(desc, &kd_orario_letto); continue; }
    bool job = false, foto = false, video = false, school = false, app = false, pers = false;
    kd_item it;
    memset(&it, 0, sizeof it);
    cJSON_ArrayForEach(l, cJSON_GetObjectItemCaseSensitive(t, "labels")) {
      static const char *const ph[][2] = {{"bozza", "Bozza"}, {"riprese", "Riprese"}, {"montaggio", "Montaggio"}, {"consegna", "Consegna"}, {"pagamento", "Da pagare"}};
      if (!cJSON_IsString(l)) continue;
      const char *s = l->valuestring + (l->valuestring[0] == '@');
      job |= kd_ieq(s, "lavoro");
      foto |= kd_ieq(s, "foto");
      video |= kd_ieq(s, "video");
      school |= kd_ieq(s, "scuola") || kd_ieq(s, "verifica");
      app |= kd_ieq(s, "appuntamento") || kd_ieq(s, "appuntamenti");
      pers |= kd_ieq(s, "personale");
      for (int i = 0; i < 5 && !it.phase[0]; i++) if (kd_ieq(s, ph[i][0])) strcpy(it.phase, ph[i][1]);
    }
    it.job = job;
    const char *id = str(t, "id");
    size_t il = strlen(id);
    bool idok = il > 0 && il < sizeof it.id;
    for (size_t q = 0; idok && q < il; q++) { char ch = id[q]; idok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == '_'; }
    if (idok) strcpy(it.id, id);
    if (job) it.cat = foto ? CAT_FOTO : video ? CAT_VIDEO : CAT_NONE;
    else it.cat = school ? CAT_SCUOLA : app ? CAT_APPUNTAMENTI : pers ? CAT_PERSONALE : is_test(title) ? CAT_SCUOLA : CAT_FARE;
    const cJSON *due = cJSON_GetObjectItemCaseSensitive(t, "due");
    it.recurring = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(due, "is_recurring"));
    const char *ds = str(due, "datetime");
    due_date(*ds ? ds : str(due, "date"), &it.date, it.time);
    if (job) { kd_brief(content, desc, it.title, sizeof it.title); dettagli(desc, &it); }
    else if (it.cat == CAT_SCUOLA) { school_title(title, it.title, sizeof it.title); line_value(desc, "Ora:", it.time, sizeof it.time); }
    else strcpy(it.title, title);
    if (!it.title[0]) strcpy(it.title, "Senza titolo");
    kd_normalize(&it);
    kd_push(out, max, &n, &it);
  }
  cJSON_Delete(r);
  return n;
}
