/* fbink ridotto per kdash: mostra un PGM (P5, 8 bit) sullo schermo del Glo HD usando la libreria FBInk (GPL-3.0).
 *   fbink --pieno FILE        schermo intero, lampeggio GC16
 *   fbink --pieno FILE pulisci  prima tutto nero e tutto bianco: toglie le ombre delle immagini rimaste ferme a lungo
 *   fbink --striscia FILE Y   solo le righe da Y in giu', GL16 senza lampeggio
 *   fbink --riquadro FILE X Y solo un riquadro (attivita' spuntata), GL16 senza lampeggio
 * Prima di ogni disegno rimette lo schermo in verticale a 8 bit: pickel (animazione d'avvio) lo lascia
 * di traverso a 16 bit e i casi speciali per quella posizione sono la parte meno sicura di FBInk.
 * Esce: 0 disegnato, 1 errore, 2 uso sbagliato o immagine non valida. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "fbink.h"
#ifndef GRAYSCALE_8BIT
#define GRAYSCALE_8BIT 1 /* da mxcfb.h */
#endif

static unsigned char *leggi(const char *f, int *w, int *h) {
  FILE *p = fopen(f, "rb");
  int mx = 0;
  unsigned char *b = NULL;
  if (!p) return NULL;
  if (fscanf(p, "P5 %d %d %d", w, h, &mx) == 3 && fgetc(p) != EOF && mx == 255 && *w > 0 && *h > 0 && *w <= 2048 && *h <= 2048) {
    size_t n = (size_t) *w * (size_t) *h;
    b = malloc(n);
    if (b && fread(b, 1, n, p) != n) { free(b); b = NULL; }
  }
  fclose(p);
  return b;
}

int main(int argc, char **argv) {
  int pulisci = argc == 4 && !strcmp(argv[1], "--pieno") && !strcmp(argv[3], "pulisci");
  int pieno = pulisci || (argc == 3 && !strcmp(argv[1], "--pieno"));
  int y = argc == 4 && !strcmp(argv[1], "--striscia") ? atoi(argv[3]) : 0;
  int veloce = argc == 6 && !strcmp(argv[5], "veloce");      /* tastiera: il prossimo tasto non aspetta la fine del disegno */
  int riq = (argc == 5 || veloce) && !strcmp(argv[1], "--riquadro"), x = 0;
  if (riq) { x = atoi(argv[3]); y = atoi(argv[4]); if (x < 0 || y < 0) return 2; }
  if (!pieno && !riq && y <= 0) { fputs("uso: fbink --pieno FILE | --striscia FILE Y\n", stderr); return 2; }
  int w = 0, h = 0;
  unsigned char *px = leggi(argv[2], &w, &h);
  if (!px) { fputs("immagine non valida\n", stderr); return 2; }

  FBInkConfig c = { 0 };
  c.is_quiet = true;
  c.ignore_alpha = true;
  c.no_viewport = true;
  int rv = 1, fd = fbink_open();
  if (fd < 0) { fputs("niente /dev/fb0\n", stderr); goto fine; }
  if (fbink_init(fd, &c) < 0) { fputs("fbink_init fallita\n", stderr); goto fine; }

  FBInkState s = { 0 };
  fbink_get_state(&c, &s);
  uint32_t dritto = fbink_rota_canonical_to_native(FB_ROTATE_UR);
  if (s.current_rota != dritto || s.bpp != 8 || s.screen_width != 1072 || s.is_ntx_quirky_landscape) {
    int r = fbink_set_fb_info(fd, dritto, 8, GRAYSCALE_8BIT, &c);
    if (r < 0) {
      fprintf(stderr, "cambio posizione schermo fallito (%d), provo com'e'\n", r);
      if (fbink_reinit(fd, &c) < 0) goto fine;
    }
    memset(&s, 0, sizeof s);
    fbink_get_state(&c, &s);
  }
  if ((riq ? x + w > (int) s.screen_width : (int) s.screen_width != w) || y + h > (int) s.screen_height) {
    fprintf(stderr, "misure: schermo %ux%u, immagine %dx%d a %d\n", s.screen_width, s.screen_height, w, h, y);
    goto fine;
  }
  c.is_flashing = pieno;
  c.wfm_mode = pieno ? WFM_GC16 : WFM_GL16;
  if (pulisci) {
    size_t n = (size_t) w * (size_t) h;
    unsigned char *t = malloc(n);
    for (int i = 0; t && i < 2; i++) {
      memset(t, i ? 255 : 0, n);
      if (fbink_print_raw_data(fd, t, w, h, n, 0, 0, &c) < 0) break;     /* non riuscita: pazienza, si disegna lo stesso */
      fbink_wait_for_complete(fd, LAST_MARKER);
    }
    free(t);
  }
  if (fbink_print_raw_data(fd, px, w, h, (size_t) w * (size_t) h, (short) x, (short) y, &c) < 0) { fputs("disegno fallito\n", stderr); goto fine; }
  if (!veloce) fbink_wait_for_complete(fd, LAST_MARKER); /* se scade non importa: il disegno e' gia' partito */
  rv = 0;
fine:
  free(px);
  if (fd >= 0) fbink_close(fd);
  return rv;
}
