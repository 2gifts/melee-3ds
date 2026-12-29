/* Slippi matchmaking client, Direct mode (Slippi 3.7.0's service).
 *
 * The service is JSON over a WebSocket over TLS; until 3.6.4 it was ENet.
 * Messages, order, timeouts and retries follow Slippi's own client
 * (project-slippi/slippi-rust-extensions, matchmaking/src/client.rs):
 * - STUN from the netplay socket, so the service can tell the opponent the
 *   port our router gave it (the service itself only sees the TCP side);
 * - join, answered by joined {ticketId, token}; status while queued; match;
 * - a ping after 5 s of silence, the connection given up after 15 s; a lost
 *   one is taken up again with resume for up to 15 s;
 * - the connection is closed once the match is there.
 *
 * Name lookups, TLS and waiting take time, so a session runs on a worker
 * thread. It touches the client's state only under the lock, and never waits
 * while holding it. slippi_mm_tick (lock held) starts it and takes its result.
 * The netplay host exists from the start and is the one P2P then uses: same
 * port, which is what makes hole punching work.
 */
#include "slippi_internal.h"
#include "slippi_json.h"
#include "slippi_mm_msg.h"
#include "slippi_stream.h"
#include "slippi_stun.h"
#include "slippi_ws.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONNECT_MS 5000
#define HANDSHAKE_MS 10000
#define CONNECT_ATTEMPTS 3
#define RETRY_MS 1000
#define JOIN_MS 5000
#define PING_AFTER_MS 5000
#define SILENCE_MS 15000
#define RESUME_MS 15000
#define STUN_TRIES 3
#define STUN_TRY_MS 500
#define STUN_KEEPALIVE_MS 15000
#define MESSAGE_SIZE (SLIPPI_WS_MESSAGE_MAX + 1)

/* One session. The worker owns it until `done`, except `cancel`. */
static struct {
    int live;                   /* a worker was started and not yet joined */
    volatile int cancel, done;
    int matched;
    uint8_t search_code[18];
    int search_code_len;
    uint16_t local_port;
    char error[128];
    char message[MESSAGE_SIZE]; /* the last message; the match when matched */
    int message_len;
    char ticket_id[128], token[1024];
    slippi_ws ws;
} job;

/* STUN over the netplay host's socket (lock held). */
static struct {
    uint8_t id[12];
    int waiting;
    uint8_t ip[4];
    uint16_t port;
    ENetAddress server;         /* the first that answered: keepalives */
    uint64_t keepalive_us;
} stun;

static void mm_fail(const char *msg)
{
    g_slippi.mm_state = MM_ERROR;
    slippi_fail("%s", msg);
}

/* ---- the worker ---- */

static int cancelled_sleep(int ms)
{
    for (uint64_t end = sp_time_us() + (uint64_t)ms * 1000; sp_time_us() < end;) {
        if (job.cancel) return 1;
        sp_sleep_us(20000);
    }
    return job.cancel;
}

/* A 3DS name lookup holds up every other socket call, so the network thread
 * keeps off the sockets (and so does not sit on the lock) meanwhile. */
static int resolve(const char *host, ENetAddress *addr)
{
    memset(addr, 0, sizeof(*addr));
    sp_lock();
    g_slippi.mm_resolving = 1;
    sp_unlock();
    int rc = enet_address_set_host(addr, host);
    sp_lock();
    g_slippi.mm_resolving = 0;
    sp_unlock();
    return rc;
}

/* The local address a UDP socket toward the server gets; else the platform's
 * host id. */
static uint32_t local_lan_address(const ENetAddress *toward)
{
    uint32_t ip = 0;
    ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if (s != ENET_SOCKET_NULL) {
        ENetAddress a;
        memset(&a, 0, sizeof(a));
        if (enet_socket_connect(s, toward) == 0 && enet_socket_get_address(s, &a) == 0) ip = a.host;
        enet_socket_destroy(s);
    }
    return ip ? ip : sp_lan_ip_fallback();
}

static void random_bytes(void *out, size_t len)
{
    if (sp_secure_random(out, len) == 0) return;
    for (size_t i = 0; i < len; ++i) ((uint8_t *)out)[i] = (uint8_t)(sp_random() >> 8);
}

