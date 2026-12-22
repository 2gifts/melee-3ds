#ifndef MP_NAME_ENTRY_QUEUE_H
#define MP_NAME_ENTRY_QUEUE_H
#include "name_entry_state.h"
/* Touches on the name entry's keyboard, in order, until the engine reads
 * them: it takes one per read, and none while the menus ignore input (up to
 * 20 frames), so quick taps have to wait. Taps past a full queue are dropped. */
enum { MP_NAME_QUEUE = 8 };
typedef struct { int request[MP_NAME_QUEUE]; unsigned first, count; } MPNameEntryQueue;
static inline void mp_name_queue_clear(MPNameEntryQueue* q) { q->first = q->count = 0; }
static inline void mp_name_queue_push(MPNameEntryQueue* q, int request) {
    if (request == MP_NAME_REQUEST_NONE || q->count == MP_NAME_QUEUE) return;
    q->request[(q->first + q->count++) % MP_NAME_QUEUE] = request;
}
static inline int mp_name_queue_take(MPNameEntryQueue* q) {
    int request;
    if (!q->count) return MP_NAME_REQUEST_NONE;
    request = q->request[q->first];
    q->first = (q->first + 1) % MP_NAME_QUEUE;
    --q->count;
    return request;
}
#endif
