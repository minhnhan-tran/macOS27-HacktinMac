/* The narrow-result tables: narrowret_gen.inc (generated) and narrowret_extra.inc (hand-maintained) must each
 * be strictly sorted (interpose.c binary-searches them), use only the kinds m27_narrowret_extend knows, and
 * never both list a symbol; plus the extension that fixes _ISProcessIsRoot (Mach-O __ISProcessIsRoot)'s dirty upper bits. */
#include "m27/gen_stamp.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { const char *name; char kind; } narrowret_ent;
static const narrowret_ent gen[] = {
#include "narrowret_gen.inc"
};
static const narrowret_ent extra[] = {
#include "narrowret_extra.inc"
};
#define N(a) (sizeof a / sizeof *a)

static int passes, fails;
#define CHECK(c, ...) do { if (c) passes++; else { fails++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* same as m27_narrowret_extend (include/m27/runtime.h), kept here so the test needs no runtime headers */
static uint64_t extend(uint64_t v, char kind)
{
    switch (kind) {
    case 'B': case 'C': return (uint8_t)v;
    case 'c': return (uint32_t)(int32_t)(int8_t)v;
    case 's': return (uint32_t)(int32_t)(int16_t)v;
    case 'S': return (uint16_t)v;
    default: return v;
    }
}

static char find(const narrowret_ent *t, size_t n, const char *name)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strcmp(name, t[mid].name);
        if (!r) return t[mid].kind;
        if (r < 0) hi = mid; else lo = mid + 1;
    }
    return 0;
}

static void table(const char *what, const narrowret_ent *t, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        CHECK(t[i].name[0] == '_' && t[i].name[1], "%s[%zu] %s: not a Mach-O C symbol name", what, i, t[i].name);
        CHECK(t[i].kind && strchr("BcCsS", t[i].kind), "%s[%zu] %s: kind %c", what, i, t[i].name, t[i].kind);
        if (i) CHECK(strcmp(t[i - 1].name, t[i].name) < 0, "%s: %s then %s (not strictly sorted)", what, t[i - 1].name, t[i].name);
    }
}

int main(void)
{
    table("narrowret_gen.inc", gen, N(gen));
    table("narrowret_extra.inc", extra, N(extra));
    for (size_t i = 0; i < N(extra); i++)
        CHECK(!find(gen, N(gen), extra[i].name), "%s is in both tables", extra[i].name);
    CHECK(find(extra, N(extra), "__ISProcessIsRoot") == 'B', "__ISProcessIsRoot (C _ISProcessIsRoot) is not a bool result");
    CHECK(find(gen, N(gen), "_xpc_equal") == 'B', "generated table lookup broken");
    /* x86_64 _ISProcessIsRoot for uid 501 in an initialized session: eax 0x8000 (false), 0x8001 (true) */
    CHECK(extend(0x8000, 'B') == 0 && extend(0x8001, 'B') == 1, "bool extension");
    CHECK(extend(0xffffff80, 'c') == 0xffffff80 && extend(0x1234ff80, 'C') == 0x80, "char extension");
    CHECK(extend(0x12348000, 's') == 0xffff8000 && extend(0x12348000, 'S') == 0x8000, "short extension");
    printf("narrowret: %d passed, %d failed (%zu generated, %zu hand-maintained)\n", passes, fails, N(gen), N(extra));
    return fails != 0;
}