/*
 * FreeDV Reporter client for the RADE plugin (see reporter.h).
 *
 * Cross-platform: Linux (POSIX) and Windows (Win32 / Winsock2).
 *
 * One thread holds the connection: TCP, TLS, the websocket upgrade, then the
 * Engine.IO / Socket.IO packets:
 *   server  0{json}                 open: ping times
 *   client  40{auth}                connect to the namespace, with the station
 *   server  40{...} then 42["connection_successful",{}]
 *   client  42["freq_change",{"freq":N}]     tx_report, message_update likewise
 *   server  2 -> client 3           ping, pong
 *   server  42["qsy_request",{...}] shown in the log
 * Nothing is sent before connection_successful.  When the connection fails or
 * drops, the thread waits (2 s, doubling to 60 s) and tries again.
 *
 * Defines: REPORTER_TEST_PLAIN (plain TCP to 127.0.0.1:8765, for the tests)
 *          REPORTER_NO_TLS    (no OpenSSL: reporter_start() says so and fails)
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Bcrypt.lib")
#pragma comment(lib, "Crypt32.lib")
#endif
#endif

#include "reporter.h"

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/types.h>
#endif

#if !defined(REPORTER_TEST_PLAIN) && !defined(REPORTER_NO_TLS)
#define REPORTER_USE_TLS 1
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#endif

#ifdef REPORTER_TEST_PLAIN
#define HOST        "127.0.0.1"
#define PORT        "8765"
#else
#define HOST        "qso.freedv.org"
#define PORT        "443"
#endif

#define PATH_WS     "/socket.io/?EIO=4&transport=websocket"
#define MODE_NAME   "RADEV1"              /* FreeDV's name for RADE V1 */
#ifdef _WIN32
#define OS_NAME     "windows"
#else
#define OS_NAME     "linux"
#endif
#define VERSION_TXT "QtRadio RADE plugin 0.1"

#define RX_MAX       16384                /* bytes read from the socket, not yet parsed */
#define PAYLOAD_MAX  8192                 /* one websocket frame */
#define MSG_MAX      16384                /* a message from fragments */
#define OUT_MAX      1024                 /* one packet we send (auth is the biggest) */
#define WAIT_OPEN_MS 10000                /* websocket upgrade and the open packet */
#define CONNECT_MS   5000

/* ----------------------------------------------------- platform abstraction */

#ifdef _WIN32
typedef SOCKET sock_t;
#define SOCK_INVALID INVALID_SOCKET
#define sock_close(s) closesocket(s)

typedef CRITICAL_SECTION mutex_t;
static bool mu_ready = false;
static void mu_init(mutex_t *m)
{
    if (!mu_ready)
    {
        InitializeCriticalSection(m);
        mu_ready = true;
    }
}
#define mu_lock(m)   do { mu_init(m); EnterCriticalSection(m); } while (0)
#define mu_unlock(m) LeaveCriticalSection(m)

typedef HANDLE thread_t;
#define UNUSED_ATTR
#else
typedef int sock_t;
#define SOCK_INVALID (-1)
#define sock_close(s) close(s)

typedef pthread_mutex_t mutex_t;
#define mu_init(m)   ((void)0)
#define mu_lock(m)   pthread_mutex_lock(m)
#define mu_unlock(m) pthread_mutex_unlock(m)

typedef pthread_t thread_t;
#define UNUSED_ATTR __attribute__((unused))
#endif

/* ------------------------------------------------------------ shared state */

#ifdef _WIN32
static mutex_t mu;
#else
static mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
#endif
static thread_t        thread;
static bool            thread_on = false;      /* control thread only */
static volatile bool   stop_req = false;
static char            cur_call[16] UNUSED_ATTR, cur_grid[16] UNUSED_ATTR;   /* control thread only */
static reporter_log_fn log_fn = NULL;

/* the state the thread sends; guarded by mu */
static long long freq_hz = 0;
static bool      tx_on = false;
static char      status_msg[128] = "";
static bool      freq_dirty = false, tx_dirty = false, msg_dirty = false;

