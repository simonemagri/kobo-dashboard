/* HTTPS minimo con mbedTLS. Regole: certificati sempre verificati, un solo limite di tempo per l'intera richiesta,
   dimensioni limitate, e mai URL, token o contenuti nei messaggi d'errore (gli URL iCloud sono segreti). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "textutil.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

extern const unsigned char kd_ca_bundle[];
enum { MAX_HEAD = 32768, MAX_REDIRECT = 3, MAX_URL = 2048 };

static int urandom(unsigned char *p, size_t n) {
  int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;
  while (n) {
    ssize_t r = read(fd, p, n);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) break;
    p += r;
    n -= (size_t)r;
  }
  close(fd);
  return n ? -1 : 0;
}
int mbedtls_hardware_poll(void *data, unsigned char *out, size_t len, size_t *olen);
int mbedtls_hardware_poll(void *data, unsigned char *out, size_t len, size_t *olen) {
  (void)data;
  *olen = 0;
  if (urandom(out, len)) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
  *olen = len;
  return 0;
}

static int64_t now_ms(void) {                          /* non risente dei cambi d'orologio */
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}
/* attende l'evento fino alla scadenza: 1 pronto, 0 scaduto, -1 errore */
static int wait_fd(int fd, short ev, int64_t deadline) {
  for (;;) {
    int64_t left = deadline - now_ms();
    if (left <= 0) return 0;
    struct pollfd p = {fd, ev, 0};
    int r = poll(&p, 1, left > 3600000 ? 3600000 : (int)left);
    if (r > 0) return 1;                               /* anche POLLERR/POLLHUP: lo dira' la lettura */
    if (r < 0 && errno != EINTR) return -1;
  }
}

/* ---- connessione ---- */
typedef struct {
  int fd;
  bool tls;
  mbedtls_ssl_context ssl;
  int64_t deadline;
  unsigned char buf[4096];
  size_t pos, len;
} conn;
enum { E_EOF = -1, E_TIME = -2, E_IO = -3, E_ABRUPT = -4 };

