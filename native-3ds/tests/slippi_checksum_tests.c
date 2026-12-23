/* The opponent's desync checksum: a frame number and that frame's value, which
 * the network thread replaces with every pad packet. The game must never see
 * one packet's frame with another's value: it would report a desync and end
 * the match. Real packets go through the real receive path on a second thread
 * while this one reads (tools/test_slippi_checksum.py). */
#include "../port/3ds/slippi/slippi_net.c"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

enum { PACKETS = 2000000 };

static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
void sp_lock_init(void) {}
static int locks;
void sp_lock(void) { pthread_mutex_lock(&state_lock); ++locks; }
void sp_unlock(void) { pthread_mutex_unlock(&state_lock); }

/* The rest of the console and the client, unused here. */
uint64_t sp_time_us(void) { return 1; }
void sp_sleep_us(uint32_t us) { (void) us; }
void sp_log(const char *fmt, ...) { (void) fmt; }
void sp_log_drain(void) {}
int sp_net_init(void) { return -1; }
void sp_net_exit(void) {}
int sp_wifi_status(void) { return 0; }
const char *sp_data_dir(void) { return "."; }
uint32_t sp_random(void) { return 0; }
int sp_secure_random(void *out, size_t n) { (void) out; (void) n; return -1; }
int sp_thread_start(void (*fn)(void *), void *arg, int core) { (void) fn; (void) arg; (void) core; return -1; }
void sp_thread_join(void) {}
void slippi_config_defaults(slippi_config *cfg) { (void) cfg; }
int slippi_config_load(slippi_config *cfg, const char *path) { (void) cfg; (void) path; return -1; }
int slippi_user_load(slippi_user *user, const char *path, char *err, int errlen) { (void) user; (void) path; (void) err; (void) errlen; return -1; }
int slippi_code_to_sjis(const char *ascii, int fullwidth, uint8_t out[18]) { (void) ascii; (void) fullwidth; (void) out; return 0; }
void slippi_sjis_to_ascii(const uint8_t *in, int len, char *out, int outlen) { (void) in; (void) len; (void) out; (void) outlen; }
int slippi_parse_addr(const char *text, ENetAddress *addr) { (void) text; (void) addr; return -1; }
void slippi_format_ip(uint32_t host, char *out, int len) { (void) host; (void) out; (void) len; }
void slippi_mm_start(void) {}
void slippi_mm_tick(void) {}
void slippi_mm_close(void) {}
void slippi_mm_join(void) {}

static uint32_t value_of(int frame) { return (uint32_t) frame * 2654435761u; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

/* A pad packet without new pads: only its checksum pair is news. */
static void deliver(int frame)
{
    static ENetPeer peer;
    uint8_t d[SLIPPI_PAD_HEADER] = {SLIPPI_MSG_PAD};
    ENetEvent ev = {.type = ENET_EVENT_TYPE_RECEIVE, .peer = &peer};
    d[5] = 1;
    put_be32(d + 6, (uint32_t) frame);
    put_be32(d + 10, value_of(frame));
    ev.packet = enet_packet_create(d, sizeof d, 0);
    sp_lock();
    slippi_p2p_event(&ev);
    sp_unlock();
}

static int done;
static void *network(void *arg)
{
    (void) arg;
    for (int f = 1; f <= PACKETS; ++f) deliver(f);
    __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static int read_pair(uint32_t *value)
{
    uint8_t be[4];
    int frame = slippi_net_remote_checksum(be);
    *value = (uint32_t) be[0] << 24 | (uint32_t) be[1] << 16 | (uint32_t) be[2] << 8 | be[3];
    return frame;
}

int main(void)
{
    uint32_t v;
    pthread_t thread;
    int last = 0, seen = 0, bad = 0;

    /* Nothing is locked before the client starts: no pair, and no crash. */
    CHECK(read_pair(&v) == 0 && v == 0);
    lock_ready = 1;
    CHECK(read_pair(&v) == 0 && v == 0);
    /* The bytes arrive in the engine's order. */
    deliver(7);
    CHECK(read_pair(&v) == 7 && v == value_of(7));
    /* Both halves under one lock, whatever the threads below happen to do. */
    locks = 0;
    read_pair(&v);
    CHECK(locks == 1);
    slippi_p2p_clear();
    CHECK(read_pair(&v) == 0 && v == 0);

    CHECK(!pthread_create(&thread, NULL, network, NULL));
    while (!__atomic_load_n(&done, __ATOMIC_ACQUIRE)) {
        int f = read_pair(&v);
        if (f == last) continue;
        last = f;
        ++seen;
        if (v != value_of(f)) ++bad;
    }
    pthread_join(thread, NULL);
    printf("slippi checksum: %d pairs read during %d packets, %d torn\n", seen, PACKETS, bad);
    CHECK(seen > 100);
    CHECK(!bad);
    CHECK(read_pair(&v) == PACKETS && v == value_of(PACKETS));
    return 0;
}
