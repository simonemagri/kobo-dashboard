/* kdash: ciclo principale. Codici d'uscita: 0 ok (solo prove), 1 errore, 3 schermo non funzionante, 10 spegnimento chiesto. */
#include "model.h"
#include "platform.h"
#include "coda.h"
#include "render_ext.h"
#include "frasi.h"
#include "modif.h"
#include "schede.h"
#include <dirent.h>
#include "versione.h"
#include "mbedtls/sha256.h"
#include "textutil.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define F_CFG PL_DIR "/impostazioni.txt"
#define F_CACHE PL_DIR "/dati.bin"
#define F_SPUNTE PL_DIR "/spunte.bin"
#define F_TENT PL_DIR "/tentativi"
#define F_MODIF PL_DIR "/modifiche.bin"
#define F_RETI PL_DIR "/reti.bin"          /* reti aggiunte dal Kobo, con la password: come impostazioni.txt, resta solo sulla scheda */
#define D_SCHEDE PL_DIR "/schede"
#define F_CONTI PL_DIR "/conti.bin"       /* pomodori e riepilogo gia' visto */
#define F_ORARIO PL_DIR "/orario.txt"
#define F_PROVA PL_DIR "/in_prova"         /* versione appena installata, non ancora vissuta 60 s (vedi run.sh) */
#define F_RIFIUTATA PL_DIR "/rifiutata"    /* numero dell'ultima versione tolta perche' non funzionava */
#define NUOVO PL_DIR "/nuovo"
#define NSRC 5                         /* 0 = Todoist, 1..4 = calendari */
#define METEO_VALE (12 * 3600)
#define MAX_PAGINE 10
#define POI_RESTA 120                  /* secondi senza tocchi, poi la lista "Poi" torna alla giornata */

/* ---- dati, tenuti divisi per fonte: se una fonte fallisce restano i suoi dati vecchi ---- */
typedef struct {
  char magia[4];
  uint32_t vers, dim;                  /* sizeof(dati): se cambia la struttura la cache vecchia si ignora */
  int32_t n[NSRC];
  int64_t agg, agg_meteo;              /* ora dell'ultimo aggiornamento riuscito (Todoist) e del meteo; 0 = mai */
  kd_weather meteo;
  char cfg_json[2048];
  kd_orario orario;
  int32_t rie_data, rie_cose, rie_lavori;   /* riepilogo: lunedi' della settimana contata, cose e lavori completati su Todoist */
  kd_item v[NSRC][KD_MAX_ITEMS];
  uint32_t crc;
} dati;
static dati D, *N;                     /* N: copia di lavoro durante lo scaricamento */
static kd_config C;
static int cfg_rc = -1;                /* esito di kd_config_load */
static uint8_t *px, *mostrato;
static int giorno_pieno;               /* giorno dell'ultimo ridisegno completo */
static bool ho_mostrato, sano;
static coda S;                         /* spunte: le scrive solo il processo principale */
static kd_item tutti[KD_MAX_ITEMS + FATTE_MAX];
static kd_model M;                     /* modello dell'ultimo disegno: gli indici di kd_hits si riferiscono a questo */
static int vista_tocco = -1, giorno_vista;
static char aperto[40];                /* id del lavoro aperto nella sua scheda */
static int prima_del_lavoro = VIEW_GIORNO;
static kd_scrivi W;                    /* tastiera: testo che si sta scrivendo */
static char chi[40];                   /* voce che si sta modificando, "" = nuova */
static int prima_di_scrivere = VIEW_POI;
static bool menu;                      /* tendina aperta */
/* ---- studio ---- */
static kd_scheda SC[SK_MAX];
static char SCI[SK_MAX][41];           /* id: e' il nome del file */
static kd_studio ST = { .s = SC, .aperta = -1, .misura = 1, .primo = -1, .sel = -1 };
static char *st_testo;                 /* file della scheda aperta */
static bool st_sporco;                 /* posizione o frasi da scrivere su disco */
/* ---- reti aggiunte dal Kobo ---- */
#define RETI_MAX 6
static struct { char magia[4]; int32_t n; pl_rete v[RETI_MAX]; char prima[80]; uint32_t crc; } RT;   /* prima: l'ultima scelta */
static kd_rete vicine[10]; static int nvicine;
static char rete_ora[33], wifi_nota[96];
static pl_rete prova;                  /* rete da provare con la password appena scritta */
static bool cerca_reti;
static modif MF;                       /* voci nuove e modifiche in attesa */
static bool agg_subito;                /* aggiorna premuto: la versione nuova si installa senza aspettare */
/* pomodoro: 25 minuti di studio e 5 di pausa, a ripetizione */
static struct { int fase; bool fermo; int64_t fine, resta; int mostrati; } P;
static struct { char magia[4]; int32_t giorno, oggi, lunedi, settimana, rie_visto; uint32_t crc; } K;
static int minuto = 60;                 /* secondi; piu' corto solo nelle prove */
#define POMO_S(f) (((f) == 2 ? 5 : 25) * minuto)
static int mese;                       /* mese del calendario, 0 = in corso */
static int pagina_poi;                 /* pagina della lista "Poi" */
static bool standby;                  /* bloccato col tasto: tutto fermo e il tocco non vale; non si ricorda allo spegnimento */
static bool scura;                    /* modalita' scura: niente rete da sola, orologio fermo, ma si usa */
static int luce, luce_prima;             /* livello acceso ora; quello da rimettere uscendo dallo standby */
static void in_standby(bool si) {
  if (si == standby) return;
  standby = si;
  if (si) { luce_prima = luce; luce = 0; } else if (!luce) luce = luce_prima;
  pl_light(luce);
  pl_log(si ? "standby" : "di nuovo in rete");
}
static bool pulizia = true;           /* al prossimo ridisegno completo toglie le ombre */
static bool dati_nuovi, riaperta;     /* appena scaricati; una riapertura e' arrivata a Todoist */
static int parziali;                   /* aggiornamenti senza lampeggio dall'ultimo completo */
static int64_t ultimo_tocco;
static int64_t nato;

typedef enum { ES_MAI = 0, ES_OK, ES_MODULO, ES_NONTROVATA, ES_PASSWORD, ES_IP, ES_ALTRO, ES_TOKEN, ES_SERVER } esito;
static esito ultimo = ES_MAI;
static int falliti, pwd_falliti;

static uint32_t crc32_(const void *p, size_t n) {
  const uint8_t *b = p;
  uint32_t c = ~0u;
  while (n--) { c ^= *b++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); }
  return ~c;
}
static bool ora_ok(time_t t) { return t > 1735689600; }  /* dopo il 2025-01-01: orologio credibile */

#define F_CACHE_TMP PL_TMP "/dati.bin"   /* copia in memoria: il passaggio dal figlio funziona anche se la FAT ha problemi */
static void cache_leggi(const char *da) {
  char b[512];
  FILE *f = fopen(pl_path(b, sizeof b, da), "rbe");
  if (!f) return;
  dati *t = malloc(sizeof *t);
  bool ok = t && fread(t, 1, sizeof *t, f) == sizeof *t && fgetc(f) == EOF && !memcmp(t->magia, "KDC1", 4) && t->vers == 1 &&
            t->dim == sizeof *t && t->crc == crc32_(t, offsetof(dati, crc));
  fclose(f);
  for (int s = 0; ok && s < NSRC; s++) if (t->n[s] < 0 || t->n[s] > KD_MAX_ITEMS) ok = false;
  if (ok) {
    for (int s = 0; s < NSRC; s++) for (int i = 0; i < t->n[s]; i++) {
      kd_item *k = &t->v[s][i];
      k->title[sizeof k->title - 1] = k->time[sizeof k->time - 1] = k->sort[sizeof k->sort - 1] = k->phase[sizeof k->phase - 1] = k->id[sizeof k->id - 1] = 0;
    }
    t->cfg_json[sizeof t->cfg_json - 1] = t->meteo.text[sizeof t->meteo.text - 1] = t->meteo.place[sizeof t->meteo.place - 1] = 0;
    D = *t;
  } else pl_log("cache rovinata o di un'altra versione: la ignoro");
  free(t);
}
static void cache_scrivi(void) {
  static uint32_t scritta;
  memcpy(D.magia, "KDC1", 4);
  D.vers = 1;
  D.dim = sizeof D;
  D.crc = crc32_(&D, offsetof(dati, crc));
  if (D.crc == scritta) return;
  if (pl_write_atomic(F_CACHE_TMP, &D, sizeof D)) pl_log("cache: /tmp piena");
  if (pl_write_atomic(F_CACHE, &D, sizeof D)) pl_log("cache: scrittura fallita (disco pieno?)");
  else scritta = D.crc;
}

static void reti_salva(void) { memcpy(RT.magia, "KDR1", 4); RT.crc = crc32_(&RT, offsetof(__typeof__(RT), crc)); if (pl_write_atomic(F_RETI, &RT, sizeof RT)) pl_log("reti: scrittura fallita"); }
static void reti_leggi(void) {
  char b[512];
  static __typeof__(RT) t;
  FILE *f = fopen(pl_path(b, sizeof b, F_RETI), "rbe");
  if (f && fread(&t, 1, sizeof t, f) == sizeof t && !memcmp(t.magia, "KDR1", 4) && t.crc == crc32_(&t, offsetof(__typeof__(RT), crc)) && t.n >= 0 && t.n <= RETI_MAX) {
    RT = t; RT.prima[79] = 0;
    for (int i = 0; i < RT.n; i++) RT.v[i].ssid[79] = RT.v[i].pass[79] = 0;
  }
  if (f) fclose(f);
}
/* le reti conosciute: prima l'ultima scelta, poi quella delle impostazioni, poi le altre */
static int reti_note(pl_rete *o) {
  int n = 0;
  bool casa = true;
  for (int i = 0; i < RT.n; i++) if (!strcmp(RT.v[i].ssid, C.wifi_ssid)) casa = false;      /* password di casa riscritta dal Kobo */
  if (casa && C.wifi_ssid[0]) { snprintf(o[n].ssid, sizeof o[n].ssid, "%s", C.wifi_ssid); snprintf(o[n].pass, sizeof o[n].pass, "%s", C.wifi_pass); n++; }
  for (int i = 0; i < RT.n; i++) o[n++] = RT.v[i];
  for (int i = 1; i < n; i++) if (!strcmp(o[i].ssid, RT.prima)) { pl_rete t = o[i]; memmove(&o[1], &o[0], (size_t) i * sizeof *o); o[0] = t; break; }
  return n;
}
static void rete_nota(const pl_rete *r) {     /* ha funzionato: si ricorda e ha la precedenza */
  int i = 0;
  while (i < RT.n && strcmp(RT.v[i].ssid, r->ssid)) i++;
  bool casa = !strcmp(r->ssid, C.wifi_ssid) && !strcmp(r->pass, C.wifi_pass);
  if (i == RT.n && !casa) { if (RT.n == RETI_MAX) { memmove(&RT.v[0], &RT.v[1], sizeof RT.v[0] * (RETI_MAX - 1)); i--; } else RT.n++; }
  if (i < RT.n) RT.v[i] = *r;
  strcpy(RT.prima, r->ssid);
  reti_salva();
}
static void rete_leggi(void) {                /* a quale siamo collegati, lo scrive wifi-on.sh */
  char b[512], r[100] = "";
  FILE *f = fopen(pl_path(b, sizeof b, PL_TMP "/rete"), "re");
  if (f) { if (!fgets(r, sizeof r, f)) r[0] = 0; fclose(f); }
  r[strcspn(r, "\n")] = 0;
  char riga[200];
  kd_rete k[1];
  snprintf(riga, sizeof riga, "00:00:00:00:00:00\t2412\t-50\t\t%s", r);   /* stesse regole per gli accenti */
  if (r[0] && sk_reti(riga, k, 1) == 1) strcpy(rete_ora, k[0].nome);
}

