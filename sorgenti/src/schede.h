/* Schede di studio: arrivano a pezzi da attivita' Todoist "Kobo scheda: ID N/TOT" e diventano file di testo. Nessun I/O. */
#ifndef KD_SCHEDE_H
#define KD_SCHEDE_H
#include "model.h"
#define SK_MAX 100                       /* schede tenute sul Kobo */
#define SK_PEZZI 64
#define SK_BYTE (400 * 1024)             /* un testo piu' lungo non si accetta */
typedef struct { char id[41], materia[40], titolo[120]; int64_t inviata; int parte, parti; } sk_testa;
typedef struct { sk_testa t; char attivita[40]; char *testo; } sk_pezzo;
typedef struct { sk_pezzo p[SK_PEZZI]; int n; } sk_raccolta;
bool sk_e_scheda(const char *titolo);
bool sk_leggi_testa(const char *file, sk_testa *t, const char **testo);     /* prima riga JSON, poi il testo */
void sk_aggiungi(sk_raccolta *r, const char *attivita, const char *descrizione);
char *sk_unisci(const sk_raccolta *r, const char *id, sk_testa *t);          /* l'invio completo piu' recente di quell'id, gia' come file; NULL = manca un pezzo */
void sk_vuota(sk_raccolta *r);
/* reti vicine, dal formato di "wpa_cli scan_results": solo 2,4 GHz, una riga per nome, le piu' forti prima */
int  sk_reti(const char *testo, kd_rete *out, int max);
#endif