/* stations heard, waiting to be sent as rx_report; guarded by mu */
#define RX_Q_MAX    8
#define RX_Q_AGE_MS 60000
typedef struct
{
    char      call[16];
    int       snr;
    long long at;                         /* now_ms() when heard */
} rx_report_t;
static rx_report_t rx_q[RX_Q_MAX];
static int         rx_q_n = 0;

/* RADE synced: the periodic rx_report carries this callsign and SNR; guarded by mu */
static bool       rx_on = false;
static char       rx_call[16] = "";
static int        rx_snr = 0;

/* ------------------------------------------------------------- small utils */

static long long now_ms(void)
{
#ifdef _WIN32
    return (long long)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
#endif
} // end now_ms

/* one line for the log: no control characters, cut to fit */
static void say(const char *text)
{
    char line[160];
    size_t i = 0;

    if (log_fn == NULL)
        return;
    for (; text[0] != '\0' && i < sizeof(line) - 1; text++)
        line[i++] = ((unsigned char)*text < 0x20) ? ' ' : *text;
    line[i] = '\0';
    log_fn(line);
} // end say

static void sayf(const char *fmt, ...)
{
    char text[160];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    say(text);
} // end sayf

static void sleep_stop(int ms) UNUSED_ATTR;
static void sleep_stop(int ms)
{
    long long end = now_ms() + ms;

    while (!stop_req && now_ms() < end)
    {
#ifdef _WIN32
        Sleep(50);
#else
        poll(NULL, 0, 50);
#endif
    }
} // end sleep_stop

static bool rand_bytes(unsigned char *buf, size_t n)
{
#ifdef _WIN32
    return BCryptGenRandom(NULL, buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    bool ok;

    if (f == NULL)
        return false;
    ok = fread(buf, 1, n, f) == n;
    fclose(f);
    return ok;
#endif
} // end rand_bytes

static void base64_encode(const unsigned char *in, size_t n, char *out)
{
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;

    for (size_t i = 0; i < n; i += 3)
    {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < n) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < n) v |= (uint32_t)in[i + 2];
        out[o++] = table[(v >> 18) & 63];
        out[o++] = table[(v >> 12) & 63];
        out[o++] = (i + 1 < n) ? table[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < n) ? table[v & 63] : '=';
    }
    out[o] = '\0';
} // end base64_encode

/* JSON string body (no quotes) for src: returns false when dst is too small */
static bool json_escape(const char *src, char *dst, size_t cap)
{
    size_t o = 0;

    for (; *src != '\0'; src++)
    {
        unsigned char c = (unsigned char)*src;
        char piece[8];
        size_t len;

        if (c == '"' || c == '\\')
            len = (size_t)snprintf(piece, sizeof(piece), "\\%c", c);
        else if (c < 0x20)
            len = (size_t)snprintf(piece, sizeof(piece), "\\u%04x", c);
        else
        {
            piece[0] = (char)c;
            piece[1] = '\0';
            len = 1;
        }
        if (o + len + 1 > cap)
            return false;
        memcpy(dst + o, piece, len);
        o += len;
    }
    dst[o] = '\0';
    return true;
} // end json_escape

/* the string value of "key" in a JSON text, raw (escapes kept), into out */
static void json_string(const char *json, const char *key, char *out, size_t cap)
{
    char pat[64];
    const char *p;
    size_t o = 0;

    out[0] = '\0';
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    p = strstr(json, pat);
    if (p == NULL)
        return;
    p += strlen(pat);
    while (*p != '\0' && *p != '"' && o + 1 < cap)
    {
        if (*p == '\\' && p[1] != '\0')
            p++;
        out[o++] = *p++;
    }
    out[o] = '\0';
} // end json_string

static long long json_number(const char *json, const char *key, long long def)
{
    char pat[64];
    const char *p;

    snprintf(pat, sizeof(pat), "\"%s\":", key);
    p = strstr(json, pat);
    return (p == NULL) ? def : atoll(p + strlen(pat));
} // end json_number

/* --------------------------------------------------------------- transport */

