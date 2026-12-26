#include "platform.h"
#include "model.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char radice[256];
bool pl_fake(void) { return radice[0] != 0; }
void pl_root(const char *d) {
  snprintf(radice, sizeof radice, "%s", d);
  size_t l = strlen(radice);
  while (l > 1 && radice[l - 1] == '/') radice[--l] = 0;
  char p[1024];
  const char *old = getenv("PATH");
  snprintf(p, sizeof p, "%s/bin:%s", radice, old ? old : "/bin:/usr/bin");
  setenv("PATH", p, 1);
  setenv("KDASH_RADICE", radice, 1);
}
const char *pl_path(char *b, size_t n, const char *abs) { snprintf(b, n, "%s%s", radice, abs); return b; }
#define P(abs) pl_path((char[512]){ 0 }, 512, abs)

int64_t pl_mono(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t) t.tv_sec;
}

void pl_log(const char *fmt, ...) {
  char m[400], q[32] = "";
  va_list a;
  va_start(a, fmt);
  vsnprintf(m, sizeof m, fmt, a);
  va_end(a);
  for (char *c = m; *c; c++) if ((unsigned char) *c < 32) *c = ' ';
  time_t t = time(NULL);
  struct tm tm;
  if (localtime_r(&t, &tm)) strftime(q, sizeof q, "%Y-%m-%d %H:%M:%S", &tm);
  if (pl_fake()) fprintf(stderr, "%s %s\n", q, m);
  struct stat s;
  if (!stat(P(PL_DIR "/kdash.log"), &s) && s.st_size > 100000) rename(P(PL_DIR "/kdash.log"), P(PL_DIR "/kdash.log.1"));
  FILE *f = fopen(P(PL_DIR "/kdash.log"), "ae");
  if (!f) return;
  fprintf(f, "%s %s\n", q, m);
  fclose(f);
}

/* ---- processi e file ---- */
int pl_run(char *const argv[], int timeout_s) {
  pid_t p = fork();
  if (p < 0) return 127;
  if (!p) {
    setpgid(0, 0);
    int n = open("/dev/null", O_RDWR);
    if (n >= 0) { dup2(n, 0); dup2(n, 1); if (!getenv("KDASH_DEBUG")) dup2(n, 2); if (n > 2) close(n); }
    signal(SIGPIPE, SIG_DFL);
    execvp(argv[0], argv);
    _exit(127);
  }
  setpgid(p, p);
  int st;
  int passi = 0;
  for (int64_t fine = pl_mono() + timeout_s;;) {
    pid_t r = waitpid(p, &st, WNOHANG);
    if (r == p) return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    if (r < 0 && errno != EINTR) return 127;
    if (pl_mono() >= fine) break;
    usleep(passi++ < 40 ? 5000 : 50000);
  }
  /* un processo bloccato nel kernel non muore nemmeno con KILL: aspettare poco e andare avanti */
  kill(-p, SIGKILL);
  for (int i = 0; i < 20 && waitpid(p, &st, WNOHANG) == 0; i++) usleep(50000);
  pl_log("comando troppo lento: %s", argv[0]);
  return 124;
}
int pl_write_atomic(const char *abs, const void *b, size_t n) {
  char t[300];
  snprintf(t, sizeof t, "%s.tmp", abs);
  int fd = open(P(t), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) return -1;
  const char *c = b;
  size_t r = n;
  while (r) {
    ssize_t k = write(fd, c, r);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) break;
    c += k; r -= (size_t) k;
  }
  bool ok = !r && !fsync(fd);
  if (close(fd)) ok = false;
  if (ok && !rename(P(t), P(abs))) {
    char *b2 = strrchr(t, '/');          /* anche la cartella, o togliendo corrente si perde il cambio di nome */
    if (b2 && b2 > t) { *b2 = 0; int d = open(P(t), O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (d >= 0) { fsync(d); close(d); } }
    return 0;
  }
  unlink(P(t));
  return -1;
}
int pl_put(const char *abs, const char *s) {
  int fd = open(P(abs), O_WRONLY | O_CLOEXEC | (strncmp(abs, "/sys", 4) ? O_TRUNC : 0));
  if (fd < 0) return -1;
  ssize_t n = write(fd, s, strlen(s));
  int e = errno;
  close(fd);
  errno = e;
  return n == (ssize_t) strlen(s) ? 0 : -1;
}

