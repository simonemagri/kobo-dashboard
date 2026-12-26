/* Parte dispositivo di kdash: percorsi, comandi esterni, schermo, tasti, batteria, Wi-Fi, log. */
#ifndef KD_PLATFORM_H
#define KD_PLATFORM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define PL_DIR "/mnt/onboard/.adds/kdash"
#define PL_TMP "/tmp/kdash"

void pl_root(const char *dir);                       /* --fake-root: antepone dir a tutti i percorsi e dir/bin al PATH */
bool pl_fake(void);
const char *pl_path(char *buf, size_t n, const char *abs);
void pl_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));  /* log su FAT, 2 file da 100 KB; mai segreti qui */

int64_t pl_mono(void);                               /* secondi monotoni */
int pl_run(char *const argv[], int timeout_s);       /* codice d'uscita, 124 tempo scaduto, 127 non partito */
int pl_write_atomic(const char *abs, const void *p, size_t n);  /* temporaneo, fsync, rename */
int pl_put(const char *abs, const char *s);          /* scrive un file di /sys o /dev */

int pl_show(const uint8_t *px, int modo);            /* 0 solo da KD_FOOTER_Y in giu', 1 tutto, 2 tutto dopo una pulizia dalle ombre */
int pl_show_rect(const uint8_t *px, int x, int y, int w, int h, bool veloce);   /* veloce: non aspetta la fine del disegno */  /* solo un riquadro, senza lampeggio */
int pl_battery(void);                                /* 0-100, -1 ignota */
bool pl_in_carica(void);                             /* il caricatore sta alimentando */
void pl_light(int livello);                          /* luce frontale 0-10 */
void pl_led(bool acceso);                            /* spia di stato */

/* Rete */
int pl_wpa_psk(const char *pass, const char *ssid, size_t ssid_len, uint8_t out[32]);  /* PBKDF2-HMAC-SHA1 4096 giri */
int pl_wpa_conf(const char *ssid, const char *pass, char *out, size_t n);              /* testo del file; <0 = dati non validi */
enum { WF_OK = 0, WF_MODULO = 2, WF_NON_TROVATA = 3, WF_PASSWORD = 4, WF_IP = 5, WF_ALTRO = 6 };
typedef struct { char ssid[80], pass[80]; } pl_rete;
int pl_wifi_on(const pl_rete *r, int n);              /* si collega alla prima disponibile; r[0] ha la precedenza */
int pl_wifi_cerca(void);                              /* scrive PL_TMP/reti.txt */
void pl_wifi_off(void);

/* Tasto accensione */
enum { TASTO_NULLA = 0, TASTO_BREVE, TASTO_LUNGO, TASTO_TOCCO, TASTO_FIGLIO };
int pl_keys_open(void);                              /* quanti dispositivi hanno KEY_POWER */
int pl_keys_n(void);                                 /* quanti ancora aperti */
int pl_wait(int sec);                                /* aspetta tasto, tocco o dati dal figlio al massimo sec secondi */
void pl_touch_mode(int m);                           /* kd_config.touch_mode */
bool pl_tocco(int *x, int *y);                       /* prossimo tocco riconosciuto, coordinate dello schermo */
void pl_tocchi_scarta(void);                         /* dopo un ridisegno: i tocchi fatti intanto non valgono, i tasti si' */
void pl_figlio(int fd);                              /* descrittore da sorvegliare in pl_wait, -1 = nessuno */
int pl_keys_drain(void);                             /* dopo un aggiornamento: scarta le brevi, segnala le lunghe */

int pl_prova_sonno(int sec);                         /* SOLO per --prova-sonno */
#endif
