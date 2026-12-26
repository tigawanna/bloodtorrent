// Linux backend for Google Cast (CastV2): OpenSSL TLS transport and one-shot mDNS discovery.
// Counterpart of the Network.framework / dns_sd code in cast_tls.c; empty on other systems.
//
// libssl is loaded at runtime, so building needs no OpenSSL headers and a system without
// libssl only loses casting.

#ifdef __linux__

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "cast_disc.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// --- TLS transport ---

#define MAX_CAST_CONNS 16
#define MAX_CAST_FRAME 16777216ULL

// Stable libssl ABI values (identical in 1.1 and 3.x).
#define OSSL_ERROR_WANT_READ 2
#define OSSL_ERROR_WANT_WRITE 3
#define OSSL_VERIFY_NONE 0

static struct {
    const void *(*TLS_client_method)(void);
    void *(*SSL_CTX_new)(const void *);
    void (*SSL_CTX_set_verify)(void *, int, void *);
    void *(*SSL_new)(void *);
    void (*SSL_free)(void *);
    int (*SSL_set_fd)(void *, int);
    int (*SSL_connect)(void *);
    int (*SSL_read)(void *, void *, int);
    int (*SSL_write)(void *, const void *, int);
    int (*SSL_get_error)(const void *, int);
    void (*ERR_clear_error)(void);
    void *ctx;
} ossl;

static pthread_once_t g_ossl_once = PTHREAD_ONCE_INIT;

static void ossl_load(void) {
    void *lib = dlopen("libssl.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libssl.so.1.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
#define LOAD(sym) if (!(*(void **)&ossl.sym = dlsym(lib, #sym))) return
    LOAD(TLS_client_method);
    LOAD(SSL_CTX_new);
    LOAD(SSL_CTX_set_verify);
    LOAD(SSL_new);
    LOAD(SSL_free);
    LOAD(SSL_set_fd);
    LOAD(SSL_connect);
    LOAD(SSL_read);
    LOAD(SSL_write);
    LOAD(SSL_get_error);
    LOAD(ERR_clear_error);
#undef LOAD
    void *ctx = ossl.SSL_CTX_new(ossl.TLS_client_method());
    if (!ctx) return;
    // Chromecast devices present self-signed certificates on LAN port 8009.
    ossl.SSL_CTX_set_verify(ctx, OSSL_VERIFY_NONE, NULL);
    ossl.ctx = ctx;
}

typedef struct {
    int fd;
    void *ssl;
    int refs;             // guarded by g_cast_lock
    pthread_mutex_t mu;   // guards ssl and the receive buffer; never held while polling
    uint8_t *rbuf;        // bytes received but not yet handed out, kept across timeouts
    size_t rlen;
    size_t rcap;
} CastConn;

static pthread_mutex_t g_cast_lock = PTHREAD_MUTEX_INITIALIZER;
static CastConn *g_cast_conns[MAX_CAST_CONNS];

static void conn_free(CastConn *c) {
    if (c->ssl) ossl.SSL_free(c->ssl);
    if (c->fd >= 0) close(c->fd);
    pthread_mutex_destroy(&c->mu);
    free(c->rbuf);
    free(c);
}

static CastConn *conn_get(int32_t handle) {
    if (handle <= 0 || handle > MAX_CAST_CONNS) return NULL;
    pthread_mutex_lock(&g_cast_lock);
    CastConn *c = g_cast_conns[handle - 1];
    if (c) c->refs++;
    pthread_mutex_unlock(&g_cast_lock);
    return c;
}

static void conn_put(CastConn *c) {
    pthread_mutex_lock(&g_cast_lock);
    int left = --c->refs;
    pthread_mutex_unlock(&g_cast_lock);
    if (left == 0) conn_free(c);
}

// Wait for `events` until `deadline`. Returns 1 when ready, 0 on timeout or error.
static int wait_fd(int fd, short events, int64_t deadline) {
    for (;;) {
        int64_t rem = deadline - now_ms();
        if (rem <= 0) return 0;
        struct pollfd p = { .fd = fd, .events = events };
        int rc = poll(&p, 1, (int)rem);
        if (rc > 0) return (p.revents & POLLNVAL) ? 0 : 1;
        if (rc < 0 && errno != EINTR) return 0;
    }
}

// Run one SSL call under the connection lock. libssl writes with write(2), so SIGPIPE from a
// peer that hung up is held back and discarded here instead of reaching the process.
enum { OP_CONNECT, OP_READ, OP_WRITE };

static int ssl_step(CastConn *c, int op, void *buf, int len, short *want) {
    sigset_t pipe_set, old_set, pending;
    sigemptyset(&pipe_set);
    sigaddset(&pipe_set, SIGPIPE);
    sigpending(&pending);
    int had_pipe = sigismember(&pending, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_set, &old_set);

    pthread_mutex_lock(&c->mu);
    ossl.ERR_clear_error();
    int n;
    if (op == OP_CONNECT) n = ossl.SSL_connect(c->ssl);
    else if (op == OP_READ) n = ossl.SSL_read(c->ssl, buf, len);
    else n = ossl.SSL_write(c->ssl, buf, len);
    int err = n > 0 ? 0 : ossl.SSL_get_error(c->ssl, n);
    pthread_mutex_unlock(&c->mu);

    if (!had_pipe) {
        struct timespec zero = { 0, 0 };
        while (sigtimedwait(&pipe_set, NULL, &zero) < 0 && errno == EINTR) {}
    }
    pthread_sigmask(SIG_SETMASK, &old_set, NULL);

    *want = err == OSSL_ERROR_WANT_READ ? POLLIN : err == OSSL_ERROR_WANT_WRITE ? POLLOUT : 0;
    return n;
}

static int tcp_connect(const char *host, uint16_t port, int64_t deadline) {
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);
    struct addrinfo hints = { .ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM };
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port_str, &hints, &res) != 0) return -1;
    int fd = -1;
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, a->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) break;
        if (errno == EINPROGRESS && wait_fd(fd, POLLOUT, deadline)) {
            int soerr = 0;
            socklen_t sl = sizeof(soerr);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) == 0 && soerr == 0) break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd >= 0) {
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    }
    return fd;
}

