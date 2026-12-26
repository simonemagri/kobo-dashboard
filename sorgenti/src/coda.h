/* Spunte fatte dal Kobo: coda da inviare a Todoist ed elenco delle attivita' fatte oggi. Un solo processo ci scrive. */
#ifndef KD_CODA_H
#define KD_CODA_H
#include "model.h"
#define CODA_MAX 64
#define FATTE_MAX 100
enum { OP_CHIUDI = 1, OP_RIAPRI = 2 };
enum { ST_ATTESA = 0, ST_INVIO = 1 };
enum { INV_OK = 0, INV_RIPROVA = 1, INV_AMBIGUO = 2, INV_TOKEN = 3 };
typedef struct { char id[40]; uint8_t op, stato, ricorrente, forse; } coda_voce;
typedef struct {
  char magia[4]; uint32_t dim;
  int32_t giorno, nv, nf;
  coda_voce v[CODA_MAX];
  kd_item f[FATTE_MAX];
  uint8_t incerta[FATTE_MAX];          /* ricorrente chiusa ma senza risposta: si sapra' al prossimo scaricamento */
  uint32_t crc;
} coda;
typedef int (*coda_scrivi)(const void *p, size_t n);        /* scrittura atomica su disco, 0 = ok */
void coda_avvio(coda *c, const void *file, size_t n);       /* da file (anche vuoto o rovinato); sistema gli invii interrotti */
void coda_giorno(coda *c, int oggi);                        /* cambio giorno: svuota le fatte, non la coda */
bool coda_tocca(coda *c, const kd_item *it, int oggi);      /* inverte lo stato; false = non si puo' */
int  coda_attesa(const coda *c);                            /* quante voci da inviare */
int  coda_prendi(coda *c, coda_voce *out, int max);         /* le segna "in invio" e le copia; salvare PRIMA di inviare */
void coda_esito(coda *c, const coda_voce *v, int esito);
int  coda_fondi(const coda *c, kd_item *it, int n, int max, int oggi); /* segna o aggiunge le fatte; ritorna il nuovo n */
void coda_verifica(coda *c, const kd_item *it, int n);       /* dopo uno scaricamento riuscito (elenco Todoist grezzo) */
bool coda_incerte(const coda *c);
void coda_rinomina(coda *c, const char *id, const char *nuovo);   /* voce creata dal Kobo: arriva l'id vero; nuovo "" = mai creata, si dimentica */
int  coda_salva(coda *c, coda_scrivi w);
#endif