/* Lock held. */
static void stun_send(const ENetAddress *server, const uint8_t id[12])
{
    uint8_t request[SLIPPI_STUN_REQUEST_SIZE];
    ENetBuffer b;
    if (!g_slippi.host) return;
    slippi_stun_request(request, id);
    b.data = request;
    b.dataLength = sizeof(request);
    enet_socket_send(g_slippi.host->socket, server, &b, 1);
}

/* Every datagram the netplay host receives passes here first (lock held). */
static int ENET_CALLBACK on_datagram(ENetHost *host, ENetEvent *event)
{
    (void)event;
    if (!slippi_stun_is(host->receivedData, host->receivedDataLength)) return 0;
    if (stun.waiting && slippi_stun_response(stun.id, host->receivedData, host->receivedDataLength, stun.ip, &stun.port) == 0)
        stun.waiting = 0;
    return 1;                   /* ENet never sees STUN */
}

static int stun_ask(const ENetAddress *server)
{
    uint8_t id[12];
    int answered = 0;
    random_bytes(id, sizeof(id));
    for (int attempt = 0; attempt < STUN_TRIES && !answered; ++attempt) {
        sp_lock();
        if (job.cancel) { sp_unlock(); return -1; }
        memcpy(stun.id, id, sizeof(id));
        stun.waiting = 1;
        stun_send(server, id);
        sp_unlock();
        for (uint64_t end = sp_time_us() + STUN_TRY_MS * 1000ull; !answered && !job.cancel && sp_time_us() < end;) {
            sp_sleep_us(10000);
            sp_lock();
            answered = !stun.waiting;
            sp_unlock();
        }
    }
    sp_lock();
    stun.waiting = 0;
    sp_unlock();
    return answered ? 0 : -1;
}

static void stun_discover(slippi_stun_result *out)
{
    char list[sizeof(g_slippi.cfg.stun_servers)];
    memset(out, 0, sizeof(*out));
    snprintf(list, sizeof(list), "%s", g_slippi.cfg.stun_servers);
    if (!strcmp(list, "off")) return;
    for (char *name = list, *next; name && out->answers < 2 && !job.cancel; name = next) {
        next = strchr(name, ',');
        if (next) *next++ = '\0';
        while (*name == ' ') ++name;
        char *colon = strchr(name, ':');
        int port = 3478;
        if (colon) { *colon = '\0'; port = atoi(colon + 1); }
        if (!*name) continue;
        ENetAddress server;
        if (resolve(name, &server) != 0) { sp_log("stun: cannot resolve %s", name); continue; }
        server.port = (enet_uint16)port;
        if (stun_ask(&server) != 0) { if (!job.cancel) sp_log("stun: no answer from %s", name); continue; }
        sp_lock();
        memcpy(out->ip[out->answers], stun.ip, 4);
        out->port[out->answers] = stun.port;
        if (!out->answers) stun.server = server;
        stun.keepalive_us = sp_time_us();
        sp_unlock();
        ++out->answers;
    }
    sp_log("stun: %d answers, NAT %s, external port %u (local %u)", out->answers, slippi_stun_nat_type(out),
           out->answers ? out->port[0] : 0, job.local_port);
}

static void set_error(const char *text) { snprintf(job.error, sizeof(job.error), "%s", text); }

static int send_buf(sj_buf *b)
{
    int rc = b->failed ? -1 : slippi_ws_send(&job.ws, b->data, b->length);
    if (b->data) memset(b->data, 0, b->length);   /* the join holds the play key */
    sj_buf_free(b);
    return rc;
}

/* One connection, from its first message to its end: 1 when the session is
 * over, 0 when the connection was lost, -1 when the join was not taken. */
