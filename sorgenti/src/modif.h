/* Voci scritte dalla tastiera: nuove e modifiche in attesa di arrivare a Todoist. Un solo processo ci scrive. */
#ifndef KD_MODIF_H
#define KD_MODIF_H
#include "coda.h"
#define MOD_MAX 40
#define MOD_LOC "loc-"                   /* id provvisorio di una voce che Todoist non conosce ancora */
enum { MOD_CREA = 1, MOD_CAMBIA = 2 };
enum { MOD_ATTESA = 0, MOD_INVIO, MOD_INVIATA };   /* inviata: resta sullo schermo finche' non arriva con uno scaricamento */
enum { M_TITOLO = 1, M_DATA = 2, M_CAT = 4, M_DOVE = 8, M_PAGA = 16, M_NOTE = 32 };
enum { INV_NO = 4 };                     /* rifiutata per sempre */
typedef struct {
  char id[40]; uint8_t op, stato, forse, campi;
  char titolo[160], prima[160], ora[6];  /* prima: come si vedeva il titolo. ora: "HH:MM" fino a 28:59, "" = tutto il giorno */
  int32_t data, cat;                     /* data 0 = senza */
  char dove[72], paga[24], note[200];
} mod_voce;
typedef struct { char magia[4]; uint32_t dim; int32_t n, seq; mod_voce v[MOD_MAX]; uint32_t crc; } modif;
void mod_avvio(modif *m, const void *file, size_t n);
bool mod_metti(modif *m, const mod_voce *v);            /* id "" = nuova; false = coda piena */
int  mod_attesa(const modif *m);
int  mod_prendi(modif *m, mod_voce *out, int max);      /* le segna "in invio" e le copia; salvare PRIMA di inviare */
void mod_esito(modif *m, const char *id, int esito, const char *nuovo);   /* nuovo: id dato da Todoist a una voce creata */
void mod_pulisci(modif *m);                             /* dopo uno scaricamento riuscito: le inviate sono gia' nei dati */
int  mod_fondi(const modif *m, kd_item *it, int n, int max);
int  mod_salva(modif *m, coda_scrivi w);
/* corpo JSON da mandare; attivita = risposta di Todoist (solo per MOD_CAMBIA). NULL = non valida. Da liberare con free */
char *mod_json(const mod_voce *v, const char *attivita);
int  mod_trova(const char *json, const mod_voce *v, char *id, size_t len, char *cursor, size_t cur_len);  /* gia' creata? 1 si', 0 no, -1 risposta non valida */
int  mod_id(const char *json, char *id, size_t len);    /* 0 ok */
#endif