int32_t cast_tls_connect(const uint8_t *host_bytes, uint64_t host_len, uint16_t port, int32_t timeout_ms) {
    if (!host_bytes || host_len == 0 || host_len >= 255 || port == 0) return -1;
    char host[256];
    memcpy(host, host_bytes, (size_t)host_len);
    host[host_len] = '\0';
    if (timeout_ms <= 0) timeout_ms = 5000;
    int64_t deadline = now_ms() + timeout_ms;

    pthread_once(&g_ossl_once, ossl_load);
    if (!ossl.ctx) return -1;

    CastConn *c = calloc(1, sizeof(*c));
    if (!c) return -1;
    pthread_mutex_init(&c->mu, NULL);
    c->refs = 1;
    c->fd = tcp_connect(host, port, deadline);
    if (c->fd < 0) goto fail;
    c->ssl = ossl.SSL_new(ossl.ctx);
    if (!c->ssl || ossl.SSL_set_fd(c->ssl, c->fd) != 1) goto fail;

    for (;;) {
        short want;
        if (ssl_step(c, OP_CONNECT, NULL, 0, &want) == 1) break;
        if (!want || !wait_fd(c->fd, want, deadline)) goto fail;
    }

    pthread_mutex_lock(&g_cast_lock);
    int32_t handle = -1;
    for (int32_t i = 0; i < MAX_CAST_CONNS; i++) {
        if (!g_cast_conns[i]) {
            g_cast_conns[i] = c;
            handle = i + 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_cast_lock);
    if (handle > 0) return handle;

fail:
    conn_free(c);
    return -1;
}

int32_t cast_tls_send(int32_t handle, const uint8_t *buf, uint64_t len, int32_t timeout_ms) {
    if (!buf || len == 0) return 0;
    if (len > MAX_CAST_FRAME) return -1;
    CastConn *c = conn_get(handle);
    if (!c) return -1;
    if (timeout_ms <= 0) timeout_ms = 5000;
    int64_t deadline = now_ms() + timeout_ms;

    // Without SSL_MODE_ENABLE_PARTIAL_WRITE a positive result means all of `buf` was written.
    int32_t rc = -1;
    for (;;) {
        short want;
        if (ssl_step(c, OP_WRITE, (void *)buf, (int)len, &want) > 0) {
            rc = 0;
            break;
        }
        if (!want || !wait_fd(c->fd, want, deadline)) break;
    }
    conn_put(c);
    return rc;
}

// Hand out exactly `len` bytes, or -1 on timeout. Bytes of an incomplete message stay buffered,
// so a timeout never loses the position in the stream.
int32_t cast_tls_recv_exact(int32_t handle, uint8_t *buf, uint64_t len, int32_t timeout_ms) {
    if (!buf || len == 0 || len > MAX_CAST_FRAME) return -1;
    CastConn *c = conn_get(handle);
    if (!c) return -1;
    if (timeout_ms <= 0) timeout_ms = 5000;
    int64_t deadline = now_ms() + timeout_ms;

    int32_t rc = -1;
    for (;;) {
        pthread_mutex_lock(&c->mu);
        if (c->rlen >= len) {
            memcpy(buf, c->rbuf, (size_t)len);
            c->rlen -= (size_t)len;
            memmove(c->rbuf, c->rbuf + len, c->rlen);
            pthread_mutex_unlock(&c->mu);
            rc = (int32_t)len;
            break;
        }
        pthread_mutex_unlock(&c->mu);

        uint8_t tmp[16384];
        short want;
        int n = ssl_step(c, OP_READ, tmp, sizeof(tmp), &want);
        if (n > 0) {
            pthread_mutex_lock(&c->mu);
            size_t need = c->rlen + (size_t)n;
            if (need > c->rcap) {
                uint8_t *grown = realloc(c->rbuf, need * 2);
                if (!grown) {
                    pthread_mutex_unlock(&c->mu);
                    break;
                }
                c->rbuf = grown;
                c->rcap = need * 2;
            }
            memcpy(c->rbuf + c->rlen, tmp, (size_t)n);
            c->rlen = need;
            pthread_mutex_unlock(&c->mu);
            continue;
        }
        if (!want || !wait_fd(c->fd, want, deadline)) break;
    }
    conn_put(c);
    return rc;
}

void cast_tls_close(int32_t handle) {
    if (handle <= 0 || handle > MAX_CAST_CONNS) return;
    pthread_mutex_lock(&g_cast_lock);
    CastConn *c = g_cast_conns[handle - 1];
    g_cast_conns[handle - 1] = NULL;
    pthread_mutex_unlock(&g_cast_lock);
    if (!c) return;
    shutdown(c->fd, SHUT_RDWR); // wakes any thread still polling this connection
    conn_put(c);
}

// --- mDNS discovery (RFC 6762 one-shot browse of _googlecast._tcp.local) ---

#define MDNS_PORT 5353
#define MAX_IFACES 16
#define NAME_CAP 256
#define RR_A 1
#define RR_PTR 12
#define RR_TXT 16
#define RR_SRV 33

static const char CAST_SERVICE[] = "_googlecast._tcp.local";

typedef struct {
    struct in_addr addr;
    int index;
} Iface;

// Decode a possibly compressed DNS name at `pos`. Returns the offset after it, or 0 if malformed.
// `first_len`, when given, receives the length of the first label.
static size_t dns_name(const uint8_t *pkt, size_t len, size_t pos, char *out, size_t *first_len) {
    size_t end = 0, n = 0;
    int jumps = 0, labels = 0;
    while (pos < len) {
        uint8_t l = pkt[pos];
        if (l == 0) {
            out[n] = '\0';
            return end ? end : pos + 1;
        }
        if ((l & 0xC0) == 0xC0) {
            if (pos + 1 >= len || ++jumps > 32) return 0;
            if (!end) end = pos + 2;
            pos = ((size_t)(l & 0x3F) << 8) | pkt[pos + 1];
            continue;
        }
        if ((l & 0xC0) || pos + 1 + l > len || n + l + 2 > NAME_CAP) return 0;
        if (n) out[n++] = '.';
        memcpy(out + n, pkt + pos + 1, l);
        n += l;
        if (labels++ == 0 && first_len) *first_len = n;
        pos += 1 + (size_t)l;
    }
    return 0;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

static void txt_get(const uint8_t *txt, size_t len, const char *key, char *dst, size_t cap) {
    size_t klen = strlen(key);
    dst[0] = '\0';
    for (size_t i = 0; i < len;) {
        size_t l = txt[i++];
        if (i + l > len) return;
        if (l > klen && txt[i + klen] == '=' && strncasecmp((const char *)txt + i, key, klen) == 0) {
            size_t n = l - klen - 1;
            if (n >= cap) n = cap - 1;
            memcpy(dst, txt + i + klen + 1, n);
            dst[n] = '\0';
            return;
        }
        i += l;
    }
}

typedef struct {
    CastDiscCtx *out;
    char full[MAX_CAST_DEVS][NAME_CAP]; // full service instance name of out->devs[i]
    int got_srv[MAX_CAST_DEVS];
    int got_txt[MAX_CAST_DEVS];
} Browse;

static void on_record(Browse *b, int pass, const char *owner, uint16_t type,
                      const uint8_t *pkt, size_t len, size_t rd, size_t rdlen) {
    CastDiscCtx *ctx = b->out;
    if (pass == 0 && type == RR_PTR && strcasecmp(owner, CAST_SERVICE) == 0) {
        char target[NAME_CAP];
        size_t first = 0;
        if (!dns_name(pkt, len, rd, target, &first) || first == 0) return;
        for (int i = 0; i < ctx->count; i++) {
            if (strcasecmp(b->full[i], target) == 0) return;
        }
        if (ctx->count >= MAX_CAST_DEVS) return;
        int i = ctx->count++;
        memcpy(b->full[i], target, sizeof(target));
        snprintf(ctx->devs[i].instance, sizeof(ctx->devs[i].instance), "%.*s", (int)first, target);
        snprintf(ctx->devs[i].domain, sizeof(ctx->devs[i].domain), "local.");
        return;
    }
    for (int i = 0; i < ctx->count; i++) {
        CastDiscDev *d = &ctx->devs[i];
        if (pass == 1 && type == RR_SRV && rdlen > 6 && strcasecmp(owner, b->full[i]) == 0) {
            char host[NAME_CAP];
            if (!dns_name(pkt, len, rd + 6, host, NULL) || strlen(host) >= sizeof(d->host)) continue;
            memcpy(d->host, host, strlen(host) + 1);
            d->port = rd16(pkt + rd + 4);
            b->got_srv[i] = 1;
        } else if (pass == 1 && type == RR_TXT && strcasecmp(owner, b->full[i]) == 0) {
            char st[16];
            txt_get(pkt + rd, rdlen, "id", d->id, sizeof(d->id));
            txt_get(pkt + rd, rdlen, "fn", d->name, sizeof(d->name));
            txt_get(pkt + rd, rdlen, "md", d->model, sizeof(d->model));
            txt_get(pkt + rd, rdlen, "rs", d->status, sizeof(d->status));
            txt_get(pkt + rd, rdlen, "st", st, sizeof(st));
            d->busy = st[0] == '1';
            b->got_txt[i] = 1;
        } else if (pass == 2 && type == RR_A && rdlen == 4 && d->host[0] && strcasecmp(owner, d->host) == 0) {
            if (inet_ntop(AF_INET, pkt + rd, d->ip, sizeof(d->ip))) d->got_ip = 1;
        }
    }
}

static void on_packet(Browse *b, const uint8_t *pkt, size_t len) {
    if (len < 12 || !(pkt[2] & 0x80)) return; // responses only
    char name[NAME_CAP];
    size_t start = 12;
    for (int q = rd16(pkt + 4); q > 0; q--) {
        start = dns_name(pkt, len, start, name, NULL);
        if (!start || start + 4 > len) return;
        start += 4;
    }
    int records = rd16(pkt + 6) + rd16(pkt + 8) + rd16(pkt + 10);
    // Records come in any order, so take PTR first, then SRV/TXT, then addresses.
    for (int pass = 0; pass < 3; pass++) {
        size_t pos = start;
        for (int r = 0; r < records; r++) {
            pos = dns_name(pkt, len, pos, name, NULL);
            if (!pos || pos + 10 > len) break;
            uint16_t type = rd16(pkt + pos);
            uint32_t ttl = ((uint32_t)rd16(pkt + pos + 4) << 16) | rd16(pkt + pos + 6);
            size_t rdlen = rd16(pkt + pos + 8);
            pos += 10;
            if (pos + rdlen > len) break;
            if (ttl > 0) on_record(b, pass, name, type, pkt, len, pos, rdlen); // ttl 0 = goodbye
            pos += rdlen;
        }
    }
}

// Append one question. The first label is `first_len` bytes and may itself contain dots.
static size_t put_question(uint8_t *q, size_t cap, size_t n, const char *name, size_t first_len, uint16_t type) {
    size_t len = strlen(name);
    if (n + len + 6 > cap) return n;
    size_t start = n;
    for (size_t i = 0; i < len;) {
        size_t l = (i == 0 && first_len) ? first_len : strcspn(name + i, ".");
        if (l == 0 || l > 63) return start;
        q[n++] = (uint8_t)l;
        memcpy(q + n, name + i, l);
        n += l;
        i += l + 1;
    }
    q[n++] = 0;
    q[n++] = 0;
    q[n++] = (uint8_t)type;
    q[n++] = 0;
    q[n++] = 1; // class IN, multicast response
    return n;
}

static void send_queries(int fd, const Iface *ifs, int nifs, const Browse *b) {
    uint8_t q[1400] = { 0 };
    size_t n = 12;
    int count = 0;
#define ASK(name, first, type) do { \
        size_t m = put_question(q, sizeof(q), n, name, first, type); \
        if (m != n) { n = m; count++; } \
    } while (0)
    ASK(CAST_SERVICE, 0, RR_PTR);
    for (int i = 0; i < b->out->count; i++) {
        const CastDiscDev *d = &b->out->devs[i];
        size_t first = strlen(d->instance);
        if (!b->got_srv[i]) ASK(b->full[i], first, RR_SRV);
        if (!b->got_txt[i]) ASK(b->full[i], first, RR_TXT);
        if (b->got_srv[i] && !d->got_ip) ASK(d->host, 0, RR_A);
    }
#undef ASK
    q[5] = (uint8_t)count;

    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(MDNS_PORT) };
    to.sin_addr.s_addr = inet_addr("224.0.0.251");
    for (int i = 0; i < nifs; i++) {
        struct ip_mreqn m = { .imr_address = ifs[i].addr, .imr_ifindex = ifs[i].index };
        if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &m, sizeof(m)) != 0) continue;
        (void)!sendto(fd, q, n, MSG_NOSIGNAL, (struct sockaddr *)&to, sizeof(to));
    }
}