typedef struct
{
    sock_t fd;
#ifdef REPORTER_USE_TLS
    SSL *ssl;
#endif
    char rx[RX_MAX + 1];                  /* one spare byte for the NUL in ws_upgrade() */
    size_t rxlen;
} link_t;

/* blocking connect with a timeout; SOCK_INVALID when no address answers */
static sock_t tcp_open(const char *host, const char *port)
{
    struct addrinfo hints, *res, *ai;
    sock_t fd = SOCK_INVALID;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hints, &res) != 0)
        return SOCK_INVALID;

    for (ai = res; ai != NULL && fd == SOCK_INVALID; ai = ai->ai_next)
    {
        sock_t s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        int rc;
        bool in_progress = false;

        if (s == SOCK_INVALID)
            continue;

#ifdef _WIN32
        u_long mode = 1;
        ioctlsocket(s, FIONBIO, &mode);
        rc = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
        if (rc == SOCKET_ERROR)
        {
            int werr = WSAGetLastError();
            in_progress = (werr == WSAEWOULDBLOCK || werr == WSAEINPROGRESS);
        }
#else
        int flags = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
        rc = connect(s, ai->ai_addr, ai->ai_addrlen);
        if (rc < 0)
            in_progress = (errno == EINPROGRESS);
#endif

        if (rc == 0 || in_progress)
        {
#ifdef _WIN32
            WSAPOLLFD pfd = { .fd = s, .events = POLLOUT };
            int err = 0;
            int len = sizeof(err);

            if (rc != 0 && (WSAPoll(&pfd, 1, CONNECT_MS) != 1 ||
                getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &len) != 0 || err != 0))
            {
                sock_close(s);
                continue;
            }
            mode = 0;
            ioctlsocket(s, FIONBIO, &mode);  /* back to blocking; reads are polled */
#else
            struct pollfd pfd = { .fd = s, .events = POLLOUT };
            int err = 0;
            socklen_t len = sizeof(err);

            if (rc != 0 && (poll(&pfd, 1, CONNECT_MS) != 1 ||
                getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0))
            {
                sock_close(s);
                continue;
            }
            fcntl(s, F_SETFL, flags);        /* back to blocking; reads are polled */
#endif
            fd = s;
        }
        else
        {
            sock_close(s);
        }
    }
    freeaddrinfo(res);
    return fd;
} // end tcp_open

#ifdef REPORTER_USE_TLS
static SSL_CTX *tls_ctx = NULL;

#ifdef _WIN32
static void win_load_root_certs(SSL_CTX *ctx)
{
    HCERTSTORE hStore = CertOpenSystemStoreA(0, "ROOT");
    PCCERT_CONTEXT pContext = NULL;
    X509_STORE *store = SSL_CTX_get_cert_store(ctx);

    if (!hStore || !store)
        return;

    while ((pContext = CertEnumCertificatesInStore(hStore, pContext)) != NULL)
    {
        const unsigned char *enc = pContext->pbCertEncoded;
        X509 *x509 = d2i_X509(NULL, &enc, pContext->cbCertEncoded);
        if (x509 != NULL)
        {
            X509_STORE_add_cert(store, x509);
            X509_free(x509);
        }
    }
    CertCloseStore(hStore, 0);
}
#endif

static bool tls_open(link_t *l, const char *host)
{
    if (tls_ctx == NULL)
    {
        tls_ctx = SSL_CTX_new(TLS_client_method());
        if (tls_ctx == NULL)
            return false;
        SSL_CTX_set_min_proto_version(tls_ctx, TLS1_2_VERSION);
#ifdef _WIN32
        win_load_root_certs(tls_ctx);
#else
        SSL_CTX_set_default_verify_paths(tls_ctx);
#endif
        SSL_CTX_set_verify(tls_ctx, SSL_VERIFY_PEER, NULL);
    }
    l->ssl = SSL_new(tls_ctx);
    if (l->ssl == NULL)
        return false;
    SSL_set_fd(l->ssl, (int)l->fd);
    SSL_set_tlsext_host_name(l->ssl, host);
    SSL_set1_host(l->ssl, host);
    return SSL_connect(l->ssl) == 1;
} // end tls_open
#endif

