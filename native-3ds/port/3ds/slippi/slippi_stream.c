/* TCP and TLS client connection (see slippi_stream.h).
 *
 * The sockets never block: on the 3DS a blocked soc:U call would hold up the
 * network thread's own socket calls, so waiting is sleeping between tries. */
#include "slippi_stream.h"
#include "slippi_plat.h"
#include <enet/enet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <netinet/in.h>
#include <sys/socket.h>
#endif
#ifndef SLIPPI_NO_TLS
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#endif

#define WAIT_US 5000
#define WRITE_TIMEOUT_MS 5000
#define WOULD_BLOCK (-100)

struct slippi_stream {
    ENetSocket socket;
    volatile int *cancel;
    int secure, dead;
#ifndef SLIPPI_NO_TLS
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt roots;
    mbedtls_ctr_drbg_context rng;
#endif
};

static int would_block(void)
{
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
}

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

/* Bytes, WOULD_BLOCK, or -1 for a closed or broken connection. */
static int raw_recv(slippi_stream *s, unsigned char *buf, size_t n)
{
    int rc = (int)recv(s->socket, (char *)buf, n > 8192 ? 8192 : n, 0);
    return rc > 0 ? rc : rc < 0 && would_block() ? WOULD_BLOCK : -1;
}

static int raw_send(slippi_stream *s, const unsigned char *buf, size_t n)
{
    int rc = (int)send(s->socket, (const char *)buf, n > 8192 ? 8192 : n, SEND_FLAGS);
    return rc >= 0 ? rc : would_block() ? WOULD_BLOCK : -1;
}

/* The 3DS reports a connection under way as the socket's error; elsewhere
 * that is 0 until it fails. */
static int still_connecting(int error)
{
#ifdef _WIN32
    return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEALREADY;
#else
    return error == EINPROGRESS || error == EALREADY || error == EAGAIN;
#endif
}

static int has_peer(ENetSocket socket)
{
    struct sockaddr_in sin;
#ifdef _WIN32
    int len = sizeof(sin);
#else
    socklen_t len = sizeof(sin);
#endif
    return getpeername(socket, (struct sockaddr *)&sin, &len) == 0;
}

/* Sleeps once: 0, or -1 when called off or past the deadline. */
static int wait_more(slippi_stream *s, uint64_t deadline)
{
    if (*s->cancel || sp_time_us() >= deadline) return -1;
    sp_sleep_us(WAIT_US);
    return 0;
}

#ifndef SLIPPI_NO_TLS
static int tls_recv(void *ctx, unsigned char *buf, size_t n)
{
    int rc = raw_recv((slippi_stream *)ctx, buf, n);
    return rc == WOULD_BLOCK ? MBEDTLS_ERR_SSL_WANT_READ : rc < 0 ? MBEDTLS_ERR_SSL_CONN_EOF : rc;
}

static int tls_send(void *ctx, const unsigned char *buf, size_t n)
{
    int rc = raw_send((slippi_stream *)ctx, buf, n);
    return rc == WOULD_BLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : rc < 0 ? MBEDTLS_ERR_SSL_CONN_EOF : rc;
}

static int entropy(void *ctx, unsigned char *out, size_t n)
{
    (void)ctx;
    return sp_secure_random(out, n) == 0 ? 0 : MBEDTLS_ERR_CTR_DRBG_ENTROPY_SOURCE_FAILED;
}

/* A 3DS clock is often wrong by years, so the dates of a certificate are not
 * held against it; its chain, its signatures and the server's name are. */
static int ignore_dates(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)ctx; (void)crt; (void)depth;
    *flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
    return 0;
}

static int start_tls(slippi_stream *s, const char *host, const char *extra_ca, int timeout_ms, char *err, size_t errlen)
{
    int rc = mbedtls_ctr_drbg_seed(&s->rng, entropy, NULL, (const unsigned char *)"slippi", 6);
    if (rc != 0) { snprintf(err, errlen, "no secure random numbers"); return -1; }
    rc = mbedtls_x509_crt_parse(&s->roots, (const unsigned char *)slippi_root_certificates, slippi_root_certificates_size);
    if (rc == 0 && extra_ca) rc = mbedtls_x509_crt_parse(&s->roots, (const unsigned char *)extra_ca, strlen(extra_ca) + 1);
    if (rc == 0) rc = mbedtls_ssl_config_defaults(&s->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc != 0) { snprintf(err, errlen, "TLS setup failed (-0x%04x)", (unsigned)-rc); return -1; }
    mbedtls_ssl_conf_min_version(&s->conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);  /* TLS 1.2 */
    mbedtls_ssl_conf_authmode(&s->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&s->conf, &s->roots, NULL);
    mbedtls_ssl_conf_verify(&s->conf, ignore_dates, NULL);
    mbedtls_ssl_conf_rng(&s->conf, mbedtls_ctr_drbg_random, &s->rng);
    rc = mbedtls_ssl_setup(&s->ssl, &s->conf);
    if (rc == 0) rc = mbedtls_ssl_set_hostname(&s->ssl, host);
    if (rc != 0) { snprintf(err, errlen, "TLS setup failed (-0x%04x)", (unsigned)-rc); return -1; }
    mbedtls_ssl_set_bio(&s->ssl, s, tls_send, tls_recv, NULL);
    uint64_t start = sp_time_us(), deadline = start + (uint64_t)timeout_ms * 1000;
    while (s->ssl.state != MBEDTLS_SSL_HANDSHAKE_OVER) {
        rc = mbedtls_ssl_handshake_step(&s->ssl);
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if (wait_more(s, deadline) != 0) { snprintf(err, errlen, "TLS handshake timed out"); return -1; }
        } else if (rc != 0) {
            uint32_t flags = mbedtls_ssl_get_verify_result(&s->ssl);
            if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) snprintf(err, errlen, "certificate not trusted (0x%x)", (unsigned)flags);
            else snprintf(err, errlen, "TLS handshake failed (-0x%04x)", (unsigned)-rc);
            return -1;
        } else if (*s->cancel) {
            return -1;
        }
    }
    sp_log("mm: %s, %s, handshake %u ms", mbedtls_ssl_get_version(&s->ssl), mbedtls_ssl_get_ciphersuite(&s->ssl),
           (unsigned)((sp_time_us() - start) / 1000));
    return 0;
}
#endif

