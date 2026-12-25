/* WebSocket client (see slippi_ws.h). */
#include "slippi_ws.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OP_CONTINUE = 0, OP_TEXT = 1, OP_BINARY = 2, OP_CLOSE = 8, OP_PING = 9, OP_PONG = 10 };

/* SHA-1 of a short text (the handshake's checksum, not a security measure). */
static uint32_t rol(uint32_t v, int n) { return v << n | v >> (32 - n); }
static void sha1(const uint8_t *data, size_t len, uint8_t out[20])
{
    uint8_t block[128] = {0};
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    size_t total = len + 9 <= 64 ? 64 : 128;
    memcpy(block, data, len);
    block[len] = 0x80;
    block[total - 2] = (uint8_t)(len * 8 >> 8);
    block[total - 1] = (uint8_t)(len * 8);
    for (size_t at = 0; at < total; at += 64) {
        uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 16; ++i) {
            const uint8_t *p = block + at + i * 4;
            w[i] = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
        }
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 20; ++i) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

static void base64(const uint8_t *in, size_t len, char *out)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < len ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < len ? in[i + 2] : 0);
        *out++ = digits[v >> 18];
        *out++ = digits[v >> 12 & 63];
        *out++ = i + 1 < len ? digits[v >> 6 & 63] : '=';
        *out++ = i + 2 < len ? digits[v & 63] : '=';
    }
    *out = '\0';
}