static void link_close(link_t *l)
{
#ifdef REPORTER_USE_TLS
    if (l->ssl != NULL)
    {
        SSL_shutdown(l->ssl);
        SSL_free(l->ssl);
        l->ssl = NULL;
    }
#endif
    if (l->fd != SOCK_INVALID)
        sock_close(l->fd);
    l->fd = SOCK_INVALID;
} // end link_close

/* all of buf, or false */
static bool link_write(link_t *l, const void *buf, size_t n)
{
    const char *p = buf;

    while (n > 0)
    {
        size_t sent = 0;
#ifdef REPORTER_USE_TLS
        if (l->ssl != NULL)
        {
            int k = SSL_write(l->ssl, p, (int)n);
            if (k <= 0)
                return false;
            sent = (size_t)k;
        }
        else
#endif
        {
#ifdef _WIN32
            int w = send(l->fd, p, (int)n, 0);
#else
            ssize_t w = send(l->fd, p, n, MSG_NOSIGNAL);
#endif
            if (w <= 0)
                return false;
            sent = (size_t)w;
        }
        p += sent;
        n -= sent;
    }
    return true;
} // end link_write

/* what arrived: >0 bytes, 0 nothing yet, -1 closed or failed (poll first) */
static int link_read(link_t *l, char *buf, size_t cap)
{
#ifdef REPORTER_USE_TLS
    if (l->ssl != NULL)
    {
        int k = SSL_read(l->ssl, buf, (int)cap);
        if (k > 0)
            return k;
        switch (SSL_get_error(l->ssl, k))
        {
        case SSL_ERROR_WANT_READ:
        case SSL_ERROR_WANT_WRITE:
            return 0;
        default:
            return -1;
        }
    }
#endif
    {
#ifdef _WIN32
        int r = recv(l->fd, buf, (int)cap, 0);
#else
        ssize_t r = recv(l->fd, buf, cap, 0);
#endif
        return (r > 0) ? (int)r : -1;
    }
} // end link_read

/* reads what is there, after a poll: false when the link is gone */
static bool link_fill(link_t *l, int timeout_ms)
{
    int k;

    if (l->rxlen >= sizeof(l->rx))
        return false;

#ifdef _WIN32
    WSAPOLLFD pfd = { .fd = l->fd, .events = POLLIN };
    k = WSAPoll(&pfd, 1, timeout_ms);
    if (k == SOCKET_ERROR)
        return false;
#else
    struct pollfd pfd = { .fd = l->fd, .events = POLLIN };
    k = poll(&pfd, 1, timeout_ms);
    if (k < 0 && errno != EINTR)
        return false;
#endif
    if (k <= 0)
        return true;

    k = link_read(l, l->rx + l->rxlen, sizeof(l->rx) - l->rxlen);
    if (k < 0)
        return false;
    l->rxlen += (size_t)k;
    return true;
} // end link_fill

/* the websocket upgrade; leftover bytes after the response stay in l->rx */
static bool ws_upgrade(link_t *l)
{
    unsigned char kb[16];
    char key[32], req[512];
    long long end = now_ms() + WAIT_OPEN_MS;
    char *hdr_end;

    if (!rand_bytes(kb, sizeof(kb)))
        return false;
    base64_encode(kb, sizeof(kb), key);
    snprintf(req, sizeof(req),
             "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
             "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n",
             PATH_WS, HOST, key);
    if (!link_write(l, req, strlen(req)))
        return false;

    for (;;)
    {
        l->rx[l->rxlen] = '\0';
        hdr_end = strstr(l->rx, "\r\n\r\n");
        if (hdr_end != NULL)
            break;
        if (now_ms() > end || stop_req)
            return false;
        if (!link_fill(l, 200))
            return false;
    }
    /* "HTTP/1.1 101 ..." */
    if (strncmp(l->rx, "HTTP/1.1 101", 12) != 0 && strncmp(l->rx, "HTTP/1.0 101", 12) != 0)
        return false;
    {
        size_t used = (size_t)(hdr_end - l->rx) + 4;
        memmove(l->rx, l->rx + used, l->rxlen - used);
        l->rxlen -= used;
    }
    return true;
} // end ws_upgrade