/* ---- schermo, luce, batteria ---- */
int pl_show(const uint8_t *px, int pieno) {
  char f[512], y[12], prog[512];
  pl_path(f, sizeof f, PL_TMP "/schermo.pgm");
  pl_path(prog, sizeof prog, PL_TMP "/fbink");
  snprintf(y, sizeof y, "%d", KD_FOOTER_Y);
  int r = kd_write_pgm(f, pieno ? px : px + (size_t) KD_FOOTER_Y * KD_W, KD_W, pieno ? KD_H : KD_H - KD_FOOTER_Y);
  if (r) { pl_log("schermo: non riesco a scrivere l'immagine"); unlink(f); return -1; }
  char *a[] = { prog, "--pieno", f, pieno == 2 ? "pulisci" : NULL, NULL }, *b[] = { prog, "--striscia", f, y, NULL };
  r = pl_run(pieno ? a : b, 30);
  unlink(f);
  if (r) pl_log("schermo: fbink codice %d", r);
  return r ? -1 : 0;
}
int pl_show_rect(const uint8_t *px, int x, int y, int w, int h, bool veloce) {
  if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > KD_W || y + h > KD_H) return -1;
  uint8_t *q = malloc((size_t) w * (size_t) h);
  if (!q) return -1;
  for (int i = 0; i < h; i++) memcpy(q + (size_t) i * (size_t) w, px + (size_t) (y + i) * KD_W + x, (size_t) w);
  char f[512], xs[12], ys[12], prog[512];
  pl_path(f, sizeof f, PL_TMP "/riquadro.pgm");
  pl_path(prog, sizeof prog, PL_TMP "/fbink");
  snprintf(xs, sizeof xs, "%d", x);
  snprintf(ys, sizeof ys, "%d", y);
  int r = kd_write_pgm(f, q, w, h);
  free(q);
  char *a[] = { prog, "--riquadro", f, xs, ys, veloce ? "veloce" : NULL, NULL };
  if (!r) r = pl_run(a, 15);
  unlink(f);
  if (r) pl_log("schermo: riquadro, codice %d", r);
  return r ? -1 : 0;
}
void pl_light(int l) {
  static const unsigned char K[11] = { 0, 1, 3, 6, 10, 16, 25, 37, 53, 74, 100 };   /* l'occhio non e' lineare */
  if (l < 0) l = 0;
  if (l > 10) l = 10;
  if (pl_fake()) { char t[8]; snprintf(t, sizeof t, "%d\n", K[l]); pl_write_atomic("/tmp/luce", t, strlen(t)); return; }
  int fd = open("/dev/ntx_io", O_RDWR | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) { pl_log("luce: /dev/ntx_io non si apre"); return; }
  if (ioctl(fd, 241, (int) K[l])) pl_log("luce: comando rifiutato (%s)", strerror(errno));   /* CM_FRONT_LIGHT_SET, come nickel e KOReader */
  close(fd);
}
/* stessi comandi di KOReader: canale 4, corrente 1, ciclo 63 = accesa fissa, 0 = spenta. Senza, resta il lampeggio dell'avvio */
void pl_led(bool acceso) {
  const char *f = "/sys/devices/platform/pmic_light.1/lit";
  char b[512];
  if (access(pl_path(b, sizeof b, f), W_OK)) f = "/sys/devices/platform/ntx_led/lit";
  if (pl_put(f, "ch 4") | pl_put(f, "cur 1") | pl_put(f, acceso ? "dc 63" : "dc 0")) { static bool detto; if (!detto) pl_log("spia: comando non riuscito"); detto = true; }
}
static int leggi_int(const char *f, int *v) {
  FILE *p = fopen(f, "re");
  if (!p) return -1;
  int r = fscanf(p, "%d", v) == 1 ? 0 : -1;
  fclose(p);
  return r;
}
bool pl_in_carica(void) {
  char base[512], f[800], t[32];
  bool si = false;
  DIR *d = opendir(pl_path(base, sizeof base, "/sys/class/power_supply"));
  for (struct dirent *e; d && (e = readdir(d));) {
    if (e->d_name[0] == '.') continue;
    snprintf(f, sizeof f, "%.500s/%.200s/status", base, e->d_name);
    FILE *p = fopen(f, "re");
    if (!p) continue;
    if (fgets(t, sizeof t, p) && (!strncmp(t, "Charging", 8) || !strncmp(t, "Full", 4))) si = true;
    fclose(p);
  }
  if (d) closedir(d);
  return si;
}
int pl_battery(void) {
  char base[512], f[800], t[32];
  DIR *d = opendir(pl_path(base, sizeof base, "/sys/class/power_supply"));
  if (!d) return -1;
  int best = -1, v;
  for (struct dirent *e; (e = readdir(d));) {
    if (e->d_name[0] == '.') continue;
    snprintf(f, sizeof f, "%.500s/%.200s/capacity", base, e->d_name);
    if (leggi_int(f, &v) || v < 0 || v > 100) continue;
    snprintf(f, sizeof f, "%.500s/%.200s/type", base, e->d_name);
    FILE *p = fopen(f, "re");
    bool bat = p && fgets(t, sizeof t, p) && !strncmp(t, "Battery", 7);
    if (p) fclose(p);
    if (bat) { best = v; break; }
    if (best < 0) best = v;
  }
  closedir(d);
  return best;
}

