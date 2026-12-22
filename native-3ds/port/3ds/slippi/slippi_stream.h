/* A client connection: TCP, with TLS 1.2 (mbedTLS) when asked. Every wait
 * looks at the cancel flag. Used by the matchmaking worker only. */
#ifndef SLIPPI_STREAM_H
#define SLIPPI_STREAM_H
#include <stddef.h>
#include <stdint.h>

typedef struct slippi_stream slippi_stream;

/* ip: network byte order. host: the name the certificate must carry.
 * extra_ca: PEM text of one more trusted root (tests), or NULL.
 * NULL on failure, with the reason in err. */
slippi_stream *slippi_stream_open(const char *host, uint32_t ip, int port, int secure, const char *extra_ca, int connect_ms,
                                  int handshake_ms, volatile int *cancel, char *err, size_t errlen);
int slippi_stream_read(void *stream, uint8_t *buf, size_t size, int timeout_ms);  /* bytes, 0 timeout, < 0 closed */
int slippi_stream_write(void *stream, const uint8_t *data, size_t len);           /* 0, < 0 closed */
void slippi_stream_close(slippi_stream *s);

/* The certificate authorities trusted (slippi_roots.c, PEM). */
extern const char slippi_root_certificates[];
extern const unsigned slippi_root_certificates_size;   /* with the final NUL */
#endif