void slippi_ws_accept(const char *key, char out[29])
{
    char text[64];
    uint8_t digest[20];
    int n = snprintf(text, sizeof(text), "%.24s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    sha1((const uint8_t *)text, (size_t)n, digest);
    base64(digest, sizeof(digest), out);
}

static void consume(slippi_ws *ws, size_t n)
{
    ws->have -= n;
    memmove(ws->rx, ws->rx + n, ws->have);
}

/* More bytes into rx: 1 some, 0 timeout, < 0 closed. */
static int fill(slippi_ws *ws, uint64_t deadline)
{
    uint64_t now = ws->io.now_us();
    if (ws->have == sizeof(ws->rx)) return SLIPPI_WS_BAD;
    if (now >= deadline) return 0;
    int n = ws->io.read(ws->io.ctx, ws->rx + ws->have, sizeof(ws->rx) - ws->have, (int)((deadline - now + 999) / 1000));
    if (n < 0) return SLIPPI_WS_CLOSED;
    ws->have += (size_t)n;
    return n > 0;
}

static int same_nocase(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

/* Does the header text (lines ending in CRLF) carry this exact accept value? */
static int accepted(const char *head, const char *want)
{
    static const char name[] = "sec-websocket-accept:";
    for (const char *line = strstr(head, "\r\n"); line; line = strstr(line, "\r\n")) {
        line += 2;
        if (strlen(line) < sizeof(name) || !same_nocase(line, name, sizeof(name) - 1)) continue;
        const char *v = line + sizeof(name) - 1;
        while (*v == ' ' || *v == '\t') ++v;
        return !strncmp(v, want, 28) && (v[28] == '\r' || v[28] == ' ');
    }
    return 0;
}

int slippi_ws_open(slippi_ws *ws, const slippi_ws_io *io, const char *host_header, const char *path, int timeout_ms)
{
    uint8_t nonce[16];
    char key[25], want[29], request[512];
    memset(ws, 0, sizeof(*ws));
    ws->io = *io;
    io->random(nonce, sizeof(nonce));
    base64(nonce, sizeof(nonce), key);
    slippi_ws_accept(key, want);
    int n = snprintf(request, sizeof(request),
                     "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
                     "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n\r\n", path, host_header, key);
    if (n <= 0 || n >= (int)sizeof(request)) return SLIPPI_WS_BAD;
    if (io->write(io->ctx, (const uint8_t *)request, (size_t)n) < 0) return SLIPPI_WS_CLOSED;
    uint64_t deadline = io->now_us() + (uint64_t)timeout_ms * 1000;
    for (;;) {
        for (size_t i = 0; i + 4 <= ws->have; ++i) {
            if (memcmp(ws->rx + i, "\r\n\r\n", 4) != 0) continue;
            ws->rx[i + 2] = '\0';       /* the head as text, its last line ended */
            const char *head = (const char *)ws->rx;
            if (!strncmp(head, "HTTP/1.", 7) && strlen(head) > 12) ws->http_status = atoi(head + 9);
            int ok = ws->http_status == 101 && accepted(head, want);
            consume(ws, i + 4);
            return ok ? 0 : SLIPPI_WS_BAD;
        }
        int rc = fill(ws, deadline);
        if (rc <= 0) return rc < 0 ? rc : SLIPPI_WS_CLOSED;
    }
}

static int send_frame(slippi_ws *ws, int opcode, const uint8_t *payload, size_t len)
{
    size_t head = len < 126 ? 6 : 8;
    if (len > 0xFFFF) return SLIPPI_WS_BAD;
    uint8_t *f = (uint8_t *)malloc(head + len), mask[4];
    if (!f) return SLIPPI_WS_BAD;
    ws->io.random(mask, 4);
    f[0] = (uint8_t)(0x80 | opcode);
    if (len < 126) f[1] = (uint8_t)(0x80 | len);
    else { f[1] = 0x80 | 126; f[2] = (uint8_t)(len >> 8); f[3] = (uint8_t)len; }
    memcpy(f + head - 4, mask, 4);
    for (size_t i = 0; i < len; ++i) f[head + i] = payload[i] ^ mask[i & 3];
    int rc = ws->io.write(ws->io.ctx, f, head + len);
    memset(f, 0, head + len);           /* it may have held the login */
    free(f);
    return rc < 0 ? SLIPPI_WS_CLOSED : 0;
}

int slippi_ws_send(slippi_ws *ws, const char *text, size_t len) { return send_frame(ws, OP_TEXT, (const uint8_t *)text, len); }

int slippi_ws_read(slippi_ws *ws, char *out, size_t size, int timeout_ms)
{
    uint64_t deadline = ws->io.now_us() + (uint64_t)timeout_ms * 1000;
    for (;;) {
        size_t head = 2, len = 0;
        int whole = 0;
        if (ws->have >= 2) {
            len = ws->rx[1] & 0x7F;
            if (ws->rx[1] & 0x80 || ws->rx[0] & 0x70) return SLIPPI_WS_BAD;  /* a server never masks; no extensions */
            if (len == 126) head = 4;
            else if (len == 127) return SLIPPI_WS_BAD;                       /* over 64 KB */
            if (ws->have >= head) {
                if (head == 4) len = (size_t)ws->rx[2] << 8 | ws->rx[3];
                if (len > SLIPPI_WS_MESSAGE_MAX) return SLIPPI_WS_BAD;
                whole = ws->have >= head + len;
            }
        }
        if (!whole) {
            int rc = fill(ws, deadline);
            if (rc <= 0) return rc;
            continue;
        }
        int op = ws->rx[0] & 0x0F, fin = ws->rx[0] & 0x80, rc = 0;
        const uint8_t *payload = ws->rx + head;
        if (op == OP_TEXT || op == OP_CONTINUE) {
            if ((op == OP_TEXT) == ws->in_message) return SLIPPI_WS_BAD;
            if (op == OP_TEXT) ws->message = 0;
            if (ws->message + len + 1 > size) return SLIPPI_WS_BAD;
            memcpy(out + ws->message, payload, len);
            ws->message += len;
            ws->in_message = !fin;
        } else if (op == OP_PING) {
            rc = len <= 125 ? send_frame(ws, OP_PONG, payload, len) : SLIPPI_WS_BAD;
        } else if (op == OP_CLOSE) {
            return SLIPPI_WS_CLOSED;
        } else if (op != OP_PONG) {
            return SLIPPI_WS_BAD;
        }
        consume(ws, head + len);
        if (rc < 0) return rc;
        if ((op == OP_TEXT || op == OP_CONTINUE) && fin && ws->message) {
            out[ws->message] = '\0';
            return (int)ws->message;
        }
    }
}

void slippi_ws_close(slippi_ws *ws) { send_frame(ws, OP_CLOSE, NULL, 0); }