void cast_browse_devices(CastDiscCtx *ctx, int32_t timeout_ms) {
    if (timeout_ms < 400) timeout_ms = 400;
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;

    // Share port 5353 with avahi-daemon or systemd-resolved. If that is refused, any other
    // port still works: responders then answer by unicast (RFC 6762 section 6.7).
    int one = 1, ttl = 255;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    struct sockaddr_in me = { .sin_family = AF_INET, .sin_port = htons(MDNS_PORT) };
    (void)!bind(fd, (struct sockaddr *)&me, sizeof(me));

    Iface ifs[MAX_IFACES];
    int nifs = 0;
    struct ifaddrs *list = NULL;
    if (getifaddrs(&list) == 0) {
        const unsigned need = IFF_UP | IFF_RUNNING | IFF_MULTICAST;
        for (struct ifaddrs *a = list; a && nifs < MAX_IFACES; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
            if ((a->ifa_flags & need) != need || (a->ifa_flags & IFF_LOOPBACK)) continue;
            ifs[nifs].addr = ((struct sockaddr_in *)a->ifa_addr)->sin_addr;
            ifs[nifs].index = (int)if_nametoindex(a->ifa_name);
            struct ip_mreqn m = { .imr_address = ifs[nifs].addr, .imr_ifindex = ifs[nifs].index };
            m.imr_multiaddr.s_addr = inet_addr("224.0.0.251");
            setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof(m));
            nifs++;
        }
        freeifaddrs(list);
    }

    Browse *b = calloc(1, sizeof(*b));
    if (b && nifs > 0) {
        b->out = ctx;
        int64_t deadline = now_ms() + timeout_ms;
        int64_t next_query = 0;
        for (;;) {
            int64_t now = now_ms();
            if (now >= deadline) break;
            if (now >= next_query) {
                send_queries(fd, ifs, nifs, b);
                next_query = now + 200;
            }
            int64_t until = next_query < deadline ? next_query : deadline;
            if (!wait_fd(fd, POLLIN, until)) continue;
            uint8_t pkt[9000];
            ssize_t got = recv(fd, pkt, sizeof(pkt), 0);
            if (got > 0) on_packet(b, pkt, (size_t)got);
        }
        for (int i = 0; i < ctx->count; i++) {
            CastDiscDev *d = &ctx->devs[i];
            if (!d->name[0]) snprintf(d->name, sizeof(d->name), "%.*s", (int)sizeof(d->name) - 1, d->instance);
            if (!d->id[0]) snprintf(d->id, sizeof(d->id), "%.*s", (int)sizeof(d->id) - 1, d->instance);
            d->resolved = b->got_srv[i];
        }
    }
    free(b);
    close(fd);
}

#endif // __linux__
