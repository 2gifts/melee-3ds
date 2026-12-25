/* Slippi 3.7.0's matchmaking: messages, STUN and WebSocket frames
 * (port/3ds/slippi/slippi_mm_msg.c, slippi_stun.c, slippi_ws.c). */
#include "slippi_mm_msg.h"
#include "slippi_ws.h"
#include <stdio.h>
#include <string.h>

static int failed;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); failed = 1; } } while (0)

static void urls(void)
{
    slippi_mm_url u;
    CHECK(slippi_mm_parse_url("wss://matchmaking.slippi.gg/v1/queue", &u) == 0);
    CHECK(u.secure && u.port == 443 && !strcmp(u.host, "matchmaking.slippi.gg") && !strcmp(u.path, "/v1/queue"));
    CHECK(slippi_mm_parse_url("ws://127.0.0.1:43113", &u) == 0);
    CHECK(!u.secure && u.port == 43113 && !strcmp(u.path, "/"));
    CHECK(slippi_mm_parse_url("https://x/", &u) != 0);
    CHECK(slippi_mm_parse_url("wss://", &u) != 0);
    CHECK(slippi_mm_parse_url("wss://x:0/", &u) != 0);
    CHECK(slippi_mm_parse_url("wss://x:70000/", &u) != 0);
    CHECK(slippi_mm_parse_url("wss://x:12a/", &u) != 0);
    CHECK(slippi_mm_is_real("wss://matchmaking.slippi.gg/v1/queue"));
    CHECK(slippi_mm_is_real("wss://MATCHMAKING.Slippi.GG./v1/queue"));
    CHECK(slippi_mm_is_real("ws://slippi.gg"));
    CHECK(!slippi_mm_is_real("ws://127.0.0.1:43113/v1/queue"));
    CHECK(!slippi_mm_is_real("wss://notslippi.gg/"));
}

static void messages(void)
{
    static const uint8_t code[] = {130, 96, 129, 148, 130, 80};
    slippi_stun_result stun = {2, {{203, 0, 113, 7}, {203, 0, 113, 7}}, {50001, 50001}};
    slippi_mm_join_info j = {"u", "k", "ME#1", "M\"e", code, 6, "3.7.0", "192.168.1.5", 41000, &stun};
    sj_buf b;
    sj_buf_init(&b);
    slippi_mm_build_join(&b, &j);
    static const char want[] =
        "{\"type\":\"join\",\"user\":{\"uid\":\"u\",\"playKey\":\"k\",\"connectCode\":\"ME#1\",\"displayName\":\"M\\\"e\"},"
        "\"search\":{\"mode\":2,\"connectCode\":[130,96,129,148,130,80]},\"appVersion\":\"3.7.0\",\"port\":50001,"
        "\"ipAddressLan\":\"192.168.1.5:41000\",\"candidates\":[{\"ip\":\"203.0.113.7\",\"port\":50001,\"type\":\"srflx\"},"
        "{\"ip\":\"192.168.1.5\",\"port\":41000,\"type\":\"host\"}],\"natType\":\"cone\"}";
    CHECK(b.length == strlen(want) && !memcmp(b.data, want, b.length));
    sj_buf_free(&b);
    stun.answers = 0;
    j.lan_ip = "";
    slippi_mm_build_join(&b, &j);
    sj_node *n = sj_parse(b.data, b.length);
    CHECK(n && sj_get_num(n, "port", 0) == 41000 && !sj_get(n, "candidates") && !strcmp(sj_get_str(n, "natType", ""), "unknown"));
    CHECK(n && !strcmp(sj_get_str(n, "ipAddressLan", "x"), ""));
    sj_free(n);
    sj_buf_free(&b);
    slippi_mm_build_resume(&b, "t-1", "s");
    static const char resume[] = "{\"type\":\"resume\",\"ticketId\":\"t-1\",\"token\":\"s\"}";
    CHECK(b.length == strlen(resume) && !memcmp(b.data, resume, b.length));
    sj_buf_free(&b);
    static const struct { const char *text; slippi_mm_kind kind; } kinds[] = {
        {"{\"type\":\"joined\"}", SLIPPI_MM_JOINED}, {"{\"type\":\"status\",\"secondsInQueue\":3}", SLIPPI_MM_STATUS},
        {"{\"type\":\"match\"}", SLIPPI_MM_MATCH}, {"{\"type\":\"error\"}", SLIPPI_MM_ERROR}, {"{\"type\":\"new\"}", SLIPPI_MM_OTHER}, {"{}", SLIPPI_MM_OTHER}};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i) {
        n = sj_parse(kinds[i].text, strlen(kinds[i].text));
        CHECK(n && slippi_mm_message_kind(n) == kinds[i].kind);
        sj_free(n);
    }
}

