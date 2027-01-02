/* Matchmaking messages (see slippi_mm_msg.h). */
#include "slippi_mm_msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int slippi_mm_parse_url(const char *text, slippi_mm_url *out)
{
    memset(out, 0, sizeof(*out));
    if (!strncmp(text, "wss://", 6)) { out->secure = 1; text += 6; }
    else if (!strncmp(text, "ws://", 5)) text += 5;
    else return -1;
    size_t n = strcspn(text, ":/");
    if (!n || n >= sizeof(out->host)) return -1;
    memcpy(out->host, text, n);
    text += n;
    out->port = out->secure ? 443 : 80;
    if (*text == ':') {
        char *end;
        long port = strtol(text + 1, &end, 10);
        if (end == text + 1 || port <= 0 || port > 65535 || (*end && *end != '/')) return -1;
        out->port = (int)port;
        text = end;
    }
    if (!*text) text = "/";
    if (strlen(text) >= sizeof(out->path) || strpbrk(text, " \r\n")) return -1;
    strcpy(out->path, text);
    return 0;
}

int slippi_mm_is_real(const char *url)
{
    slippi_mm_url u;
    if (slippi_mm_parse_url(url, &u) != 0) return 0;
    size_t n = strlen(u.host);
    for (size_t i = 0; i < n; ++i) if (u.host[i] >= 'A' && u.host[i] <= 'Z') u.host[i] = (char)(u.host[i] + 32);
    if (n && u.host[n - 1] == '.') u.host[--n] = '\0';
    return !strcmp(u.host, "slippi.gg") || (n > 10 && !strcmp(u.host + n - 10, ".slippi.gg"));
}

static void candidate(sj_buf *b, const char *ip, int port, const char *type)
{
    int f = 1;
    sj_raw(b, "{");
    sj_key(b, "ip", &f); sj_string(b, ip);
    sj_key(b, "port", &f); sj_int(b, port);
    sj_key(b, "type", &f); sj_string(b, type);
    sj_raw(b, "}");
}

/* The members in the order Slippi's own client writes them. */
void slippi_mm_build_join(sj_buf *b, const slippi_mm_join_info *j)
{
    int f = 1, in = 1, mapped = j->stun->answers > 0, port = mapped ? j->stun->port[0] : j->local_port;
    char ip[20], lan[48] = "";
    sj_raw(b, "{");
    sj_key(b, "type", &f); sj_string(b, "join");
    sj_key(b, "user", &f);
    sj_raw(b, "{");
    sj_key(b, "uid", &in); sj_string(b, j->uid);
    sj_key(b, "playKey", &in); sj_string(b, j->play_key);
    sj_key(b, "connectCode", &in); sj_string(b, j->connect_code);
    sj_key(b, "displayName", &in); sj_string(b, j->display_name);
    sj_raw(b, "}");
    sj_key(b, "search", &f);
    in = 1;
    sj_raw(b, "{");
    sj_key(b, "mode", &in); sj_int(b, 2);   /* Direct */
    sj_key(b, "connectCode", &in);
    sj_raw(b, "[");
    for (int i = 0; i < j->search_code_len; ++i) { if (i) sj_raw(b, ","); sj_int(b, j->search_code[i]); }
    sj_raw(b, "]}");
    sj_key(b, "appVersion", &f); sj_string(b, j->app_version);
    /* Where the opponent sends: the port STUN saw, when a server answered. */
    sj_key(b, "port", &f); sj_int(b, port);
    if (j->lan_ip[0]) snprintf(lan, sizeof(lan), "%s:%u", j->lan_ip, j->local_port);
    sj_key(b, "ipAddressLan", &f); sj_string(b, lan);
    if (mapped || lan[0]) {
        sj_key(b, "candidates", &f);
        sj_raw(b, "[");
        if (mapped) {
            const uint8_t *a = j->stun->ip[0];
            snprintf(ip, sizeof(ip), "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
            candidate(b, ip, port, "srflx");
        }
        if (lan[0]) {
            if (mapped) sj_raw(b, ",");
            candidate(b, j->lan_ip, j->local_port, "host");
        }
        sj_raw(b, "]");
    }
    sj_key(b, "natType", &f); sj_string(b, slippi_stun_nat_type(j->stun));
    sj_raw(b, "}");
}

void slippi_mm_build_resume(sj_buf *b, const char *ticket_id, const char *token)
{
    int f = 1;
    sj_raw(b, "{");
    sj_key(b, "type", &f); sj_string(b, "resume");
    sj_key(b, "ticketId", &f); sj_string(b, ticket_id);
    sj_key(b, "token", &f); sj_string(b, token);
    sj_raw(b, "}");
}

slippi_mm_kind slippi_mm_message_kind(const sj_node *msg)
{
    const char *type = sj_get_str(msg, "type", "");
    if (!strcmp(type, "joined")) return SLIPPI_MM_JOINED;
    if (!strcmp(type, "status")) return SLIPPI_MM_STATUS;
    if (!strcmp(type, "match")) return SLIPPI_MM_MATCH;
    if (!strcmp(type, "error")) return SLIPPI_MM_ERROR;
    return SLIPPI_MM_OTHER;
}