/* one websocket frame (text, binary, continuation, ping, pong, close) from
 * l->rx: 1 when one was taken, 0 when more bytes are needed, -1 when the
 * frame is not one this client accepts */
static int ws_next(link_t *l, bool *fin, int *op, char *out, size_t *outlen)
{
    unsigned char b0, b1;
    uint64_t len;
    size_t off = 2;

    if (l->rxlen < 2)
        return 0;
    b0 = (unsigned char)l->rx[0];
    b1 = (unsigned char)l->rx[1];
    if ((b1 & 0x80) != 0)                 /* a server never masks */
        return -1;
    *fin = (b0 & 0x80) != 0;
    *op = b0 & 0x0f;
    len = b1 & 0x7f;
    if (len == 126)
    {
        if (l->rxlen < 4) return 0;
        len = ((uint64_t)(unsigned char)l->rx[2] << 8) | (unsigned char)l->rx[3];
        off = 4;
    }
    else if (len == 127)
    {
        if (l->rxlen < 10) return 0;
        len = 0;
        for (int i = 2; i < 10; i++)
            len = (len << 8) | (unsigned char)l->rx[i];
        off = 10;
    }
    if (len > PAYLOAD_MAX)
        return -1;
    if (l->rxlen < off + len)
        return 0;
    memcpy(out, l->rx + off, (size_t)len);
    *outlen = (size_t)len;
    memmove(l->rx, l->rx + off + (size_t)len, l->rxlen - off - (size_t)len);
    l->rxlen -= off + (size_t)len;
    return 1;
} // end ws_next

/* a text, pong or ping frame from the client: masked, as RFC 6455 wants */
static bool ws_send(link_t *l, int op, const char *data, size_t n)
{
    unsigned char out[OUT_MAX + 16], mask[4];
    size_t h = 0;

    if (n > OUT_MAX)
        return false;
    out[h++] = (unsigned char)(0x80 | op);
    if (n < 126)
        out[h++] = (unsigned char)(0x80 | n);
    else
    {
        out[h++] = 0x80 | 126;
        out[h++] = (unsigned char)(n >> 8);
        out[h++] = (unsigned char)n;
    }
    if (!rand_bytes(mask, sizeof(mask)))
        return false;
    memcpy(out + h, mask, sizeof(mask));
    h += sizeof(mask);
    for (size_t i = 0; i < n; i++)
        out[h + i] = (unsigned char)data[i] ^ mask[i & 3];
    return link_write(l, out, h + n);
} // end ws_send

/* ------------------------------------------------------------ the session */

typedef struct
{
    link_t    link;
    bool      connected;                  /* connection_successful seen */
    long long ping_gap;                   /* pingInterval + pingTimeout from the open packet (ms) */
    long long ping_deadline;              /* the server must ping before this (ms) */
    long long last_freq;                  /* ms, for the one-a-second limit */
    long long last_rx;                    /* ms, for the rx_report once a second */
    char      msg[MSG_MAX];               /* a message from fragments */
    size_t    msglen;
    char      why[96];
} session_t;

