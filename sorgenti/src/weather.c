#include "textutil.h"
#include "../third_party/cJSON/cJSON.h"
#include <math.h>
#include <string.h>

/* codici WMO usati da Open-Meteo */
static const char *wmo(int c) {
  switch (c) {
    case 0: return "Sereno";
    case 1: return "Quasi sereno";
    case 2: return "Poco nuvoloso";
    case 3: return "Coperto";
    case 45: return "Nebbia";
    case 48: return "Nebbia gelata";
    case 51: return "Pioviggine leggera";
    case 53: return "Pioviggine";
    case 55: return "Pioviggine fitta";
    case 56: case 57: return "Pioviggine gelata";
    case 61: return "Pioggia leggera";
    case 63: return "Pioggia";
    case 65: return "Pioggia forte";
    case 66: case 67: return "Pioggia gelata";
    case 71: return "Neve leggera";
    case 73: return "Neve";
    case 75: return "Neve forte";
    case 77: return "Neve granulosa";
    case 80: return "Rovesci leggeri";
    case 81: return "Rovesci";
    case 82: return "Rovesci forti";
    case 85: return "Rovesci di neve";
    case 86: return "Neve a rovesci forti";
    case 95: return "Temporale";
    case 96: case 99: return "Temporale e grandine";
    case 97: return "Temporale forte";
    default: return "";
  }
}
static bool deg(const cJSON *j, int *out) {
  if (!cJSON_IsNumber(j) || !(j->valuedouble > -80 && j->valuedouble < 70)) return false;
  *out = (int)lround(j->valuedouble);
  return true;
}
/* 0 ok; -1 dati non utilizzabili (w resta com'era). w->place non viene toccato. rain = -1 se la fonte non la da'. */
int kd_parse_weather(const char *json, kd_weather *w) {
  cJSON *r = json ? cJSON_Parse(json) : NULL;
  int rc = -1;
  const cJSON *cur = cJSON_GetObjectItemCaseSensitive(r, "current"), *day = cJSON_GetObjectItemCaseSensitive(r, "daily");
  const cJSON *code = cJSON_GetObjectItemCaseSensitive(cur, "weather_code"), *now = cJSON_GetObjectItemCaseSensitive(cur, "time");
  const cJSON *days = cJSON_GetObjectItemCaseSensitive(day, "time"), *d;
  int i = 0, k = 0;
  if (cJSON_IsString(now) && cJSON_IsArray(days))      /* riga del giorno in corso, altrimenti la prima */
    cJSON_ArrayForEach(d, days) {
      if (cJSON_IsString(d) && strlen(d->valuestring) >= 10 && !strncmp(d->valuestring, now->valuestring, 10)) { i = k; break; }
      k++;
    }
  kd_weather t = *w;
  if (cJSON_IsObject(cur) && cJSON_IsObject(day) && deg(cJSON_GetObjectItemCaseSensitive(cur, "temperature_2m"), &t.temp) &&
      cJSON_IsNumber(code) && code->valuedouble >= 0 && code->valuedouble < 100 &&
      deg(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(day, "temperature_2m_max"), i), &t.tmax) &&
      deg(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(day, "temperature_2m_min"), i), &t.tmin)) {
    const cJSON *p = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(day, "precipitation_probability_max"), i);
    t.rain = cJSON_IsNumber(p) && p->valuedouble >= 0 && p->valuedouble <= 100 ? (int)lround(p->valuedouble) : -1;
    memset(t.text, 0, sizeof t.text);
    strcpy(t.text, wmo((int)code->valuedouble));
    t.valid = true;
    t.code = (int)code->valuedouble;
    t.n_days = 0;
    t.alba[0] = t.tramonto[0] = 0;
    for (int j = 0; j < 2; j++) {                        /* "2026-12-27T07:49" -> "7:49" */
      const cJSON *q = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(day, j ? "sunset" : "sunrise"), i);
      const char *s = cJSON_IsString(q) ? strchr(q->valuestring, 'T') : NULL;
      if (s && strlen(s) >= 6 && kd_parse_uint(s + 1, 2) >= 0 && s[3] == ':' && kd_parse_uint(s + 4, 2) >= 0) { char *o = j ? t.tramonto : t.alba; s += s[1] == '0' ? 2 : 1; size_t l = strcspn(s, ":") + 3; memcpy(o, s, l); o[l] = 0; }
    }
    const cJSON *W = cJSON_GetObjectItemCaseSensitive(day, "weather_code"), *A = cJSON_GetObjectItemCaseSensitive(day, "temperature_2m_max"),
      *B = cJSON_GetObjectItemCaseSensitive(day, "temperature_2m_min"), *P = cJSON_GetObjectItemCaseSensitive(day, "precipitation_probability_max");
    for (int j = i; t.n_days < 7 && (d = cJSON_GetArrayItem(days, j)); j++) {      /* settimana: si ferma al primo giorno incompleto */
      kd_day g = {0};
      const cJSON *w1 = cJSON_GetArrayItem(W, j), *p1 = cJSON_GetArrayItem(P, j);
      const char *s = cJSON_IsString(d) ? d->valuestring : "";
      int y, m, dd;
      if (strlen(s) < 10 || (y = kd_parse_uint(s, 4)) < 1970 || (m = kd_parse_uint(s + 5, 2)) < 1 || (dd = kd_parse_uint(s + 8, 2)) < 1) break;
      if (!deg(cJSON_GetArrayItem(A, j), &g.tmax) || !deg(cJSON_GetArrayItem(B, j), &g.tmin) || !cJSON_IsNumber(w1) || !(w1->valuedouble >= 0 && w1->valuedouble < 100)) break;
      g.date = y * 10000 + m * 100 + dd;
      g.code = (int)w1->valuedouble;
      g.rain = cJSON_IsNumber(p1) && p1->valuedouble >= 0 && p1->valuedouble <= 100 ? (int)lround(p1->valuedouble) : -1;
      t.days[t.n_days++] = g;
    }
    *w = t;
    rc = 0;
  }
  cJSON_Delete(r);
  return rc;
}