static int bio_send(void *c, const unsigned char *b, size_t n) {
  ssize_t r = send(((conn *)c)->fd, b, n, MSG_NOSIGNAL);
  if (r >= 0) return (int)r;
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
static int bio_recv(void *c, unsigned char *b, size_t n) {
  ssize_t r = recv(((conn *)c)->fd, b, n, 0);
  if (r >= 0) return (int)r;                           /* 0: mbedTLS lo trasforma in CONN_EOF */
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
static int dial(const char *host, const char *port, int type, int64_t deadline, char err[96]) {
  /* prima IPv4 (il Kobo sta su reti di casa), poi IPv6; getaddrinfo di musl si ferma da solo dopo pochi secondi */
  static const int fam[2] = {AF_INET, AF_INET6};
  bool found = false, late = false;
  for (int f = 0; f < 2 && now_ms() < deadline; f++) {
    struct addrinfo h = {0}, *l = NULL;
    h.ai_family = fam[f];
    h.ai_socktype = type;
    if (getaddrinfo(host, port, &h, &l)) continue;
    found = true;
    int tries = 0;
    for (struct addrinfo *a = l; a && tries < 4; a = a->ai_next, tries++) {
      int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
      if (fd < 0) continue;
      fcntl(fd, F_SETFD, FD_CLOEXEC);
      fcntl(fd, F_SETFL, O_NONBLOCK);
      int e = 0;
      socklen_t el = sizeof e;
      if (connect(fd, a->ai_addr, a->ai_addrlen)) {
        int64_t now = now_ms(), lim = a->ai_next ? now + (deadline - now) / 2 : deadline;  /* un indirizzo morto non consuma tutto */
        e = errno;
        if (e == EINPROGRESS || e == EINTR) {
          int w = wait_fd(fd, POLLOUT, lim);
          if (w <= 0) { late = true; e = ETIMEDOUT; }
          else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &el)) e = EIO;
        }
      }
      if (!e) { freeaddrinfo(l); return fd; }
      close(fd);
    }
    freeaddrinfo(l);
  }
  snprintf(err, 96, "%s", !found ? "nome del server non risolto (DNS)" : late ? "tempo scaduto in connessione" : "connessione rifiutata");
  return -1;
}
static int raw_read(conn *c) {                         /* riempie buf; >0 byte, altrimenti E_* */
  for (;;) {
    int r;
    short ev = POLLIN;
    if (now_ms() >= c->deadline) return E_TIME;
    if (c->tls) {
      r = mbedtls_ssl_read(&c->ssl, c->buf, sizeof c->buf);
      if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return E_EOF;
      if (r == 0 || r == MBEDTLS_ERR_SSL_CONN_EOF) return E_ABRUPT;
      if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
      if (r == MBEDTLS_ERR_SSL_WANT_WRITE) ev = POLLOUT;
      else if (r < 0 && r != MBEDTLS_ERR_SSL_WANT_READ) return E_IO;
    } else {
      r = (int)recv(c->fd, c->buf, sizeof c->buf, 0);
      if (!r) return E_EOF;
      if (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return E_IO;
    }
    if (r > 0) { c->pos = 0; c->len = (size_t)r; return r; }
    int w = wait_fd(c->fd, ev, c->deadline);
    if (w <= 0) return w ? E_IO : E_TIME;
  }
}
static int write_all(conn *c, const char *b, size_t n) {
  while (n) {
    int r;
    short ev = POLLOUT;
    if (c->tls) {
      r = mbedtls_ssl_write(&c->ssl, (const unsigned char *)b, n);
      if (r == MBEDTLS_ERR_SSL_WANT_READ) ev = POLLIN;
      else if (r < 0 && r != MBEDTLS_ERR_SSL_WANT_WRITE && r != MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) return E_IO;
    } else {
      r = (int)send(c->fd, b, n, MSG_NOSIGNAL);
      if (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return E_IO;
    }
    if (r > 0) { b += r; n -= (size_t)r; continue; }
    int w = wait_fd(c->fd, ev, c->deadline);
    if (w <= 0) return w ? E_IO : E_TIME;
  }
  return 0;
}
static int get_line(conn *c, char *line, size_t cap, size_t *budget) {  /* senza CRLF; -errore se troppo lunga */
  size_t n = 0;
  for (;;) {
    if (c->pos == c->len) { int r = raw_read(c); if (r < 0) return r == E_EOF ? E_ABRUPT : r; }
    char ch = (char)c->buf[c->pos++];
    if (!(*budget)--) { *budget = 0; return E_IO; }
    if (ch == '\n') { if (n && line[n - 1] == '\r') n--; line[n] = 0; return (int)n; }
    if (n + 1 < cap) line[n++] = ch ? ch : ' ';        /* le righe piu' lunghe vengono troncate */
  }
}

/* ---- HTTP ---- */
typedef struct { int status; long long clen; bool chunked, encoded, close_ok; char location[MAX_URL]; char date[64]; } head;

static const char *value_of(const char *line, const char *name) {
  size_t n = strlen(name);
  if (!kd_ieqn(line, name, n) || line[n] != ':') return NULL;
  line += n + 1;
  while (*line == ' ' || *line == '\t') line++;
  return line;
}
static int read_head(conn *c, head *h, char err[96]) {
  size_t budget = MAX_HEAD;
  char line[MAX_URL + 32];
  for (int skip = 0; skip < 5; skip++) {               /* salta le risposte 1xx */
    memset(h, 0, sizeof *h);
    h->clen = -1;
    int r = get_line(c, line, sizeof line, &budget);
    if (r < 0) goto fail;
    if (strncmp(line, "HTTP/1.", 7) || strlen(line) < 12 || line[8] != ' ' || (h->status = kd_parse_uint(line + 9, 3)) < 100) {
      snprintf(err, 96, "risposta non HTTP");
      return E_IO;
    }
    while ((r = get_line(c, line, sizeof line, &budget)) > 0) {
      const char *v;
      if ((v = value_of(line, "Content-Length"))) {
        long long n = 0;
        int d = 0;
        for (; v[d] >= '0' && v[d] <= '9' && d < 16; d++) n = n * 10 + v[d] - '0';
        if (!d || (v[d] && v[d] != ' ') || (h->clen >= 0 && h->clen != n)) { snprintf(err, 96, "lunghezza della risposta non valida"); return E_IO; }
        h->clen = n;
      } else if ((v = value_of(line, "Transfer-Encoding"))) {
        if (kd_ieq(v, "chunked")) h->chunked = true;
        else if (!kd_ieq(v, "identity")) h->encoded = true;
      } else if ((v = value_of(line, "Content-Encoding"))) { if (*v && !kd_ieq(v, "identity")) h->encoded = true; }
      else if ((v = value_of(line, "Location"))) { if (strlen(v) < sizeof h->location - 1 && strlen(line) < sizeof line - 1) strcpy(h->location, v); }
      else if ((v = value_of(line, "Date"))) snprintf(h->date, sizeof h->date, "%.60s", v);
    }
    if (r < 0) goto fail;
    if (h->status >= 200) return 0;
    continue;
  fail:
    snprintf(err, 96, "%s", r == E_TIME ? "tempo scaduto in attesa della risposta" : r == E_IO ? "risposta non valida" : "connessione interrotta");
    return r;
  }
  snprintf(err, 96, "risposta non valida");
  return E_IO;
}
/* aggiunge fino a want byte (want<0: fino alla chiusura) */
static int take(conn *c, kd_resp *r, long long want, size_t max) {
  while (want) {
    if (c->pos == c->len) {
      int e = raw_read(c);
      if (e == E_EOF && want < 0) return 0;
      if (e < 0) return e == E_EOF ? E_ABRUPT : e;
    }
    size_t n = c->len - c->pos;
    if (want >= 0 && (long long)n > want) n = (size_t)want;
    if (n > max - r->len) return -10;
    char *p = r->body;
    size_t need = r->len + n + 1, cap = 4096;
    while (cap < need) cap *= 2;
    size_t had = 4096;
    while (had < r->len + 1) had *= 2;
    if (!p || cap != had) {
      if (!(p = realloc(r->body, cap))) return -11;
      r->body = p;
    }
    memcpy(p + r->len, c->buf + c->pos, n);
    c->pos += n;
    r->len += n;
    p[r->len] = 0;
    if (want > 0) want -= (long long)n;
  }
  return 0;
}
static int read_body(conn *c, const head *h, kd_resp *r, size_t max) {
  int e = 0;
  if (h->status == 204 || h->status == 304) return 0;
  if (h->encoded) return -12;
  if (h->chunked) {
    char line[256];
    for (;;) {
      size_t budget = 1024, n = 0, i = 0;
      if ((e = get_line(c, line, sizeof line, &budget)) < 0) return e;
      for (; i < 8; i++) {
        int d = line[i] >= '0' && line[i] <= '9' ? line[i] - '0' : (line[i] | 32) >= 'a' && (line[i] | 32) <= 'f' ? (line[i] | 32) - 'a' + 10 : -1;
        if (d < 0) break;
        if (n > 0x7FFFFFF) return E_IO;
        n = n * 16 + (size_t)d;
      }
      if (!i || (line[i] && line[i] != ';' && line[i] != ' ')) return E_IO;
      if (!n) {                                        /* eventuali intestazioni finali */
        budget = MAX_HEAD;
        while ((e = get_line(c, line, sizeof line, &budget)) > 0) {}
        return e;
      }
      if (n > max - r->len) return -10;
      if ((e = take(c, r, (long long)n, max))) return e;
      budget = 8;
      if ((e = get_line(c, line, sizeof line, &budget))) return e < 0 ? e : E_IO;
    }
  }
  if (h->clen > (long long)max) return -10;
  return take(c, r, h->clen, max);
}

/* ---- URL ---- */
typedef struct { char host[254], port[6], path[MAX_URL]; } url_t;
static bool parse_url(const char *u, url_t *o) {       /* accetta solo https:// e webcal:// */
  size_t s = kd_ieqn(u, "https://", 8) ? 8 : kd_ieqn(u, "webcal://", 9) ? 9 : 0;
  if (!s || strlen(u) >= MAX_URL) return false;
  for (const char *p = u; *p; p++) if ((unsigned char)*p <= 32 || (unsigned char)*p > 126) return false;
  u += s;
  size_t n = strcspn(u, "/?#"), h = 0;
  while (h < n && ((u[h] >= '0' && u[h] <= '9') || ((u[h] | 32) >= 'a' && (u[h] | 32) <= 'z') || u[h] == '-' || u[h] == '.')) h++;
  if (!h || h >= sizeof o->host) return false;
  memcpy(o->host, u, h);
  o->host[h] = 0;
  strcpy(o->port, "443");
  if (h < n) {                                         /* resta solo ":porta"; niente utente@ */
    size_t d = n - h - 1;
    if (u[h] != ':' || !d || d > 5 || kd_parse_uint(u + h + 1, (int)d) < 1 || kd_parse_uint(u + h + 1, (int)d) > 65535) return false;
    memcpy(o->port, u + h + 1, d);
    o->port[d] = 0;
  }
  u += n;
  n = strcspn(u, "#");
  snprintf(o->path, sizeof o->path, "%s%.*s", *u == '/' ? "" : "/", (int)n, u);
  return true;
}
static bool same_origin(const url_t *a, const url_t *b) { return kd_ieq(a->host, b->host) && !strcmp(a->port, b->port); }
static bool resolve(const url_t *base, const char *loc, url_t *out) {
  char t[MAX_URL + 300];
  if (kd_ieqn(loc, "https://", 8)) return parse_url(loc, out);
  if (loc[0] == '/' && loc[1] == '/') snprintf(t, sizeof t, "https:%s", loc);
  else if (loc[0] == '/') snprintf(t, sizeof t, "https://%s:%s%s", base->host, base->port, loc);
  else return false;                                   /* http://, altri schemi e percorsi relativi: rifiutati */
  return parse_url(t, out);
}

/* ---- TLS ---- */
static int load_roots(mbedtls_x509_crt *ca) {
#ifdef KD_TEST
  const char *path = getenv("KD_CA_FILE");
  if (path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    static unsigned char pem[65536];
    size_t n = fread(pem, 1, sizeof pem - 1, f);
    fclose(f);
    pem[n] = 0;
    return mbedtls_x509_crt_parse(ca, pem, n + 1) ? -1 : 0;
  }
#endif
  int ok = 0;
  for (const unsigned char *p = kd_ca_bundle; p[0] | p[1]; p += 2 + (p[0] << 8 | p[1]))
    if (!mbedtls_x509_crt_parse_der_nocopy(ca, p + 2, (size_t)(p[0] << 8 | p[1]))) ok++;
  return ok ? 0 : -1;                                  /* una radice illeggibile non blocca le altre */
}
#ifdef KD_TEST
int kd_test_roots(void);
int kd_test_roots(void) {
  mbedtls_x509_crt ca;
  int n = 0;
  mbedtls_x509_crt_init(&ca);
  psa_crypto_init();
  if (!load_roots(&ca)) for (mbedtls_x509_crt *c = &ca; c && c->raw.len; c = c->next) n++;
  mbedtls_x509_crt_free(&ca);
  return n;
}
#endif
static void cert_error(uint32_t f, char err[96]) {
  const char *m = f & MBEDTLS_X509_BADCERT_FUTURE ? "certificato non ancora valido (orologio sbagliato?)" :
                  f & MBEDTLS_X509_BADCERT_EXPIRED ? "certificato scaduto (o orologio sbagliato)" :
                  f & MBEDTLS_X509_BADCERT_CN_MISMATCH ? "certificato di un altro sito" :
                  f & MBEDTLS_X509_BADCERT_NOT_TRUSTED ? "certificato di un'autorita' non riconosciuta" : "certificato non valido";
  snprintf(err, 96, "%s", m);
}
/* una sola richiesta, senza seguire i redirect. 0 = risposta HTTP completa */
static int request(const url_t *u, const char *bearer, const char *post, bool *inviata, kd_resp *r, head *h, int64_t deadline, size_t max) {
  int rc = -1, e;
  char *req = NULL;
  size_t reqn = 0;
  conn *c = calloc(1, sizeof *c);
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_entropy_context ent;
  mbedtls_ctr_drbg_context rng;
  if (!c) { snprintf(r->err, sizeof r->err, "memoria insufficiente"); return -1; }
  c->fd = -1;
  c->tls = true;
  c->deadline = deadline;
  mbedtls_ssl_init(&c->ssl);
  mbedtls_ssl_config_init(&conf);
  mbedtls_x509_crt_init(&ca);
  mbedtls_entropy_init(&ent);
  mbedtls_ctr_drbg_init(&rng);
  if (psa_crypto_init() != PSA_SUCCESS || mbedtls_ctr_drbg_seed(&rng, mbedtls_entropy_func, &ent, NULL, 0) || load_roots(&ca) ||
      mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) {
    snprintf(r->err, sizeof r->err, "avvio TLS non riuscito");
    goto out;
  }
  mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
  mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &rng);
  mbedtls_ssl_conf_min_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_max_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_3);
  if (mbedtls_ssl_setup(&c->ssl, &conf) || mbedtls_ssl_set_hostname(&c->ssl, u->host)) {
    snprintf(r->err, sizeof r->err, "avvio TLS non riuscito");
    goto out;
  }
  if ((c->fd = dial(u->host, u->port, SOCK_STREAM, deadline, r->err)) < 0) goto out;
  mbedtls_ssl_set_bio(&c->ssl, c, bio_send, bio_recv, NULL);
  while ((e = mbedtls_ssl_handshake(&c->ssl))) {
    if (e == MBEDTLS_ERR_SSL_WANT_READ || e == MBEDTLS_ERR_SSL_WANT_WRITE) {
      int w = wait_fd(c->fd, e == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, deadline);
      if (w > 0) continue;
      snprintf(r->err, sizeof r->err, "tempo scaduto nell'avvio della connessione sicura");
      goto out;
    }
    uint32_t f = mbedtls_ssl_get_verify_result(&c->ssl);
    if (f && f != 0xFFFFFFFFu) cert_error(f, r->err);
    else snprintf(r->err, sizeof r->err, "connessione sicura non riuscita (-0x%04x)", (unsigned)-e);
    goto out;
  }
  if (mbedtls_ssl_get_verify_result(&c->ssl)) { cert_error(mbedtls_ssl_get_verify_result(&c->ssl), r->err); goto out; }
#ifdef KD_TEST
  if (getenv("KD_TEST_VERBOSE")) fprintf(stderr, "%s %s\n", mbedtls_ssl_get_version(&c->ssl), mbedtls_ssl_get_ciphersuite(&c->ssl));
#endif
  bool defport = !strcmp(u->port, "443");
  reqn = strlen(u->path) + strlen(u->host) + (bearer ? strlen(bearer) : 0) + (post ? strlen(post) : 0) + 384;
  if (!(req = malloc(reqn))) { snprintf(r->err, sizeof r->err, "memoria insufficiente"); goto out; }
  char corpo[96] = "";
  if (post) snprintf(corpo, sizeof corpo, "Content-Type: application/json\r\nContent-Length: %u\r\n", (unsigned)strlen(post));
  int n = snprintf(req, reqn, "%s %s HTTP/1.1\r\nHost: %s%s%s\r\nUser-Agent: kdash/1.0\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n%s%s%s%s\r\n%s",
                   post ? "POST" : "GET", u->path, u->host, defport ? "" : ":", defport ? "" : u->port, bearer ? "Authorization: Bearer " : "", bearer ? bearer : "", bearer ? "\r\n" : "", corpo, post ? post : "");
  if (inviata) *inviata = true;
  if ((e = write_all(c, req, (size_t)n))) {
    snprintf(r->err, sizeof r->err, "%s", e == E_TIME ? "tempo scaduto nell'invio" : "connessione interrotta");
    goto out;
  }
  if (read_head(c, h, r->err)) goto out;
  r->status = h->status;
  if (h->status >= 300 && h->status < 400) { rc = 0; goto out; }   /* il corpo di un redirect non interessa */
  if ((e = read_body(c, h, r, max))) {
    snprintf(r->err, sizeof r->err, "%s", e == E_TIME ? "tempo scaduto durante lo scaricamento" : e == E_ABRUPT ? "risposta interrotta a meta'" :
             e == -10 ? "risposta troppo grande" : e == -11 ? "memoria insufficiente" : e == -12 ? "risposta compressa non richiesta" : "risposta non valida");
    goto out;
  }
  if (!r->body && !(r->body = calloc(1, 1))) { snprintf(r->err, sizeof r->err, "memoria insufficiente"); goto out; }
  rc = 0;
out:
  if (req) { mbedtls_platform_zeroize(req, reqn); free(req); }
  if (c->fd >= 0) { if (!rc) mbedtls_ssl_close_notify(&c->ssl); close(c->fd); }
  mbedtls_ssl_free(&c->ssl);
  mbedtls_ssl_config_free(&conf);
  mbedtls_x509_crt_free(&ca);
  mbedtls_ctr_drbg_free(&rng);
  mbedtls_entropy_free(&ent);
  mbedtls_platform_zeroize(c, sizeof *c);
  free(c);
  return rc;
}
void kd_resp_free(kd_resp *r) {
  if (!r) return;
  free(r->body);
  r->body = NULL;
  r->len = 0;
}
/* 0 solo con stato 2xx e corpo completo (sempre terminato da NUL). Altrimenti <0 e motivo in r->err (sempre mostrabile);
   r->status resta valorizzato se il server ha risposto (401 = token errato). timeout_s vale per l'intera richiesta, redirect compresi. */