/* a packet from the server (a websocket text message) */
static bool on_packet(session_t *s, const char *text, const char *call, const char *grid)
{
    char auth[OUT_MAX], esc_call[40], esc_grid[24];
    char field[48];

    switch (text[0])
    {
    case '0':                             /* open: the ping times, then connect */
    {
        long long interval = json_number(text, "pingInterval", 25000);
        long long timeout = json_number(text, "pingTimeout", 20000);
        s->ping_gap = interval + timeout;
        s->ping_deadline = now_ms() + s->ping_gap;
        json_escape(call, esc_call, sizeof(esc_call));
        json_escape(grid, esc_grid, sizeof(esc_grid));
        snprintf(auth, sizeof(auth),
                 "40{\"role\":\"report_wo\",\"callsign\":\"%s\",\"grid_square\":\"%s\","
                 "\"version\":\"%s\",\"rx_only\":false,\"os\":\"%s\",\"protocol_version\":2}",
                 esc_call, esc_grid, VERSION_TXT, OS_NAME);
        return ws_send(&s->link, 0x1, auth, strlen(auth));
    }
    case '2':                             /* ping: answer, and expect the next one */
        s->ping_deadline = now_ms() + s->ping_gap;
        return ws_send(&s->link, 0x1, "3", 1);
    case '3':
        return true;
    case '4':
        if (strncmp(text, "41", 2) == 0)
        {
            snprintf(s->why, sizeof(s->why), "disconnected by the server");
            return false;
        }
        if (strncmp(text, "44", 2) == 0)
        {
            json_string(text, "message", field, sizeof(field));
            snprintf(s->why, sizeof(s->why), "refused: %s", field[0] ? field : "no reason given");
            return false;
        }
        if (strncmp(text, "42[\"connection_successful\"", 26) == 0)
        {
            /* send the whole state now, the server has none of it yet */
            mu_lock(&mu);
            freq_dirty = freq_hz > 0;
            tx_dirty = true;
            msg_dirty = true;
            mu_unlock(&mu);
            s->connected = true;
            say("connected to FreeDV Reporter");
            return true;
        }
        if (strncmp(text, "42[\"qsy_request\"", 15) == 0)
        {
            char from[32], text2[96];
            json_string(text, "callsign", from, sizeof(from));
            json_string(text, "message", text2, sizeof(text2));
            sayf("QSY request from %s: %s", from, text2);
            return true;
        }
        return true;
    default:
        return true;
    }
} // end on_packet

/* what the server needs to hear now: the state, when it changed */
static bool send_changes(session_t *s)
{
    long long t = now_ms();
    bool f = false, txchg = false, mchg = false, txv = false;
    long long fq = 0;
    char msg[sizeof(status_msg)], esc[2 * sizeof(status_msg) + 8], out[OUT_MAX];
    rx_report_t heard[RX_Q_MAX];
    int nheard = 0;
    bool rx_send = false;
    char rx_c[16] = "";
    int rx_s = 0;

    if (!s->connected)
        return true;
    mu_lock(&mu);
    for (int i = 0; i < rx_q_n; i++)
        if (t - rx_q[i].at <= RX_Q_AGE_MS)
            heard[nheard++] = rx_q[i];
    rx_q_n = 0;
    if (rx_on && t - s->last_rx >= 1000)
    {
        rx_send = true;
        snprintf(rx_c, sizeof(rx_c), "%s", rx_call);
        rx_s = rx_snr;
    }
    if (freq_dirty && freq_hz > 0 && t - s->last_freq >= 1000)
    {
        f = true;
        fq = freq_hz;
        freq_dirty = false;
    }
    if (tx_dirty)
    {
        txchg = true;
        txv = tx_on;
        tx_dirty = false;
    }
    if (msg_dirty)
    {
        mchg = true;
        snprintf(msg, sizeof(msg), "%s", status_msg);
        msg_dirty = false;
    }
    mu_unlock(&mu);
    if (rx_send)
        s->last_rx = t;

    if (f)
    {
        s->last_freq = t;
        snprintf(out, sizeof(out), "42[\"freq_change\",{\"freq\":%lld}]", fq);
        if (!ws_send(&s->link, 0x1, out, strlen(out)))
            return false;
    }
    if (txchg)
    {
        snprintf(out, sizeof(out), "42[\"tx_report\",{\"mode\":\"%s\",\"transmitting\":%s}]",
                 MODE_NAME, txv ? "true" : "false");
        if (!ws_send(&s->link, 0x1, out, strlen(out)))
            return false;
    }
    if (mchg)
    {
        if (!json_escape(msg, esc, sizeof(esc)))
            esc[0] = '\0';
        snprintf(out, sizeof(out), "42[\"message_update\",{\"message\":\"%s\"}]", esc);
        if (!ws_send(&s->link, 0x1, out, strlen(out)))
            return false;
    }
    for (int i = 0; i < nheard; i++)
    {
        char ecall[40];

        if (!json_escape(heard[i].call, ecall, sizeof(ecall)))
            continue;
        snprintf(out, sizeof(out),
                 "42[\"rx_report\",{\"callsign\":\"%s\",\"mode\":\"%s\",\"snr\":%d}]",
                 ecall, MODE_NAME, heard[i].snr);
        if (!ws_send(&s->link, 0x1, out, strlen(out)))
            return false;
    }
    if (rx_send)
    {
        char ecall[40];

        if (json_escape(rx_c, ecall, sizeof(ecall)))
        {
            snprintf(out, sizeof(out),
                     "42[\"rx_report\",{\"callsign\":\"%s\",\"mode\":\"%s\",\"snr\":%d}]",
                     ecall, MODE_NAME, rx_s);
            if (!ws_send(&s->link, 0x1, out, strlen(out)))
                return false;
        }
    }
    return true;
} // end send_changes

