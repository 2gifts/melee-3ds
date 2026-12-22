/* Changing one setting in config.ini's text (plain C: tests/slippi_settings_tests.c). */
#ifndef SLIPPI_CONFIG_TEXT_H
#define SLIPPI_CONFIG_TEXT_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Whether a line sets key: blanks around the key are allowed, as in
 * slippi_config_load. */
static inline int slippi_config_line_sets(const char *line, size_t len, const char *key)
{
    size_t klen = strlen(key), i = 0;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
    if (len - i <= klen || memcmp(line + i, key, klen) != 0) return 0;
    i += klen;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
    return i < len && line[i] == '=';
}

/* The text with every key= line set to value (added at the end when there is
 * none) and every other byte kept. malloc'd, *out_size bytes; NULL when out
 * of memory. */
static inline char *slippi_config_text_set(const char *text, size_t size, const char *key, int value, size_t *out_size)
{
    size_t i, n = 0, lines = 1, room;
    int found = 0, crlf = 0;
    char *out;
    for (i = 0; i < size; i++) lines += text[i] == '\n';
    room = strlen(key) + 16;   /* with "=-2147483648\r\n" and the end */
    out = malloc(size + (lines + 1) * room);
    if (!out) return NULL;
    for (i = 0; i < size;) {
        const char *line = text + i, *end = memchr(line, '\n', size - i);
        size_t len = end ? (size_t) (end - line) : size - i, whole = len + (end != NULL);
        int cr = len > 0 && line[len - 1] == '\r';
        if (end) crlf = cr;
        if (slippi_config_line_sets(line, len, key)) {
            n += (size_t) snprintf(out + n, room, "%s=%d%s%s", key, value, cr ? "\r" : "", end ? "\n" : "");
            found = 1;
        } else {
            memcpy(out + n, line, whole);
            n += whole;
        }
        i += whole;
    }
    if (!found) {
        const char *eol = crlf ? "\r\n" : "\n";
        if (n && out[n - 1] != '\n') n += (size_t) snprintf(out + n, room, "%s", eol);
        n += (size_t) snprintf(out + n, room, "%s=%d%s", key, value, eol);
    }
    *out_size = n;
    return out;
}
#endif