int kd_get(const char *url, const char *bearer, kd_resp *r, int timeout_s, size_t max_body) {
  memset(r, 0, sizeof *r);
  if (timeout_s < 1) timeout_s = 1;
  if (max_body > 64u << 20) max_body = 64u << 20;
  int64_t deadline = now_ms() + timeout_s * 1000LL;
  if (bearer && !*bearer) bearer = NULL;
  for (const char *p = bearer; p && *p; p++) if ((unsigned char)*p <= 32 || (unsigned char)*p > 126) { snprintf(r->err, sizeof r->err, "token non valido"); return -1; }
  url_t *u = malloc(2 * sizeof *u);
  head *h = malloc(sizeof *h);
  int rc = -1;
  if (!u || !h) snprintf(r->err, sizeof r->err, "memoria insufficiente");
  else if (!url || !parse_url(url, &u[0])) snprintf(r->err, sizeof r->err, "indirizzo non valido");
  else for (int hop = 0;; hop++) {
    kd_resp_free(r);
    r->status = 0;
    if (request(&u[0], bearer, NULL, NULL, r, h, deadline, max_body)) break;
    int s = h->status;
    if (s == 301 || s == 302 || s == 303 || s == 307 || s == 308) {
      if (hop == MAX_REDIRECT) { snprintf(r->err, sizeof r->err, "troppi reindirizzamenti"); break; }
      if (!resolve(&u[0], h->location, &u[1])) { snprintf(r->err, sizeof r->err, "reindirizzamento non sicuro rifiutato"); break; }
      if (!same_origin(&u[0], &u[1])) bearer = NULL;   /* perso per sempre: non torna nemmeno se si rientra sull'host di partenza */
      u[0] = u[1];
      continue;
    }
    if (s >= 200 && s < 300) rc = 0;
    else snprintf(r->err, sizeof r->err, "il server ha risposto %d", s);
    break;
  }
  if (rc) kd_resp_free(r);
  if (u) mbedtls_platform_zeroize(u, 2 * sizeof *u);
  if (h) mbedtls_platform_zeroize(h, sizeof *h);
  free(u);
  free(h);
  return rc;
}

