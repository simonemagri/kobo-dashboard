/* Studio: cosa succede toccando le pagine delle schede. Nessun disegno e nessun I/O. */
#include "model.h"
#include <string.h>
static int segno_di(const kd_studio *s, int p) { for (int i = 0; i < s->ns; i++) if (p >= s->segni[i].a && p <= s->segni[i].b) return i; return -1; }
static void via(kd_studio *s, int i) { memmove(&s->segni[i], &s->segni[i + 1], (size_t)(--s->ns - i) * sizeof s->segni[0]); }
static void riga(kd_studio *s, int a, int b) {
  if (a > b) { int t = a; a = b; b = t; }
  char nota[sizeof s->segni[0].nota] = "";
  for (int i = 0; i < s->ns; i++) {                      /* si uniscono le frasi che si toccano; resta il primo appunto */
    kd_segno *k = &s->segni[i];
    if (k->b < a - 1 || k->a > b + 1) continue;
    if (k->a < a) a = k->a;
    if (k->b > b) b = k->b;
    if (!nota[0]) memcpy(nota, k->nota, sizeof nota);
    via(s, i); i = -1;
  }
  if (s->ns >= SEGNI_MAX) return;
  int i = s->ns++;
  while (i > 0 && s->segni[i - 1].a > a) { s->segni[i] = s->segni[i - 1]; i--; }
  s->segni[i].a = a; s->segni[i].b = b; memcpy(s->segni[i].nota, nota, sizeof nota);
}
int kd_studio_tocca(kd_studio *s, int vista, int azione, int item, int x, int y) {
  switch (azione) {
    case HIT_STUDIO: s->sel = s->primo = -1; s->matita = false; return VIEW_STUDIO;
    case HIT_MATERIA: s->aperta = item; return VIEW_SCHEDE;
    case HIT_SCHEDA: s->aperta = item; s->sel = s->primo = -1; s->matita = false; return VIEW_LEGGI;    /* parola e segni li carica chi chiama */
    case HIT_SEGNO: if (item >= 0 && item < s->ns) s->parola = s->segni[item].a; s->sel = item; return VIEW_LEGGI;
    case HIT_INDIETRO: s->sel = s->primo = -1; s->matita = false; return vista == VIEW_SEGNI ? VIEW_LEGGI : vista == VIEW_LEGGI ? VIEW_SCHEDE : VIEW_STUDIO;
    case HIT_LEGGI:
      if (item == LEGGI_MISURA) s->misura = (s->misura + 1) % 3;
      else if (item == LEGGI_MATITA) { s->matita = !s->matita; s->primo = s->sel = -1; }
      else if (item == LEGGI_SEGNI) { s->sel = -1; s->matita = false; return VIEW_SEGNI; }
      else if (item == LEGGI_TOGLI && s->sel >= 0 && s->sel < s->ns) { via(s, s->sel); s->sel = -1; }
      else if (item == LEGGI_FATTO) s->sel = s->primo = -1;
      return VIEW_LEGGI;
    case HIT_TESTO: {
      int p = kd_parola_a(x, y);
      if (s->matita) {
        if (s->sel >= 0) { s->sel = -1; return VIEW_LEGGI; }
        if (p < 0) return VIEW_LEGGI;
        int g = s->primo < 0 ? segno_di(s, p) : -1;       /* ritoccare una riga la toglie; se ha un appunto prima chiede, per non perderlo */
        if (g >= 0) { if (s->segni[g].nota[0]) s->sel = g; else via(s, g); return VIEW_LEGGI; }
        if (s->primo < 0) s->primo = p; else { riga(s, s->primo, p); s->primo = -1; }
        return VIEW_LEGGI;
      }
      if (s->sel >= 0) { s->sel = -1; return VIEW_LEGGI; }
      if (p >= 0 && (s->sel = segno_di(s, p)) >= 0) return VIEW_LEGGI;
      int tot, q = kd_leggi_pagina(&tot) + (x < KD_W / 3 ? -1 : 1);     /* a sinistra indietro, altrove avanti */
      if (q >= 0 && q < tot) s->parola = kd_leggi_inizio(q);
      return VIEW_LEGGI;
    }
    default: return vista;
  }
}