/* One connection, from the TCP connect until it ends.  true when it got as
 * far as connection_successful. */
static bool session(const char *call, const char *grid) UNUSED_ATTR;
static bool session(const char *call, const char *grid)
{
    session_t *s = calloc(1, sizeof(*s));
    bool was_connected = false;
    char text[PAYLOAD_MAX];
    bool fin;
    int op;
    size_t n;

    if (s == NULL)
        return false;
    s->link.fd = SOCK_INVALID;
    s->ping_deadline = now_ms() + 60000;

    s->link.fd = tcp_open(HOST, PORT);
    if (s->link.fd == SOCK_INVALID)
        snprintf(s->why, sizeof(s->why), "no connection to %s", HOST);
#ifdef REPORTER_USE_TLS
    else if (!tls_open(&s->link, HOST))
        snprintf(s->why, sizeof(s->why), "TLS to %s failed", HOST);
#endif
    else if (!ws_upgrade(&s->link))
        snprintf(s->why, sizeof(s->why), "websocket upgrade failed");

    while (s->why[0] == '\0' && !stop_req)
    {
        int r;

        /* frames first: a packet can be waiting in the buffer already */
        while ((r = ws_next(&s->link, &fin, &op, text, &n)) == 1)
        {
            if (op == 0x8)                /* close */
            {
                snprintf(s->why, sizeof(s->why), "closed by the server");
                break;
            }
            if (op == 0x9)                /* ping: pong with the same data */
            {
                if (!ws_send(&s->link, 0xA, text, n))
                    snprintf(s->why, sizeof(s->why), "write failed");
                continue;
            }
            if (op == 0x1 || op == 0x0)
            {
                if (s->msglen + n > sizeof(s->msg))
                {
                    snprintf(s->why, sizeof(s->why), "message too big");
                    break;
                }
                memcpy(s->msg + s->msglen, text, n);
                s->msglen += n;
                if (fin)
                {
                    s->msg[s->msglen] = '\0';
                    if (!on_packet(s, s->msg, call, grid) && s->why[0] == '\0')
                        snprintf(s->why, sizeof(s->why), "packet refused");
                    s->msglen = 0;
                }
            }
            if (s->why[0] != '\0')
                break;
        }
        if (r < 0 && s->why[0] == '\0')
            snprintf(s->why, sizeof(s->why), "bad websocket frame");
        if (s->why[0] != '\0' || stop_req)
            break;

        if (now_ms() > s->ping_deadline)
        {
            snprintf(s->why, sizeof(s->why), "no ping from the server");
            break;
        }
        if (!send_changes(s))
        {
            snprintf(s->why, sizeof(s->why), "write failed");
            break;
        }
        if (!link_fill(&s->link, 200))
        {
            snprintf(s->why, sizeof(s->why), "connection lost");
            break;
        }
    }

    was_connected = s->connected;
    if (s->why[0] != '\0')
        sayf("offline: %s", s->why);
    link_close(&s->link);
    free(s);
    return was_connected;
} // end session