static void stun(void)
{
    /* RFC 5769, 2.2: a response with XOR-MAPPED-ADDRESS 192.0.2.1:32853. */
    static const uint8_t id[12] = {0xb7, 0xe7, 0xa7, 0x01, 0xbc, 0x34, 0xd6, 0x86, 0xfa, 0x87, 0xdf, 0xae};
    uint8_t r[48] = {0x01, 0x01, 0x00, 0x1c, 0x21, 0x12, 0xa4, 0x42, 0xb7, 0xe7, 0xa7, 0x01, 0xbc, 0x34, 0xd6, 0x86, 0xfa, 0x87, 0xdf, 0xae,
                     0x80, 0x22, 0x00, 0x0b, 't', 'e', 's', 't', ' ', 'v', 'e', 'c', 't', 'o', 'r', ' ',
                     0x00, 0x20, 0x00, 0x08, 0x00, 0x01, 0xa1, 0x47, 0xe1, 0x12, 0xa6, 0x43};
    uint8_t ip[4], request[20], other[12] = {0};
    uint16_t port = 0;
    CHECK(slippi_stun_response(id, r, sizeof(r), ip, &port) == 0 && port == 32853 && ip[0] == 192 && ip[1] == 0 && ip[2] == 2 && ip[3] == 1);
    CHECK(slippi_stun_response(other, r, sizeof(r), ip, &port) != 0);
    for (size_t n = 0; n < sizeof(r); ++n) CHECK(slippi_stun_response(id, r, n, ip, &port) != 0);
    r[39] = 0x20;                       /* an attribute longer than the message */
    CHECK(slippi_stun_response(id, r, sizeof(r), ip, &port) != 0);
    slippi_stun_request(request, id);
    CHECK(slippi_stun_is(request, 20) && request[1] == 1 && slippi_stun_response(id, request, 20, ip, &port) != 0);
    slippi_stun_result s = {2, {{1, 2, 3, 4}, {1, 2, 3, 4}}, {5, 6}};
    CHECK(!strcmp(slippi_stun_nat_type(&s), "symmetric"));
}

/* A server's side of the stream: canned bytes, given out `step` at a time. */
static struct { uint8_t in[70000], out[2048]; size_t n, at, sent, step; } net;
static uint64_t clock_us;
static int net_read(void *c, uint8_t *b, size_t size, int ms)
{
    (void)c;
    size_t n = net.n - net.at;
    if (!n) { clock_us += (uint64_t)ms * 1000; return 0; }
    if (n > net.step) n = net.step;
    if (n > size) n = size;
    memcpy(b, net.in + net.at, n);
    net.at += n;
    return (int)n;
}
static int net_write(void *c, const uint8_t *d, size_t n)
{
    (void)c;
    if (net.sent + n > sizeof(net.out)) return -1;
    memcpy(net.out + net.sent, d, n);
    net.sent += n;
    return 0;
}
static void zeros(void *b, size_t n) { memset(b, 0, n); }
static uint64_t now(void) { return clock_us; }
static void give(const void *d, size_t n) { memcpy(net.in + net.n, d, n); net.n += n; }

static void websocket(void)
{
    static slippi_ws ws;
    static char out[SLIPPI_WS_MESSAGE_MAX + 1], big[20000];
    const slippi_ws_io io = {NULL, net_read, net_write, zeros, now};
    char accept[29], reply[256];
    slippi_ws_accept("dGhlIHNhbXBsZSBub25jZQ==", accept);   /* RFC 6455, 1.3 */
    CHECK(!strcmp(accept, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
    slippi_ws_accept("AAAAAAAAAAAAAAAAAAAAAA==", accept);
    snprintf(reply, sizeof(reply), "HTTP/1.1 101 Switching Protocols\r\nupgrade: websocket\r\nSEC-WebSocket-Accept: %s\r\n\r\n", accept);
    for (net.step = 1; net.step < 5000; net.step = net.step * 7 + 1) {
        net.n = net.at = net.sent = 0;
        give(reply, strlen(reply));
        give("\x81\x02hi", 4);
        give("\x89\x01!", 3);                       /* ping: answered on the way */
        give("\x01\x02" "ab", 4);                   /* a message in two parts, a ping between */
        give("\x89\x00", 2);
        give("\x80\x01" "c", 3);
        give("\x81\x7e\x03\xe8", 4);
        memset(big, 'x', sizeof(big));
        give(big, 1000);
        CHECK(slippi_ws_open(&ws, &io, "h:1", "/q", 1000) == 0);
        CHECK(!strncmp((char *)net.out, "GET /q HTTP/1.1\r\nHost: h:1\r\n", 28));
        net.sent = 0;
        CHECK(slippi_ws_read(&ws, out, sizeof(out), 100) == 2 && !strcmp(out, "hi"));
        CHECK(slippi_ws_read(&ws, out, sizeof(out), 100) == 3 && !strcmp(out, "abc"));
        CHECK(net.sent == 13 && !memcmp(net.out, "\x8a\x81\0\0\0\0!\x8a\x80", 9));
        CHECK(slippi_ws_read(&ws, out, sizeof(out), 100) == 1000);
        CHECK(slippi_ws_read(&ws, out, sizeof(out), 100) == 0);
        give("\x88\x00", 2);
        CHECK(slippi_ws_read(&ws, out, sizeof(out), 100) == SLIPPI_WS_CLOSED);
    }
    net.sent = 0;
    CHECK(slippi_ws_send(&ws, big, 200) == 0 && net.sent == 208 && !memcmp(net.out, "\x81\xfe\x00\xc8", 4));
    /* Refused, a wrong accept, a masked frame, one over the limit. */
    static const struct { const char *data; size_t n; int opened; } bad[] = {
        {"HTTP/1.1 403 Forbidden\r\n\r\n", 26, 0},
        {"HTTP/1.1 101 X\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n", 70, 0},
        {"\x81\x80\0\0\0\0", 6, 1}, {"\x81\x7e\xff\xff", 4, 1}, {"\x81\x7f\0\0\0\0\0\0\0\1", 10, 1}, {"\x80\x01x", 3, 1}};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        net.n = net.at = net.sent = 0;
        net.step = 9999;
        if (bad[i].opened) give(reply, strlen(reply));
        give(bad[i].data, bad[i].n);
        int rc = slippi_ws_open(&ws, &io, "h", "/", 1000);
        CHECK((rc == 0) == bad[i].opened);
        if (rc == 0) CHECK(slippi_ws_read(&ws, out, sizeof(out), 100) == SLIPPI_WS_BAD);
    }
    CHECK(ws.http_status == 101);
}

int main(void)
{
    urls();
    messages();
    stun();
    websocket();
    puts(failed ? "slippi mm: FAIL" : "slippi mm: ok");
    return failed;
}