static int serve(void)
{
    static const char ping[] = "{\"type\":\"ping\"}", cancel[] = "{\"type\":\"cancel\"}";
    uint64_t opened = sp_time_us(), heard = opened;
    int pinged = 0, acknowledged = 0;
    for (;;) {
        if (job.cancel) { slippi_ws_send(&job.ws, cancel, sizeof(cancel) - 1); return 1; }
        int n = slippi_ws_read(&job.ws, job.message, sizeof(job.message), 250);
        uint64_t now = sp_time_us();
        if (n < 0) { sp_log("mm: the connection ended (%d)", n); return acknowledged || job.ticket_id[0] ? 0 : -1; }
        if (n > 0) {
            heard = now;
            pinged = 0;
            sj_node *msg = sj_parse(job.message, (size_t)n);
            slippi_mm_kind kind = msg ? slippi_mm_message_kind(msg) : SLIPPI_MM_OTHER;
            if (g_slippi.cfg.log_packets) sp_log("mm: message kind %d, %d bytes", kind, n);
            if (kind == SLIPPI_MM_JOINED) {
                const char *id = sj_get_str(msg, "ticketId", ""), *token = sj_get_str(msg, "token", "");
                acknowledged = 1;
                if (strlen(id) < sizeof(job.ticket_id) && strlen(token) < sizeof(job.token)) {
                    strcpy(job.ticket_id, id);
                    strcpy(job.token, token);
                }
                sp_log("mm: in the queue");
            } else if (kind == SLIPPI_MM_MATCH) {
                job.message_len = n;
                job.matched = 1;
            } else if (kind == SLIPPI_MM_ERROR) {
                const char *latest = sj_get_str(msg, "latestVersion", "");
                set_error(sj_get_str(msg, "error", "Received an error from the mm server"));
                sp_log("mm: the server says: %s%s%s", job.error, latest[0] ? "; latest version " : "", latest);
            }
            sj_free(msg);
            if (kind == SLIPPI_MM_MATCH || kind == SLIPPI_MM_ERROR) return 1;
        }
        if (!acknowledged && now - opened >= JOIN_MS * 1000ull) {
            sp_log("mm: the server did not acknowledge us");
            return job.ticket_id[0] ? 0 : -1;
        }
        if (now - heard >= SILENCE_MS * 1000ull) { sp_log("mm: nothing from the server for %d s", SILENCE_MS / 1000); return 0; }
        if (now - heard >= PING_AFTER_MS * 1000ull && !pinged) {
            pinged = 1;
            slippi_ws_send(&job.ws, ping, sizeof(ping) - 1);
        }
    }
}

static void run_session(void)
{
    const slippi_config *cfg = &g_slippi.cfg;   /* neither changes while initialised */
    const slippi_user *user = &g_slippi.user;
    slippi_mm_url url;
    slippi_stun_result mapped;
    ENetAddress server;
    char lan[32] = "", host_header[160], *extra_ca = NULL;

    if (slippi_mm_parse_url(cfg->mm_url, &url) != 0) { sp_log("mm: bad mm_url"); set_error("Bad mm_url in config.ini"); return; }
    if (resolve(url.host, &server) != 0) {
        sp_log("mm: cannot resolve %s", url.host);
        set_error("Cannot find Slippi's server. Check your internet connection");
        return;
    }
    server.port = (enet_uint16)url.port;
    snprintf(host_header, sizeof(host_header), url.port == (url.secure ? 443 : 80) ? "%s" : "%s:%d", url.host, url.port);
    stun_discover(&mapped);
    if (job.cancel) return;
    if (cfg->lan_ip[0]) snprintf(lan, sizeof(lan), "%s", cfg->lan_ip);
    else {
        uint32_t ip = local_lan_address(&server);
        if (ip) slippi_format_ip(ip, lan, sizeof(lan));
    }
    sp_log("mm: LAN address '%s:%u'", lan, job.local_port);
    if (cfg->test_tls_ca[0] && !slippi_mm_is_real(cfg->mm_url)) {
        char path[256];
        snprintf(path, sizeof(path), "%s/%s", sp_data_dir(), cfg->test_tls_ca);
        extra_ca = sp_read_file(path, NULL);
    }

    const slippi_ws_io io = {NULL, slippi_stream_read, slippi_stream_write, random_bytes, sp_time_us};
    uint64_t resume_until = 0;
    int failures = 0;
    while (!job.cancel) {
        char why[96] = "";
        const char *final = "Failed to connect to mm server";
        int ended = 0, sent = 0;
        slippi_stream *stream = slippi_stream_open(url.host, server.host, url.port, url.secure, extra_ca, CONNECT_MS, HANDSHAKE_MS,
                                                   &job.cancel, why, sizeof(why));
        if (stream) {
            slippi_ws_io with = io;
            with.ctx = stream;
            if (slippi_ws_open(&job.ws, &with, host_header, url.path, HANDSHAKE_MS) == 0) {
                sj_buf b;
                sj_buf_init(&b);
                if (job.ticket_id[0]) slippi_mm_build_resume(&b, job.ticket_id, job.token);
                else {
                    slippi_mm_join_info join = {user->uid, user->play_key, user->connect_code, user->display_name, job.search_code,
                                           job.search_code_len, cfg->app_version, lan, job.local_port, &mapped};
                    slippi_mm_build_join(&b, &join);
                }
                sent = send_buf(&b) == 0;
                if (sent) {
                    sp_log("mm: %s sent (appVersion %s)", job.ticket_id[0] ? "resume" : "join", cfg->app_version);
                    ended = serve();
                }
                slippi_ws_close(&job.ws);
            } else snprintf(why, sizeof(why), "no WebSocket (HTTP %d)", job.ws.http_status);
            slippi_stream_close(stream);
        } else if (strstr(why, "not trusted")) final = "Slippi's server certificate is not trusted";
        if (ended == 1 || job.cancel) break;
        if (ended < 0) { set_error("Failed to join mm queue"); break; }
        if (!sent) sp_log("mm: could not connect: %s", why[0] ? why : "connection lost");
        if (job.ticket_id[0]) {
            /* The ticket may still be queued: take it up again for a while. */
            if (sent && !resume_until) resume_until = sp_time_us() + RESUME_MS * 1000ull;
            if (sp_time_us() >= resume_until) { set_error("Lost connection to the mm server"); break; }
        } else if (sent) { set_error("Lost connection to the mm server"); break; }
        else if (++failures >= CONNECT_ATTEMPTS) { set_error(final); break; }
        cancelled_sleep(RETRY_MS);
    }
    free(extra_ca);
}

