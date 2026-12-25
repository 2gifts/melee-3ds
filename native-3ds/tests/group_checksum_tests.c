/* The other consoles' desync checksum in group play: a frame number and that frame's value, which the link thread
 * replaces with every packet. The game must never see one packet's frame with another's value: it would report a desync
 * and end the match. Real packets go through the real receive path (lw_session.c). The lock here delivers the next one
 * whenever the reader lets go of it, the worst moment the link thread can choose. */
#pragma GCC diagnostic ignored "-Wtype-limits"   /* a byte checked against LW_MAX_LOBBY (255) */
#include "../port/3ds/localwireless/lw_session.c"
#include "group_session.h"
#include "slippi_plat.h"
#include <stdarg.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static int as_host, next_frame, locks, held;
static uint32_t value_of(int frame) { return (uint32_t)frame * 2654435761u; }

/* The host takes the pair from a client's pads, a client from the host's bundles. */
static void deliver(int frame)
{
    uint8_t d[64] = {0};
    if (as_host) {
        d[0] = MSG_PAD;
        put32(d + 1, (uint32_t)frame);
        d[5] = (uint8_t)((S.game & 0x3F) << 2 | 1);
        put32(d + 6, (uint32_t)frame);
        put32(d + 10, value_of(frame));
        S.pl[1].head = frame - 1;        /* one input in it: the frames before are here */
        on_pad(1, d, (size_t)(14 + S.cfg.input_size));
    } else {
        d[0] = MSG_BUNDLE;
        d[1] = S.game;
        put32(d + 2, (uint32_t)frame);   /* no inputs: only the pair is news */
        put32(d + 7, (uint32_t)frame);
        put32(d + 11, value_of(frame));
        on_bundle(d, BUNDLE_HEADER);
    }
}

void sp_lock_init(void) {}
void sp_lock(void) { CHECK(!held); held = 1; ++locks; }
void sp_unlock(void)
{
    CHECK(held);
    if (next_frame) deliver(next_frame++);
    held = 0;
}

/* The rest of the console, unused here. */
uint64_t sp_time_us(void) { return 1; }
void sp_sleep_us(uint32_t us) { (void)us; }
uint32_t sp_random(void) { return 0; }
void sp_log(const char *fmt, ...) { (void)fmt; }
void sp_log_drain(void) {}
int sp_net_init(void) { return -1; }
int sp_thread_start(void (*fn)(void *), void *arg, int core) { (void)fn; (void)arg; (void)core; return -1; }
void sp_thread_join(void) {}
char *sp_read_file(const char *path, size_t *length) { (void)path; (void)length; return NULL; }
const char *sp_data_dir(void) { return "."; }

/* The link: nothing is sent anywhere. */
#define NO_LINK(p) \
    int p##_open(int host, int port, int max, const char *name, char *err, int n) { return -1; } \
    int p##_poll(char *err, int n) { return LW_LINK_WAITING; } \
    unsigned p##_nodes(void) { return 0; } \
    int p##_my_node(void) { return 0; } \
    const char *p##_node_name(int node) { return ""; } \
    int p##_send(int node, const uint8_t *d, size_t n) { return -1; } \
    int p##_recv(uint8_t *b, size_t cap, int *from) { return 0; } \
    void p##_close(void) {} \
    int p##_scan_count(void) { return 0; } \
    int p##_scan_get(int i, lw_net_info *out) { return -1; } \
    int p##_join(uint32_t key, char *err, int n) { return -1; } \
    void p##_set_beacon(const uint8_t *d, int n) {} \
    void p##_eject(int node) {} \
    const char *p##_local_name(void) { return ""; }
NO_LINK(lw_uds)
NO_LINK(lw_udp)
void lw_uds_scan_step(void) {}

static int read_pair(uint32_t *value)
{
    uint8_t be[4];
    int frame = group_net_remote_checksum(be);
    *value = get32(be);
    return frame;
}

int main(void)
{
    for (as_host = 0; as_host < 2; ++as_host) {
        uint32_t v;
        memset(&S, 0, sizeof(S));
        next_frame = 0;
        CHECK(read_pair(&v) == 0 && v == 0);         /* nothing received yet */
        S.open = S.start_seen = S.game = 1;
        S.status = LW_CONNECTED;
        S.cfg.input_size = 8;
        S.is_host = as_host;
        deliver(7);
        CHECK(read_pair(&v) == 7 && v == value_of(7));   /* the bytes in the engine's order */
        next_frame = 8;
        for (int i = 0; i < 1000; ++i) {
            locks = 0;
            int f = read_pair(&v);
            if (v != value_of(f)) printf("%s: frame %d came with another frame's checksum\n", as_host ? "host" : "client", f);
            CHECK(f == 7 + i && v == value_of(f));
            CHECK(locks == 1);
        }
    }
    printf("group_checksum: ok\n");
    return 0;
}
