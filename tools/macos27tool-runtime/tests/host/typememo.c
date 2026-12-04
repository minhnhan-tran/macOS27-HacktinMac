/* TypeMemo.h: the lock-free per-type memo the Swift value walk keeps for
 * metadata-derived facts (enum payloads, resilient String enums). Racing
 * threads must agree on one record per type, a full probe window must refuse
 * cleanly, and a lookup must never return another type's record. */
#include "../../src/swiftvalue/TypeMemo.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { const void *type; unsigned long value; } rec;
static m27_sv_memo memo;
enum { THREADS = 8, TYPES = 3000 };
static char types[TYPES][16];
static int failures;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL: " __VA_ARGS__); fputc('\n', stderr); ++failures; } } while (0)

static void *racer(void *arg)
{
    unsigned long id = (unsigned long)arg;
    for (unsigned t = 0; t < TYPES; ++t) {
        unsigned k = (t * 7 + (unsigned)id * 13) % TYPES;
        const rec *known = m27_sv_memo_find(&memo, types[k]);
        if (known) { CHECK(known->type == types[k] && known->value == k, "find returned a foreign record"); continue; }
        rec *r = malloc(sizeof *r); r->type = types[k]; r->value = k;
        const rec *stored = m27_sv_memo_add(&memo, types[k], r);
        CHECK(stored && stored->type == types[k] && stored->value == k, "add returned a foreign record");
        if (stored != r) free(r);
    }
    return NULL;
}

int main(void)
{
    pthread_t th[THREADS];
    for (unsigned long i = 0; i < THREADS; ++i) pthread_create(&th[i], NULL, racer, (void *)i);
    for (unsigned i = 0; i < THREADS; ++i) pthread_join(th[i], NULL);
    unsigned found = 0;
    for (unsigned k = 0; k < TYPES; ++k) {
        const rec *r = m27_sv_memo_find(&memo, types[k]);
        if (r) { ++found; CHECK(r->type == types[k] && r->value == k, "record %u", k); }
    }
    CHECK(found == TYPES, "%u of %u types memoized", found, (unsigned)TYPES);
    /* One record per type: a second add of the same type returns the first. */
    rec dup = {types[0], 0};
    CHECK(m27_sv_memo_add(&memo, types[0], &dup) != &dup, "duplicate add replaced the record");

    /* A full probe window refuses: every key below collides into one window. */
    static m27_sv_memo small;
    unsigned want = m27_sv_memo_hash(types[0]), placed = 0, refused = 0;
    static rec many[64];
    /* The memo only compares type pointers, never reads them: synthetic ones. */
    for (uintptr_t i = 1; i < (1u << 28) && placed + refused < M27_SV_MEMO_PROBES + 4; ++i) {
        const void *t = (const void *)(i << 3);
        if (m27_sv_memo_hash(t) != want) continue;
        rec *r = &many[placed + refused]; r->type = t; r->value = i;
        if (m27_sv_memo_add(&small, t, r) == r) ++placed; else ++refused;
    }
    CHECK(placed == M27_SV_MEMO_PROBES, "placed %u in one window", placed);
    CHECK(refused == 4, "refused %u past the window", refused);
    for (unsigned i = placed; i < placed + refused; ++i)
        CHECK(m27_sv_memo_find(&small, many[i].type) == NULL, "refused type found");

    if (failures) return 1;
    printf("typememo: ok (%u types, %d threads, window %d)\n", (unsigned)TYPES, THREADS, M27_SV_MEMO_PROBES);
    return 0;
}
