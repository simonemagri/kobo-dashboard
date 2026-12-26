/* Aiuti interni della parte dati (config/todoist/weather/ics/net). Il contratto pubblico resta model.h. */
#ifndef KD_TEXTUTIL_H
#define KD_TEXTUTIL_H
#include "model.h"
/* copia UTF-8: scarta byte non validi e caratteri di controllo, comprime gli spazi, toglie quelli ai bordi,
   tronca su confine di carattere. Ritorna false se ha dovuto troncare. */
bool kd_utf8_clean(char *dst, size_t cap, const char *src, size_t n);
int  kd_ieq(const char *a, const char *b);              /* uguali senza maiuscole ASCII */
int  kd_ieqn(const char *a, const char *b, size_t n);
size_t kd_js_space(const char *p, const char *end);     /* lunghezza dello spazio Unicode in p, 0 se non lo e' */
size_t kd_utf8_upper(const char *p, const char *end, char out[4], size_t *used); /* prima lettera maiuscola */
/* date: giorni dal 1970-01-01 (calendario gregoriano), senza usare il fuso di sistema */
int  kd_days_from_civil(int y, int m, int d);
void kd_civil_from_days(int days, int *y, int *m, int *d);
bool kd_date_ok(int y, int m, int d);
int  kd_ymd_to_days(int ymd);                           /* AAAAMMGG valida -> giorni */
int  kd_days_to_ymd(int days);
int  kd_ymd_add(int ymd, int n);
int  kd_eu_dst(int64_t utc);                            /* 1 se in Europa vige l'ora legale */
int64_t kd_utc_to_rome(int64_t utc);                    /* secondi UTC -> secondi "di orologio" a Roma */
int  kd_parse_uint(const char *p, int digits);          /* esattamente digits cifre, altrimenti -1 */
/* aggiunge un elemento; se l'elenco e' pieno tiene quelli piu' vicini nel tempo */
void kd_push(kd_item *out, int max, int *n, const kd_item *it);
#endif
