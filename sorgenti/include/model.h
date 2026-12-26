#ifndef KDASH_MODEL_H
#define KDASH_MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define KD_W 1072
#define KD_H 1448
#define KD_MAX_ITEMS 400
typedef enum { CAT_NONE=0, CAT_FOTO, CAT_VIDEO, CAT_APPUNTAMENTI, CAT_LAVORO, CAT_PERSONALE, CAT_SCUOLA, CAT_FARE } kd_cat;
typedef enum { VIEW_GIORNO=0, VIEW_LISTA, VIEW_SETTIMANA, VIEW_LAVORI, VIEW_MESE, VIEW_POI, VIEW_METEO, VIEW_ORARIO, VIEW_LUCE, VIEW_SPENTO, VIEW_POMODORO, VIEW_LAVORO, VIEW_SCRIVI, VIEW_N } kd_view;
/* UTF-8, sempre terminate da NUL, troncate su confine di carattere */
typedef struct {
  char title[160];   /* gia' abbreviato con kd_brief() se job */
  int  date;         /* AAAAMMGG locale, gia' normalizzata (00:00-04:59 -> sera prima) ; 0 = senza data */
  char time[12];     /* "" | "HH:MM" (anche "24:30") | testo libero tipo "3ª ora" */
  char sort[12];     /* chiave d'ordinamento nel giorno: "" prima, poi "07" per scuola, poi "HH:MM" */
  kd_cat cat;
  bool job;          /* etichetta lavoro */
  char id[40];       /* id Todoist, "" se viene da iCloud */
  bool done;         /* spuntata oggi dal Kobo: pallino pieno nero e testo barrato */
  bool recurring;    /* due.is_recurring */
  char dove[72], paga[24], note[200];   /* solo lavori: righe "Luogo:", "Compenso:" e il resto della descrizione */
  char phase[16];    /* "" | Bozza | Riprese | Montaggio | Consegna | Da pagare */
} kd_item;
typedef struct { int date, tmax, tmin, rain, code; } kd_day;      /* rain -1 = ignota; code WMO */
typedef struct { bool valid; int temp, tmax, tmin, rain; char text[48]; char place[48]; int code; int n_days; kd_day days[7]; char alba[8], tramonto[8]; } kd_weather;
#define KD_ORE 8
typedef struct { int n; char ora[KD_ORE][8]; char m[6][KD_ORE][28]; } kd_orario;   /* lunedi'-sabato; "" = niente lezione */
typedef struct {
  /* impostazioni locali (impostazioni.txt) */
  char wifi_ssid[80], wifi_pass[80], token[96], place[48]; double lat, lon;
  char agg_url[200];           /* cartella https da cui prendere le versioni nuove; "" = mai */
  char ics_url[4][512]; kd_cat ics_cat[4]; int n_ics;
  /* modificabili da remoto con l'attivita' Todoist "Kobo config" */
  kd_view view; int every_min; double text_scale;          /* 1.0 | 1.2 */
  bool show_meteo, show_lavori, show_scuola, show_poi;
  int touch_mode;               /* 0 normale, 1 specchia X, 2 specchia Y, 3 ruotato di 180 */
  kd_orario orario;
  bool cat_on[8]; int night_from, night_to;                /* ore 0-23; uguali = nessuna pausa */
} kd_config;
/* tastiera: cosa si sta scrivendo */
enum { SCRIVI_NO=0, SCRIVI_NUOVA, SCRIVI_DOVE, SCRIVI_PAGA, SCRIVI_NOTE, SCRIVI_MODIFICA /* nome e giorno di una voce che c'e' gia' */ };
enum { TASTO_MAIUSC=1, TASTO_CANC, TASTO_SIMBOLI };              /* gli altri tasti: il codice Unicode */
#define SENZA_DATA 7
#define ALTRO_GIORNO 6             /* con data != 0 il settimo bottone e' il giorno di partenza */
typedef struct { int modo; char testo[200]; int giorno; /* 0 oggi .. 6, SENZA_DATA, ALTRO_GIORNO */ int data; /* giorno di partenza se non e' fra i prossimi 7: 0 = non c'e' */ bool fisso; /* si ripete: il giorno non si tocca */ kd_cat cat; /* CAT_FARE, CAT_FOTO, CAT_VIDEO, CAT_LAVORO, CAT_SCUOLA */ bool maiusc, simboli; } kd_scrivi;
void kd_scrivi_apri(kd_scrivi *s, int modo, const char *testo);
void kd_scrivi_giorno(kd_scrivi *s, int data, int oggi, bool ricorrente);   /* bottone del giorno gia' scelto quando si modifica */
void kd_scrivi_voce(kd_scrivi *s, const kd_item *it, int oggi);        /* apre SCRIVI_MODIFICA con nome, ora, giorno e categoria */
void kd_scrivi_ora(const char *testo, char *titolo, size_t len, char ora[6]);   /* "Festa alle 23" -> "Festa" e "23:00"; ora "" se non c'e' */
bool kd_scrivi_tasto(kd_scrivi *s, int codice);                  /* false = niente da ridisegnare */
typedef struct {
  kd_item *items; int n;       /* attivita' semplici, lavori, scuola e calendario insieme, ordinati per data+sort */
  kd_weather weather;
  int today;                   /* AAAAMMGG */
  char updated[8];             /* "HH:MM" dell'ultimo aggiornamento riuscito, "" = mai */
  int battery;                 /* 0-100, -1 ignota */
  bool offline;                /* ultimo tentativo fallito */
  bool standby;                /* collegamenti sospesi col tasto */
  bool busy;                   /* sta scaricando: il tasto aggiorna diventa nero */
  bool charging;               /* caricatore collegato: presa accanto alla batteria */
  int pomo_fase;               /* 0 da iniziare, 1 studio, 2 pausa */
  int pomo_min, pomo_tot;      /* minuti che mancano (per eccesso) e durata della fase */
  bool pomo_fermo;             /* messo in pausa a mano */
  int pomo_fatti;              /* completati oggi */
  char ora[8];                 /* orologio nella card della data, "" = niente */
  char frase[200];             /* sotto la data da spento */
  kd_scrivi scrivi;            /* VIEW_SCRIVI */
  int aperto;                  /* VIEW_LAVORO: indice in items */
  bool rie;                    /* riepilogo della domenica da mostrare */
  int rie_fatte, rie_lavori, rie_pomo;
  char version[12];            /* mostrata nella pagina Luce, "" = niente */
  int light;                   /* luce 0-10 */
  char message[160];           /* se non vuoto: schermata di avviso a tutto schermo */
} kd_model;
/* render.c: riempie px (KD_W*KD_H byte, 0 nero 255 bianco). 0 = ok. Deterministica, nessun I/O. */
int kd_render(const kd_model *m, const kd_config *c, uint8_t *px);
#define KD_FOOTER_Y 1392       /* da qui in giu' solo piede: ora aggiornamento e batteria */
/* zone toccabili dell'ultima kd_render: ritorna quante ne ha scritte. item = indice in m->items, o -1 */
typedef enum { HIT_NONE=0, HIT_TASK, HIT_VIEW_MESE, HIT_VIEW_GIORNO, HIT_REFRESH, HIT_VIEW_POI, HIT_PAG_GIU, HIT_PAG_SU, HIT_VIEW_METEO, HIT_VIEW_ORARIO, HIT_VIEW_LUCE, HIT_MESE_PRIMA, HIT_MESE_DOPO, HIT_VIEW_POMODORO, HIT_POMO_VIA, HIT_POMO_FINE, HIT_RIEPILOGO, HIT_LAVORO /* item = quale */, HIT_LUCE /* item = livello 0-10 */, HIT_SCRIVI /* item = SCRIVI_... */, HIT_TASTO /* item = codice */, HIT_GIORNO_NUOVA /* item = giorno */, HIT_SALVA, HIT_ANNULLA, HIT_MODIFICA /* item = quale */, HIT_CAT /* item = kd_cat */ } kd_action;
typedef struct { int x, y, w, h; kd_action action; int item; } kd_hit;
int kd_hits(kd_hit *out, int max);
int kd_write_pgm(const char *path, const uint8_t *px, int w, int h);
/* config.c */
void kd_config_defaults(kd_config *c);
int  kd_config_load(kd_config *c, const char *path);              /* 0 ok, <0 errore; righe ignote ignorate */
int  kd_config_apply_json(kd_config *c, const char *json);        /* valida tutto; se errato non cambia nulla */
/* data: tutte tolleranti a dati malformati, mai crash, mai token nei log */
int  kd_parse_todoist(const char *json, const char *section_ctx, kd_item *out, int max, char *cfg_json, size_t cfg_len, char *cursor, size_t cur_len);
int  kd_parse_orario(const char *testo, kd_orario *o); /* "Ore: 8:10, 9:10" e "Lun: Inglese, -, ..."; quante ore, 0 = niente di valido (o intatto) */
extern kd_orario kd_orario_letto;                                 /* dall'attivita' "Kobo orario"; n = 0 se non c'era */
int  kd_parse_completate(const char *json, int *cose, int *lavori, char *cursor, size_t cur_len);  /* somma a *cose e *lavori; <0 = risposta non valida */
int  kd_parse_weather(const char *json, kd_weather *w);
int  kd_parse_ics(const char *ics, kd_cat cat, int from, int to, kd_item *out, int max); /* RRULE semplici, EXDATE, TZID, UTC */
void kd_brief(const char *title, const char *description, char *out, size_t len);
void kd_normalize(kd_item *it);                                   /* sera prima + chiave sort */
void kd_sort(kd_item *it, int n);
/* net.c: HTTPS con verifica certificati (bundle incorporato), HTTP semplice solo per l'ora */
typedef struct { int status; char *body; size_t len; char err[96]; } kd_resp;
int  kd_get(const char *url, const char *bearer, kd_resp *r, int timeout_s, size_t max_body);
int  kd_post(const char *url, const char *bearer, const char *json_body, kd_resp *r, int timeout_s, size_t max_body); /* 200/204 = ok; mai redirect */
void kd_resp_free(kd_resp *r);
int  kd_time_sync(void);                                          /* SNTP o header Date; imposta l'orologio se plausibile */
#endif
