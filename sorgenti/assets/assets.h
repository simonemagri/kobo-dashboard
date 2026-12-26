/* GENERATO da tools/gen_assets.py */
#ifndef KD_ASSETS_H
#define KD_ASSETS_H
typedef struct { const unsigned char *ttf; int len, nglyph; const unsigned char *rc, *cc; const short *km; int ncol; } kd_font_asset;
/* 0-3 Display 500,600,700,800 ; 4-6 Text 500,600,700 */
extern const kd_font_asset kd_fonts[7];
extern const float *const kd_icons[17]; /* indice = kd_cat */
#endif
