/* A per-type memo for facts the value walk derives from type metadata alone.
 *
 * The walk around every guest swift_dynamicCast (m27_swift_dyncast_before /
 * _after) re-derives the same per-type facts for every value: resolving an
 * enum's payload types through swift_getTypeByMangledNameInContext2 was most
 * of its cost (WindowManager on m27pc spent ~1/3 of its main thread there,
 * every Core Animation commit). Swift type metadata is never freed, so a
 * metadata pointer names the same type for the life of the process.
 *
 * Lock-free: each slot holds a pointer to a record whose first word is its
 * type, published once with a compare-and-swap and never changed or freed.
 * Readers check the record's type, so a lost race or a full table only means
 * the fact is derived again. No locks, so nothing to reset in a fork child.
 * Callers store only facts that cannot change (a successful resolution, or a
 * structural refusal), never a failure that may be transient. */
#ifndef M27_SV_TYPE_MEMO_H
#define M27_SV_TYPE_MEMO_H
#include <stdatomic.h>
#include <stdint.h>

enum { M27_SV_MEMO_SLOTS = 8192, M27_SV_MEMO_PROBES = 32 };
typedef struct { _Atomic(void *) slot[M27_SV_MEMO_SLOTS]; } m27_sv_memo;

static inline unsigned m27_sv_memo_hash(const void *type)
{
    uint64_t h = (uint64_t)(uintptr_t)type >> 3;
    h *= 0x9e3779b97f4a7c15ull;
    return (unsigned)(h >> 40) & (M27_SV_MEMO_SLOTS - 1);
}

/* The record stored for TYPE, or NULL. */
static inline void *m27_sv_memo_find(m27_sv_memo *m, const void *type)
{
    unsigned h = m27_sv_memo_hash(type);
    for (unsigned i = 0; i < M27_SV_MEMO_PROBES; ++i) {
        void *r = atomic_load_explicit(&m->slot[(h + i) & (M27_SV_MEMO_SLOTS - 1)], memory_order_acquire);
        if (!r) return NULL;
        if (*(const void *const *)r == type) return r;
    }
    return NULL;
}

/* Publish RECORD (its first word TYPE). Returns the record now stored for
 * TYPE (RECORD, or another thread's), or NULL when the probe window is full:
 * the caller then keeps (or frees) its own. */
static inline void *m27_sv_memo_add(m27_sv_memo *m, const void *type, void *record)
{
    unsigned h = m27_sv_memo_hash(type);
    for (unsigned i = 0; i < M27_SV_MEMO_PROBES; ++i) {
        _Atomic(void *) *s = &m->slot[(h + i) & (M27_SV_MEMO_SLOTS - 1)];
        void *expected = NULL;
        if (atomic_compare_exchange_strong_explicit(s, &expected, record, memory_order_acq_rel, memory_order_acquire))
            return record;
        if (*(const void *const *)expected == type) return expected;
    }
    return NULL;
}
#endif