/* POST senza redirect. Ritorna 0 con 2xx; -1 con altro stato o se la richiesta NON e' partita; -2 se e' partita ma la risposta
   non e' arrivata (il server potrebbe averla eseguita: il chiamante decide se ripeterla). */
int kd_post(const char *url, const char *bearer, const char *json, kd_resp *r, int timeout_s, size_t max_body) {
  memset(r, 0, sizeof *r);
  if (timeout_s < 1) timeout_s = 1;
  if (bearer && !*bearer) bearer = NULL;
  for (const char *p = bearer; p && *p; p++) if ((unsigned char)*p <= 32 || (unsigned char)*p > 126) { snprintf(r->err, sizeof r->err, "token non valido"); return -1; }
  url_t *u = malloc(sizeof *u);
  head *h = malloc(sizeof *h);
  int rc = -1;
  bool inviata = false;
  if (!u || !h) snprintf(r->err, sizeof r->err, "memoria insufficiente");
  else if (!url || !parse_url(url, u)) snprintf(r->err, sizeof r->err, "indirizzo non valido");
  else if (request(u, bearer, json ? json : "", &inviata, r, h, now_ms() + timeout_s * 1000LL, max_body)) {
    if (r->status >= 200 && r->status < 300) rc = 0;           /* l'esito c'e', il corpo non interessa */
    else if (!r->status && inviata) rc = -2;
  } else if (r->status >= 200 && r->status < 300) rc = 0;
  else snprintf(r->err, sizeof r->err, "il server ha risposto %d", r->status);
  if (rc) kd_resp_free(r);
  free(u);
  if (h) mbedtls_platform_zeroize(h, sizeof *h);
  free(h);
  return rc;
}