static void worker_main(void *arg)
{
    (void)arg;
    run_session();
    job.done = 1;               /* nothing after this: tick joins the thread */
}

/* ---- the result ---- */

static void copy_str(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src ? src : ""); }

static void ip_only(const char *addr, char *out, size_t n)
{
    copy_str(out, n, addr);
    char *c = strchr(out, ':');
    if (c) *c = '\0';
}

/* The match message (Dolphin's handleMatchmaking). */
static int ingest_ticket(const sj_node *resp)
{
    slippi_state *g = &g_slippi;
    slippi_match *m = &g->match;
    memset(m, 0, sizeof(*m));
    m->local_index = -1;
    copy_str(m->match_id, sizeof(m->match_id), sj_get_str(resp, "matchId", ""));
    const sj_node *players = sj_get(resp, "players");
    char local_ext[64] = "";
    if (players && players->type == SJ_ARRAY) {
        for (const sj_node *el = players->child; el; el = el->next) {
            ++m->player_count;
            if (sj_get_bool(el, "isLocalPlayer", 0)) {
                ip_only(sj_get_str(el, "ipAddress", "1.1.1.1:123"), local_ext, sizeof(local_ext));
                m->local_index = (int)sj_get_num(el, "port", 0) - 1;
            }
            {
                const sj_node *chat = sj_get(el, "chatMessages");
                char (*dst)[32] = sj_get_bool(el, "isLocalPlayer", 0) ? m->local_chat : m->remote_chat;
                if (chat && chat->type == SJ_ARRAY) {
                    int k = 0;
                    for (const sj_node *c = chat->child; c && k < 16; c = c->next, ++k)
                        if (c->type == SJ_STRING) copy_str(dst[k], sizeof(dst[k]), c->string);
                }
            }
        }
        for (const sj_node *el = players->child; el; el = el->next) {
            if ((int)sj_get_num(el, "port", 0) - 1 == m->local_index) continue;
            const char *ext = sj_get_str(el, "ipAddress", "1.1.1.1:123");
            const char *lan = sj_get_str(el, "ipAddressLan", "1.1.1.1:123");
            char ext_ip[64];
            ip_only(ext, ext_ip, sizeof(ext_ip));
            sp_log("mm: opponent ipAddress %s ipAddressLan %s", ext, lan);
            if (strcmp(ext_ip, local_ext) != 0 || !lan[0]) copy_str(m->remote_addr, sizeof(m->remote_addr), ext);
            else copy_str(m->remote_addr, sizeof(m->remote_addr), lan);
            copy_str(m->remote_name, sizeof(m->remote_name), sj_get_str(el, "displayName", ""));
            copy_str(m->remote_code, sizeof(m->remote_code), sj_get_str(el, "connectCode", ""));
            copy_str(m->remote_uid, sizeof(m->remote_uid), sj_get_str(el, "uid", ""));
            break; /* 1v1 */
        }
    }
    m->is_host = sj_get_bool(resp, "isHost", 0);
    const sj_node *stages = sj_get(resp, "stages");
    if (stages && stages->type == SJ_ARRAY)
        for (const sj_node *s = stages->child; s && m->stage_count < (int)sizeof(m->stages); s = s->next)
            if (s->type == SJ_NUMBER) m->stages[m->stage_count++] = (uint8_t)s->number;
    if (!m->stage_count) {
        static const uint8_t defaults[] = {0x3, 0x8, 0x1C, 0x1F, 0x20, 0x2};
        m->stage_count = m->player_count == 2 ? 6 : 5;
        memcpy(m->stages, defaults, (size_t)m->stage_count);
    }
    m->items = (uint32_t)sj_get_num(resp, "items", 0);
    if (m->player_count != 2 || m->local_index < 0 || !m->remote_addr[0]) {
        sp_log("mm: unsupported match (%d players, local index %d)", m->player_count, m->local_index);
        return -1;
    }
    sp_log("mm: match %s: local port %d, decider %d, opponent '%s' (%s) at %s", m->match_id, m->local_index + 1, m->is_host,
           m->remote_name, m->remote_code, m->remote_addr);
    return 0;
}

