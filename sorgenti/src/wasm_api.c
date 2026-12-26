/* Strato per il simulatore web: stesso render.c del Kobo, dati passati come JSON.
   Compilazione: tests/build_wasm.sh -> build/kdash.wasm (reactor: chiamare _initialize() una volta).
   Nessun orologio, file o rete: "oggi" e l'ora di aggiornamento arrivano nel JSON.

   sim_alloc(n) / sim_free(p)      memoria per il testo JSON (UTF-8, senza NUL finale)
   sim_render(p, len)              legge il JSON e fa la resa completa (fatte in fondo). 0 ok, -1 JSON errato (resta tutto com'era), -2 memoria
   sim_pixels()                    puntatore a sim_width()*sim_height() byte, 0 nero .. 255 bianco
   sim_hits() / sim_hit_count()    zone: 6 int32 ciascuna = x, y, w, h, azione, indice (-1 se non e' una voce)
   sim_touch(x, y)                 azione sotto il punto: 0 niente, 1 attivita', 2 mese, 3 giorno, 4 aggiorna, 5 poi, 6 pagina avanti, 7 pagina indietro, 8 meteo, 9 orario, 10 luce, 11 mese prima, 12 mese dopo, 13 pomodoro, 14 avvia o ferma, 15 esci dal pomodoro, 16 chiudi riepilogo, 17 apri lavoro (indice), 18 livello luce (indice 0-10), 19 scrivi (indice = cosa), 20 tasto (indice = codice), 21 giorno della nuova, 22 salva, 23 annulla, 24 modifica (indice), 25 categoria (indice = kd_cat). Non cambia nulla
   sim_touch_item()                indice della voce dell'ultimo sim_touch, o -1
   sim_get_done(i) / sim_set_done(i, 0|1)   set_done ridisegna tenendo le righe al loro posto; 0 ok, -1 indice errato
   sim_set_view(v)                 0 giorno 1 lista 2 settimana 3 lavori 4 mese; resa completa
   sim_refresh()                   resa completa con i dati attuali (sposta in fondo le fatte)

   JSON (tutti i campi facoltativi tranne today):
   {"today":20261226,"view":"giorno|lista|settimana|lavori|mese","size":1|1.2,
    "meteo":true,"lavori":true,"scuola":true,"poi":true,
    "cats":["foto","video","appuntamenti","lavoro"],          categorie attive (default: tutte tranne personale)
    "place":"Ferrara","updated":"15:50","battery":80,"offline":false,"message":"",
    "weather":{"temp":6,"max":8,"min":1,"text":"Nebbia","place":"Ferrara"},      assente = non disponibile
    "items":[{"t":"titolo","d":20261226,"h":"23:00","s":"23:00","c":"fare","j":false,"f":"Riprese","id":"123","done":false,"rec":false}]}
   Voce: t titolo, d data AAAAMMGG (0 senza), h orario, s chiave d'ordine (se manca: "07" per scuola, altrimenti h),
   c categoria (foto video appuntamenti lavoro personale scuola fare), j lavoro, f fase, id Todoist, rec ricorrente. */
#include "model.h"
#include "raster.h"
#include "render_ext.h"
#include "../third_party/cJSON/cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __wasm__
#define API(n) __attribute__((export_name(#n)))
#else
#define API(n)
#endif

static uint8_t PIX[KD_W * KD_H];
static kd_item IT[KD_MAX_ITEMS];
static kd_model MO;
static kd_config CO;
static kd_scheda SC[100];
static kd_studio ST = { .sel = -1, .primo = -1, .misura = 1 };
static int32_t HI[64 * 6];
static int nh, last = -1, loaded;
static const char *const CN[8] = { "", "foto", "video", "appuntamenti", "lavoro", "personale", "scuola", "fare" };
static const char *const VN[VIEW_N] = { "giorno", "lista", "settimana", "lavori", "mese", "poi", "meteo", "orario", "luce", "spento", "pomodoro", "lavoro", "scrivi", "studio", "schede", "leggi", "segni", "wifi" };