#ifndef REPORTER_NO_TLS
#ifdef _WIN32
static DWORD WINAPI run(LPVOID arg)
#else
static void *run(void *arg)
#endif
{
    int backoff = 2000;

    (void)arg;
    while (!stop_req)
    {
        if (session(cur_call, cur_grid))
            backoff = 2000;
        if (stop_req)
            break;
        sayf("retrying in %d s", backoff / 1000);
        sleep_stop(backoff);
        backoff = (backoff < 60000) ? backoff * 2 : 60000;
    }
#ifdef REPORTER_USE_TLS
    if (tls_ctx != NULL)
    {
        SSL_CTX_free(tls_ctx);
        tls_ctx = NULL;
    }
#endif
    return 0;
} // end run
#endif

/* ------------------------------------------------------------- public API */

bool reporter_start(const char *call, const char *grid, reporter_log_fn log)
{
#ifdef REPORTER_NO_TLS
    (void)call;
    (void)grid;
    if (log != NULL)
        log("reporter: not built (no OpenSSL)");
    return false;
#else
    if (thread_on && strcmp(call, cur_call) == 0 && strcmp(grid, cur_grid) == 0)
        return true;
    reporter_stop();

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        if (log != NULL)
            log("reporter: WSAStartup failed");
        return false;
    }
#endif

    snprintf(cur_call, sizeof(cur_call), "%s", call);
    snprintf(cur_grid, sizeof(cur_grid), "%s", grid);
    log_fn = log;
    stop_req = false;

#ifdef _WIN32
    thread = CreateThread(NULL, 0, run, NULL, 0, NULL);
    if (thread == NULL)
    {
        say("reporter: no thread");
        WSACleanup();
        return false;
    }
#else
    if (pthread_create(&thread, NULL, run, NULL) != 0)
    {
        say("reporter: no thread");
        return false;
    }
#endif
    thread_on = true;
    return true;
#endif
} // end reporter_start

void reporter_stop(void)
{
    if (!thread_on)
        return;
    stop_req = true;
#ifdef _WIN32
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    WSACleanup();
#else
    pthread_join(thread, NULL);
#endif
    thread_on = false;
} // end reporter_stop

bool reporter_running(void)
{
    return thread_on;
} // end reporter_running

void reporter_set_freq(long long hz)
{
    mu_lock(&mu);
    if (hz != freq_hz)
    {
        freq_hz = hz;
        freq_dirty = true;
    }
    mu_unlock(&mu);
} // end reporter_set_freq

void reporter_set_tx(bool on)
{
    mu_lock(&mu);
    tx_on = on;
    tx_dirty = true;
    mu_unlock(&mu);
} // end reporter_set_tx

void reporter_report_rx(const char *call, int snr)
{
    rx_report_t *e;

    if (call == NULL || call[0] == '\0')
        return;
    mu_lock(&mu);
    if (rx_q_n == RX_Q_MAX)               /* full: drop the oldest */
    {
        memmove(&rx_q[0], &rx_q[1], sizeof(rx_q[0]) * (RX_Q_MAX - 1));
        rx_q_n--;
    }
    e = &rx_q[rx_q_n++];
    snprintf(e->call, sizeof(e->call), "%s", call);
    e->snr = snr;
    e->at = now_ms();
    /* the callsign stays on the site after receiving stops, until the next
       receive cycle starts (reporter_rx_state) */
    snprintf(rx_call, sizeof(rx_call), "%s", call);
    rx_snr = snr;
    mu_unlock(&mu);
} // end reporter_report_rx

void reporter_rx_state(bool synced, const char *call, int snr)
{
    mu_lock(&mu);
    if (synced && !rx_on)                 /* a new receive cycle starts: forget the old callsign */
        rx_call[0] = '\0';
    rx_on = synced;                       /* periodic reports only while receiving */
    if (synced)
    {
        if (call != NULL && call[0] != '\0')
            snprintf(rx_call, sizeof(rx_call), "%s", call);
        rx_snr = snr;
    }
    mu_unlock(&mu);
} // end reporter_rx_state

void reporter_set_message(const char *text)
{
    mu_lock(&mu);
    snprintf(status_msg, sizeof(status_msg), "%s", text != NULL ? text : "");
    msg_dirty = true;
    mu_unlock(&mu);
} // end reporter_set_message
