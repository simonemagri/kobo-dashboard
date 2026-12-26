/* Rasterizzatore a copertura per forme, icone e testo su un buffer KD_W x KD_H a 8 bit. */
#ifndef KD_RASTER_H
#define KD_RASTER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KR_MAXCP 192                      /* caratteri massimi di una stringa gia' ripulita */
enum { KR_LEFT = 0, KR_RIGHT, KR_CENTER };
typedef struct { uint16_t s[KR_MAXCP]; int n; } kr_str;

int  kr_init(void);                       /* 0 ok; carica i font incorporati (una volta sola) */
void kr_target(uint8_t *px);

/* tracciati: M/L/C/Z come SVG, poi riempimento */
void kr_new(void);
void kr_move(double x, double y);
void kr_line(double x, double y);
void kr_curve(double x1, double y1, double x2, double y2, double x, double y);
void kr_close(void);
void kr_fill(int gray, bool evenodd);
void kr_rect(double x, double y, double w, double h, int gray);
void kr_circle(double x, double y, double r, int gray);
enum { IC_AGGIORNA = 8, IC_LUCE, IC_ORARIO, IC_NUVOLA, IC_PIOGGIA, IC_NEVE, IC_NEBBIA, IC_TEMPORALE, IC_PRESA, IC_POMODORO, IC_N };   /* 1..7 = kd_cat */
void kr_icon(int cat, double x, double y, double size, int gray);

/* testo: weight 500..800, size in px; da 56 px in su Red Hat Display, sotto Red Hat Text */
void   kr_clean(kr_str *o, const char *utf8, size_t maxbytes); /* toglie emoji e glifi mancanti, compone gli accenti */
double kr_width(const uint16_t *s, int n, double size, int weight);
void   kr_text(const uint16_t *s, int n, double x, double y, double size, int weight, int align, int gray);
#ifdef KD_TRACE
#define KR_MAXBOX 2048
typedef struct { int kind; float x0, y0, x1, y1; } kr_box; /* 0 testo, 1 forma */
extern kr_box kr_boxes[KR_MAXBOX]; extern int kr_nboxes;
#endif
#endif