/* ---- WPA: SHA-1, HMAC e PBKDF2 solo per la chiave Wi-Fi ---- */
typedef struct { uint32_t h[5]; } sha;
static const sha S0 = { { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 } };
static uint32_t rol(uint32_t x, int n) { return x << n | x >> (32 - n); }
static void giro(sha *s, const uint8_t *p) {
  uint32_t w[80], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t) p[4 * i] << 24 | (uint32_t) p[4 * i + 1] << 16 | (uint32_t) p[4 * i + 2] << 8 | p[4 * i + 3];
  for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  for (int i = 0; i < 80; i++) {
    uint32_t f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
               : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6;
    uint32_t t = rol(a, 5) + f + e + w[i];
    e = d; d = c; c = rol(b, 30); b = a; a = t;
  }
  s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
/* chiude un messaggio di n<=55 byte che segue un blocco di 64 gia' digerito */
static void coda(const sha *in, const uint8_t *m, size_t n, uint8_t out[20]) {
  uint8_t b[64] = { 0 };
  sha s = *in;
  memcpy(b, m, n);
  b[n] = 0x80;
  uint32_t bit = (uint32_t) (64 + n) * 8;
  b[62] = (uint8_t) (bit >> 8); b[63] = (uint8_t) bit;
  giro(&s, b);
  for (int i = 0; i < 5; i++) for (int j = 0; j < 4; j++) out[4 * i + j] = (uint8_t) (s.h[i] >> (24 - 8 * j));
}
int pl_wpa_psk(const char *pass, const char *ssid, size_t sl, uint8_t out[32]) {
  size_t pl = strlen(pass);
  if (pl < 8 || pl > 63 || !sl || sl > 32) return -1;
  uint8_t k[64], m[36], u[20], t[20];
  sha in = S0, est = S0;
  memset(k, 0x36, 64); for (size_t i = 0; i < pl; i++) k[i] ^= (uint8_t) pass[i];
  giro(&in, k);
  for (int i = 0; i < 64; i++) k[i] ^= 0x36 ^ 0x5c;
  giro(&est, k);
  for (int b = 1; b <= 2; b++) {
    memcpy(m, ssid, sl);
    m[sl] = m[sl + 1] = m[sl + 2] = 0; m[sl + 3] = (uint8_t) b;
    coda(&in, m, sl + 4, u); coda(&est, u, 20, u);
    memcpy(t, u, 20);
    for (int i = 1; i < 4096; i++) {
      coda(&in, u, 20, u); coda(&est, u, 20, u);
      for (int j = 0; j < 20; j++) t[j] ^= u[j];
    }
    memcpy(out + (b - 1) * 20, t, b == 1 ? 20 : 12);
  }
  memset(k, 0, sizeof k);
  return 0;
}
static void esa(char *o, const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) sprintf(o + 2 * i, "%02x", p[i]); }
int pl_wpa_conf(const char *ssid, const char *pass, char *out, size_t n) {
  size_t sl = strlen(ssid), pl = strlen(pass);
  char s[65] = "", k[65] = "", sic[96];
  uint8_t psk[32];
  if (!sl || sl > 32) return -1;
  esa(s, (const uint8_t *) ssid, sl);
  if (!pl) snprintf(sic, sizeof sic, "key_mgmt=NONE");
  else {
    if (pl == 64) {
      for (size_t i = 0; i < 64; i++) if (!isxdigit((unsigned char) pass[i])) return -2;
      memcpy(k, pass, 65);
    } else {
      if (pl_wpa_psk(pass, ssid, sl, psk)) return -2;
      esa(k, psk, 32);
    }
    snprintf(sic, sizeof sic, "key_mgmt=WPA-PSK\n\tpsk=%s", k);
  }
  int r = snprintf(out, n, "ctrl_interface=/var/run/wpa_supplicant\nupdate_config=0\nap_scan=1\nnetwork={\n\tssid=%s\n\tscan_ssid=1\n\t%s\n}\n", s, sic);
  return r > 0 && (size_t) r < n ? 0 : -1;
}
int pl_wifi_on(const pl_rete *v, int n) {
  char c[4000] = "", u[600], f[512], sc[512];
  int r = -1, buone = 0;
  for (int i = 0; i < n && i < 7; i++) {
    int e = pl_wpa_conf(v[i].ssid, v[i].pass, u, sizeof u);
    if (e) { if (!buone) r = e; continue; }
    char *b = buone ? strstr(u, "network={") : u;        /* l'intestazione una volta sola */
    size_t l = strlen(c);
    if (n > 1) { char *z = strrchr(b, '}'); snprintf(z, sizeof u - (size_t) (z - u), "\tpriority=%d\n}\n", n - i); }
    if (l + strlen(b) < sizeof c) { strcpy(c + l, b); buone++; }
  }
  memset(u, 0, sizeof u);
  if (!buone) return r == -2 ? WF_PASSWORD : WF_NON_TROVATA;
  pl_path(f, sizeof f, PL_TMP "/rete"); unlink(f);
  pl_path(f, sizeof f, PL_TMP "/wpa.conf");
  unlink(f);
  int fd = open(f, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) return WF_ALTRO;
  bool ok = write(fd, c, strlen(c)) == (ssize_t) strlen(c);
  close(fd);
  memset(c, 0, sizeof c);
  r = WF_ALTRO;
  if (ok) {
    char *a[] = { "sh", (char *) pl_path(sc, sizeof sc, PL_TMP "/wifi-on.sh"), f, NULL };
    r = pl_run(a, 180);
  }
  unlink(f);
  return r;
}
int pl_wifi_cerca(void) {
  char sc[512], f[512];
  char *a[] = { "sh", (char *) pl_path(sc, sizeof sc, PL_TMP "/wifi-on.sh"), "--cerca", (char *) pl_path(f, sizeof f, PL_TMP "/reti.txt"), NULL };
  unlink(f);
  return pl_run(a, 90);
}
void pl_wifi_off(void) {
  char sc[512];
  char *a[] = { "sh", (char *) pl_path(sc, sizeof sc, PL_TMP "/wifi-off.sh"), NULL };
  pl_run(a, 70);
}