/* ---- ora esatta ---- */
static bool plausible(int64_t t) { return t >= 1796083200LL && t < 2208988800LL; }   /* 2026-12-01 .. 2040-01-01 UTC */
static int64_t sntp(const char *host, const char *port, int64_t deadline) {
  char err[96];
  unsigned char q[48] = {0x23}, a[128];                /* versione 4, client */
  int fd = dial(host, port, SOCK_DGRAM, deadline, err);
  if (fd < 0) return 0;
  int64_t res = 0;
  if (!urandom(q + 40, 8) && send(fd, q, sizeof q, MSG_NOSIGNAL) == (ssize_t)sizeof q)  /* il socket e' connesso: solo risposte da quel server */
    while (!res && wait_fd(fd, POLLIN, deadline) > 0) {
      ssize_t n = recv(fd, a, sizeof a, 0);
      if (n < 0) { if (errno == EAGAIN || errno == EINTR) continue; break; }
      uint32_t s = (uint32_t)a[40] << 24 | (uint32_t)a[41] << 16 | (uint32_t)a[42] << 8 | a[43];
      if (n < 48 || memcmp(a + 24, q + 40, 8)) continue;                    /* non e' la risposta alla nostra domanda */
      if ((a[0] & 7) != 4 || (a[0] >> 6) == 3 || !a[1] || a[1] > 15 || !s) break;   /* non sincronizzato o rifiuto */
      int64_t t = (int64_t)s - 2208988800LL + (s < 0x80000000u ? 4294967296LL : 0);  /* era NTP 1 dal febbraio 2036 */
      if (a[44] & 0x80) t++;                           /* arrotonda */
      if (!plausible(t)) break;
      res = t;
    }
  close(fd);
  return res;
}
static int64_t parse_http_date(const char *s) {        /* "Sat, 26 Dec 2026 15:00:00 GMT" */
  static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  if (strlen(s) < 29 || s[3] != ',' || strcmp(s + 25, " GMT")) return 0;
  int d = kd_parse_uint(s + 5, 2), y = kd_parse_uint(s + 12, 4), h = kd_parse_uint(s + 17, 2), m = kd_parse_uint(s + 20, 2), c = kd_parse_uint(s + 23, 2), k = 0;
  while (k < 12 && strncmp(mon + 3 * k, s + 8, 3)) k++;
  if (k == 12 || y < 0 || d < 0 || !kd_date_ok(y, k + 1, d) || h < 0 || h > 23 || m < 0 || m > 59 || c < 0 || c > 60) return 0;
  return kd_days_from_civil(y, k + 1, d) * 86400LL + h * 3600 + m * 60 + c;
}
static int64_t http_time(const char *host, const char *port, int64_t deadline) {
  char err[96], req[256];
  int64_t t = 0;
  conn *c = calloc(1, sizeof *c);
  head *h = malloc(sizeof *h);
  if (c && h && (c->fd = dial(host, port, SOCK_STREAM, deadline, err)) >= 0) {
    c->deadline = deadline;
    int n = snprintf(req, sizeof req, "HEAD / HTTP/1.1\r\nHost: %.200s\r\nConnection: close\r\n\r\n", host);
    if (!write_all(c, req, (size_t)n) && !read_head(c, h, err)) t = parse_http_date(h->date);
    close(c->fd);
  }
  free(c);
  free(h);
  return plausible(t) ? t : 0;
}
static int set_clock(int64_t t) {
#ifdef KD_TEST                                         /* i test non toccano mai l'orologio della macchina */
  printf("ORA %lld\n", (long long)t);
  return 0;
#else
  struct timeval tv = {0};
  tv.tv_sec = (time_t)t;
  return settimeofday(&tv, NULL);
#endif
}
/* 0 = orologio impostato (il chiamante fa hwclock -w -u); -1 = nessuna fonte; -2 = permesso negato. Al massimo circa 35 s (con DNS muto). */
int kd_time_sync(void) {
  const char *ntp[2] = {"pool.ntp.org", "time.google.com"}, *ntp_port = "123", *web = "api.open-meteo.com", *web_port = "80";
#ifdef KD_TEST
  if (getenv("KD_NTP_PORT")) { ntp[0] = ntp[1] = "127.0.0.1"; ntp_port = getenv("KD_NTP_PORT"); }
  if (getenv("KD_WEB_PORT")) { web = "127.0.0.1"; web_port = getenv("KD_WEB_PORT"); }
#endif
  int64_t t = 0;
  for (int i = 0; i < 4 && !t; i++) t = sntp(ntp[i & 1], ntp_port, now_ms() + 2500);
  if (!t) t = http_time(web, web_port, now_ms() + 8000);
  if (!t) return -1;
  return set_clock(t) ? -2 : 0;
}