slippi_stream *slippi_stream_open(const char *host, uint32_t ip, int port, int secure, const char *extra_ca, int connect_ms,
                                  int handshake_ms, volatile int *cancel, char *err, size_t errlen)
{
    snprintf(err, errlen, "out of memory");
    slippi_stream *s = (slippi_stream *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->cancel = cancel;
#ifndef SLIPPI_NO_TLS
    mbedtls_ssl_init(&s->ssl);
    mbedtls_ssl_config_init(&s->conf);
    mbedtls_x509_crt_init(&s->roots);
    mbedtls_ctr_drbg_init(&s->rng);
#endif
    ENetAddress addr;
    memset(&addr, 0, sizeof(addr));
    addr.host = ip;
    addr.port = (enet_uint16)port;
    s->socket = enet_socket_create(ENET_SOCKET_TYPE_STREAM);
    if (s->socket == ENET_SOCKET_NULL) { snprintf(err, errlen, "no socket"); free(s); return NULL; }
    uint64_t start = sp_time_us(), deadline = start + (uint64_t)connect_ms * 1000;
    int ok = enet_socket_set_option(s->socket, ENET_SOCKOPT_NONBLOCK, 1) == 0 && enet_socket_connect(s->socket, &addr) == 0;
    if (!ok) snprintf(err, errlen, "connection refused (%d)", errno);
    while (ok) {
        enet_uint32 ready = ENET_SOCKET_WAIT_SEND;
        int state = 0;
        if (enet_socket_wait(s->socket, &ready, 0) < 0) ready = 0;
        enet_socket_get_option(s->socket, ENET_SOCKOPT_ERROR, &state);
#ifndef _WIN32
        if (state == EISCONN) state = 0;
#endif
        if (state != 0 && !still_connecting(state)) {
            snprintf(err, errlen, "connection refused (%d)", state);
            ok = 0;
        } else if ((ready & ENET_SOCKET_WAIT_SEND) && (state == 0 || has_peer(s->socket))) {
            break;
        } else if (wait_more(s, deadline) != 0) {
            snprintf(err, errlen, "no answer (state %d, writable %d)", state, (int)(ready & ENET_SOCKET_WAIT_SEND) != 0);
            ok = 0;
        }
    }
    if (ok) sp_log("mm: connected in %u ms", (unsigned)((sp_time_us() - start) / 1000));
    if (ok && secure) {
#ifndef SLIPPI_NO_TLS
        s->secure = 1;
        ok = start_tls(s, host, extra_ca, handshake_ms, err, errlen) == 0;
#else
        (void)host; (void)extra_ca; (void)handshake_ms;
        snprintf(err, errlen, "built without TLS");
        ok = 0;
#endif
    }
    if (ok) return s;
    s->dead = 1;
    slippi_stream_close(s);
    return NULL;
}

int slippi_stream_read(void *stream, uint8_t *buf, size_t size, int timeout_ms)
{
    slippi_stream *s = (slippi_stream *)stream;
    uint64_t deadline = sp_time_us() + (uint64_t)timeout_ms * 1000;
    while (!s->dead) {
        int rc;
#ifndef SLIPPI_NO_TLS
        if (s->secure) {
            rc = mbedtls_ssl_read(&s->ssl, buf, size);
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) rc = WOULD_BLOCK;
        } else
#endif
            rc = raw_recv(s, buf, size);
        if (rc > 0) return rc;
        if (rc != WOULD_BLOCK) { s->dead = 1; break; }
        if (wait_more(s, deadline) != 0) return 0;
    }
    return -1;
}

int slippi_stream_write(void *stream, const uint8_t *data, size_t len)
{
    slippi_stream *s = (slippi_stream *)stream;
    uint64_t deadline = sp_time_us() + (uint64_t)WRITE_TIMEOUT_MS * 1000;
    while (len && !s->dead) {
        int rc;
#ifndef SLIPPI_NO_TLS
        if (s->secure) {
            rc = mbedtls_ssl_write(&s->ssl, data, len);
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) rc = WOULD_BLOCK;
        } else
#endif
            rc = raw_send(s, data, len);
        if (rc >= 0) { data += rc; len -= (size_t)rc; continue; }
        /* A called-off search still says goodbye: the deadline alone ends this. */
        if (rc != WOULD_BLOCK || sp_time_us() >= deadline) { s->dead = 1; break; }
        sp_sleep_us(WAIT_US);
    }
    return s->dead ? -1 : 0;
}

void slippi_stream_close(slippi_stream *s)
{
    if (!s) return;
#ifndef SLIPPI_NO_TLS
    if (s->secure && !s->dead) mbedtls_ssl_close_notify(&s->ssl);   /* leaves at once or not at all */
    mbedtls_ssl_free(&s->ssl);
    mbedtls_ssl_config_free(&s->conf);
    mbedtls_x509_crt_free(&s->roots);
    mbedtls_ctr_drbg_free(&s->rng);
#endif
    enet_socket_destroy(s->socket);
    free(s);
}