/* ---- tasto accensione ---- */
#define KEY_POWER_ 116     /* la custodia (sensore magnetico, tasto 59) e il resto vengono ignorati */
#define LUNGO_MS 3000
struct evento { unsigned long sec, usec; uint16_t type, code; int32_t value; };  /* come lo scrive il kernel, non time64 */
static struct pollfd tasti[8];
/* ---- touch: protocollo "phoenix" del Glo HD (KOReader, Kobo_alyssum): per ogni dito TRACKING_ID, TOUCH_MAJOR (0 = alzato),
   POSITION_X/Y, poi SYN_REPORT. Gli assi sono scambiati e uno specchiato: x = 1071 - Y grezza, y = X grezza. ---- */
#define DITA 8
static struct { bool c[8]; int maxx, maxy; } td = { .maxx = KD_H - 1, .maxy = KD_W - 1 };
static struct { bool giu; int x, y; int64_t visto; } dito[DITA];
static int64_t ultimo_ev;
static int slot, primo = -1, px0, py0, modo_tocco, figlio_fd = -1;
static bool annullato, visto_mt;
static int64_t tocco_t0;
static struct { int x, y; } pronti[16];
static int npronti;
void pl_touch_mode(int m) { modo_tocco = m; }
void pl_figlio(int fd) { figlio_fd = fd; }
bool pl_tocco(int *x, int *y) {
  if (!npronti) return false;
  *x = pronti[0].x; *y = pronti[0].y;
  memmove(&pronti[0], &pronti[1], sizeof pronti[0] * (size_t) --npronti);
  return true;
}
static void tocco_schermo(int rx, int ry, int *x, int *y) {
  *x = KD_W - 1 - ry; *y = rx;            /* il pannello da' gia' i pixel, ruotati: come in KOReader */
  if (modo_tocco == 1 || modo_tocco == 3) *x = KD_W - 1 - *x;
  if (modo_tocco == 2 || modo_tocco == 3) *y = KD_H - 1 - *y;
  if (*x < 0) *x = 0;
  if (*x >= KD_W) *x = KD_W - 1;
  if (*y < 0) *y = 0;
  if (*y >= KD_H) *y = KD_H - 1;
}
static void touch_azzera(void) { memset(dito, 0, sizeof dito); slot = 0; primo = -1; annullato = false; }
static bool touch_evento(uint16_t type, uint16_t code, int32_t v, int64_t q) {   /* vero = c'e' un tocco pronto */
  /* un dito il cui distacco si e' perso (mano appoggiata, tasca) bloccherebbe il tocco per sempre: dopo un silenzio si riparte da zero */
  if (q - ultimo_ev > 1000 || q < ultimo_ev) touch_azzera();
  ultimo_ev = q;
  if (type == 3) {
    if (code == 0x39 || code == 0x2f) { visto_mt = true; if (v < 0) dito[slot].giu = false; else slot = v < DITA ? v : DITA - 1; }
    else if (code == 0x30) { visto_mt = true; dito[slot].giu = v > 0; dito[slot].visto = q; }
    else if (code == 0x35 || code == 0x00) dito[slot].x = v;
    else if (code == 0x36 || code == 0x01) dito[slot].y = v;
  } else if (type == 1 && code == 0x14a && !visto_mt) dito[slot].giu = v > 0;     /* BTN_TOUCH, pannelli semplici */
  else if (type == 0 && code == 3) touch_azzera();                                /* SYN_DROPPED */
  else if (type == 0 && code == 0) {
    int n = 0, k = -1;
    if (visto_mt) for (int i = 0; i < DITA; i++) if (dito[i].giu && q - dito[i].visto > 300) dito[i].giu = false;   /* non piu' nominato dal pannello */
    for (int i = 0; i < DITA; i++) if (dito[i].giu) { n++; if (k < 0) k = i; }
    if (primo < 0) {
      if (!n) return false;
      primo = k; annullato = n > 1; tocco_t0 = q;
      tocco_schermo(dito[k].x, dito[k].y, &px0, &py0);
      return false;
    }
    int x, y;
    tocco_schermo(dito[primo].x, dito[primo].y, &x, &y);
    if (n > 1 || (n == 1 && k != primo) || abs(x - px0) >= 40 || abs(y - py0) >= 40) annullato = true;
    if (n) return false;
    bool buono = !annullato && q >= tocco_t0 && q - tocco_t0 <= 1500;
    primo = -1;
    annullato = false;
    if (!buono || npronti >= 16) return false;
    pronti[npronti].x = px0; pronti[npronti++].y = py0;
    return true;
  }
  return false;
}
static int ntasti, fifo = -1;
static int64_t premuto = -1;   /* ms monotoni */

