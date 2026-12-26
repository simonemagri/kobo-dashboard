/* Tastiera: stato del testo che si sta scrivendo. Uguale sul Kobo e nel simulatore. Nessun I/O. */
#include "model.h"
#include <stdio.h>
#include <string.h>
static size_t limite(const kd_scrivi *s) {   /* byte, NUL compreso: quanto entra nel campo di arrivo */
  static const size_t L[] = { 0, 121, sizeof ((kd_item *)0)->dove, sizeof ((kd_item *)0)->paga, sizeof ((kd_item *)0)->note, sizeof ((kd_item *)0)->title, 64, sizeof ((kd_segno *)0)->nota };
  return s->modo > 0 && s->modo < 8 ? L[s->modo] : 0;
}
/* maiuscola da sola all'inizio e dopo il punto; mai nel compenso */
static void maiuscola(kd_scrivi *s) {
  size_t n = strlen(s->testo);
  s->maiusc = s->modo != SCRIVI_PAGA && s->modo != SCRIVI_WIFI && (!n || (n > 1 && s->testo[n - 1] == ' ' && strchr(".!?", s->testo[n - 2])));
}
void kd_scrivi_apri(kd_scrivi *s, int modo, const char *testo) {
  memset(s, 0, sizeof *s);
  s->modo = modo; s->cat = CAT_FARE;
  size_t n = testo ? strlen(testo) : 0, m = limite(s);
  if (!m) { s->modo = 0; return; }
  if (n >= m) { n = m - 1; while (n && ((unsigned char)testo[n] & 0xC0) == 0x80) n--; }
  if (n) memcpy(s->testo, testo, n);
  maiuscola(s);
}
bool kd_scrivi_tasto(kd_scrivi *s, int c) {
  size_t n = strlen(s->testo);
  if (!limite(s)) return false;
  if (c == TASTO_MAIUSC) { s->maiusc = !s->maiusc; return true; }
  if (c == TASTO_SIMBOLI) { s->simboli = !s->simboli; return true; }
  if (c == TASTO_CANC) {
    if (!n) return false;
    do n--; while (n && ((unsigned char)s->testo[n] & 0xC0) == 0x80);
    s->testo[n] = 0; maiuscola(s);
    return true;
  }
  if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE)) c += 32;   /* vale lo stato di adesso, non quello disegnato: si scrive piu' in fretta dello schermo */
  if (s->maiusc && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE))) c -= 32;
  char u[4]; size_t k;
  if (c < 32 || c > 0xFFFF) return false;
  if (c < 0x80) { u[0] = (char)c; k = 1; }
  else if (c < 0x800) { u[0] = (char)(0xC0 | c >> 6); u[1] = (char)(0x80 | (c & 63)); k = 2; }
  else { u[0] = (char)(0xE0 | c >> 12); u[1] = (char)(0x80 | (c >> 6 & 63)); u[2] = (char)(0x80 | (c & 63)); k = 3; }
  if (n + k >= limite(s) || (c == ' ' && s->modo != SCRIVI_WIFI && (!n || s->testo[n - 1] == ' '))) return false;
  memcpy(s->testo + n, u, k); s->testo[n + k] = 0;
  maiuscola(s);
  if (c == ' ') s->simboli = false;                       /* come sul telefono: dopo lo spazio tornano le lettere */
  return true;
}
static int serie(int d) {                                 /* giorni in fila: solo per le differenze */
  int y = d / 10000, m = d / 100 % 100;
  if (m < 3) { y--; m += 12; }
  return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d % 100;
}
void kd_scrivi_giorno(kd_scrivi *s, int data, int oggi, bool ricorrente) {
  int k = data ? serie(data) - serie(oggi) : 0;
  s->fisso = ricorrente; s->data = 0;
  if (!data) s->giorno = SENZA_DATA;
  else if (k >= 0 && k < 7) s->giorno = k;
  else { s->giorno = ALTRO_GIORNO; s->data = data; }
}
void kd_scrivi_voce(kd_scrivi *s, const kd_item *it, int oggi) {
  char b[200];
  bool ora = strlen(it->time) == 5 && it->time[2] == ':';
  snprintf(b, sizeof b, "%s%s%s", it->title, ora ? " " : "", ora ? it->time : "");
  kd_scrivi_apri(s, SCRIVI_MODIFICA, b);
  kd_scrivi_giorno(s, it->date, oggi, it->recurring);
  s->cat = it->job ? (it->cat == CAT_FOTO || it->cat == CAT_VIDEO ? it->cat : CAT_LAVORO) : it->cat == CAT_SCUOLA ? CAT_SCUOLA : CAT_FARE;
}
static bool cifra(char c) { return c >= '0' && c <= '9'; }
/* vale "23:00" ovunque, oppure "alle 23", "ore 9:30" */
void kd_scrivi_ora(const char *t, char *titolo, size_t len, char ora[6]) {
  size_t n = strlen(t), a = 0, b = 0;
  ora[0] = 0;
  for (size_t i = 0; i < n && !ora[0]; i++) {
    if (!cifra(t[i]) || (i && t[i - 1] != ' ')) continue;
    size_t j = i; int h = 0, m = 0;
    while (cifra(t[j]) && j < i + 2) h = h * 10 + t[j++] - '0';
    bool min = t[j] == ':' && cifra(t[j + 1]) && cifra(t[j + 2]);
    if (min) { m = (t[j + 1] - '0') * 10 + t[j + 2] - '0'; j += 3; }
    if ((t[j] && t[j] != ' ' && t[j] != ',' && t[j] != '.') || h > (min ? 28 : 24) || m > 59) continue;
    static const char *const P[] = { "alle ", "ore " };
    size_t da = i; bool parola = false;
    for (int k = 1; k >= 0; k--) {                         /* anche "alle ore 23" */
      size_t l = strlen(P[k]);
      if (da >= l && (da == l || t[da - l - 1] == ' ') && !strncmp(t + da - l + 1, P[k] + 1, l - 1) && (t[da - l] | 32) == P[k][0]) { da -= l; parola = true; }
    }
    if (!min && !parola) continue;
    ora[0] = (char)(48 + h / 10); ora[1] = (char)(48 + h % 10); ora[2] = 58; ora[3] = (char)(48 + m / 10); ora[4] = (char)(48 + m % 10); ora[5] = 0; a = da; b = j;
  }
  if (ora[0]) { while (a && t[a - 1] == ' ') a--; if (!a) while (t[b] == ' ') b++; }
  size_t k = 0;
  for (size_t i = 0; i < n && k + 1 < len; i++) if (i < a || i >= b) titolo[k++] = t[i];
  while (k && (titolo[k - 1] == ' ' || ((unsigned char)titolo[k - 1] & 0xC0) == 0xC0)) k--;
  titolo[k] = 0;
}