/* ---- schede sul disco: ID.txt (prima riga JSON), ID.seg (posizione e frasi), ID.nuova = appena arrivata ---- */
static char *file_leggi(const char *p, size_t max, size_t *len) {
  char b[512];
  FILE *f = fopen(pl_path(b, sizeof b, p), "rbe");
  if (!f) return NULL;
  char *t = malloc(max + 1);
  size_t n = t ? fread(t, 1, max, f) : 0;
  fclose(f);
  if (t) t[n] = 0;
  if (len) *len = n;
  return t;
}
typedef struct { char magia[4]; int32_t parola, misura, ns; kd_segno s[SEGNI_MAX]; uint32_t crc; } seg_file;
static bool seg_leggi(const char *id, seg_file *g) {
  char p[120], b[512];
  snprintf(p, sizeof p, D_SCHEDE "/%s.seg", id);
  FILE *f = fopen(pl_path(b, sizeof b, p), "rbe");
  bool ok = f && fread(g, 1, sizeof *g, f) == sizeof *g && !memcmp(g->magia, "KDG1", 4) && g->crc == crc32_(g, offsetof(seg_file, crc)) && g->ns >= 0 && g->ns <= SEGNI_MAX;
  if (f) fclose(f);
  if (!ok) { memset(g, 0, sizeof *g); g->misura = -1; }
  for (int i = 0; i < g->ns; i++) g->s[i].nota[sizeof g->s[i].nota - 1] = 0;
  return ok;
}
static void seg_scrivi(const char *id, seg_file *g) {
  char p[120];
  memcpy(g->magia, "KDG1", 4);
  g->crc = crc32_(g, offsetof(seg_file, crc));
  snprintf(p, sizeof p, D_SCHEDE "/%s.seg", id);
  if (pl_write_atomic(p, g, sizeof *g)) pl_log("scheda: frasi non salvate (disco pieno?)");
}
static void studio_salva(void) {
  if (!st_sporco || ST.aperta < 0 || ST.aperta >= ST.n || !st_testo) return;
  static seg_file g;
  memset(&g, 0, sizeof g);
  g.parola = ST.parola; g.misura = ST.misura; g.ns = ST.ns;
  memcpy(g.s, ST.segni, sizeof g.s);
  seg_scrivi(SCI[ST.aperta], &g);
  st_sporco = false;
}
static bool scheda_apri(int i) {
  char p[120];
  static seg_file g;
  studio_salva();
  if (i < 0 || i >= ST.n) return false;
  snprintf(p, sizeof p, D_SCHEDE "/%s.txt", SCI[i]);
  char *t = file_leggi(p, SK_BYTE + 4096, NULL);
  sk_testa h;
  const char *x;
  if (!t || !sk_leggi_testa(t, &h, &x)) { free(t); return false; }
  for (int k = 0; k < ST.n; k++) SC[k].testo = "";
  free(st_testo);
  st_testo = t; SC[i].testo = x;
  kd_leggi_scorda();
  if (seg_leggi(SCI[i], &g) && g.misura >= 0 && g.misura < 3) ST.misura = g.misura;
  ST.parola = g.parola; ST.ns = g.ns;
  memcpy(ST.segni, g.s, sizeof g.s);
  SC[i].segni = ST.ns;
  st_sporco = false;
  return true;
}
/* all'avvio e dopo ogni scaricamento: mette al loro posto le schede arrivate e rilegge l'elenco */
static void schede_leggi(void) {
  char b[512], p[120], q[120], aperta_id[41] = "";
  static seg_file g;
  studio_salva();
  if (ST.aperta >= 0 && ST.aperta < ST.n) strcpy(aperta_id, SCI[ST.aperta]);
  int vecchia = ST.aperta;
  DIR *d = opendir(pl_path(b, sizeof b, D_SCHEDE));
  ST.n = 0;
  for (int giro = 0; d && giro < 2; giro++) {
    rewinddir(d);
    for (struct dirent *e; (e = readdir(d));) {
      const char *c = strrchr(e->d_name, '.');
      if (!c || c - e->d_name > 40 || c == e->d_name) continue;
      char id[41];
      snprintf(id, sizeof id, "%.*s", (int) (c - e->d_name), e->d_name);
      if (!giro && !strcmp(c, ".nuova")) {
        snprintf(p, sizeof p, D_SCHEDE "/%s.nuova", id);
        snprintf(q, sizeof q, D_SCHEDE "/%s.txt", id);
        char *n = file_leggi(p, SK_BYTE + 4096, NULL), *v = file_leggi(q, SK_BYTE + 4096, NULL);
        sk_testa hn, hv;
        const char *xn, *xv;
        bool ok = n && sk_leggi_testa(n, &hn, &xn);
        if (ok && v && sk_leggi_testa(v, &hv, &xv) && seg_leggi(id, &g) && strcmp(xn, xv)) {     /* testo cambiato: le frasi si ritrovano una per una */
          int prima = g.ns;
          g.ns = kd_riporta(xv, xn, g.s, g.ns);
          if (g.ns != prima) pl_log("scheda aggiornata: %d frasi su %d ritrovate", (int) g.ns, prima);
          seg_scrivi(id, &g);
        }
        free(n); free(v);
        char b2[512];
        if (!ok) unlink(pl_path(b, sizeof b, p));
        else if (rename(pl_path(b, sizeof b, p), pl_path(b2, sizeof b2, q))) { unlink(b2); if (rename(b, b2)) pl_log("scheda: non riesco a metterla al suo posto"); }
      }
      if (giro && !strcmp(c, ".txt") && ST.n < SK_MAX) {
        snprintf(p, sizeof p, D_SCHEDE "/%s.txt", id);
        char *t = file_leggi(p, 2100, NULL);
        sk_testa h;
        if (t && sk_leggi_testa(t, &h, NULL)) {
          int i = ST.n++;
          while (i > 0 && (strcmp(SC[i - 1].materia, h.materia) > 0 || (!strcmp(SC[i - 1].materia, h.materia) && strcmp(SC[i - 1].titolo, h.titolo) > 0))) { SC[i] = SC[i - 1]; memcpy(SCI[i], SCI[i - 1], sizeof SCI[0]); i--; }
          strcpy(SC[i].materia, h.materia); strcpy(SC[i].titolo, h.titolo); SC[i].testo = "";
          strcpy(SCI[i], id);
          seg_leggi(id, &g);
          SC[i].segni = g.ns;
        }
        free(t);
      }
    }
  }
  if (d) closedir(d);
  ST.aperta = -1;
  for (int i = 0; aperta_id[0] && i < ST.n; i++) if (!strcmp(SCI[i], aperta_id)) ST.aperta = i;
  if (ST.aperta >= 0 && st_testo) { ST.sel = ST.primo = -1; scheda_apri(ST.aperta); }
  else if (vecchia >= 0 && ST.aperta < 0 && (vista_tocco == VIEW_LEGGI || vista_tocco == VIEW_SCHEDE || vista_tocco == VIEW_SEGNI)) vista_tocco = VIEW_STUDIO;
}
static void carica_config(void) {
  char b[512];
  kd_config_defaults(&C);
  cfg_rc = kd_config_load(&C, pl_path(b, sizeof b, F_CFG));
  if (!cfg_rc && (!C.wifi_ssid[0] || !C.token[0])) cfg_rc = -4;
  pl_touch_mode(C.touch_mode);
  FILE *f = fopen(pl_path(b, sizeof b, F_ORARIO), "re");
  if (f) { char t[2048]; size_t n = fread(t, 1, sizeof t - 1, f); t[n] = 0; fclose(f); kd_parse_orario(t, &C.orario); }
  if (D.orario.n > 0 && D.orario.n <= KD_ORE) C.orario = D.orario;
  if (D.cfg_json[0] && kd_config_apply_json(&C, D.cfg_json)) pl_log("\"Kobo config\" non valida: uso i valori normali");
}