static int64_t ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t) t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
int pl_keys_open(void) {
  char base[512], f[800];
  for (int i = 0; i < ntasti; i++) close(tasti[i].fd);
  ntasti = 0;
  premuto = -1;
  DIR *d = opendir(pl_path(base, sizeof base, "/dev/input"));
  for (struct dirent *e; d && (e = readdir(d)) && ntasti < 7;) {
    if (strncmp(e->d_name, "event", 5)) continue;
    snprintf(f, sizeof f, "%.500s/%.200s", base, e->d_name);
    int fd = open(f, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    uint8_t bit[96] = { 0 };
    bool ha = pl_fake() || (ioctl(fd, _IOC(_IOC_READ, 'E', 0x21, sizeof bit), bit) >= 0 && (bit[KEY_POWER_ / 8] >> (KEY_POWER_ % 8) & 1));
    uint8_t ab[8] = { 0 };
    bool to = pl_fake() ? strstr(e->d_name, "event1") != NULL
                        : ioctl(fd, _IOC(_IOC_READ, 'E', 0x20 + 3, sizeof ab), ab) >= 0 && ((ab[6] >> 5 & 1) || (ab[0] & 3) == 3);
    if (!ha && !to) { close(fd); continue; }
    if (to) {
      int32_t ai[6];
      bool mt = pl_fake() || (ab[6] >> 5 & 1);
      if (!pl_fake() && ioctl(fd, _IOC(_IOC_READ, 'E', 0x40 + (mt ? 0x35 : 0), 24), ai) >= 0 && ai[2] > 200) td.maxx = ai[2];
      if (!pl_fake() && ioctl(fd, _IOC(_IOC_READ, 'E', 0x40 + (mt ? 0x36 : 1), 24), ai) >= 0 && ai[2] > 200) td.maxy = ai[2];
      touch_azzera();
      pl_log("touch: %s, limiti %d x %d", e->d_name, td.maxx, td.maxy);
    }
    td.c[ntasti] = to;
    tasti[ntasti].fd = fd;
    tasti[ntasti++].events = POLLIN;
  }
  if (d) closedir(d);
  /* udev scrive qui quando si attacca il caricatore; senza nickel nessuno legge e i suoi "echo" resterebbero appesi */
  if (fifo < 0) fifo = open(P("/tmp/nickel-hardware-status"), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  return ntasti;
}
/* legge gli eventi in coda; se registro != NULL usa gli orari del kernel (pressioni avvenute durante un aggiornamento) */
static int leggi_tasti(bool in_coda) {
  int esito = TASTO_NULLA;
  static int64_t giu = -1;
  for (int i = 0; i < ntasti; i++) {
    struct evento e;
    ssize_t n;
    while ((n = read(tasti[i].fd, &e, sizeof e)) == (ssize_t) sizeof e) {
      int64_t q = (int64_t) e.sec * 1000 + (int64_t) e.usec / 1000;
      if (td.c[i] && touch_evento(e.type, e.code, e.value, q) && esito == TASTO_NULLA) esito = TASTO_TOCCO;
      if (e.type != 1 || e.code != KEY_POWER_) continue;
      if (e.value == 1) { premuto = ms(); giu = q; }
      else if (e.value == 0) {
        int64_t dur = in_coda ? (giu >= 0 ? q - giu : 0) : (premuto >= 0 ? ms() - premuto : 0);
        if (dur >= LUNGO_MS && dur < 60000) esito = TASTO_LUNGO;
        else if (esito != TASTO_LUNGO && giu >= 0) esito = TASTO_BREVE;
        premuto = giu = -1;
      }
    }
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { close(tasti[i].fd); --ntasti; tasti[i] = tasti[ntasti]; td.c[i] = td.c[ntasti]; i--; }
  }
  return esito;
}
static bool svuota_fifo(void) {        /* vero = udev ha scritto: caricatore attaccato o staccato */
  char b[256];
  bool si = false;
  if (fifo >= 0) while (read(fifo, b, sizeof b) > 0) si = true;
  return si;
}
static int sospeso;
void pl_tocchi_scarta(void) {
  int k = leggi_tasti(false);
  npronti = 0;
  touch_azzera();
  if (k == TASTO_BREVE || k == TASTO_LUNGO) sospeso = k;
}
int pl_wait(int sec) {
  if (sospeso) { int k = sospeso; sospeso = 0; return k; }
  int64_t fine = ms() + (int64_t) sec * 1000;
  if (npronti) return TASTO_TOCCO;
  for (;;) {
    int64_t ora = ms(), t = fine - ora;
    if (premuto >= 0) {
      if (ora - premuto >= LUNGO_MS) { premuto = -1; return TASTO_LUNGO; }   /* senza aspettare il rilascio */
      t = premuto + LUNGO_MS - ora;
    }
    if (t < 0) t = 0;
    struct pollfd p[10];
    memcpy(p, tasti, sizeof(struct pollfd) * (size_t) ntasti);
    int n = ntasti;
    if (fifo >= 0) p[n++] = (struct pollfd){ .fd = fifo, .events = POLLIN };
    int nf = figlio_fd >= 0 ? n++ : -1;
    if (nf >= 0) p[nf] = (struct pollfd){ .fd = figlio_fd, .events = POLLIN };
    int r = poll(p, (nfds_t) n, (int) (t > 600000 ? 600000 : t));
    static int64_t cavo;
    if (svuota_fifo() && ms() - cavo > 2000) { cavo = ms(); return TASTO_NULLA; }
    if (r > 0) {
      int k = leggi_tasti(false);
      if (k) return k;
      if (nf >= 0 && p[nf].revents) return TASTO_FIGLIO;
    }
    else if (r < 0 && errno != EINTR) sleep(1);
    if (premuto < 0 && ms() >= fine) return TASTO_NULLA;
  }
}
int pl_keys_n(void) { return ntasti; }
int pl_keys_drain(void) {
  int k = leggi_tasti(true);
  svuota_fifo();
  return k == TASTO_LUNGO ? k : TASTO_NULLA;
}

/* Sospensione vera (mem) con sveglia RTC, stessa sequenza di KOReader. Non provata: chiamata solo da --prova-sonno. */
int pl_prova_sonno(int sec) {
  char b[32];
  int ora = 0;
  if (sec < 10 || sec > 3600 || leggi_int(P("/sys/class/rtc/rtc0/since_epoch"), &ora)) return -1;
  int64_t t0 = time(NULL);
  pl_put("/sys/class/rtc/rtc0/wakealarm", "0");
  snprintf(b, sizeof b, "%d", ora + sec);
  if (pl_put("/sys/class/rtc/rtc0/wakealarm", b)) { pl_log("prova sonno: sveglia RTC rifiutata, non dormo"); return -1; }
  if (leggi_int(P("/sys/class/rtc/rtc0/wakealarm"), &ora) || ora <= 0) { pl_log("prova sonno: sveglia non impostata, non dormo"); return -1; }
  pl_wifi_off();
  sync();
  pl_put("/sys/power/state-extended", "1");
  sleep(2);
  int r = pl_put("/sys/power/state", "mem"), e = errno;
  pl_put("/sys/power/state-extended", "0");
  pl_put("/sys/class/rtc/rtc0/wakealarm", "0");
  char *h[] = { "hwclock", "-s", "-u", NULL };
  pl_run(h, 10);
  pl_log("prova sonno: esito %d (%s), svegliato dopo %d s su %d", r, r ? strerror(e) : "ok", (int) (time(NULL) - t0), sec);
  return r;
}