static void str(const cJSON *o, const char *k, char *d, size_t n) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  d[0] = 0;
  if (!cJSON_IsString(v)) return;
  size_t l = strlen(v->valuestring);
  if (l >= n) { l = n - 1; while (l && (v->valuestring[l] & 0xC0) == 0x80) l--; }
  memcpy(d, v->valuestring, l); d[l] = 0;
}
static int num(const cJSON *o, const char *k, int def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valueint : def; }
static bool flag(const cJSON *o, const char *k, bool def) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsBool(v) ? cJSON_IsTrue(v) : cJSON_IsNumber(v) ? v->valueint != 0 : def;
}
static int cat(const char *s) { for (int i = 1; i < 8; i++) if (!strcmp(s, CN[i])) return i; return 0; }

static int draw(bool keep) {
  if (!loaded) return -1;
  kd_render_keep_order(keep);
  int e = kd_render(&MO, &CO, PIX);
  kd_render_keep_order(false);
  kd_hit h[64]; nh = kd_hits(h, 64);
  for (int i = 0; i < nh; i++) { int32_t *o = HI + i * 6; o[0] = h[i].x; o[1] = h[i].y; o[2] = h[i].w; o[3] = h[i].h; o[4] = h[i].action; o[5] = h[i].item; }
  return e ? -2 : 0;
}
API(sim_alloc) void *sim_alloc(int n) { return n > 0 ? malloc((size_t)n) : NULL; }
API(sim_free) void sim_free(void *p) { free(p); }
API(sim_width) int sim_width(void) { return KD_W; }
API(sim_height) int sim_height(void) { return KD_H; }
API(sim_pixels) uint8_t *sim_pixels(void) { return PIX; }
API(sim_hits) int32_t *sim_hits(void) { return HI; }
API(sim_hit_count) int sim_hit_count(void) { return nh; }
API(sim_touch_item) int sim_touch_item(void) { return last; }
API(sim_touch) int sim_touch(int x, int y) {
  last = -1;
  for (int i = 0; i < nh; i++) { const int32_t *h = HI + i * 6; if (x >= h[0] && x < h[0] + h[2] && y >= h[1] && y < h[1] + h[3]) { last = h[5]; return h[4]; } }
  return HIT_NONE;
}
API(sim_get_done) int sim_get_done(int i) { return i >= 0 && i < MO.n && IT[i].done; }
API(sim_set_done) int sim_set_done(int i, int on) { if (i < 0 || i >= MO.n) return -1; IT[i].done = on != 0; return draw(true); }
API(sim_set_view) int sim_set_view(int v) { if (v < 0 || v >= VIEW_N) return -1; CO.view = (kd_view)v; return draw(false); }
API(sim_set_state) int sim_set_state(int standby, int busy, int light, int offline) { MO.standby = standby; MO.busy = busy; MO.light = light; MO.offline = offline; return draw(true); }
API(sim_month) int sim_month(void) { return kd_render_month_now(); }
API(sim_set_month) int sim_set_month(int o) { kd_render_month(o); return draw(false); }
API(sim_set_pomo) int sim_set_pomo(int fase, int min, int tot, int fermo, int fatti) { MO.pomo_fase = fase; MO.pomo_min = min; MO.pomo_tot = tot; MO.pomo_fermo = fermo; MO.pomo_fatti = fatti; return draw(false); }
API(sim_scrivi) int sim_scrivi(int modo) {
  const kd_item *t = modo > SCRIVI_NUOVA && MO.aperto >= 0 && MO.aperto < MO.n ? &IT[MO.aperto] : NULL;
  kd_scrivi_apri(&MO.scrivi, modo, !t ? "" : modo == SCRIVI_DOVE ? t->dove : modo == SCRIVI_PAGA ? t->paga : t->note);
  CO.view = VIEW_SCRIVI; return draw(false);
}
API(sim_menu) int sim_menu(int on) { MO.menu = on; return draw(true); }
/* schede: JSON [{"m":"materia","t":"titolo","x":"testo","k":3}] gia' in ordine di materia */
API(sim_schede) int sim_schede(const char *p, int len) {
  static cJSON *tieni; cJSON *o = cJSON_ParseWithLength(p, (size_t)len), *e;
  if (!cJSON_IsArray(o)) { cJSON_Delete(o); return -1; }
  kd_leggi_scorda(); cJSON_Delete(tieni); tieni = o; ST.n = 0; ST.s = SC;
  cJSON_ArrayForEach(e, o) { const cJSON *x = cJSON_GetObjectItemCaseSensitive(e, "x"); if (ST.n >= 100 || !cJSON_IsString(x)) continue; kd_scheda *s = &SC[ST.n++]; str(e, "m", s->materia, sizeof s->materia); str(e, "t", s->titolo, sizeof s->titolo); s->testo = x->valuestring; s->segni = num(e, "k", 0); }
  MO.studio = ST.n ? &ST : NULL; ST.sel = ST.primo = -1; if (!ST.misura) ST.misura = 1;
  return ST.n;
}
API(sim_studio) int sim_studio(int azione, int item, int x, int y) { int v = kd_studio_tocca(&ST, (int)CO.view, azione, item, x, y); CO.view = (kd_view)v; if (ST.aperta >= 0 && ST.aperta < ST.n) SC[ST.aperta].segni = ST.ns; draw(false); return v; }
/* stato della scheda aperta: parola, frasi */
API(sim_segni_azzera) void sim_segni_azzera(int parola) { ST.ns = 0; ST.parola = parola; ST.sel = ST.primo = -1; }
API(sim_segno_metti) int sim_segno_metti(int a, int b, const char *nota, int n) { if (ST.ns >= SEGNI_MAX || n < 0 || n >= (int)sizeof ST.segni[0].nota) return -1; kd_segno *s = &ST.segni[ST.ns++]; s->a = a; s->b = b; if (n) memcpy(s->nota, nota, (size_t)n); s->nota[n] = 0; return 0; }
API(sim_segni_n) int sim_segni_n(void) { return ST.ns; }
API(sim_segno) int sim_segno(int i, int cosa) { return i < 0 || i >= ST.ns ? -1 : cosa == 0 ? ST.segni[i].a : cosa == 1 ? ST.segni[i].b : cosa == 2 ? (int)(intptr_t)ST.segni[i].nota : (int)strlen(ST.segni[i].nota); }
API(sim_parola) int sim_parola(void) { return ST.parola; }
API(sim_aperta) int sim_aperta(void) { return ST.aperta; }
API(sim_appunto) int sim_appunto(int salva) {          /* 0 apre la tastiera sull'appunto della frase scelta, 1 lo salva */
  if (ST.sel < 0 || ST.sel >= ST.ns) return -1;
  if (salva) { snprintf(ST.segni[ST.sel].nota, sizeof ST.segni[0].nota, "%s", MO.scrivi.testo); CO.view = VIEW_LEGGI; }
  else { kd_scrivi_apri(&MO.scrivi, SCRIVI_APPUNTO, ST.segni[ST.sel].nota); CO.view = VIEW_SCRIVI; }
  return draw(false);
}
API(sim_wifi) int sim_wifi(int i) { if (i < 0 || i >= MO.nreti) return -1; snprintf(MO.rete, sizeof MO.rete, "%s", MO.reti[i].nome); kd_scrivi_apri(&MO.scrivi, SCRIVI_WIFI, ""); CO.view = VIEW_SCRIVI; return draw(false); }
API(sim_modifica) int sim_modifica(int i) {
  if (i < 0 || i >= MO.n) return -1;
  kd_scrivi_voce(&MO.scrivi, &IT[i], MO.today);
  CO.view = VIEW_SCRIVI; return draw(false);
}
static char TIT[200], ORA[6];                              /* titolo senza l'ora, e ora: "23:00" o "" */
API(sim_titolo) const char *sim_titolo(void) { kd_scrivi_ora(MO.scrivi.testo, TIT, sizeof TIT, ORA); return TIT; }
API(sim_titolo_len) int sim_titolo_len(void) { return (int)strlen(TIT); }
API(sim_ora) const char *sim_ora(void) { return ORA; }
API(sim_ora_len) int sim_ora_len(void) { return (int)strlen(ORA); }
API(sim_cat) int sim_cat(int c) { if (c > 0 && c < 8) MO.scrivi.cat = (kd_cat)c; draw(false); return MO.scrivi.cat; }
API(sim_altro) int sim_altro(void) { return MO.scrivi.giorno == ALTRO_GIORNO ? MO.scrivi.data : 0; }
API(sim_tasto) int sim_tasto(int c) { return kd_scrivi_tasto(&MO.scrivi, c) ? draw(false) : 1; }
API(sim_giorno) int sim_giorno(int g) { if (g >= 0 && g <= SENZA_DATA) MO.scrivi.giorno = g; return draw(false); }
API(sim_testo) const char *sim_testo(void) { return MO.scrivi.testo; }
API(sim_testo_len) int sim_testo_len(void) { return (int)strlen(MO.scrivi.testo); }
API(sim_quale) int sim_quale(void) { return MO.scrivi.modo * 10 + MO.scrivi.giorno; }
API(sim_page) int sim_page(void) { return kd_render_page_now(NULL); }
API(sim_set_page) int sim_set_page(int p) { kd_render_page(p); return draw(false); }
API(sim_refresh) int sim_refresh(void) { return draw(false); }
API(sim_render) int sim_render(const char *p, int len) {
  if (!p || len <= 0) return -1;
  cJSON *o = cJSON_ParseWithLength(p, (size_t)len), *a;
  if (!cJSON_IsObject(o)) { cJSON_Delete(o); return -1; }
  bool men = MO.menu; kd_scrivi tieni = MO.scrivi;                                /* i dati nuovi non cancellano quello che si sta scrivendo */
  memset(&MO, 0, sizeof MO); MO.scrivi = tieni; MO.menu = men; if (ST.n) MO.studio = &ST; memset(&CO, 0, sizeof CO); memset(IT, 0, sizeof IT);
  char b[24];
  CO.every_min = 60; CO.text_scale = 1;
  a = cJSON_GetObjectItemCaseSensitive(o, "size"); if (cJSON_IsNumber(a)) CO.text_scale = a->valuedouble;
  str(o, "view", b, sizeof b); for (int i = 0; i < VIEW_N; i++) if (!strcmp(b, VN[i])) CO.view = (kd_view)i;
  CO.show_meteo = flag(o, "meteo", true); CO.show_lavori = flag(o, "lavori", true); CO.show_scuola = flag(o, "scuola", true); CO.show_poi = flag(o, "poi", true);
  a = cJSON_GetObjectItemCaseSensitive(o, "cats");
  if (cJSON_IsArray(a)) { const cJSON *e; cJSON_ArrayForEach(e, a) if (cJSON_IsString(e)) CO.cat_on[cat(e->valuestring)] = true; }
  else for (int i = 0; i < 8; i++) CO.cat_on[i] = i != CAT_PERSONALE;
  str(o, "place", CO.place, sizeof CO.place); if (!CO.place[0]) strcpy(CO.place, "Ferrara");
  MO.items = IT; MO.today = num(o, "today", 0); MO.battery = num(o, "battery", -1); MO.offline = flag(o, "offline", false);
  MO.standby = flag(o, "standby", false); MO.scura = flag(o, "scura", false); MO.busy = flag(o, "busy", false); MO.light = num(o, "light", 0); MO.charging = flag(o, "charging", false); str(o, "ora", MO.ora, sizeof MO.ora); str(o, "frase", MO.frase, sizeof MO.frase); MO.aperto = num(o, "aperto", -1);
  { const cJSON *q = cJSON_GetObjectItemCaseSensitive(o, "riepilogo"); if (cJSON_IsObject(q)) { MO.rie = true; MO.rie_fatte = num(q, "fatte", 0); MO.rie_lavori = num(q, "lavori", 0); MO.rie_pomo = num(q, "pomo", 0); } }
  str(o, "rete", MO.rete, sizeof MO.rete);
  { const cJSON *q; cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(o, "reti")) if (MO.nreti < 10) { kd_rete *t = &MO.reti[MO.nreti++]; str(q, "n", t->nome, sizeof t->nome); t->segnale = num(q, "s", 2); t->chiusa = flag(q, "c", true); t->azienda = flag(q, "a", false); } }
  str(o, "version", MO.version, sizeof MO.version);
  str(o, "updated", MO.updated, sizeof MO.updated); str(o, "message", MO.message, sizeof MO.message);
  a = cJSON_GetObjectItemCaseSensitive(o, "weather");
  if (cJSON_IsObject(a)) {
    const cJSON *q; MO.weather.code = num(a, "code", 3); MO.weather.rain = num(a, "rain", -1);
    cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(a, "days")) if (MO.weather.n_days < 7) MO.weather.days[MO.weather.n_days++] = (kd_day){ num(q, "d", 0), num(q, "max", 0), num(q, "min", 0), num(q, "rain", -1), num(q, "code", 3) };
    str(a, "alba", MO.weather.alba, sizeof MO.weather.alba); str(a, "tramonto", MO.weather.tramonto, sizeof MO.weather.tramonto);
    MO.weather.valid = true; MO.weather.temp = num(a, "temp", 0); MO.weather.tmax = num(a, "max", 0); MO.weather.tmin = num(a, "min", 0);
    str(a, "text", MO.weather.text, sizeof MO.weather.text); str(a, "place", MO.weather.place, sizeof MO.weather.place);
  }
  a = cJSON_GetObjectItemCaseSensitive(o, "orario");            /* {"ore":["8:10"],"giorni":[["Inglese",...] x6]} */
  if (cJSON_IsObject(a)) {
    const cJSON *q, *z; int g = 0; kd_orario *O = &CO.orario;
    cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(a, "ore")) if (O->n < KD_ORE && cJSON_IsString(q)) snprintf(O->ora[O->n++], sizeof O->ora[0], "%s", q->valuestring);
    cJSON_ArrayForEach(q, cJSON_GetObjectItemCaseSensitive(a, "giorni")) { int i = 0; if (g < 6) cJSON_ArrayForEach(z, q) if (i < KD_ORE) { if (cJSON_IsString(z)) snprintf(O->m[g][i], sizeof O->m[0][0], "%s", z->valuestring); i++; } g++; }
  }
  a = cJSON_GetObjectItemCaseSensitive(o, "items");
  const cJSON *e;
  cJSON_ArrayForEach(e, a) {
    if (MO.n >= KD_MAX_ITEMS) break;
    if (!cJSON_IsObject(e)) continue;
    kd_item *t = &IT[MO.n++];
    str(e, "t", t->title, sizeof t->title); t->date = num(e, "d", 0); str(e, "h", t->time, sizeof t->time);
    str(e, "c", b, sizeof b); t->cat = (kd_cat)cat(b);
    if (cJSON_GetObjectItemCaseSensitive(e, "s")) str(e, "s", t->sort, sizeof t->sort);
    else strcpy(t->sort, t->cat == CAT_SCUOLA ? "07" : t->time);
    t->job = flag(e, "j", false); str(e, "f", t->phase, sizeof t->phase); str(e, "dove", t->dove, sizeof t->dove); str(e, "paga", t->paga, sizeof t->paga); str(e, "note", t->note, sizeof t->note); str(e, "id", t->id, sizeof t->id);
    t->done = flag(e, "done", false); t->recurring = flag(e, "rec", false);
  }
  cJSON_Delete(o); loaded = 1; last = -1;
  return draw(false);
}