/* ---- lifecycle (lock held) ---- */

void slippi_mm_start(void)
{
    g_slippi.mm_state = MM_START;
    slippi_set_status(SLIPPI_STATUS_SEARCHING);
}

void slippi_mm_close(void)
{
    if (job.live) job.cancel = 1;
    if (g_slippi.mm_state != MM_ERROR) g_slippi.mm_state = MM_NONE;
}

/* Lock not held: the worker may need it to finish. */
void slippi_mm_join(void)
{
    if (!job.live) return;
    job.cancel = 1;
    sp_worker_join();
    job.live = 0;
}

static void begin(void)
{
    slippi_state *g = &g_slippi;
    if (slippi_create_host() != 0) { mm_fail("Cannot open a connection. Check your Wi-Fi"); return; }
    g->host->intercept = on_datagram;
    memset(&job, 0, sizeof(job));
    memset(&stun, 0, sizeof(stun));
    memcpy(job.search_code, g->search_code_sjis, sizeof(job.search_code));
    job.search_code_len = g->search_code_len;
    job.local_port = g->host_port;
    g->mm_state = MM_RUNNING;
    g->mm_last_log_us = sp_time_us();
    sp_log("mm: looking for %s through %s", g->search_code, g->cfg.mm_url);
    if (sp_worker_start(worker_main, NULL) != 0) { mm_fail("Failed to create mm client"); return; }
    job.live = 1;
}

void slippi_mm_tick(void)
{
    slippi_state *g = &g_slippi;
    uint64_t now = sp_time_us();
    if (g->mm_state != MM_START && g->mm_state != MM_RUNNING) return;
    if (job.live && job.done) { sp_worker_join(); job.live = 0; }
    if (g->mm_state == MM_START) {
        if (!job.live) begin();     /* else a session that was called off is still ending */
        return;
    }
    if (job.live) {
        if (stun.server.host && now - stun.keepalive_us >= STUN_KEEPALIVE_MS * 1000ull) {
            uint8_t id[12];         /* keeps the router's mapping; nobody waits for the answer */
            stun.keepalive_us = now;
            random_bytes(id, sizeof(id));
            stun_send(&stun.server, id);
        }
        if (now - g->mm_last_log_us > 10000000ull) { g->mm_last_log_us = now; sp_log("mm: still waiting for %s", g->search_code); }
        return;
    }
    if (!job.matched) { mm_fail(job.error[0] ? job.error : "Lost connection to the mm server"); return; }
    sj_node *msg = sj_parse(job.message, (size_t)job.message_len);
    int ok = msg && ingest_ticket(msg) == 0;
    sj_free(msg);
    if (!ok) { mm_fail("Unsupported match from the mm server"); return; }
    g->mm_state = MM_DONE;
    slippi_p2p_start();
}
