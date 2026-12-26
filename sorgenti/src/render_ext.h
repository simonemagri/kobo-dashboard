/* Aggiunte alla grafica oltre a model.h. */
#ifndef KD_RENDER_EXT_H
#define KD_RENDER_EXT_H
#include <stdbool.h>
/* true: le righe restano dov'erano nell'ultima resa fatta con false, anche se nel frattempo "done" e' cambiato.
   Serve per l'aggiornamento parziale dopo un tocco: cambiano solo i pixel della zona toccata e del contatore.
   false (predefinito): le fatte vanno in fondo; da usare per ogni ridisegno completo.
   Se le voci (id, titolo, data, ordine) non sono le stesse dell'ultima resa, vale come false. */
void kd_render_keep_order(bool keep);
/* pagina della lista "Poi" (VIEW_POI), da 0; oltre l'ultima vale l'ultima. kd_render_page_now: quella disegnata davvero */
void kd_render_page(int p);
int  kd_render_page_now(int *totale);
/* mese mostrato dal calendario: 0 = in corso, da -12 a 24 */
void kd_render_month(int off);
int  kd_render_month_now(void);
/* riquadro del contatore di "Da fare" (vista giorno), l'altra zona da aggiornare dopo un tocco */
#define KD_COUNT_X 760
#define KD_COUNT_Y 384
#define KD_COUNT_W 232
#define KD_COUNT_H 48
#endif