/* ---- rete ---- */
/* Nelle prove (--fake-root) le risposte vengono da DIR/rete/NOME, con eventuale codice HTTP in DIR/rete/NOME.codice */
static int prendi(const char *nome, const char *url, const char *bearer, kd_resp *r, int t, size_t max) {
  memset(r, 0, sizeof *r);
  if (!pl_fake()) return kd_get(url, bearer, r, t, max);
  char a[64], b[512];
  snprintf(a, sizeof a, "/rete/%s.codice", nome);
  r->status = 200;
  FILE *f = fopen(pl_path(b, sizeof b, a), "re");
  if (f) { if (fscanf(f, "%d", &r->status) != 1) r->status = 0; fclose(f); }
  snprintf(a, sizeof a, "/rete/%s", nome);
  f = fopen(pl_path(b, sizeof b, a), "rbe");
  if (!f) { r->status = 0; return -1; }
  r->body = malloc(max + 1);
  if (r->body) { r->len = fread(r->body, 1, max, f); r->body[r->len] = 0; }
  fclose(f);
  return r->body && r->status >= 200 && r->status < 300 ? 0 : -1;     /* come kd_get */
}
static void codifica(char *o, size_t n, const char *s) {
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char) *s;
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == '~') o[k++] = (char) c;
    else k += (size_t) snprintf(o + k, n - k, "%%%02X", c);
  }
  o[k] = 0;
}
static sk_raccolta RA;
static void pezzo(const char *id, const char *d) { sk_aggiungi(&RA, id, d); }
static esito scarica_todoist(void) {
  char cur[512] = "", enc[1600], url[1800], nome[24];
  kd_item *pag = malloc(sizeof(kd_item) * KD_MAX_ITEMS);
  if (!pag) return ES_SERVER;
  int n = 0, pagina = 0;
  esito e = ES_OK;
  N->cfg_json[0] = 0;
  memset(&kd_orario_letto, 0, sizeof kd_orario_letto);
  sk_vuota(&RA);
  kd_scheda_qui = pezzo;
  do {
    kd_resp r;
    codifica(enc, sizeof enc, cur);
    snprintf(url, sizeof url, "https://api.todoist.com/api/v1/tasks?limit=200%s%s", cur[0] ? "&cursor=" : "", enc);
    if (pagina) snprintf(nome, sizeof nome, "todoist%d", pagina + 1); else strcpy(nome, "todoist");
    int k = -1, g = 0;
    for (int prova = 0; prova < 3; prova++) {
      if (prova) { kd_resp_free(&r); if (!pl_fake()) sleep(3); }
      g = prendi(nome, url, C.token, &r, 30, 4u << 20);
      if (r.status > 0 && r.status < 500 && r.status != 429 && (!g || r.status >= 400)) break;
    }
    if (r.status == 401 || r.status == 403) e = ES_TOKEN;
    else if (g || r.status != 200 || !r.body) e = ES_SERVER;
    else if ((k = kd_parse_todoist(r.body, NULL, pag, KD_MAX_ITEMS, N->cfg_json, sizeof N->cfg_json, cur, sizeof cur)) < 0) e = ES_SERVER;
    if (e != ES_OK) pl_log("todoist: pagina %d, codice %d %s", pagina + 1, r.status, e == ES_SERVER ? r.err : "token rifiutato");
    kd_resp_free(&r);
    for (int i = 0; i < k; i++) kd_push(N->v[0], KD_MAX_ITEMS, &n, &pag[i]);
  } while (e == ES_OK && cur[0] && ++pagina < MAX_PAGINE);
  free(pag);
  N->n[0] = n;
  return e;
}
/* ---- schede arrivate dal Piano di studi: si salvano, poi l'attivita' che le portava si completa. Gira nel figlio ---- */
static int invia_spunta(const coda_voce *v);
static void schede_scrivi(void) {
  char p[120], b[512];
  for (int i = 0; i < RA.n; i++) {
    bool prima = true;
    for (int j = 0; j < i; j++) if (!strcmp(RA.p[j].t.id, RA.p[i].t.id)) prima = false;
    if (!prima) continue;
    sk_testa t, h;
    char *f = sk_unisci(&RA, RA.p[i].t.id, &t);
    if (!f) { pl_log("scheda: mancano dei pezzi, aspetto"); continue; }
    bool ok = false;
    static const char *const EST[] = { "nuova", "txt" };
    for (int k = 0; k < 2 && !ok; k++) {                    /* gia' presa la volta scorsa, ma la spunta non era partita? */
      snprintf(p, sizeof p, D_SCHEDE "/%s.%s", t.id, EST[k]);
      char *v = file_leggi(p, 2100, NULL);
      ok = v && sk_leggi_testa(v, &h, NULL) && h.inviata >= t.inviata && t.inviata;
      free(v);
    }
    if (!ok) {
      mkdir(pl_path(b, sizeof b, D_SCHEDE), 0755);
      snprintf(p, sizeof p, D_SCHEDE "/%s.nuova", t.id);
      ok = !pl_write_atomic(p, f, strlen(f));
      pl_log(ok ? "scheda ricevuta, %d byte" : "scheda non salvata (disco pieno?), %d byte", (int) strlen(f));
    }
    free(f);
    if (ok) for (int j = 0; j < RA.n; j++) if (!strcmp(RA.p[j].t.id, t.id) && RA.p[j].t.inviata <= t.inviata) {
      coda_voce v = { .op = OP_CHIUDI };
      strcpy(v.id, RA.p[j].attivita);
      invia_spunta(&v);
    }
  }
  sk_vuota(&RA);
}
static bool scarica_meteo(void) {
  char u[400];
  kd_resp r;
  snprintf(u, sizeof u, "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code"
           "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max,weather_code,sunrise,sunset&timezone=Europe%%2FRome&forecast_days=7", C.lat, C.lon);
  kd_weather w = { 0 };
  bool ok = !prendi("meteo", u, NULL, &r, 20, 65536) && r.status == 200 && r.body && !kd_parse_weather(r.body, &w);
  if (!ok) pl_log("meteo: codice %d %s", r.status, r.err);
  kd_resp_free(&r);
  if (!ok) return false;
  w.valid = true;
  snprintf(w.place, sizeof w.place, "%s", C.place);
  D.meteo = w;
  D.agg_meteo = time(NULL);
  return true;
}
static void scarica_ics(int oggi) {
  int da = kd_ymd_add(oggi / 100 * 100 + 1, -7), a = kd_ymd_add(oggi, 62);
  for (int s = 1; s < NSRC; s++) {
    if (s > C.n_ics) { D.n[s] = 0; continue; }
    char u[600], nome[16];
    kd_resp r;
    const char *q = C.ics_url[s - 1];
    if (!strncasecmp(q, "webcal://", 9)) snprintf(u, sizeof u, "https://%s", q + 9);
    else snprintf(u, sizeof u, "%s", q);
    snprintf(nome, sizeof nome, "ics%d", s);
    int n = -1;
    if (!prendi(nome, u, NULL, &r, 30, 8u << 20) && r.status == 200 && r.body) n = kd_parse_ics(r.body, C.ics_cat[s - 1], da, a, N->v[s], KD_MAX_ITEMS);
    if (n >= 0) { memcpy(D.v[s], N->v[s], sizeof D.v[s]); D.n[s] = n; }
    else pl_log("calendario %d: codice %d", s, r.status);  /* mai l'indirizzo: contiene una chiave privata */
    kd_resp_free(&r);
  }
}
static int data_locale(time_t t, int *ora);
/* lunedi' della settimana di oggi (AAAAMMGG); inizio = la sua mezzanotte locale */
static int lunedi_di(time_t t, time_t *inizio) {
  struct tm tm;
  if (!localtime_r(&t, &tm)) return 0;
  tm.tm_mday -= (tm.tm_wday + 6) % 7; tm.tm_hour = tm.tm_min = tm.tm_sec = 0; tm.tm_isdst = -1;
  time_t i = mktime(&tm);
  if (inizio) *inizio = i;
  return data_locale(i, NULL);
}
static void conti_salva(void) { memcpy(K.magia, "KDP1", 4); K.crc = crc32_(&K, offsetof(__typeof__(K), crc)); if (pl_write_atomic(F_CONTI, &K, sizeof K)) pl_log("conti: scrittura fallita"); }
static void conti_leggi(void) {
  char b[512];
  __typeof__(K) t;
  FILE *f = fopen(pl_path(b, sizeof b, F_CONTI), "rbe");
  if (f && fread(&t, 1, sizeof t, f) == sizeof t && !memcmp(t.magia, "KDP1", 4) && t.crc == crc32_(&t, offsetof(__typeof__(K), crc))) K = t;
  if (f) fclose(f);
}
static void conti_giorno(void) {        /* i conti di ieri e della settimana scorsa si azzerano */
  time_t t = time(NULL);
  if (!ora_ok(t)) return;
  int g = data_locale(t, NULL), l = lunedi_di(t, NULL);
  if (K.giorno != g) { K.giorno = g; K.oggi = 0; }
  if (K.lunedi != l) { K.lunedi = l; K.settimana = 0; }
}
/* solo la domenica: quante cose risultano completate su Todoist da lunedi'. Se non risponde, il riepilogo aspetta */
static void scarica_completate(void) {
  time_t t = time(NULL), da;
  struct tm tm;
  if (!localtime_r(&t, &tm) || tm.tm_wday || !ora_ok(t)) return;
  int l = lunedi_di(t, &da), cose = 0, lav = 0;
  char a[24], b[24], cur[512] = "", enc[1600], url[2000];
  gmtime_r(&da, &tm); strftime(a, sizeof a, "%Y-%m-%dT%H:%M:%SZ", &tm);
  t += 60; gmtime_r(&t, &tm); strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
  for (int p = 0; p < 5; p++) {
    kd_resp r;
    codifica(enc, sizeof enc, cur);
    snprintf(url, sizeof url, "https://api.todoist.com/api/v1/tasks/completed/by_completion_date?since=%s&until=%s&limit=200%s%s", a, b, cur[0] ? "&cursor=" : "", enc);
    bool ok = !prendi("completate", url, C.token, &r, 30, 4u << 20) && r.status == 200 && r.body && !kd_parse_completate(r.body, &cose, &lav, cur, sizeof cur);
    if (!ok) pl_log("riepilogo: codice %d %s", r.status, r.err);
    kd_resp_free(&r);
    if (!ok) return;
    if (!cur[0]) break;
  }
  D.rie_data = l; D.rie_cose = cose; D.rie_lavori = lav;
}
static int data_locale(time_t t, int *ora) {
  struct tm tm;
  if (!localtime_r(&t, &tm)) return 0;
  if (ora) *ora = tm.tm_hour;
  return (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
}

/* ---- lavoro in rete: gira in un processo figlio, cosi' il tocco resta vivo e un blocco della rete non ferma niente.
   Il figlio riceve una copia delle spunte da inviare e risponde su una pipe; scrive solo la cache dei dati.
   Le spunte su disco le scrive sempre e solo il processo principale: nessun dato e' condiviso fra i due. ---- */
typedef struct { uint8_t tipo, esito; coda_voce v; char nuovo[40]; } risposta;       /* tipo 1 = una spunta, 2 = fine (esito generale), 3 = una modifica (v.id e l'id nuovo) */
static int invia_spunta(const coda_voce *v) {
  char u[160], nome[64];
  kd_resp r;
  int k;
  snprintf(u, sizeof u, "https://api.todoist.com/api/v1/tasks/%s/%s", v->id, v->op == OP_CHIUDI ? "close" : "reopen");
  if (pl_fake()) {
    snprintf(nome, sizeof nome, "%s-%s", v->op == OP_CHIUDI ? "close" : "reopen", v->id);
    char b[512];
    FILE *f = fopen(pl_path(b, sizeof b, "/rete/inviate.log"), "ae");
    if (f) { fprintf(f, "%s\n", nome); fclose(f); }
    memset(&r, 0, sizeof r);
    r.status = 204;
    f = fopen(pl_path(b, sizeof b, "/rete/post.codice"), "re");
    if (f) { if (fscanf(f, "%d", &r.status) != 1) r.status = 0; fclose(f); }
    k = r.status >= 200 && r.status < 300 ? 0 : r.status ? -1 : -2;
  } else k = kd_post(u, C.token, "", &r, 25, 65536);
  /* 5xx: forse e' stata eseguita lo stesso. 400/403/404/410: riprovare non serve, vale solo per quell'attivita'; il token lo giudica 401 */
  int e = !k ? INV_OK : k == -2 || r.status >= 500 ? INV_AMBIGUO
          : r.status == 400 || r.status == 403 || r.status == 404 || r.status == 410 ? INV_OK
          : r.status == 401 ? INV_TOKEN : INV_RIPROVA;
  if (k) pl_log("spunta: codice %d %s", r.status, r.err);
  kd_resp_free(&r);
  return e;
}
/* gia' creata, ma la risposta si era persa? Si cerca lo stesso titolo fra le attivita' aperte. 1 si', 0 no, -1 non si sa */
static int gia_creata(const mod_voce *v, char *id, size_t len) {
  char cur[512] = "", enc[1600], url[1800], nome[24];
  for (int p = 0; p < MAX_PAGINE; p++) {
    kd_resp r;
    codifica(enc, sizeof enc, cur);
    snprintf(url, sizeof url, "https://api.todoist.com/api/v1/tasks?limit=200%s%s", cur[0] ? "&cursor=" : "", enc);
    if (p) snprintf(nome, sizeof nome, "todoist%d", p + 1); else strcpy(nome, "todoist");
    int k = !prendi(nome, url, C.token, &r, 30, 4u << 20) && r.status == 200 ? mod_trova(r.body, v, id, len, cur, sizeof cur) : -1;
    kd_resp_free(&r);
    if (k) return k;
    if (!cur[0]) return 0;
  }
  return 0;
}
/* una voce nuova o modificata. Prima di modificare si rilegge com'e' adesso: si toccano solo i campi cambiati */
static int invia_modifica(const mod_voce *v, char *nuovo, size_t len) {
  char u[160], nome[64], *j;
  kd_resp r;
  bool crea = v->op == MOD_CREA;
  nuovo[0] = 0;
  if (crea && v->forse) { int t = gia_creata(v, nuovo, len); if (t) return t > 0 ? INV_OK : INV_RIPROVA; }
  if (crea) { snprintf(u, sizeof u, "https://api.todoist.com/api/v1/tasks"); j = mod_json(v, NULL); }
  else {
    snprintf(u, sizeof u, "https://api.todoist.com/api/v1/tasks/%s", v->id);
    snprintf(nome, sizeof nome, "task-%s", v->id);
    bool ok = !prendi(nome, u, C.token, &r, 30, 1u << 20) && r.status == 200;
    int st = r.status;
    j = ok ? mod_json(v, r.body) : NULL;
    kd_resp_free(&r);
    if (!ok) { pl_log("modifica: lettura, codice %d", st); return st == 401 ? INV_TOKEN : st == 400 || st == 403 || st == 404 || st == 410 ? INV_NO : INV_RIPROVA; }
  }
  if (!j) return INV_RIPROVA;
  int k;
  if (pl_fake()) {
    char b[512];
    FILE *f = fopen(pl_path(b, sizeof b, "/rete/inviate.log"), "ae");
    if (f) { fprintf(f, "%s %s\n", crea ? "crea" : v->id, j); fclose(f); }
    prendi("creata", u, NULL, &r, 5, 65536);
    r.status = 200;
    f = fopen(pl_path(b, sizeof b, "/rete/post.codice"), "re");
    if (f) { if (fscanf(f, "%d", &r.status) != 1) r.status = 0; fclose(f); }
    k = r.status >= 200 && r.status < 300 ? 0 : r.status ? -1 : -2;
  } else k = kd_post(u, C.token, j, &r, 25, 1u << 20);
  free(j);
  int e = !k ? INV_OK : k == -2 || r.status >= 500 ? INV_AMBIGUO : r.status == 400 || r.status == 403 || r.status == 404 || r.status == 410 ? INV_NO : r.status == 401 ? INV_TOKEN : INV_RIPROVA;
  if (k) pl_log("%s: codice %d %s", crea ? "voce nuova" : "modifica", r.status, r.err);
  else if (crea && mod_id(r.body, nuovo, len) && gia_creata(v, nuovo, len) <= 0) nuovo[0] = 0;
  kd_resp_free(&r);
  return e;
}
/* ---- versione nuova del programma, gira nel figlio. Qui si scarica e si controlla soltanto: la mette al suo posto run.sh.
   INDIRIZZO/versione.txt: "KDASH numero", poi una riga "sha256 byte nome" per ognuno dei file; i file stanno in INDIRIZZO/vNUMERO/ */
static void aggiorna_programma(void) {
  static const char *const NOMI[] = { "kdash", "fbink", "run.sh", "wifi-on.sh", "wifi-off.sh" };
  char b[512], u[320], a[160], somme[5 * 90], riga[64];
  kd_resp r;
  int n = 0, rif = 0, k = 0;
  if (!C.agg_url[0]) return;
  snprintf(u, sizeof u, "%s/versione.txt", C.agg_url);
  int e = prendi("versione", u, NULL, &r, 20, 4096);
  if (e || r.status != 200 || !r.body) { if (r.status && r.status != 404) pl_log("versione nuova: codice %d", r.status); kd_resp_free(&r); return; }
  char testo[4097];
  snprintf(testo, sizeof testo, "%s", r.body);
  kd_resp_free(&r);
  if (sscanf(testo, "KDASH %d", &n) != 1 || n <= KDASH_VERS || n > 99999) return;
  FILE *f = fopen(pl_path(b, sizeof b, F_RIFIUTATA), "re");
  if (f) { if (fscanf(f, "%d", &rif) != 1) rif = 0; fclose(f); }
  if (n == rif || !access(pl_path(b, sizeof b, NUOVO "/pronto"), F_OK)) return;
  mkdir(pl_path(b, sizeof b, NUOVO), 0755);
  somme[0] = 0;
  for (; k < 5; k++) {
    char sha[65] = "", nome[24] = "";
    long byte = 0;
    bool trovato = false;
    for (const char *p = testo; p && *p && !trovato; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
      trovato = sscanf(p, "%64[0-9a-f] %ld %23[a-z.-]", sha, &byte, nome) == 3 && strlen(sha) == 64 && !strcmp(nome, NOMI[k]);
    if (!trovato || byte < 16 || byte > 6 << 20) { pl_log("versione %d: elenco incompleto (%s)", n, NOMI[k]); break; }
    snprintf(u, sizeof u, "%s/v%d/%s", C.agg_url, n, NOMI[k]);
    snprintf(a, sizeof a, "f-%s", NOMI[k]);
    unsigned char h[32];
    char hx[65];
    bool ok = !prendi(a, u, NULL, &r, 180, (size_t) byte + 1) && r.status == 200 && r.body && r.len == (size_t) byte && !mbedtls_sha256((const unsigned char *) r.body, r.len, h, 0);
    for (int i = 0; ok && i < 32; i++) snprintf(hx + 2 * i, 3, "%02x", h[i]);
    if (ok && strcmp(hx, sha)) ok = false;
    snprintf(a, sizeof a, NUOVO "/%s", NOMI[k]);
    if (ok && pl_write_atomic(a, r.body, r.len)) { pl_log("versione %d: disco pieno?", n); ok = false; }
    else if (!ok) pl_log("versione %d: %s non arrivato bene (codice %d)", n, NOMI[k], r.status);
    kd_resp_free(&r);
    if (!ok) break;
    size_t l = strlen(somme);
    snprintf(somme + l, sizeof somme - l, "%s  %s\n", sha, NOMI[k]);
  }
  if (k < 5) return;
  snprintf(riga, sizeof riga, "%d\n", n);
  if (!pl_write_atomic(NUOVO "/sha256.txt", somme, strlen(somme)) && !pl_write_atomic(NUOVO "/pronto", riga, strlen(riga))) pl_log("versione %d scaricata", n);
}
/* legge l'elenco lasciato dalla ricerca */
static void reti_trovate(void) {
  char *t = file_leggi(PL_TMP "/reti.txt", 65536, NULL);
  nvicine = t ? sk_reti(t, vicine, 8) : 0;
  free(t);
  pl_rete R[RETI_MAX + 1];
  int n = reti_note(R);
  for (int i = 0; i < nvicine; i++) for (int k = 0; k < n; k++) if (!strcmp(vicine[i].nome, R[k].ssid)) vicine[i].nota = true;
  memset(R, 0, sizeof R);
  snprintf(wifi_nota, sizeof wifi_nota, "%s", nvicine ? "" : "Nessuna rete a 2,4 GHz qui vicino");
}
static bool rispondi(int fd, const risposta *r) { return write(fd, r, sizeof *r) == (ssize_t) sizeof *r; }
static esito in_rete(int fd, const coda_voce *v, int nv, const mod_voce *mv, int nm, bool tutto, const pl_rete *nuova) {
  int64_t t0 = pl_mono();
  pl_rete R[RETI_MAX + 1];
  int nr = nuova ? 1 : reti_note(R);
  int w = pl_wifi_on(nuova ? nuova : R, nr), fatte = 0;
  memset(R, 0, sizeof R);
  esito e = w == WF_OK ? ES_OK : w == WF_MODULO ? ES_MODULO : w == WF_NON_TROVATA ? ES_NONTROVATA : w == WF_PASSWORD ? ES_PASSWORD : w == WF_IP ? ES_IP : ES_ALTRO;
  if (e == ES_OK && (tutto || !ora_ok(time(NULL))) && !pl_fake() && !kd_time_sync()) {
    char *a[] = { "hwclock", "-w", "-u", NULL };
    if (pl_run(a, 10)) pl_log("hwclock: non riesco a salvare l'ora");
  }
  bool ko = false;
  for (int i = 0; i < nm; i++) {
    risposta r = { .tipo = 3, .esito = INV_RIPROVA };
    strcpy(r.v.id, mv[i].id);
    if (e == ES_OK) r.esito = (uint8_t) invia_modifica(&mv[i], r.nuovo, sizeof r.nuovo);
    if (r.esito == INV_TOKEN) e = ES_TOKEN;
    ko |= r.esito == INV_RIPROVA || r.esito == INV_AMBIGUO;
    rispondi(fd, &r);
  }
  for (int i = 0; i < nv; i++) {
    risposta r = { .tipo = 1, .esito = INV_RIPROVA, .v = v[i] };
    if (e == ES_OK) r.esito = (uint8_t) invia_spunta(&v[i]);
    if (r.esito == INV_TOKEN) e = ES_TOKEN;
    fatte += r.esito == INV_OK;
    ko |= r.esito == INV_RIPROVA || r.esito == INV_AMBIGUO;
    rispondi(fd, &r);
  }
  if (e == ES_OK && ko && !tutto) e = ES_SERVER;        /* cosi' valgono le attese 5/10/20 minuti */
  if (e == ES_OK && tutto) {
    N = calloc(1, sizeof *N);
    e = N ? scarica_todoist() : ES_SERVER;
    if (e == ES_OK) {
      memcpy(D.v[0], N->v[0], sizeof D.v[0]);
      D.n[0] = N->n[0];
      memcpy(D.cfg_json, N->cfg_json, sizeof D.cfg_json);
      if (kd_orario_letto.n) D.orario = kd_orario_letto;
      D.agg = time(NULL);
      carica_config();
    }
    if (e == ES_OK) schede_scrivi();
    if (e == ES_OK) scarica_completate();
    if (C.show_meteo) scarica_meteo();
    if (N) scarica_ics(data_locale(time(NULL), NULL));
    cache_scrivi();
    if (e == ES_OK) aggiorna_programma();
  }
  pl_wifi_off();
  static const char *const nomi[] = { "", "ok", "Wi-Fi non si accende", "rete non trovata", "password Wi-Fi errata", "niente indirizzo IP", "collegamento fallito", "token rifiutato", "Todoist non risponde" };
  pl_log("%s: %s, %d s, %d attivita', batteria %d, spunte %d/%d", tutto ? "aggiornamento" : "invio spunte", nomi[e], (int) (pl_mono() - t0), (int) D.n[0], pl_battery(), fatte, nv);
  return e;
}
static struct { pid_t pid; int fd; bool tutto; int64_t t0; size_t pieni; uint8_t buf[sizeof(risposta)]; coda_voce v[CODA_MAX]; int nv; mod_voce mv[MOD_MAX]; int nm; int modo; bool finito; esito e; } FI = { .pid = -1, .fd = -1 };
static int scrivi_spunte(const void *p, size_t n) { return pl_write_atomic(F_SPUNTE, p, n); }
static void salva_spunte(void) { if (coda_salva(&S, scrivi_spunte)) pl_log("spunte: scrittura fallita (disco pieno?)"); }
static int scrivi_modif(const void *p, size_t n) { return pl_write_atomic(F_MODIF, p, n); }
static void salva_modif(void) { if (mod_salva(&MF, scrivi_modif)) pl_log("modifiche: scrittura fallita (disco pieno?)"); }
static int in_attesa(void) { return coda_attesa(&S) + mod_attesa(&MF); }
static void segno_vita(void);
static int disegna(bool tocco);
/* modo: 0 normale, 1 cerca le reti vicine, 2 prova una rete nuova (e se va scarica tutto) */
static bool figlio_parti(bool tutto, int modo) {
  int p[2];
  if (FI.pid > 0 || pipe2(p, O_CLOEXEC)) return false;
  FI.modo = modo;
  FI.nv = FI.nm = 0;
  if (!modo) {
  FI.nv = coda_prendi(&S, FI.v, CODA_MAX);
  FI.nm = mod_prendi(&MF, FI.mv, MOD_MAX);
  if (FI.nm) salva_modif();
  }
  if (FI.nv) salva_spunte();             /* "in invio" sul disco PRIMA di inviare */
  pid_t f = fork();
  if (f < 0) {
    for (int i = 0; i < FI.nv; i++) coda_esito(&S, &FI.v[i], INV_RIPROVA);
    for (int i = 0; i < FI.nm; i++) mod_esito(&MF, FI.mv[i].id, INV_RIPROVA, NULL);
    close(p[0]); close(p[1]);
    return false;
  }
  if (!f) {
    close(p[0]);
    prctl(PR_SET_PDEATHSIG, SIGKILL);    /* mai un figlio orfano che usa il Wi-Fi del programma ripartito */
    alarm(tutto ? 900 : 600);
    risposta r = { .tipo = 2 };
    if (modo == 1) { r.esito = (uint8_t) pl_wifi_cerca(); pl_wifi_off(); }
    else r.esito = (uint8_t) in_rete(p[1], FI.v, FI.nv, FI.mv, FI.nm, tutto, modo == 2 ? &prova : NULL);
    rispondi(p[1], &r);
    _exit(0);
  }
  close(p[1]);
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  FI.pid = f; FI.fd = p[0]; FI.tutto = tutto; FI.t0 = pl_mono(); FI.pieni = 0; FI.finito = false; FI.e = ES_ALTRO;
  pl_figlio(p[0]);
  return true;
}
/* vero quando il figlio ha concluso (bene o male) */
static bool figlio_leggi(void) {
  if (FI.pid <= 0) return false;
  for (;;) {
    ssize_t k = read(FI.fd, FI.buf + FI.pieni, sizeof FI.buf - FI.pieni);
    if (k < 0 && errno == EINTR) continue;
    if (k < 0 && errno == EAGAIN) return false;
    if (k <= 0) break;
    if ((FI.pieni += (size_t) k) < sizeof FI.buf) continue;
    risposta r;
    memcpy(&r, FI.buf, sizeof r);
    FI.pieni = 0;
    if (r.tipo == 2) { FI.finito = true; FI.e = (esito) r.esito; }
    else if (r.tipo == 3) {
      r.v.id[sizeof r.v.id - 1] = r.nuovo[sizeof r.nuovo - 1] = 0;
      bool crea = !strncmp(r.v.id, MOD_LOC, 4);
      mod_esito(&MF, r.v.id, r.esito, r.nuovo);
      if (r.esito == INV_NO) pl_log("modifica rifiutata da Todoist");
      if (crea && ((r.esito == INV_OK && r.nuovo[0]) || r.esito == INV_NO)) {      /* da adesso ha il suo id vero */
        coda_rinomina(&S, r.v.id, r.esito == INV_OK ? r.nuovo : "");
        if (!strcmp(aperto, r.v.id)) strcpy(aperto, r.nuovo);
        if (!strcmp(chi, r.v.id) && r.nuovo[0]) strcpy(chi, r.nuovo);
        salva_spunte();
      }
      if (!FI.tutto && (r.esito == INV_OK || r.esito == INV_NO)) riaperta = true;    /* si rilegge tutto: orari e nomi come li vede Todoist */
      for (int i = 0; i < FI.nm; i++) if (!strcmp(FI.mv[i].id, r.v.id)) { FI.mv[i] = FI.mv[--FI.nm]; break; }
      salva_modif();
    } else {
      coda_esito(&S, &r.v, r.esito);
      if (r.v.op == OP_RIAPRI && r.esito == INV_OK && !FI.tutto) riaperta = true;
      for (int i = 0; i < FI.nv; i++) if (!strcmp(FI.v[i].id, r.v.id)) { FI.v[i] = FI.v[--FI.nv]; break; }
      salva_spunte();
    }
  }
  int st = 0;
  waitpid(FI.pid, &st, 0);
  close(FI.fd);
  pl_figlio(-1);
  if (!FI.finito) {
    pl_log("lavoro in rete interrotto (stato %d)", st);
    for (int i = 0; i < FI.nv; i++) coda_esito(&S, &FI.v[i], INV_AMBIGUO);
    if (FI.nv) salva_spunte();
    for (int i = 0; i < FI.nm; i++) mod_esito(&MF, FI.mv[i].id, INV_AMBIGUO, NULL);
    if (FI.nm) salva_modif();
    pl_wifi_off();
  }
  FI.pid = -1; FI.fd = -1;
  if (FI.modo == 1) { reti_trovate(); return true; }
  if (FI.modo == 2) {
    bool va = FI.e == ES_OK || FI.e == ES_SERVER || FI.e == ES_TOKEN;                             /* il Wi-Fi c'e', il resto e' un altro discorso */
    if (va) { rete_nota(&prova); snprintf(rete_ora, sizeof rete_ora, "%.32s", prova.ssid); snprintf(wifi_nota, sizeof wifi_nota, "Collegato a %.32s", prova.ssid); }
    else snprintf(wifi_nota, sizeof wifi_nota, "%s", FI.e == ES_PASSWORD ? "Password sbagliata: riprova" : FI.e == ES_NONTROVATA ? "Rete non trovata: \xC3\xA8 troppo lontana?" : FI.e == ES_IP ? "Collegato, ma la rete non risponde" : "Collegamento non riuscito: riprova");
    memset(&prova, 0, sizeof prova);
    if (!va) return true;                /* restano valide le reti di prima */
  }
  if (FI.e == ES_OK) rete_leggi();
  if (FI.tutto || FI.e != ES_OK) {
    if (FI.e == ES_OK) falliti = 0; else falliti++;
    pwd_falliti = FI.e == ES_PASSWORD ? pwd_falliti + 1 : 0;
    ultimo = FI.e;
  }
  if (FI.tutto) { cache_leggi(F_CACHE_TMP); carica_config(); schede_leggi(); dati_nuovi = true; }
  if (FI.tutto && FI.e == ES_OK) { int n0 = MF.n; mod_pulisci(&MF); if (MF.n != n0) salva_modif(); }
  if (FI.tutto && FI.e == ES_OK && coda_incerte(&S)) { coda_verifica(&S, D.v[0], D.n[0]); salva_spunte(); }
  return true;
}
static void figlio_ferma(void) {          /* spegnimento durante un lavoro in rete */
  if (FI.pid <= 0) return;
  kill(FI.pid, SIGKILL);
  fcntl(FI.fd, F_SETFL, 0);              /* aspetta davvero la fine: poi si spegne il Wi-Fi */
  figlio_leggi();
}

/* ---- modello e schermo ---- */
static void messaggio(char *m, size_t n) {
  m[0] = 0;
  if (cfg_rc == -1) snprintf(m, n, "Mancano le impostazioni\nNon trovo il file impostazioni.txt nella cartella .adds/kdash");
  else if (cfg_rc == -4) snprintf(m, n, "Mancano le impostazioni\nServono nome del Wi-Fi e token di Todoist in impostazioni.txt");
  else if (!cfg_rc && C.assistenza) snprintf(m, n, "In assistenza\nBatteria %d%%, %s. Non ripristinare e non togliere la scheda di memoria", pl_battery(), pl_in_carica() ? "in carica" : "non in carica");
  else if (cfg_rc) snprintf(m, n, "Impostazioni da correggere\nControlla nome Wi-Fi (max 32), password (da 8 a 63) e token in impostazioni.txt");
  else if (ultimo == ES_TOKEN) snprintf(m, n, "Token Todoist rifiutato\nCopiane uno nuovo da Todoist, Impostazioni, Integrazioni, Sviluppatore");
  else if (ultimo == ES_PASSWORD && (!D.agg || pwd_falliti >= 3)) snprintf(m, n, "Password Wi-Fi errata\nControlla WIFI_PASSWORD in impostazioni.txt");
  else if (D.agg) return;              /* ci sono dati: si mostrano quelli, il piede dice "senza rete" */
  else switch (ultimo) {
    case ES_MAI: snprintf(m, n, "Un attimo\nMi collego al Wi-Fi e scarico le attivit\xC3\xA0"); break;
    case ES_NONTROVATA: snprintf(m, n, "Wi-Fi non trovato\nNon vedo \xC2\xAB%.32s\xC2\xBB. Deve essere una rete a 2,4 GHz", C.wifi_ssid); break;
    case ES_MODULO: snprintf(m, n, "Il Wi-Fi non si accende\nRiprovo tra poco. Se continua, spegni e riaccendi il Kobo"); break;
    case ES_IP: snprintf(m, n, "Collegato ma senza internet\nIl router non mi d\xC3\xA0 un indirizzo. Riprovo tra poco"); break;
    case ES_SERVER: snprintf(m, n, "Todoist non risponde\nRiprovo tra poco. Controlla che il Wi-Fi abbia internet"); break;
    default: snprintf(m, n, "Wi-Fi non collegato\nRiprovo tra poco. Per provare subito premi il tasto accensione");
  }
}
static int modello(kd_model *m, kd_item *tt) {
  time_t t = time(NULL);
  memset(m, 0, sizeof *m);
  m->items = tt;
  m->today = ora_ok(t) ? data_locale(t, NULL) : 0;
  /* a mezzanotte le fatte di ieri si dimenticano: vanno tolte anche dai dati vecchi, o tornerebbero da fare */
  if (m->today && S.giorno && m->today != S.giorno)
    for (int k = 0; k < S.nf; k++) for (int i = 0; !S.incerta[k] && i < D.n[0]; i++)
      if (!S.f[k].job && !strcmp(D.v[0][i].id, S.f[k].id) && D.v[0][i].date == S.f[k].date) { memmove(&D.v[0][i], &D.v[0][i + 1], (size_t) (--D.n[0] - i) * sizeof(kd_item)); break; }
  int n = 0;
  for (int s = 0; s < NSRC; s++) for (int i = 0; i < D.n[s]; i++) kd_push(tt, KD_MAX_ITEMS, &n, &D.v[s][i]);
  n = mod_fondi(&MF, tt, n, KD_MAX_ITEMS);
  coda_giorno(&S, m->today);
  n = coda_fondi(&S, tt, n, KD_MAX_ITEMS, m->today);
  kd_sort(tt, n);
  m->n = n;
  if (D.meteo.valid && t - D.agg_meteo < METEO_VALE && t >= D.agg_meteo - 3600) m->weather = D.meteo;
  if (D.agg) {
    time_t a = (time_t) D.agg;
    struct tm tm;
    if (localtime_r(&a, &tm)) strftime(m->updated, sizeof m->updated, "%H:%M", &tm);
  }
  static int bat_vista = -1;                /* in standby la percentuale resta ferma: un ridisegno in meno */
  m->charging = pl_in_carica();
  static int riposo;
  if ((!standby && !scura) || m->charging || bat_vista < 0 || riposo != standby + 2 * scura) bat_vista = pl_battery();
  riposo = standby + 2 * scura;
  m->battery = bat_vista;
  m->standby = standby; m->scura = scura;
  m->busy = FI.pid > 0 && FI.tutto;
  m->light = luce;
  strcpy(m->version, KDASH_NOME);
  m->offline = ultimo > ES_OK && ultimo != ES_TOKEN;
  if (ora_ok(t)) {
    struct tm q;
    if (localtime_r(&t, &q)) {
      strftime(m->ora, sizeof m->ora, "%H:%M", &q);
      snprintf(m->frase, sizeof m->frase, "%s", kd_frase(q.tm_yday + q.tm_year * 7));
      conti_giorno();
      if (!q.tm_wday && D.rie_data && D.rie_data == lunedi_di(t, NULL) && K.rie_visto != m->today) {
        m->rie = true; m->rie_fatte = D.rie_cose; m->rie_lavori = D.rie_lavori; m->rie_pomo = K.settimana;
        for (int i = 0; i < D.n[0]; i++) if (D.v[0][i].job && D.v[0][i].date >= D.rie_data && D.v[0][i].date <= m->today) m->rie_lavori++;
      }
    }
  }
  m->scrivi = W;
  m->studio = &ST;
  m->menu = menu;
  memcpy(m->reti, vicine, sizeof vicine); m->nreti = nvicine;
  snprintf(m->rete, sizeof m->rete, "%s", vista_tocco == VIEW_SCRIVI && W.modo == SCRIVI_WIFI ? prova.ssid : rete_ora[0] ? rete_ora : C.wifi_ssid);
  snprintf(m->wifi_nota, sizeof m->wifi_nota, "%s", wifi_nota);
  m->aperto = -1;
  for (int i = 0; aperto[0] && i < n; i++) if (!strcmp(tt[i].id, aperto)) m->aperto = i;
  int64_t rs = !P.fase ? POMO_S(1) : P.fermo ? P.resta : P.fine - pl_mono();
  m->pomo_fase = P.fase; m->pomo_fermo = P.fermo; m->pomo_tot = POMO_S(P.fase) / minuto; m->pomo_fatti = K.oggi;
  m->pomo_min = rs <= 0 ? 0 : (int) ((rs + minuto - 1) / minuto);
  messaggio(m->message, sizeof m->message);
  if (!m->today && !m->message[0] && ultimo == ES_MAI) snprintf(m->message, sizeof m->message, "Un attimo\nMi collego al Wi-Fi per sapere che ore sono");
  return m->today;
}
/* 0 fatto o niente da fare, -1 schermo non aggiornato. tocco = dopo una spunta: righe ferme e solo il riquadro cambiato. */
static int disegna(bool tocco) {
  int oggi = modello(&M, tutti);
  if (oggi != giorno_vista) { giorno_vista = oggi; if (vista_tocco != VIEW_POMODORO && vista_tocco != VIEW_SCRIVI && vista_tocco != VIEW_LEGGI) vista_tocco = -1; }
  kd_render_page(pagina_poi);
  kd_render_month(mese);
  kd_config c = C;
  if (vista_tocco >= 0) c.view = (kd_view) vista_tocco;
  static bool fermo;                     /* resta vero finche' non c'e' un ridisegno completo, altrimenti le righe salterebbero */
  if (c.view == VIEW_SCRIVI || c.view == VIEW_POMODORO || c.view == VIEW_LEGGI) tocco = fermo = false;
  if (tocco) fermo = true;
  kd_render_keep_order(fermo);
  if (kd_render(&M, &c, px)) { pl_log("disegno fallito"); return -1; }
  size_t sopra = (size_t) KD_FOOTER_Y * KD_W, tot = (size_t) KD_H * KD_W;
  bool diverso = !ho_mostrato || memcmp(px, mostrato, sopra), pieno = !ho_mostrato || oggi != giorno_pieno || (diverso && !tocco);
  /* cambi piccoli e regolari: senza lampeggio, e un ridisegno completo ogni tanto per le ombre */
  static int leggeri;
  bool leggero = false;
  static int vista_prima = -1;
  static bool menu_prima;
  const bool scrivo = c.view == VIEW_SCRIVI && vista_prima == VIEW_SCRIVI, leggo = c.view == VIEW_LEGGI && vista_prima == VIEW_LEGGI && !menu_prima && leggeri < 7, tendo = M.menu;
  menu_prima = M.menu;
  vista_prima = (int) c.view;
  if (diverso && ho_mostrato && oggi == giorno_pieno && !tocco) {
    /* il pomodoro no: ogni minuto un ridisegno completo, altrimenti sotto il numero nuovo si vede ancora quello vecchio */
    if (c.view == VIEW_GIORNO && leggeri < 60) {      /* e' cambiato solo l'orologio? */
      int xa = 44 + (C.show_meteo ? 480 : 984) - 190, xb = xa + 160;
      leggero = true;
      for (int y = 0; leggero && y < KD_FOOTER_Y; y++) {
        const uint8_t *a = px + (size_t) y * KD_W, *b = mostrato + (size_t) y * KD_W;
        if (y < 80 || y > 126) leggero = !memcmp(a, b, KD_W);
        else leggero = !memcmp(a, b, (size_t) xa) && !memcmp(a + xb, b + xb, (size_t) (KD_W - xb));
      }
    }
    if (leggero) pieno = false;
  }
  if ((leggo || tendo) && diverso && ho_mostrato) { leggero = true; pieno = false; }      /* pagine: lampeggio una volta ogni tanto. Tendina: compare in un colpo */
  if (scrivo && diverso && ho_mostrato && !fermo) { leggero = true; pieno = false; }     /* tastiera: mai lampeggi mentre si scrive */
  if (pieno && fermo) {
    fermo = false;
    kd_render_keep_order(false);
    if (kd_render(&M, &c, px)) return -1;
  }
  if (!pieno && diverso) {
    int x0 = KD_W, x1 = -1, y0 = KD_H, y1 = -1;
    for (int y = 0; y < KD_FOOTER_Y; y++) {
      const uint8_t *a = px + (size_t) y * KD_W, *b = mostrato + (size_t) y * KD_W;
      if (!memcmp(a, b, KD_W)) continue;
      if (y < y0) y0 = y;
      y1 = y;
      int i = 0, j = KD_W - 1;
      while (a[i] == b[i]) i++;
      while (a[j] == b[j]) j--;
      if (i < x0) x0 = i;
      if (j > x1) x1 = j;
    }
    x0 &= ~7; x1 |= 7; y0 &= ~7; y1 |= 7;   /* il controllore dello schermo lavora a blocchi di 8 */
    if (x1 >= KD_W) x1 = KD_W - 1;
    if (y1 >= KD_FOOTER_Y) y1 = KD_FOOTER_Y - 1;
    if (pl_show_rect(px, x0, y0, x1 - x0 + 1, y1 - y0 + 1, scrivo)) return -1;
    memcpy(mostrato, px, sopra);
    if (leggero) leggeri++; else parziali++;
    if (dati_nuovi && !scrivo) pl_tocchi_scarta();
    dati_nuovi = false;
  }
  if (!pieno && !memcmp(px + sopra, mostrato + sopra, tot - sopra)) return 0;
  if (!pieno && (tocco || scrivo)) return 0;          /* il piede puo' aspettare */
  static int vista_su = -1;              /* una pagina rimasta ferma piu' di un minuto lascia l'ombra */
  static int64_t da;
  static bool scuro_prima;
  if (pieno && (M.standby || M.scura) != scuro_prima) { scuro_prima = M.standby || M.scura; pulizia = true; }
  if (pieno && (oggi != giorno_pieno || (vista_su != (int) c.view && pl_mono() - da > 60))) pulizia = true;
  if (pl_show(px, pieno ? pulizia ? 2 : 1 : 0)) return -1;
  if (pieno) { pulizia = false; if (vista_su != (int) c.view) { vista_su = (int) c.view; da = pl_mono(); } }
  memcpy(mostrato, px, tot);
  if (pieno) { leggeri = 0; giorno_pieno = oggi; parziali = 0; dati_nuovi = false; pl_tocchi_scarta(); }   /* tocchi fatti sulle righe di prima */
  ho_mostrato = true;
  return 0;
}
static int giorno_fra(int oggi, int k) {     /* AAAAMMGG fra k giorni */
  struct tm tm = { .tm_year = oggi / 10000 - 1900, .tm_mon = oggi / 100 % 100 - 1, .tm_mday = oggi % 100 + k, .tm_hour = 12, .tm_isdst = -1 };
  return data_locale(mktime(&tm), NULL);
}
static void apri_tastiera(int modo, const kd_item *it) {
  if (modo == SCRIVI_MODIFICA) kd_scrivi_voce(&W, it, M.today);
  else kd_scrivi_apri(&W, modo, !it ? "" : modo == SCRIVI_DOVE ? it->dove : modo == SCRIVI_PAGA ? it->paga : it->note);
  snprintf(chi, sizeof chi, "%s", it ? it->id : "");
  prima_di_scrivere = vista_tocco < 0 ? (int) C.view : vista_tocco;
  vista_tocco = VIEW_SCRIVI;
}
/* tasto Salva: prepara la voce per la coda. Si segnano solo i campi cambiati davvero */
static void salva_testo(void) {
  mod_voce v;
  memset(&v, 0, sizeof v);
  size_t n = strlen(W.testo);
  while (n && W.testo[n - 1] == ' ') W.testo[--n] = 0;
  const kd_item *it = NULL;
  for (int i = 0; chi[0] && i < M.n; i++) if (!strcmp(tutti[i].id, chi)) it = &tutti[i];
  int torna = prima_di_scrivere;
  if (W.modo == SCRIVI_WIFI) {
    snprintf(prova.pass, sizeof prova.pass, "%s", W.testo);
    memset(&W, 0, sizeof W);
    snprintf(wifi_nota, sizeof wifi_nota, "Mi collego a %.32s\xE2\x80\xA6", prova.ssid);
    vista_tocco = VIEW_WIFI;
    return;
  }
  if (W.modo == SCRIVI_APPUNTO) {
    if (ST.sel >= 0 && ST.sel < ST.ns) { snprintf(ST.segni[ST.sel].nota, sizeof ST.segni[0].nota, "%.*s", (int) sizeof ST.segni[0].nota - 1, W.testo); st_sporco = true; studio_salva(); }
    vista_tocco = VIEW_LEGGI;
    return;
  }
  if (chi[0] && !it) pl_log("la voce da modificare non c'e' piu'");
  else if (W.modo == SCRIVI_NUOVA || W.modo == SCRIVI_MODIFICA) {
    if (!n) return;
    kd_scrivi z;
    if (it) kd_scrivi_voce(&z, it, M.today);
    bool scritto = !it || strcmp(z.testo, W.testo), hm = it && strlen(it->time) == 5 && it->time[2] == ':';
    char ora[6], tit[200];
    int data = W.giorno == SENZA_DATA ? 0 : W.giorno == ALTRO_GIORNO && W.data ? W.data : giorno_fra(M.today, W.giorno);
    kd_scrivi_ora(W.testo, tit, sizeof tit, ora);
    if (!scritto) { strcpy(tit, it->title); strcpy(ora, hm ? it->time : ""); }
    if (!tit[0] || !data) { if (scritto && (!tit[0] || ora[0])) snprintf(tit, sizeof tit, "%s", W.testo); ora[0] = 0; }
    snprintf(v.titolo, sizeof v.titolo, "%s", tit);
    if (it) snprintf(v.prima, sizeof v.prima, "%s", it->title);
    v.cat = (int32_t) W.cat; v.data = data; strcpy(v.ora, ora);
    if (!it) v.campi = M_TITOLO | M_DATA | M_CAT;
    else {
      if (strcmp(tit, it->title)) v.campi |= M_TITOLO;
      if (!W.fisso && (W.giorno != z.giorno || (scritto && strcmp(ora, hm ? it->time : "")))) v.campi |= M_DATA;
      if (W.cat != z.cat) v.campi |= M_CAT;
    }
    if (!it) { torna = data == M.today ? VIEW_GIORNO : VIEW_POI; pagina_poi = 0; }
    else if (torna == VIEW_LAVORO && v.campi & M_CAT && (W.cat == CAT_FARE || W.cat == CAT_SCUOLA)) torna = prima_del_lavoro;   /* non e' piu' un lavoro */
  } else if (it) {
    v.campi = W.modo == SCRIVI_DOVE ? M_DOVE : W.modo == SCRIVI_PAGA ? M_PAGA : M_NOTE;
    if (W.modo == SCRIVI_DOVE) snprintf(v.dove, sizeof v.dove, "%.*s", (int) sizeof v.dove - 1, W.testo);
    else if (W.modo == SCRIVI_PAGA) snprintf(v.paga, sizeof v.paga, "%.*s", (int) sizeof v.paga - 1, W.testo);
    else snprintf(v.note, sizeof v.note, "%s", W.testo);
    if (!strcmp(W.testo, W.modo == SCRIVI_DOVE ? it->dove : W.modo == SCRIVI_PAGA ? it->paga : it->note)) v.campi = 0;
  }
  if (it) strcpy(v.id, it->id);
  if (v.campi) {
    if (!mod_metti(&MF, &v)) { pl_log("troppe modifiche in attesa"); return; }     /* il testo resta sullo schermo */
    salva_modif();
  }
  vista_tocco = torna;
}
/* ritorna: 0 niente, 1 spunta cambiata, 2 vista cambiata, 3 aggiorna subito */
static int tocchi(void) {
  int x, y, es = 0;
  bool tasti = false;                    /* tasti premuti ma non ancora disegnati: si disegna quando non ce ne sono altri in fila */
  if (standby) { while (pl_tocco(&x, &y)) {} return 0; }         /* bloccato: si riapre solo col tasto */
  while (pl_tocco(&x, &y)) {
    ultimo_tocco = pl_mono();
    if (M.message[0] && vista_tocco != VIEW_POMODORO) { es = 3; continue; }                       /* schermata di avviso: toccare = riprova */
    kd_hit h[64];
    int n = kd_hits(h, 64);
    for (int i = 0; i < n; i++) {
      if (x < h[i].x || y < h[i].y || x >= h[i].x + h[i].w || y >= h[i].y + h[i].h) continue;
      const int az = h[i].action;
      if (menu && az != HIT_LUCE && az != HIT_REFRESH) { menu = false; es = 2; if (az == HIT_VIEW_POMODORO || az == HIT_VIEW_WIFI || az == HIT_STUDIO) pagina_poi = 0; }
      if (az == HIT_MENU) { menu = true; es = 2; }
      else if (az == HIT_MENU_CHIUDI) es = 2;
      else if (az == HIT_STANDBY) return 4;
      else if (az == HIT_SCURO) {
        scura = !scura; pulizia = true;
        if (scura) { memset(&P, 0, sizeof P); studio_salva(); }
        pl_log(scura ? "modalita' scura" : "modalita' chiara");
        disegna(false);
        return scura ? 0 : 3;
      }
      else if (az == HIT_VIEW_WIFI) { vista_tocco = VIEW_WIFI; nvicine = 0; wifi_nota[0] = 0; cerca_reti = true; in_standby(false); es = 2; }
      else if (az == HIT_RETE && h[i].item >= 0 && h[i].item < nvicine && !prova.ssid[0]) {
        const kd_rete *r = &vicine[h[i].item];
        pl_rete R[RETI_MAX + 1];
        int n = reti_note(R), k = 0;
        while (k < n && strcmp(R[k].ssid, r->nome)) k++;
        if (r->azienda) snprintf(wifi_nota, sizeof wifi_nota, "Questa rete vuole utente e password: non posso");
        else {
          strcpy(prova.ssid, r->nome); prova.pass[0] = 0;
          if (k < n && !strstr(wifi_nota, "sbagliata")) prova = R[k];                             /* gia' salvata: si ricollega senza chiedere */
          if (r->chiusa && !prova.pass[0]) { kd_scrivi_apri(&W, SCRIVI_WIFI, ""); chi[0] = 0; prima_di_scrivere = VIEW_WIFI; vista_tocco = VIEW_SCRIVI; }
          else snprintf(wifi_nota, sizeof wifi_nota, "Mi collego a %.32s\xE2\x80\xA6", prova.ssid);
        }
        memset(R, 0, sizeof R);
        es = 2;
      }
      else if (az >= HIT_STUDIO && az <= HIT_INDIETRO) {
        const int prima = vista_tocco;
        if (az == HIT_SCHEDA && !scheda_apri(h[i].item)) { pl_log("scheda illeggibile"); break; }
        if (az == HIT_LEGGI && h[i].item == LEGGI_NOTA) {
          if (ST.sel < 0 || ST.sel >= ST.ns) break;
          kd_scrivi_apri(&W, SCRIVI_APPUNTO, ST.segni[ST.sel].nota); chi[0] = 0; prima_di_scrivere = VIEW_LEGGI; vista_tocco = VIEW_SCRIVI;
        } else {
          const int p0 = ST.parola, n0 = ST.ns, m0 = ST.misura;
          kd_segno u0 = ST.ns ? ST.segni[ST.ns - 1] : (kd_segno) { 0 };
          vista_tocco = kd_studio_tocca(&ST, prima, az, h[i].item, x, y);
          if (prima == VIEW_LEGGI && (p0 != ST.parola || n0 != ST.ns || m0 != ST.misura || (ST.ns && memcmp(&u0, &ST.segni[ST.ns - 1], sizeof u0)))) st_sporco = true;
          if (az == HIT_SEGNO) st_sporco = true;
          if (ST.aperta >= 0 && ST.aperta < ST.n && st_testo && prima == VIEW_LEGGI) SC[ST.aperta].segni = ST.ns;
          if (n0 != ST.ns || vista_tocco != VIEW_LEGGI) studio_salva();
          if (vista_tocco != VIEW_LEGGI && az != HIT_INDIETRO) pagina_poi = 0;
          if (az == HIT_INDIETRO) pagina_poi = 0;
        }
        es = 2;
      }
      else if (h[i].action == HIT_TASK && h[i].item >= 0 && h[i].item < M.n) {
        if (es == 2) break;                                       /* gli indici sono di una vista gia' cambiata */
        kd_item it = tutti[h[i].item];
        if (coda_tocca(&S, &it, M.today)) {
          if (it.done) {                                            /* riaperta: se Todoist non la mandava piu' va rimessa in elenco */
            bool c = false;
            for (int q = 0; q < D.n[0]; q++) c |= !strcmp(D.v[0][q].id, it.id);
            int q = D.n[0];
            it.done = false;
            if (!c) { kd_push(D.v[0], KD_MAX_ITEMS, &q, &it); D.n[0] = q; }
          }
          salva_spunte(); es = 1; disegna(true);
        }
      } else if (h[i].action == HIT_VIEW_MESE) { vista_tocco = VIEW_MESE; mese = 0; es = 2; }
      else if (h[i].action == HIT_MESE_PRIMA || h[i].action == HIT_MESE_DOPO) { mese = kd_render_month_now() + (h[i].action == HIT_MESE_DOPO ? 1 : -1); es = 2; }
      else if (h[i].action == HIT_VIEW_ORARIO) { vista_tocco = VIEW_ORARIO; es = 2; }
      else if (h[i].action == HIT_VIEW_LUCE) { vista_tocco = VIEW_LUCE; es = 2; }
      else if (h[i].action == HIT_LUCE) { luce = h[i].item; pl_light(luce); disegna(true); }
      else if (h[i].action == HIT_VIEW_METEO) {                     /* la settimana si scarica quando la si guarda */
        vista_tocco = VIEW_METEO;
        disegna(false);
        es = !standby && (time(NULL) - D.agg_meteo > 1800 || !D.meteo.n_days) ? 3 : 1;
      }
      else if (h[i].action == HIT_VIEW_GIORNO) { vista_tocco = VIEW_GIORNO; es = 2; }
      else if (h[i].action == HIT_LAVORO && h[i].item >= 0 && h[i].item < M.n) {
        if (es == 2) break;
        snprintf(aperto, sizeof aperto, "%s", tutti[h[i].item].id);
        prima_del_lavoro = vista_tocco < 0 ? (int) C.view : vista_tocco; vista_tocco = VIEW_LAVORO; es = 2;
      }
      else if (h[i].action == HIT_TASTO) {
        bool s = W.simboli;
        if (kd_scrivi_tasto(&W, h[i].item)) tasti = true;
        if (s != W.simboli) { disegna(false); tasti = false; }       /* cambiano i tasti sotto le dita */
      }
      else if (h[i].action == HIT_GIORNO_NUOVA) { W.giorno = h[i].item; tasti = true; }
      else if (h[i].action == HIT_CAT) { W.cat = (kd_cat) h[i].item; tasti = true; }
      else if (h[i].action == HIT_SCRIVI || h[i].action == HIT_MODIFICA) {
        if (es == 2) break;
        int q = h[i].action == HIT_MODIFICA ? h[i].item : h[i].item == SCRIVI_NUOVA ? -1 : M.aperto;
        if (q >= M.n || (q < 0 && h[i].item != SCRIVI_NUOVA) || (q < 0 && !M.today)) break;
        apri_tastiera(h[i].action == HIT_MODIFICA ? SCRIVI_MODIFICA : h[i].item, q < 0 ? NULL : &tutti[q]);
        es = 2;
      }
      else if (h[i].action == HIT_SALVA) { salva_testo(); tasti = false; es = 2; }
      else if (h[i].action == HIT_ANNULLA) { memset(&prova, 0, sizeof prova); vista_tocco = prima_di_scrivere; tasti = false; es = 2; }
      else if (h[i].action == HIT_VIEW_POI && vista_tocco == VIEW_LAVORO) { vista_tocco = prima_del_lavoro; es = 2; }
      else if (h[i].action == HIT_RIEPILOGO) { K.rie_visto = M.today; conti_salva(); es = 2; }
      else if (h[i].action == HIT_VIEW_POMODORO) { vista_tocco = VIEW_POMODORO; es = 2; }
      else if (h[i].action == HIT_POMO_VIA) {
        if (!P.fase) { P.fase = 1; P.fermo = false; P.fine = pl_mono() + POMO_S(1); }
        else if (P.fermo) { P.fermo = false; P.fine = pl_mono() + P.resta; }
        else { P.fermo = true; P.resta = P.fine - pl_mono(); if (P.resta < 1) P.resta = 1; }
        es = 2;
      }
      else if (h[i].action == HIT_POMO_FINE) { memset(&P, 0, sizeof P); vista_tocco = VIEW_POI; pagina_poi = 0; es = 2; }
      else if (h[i].action == HIT_VIEW_POI) { vista_tocco = VIEW_POI; pagina_poi = 0; es = 2; }
      else if (h[i].action == HIT_PAG_GIU || h[i].action == HIT_PAG_SU) { pagina_poi = kd_render_page_now(NULL) + (h[i].action == HIT_PAG_GIU ? 1 : -1); if (pagina_poi < 0) pagina_poi = 0; es = 2; }
      else if (h[i].action == HIT_REFRESH) { es = 3; pulizia = true; agg_subito = true; }
      break;
    }
    if (es == 2) disegna(false);
  }
  if (tasti) disegna(false);
  return es;
}
static void avviso(const char *testo) {
  kd_model m;
  memset(&m, 0, sizeof m);
  m.today = data_locale(time(NULL), NULL);
  m.battery = pl_battery();
  snprintf(m.message, sizeof m.message, "%s", testo);
  if (!kd_render(&m, &C, px)) pl_show(px, true);
  ho_mostrato = false;
}
/* Avvio riuscito = almeno un disegno sullo schermo e 60 s di vita: azzera il contatore di boot.sh */
static void segno_vita(void) {
  if (sano || !ho_mostrato || pl_mono() - nato < 60) return;
  sano = true;
  { char b[512]; if (!unlink(pl_path(b, sizeof b, F_PROVA))) pl_log("versione %s (%d) confermata", KDASH_NOME, KDASH_VERS); }
  /* a disco pieno il file temporaneo non si crea, ma riscrivere quello che c'e' gia' funziona */
  if (pl_write_atomic(F_TENT, "0\n", 2) && pl_put(F_TENT, "0\n")) pl_log("non riesco ad azzerare il contatore degli avvii");
  sync();
}
static bool di_notte(int ora) {
  if (C.night_from == C.night_to) return false;
  return C.night_from < C.night_to ? ora >= C.night_from && ora < C.night_to : ora >= C.night_from || ora < C.night_to;
}
static int spegni(bool scarica) {
  studio_salva();
  figlio_ferma();
  pl_log(scarica ? "batteria scarica: mi spengo" : "spegnimento chiesto col tasto");
  pl_light(0);
  if (scarica) avviso("Batteria scarica\nCollegami al caricatore, poi premi il tasto accensione");
  else {                                 /* giorno grande, bianco su nero: resta li' senza consumare */
    kd_config c = C;
    c.view = VIEW_SPENTO;
    modello(&M, tutti);
    if (!kd_render(&M, &c, px)) pl_show(px, 2);
  }
  /* Il contatore non si tocca apposta: acceso e spento 3 volte di fila entro un minuto = torna il Kobo normale
     (unica via d'uscita senza aprire il dispositivo, perche' con la dashboard il disco USB non c'e'). */
  sync();
  char *a[] = { "poweroff", NULL };
  pl_run(a, 20);
  return 10;
}

static void cambia_standby(void) {
  if (C.assistenza && !standby) return;
  in_standby(!standby);
  if (standby) { memset(&P, 0, sizeof P); studio_salva(); }
  if (standby) { esito u = ultimo; int f = falliti; figlio_ferma(); ultimo = u; falliti = f; }     /* fermato da noi: non e' un guasto */
  memset(&prova, 0, sizeof prova);
  cerca_reti = menu = false;
  vista_tocco = -1;
  disegna(false);
}
static int ciclo(void) {
  int64_t prossimo = 0, bassa = 0;
  bool subito = false;
  int schermo_ko = 0;
  char pr[512];
  static const int ATTESE[] = { 5, 10, 20 };
  int64_t invio = 0;                     /* quando mandare le spunte; 0 = niente in attesa */
  pl_light(0);
  int spia = -1;
  int tasti = pl_keys_open();
  if (in_attesa()) invio = pl_mono();
  if (coda_incerte(&S)) subito = true;
  pl_log("versione %s (%d), avvio: %d ingressi, cache %s, spunte da inviare %d", KDASH_NOME, KDASH_VERS, tasti, D.agg ? "presente" : "vuota", coda_attesa(&S));
  for (;;) {
    alarm(1800);                         /* se qualcosa si blocca il kernel ci chiude e run.sh riparte */
    if (C.assistenza) { vista_tocco = -1; menu = scura = cerca_reti = false; if (standby) in_standby(false); memset(&P, 0, sizeof P); }
    if (figlio_leggi() && FI.modo != 1 && !(FI.modo == 2 && !FI.tutto)) {
      int min = falliti > 0 && falliti <= 3 && ATTESE[falliti - 1] < C.every_min ? ATTESE[falliti - 1] : C.every_min;
      if (FI.tutto && pulizia) menu = false;
      if (FI.tutto && pulizia) ho_mostrato = false;     /* chiesto col tasto: ridisegna pulendo anche se non c'e' niente di nuovo */
      if (FI.tutto) prossimo = pl_mono() + (int64_t) min * 60;
      if (!FI.tutto && FI.e == ES_OK && coda_incerte(&S)) subito = true;
      if (!in_attesa()) invio = 0;
      else if (FI.e != ES_OK) invio = pl_mono() + (int64_t) min * 60;
      else if (invio <= pl_mono()) invio = pl_mono() + 6;
      if (FI.tutto) riaperta = false;
      else if (riaperta || (FI.e == ES_OK && ultimo > ES_OK)) { subito = true; riaperta = false; }   /* la rete e' tornata, o c'e' da rileggere */
      if (!FI.tutto && FI.e != ES_OK && coda_incerte(&S) && prossimo > pl_mono() + (int64_t) min * 60) prossimo = pl_mono() + (int64_t) min * 60;
    }
    bool torna = vista_tocco == VIEW_POI || vista_tocco == VIEW_METEO || vista_tocco == VIEW_ORARIO || vista_tocco == VIEW_LUCE || vista_tocco == VIEW_LAVORO || (vista_tocco == VIEW_WIFI && FI.pid <= 0 && !prova.ssid[0]) || (vista_tocco == VIEW_POMODORO && !P.fase);
    if (P.fase && !P.fermo && pl_mono() >= P.fine) {                                              /* fine di una fase: si passa all'altra */
      if (P.fase == 1) { conti_giorno(); K.oggi++; K.settimana++; conti_salva(); }
      P.fase = P.fase == 1 ? 2 : 1;
      P.fine = pl_mono() + POMO_S(P.fase);
    }
    if (vista_tocco == VIEW_SCRIVI && pl_mono() - ultimo_tocco >= 900) vista_tocco = -1;           /* dimenticata aperta */
    if ((vista_tocco == VIEW_STUDIO || vista_tocco == VIEW_SCHEDE || vista_tocco == VIEW_SEGNI) && pl_mono() - ultimo_tocco >= 900) vista_tocco = -1;
    if (vista_tocco == VIEW_LEGGI && pl_mono() - ultimo_tocco >= 3600) vista_tocco = -1;
    if (st_sporco && (vista_tocco != VIEW_LEGGI || pl_mono() - ultimo_tocco >= 15)) studio_salva();     /* il segno di dove si era arrivati: non a ogni pagina */
    if (menu && FI.pid <= 0 && pl_mono() - ultimo_tocco >= 60) menu = false;
    if (torna && pl_mono() - ultimo_tocco >= POI_RESTA) { vista_tocco = -1; torna = false; }     /* la lista si richiude da sola */
    if (parziali > 12 && pl_mono() - ultimo_tocco >= 30) ho_mostrato = false;   /* toglie l'alone con un ridisegno completo */
    if (disegna(ho_mostrato && pl_mono() - ultimo_tocco < 5)) {
      if (++schermo_ko >= 5) { pl_log("lo schermo non risponde"); return 3; }
      if (pl_wait(3) == TASTO_LUNGO) return spegni(false);
      continue;
    }
    schermo_ko = 0;
    segno_vita();
    int cc = pl_in_carica();             /* spia: accesa fissa in carica, altrimenti spenta */
    if (cc != spia) { spia = cc; pl_led(cc); }
    int bat = pl_battery();              /* quasi scarica e non in carica per 20 s: spegnersi bene, non di colpo mentre si scrive */
    if (bat < 0 || bat > 3 || pl_in_carica()) bassa = 0;
    else if (!bassa) bassa = pl_mono();
    else if (pl_mono() - bassa >= 20) return spegni(true);
    time_t t = time(NULL);
    int ora = 0;
    data_locale(t, &ora);
    bool notte = ora_ok(t) && di_notte(ora) && ultimo != ES_MAI;
    if (cfg_rc && (subito || pl_mono() >= prossimo)) {
      carica_config();
      if (cfg_rc) { prossimo = pl_mono() + 600; subito = false; }
    }
    if (FI.pid <= 0 && !P.fase && vista_tocco != VIEW_SCRIVI && !in_attesa() && (agg_subito || pl_mono() - ultimo_tocco > 30) && !access(pl_path(pr, sizeof pr, NUOVO "/pronto"), F_OK)) {
      avviso("Aggiornamento in corso\nRiparto da solo tra poco, non spegnermi");
      pl_log("passo alla versione nuova");
      pl_light(0);
      return 11;                         /* run.sh la installa e riparte */
    }
    if (FI.pid <= 0 && !standby && cerca_reti) { cerca_reti = false; figlio_parti(false, 1); }
    else if (FI.pid <= 0 && !standby && prova.ssid[0] && vista_tocco != VIEW_SCRIVI) { if (!figlio_parti(true, 2)) memset(&prova, 0, sizeof prova); }
    if (!cfg_rc && FI.pid <= 0 && !standby && (vista_tocco != VIEW_WIFI || agg_subito)) {
      if (subito || (pl_mono() >= prossimo && !notte && !scura)) {
        if (figlio_parti(true, 0)) {
          subito = false;
          if (vista_tocco == VIEW_POI || vista_tocco == VIEW_METEO || menu) disegna(true);     /* tasto aggiorna nero mentre scarica */
        } else prossimo = pl_mono() + 60;
      } else if (invio && !scura && pl_mono() >= invio) { if (!figlio_parti(false, 0)) invio = pl_mono() + 60; }
    }
    if (FI.pid <= 0 && !subito) agg_subito = false;
    int64_t s = FI.pid > 0 || standby ? 300 : prossimo - pl_mono();
    struct tm tm;
    if (s < 1 || s > 300) s = 300;       /* giro leggero: cambio di giorno, fine della notte, batteria */
    if (FI.pid <= 0 && !standby && !scura && invio && invio - pl_mono() < s) s = invio - pl_mono();
    if (parziali > 12 && s > 31) s = 31;
    if (bassa && s > 21) s = 21;
    if (C.assistenza && s > 20) s = 20;      /* la carica si vede subito */
    if (st_sporco && s > 15) s = 15;
    if (menu && s > 60) s = 60;
    if (torna && s > POI_RESTA - (pl_mono() - ultimo_tocco)) s = POI_RESTA - (pl_mono() - ultimo_tocco);
    if (localtime_r(&t, &tm) && !standby && !scura && ora_ok(t) && (vista_tocco >= 0 ? vista_tocco : (int) C.view) == VIEW_GIORNO && s > 61 - tm.tm_sec) s = 61 - tm.tm_sec;   /* orologio */
    if (P.fase && !P.fermo && vista_tocco == VIEW_POMODORO) { int64_t q = (P.fine - pl_mono() - 1) % minuto + 1; if (s > q) s = q; }
    else if (P.fase && !P.fermo && s > P.fine - pl_mono()) s = P.fine - pl_mono();
    if (localtime_r(&t, &tm)) { int m = 86401 - (tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec); if (m < s) s = m; }
    if (!sano && s > 61 - (pl_mono() - nato)) s = 61 - (pl_mono() - nato);
    if (s < 1) s = 1;
    if (pl_keys_n() < tasti || (!tasti && !pl_fake())) { pl_log("ingressi persi: li riapro"); int nt = pl_keys_open(); if (nt > tasti) tasti = nt; }
    int k = pl_wait((int) s);
    if (k == TASTO_LUNGO) return spegni(false);
    if (k == TASTO_BREVE) {
      if (cfg_rc || M.message[0]) subito = true;                    /* schermata di avviso: riprova */
      else {
        cambia_standby();
        if (!standby && !scura) subito = true;
      }
    }
    int q = tocchi();
    if (q == 3) { subito = true; in_standby(false); }
    if (q == 4) cambia_standby();
    if (in_attesa() && (q == 1 || !invio)) invio = pl_mono() + 6;      /* ogni tocco sposta l'invio di 6 s */
    if (!in_attesa()) invio = 0;
    if (invio && vista_tocco == VIEW_SCRIVI && invio < pl_mono() + 6) invio = pl_mono() + 6;   /* mentre si scrive il Wi-Fi aspetta */
  }
}

/* ---- prove ---- */
static int autotest(void) {
  uint8_t k[32];
  static const uint8_t ieee[4] = { 0xf4, 0x2c, 0x6f, 0xc5 };   /* vettore di prova IEEE 802.11i */
  if (pl_wpa_psk("password", "IEEE", 4, k) || memcmp(k, ieee, 4)) return 20;
  kd_config_defaults(&C);
  if (C.every_min < 5 || C.every_min > 720) return 21;
  static kd_item v[2];
  snprintf(v[0].title, sizeof v[0].title, "Prova \xC3\xA0\xC3\xA8\xC3\xAC");
  v[0].date = v[1].date = 20261226;
  v[0].cat = CAT_FARE;
  snprintf(v[1].title, sizeof v[1].title, "Lavoro");
  v[1].cat = CAT_FOTO;
  v[1].job = true;
  strcpy(v[1].time, "23:30");
  kd_model m = { .items = v, .n = 2, .today = 20261226, .battery = 50 };
  if (kd_render(&m, &C, px)) return 22;
  size_t scuri = 0;
  for (size_t i = 0; i < (size_t) KD_W * KD_H; i++) scuri += px[i] < 128;
  return scuri > 1000 && scuri < (size_t) KD_W * KD_H * 3 / 4 ? 0 : 23;
}
static void spunte_leggi(void) {
  char b[512];
  static coda t;
  FILE *f = fopen(pl_path(b, sizeof b, F_SPUNTE), "rbe");
  size_t n = f ? fread(&t, 1, sizeof t, f) : 0;
  if (f) fclose(f);
  coda_avvio(&S, &t, n);
  static modif mt;
  f = fopen(pl_path(b, sizeof b, F_MODIF), "rbe");
  n = f ? fread(&mt, 1, sizeof mt, f) : 0;
  if (f) fclose(f);
  mod_avvio(&MF, &mt, n);
}
int main(int argc, char **argv) {
  const char *out = NULL;
  bool st = false, once = false;
  int sonno = 0;
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();
  signal(SIGPIPE, SIG_IGN);
  umask(022);
  nato = pl_mono();
  for (int i = 1; i < argc; i++) {
    bool piu = i + 1 < argc;
    if (!strcmp(argv[i], "--selftest")) st = true;
    else if (!strcmp(argv[i], "--once")) once = true;
    else if (!strcmp(argv[i], "--out") && piu) out = argv[++i];
    else if (!strcmp(argv[i], "--fake-root") && piu) pl_root(argv[++i]);
    else if (!strcmp(argv[i], "--prova-sonno") && piu) sonno = atoi(argv[++i]);
    else { fprintf(stderr, "uso: kdash [--selftest | --once --out FILE.pgm | --prova-sonno SECONDI] [--fake-root DIR]\n"); return 1; }
  }
  px = malloc((size_t) KD_W * KD_H);
  mostrato = malloc((size_t) KD_W * KD_H);
  if (!px || !mostrato) return 1;
  if (st) return autotest();
  if (sonno) return pl_prova_sonno(sonno) ? 1 : 0;
  if (pl_fake() && getenv("KDASH_MINUTO") && atoi(getenv("KDASH_MINUTO")) > 0) minuto = atoi(getenv("KDASH_MINUTO"));
  cache_leggi(F_CACHE);
  conti_leggi();
  spunte_leggi();
  reti_leggi();
  carica_config();
  schede_leggi();
  if (!once) return ciclo();
  if (!cfg_rc) { int p[2]; if (pipe2(p, O_CLOEXEC)) return 1; ultimo = in_rete(p[1], NULL, 0, NULL, 0, true, NULL); falliti = ultimo != ES_OK; pwd_falliti = ultimo == ES_PASSWORD; }
  modello(&M, tutti);
  return kd_render(&M, &C, px) || !out || kd_write_pgm(out, px, KD_W, KD_H) ? 1 : 0;
}
