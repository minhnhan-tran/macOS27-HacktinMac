/*
 * m27 — interposers: native functions whose arm64 and x86_64 ABIs differ
 * in ways a generic register mapping cannot bridge.
 *
 *  - Variadics. Apple arm64 passes every variadic argument on the stack in
 *    8-byte slots. An x86_64 va_list whose register save areas are marked
 *    exhausted (gp_offset=48, fp_offset=176) reads the overflow area in
 *    exactly that layout, so `printf(fmt, ...)` becomes `vprintf(fmt, va)`
 *    with overflow_arg_area = guest sp. Guest `va_list` (a plain pointer)
 *    passed to v* functions is converted the same way.
 *  - setjmp/longjmp: must capture guest registers, not the host's; a
 *    longjmp to an enclosing segment re-enters it (unwind.c).
 *  - _Unwind_Resume: a guest cleanup pad finished; the guest unwind goes on
 *    with the next guest frame (unwind.c).
 *  - Special-ABI helpers (__chkstk_darwin, TLV thunks).
 *  - Native functions the register bridge cannot call exactly, by the
 *    generated tables: narrow (bool/char/short) results, which Apple arm64
 *    has the callee extend to 32 bits (narrowret_gen.inc); arm64 stack
 *    arguments packed at their natural size where SysV uses 8-byte slots
 *    (stackargs_gen.inc); aggregates by value (sigdb_gen.inc). These keep
 *    their native address: they are one source of the bridge's plans
 *    (m27_tables_plan, src/bridge.c), which the generic native-call path
 *    looks up.
 */
#include "m27/runtime.h"
#include "m27/logd.h"
#include "m27/gen_stamp.h"
#include "m27/bridge.h"
#include "m27/vafmt.h"
#include <crt_externs.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

typedef struct {
    unsigned int gp_offset;
    unsigned int fp_offset;
    void *overflow_arg_area;
    void *reg_save_area;
} x86_va_list[1];

static void make_va(x86_va_list va, uint64_t guest_ptr)
{
    va->gp_offset = 48;
    va->fp_offset = 176;
    va->overflow_arg_area = (void *)(uintptr_t)guest_ptr;
    va->reg_save_area = NULL;
}

/* ---- variadic -> v-variant */

typedef struct {
    const char *name;     /* imported symbol (with leading underscore) */
    const char *vname;    /* native v-function */
    int nfixed;           /* integer/pointer fixed arguments */
    int nprefix;          /* zero arguments inserted before the fixed ones (e.g. NULL handle) */
} vararg_map;

static const vararg_map varargs[] = {
    {"_printf", "vprintf", 1},       {"_fprintf", "vfprintf", 2},     {"_sprintf", "vsprintf", 2},
    {"_snprintf", "vsnprintf", 3},   {"_asprintf", "vasprintf", 2},   {"_dprintf", "vdprintf", 2},
    {"_scanf", "vscanf", 1},         {"_fscanf", "vfscanf", 2},       {"_sscanf", "vsscanf", 2},
    {"_syslog", "vsyslog", 2},       {"_err", "verr", 2},             {"_errx", "verrx", 2},
    {"_warn", "vwarn", 1},           {"_warnx", "vwarnx", 1},         {"_printf_l", "vprintf_l", 2},
    {"_fprintf_l", "vfprintf_l", 3}, {"_snprintf_l", "vsnprintf_l", 4}, {"_asprintf_l", "vasprintf_l", 3},
    {"_sprintf_l", "vsprintf_l", 3}, {"_wprintf", "vwprintf", 1},     {"_fwprintf", "vfwprintf", 2},
    {"_swprintf", "vswprintf", 3},
    {"___sprintf_chk", "__vsprintf_chk", 4}, {"___snprintf_chk", "__vsnprintf_chk", 5},
    {"_NSLog", "NSLogv", 1},         {"_CFStringCreateWithFormat", "CFStringCreateWithFormatAndArguments", 3},
    /* libxo (FreeBSD-derived tools: wc, ls, df, ps, netstat, ...) */
    {"_xo_emit", "xo_emit_hv", 1, 1}, {"_xo_emit_h", "xo_emit_hv", 2, 0},
    {"_xo_emit_f", "xo_emit_hvf", 2, 1}, {"_xo_emit_hf", "xo_emit_hvf", 3, 0},
    {"_xo_error", "xo_error_hv", 1, 1}, {"_xo_error_h", "xo_error_hv", 2, 0},
    {"_xo_attr", "xo_attr_hv", 2, 1}, {"_xo_attr_h", "xo_attr_hv", 3, 0},
    {"_xo_emit_field", "xo_emit_field_hv", 4, 1}, {"_xo_emit_field_h", "xo_emit_field_hv", 5, 0},
#include "varargs_gen.inc"
};

/* v-functions taking a guest va_list: index of the va_list argument */
typedef struct { const char *name; int va_index; } vlist_map;
static const vlist_map vlists[] = {
    {"_vprintf", 1}, {"_vfprintf", 2}, {"_vsprintf", 2}, {"_vsnprintf", 3}, {"_vasprintf", 2}, {"_vdprintf", 2},
    {"_vscanf", 1}, {"_vfscanf", 2}, {"_vsscanf", 2}, {"_vsyslog", 2}, {"_verr", 2}, {"_verrx", 2}, {"_vwarn", 1},
    {"_vwarnx", 1}, {"_vprintf_l", 2}, {"_vfprintf_l", 3}, {"_vsnprintf_l", 4}, {"_vasprintf_l", 3},
    {"_vsprintf_l", 3}, {"_vwprintf", 1}, {"_vfwprintf", 2}, {"_vswprintf", 3}, {"___vsprintf_chk", 4},
    {"___vsnprintf_chk", 5}, {"_NSLogv", 1}, {"_CFStringCreateWithFormatAndArguments", 3},
    /* libsystem_trace SPI: void os_log_with_args(os_log_t, os_log_type_t, const char *fmt, va_list,
     * void *ret_addr) */
    {"_os_log_with_args", 3},
    /* libswiftos SPI, what the os overlay's os_log() and os_signpost() call (arguments read from the
     * arm64e code; tests/guest/oslog.sh checks the x86_64 side):
     * void _swift_os_log(dso, ra, os_log_t, os_log_type_t, const char *fmt, va_list);
     * void _swift_os_signpost_with_format(dso, ra, os_log_t, os_signpost_type_t, const char *name,
     * os_signpost_id_t, const char *fmt, va_list). Guest code calls them with an arm64 va_list from its
     * own va_start or an inlined withVaList (src/valist_builder.c). */
    {"__swift_os_log", 5}, {"__swift_os_signpost_with_format", 7},
    /* libsystem_platform private SPI (launchd's early console log) */
    {"__simple_vsnprintf", 3}, {"__simple_vsprintf", 2}, {"__simple_vdprintf", 2}, {"__simple_vesprintf", 3},
    /* CoreUtils (private, so not in vlist_gen.inc, which comes from SDK declarations): every export whose
     * argument register reaches the va_list of PrintFCoreVAList (2) or of a function reading it in place,
     * by register flow in the arm64e code; all of them only in CoreUtils in the 26B131 x86_64 cache.
     * tests/guest/cuvalist.sh. The code-derived rows of vlist_gen.inc agree (23 from both slices, 2 from
     * x86_64 only; VSNScanF, a scanf consumer, is not derivable there) and leave these names out. */
    {"_CFAppendPrintV", 2}, {"_CFCreateV", 2}, {"_CFPropertyListCreateFormattedVAList", 3}, {"_CFStringAppendV", 2},
    {"_CFStringCreateV", 2}, {"_CUAppendV", 3}, {"_CUFatalErrorV", 2}, {"_FatalErrorV", 1}, {"_LogCategoryReplaceV", 2},
    {"_LogPrintV", 4}, {"_NSAppendPrintV", 2}, {"_NSAppendPrintV_safe", 2}, {"_NSErrorNestedV", 4},
    {"_NSErrorNestedV_safe", 4}, {"_NSErrorV", 3}, {"_NSErrorV_safe", 3}, {"_NSPrintV", 1}, {"_NSPrintV_safe", 1},
    {"_PrintFCoreVAList", 2}, {"_TULogV", 4}, {"_VASPrintF", 2}, {"_VCPrintF", 3}, {"_VFPrintF", 2},
    {"_VFPrintF_safe", 2}, {"_VSNPrintF", 3}, {"_VSNScanF", 3},
#include "vlist_gen.inc"
};

typedef uint64_t (*fn6)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

/* The SDK format attribute of a table entry (fmtattr_gen.inc), when it agrees with the table: the format
 * among the fixed arguments, and the variadic arguments (first >= 0) or a va_list (first == -1) after
 * it. Looked up once per entry. */
static const m27_fmtattr *entry_fmt(const m27_fmtattr **cache, const char *name, int nfixed, bool vlist)
{
    const m27_fmtattr *a = __atomic_load_n(cache, __ATOMIC_ACQUIRE);
    if (a) return a->kind ? a : NULL;
    static const m27_fmtattr none = {0};
    a = m27_fmtattr_func(name);
    if (a && (a->fmt >= nfixed || (vlist ? a->first != -1 : a->first != nfixed))) {
        M27_LOG(1, "%s: format attribute (%d, %d) does not fit %d fixed arguments; format not used\n",
                                 name, a->fmt, a->first, nfixed);
        a = NULL;
    }
    __atomic_store_n(cache, a ? a : &none, __ATOMIC_RELEASE);
    return a;
}

void m27_sysv_call(uint64_t fn, const uint64_t gpr[6], const uint8_t xmm[8][16], const uint64_t *stack, uint64_t nstack,
                   uint64_t out[6]);

/* fn(prefix zeros..., fixed..., va_list, [registers after the fixed ones when `tail`]);
 * argument `fi` (if >= 0) replaced by `fv`. Arguments past the sixth (x6, x7: a va_list at index 6 or 7)
 * go in SysV stack slots, where an x86_64 caller puts them. */
static void call_with_va(m27_thread *t, void *fn, int nfixed, int nprefix, uint64_t va_source, bool tail, int fi, uint64_t fv)
{
    m27_cpu *c = &t->cpu;
    int nargs = nfixed + nprefix + 1;
    if (nargs > 8) {   /* the tables guarantee this: the fixed arguments come from x0-x7 */
        M27_LOG(0, "va_list bridge with %d fixed arguments is not supported\n", nfixed + nprefix);
        abort();
    }
    x86_va_list va;
    make_va(va, va_source);
    uint64_t a[8] = {0};
    for (int k = 0; k < nfixed; k++) a[k + nprefix] = k == fi ? fv : c->x[k];
    a[nfixed + nprefix] = (uint64_t)(uintptr_t)va;
    if (nargs <= 6) {
        if (tail) for (int k = nfixed + 1; k < 6; k++) a[k] = c->x[k];
        c->x[0] = ((fn6)fn)(a[0], a[1], a[2], a[3], a[4], a[5]);
        return;
    }
    if (tail) for (; nargs < 8; nargs++) a[nargs] = c->x[nargs];
    uint64_t out[6] = {0};
    uint8_t xmm[8][16];
    memset(xmm, 0, sizeof xmm);
    m27_sysv_call((uint64_t)(uintptr_t)fn, a, (const uint8_t (*)[16])xmm, a + 6, (uint64_t)(nargs - 6), out);
    c->x[0] = out[0];
}

static void trap_vararg(m27_thread *t, uint64_t idx)
{
    const vararg_map *m = &varargs[idx];
    static void *cache[sizeof varargs / sizeof *varargs];
    static const m27_fmtattr *fcache[sizeof varargs / sizeof *varargs];
    if (!cache[idx]) cache[idx] = dlsym(RTLD_DEFAULT, m->vname);
    if (!cache[idx]) { M27_LOG(0, "no native %s for %s\n", m->vname, m->name); abort(); }
    const m27_fmtattr *fa = m->nprefix ? NULL : entry_fmt(&fcache[idx], m->name, m->nfixed, false);
    m27_fmtfix fx = {0};
    uint64_t fv = fa ? m27_fmt_fix(fa->kind, t->cpu.x[fa->fmt], &fx) : 0;
    call_with_va(t, cache[idx], m->nfixed, m->nprefix, t->cpu.x[31], false, fa ? fa->fmt : -1, fv);
    m27_fmt_done(&fx);
}

static void trap_vlist(m27_thread *t, uint64_t idx)
{
    const vlist_map *m = &vlists[idx];
    static void *cache[sizeof vlists / sizeof *vlists];
    static const m27_fmtattr *fcache[sizeof vlists / sizeof *vlists];
    if (!cache[idx]) cache[idx] = dlsym(RTLD_DEFAULT, m->name + 1);
    if (!cache[idx]) { M27_LOG(0, "native %s not found\n", m->name + 1); abort(); }
    const m27_fmtattr *fa = entry_fmt(&fcache[idx], m->name, m->va_index, true);
    m27_fmtfix fx = {0};
    uint64_t fv = fa ? m27_fmt_fix(fa->kind, t->cpu.x[fa->fmt], &fx) : 0;
    call_with_va(t, cache[idx], m->va_index, 0, t->cpu.x[m->va_index], true, fa ? fa->fmt : -1, fv);
    m27_fmt_done(&fx);
}

/* variadics whose extra arguments are integers: pass N stack slots */
typedef struct { const char *name; int nfixed; int nextra; } intvar_map;
static const intvar_map intvars[] = {
    {"_open", 2, 1}, {"_openat", 3, 1}, {"_fcntl", 2, 1}, {"_ioctl", 2, 1}, {"_sem_open", 2, 2},
    {"_open$NOCANCEL", 2, 1}, {"_fcntl$NOCANCEL", 2, 1}, {"_openat$NOCANCEL", 3, 1}, {"_shm_open", 2, 1},
    {"_mq_open", 2, 2}, {"_syscall", 1, 8}, {"___open", 2, 1},
};

static void trap_intvar(m27_thread *t, uint64_t idx)
{
    const intvar_map *m = &intvars[idx];
    static void *cache[sizeof intvars / sizeof *intvars];
    if (!cache[idx]) cache[idx] = dlsym(RTLD_DEFAULT, m->name + 1);
    if (!cache[idx]) { M27_LOG(0, "native %s not found\n", m->name + 1); abort(); }
    m27_cpu *c = &t->cpu;
    uint64_t a[9] = {0};
    for (int k = 0; k < m->nfixed; k++) a[k] = c->x[k];
    const uint64_t *sp = (const uint64_t *)(uintptr_t)c->x[31];
    for (int k = 0; k < m->nextra; k++) a[m->nfixed + k] = sp[k];
    typedef uint64_t (*fn9)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    c->x[0] = ((fn9)cache[idx])(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]);
}

/* Generic variadics whose extra arguments are integers/pointers: x86_64
 * va_arg reads them in order from the remaining GPRs then the stack, so
 * passing the guest's 8-byte stack slots positionally is exact. */
typedef struct { const char *name; int nfixed; } gvar_map;
static const gvar_map gvars[] = {
    {"__os_log_simple", 7},
    {"_setproctitle", 1},
    /* libsandbox SPI: int sandbox_check(pid_t, const char *operation, int type, ...); the filter
     * argument(s) after `type` are a path, a name or an integer */
    {"_sandbox_check", 3},
#include "intvarargs_gen.inc"
};
#define GVAR_SLOTS 16
#define GVAR_FMT_SLOTS 64
static char gvar_narrow[sizeof gvars / sizeof *gvars];

/* A gvar whose SDK declaration has a format attribute: the format's conversions type the guest's
 * slots, so floating arguments reach the XMM registers SysV va_arg reads them from (W7). */
static bool gvar_typed(m27_thread *t, void *fn, const gvar_map *m, const m27_fmtattr *fa, char narrow)
{
    m27_cpu *c = &t->cpu;
    if (m->nfixed > 6) return false;
    m27_fmtfix fx = {0};
    uint64_t fv = m27_fmt_fix(fa->kind, c->x[fa->fmt], &fx);
    char ty[GVAR_FMT_SLOTS];
    int nt = m27_fmt_types(fa->kind == 'C' ? 'C' : fa->kind == 'w' ? 'w' : 'p', fv, ty, GVAR_FMT_SLOTS);
    if (nt < 0) { m27_fmt_done(&fx); __atomic_fetch_add(&m27_fmt_untyped, 1, __ATOMIC_RELAXED); return false; }
    uint64_t gpr[6] = {0}, stk[2 * GVAR_FMT_SLOTS + 2], out[6] = {0};
    uint8_t xmm[8][16];
    memset(xmm, 0, sizeof xmm);
    int gi = m->nfixed, xi = 0, ns = 0;
    for (int k = 0; k < gi; k++) gpr[k] = k == fa->fmt ? fv : c->x[k];
    const uint64_t *sp = (const uint64_t *)(uintptr_t)c->x[31];
    for (int k = 0; k < nt; k++) {
        uint64_t s = sp[k];
        if (ty[k] == 'd') {
            if (xi < 8) memcpy(xmm[xi++], &s, 8);
            else stk[ns++] = s;
        } else if (ty[k] == 'L') {     /* the format could not be copied: the x87 value, 16-aligned in memory */
            double d;
            long double ld;
            memcpy(&d, &s, 8);
            ld = d;
            ns += ns & 1;
            memset(&stk[ns], 0, 16);
            memcpy(&stk[ns], &ld, 10);
            ns += 2;
        } else if (gi < 6) gpr[gi++] = s;
        else stk[ns++] = s;
    }
    m27_sysv_call((uint64_t)(uintptr_t)fn, gpr, (const uint8_t (*)[16])xmm, stk, (uint64_t)ns, out);
    m27_fmt_done(&fx);
    c->x[0] = narrow ? m27_narrowret_extend(out[0], narrow) : out[0];
    c->x[1] = out[1];
    return true;
}

static void trap_gvar(m27_thread *t, uint64_t idx)
{
    const gvar_map *m = &gvars[idx];
    static void *cache[sizeof gvars / sizeof *gvars + 1];
    static const m27_fmtattr *fcache[sizeof gvars / sizeof *gvars];
    if (!cache[idx]) {
        const char *sym = m->name + 1;
        cache[idx] = dlsym(RTLD_DEFAULT, sym);
        if (!cache[idx]) { M27_LOG(0, "native %s not found\n", sym); abort(); }
    }
    const m27_fmtattr *fa = entry_fmt(&fcache[idx], m->name, m->nfixed, false);
    if (fa && fa->kind != 'o' && fa->kind != 's' && fa->kind != 'W' && gvar_typed(t, cache[idx], m, fa, gvar_narrow[idx])) return;
    m27_cpu *c = &t->cpu;
    uint64_t a[8 + GVAR_SLOTS] = {0};
    int nf = m->nfixed > 8 ? 8 : m->nfixed;
    for (int k = 0; k < nf; k++) a[k] = c->x[k];
    const uint64_t *sp = (const uint64_t *)(uintptr_t)c->x[31];
    for (int k = 0; k < GVAR_SLOTS; k++) a[nf + k] = sp[k];
    typedef uint64_t (*fnN)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    c->x[0] = ((fnN)cache[idx])(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], a[12],
                                a[13], a[14], a[15], a[16], a[17], a[18], a[19], a[20], a[21], a[22], a[23]);
    if (gvar_narrow[idx]) c->x[0] = m27_narrowret_extend(c->x[0], gvar_narrow[idx]);
}

/* C functions that pass/return aggregates by value: signature-driven call */
typedef struct { const char *name; const char *enc; } sigdb_ent;
#define AUDIT_TOKEN "{?=[8I]}"   /* audit_token_t: 32 bytes, by reference on arm64, on the stack on x86_64 */
static const sigdb_ent sigdb[] = {
    {"_audit_token_to_pid", "i" AUDIT_TOKEN}, {"_audit_token_to_pidversion", "i" AUDIT_TOKEN},
    {"_audit_token_to_asid", "i" AUDIT_TOKEN}, {"_audit_token_to_auid", "I" AUDIT_TOKEN},
    {"_audit_token_to_euid", "I" AUDIT_TOKEN}, {"_audit_token_to_ruid", "I" AUDIT_TOKEN},
    {"_audit_token_to_egid", "I" AUDIT_TOKEN}, {"_audit_token_to_rgid", "I" AUDIT_TOKEN},
    {"_audit_token_to_au32", "v" AUDIT_TOKEN "^I^I^I^I^I^i^i^v"},
    {"_SecTaskCreateWithAuditToken", "^v^v" AUDIT_TOKEN},
    /* Every other native function the 27.0 arm64-only userland imports that passes or returns an
     * aggregate by value whose AAPCS64 and SysV classifications differ -- dominated by audit_token_t
     * (32 bytes: by reference in a GP register on arm64, in the MEMORY class on the x86_64 stack),
     * so the plain register bridge shifts every argument and puts access-control checks on stack
     * garbage. Candidates are selected name-agnostically by a code-evidence class rule and typed
     * from the callees' code; the table is generated. Without it, mds crashes in
     * TCCAccessCheckAuditToken and launchd in sandbox_check_network. */
#include "aggspi_gen.inc"
#include "sigdb_gen.inc"
    {NULL, NULL}
};
/* CoreFoundation SPI: void CFLog(int32_t level, CFStringRef format, ...). No va_list variant is
 * exported, so format with CFStringCreateWithFormatAndArguments and log the result with "%@". */
/* _os_log_internal(dso, log, type, format, ...): libtrace resolves the format by its offset from dso, which
 * logd cannot do for a guest image. libm27_identity encodes the guest's variadic slots as the compiler's os_log
 * buffer and composes the message (src/oslog.c). */
static void trap_os_log_internal(m27_thread *t, uint64_t a)
{
    (void)a;
    static void (*vlog)(void *, void *, uint8_t, const char *, x86_va_list);
    if (!vlog) {
        vlog = (void (*)(void *, void *, uint8_t, const char *, x86_va_list))dlsym(RTLD_DEFAULT, "m27_identity_os_log_internal_v");
        if (!vlog) { M27_LOG(0, "_os_log_internal: libm27_identity not loaded\n"); abort(); }
    }
    m27_cpu *c = &t->cpu;
    x86_va_list va;
    make_va(va, c->x[31]);
    vlog((void *)(uintptr_t)c->x[0], (void *)(uintptr_t)c->x[1], (uint8_t)c->x[2], (const char *)(uintptr_t)c->x[3], va);
}

/* libsystem_trace SPI: void os_log_set_client_type(uint8_t type, uint32_t flags). It may be called only
 * while the process is still pristine: it calls _os_crash (ud2 on x86_64, brk on arm64) when the process is
 * threaded (pthread_is_threaded_np), dispatch is multithreaded, or libtrace has already initialized. A
 * natively started program calls it first thing in main. A guest's main runs after the native initializers
 * of the x86_64 libraries m27 binds it to (GSS.framework's starts libtrace in a process that is not a
 * platform binary, as m27 is) and after m27's own setup (the m27_bridge_stats and m27_nx_stats threads),
 * so the call cannot meet its contract here and would end the process. The guest's request is not
 * applied: the process keeps libtrace's default client type. */
extern void os_log_set_client_type(uint8_t type, uint32_t flags);
static void trap_os_log_client_type(m27_thread *t, uint64_t a)
{
    (void)a;
    if (m27_native_log_off()) {   /* logd: m27 kept off libsystem_trace, so the call is still in time */
        os_log_set_client_type((uint8_t)t->cpu.x[0], (uint32_t)t->cpu.x[1]);
        return;
    }
    static bool said;
    if (!said) {
        said = true;
        M27_LOG(1, "os_log_set_client_type(%u, %#x) not applied: native initializers and m27 ran before the guest's main\n",
                (unsigned)(uint8_t)t->cpu.x[0], (unsigned)(uint32_t)t->cpu.x[1]);
    }
}

typedef const void *cfref;
static cfref (*cf_fmt_args)(cfref alloc, cfref opts, cfref fmt, void *va);
static void (*cf_log)(int32_t level, cfref fmt, ...);
static void (*cf_release)(cfref);
static cfref cf_percent_at;
static pthread_once_t cf_once = PTHREAD_ONCE_INIT;

static void cflog_init(void)
{
    cfref (*with_cstr)(cfref, const char *, uint32_t) = (cfref (*)(cfref, const char *, uint32_t))dlsym(RTLD_DEFAULT, "CFStringCreateWithCString");
    cf_fmt_args = (cfref (*)(cfref, cfref, cfref, void *))dlsym(RTLD_DEFAULT, "CFStringCreateWithFormatAndArguments");
    cf_release = (void (*)(cfref))dlsym(RTLD_DEFAULT, "CFRelease");
    cf_log = (void (*)(int32_t, cfref, ...))dlsym(RTLD_DEFAULT, "CFLog");
    if (!cf_fmt_args || !with_cstr || !cf_release || !cf_log) { M27_LOG(0, "CFLog: CoreFoundation not loaded\n"); abort(); }
    cf_percent_at = with_cstr(NULL, "%@", 0x08000100 /* kCFStringEncodingUTF8 */);
}

static void trap_cflog(m27_thread *t, uint64_t a)
{
    (void)a;
    pthread_once(&cf_once, cflog_init);   /* every pointer set before any thread uses one */
    cfref (*fmt_args)(cfref, cfref, cfref, void *) = cf_fmt_args;
    void (*cflog)(int32_t, cfref, ...) = cf_log;
    void (*cfrelease)(cfref) = cf_release;
    cfref percent_at = cf_percent_at;
    m27_cpu *c = &t->cpu;
    x86_va_list va;
    make_va(va, c->x[31]);
    cfref msg = c->x[1] ? fmt_args(NULL, NULL, (cfref)(uintptr_t)c->x[1], (void *)va) : NULL;
    cflog((int32_t)c->x[0], percent_at, msg);
    if (msg) cfrelease(msg);
}

/* execl family: collect NULL-terminated variadic list into argv */
static void trap_execl(m27_thread *t, uint64_t kind)
{
    m27_cpu *c = &t->cpu;
    const uint64_t *sp = (const uint64_t *)(uintptr_t)c->x[31];
    /* arg0 in x1, the rest on the stack up to a NULL; execle's envp follows the NULL */
    size_t n = 0, k = 0;
    if (c->x[1]) { while (sp[n]) n++; k = n + 1; }
    const char **argv = malloc((n + 2) * sizeof *argv);
    if (!argv) { errno = ENOMEM; c->x[0] = (uint64_t)-1; return; }
    argv[0] = (const char *)(uintptr_t)c->x[1];
    for (size_t j = 0; j < n; j++) argv[j + 1] = (const char *)(uintptr_t)sp[j];
    argv[c->x[1] ? n + 1 : 0] = NULL;
    char *const *envp = kind == 1 ? (char *const *)(uintptr_t)sp[k] : NULL;
    const char *path = (const char *)(uintptr_t)c->x[0];
    int r = kind == 1 ? execve(path, (char *const *)argv, envp) : kind == 2 ? execvp(path, (char *const *)argv) : execv(path, (char *const *)argv);
    int e = errno;
    free(argv);
    errno = e;
    c->x[0] = (uint64_t)(int64_t)r;
}

/* vfork is fork. Native vfork runs no atfork handlers, so m27's locks
 * would stay as the parent's other threads left them, yet the guest child
 * runs translated code (the rest of the caller, the exec path) before it
 * execs. A m27_thread shared with a suspended parent would also hand the
 * child's registers back to it. fork is a valid vfork. */
static void trap_vfork(m27_thread *t, uint64_t a)
{
    (void)a;
    t->cpu.x[0] = (uint64_t)(int64_t)fork();
}

/* ---- memory the guest maps executable holds arm64 code (a JIT's output).
 * m27 translates only registered images, so a call there must not run as
 * x86 code: bind_bare (bridge.c) refuses targets in these ranges. Sorted,
 * disjoint [lo, hi); written by the guest's mmap/mprotect/munmap, read on a
 * first call of a bare address. Neither path runs in a signal handler. */
typedef struct { uint64_t lo, hi; } xrange;
static xrange *xr;
static size_t nxr, capxr;
static pthread_mutex_t xr_lock = PTHREAD_MUTEX_INITIALIZER;

/* under xr_lock: drop [lo, hi) from the set, splitting a range it cuts */
static void xr_cut(uint64_t lo, uint64_t hi)
{
    for (size_t k = 0; k < nxr; k++) {
        if (xr[k].hi <= lo || xr[k].lo >= hi) continue;
        if (xr[k].lo < lo && xr[k].hi > hi) {          /* split in two */
            if (nxr == capxr) { capxr = capxr ? 2 * capxr : 16; xr = m27_alloc_check(realloc(xr, capxr * sizeof *xr), "guest executable ranges"); }
            memmove(&xr[k + 2], &xr[k + 1], (nxr - k - 1) * sizeof *xr);
            xr[k + 1] = (xrange){hi, xr[k].hi};
            xr[k].hi = lo;
            nxr++;
            return;
        }
        if (xr[k].lo < lo) xr[k].hi = lo;
        else if (xr[k].hi > hi) xr[k].lo = hi;
        else { memmove(&xr[k], &xr[k + 1], (nxr - k - 1) * sizeof *xr); nxr--; k--; }
    }
}

void m27_guest_vm_note(uint64_t a, uint64_t n, bool exec)
{
    if (!n || a + n < a) return;
    uint64_t lo = a & ~(uint64_t)4095, hi = (a + n + 4095) & ~(uint64_t)4095;
    m27_crit_enter();
    pthread_mutex_lock(&xr_lock);
    xr_cut(lo, hi);
    if (exec) {
        if (nxr == capxr) { capxr = capxr ? 2 * capxr : 16; xr = m27_alloc_check(realloc(xr, capxr * sizeof *xr), "guest executable ranges"); }
        size_t k = 0;
        while (k < nxr && xr[k].lo < lo) k++;
        memmove(&xr[k + 1], &xr[k], (nxr - k) * sizeof *xr);
        xr[k] = (xrange){lo, hi};
        nxr++;
    }
    pthread_mutex_unlock(&xr_lock);
    m27_crit_leave();
}

bool m27_guest_exec_mapped(uint64_t a)
{
    bool r = false;
    m27_crit_enter();
    pthread_mutex_lock(&xr_lock);
    size_t lo = 0, hi = nxr;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (xr[mid].hi <= a) lo = mid + 1;
        else if (xr[mid].lo > a) hi = mid;
        else { r = true; break; }
    }
    pthread_mutex_unlock(&xr_lock);
    m27_crit_leave();
    return r;
}

bool m27_guest_vm_guarded(uint64_t a, uint64_t n, int prot, bool map)
{
    if (!n || a + n < a) return false;
    if (m27_aot_lazy_covers(a, n)) {
        /* always reported: guest code holding a stale pointer into memory m27 now uses */
        m27_log_line("guest %s of [%#llx, %#llx) refused: a mapped AOT cache file of m27's\n",
                map ? "mapping change" : "protection change", (unsigned long long)a, (unsigned long long)(a + n));
        return true;
    }
    bool r = m27_wx_covers(a, n) || (m27_image_sealed_overlap(a, n) && (map || (prot & (PROT_WRITE | PROT_EXEC))));
    if (r) M27_LOG(1, "guest %s of [%#llx, %#llx) refused: m27's executable memory or sealed constant data\n",
                   map ? "mapping change" : "protection change", (unsigned long long)a, (unsigned long long)(a + n));
    return r;
}

/* arg: 0 mmap, 1 mprotect, 2 munmap; the native call with the guest's arguments, then the note */
static void trap_vm(m27_thread *t, uint64_t which)
{
    m27_cpu *c = &t->cpu;
    uint64_t a = c->x[0], n = c->x[1];
    int prot = (int)c->x[2];
    if (which == 0 ? ((int)c->x[3] & MAP_FIXED) && m27_guest_vm_guarded(a, n, prot, true) : m27_guest_vm_guarded(a, n, prot, which == 2)) {
        c->x[0] = which == 0 ? (uint64_t)(uintptr_t)MAP_FAILED : (uint64_t)(int64_t)-1;
        errno = EACCES;
        return;
    }
    if (which == 0) {
        void *p = mmap((void *)(uintptr_t)a, (size_t)n, prot, (int)c->x[3], (int)c->x[4], (off_t)c->x[5]);
        c->x[0] = (uint64_t)(uintptr_t)p;
        if (p != MAP_FAILED) {
            int e = errno;
            m27_guest_vm_note((uint64_t)(uintptr_t)p, n, (prot & PROT_EXEC) || ((int)c->x[3] & MAP_JIT));
            errno = e;
        }
        return;
    }
    int r = which == 1 ? mprotect((void *)(uintptr_t)a, (size_t)n, prot) : munmap((void *)(uintptr_t)a, (size_t)n);
    c->x[0] = (uint64_t)(int64_t)r;
    if (!r) {
        int e = errno;
        /* mprotect without PROT_EXEC leaves a MAP_JIT region's code the guest's own all the same */
        if (which == 2 || (prot & PROT_EXEC)) m27_guest_vm_note(a, n, which == 1);
        errno = e;
    }
}

/* The Mach VM calls a guest makes on its own task: refused where they would change m27's executable
 * memory or sealed constant data (m27_guest_vm_guarded), else made with the guest's arguments. The
 * 64-bit and vm_ forms take the same arguments on arm64 and x86_64; arm64 passes those past the
 * eighth on the stack at their natural size (cur/max protections and inheritance 4 bytes each, the
 * remaps' cur/max pointers 8). */
enum { MVM_PROTECT, MVM_DEALLOCATE, MVM_ALLOCATE, MVM_MAP, MVM_REMAP, MVM_REMAP_NEW };
static void trap_mvm(m27_thread *t, uint64_t which)
{
    m27_cpu *c = &t->cpu;
    uint64_t *x = c->x;
    const uint8_t *sp = (const uint8_t *)(uintptr_t)x[31];
    mach_port_t task = (mach_port_t)x[0];
    bool self = task == mach_task_self();
    kern_return_t kr;
    switch (which) {
    case MVM_PROTECT:
        if (self && m27_guest_vm_guarded(x[1], x[2], (int)x[4], false)) { kr = KERN_PROTECTION_FAILURE; break; }
        kr = mach_vm_protect(task, x[1], x[2], (boolean_t)x[3], (vm_prot_t)x[4]);
        break;
    case MVM_DEALLOCATE:
        if (self && m27_guest_vm_guarded(x[1], x[2], 0, true)) { kr = KERN_PROTECTION_FAILURE; break; }
        kr = mach_vm_deallocate(task, x[1], x[2]);
        break;
    case MVM_ALLOCATE: case MVM_MAP: default: {
        /* the address is read once, into m27's own storage: the value checked is the value used (another
         * guest thread may change the guest's copy meanwhile), and the result is written back */
        mach_vm_address_t *ga = (mach_vm_address_t *)(uintptr_t)x[1], addr = 0;
        if (!ga) { kr = KERN_INVALID_ARGUMENT; break; }
        memcpy(&addr, ga, sizeof addr);
        int flags = (int)(which == MVM_ALLOCATE ? x[3] : x[4]);
        if (self && (flags & VM_FLAGS_OVERWRITE) && m27_guest_vm_guarded(addr, x[2], 0, true)) { kr = KERN_PROTECTION_FAILURE; break; }
        if (which == MVM_ALLOCATE) kr = mach_vm_allocate(task, &addr, x[2], flags);
        else if (which == MVM_MAP) {
            int32_t cur, max;
            uint32_t inh;
            memcpy(&cur, sp, 4); memcpy(&max, sp + 4, 4); memcpy(&inh, sp + 8, 4);
            kr = mach_vm_map(task, &addr, x[2], x[3], flags, (mem_entry_name_port_t)x[5], x[6], (boolean_t)x[7], cur, max, inh);
        } else {   /* remap, remap_new */
            uint64_t curp, maxp;
            uint32_t inh;
            memcpy(&curp, sp, 8); memcpy(&maxp, sp + 8, 8); memcpy(&inh, sp + 16, 4);
            /* a second view of m27's executable memory or of sealed constant data (copy or shared) would be
             * one the guest could make writable */
            if ((mach_port_t)x[5] == mach_task_self() && (m27_wx_covers(x[6], x[2]) || m27_image_sealed_overlap(x[6], x[2]))) {
                kr = KERN_PROTECTION_FAILURE;
                break;
            }
            vm_prot_t *cp = (vm_prot_t *)(uintptr_t)curp, *mp = (vm_prot_t *)(uintptr_t)maxp;
            kr = which == MVM_REMAP ? mach_vm_remap(task, &addr, x[2], x[3], flags, (vm_map_t)x[5], x[6], (boolean_t)x[7], cp, mp, inh)
                                    : mach_vm_remap_new(task, &addr, x[2], x[3], flags, (vm_map_read_t)x[5], x[6], (boolean_t)x[7], cp, mp, inh);
        }
        if (kr == KERN_SUCCESS) memcpy(ga, &addr, sizeof addr);
        break;
    }
    }
    x[0] = (uint64_t)(int64_t)kr;
}

/* xo_warn/xo_err family: text-mode output identical to BSD err(3).
 * kind bits: 1 = exit, 2 = append strerror(errno), 4 = explicit code arg */
static void trap_xo_err(m27_thread *t, uint64_t kind)
{
    m27_cpu *c = &t->cpu;
    int k = 0;
    int eval = 0, code = errno;
    if (kind & 1) eval = (int)c->x[k++];
    if (kind & 4) code = (int)c->x[k++];
    const char *fmt = (const char *)(uintptr_t)c->x[k++];
    x86_va_list va;
    make_va(va, c->x[31]);
    fflush(stdout);
    fprintf(stderr, "%s: ", getprogname());
    if (fmt) vfprintf(stderr, fmt, (void *)va);
    if (kind & 2) fprintf(stderr, "%s%s", fmt ? ": " : "", strerror(code));
    fprintf(stderr, "\n");
    if (kind & 1) {
        void (*fin)(void) = dlsym(RTLD_DEFAULT, "xo_finish");
        if (fin) fin();
        exit(eval);
    }
}

/* ---- setjmp / longjmp on guest state.
 * Guest jmp_buf (arm64: 48 ints) layout used here:
 *   [0..11] x19..x30, [12] sp, [13..20] d8..d15, [21] sigmask, [22] savemask, [23] m27 depth */
static void trap_setjmp(m27_thread *t, uint64_t savemask)
{
    m27_cpu *c = &t->cpu;
    uint64_t *jb = (uint64_t *)(uintptr_t)c->x[0];
    for (int k = 0; k < 12; k++) jb[k] = c->x[19 + k];
    jb[12] = c->x[31];
    for (int k = 0; k < 8; k++) jb[13 + k] = c->v[8 + k].d[0];
    bool save = savemask == 1 || (savemask == 2 && c->x[1]);
    jb[22] = save;
    if (save) { sigset_t m; sigprocmask(SIG_BLOCK, NULL, &m); jb[21] = m; }
    jb[23] = (uint64_t)t->depth;
    c->x[0] = 0;
}

static void trap_longjmp(m27_thread *t, uint64_t restore_mask)
{
    m27_cpu *c = &t->cpu;
    uint64_t *jb = (uint64_t *)(uintptr_t)c->x[0];
    uint64_t val = (uint32_t)c->x[1];
    int depth = (int)jb[23];
    const m27_seg *inner = NULL;
    if (depth != t->depth) {
        /* the setjmp is in an enclosing segment: native frames (a callback's
         * caller, a signal frame) lie in between. Start from that segment's
         * guest state, which the innermost segment it entered saved. */
        for (const m27_seg *s = t->seg; s && s->depth > depth; s = s->prev) inner = s;
        if (depth > t->depth || !inner || !inner->prev || inner->prev->depth != depth || !inner->outer) {
            M27_LOG(0, "longjmp to a jmp_buf of segment depth %d, which is not live (current %d)\n", depth, t->depth);
            abort();
        }
        *c = *inner->outer;
    }
    for (int k = 0; k < 12; k++) c->x[19 + k] = jb[k];
    c->x[31] = jb[12];
    for (int k = 0; k < 8; k++) { c->v[8 + k].d[0] = jb[13 + k]; c->v[8 + k].d[1] = 0; }
    if (restore_mask && jb[22]) { sigset_t m = (sigset_t)jb[21]; sigprocmask(SIG_SETMASK, &m, NULL); }
    c->x[0] = val ? val : 1;
    c->pc = c->x[30];
    if (inner) m27_longjmp_segment(t, depth);   /* discards the native frames, as a native longjmp does */
}

/* ---- C++ functions returning a non-trivially-copyable class by value
 * (std::exception_ptr): arm64 passes the result address in x8, x86_64 as a
 * hidden first argument in rdi. arg: 0 = current_exception(),
 * 1 = exception_ptr::__from_native_exception_pointer(void *). */
static void trap_cxx_sret(m27_thread *t, uint64_t which)
{
    static void *fn[2];
    static const char *const names[2] = {"_ZSt17current_exceptionv", "_ZNSt13exception_ptr31__from_native_exception_pointerEPv"};
    if (!fn[which]) fn[which] = dlsym(RTLD_DEFAULT, names[which]);
    m27_cpu *c = &t->cpu;
    if (!fn[which]) { M27_LOG(0, "%s: not found\n", names[which]); abort(); }
    ((void (*)(uint64_t, uint64_t))fn[which])(c->x[8], c->x[0]);
}

/* ---- audit_token_t (32 bytes) by value: arm64 passes a pointer to a copy
 * (composite > 16 bytes), x86_64 copies it onto the stack. */
typedef struct { uint32_t v[8]; } m27_atok;
static void trap_sbx_check_token(m27_thread *t, uint64_t a)
{
    /* int sandbox_check_by_audit_token(audit_token_t, const char *op, int type, ...) */
    (void)a;
    static int (*f)(m27_atok, const char *, int, ...);
    if (!f) f = (int (*)(m27_atok, const char *, int, ...))dlsym(RTLD_DEFAULT, "sandbox_check_by_audit_token");
    if (!f) { M27_LOG(0, "sandbox_check_by_audit_token: not found\n"); abort(); }
    m27_cpu *c = &t->cpu;
    const uint64_t *sp = (const uint64_t *)(uintptr_t)c->x[31];
    int r = f(*(const m27_atok *)(uintptr_t)c->x[0], (const char *)(uintptr_t)c->x[1], (int)c->x[2],
              sp[0], sp[1], sp[2], sp[3]);
    c->x[0] = (uint64_t)(int64_t)r;
}

static void trap_sbx_signal_target(m27_thread *t, uint64_t a)
{
    /* int sandbox_check_process_signal_target(audit_token_t, int, audit_token_t, int) */
    (void)a;
    static int (*f)(m27_atok, int, m27_atok, int);
    if (!f) f = (int (*)(m27_atok, int, m27_atok, int))dlsym(RTLD_DEFAULT, "sandbox_check_process_signal_target");
    if (!f) { M27_LOG(0, "sandbox_check_process_signal_target: not found\n"); abort(); }
    m27_cpu *c = &t->cpu;
    int r = f(*(const m27_atok *)(uintptr_t)c->x[0], (int)c->x[1], *(const m27_atok *)(uintptr_t)c->x[2], (int)c->x[3]);
    c->x[0] = (uint64_t)(int64_t)r;
}

/* ---- special ABI helpers */

static void trap_nop(m27_thread *t, uint64_t a) { (void)t; (void)a; }  /* __chkstk_darwin: guest stack is committed */

static void trap_exec_header(m27_thread *t, uint64_t a)
{
    (void)a;
    t->cpu.x[0] = m27_main_image ? m27_main_image->base : 0;
}

/* The guest main executable's path as dyld presents it: _NSGetExecutablePath
 * the path it was run by (absolute, symlinks kept), the image list and
 * dladdr its real path. Set by run_guest (main.c). */
char m27_guest_exec_path[1024], m27_guest_image_path[1024];
static void trap_exec_path(m27_thread *t, uint64_t a)
{
    (void)a;
    m27_cpu *c = &t->cpu;
    char *buf = (char *)(uintptr_t)c->x[0];
    uint32_t *size = (uint32_t *)(uintptr_t)c->x[1];
    size_t need = strlen(m27_guest_exec_path) + 1;
    if (*size < need) { *size = (uint32_t)need; c->x[0] = (uint64_t)-1; return; }
    memcpy(buf, m27_guest_exec_path, need);
    c->x[0] = 0;
}

/* dladdr from translated code: guest images are not registered with dyld, so
 * native dladdr fails for their addresses (launchd: dladdr(_NSGetMachExecuteHeader())
 * then getsectiondata(__TEXT,__config) -> "launchd built improperly"). */
static void trap_dladdr(m27_thread *t, uint64_t a)
{
    (void)a;
    m27_cpu *c = &t->cpu;
    Dl_info *info = (Dl_info *)(uintptr_t)c->x[1];
    m27_image *im = m27_image_for_addr(c->x[0]);
    if (!im) { c->x[0] = (uint64_t)dladdr((const void *)(uintptr_t)c->x[0], info); return; }
    info->dli_fname = im == m27_main_image && m27_guest_image_path[0] ? m27_guest_image_path : im->path;
    info->dli_fbase = (void *)(uintptr_t)im->base;
    info->dli_sname = NULL;
    info->dli_saddr = NULL;
    c->x[0] = 1;
}

/* dyld's main image as translated code sees it: image 0 and the program's
 * header are the guest's own (natively the stub or m27), consistently for
 * every call that names them, and the libmacho lookups that use the main
 * executable implicitly (getsectbyname & co. call _NSGetMachExecuteHeader
 * inside libmacho, where no import trap reaches) read the guest's header.
 * Guest images are not registered with dyld, so the address-to-image
 * queries answer for them here. */
static void trap_dyld_image_header(m27_thread *t, uint64_t a)
{
    (void)a;
    if (t->cpu.x[0] == 0 && m27_main_image) { t->cpu.x[0] = m27_main_image->base; return; }
    t->cpu.x[0] = (uint64_t)(uintptr_t)_dyld_get_image_header((uint32_t)t->cpu.x[0]);
}

extern const struct mach_header *_dyld_get_prog_image_header(void);
extern const char *dyld_image_path_containing_address(const void *addr);
extern const struct mach_header *dyld_image_header_containing_address(const void *addr);
extern intptr_t _dyld_get_image_slide(const struct mach_header *mh);

enum { DY_NAME, DY_VMSLIDE, DY_PROG_HEADER, DY_SLIDE, DY_PATH_AT, DY_HEADER_AT };
static const char *image_path(const m27_image *im)
{
    return im == m27_main_image && m27_guest_image_path[0] ? m27_guest_image_path : im->path;
}
static void trap_dyld_main(m27_thread *t, uint64_t kind)
{
    uint64_t *x = t->cpu.x;
    m27_image *m = m27_main_image, *im;
    switch (kind) {
    case DY_NAME:
        x[0] = x[0] == 0 && m ? (uint64_t)(uintptr_t)image_path(m) : (uint64_t)(uintptr_t)_dyld_get_image_name((uint32_t)x[0]);
        break;
    case DY_VMSLIDE:
        x[0] = x[0] == 0 && m ? m->slide : (uint64_t)_dyld_get_image_vmaddr_slide((uint32_t)x[0]);
        break;
    case DY_PROG_HEADER: x[0] = m ? m->base : (uint64_t)(uintptr_t)_dyld_get_prog_image_header(); break;
    case DY_SLIDE:
        im = m27_image_for_addr(x[0]);
        x[0] = im && im->base == x[0] ? im->slide : (uint64_t)_dyld_get_image_slide((const struct mach_header *)(uintptr_t)x[0]);
        break;
    case DY_PATH_AT:
        im = m27_image_for_addr(x[0]);
        x[0] = im ? (uint64_t)(uintptr_t)image_path(im)
                  : (uint64_t)(uintptr_t)dyld_image_path_containing_address((const void *)(uintptr_t)x[0]);
        break;
    case DY_HEADER_AT:
        im = m27_image_for_addr(x[0]);
        x[0] = im ? im->base : (uint64_t)(uintptr_t)dyld_image_header_containing_address((const void *)(uintptr_t)x[0]);
        break;
    }
}

/* libmacho's implicit-main-executable functions, on the guest's header
 * (same results as libmacho's: unslid addresses, as there). The
 * deprecated *fromheader_64 calls are libmacho's own definitions of them. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
enum { MO_SECTBYNAME, MO_SEGBYNAME, MO_SECTDATA, MO_END, MO_ETEXT, MO_EDATA };
static const struct segment_command_64 *guest_seg(const struct mach_header_64 *mh, const char *name)
{
    const struct load_command *lc = (const void *)(mh + 1);
    for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const void *)((const char *)lc + lc->cmdsize))
        if (lc->cmd == LC_SEGMENT_64 && !strncmp(((const struct segment_command_64 *)lc)->segname, name, 16))
            return (const void *)lc;
    return NULL;
}
static void trap_macho_main(m27_thread *t, uint64_t kind)
{
    uint64_t *x = t->cpu.x;
    const struct mach_header_64 *mh = m27_main_image ? (const void *)(uintptr_t)m27_main_image->base
                                                     : (const void *)_NSGetMachExecuteHeader();
    const char *a0 = (const char *)(uintptr_t)x[0], *a1 = (const char *)(uintptr_t)x[1];
    const struct section_64 *s;
    switch (kind) {
    case MO_SECTBYNAME: x[0] = (uint64_t)(uintptr_t)getsectbynamefromheader_64(mh, a0, a1); break;
    case MO_SEGBYNAME: x[0] = (uint64_t)(uintptr_t)guest_seg(mh, a0); break;
    case MO_SECTDATA:
        x[0] = (uint64_t)(uintptr_t)getsectdatafromheader_64(mh, a0, a1, (uint64_t *)(uintptr_t)x[2]);
        break;
    case MO_END: {
        uint64_t end = 0;
        const struct load_command *lc = (const void *)(mh + 1);
        for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const void *)((const char *)lc + lc->cmdsize))
            if (lc->cmd == LC_SEGMENT_64) {
                const struct segment_command_64 *sg = (const void *)lc;
                if (sg->vmaddr + sg->vmsize > end) end = sg->vmaddr + sg->vmsize;
            }
        x[0] = end;
        break;
    }
    case MO_ETEXT: case MO_EDATA:
        s = getsectbynamefromheader_64(mh, kind == MO_ETEXT ? "__TEXT" : "__DATA", kind == MO_ETEXT ? "__text" : "__data");
        x[0] = s ? s->addr + s->size : 0;
        break;
    }
}
#pragma clang diagnostic pop

/* TLV: descriptors are {thunk, key, offset}. */
typedef struct { uint64_t thunk, key, offset; } tlv_desc;
static void trap_tlv_get(m27_thread *t, uint64_t imgp)
{
    m27_image *img = (m27_image *)(uintptr_t)imgp;
    tlv_desc *d = (tlv_desc *)(uintptr_t)t->cpu.x[0];
    pthread_key_t key = (pthread_key_t)d->key;
    uint8_t *blk = pthread_getspecific(key);
    if (!blk) {
        m27_crit_enter();   /* malloc: a guest signal handler waits until it is done */
        blk = m27_alloc_check(calloc(1, img->tlv_total_size ? img->tlv_total_size : 1), "thread-local variables");
        memcpy(blk, (void *)(uintptr_t)img->tlv_init_start, img->tlv_init_size);
        pthread_setspecific(key, blk);
        m27_crit_leave();
    }
    t->cpu.x[0] = (uint64_t)(uintptr_t)(blk + d->offset);
}

void m27_tlv_setup(m27_image *img)
{
    if (!img->tlv_desc_count) return;
    pthread_key_t key;
    int e = pthread_key_create(&key, free);
    if (e) { M27_LOG(0, "%s: thread-local variables: pthread_key_create: %s\n", img->path, strerror(e)); abort(); }
    uint64_t thunk = m27_trap_address("tlv_get_addr", trap_tlv_get, (uint64_t)(uintptr_t)img);
    tlv_desc *d = (tlv_desc *)(uintptr_t)img->tlv_desc;
    for (uint64_t k = 0; k < img->tlv_desc_count; k++) { d[k].thunk = thunk; d[k].key = key; }
}

/* ---- registry */

bool m27_signal_interpose(const char *name, uint64_t *addr);

static long find_sigdb(const char *name);   /* below, with the other name indexes */

/* aggregate signature of an imported C function, or NULL */
const char *m27_sigdb_enc(const char *name)
{
    long k = find_sigdb(name);
    return k < 0 ? NULL : sigdb[k].enc;
}

/* A table's fixed-argument count against the native function's own va_start prologue: false when
 * the prologue says otherwise (a fixed double the header scan counted as an integer, a wrong extra
 * entry), so the import falls through to varsniff.c, which binds it from the prologue. */
static bool table_agrees(const char *name, int nfixed)
{
    if (m27_opt.no_varsniff) return true;
    int ngp, nfp;
    if (!m27_varsniff_native((uint64_t)(uintptr_t)dlsym(RTLD_DEFAULT, name + 1), &ngp, &nfp)) return true;
    if (ngp == nfixed && nfp == 0) return true;
    M27_LOG(1, "%s: table says %d fixed, native prologue %d (+%d FP)\n", name, nfixed, ngp, nfp);
    return false;
}

/* Lookup order: the runtime's own traps (runtime.c), signals, callback structs, GSS-API, libm (libm.c), Swift task entries (swiftmeta.c), objc_msgSend, then the
 * variadic tables (va_list variants, functions taking a va_list, integer variadics), the fixed
 * traps and the generic integer variadics. The generated tables leave out every name the
 * hand-written tables here handle, so a name is in at most one table. */
/* ABI repairs of libc++'s own functions (std::exception_ptr results through
 * x8): they apply to binds to native libc++ only. With libc++ loaded as a
 * guest image (runtime.c, guest_libcxx) arm64 code calls arm64 code and
 * nothing needs repairing. Every other interposer is a runtime service
 * (setjmp, unwinding, dyld and Mach-O queries, variadics, signals, ObjC) and
 * applies to every bind of a native symbol, guest libc++'s own included. */
static const char *const abi_repair[] = {"__ZSt17current_exceptionv", "__ZNSt13exception_ptr31__from_native_exception_pointerEPv"};

bool m27_interpose_abi_repair(const char *name)
{
    for (size_t k = 0; k < sizeof abi_repair / sizeof *abi_repair; k++)
        if (!strcmp(name, abi_repair[k])) return true;
    return false;
}

static const struct { const char *name; m27_trap_fn fn; uint64_t arg; } fixed[] = {
    {"_setjmp", trap_setjmp, 1}, {"__setjmp", trap_setjmp, 0}, {"_sigsetjmp", trap_setjmp, 2},
    {"_longjmp", trap_longjmp, 1}, {"__longjmp", trap_longjmp, 0}, {"_siglongjmp", trap_longjmp, 1},
    {"__Unwind_Resume", m27_eh_trap_resume, 0},
    {"__ZSt17current_exceptionv", trap_cxx_sret, 0},
    {"__ZNSt13exception_ptr31__from_native_exception_pointerEPv", trap_cxx_sret, 1},
    /* the stack probe, as programs import it (libcompiler_rt's re-export of libsystem_pthread's
     * ____chkstk_darwin, which has thread_chkstk_darwin at the same address: bridge.c answers every name of
     * the address with this trap). arm64 passes the size in x9, x86_64 in rax: the native probe must never
     * see a guest call */
    {"___chkstk_darwin", trap_nop, 0},
    {"__NSGetMachExecuteHeader", trap_exec_header, 0},
    {"__dyld_get_image_header", trap_dyld_image_header, 0}, {"_dladdr", trap_dladdr, 0},
    {"__dyld_get_image_name", trap_dyld_main, DY_NAME}, {"__dyld_get_image_vmaddr_slide", trap_dyld_main, DY_VMSLIDE},
    {"__dyld_get_prog_image_header", trap_dyld_main, DY_PROG_HEADER}, {"__dyld_get_image_slide", trap_dyld_main, DY_SLIDE},
    {"_dyld_image_path_containing_address", trap_dyld_main, DY_PATH_AT},
    {"_dyld_image_header_containing_address", trap_dyld_main, DY_HEADER_AT},
    {"_getsectbyname", trap_macho_main, MO_SECTBYNAME}, {"_getsegbyname", trap_macho_main, MO_SEGBYNAME},
    {"_getsectdata", trap_macho_main, MO_SECTDATA}, {"_get_end", trap_macho_main, MO_END},
    {"_get_etext", trap_macho_main, MO_ETEXT}, {"_get_edata", trap_macho_main, MO_EDATA},
    {"_sandbox_check_by_audit_token", trap_sbx_check_token, 0},
    {"_sandbox_check_process_signal_target", trap_sbx_signal_target, 0},
    {"__NSGetExecutablePath", trap_exec_path, 0},
    {"_xo_err", trap_xo_err, 1 | 2}, {"_xo_errx", trap_xo_err, 1}, {"_xo_errc", trap_xo_err, 1 | 2 | 4},
    {"_xo_warn", trap_xo_err, 2}, {"_xo_warnx", trap_xo_err, 0}, {"_xo_warn_c", trap_xo_err, 2 | 4},
    {"_execl", trap_execl, 0}, {"_execle", trap_execl, 1}, {"_execlp", trap_execl, 2},
    {"_vfork", trap_vfork, 0},
    {"_mmap", trap_vm, 0}, {"_mprotect", trap_vm, 1}, {"_munmap", trap_vm, 2},
    {"_mach_vm_protect", trap_mvm, MVM_PROTECT}, {"_vm_protect", trap_mvm, MVM_PROTECT},
    {"_mach_vm_deallocate", trap_mvm, MVM_DEALLOCATE}, {"_vm_deallocate", trap_mvm, MVM_DEALLOCATE},
    {"_mach_vm_allocate", trap_mvm, MVM_ALLOCATE}, {"_vm_allocate", trap_mvm, MVM_ALLOCATE},
    {"_mach_vm_map", trap_mvm, MVM_MAP}, {"_vm_map", trap_mvm, MVM_MAP},
    {"_mach_vm_remap", trap_mvm, MVM_REMAP}, {"_vm_remap", trap_mvm, MVM_REMAP},
    {"_mach_vm_remap_new", trap_mvm, MVM_REMAP_NEW}, {"_vm_remap_new", trap_mvm, MVM_REMAP_NEW},
    {"_CFLog", trap_cflog, 0},
    {"__os_log_internal", trap_os_log_internal, 0},
    {"_os_log_set_client_type", trap_os_log_client_type, 0},
};

/* Name indexes (m27/bridge.h). The tables here are in source order (a
 * hand-written part then generated ones), as are the other modules'; each
 * gets a name-sorted index, built at its first use, that a binary search
 * answers with the first entry of a name, as the linear scans it replaced
 * did. Entries `keep` rejects are left out. A built index is published
 * with release order and never changes again; builders take ix_lock, and
 * each built index joins ix_built for m27_interpose_selfcheck (a fork child
 * may lack one its parent was linking when it forked). */
static pthread_mutex_t ix_lock = PTHREAD_MUTEX_INITIALIZER;
static m27_name_index *ix_built;

void m27_interpose_fork_child(void)
{
    xr_lock = (pthread_mutex_t)PTHREAD_MUTEX_INITIALIZER;
    ix_lock = (pthread_mutex_t)PTHREAD_MUTEX_INITIALIZER;
}

const char *m27_name_at(const m27_name_index *ix, size_t k)
{
    return *(const char *const *)(const void *)((const char *)ix->base + k * ix->stride);
}

static bool ix_kept(const m27_name_index *ix, size_t k)
{
    return m27_name_at(ix, k) && (!ix->keep || ix->keep((const char *)ix->base + k * ix->stride));
}

static int ix_cmp(void *ctx, const void *a, const void *b)
{
    const m27_name_index *ix = ctx;
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    int r = strcmp(m27_name_at(ix, x), m27_name_at(ix, y));
    return r ? r : (x > y) - (x < y);   /* the first entry of a name first */
}

static const uint32_t *ix_get(m27_name_index *ix)
{
    const uint32_t *idx = __atomic_load_n(&ix->idx, __ATOMIC_ACQUIRE);
    if (idx) return idx;
    m27_crit_enter();
    pthread_mutex_lock(&ix_lock);
    if (!ix->idx) {
        uint32_t *v = m27_alloc_check(malloc((ix->n ? ix->n : 1) * sizeof *v), "interposer name index");
        size_t len = 0;
        for (size_t k = 0; k < ix->n; k++)
            if (ix_kept(ix, k)) v[len++] = (uint32_t)k;
        qsort_r(v, len, sizeof *v, ix, ix_cmp);
        ix->len = len;
        __atomic_store_n(&ix->idx, v, __ATOMIC_RELEASE);
        /* linked after it is published: a fork child whose parent was
         * between the two rebuilds an unpublished index and links it once */
        ix->next = ix_built;
        ix_built = ix;
    }
    pthread_mutex_unlock(&ix_lock);
    m27_crit_leave();
    return ix->idx;
}

/* the first entry named `name`, or -1 */
static long ix_find(const m27_name_index *ix, const uint32_t *idx, const char *name)
{
    size_t lo = 0, hi = ix->len;
    while (lo < hi) {   /* the first index entry not below name */
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(m27_name_at(ix, idx[mid]), name) < 0) lo = mid + 1; else hi = mid;
    }
    return lo < ix->len && !strcmp(m27_name_at(ix, idx[lo]), name) ? (long)idx[lo] : -1;
}

long m27_name_find(m27_name_index *ix, const char *name)
{
    const uint32_t *idx = ix_get(ix);
    return ix_find(ix, idx, name);
}

void m27_name_each(m27_name_index *ix, m27_name_fn cb, void *ctx)
{
    ix_get(ix);   /* built, so m27_interpose_selfcheck sees every index the names come from */
    for (size_t k = 0; k < ix->n; k++)
        if (ix_kept(ix, k)) cb(m27_name_at(ix, k), ctx);
}

static bool keep_vararg(const void *e) { return ((const vararg_map *)e)->vname != NULL; }

static m27_name_index ix_sigdb = M27_NAME_INDEX(sigdb, NULL), ix_varargs = M27_NAME_INDEX(varargs, keep_vararg),
                      ix_vlists = M27_NAME_INDEX(vlists, NULL), ix_intvars = M27_NAME_INDEX(intvars, NULL),
                      ix_fixed = M27_NAME_INDEX(fixed, NULL), ix_gvars = M27_NAME_INDEX(gvars, NULL);
static m27_name_index *const trap_tables[] = {&ix_varargs, &ix_vlists, &ix_intvars, &ix_fixed, &ix_gvars};

static long find_sigdb(const char *name) { return m27_name_find(&ix_sigdb, name); }

/* The other modules' interposers, in lookup order, each with the names it answers. */
extern bool m27_objc_interpose(const char *, uint64_t *);
extern bool m27_objc_interpose_imp(const char *, uint64_t *);
extern bool m27_regvar_interpose(const char *, uint64_t *);
static bool objc_lookup(const char *name, uint64_t *addr)
{
    return (!m27_opt.no_msgsend && m27_objc_interpose(name, addr)) || m27_objc_interpose_imp(name, addr);
}

static const struct {
    bool (*lookup)(const char *name, uint64_t *addr);
    void (*names)(m27_name_fn cb, void *ctx);
} modules[] = {
    {m27_runtime_interpose, m27_runtime_interpose_names},
    {m27_signal_interpose, m27_signal_interpose_names},
    {m27_callbacks_interpose, m27_callbacks_interpose_names},
    {m27_swift_objects_interpose, m27_swift_objects_interpose_names},
    {m27_valist_builder_interpose, m27_valist_builder_interpose_names},
    {m27_gss_interpose, m27_gss_interpose_names},
    {m27_libm_interpose, m27_libm_interpose_names},
    {m27_ioreg_interpose, m27_ioreg_interpose_names},
    {m27_swiftmeta_interpose, m27_swiftmeta_interpose_names},
    {objc_lookup, m27_objc_interpose_names},
    {m27_regvar_interpose, m27_regvar_interpose_names},
};

/* Every name m27_interpose_lookup answers with a trap; bridge.c resolves them
 * to addresses, so a trap answers its function under every name. */
void m27_interpose_names(m27_name_fn cb, void *ctx)
{
    for (size_t k = 0; k < sizeof modules / sizeof *modules; k++) modules[k].names(cb, ctx);
    for (size_t k = 0; k < sizeof trap_tables / sizeof *trap_tables; k++) m27_name_each(trap_tables[k], cb, ctx);
}

bool m27_interpose_lookup(const char *name, uint64_t *addr)
{
    for (size_t k = 0; k < sizeof modules / sizeof *modules; k++)
        if (modules[k].lookup(name, addr)) return true;
    long k;
    if ((k = m27_name_find(&ix_varargs, name)) >= 0) {
        if (!table_agrees(name, varargs[k].nfixed)) return false;
        *addr = m27_trap_address(name, trap_vararg, (uint64_t)k);
        return true;
    }
    if ((k = m27_name_find(&ix_vlists, name)) >= 0) { *addr = m27_trap_address(name, trap_vlist, (uint64_t)k); return true; }
    if ((k = m27_name_find(&ix_intvars, name)) >= 0) { *addr = m27_trap_address(name, trap_intvar, (uint64_t)k); return true; }
    if ((k = m27_name_find(&ix_fixed, name)) >= 0) { *addr = m27_trap_address(fixed[k].name, fixed[k].fn, fixed[k].arg); return true; }
    if ((k = m27_name_find(&ix_gvars, name)) >= 0) {
        if (!table_agrees(name, gvars[k].nfixed)) return false;
        gvar_narrow[k] = m27_narrowret_kind_for_name(name);
        *addr = m27_trap_address(name, trap_gvar, (uint64_t)k);
        return true;
    }
    return false;
}

/* ---- narrow integer results */

typedef struct { const char *name; char kind; } narrowret_ent;
static const narrowret_ent narrowrets[] = {
#include "narrowret_gen.inc"
};
/* private functions the generator cannot see (hand-maintained; checked by tests/host/narrowret.c) */
static const narrowret_ent narrowrets_extra[] = {
#include "narrowret_extra.inc"
};

static char narrowret_find(const narrowret_ent *t, size_t n, const char *name)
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

char m27_narrowret_kind_for_name(const char *name)
{
    char k = narrowret_find(narrowrets, sizeof narrowrets / sizeof *narrowrets, name);
    return k ? k : narrowret_find(narrowrets_extra, sizeof narrowrets_extra / sizeof *narrowrets_extra, name);
}

char m27_narrowret_kind_for_enc(const char *enc)
{
    if (!enc) return 0;
    while (*enc && strchr("rnNoORVA", *enc)) enc++;   /* method qualifiers (oneway, const, ...) */
    return strchr("BcCsS", *enc) && *enc ? *enc : 0;
}

/* imported C functions whose Apple arm64 stack arguments do not line up with SysV slots */
static const sigdb_ent stackargs[] = {
#include "stackargs_gen.inc"
};

static const char *sorted_enc(const sigdb_ent *t, size_t n, const char *name)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strcmp(name, t[mid].name);
        if (!r) return t[mid].enc;
        if (r < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}

const char *m27_stackargs_enc(const char *name)
{
    return sorted_enc(stackargs, sizeof stackargs / sizeof *stackargs, name);
}

void m27_tables_names(m27_name_fn cb, void *ctx)
{
    for (size_t k = 0; k < sizeof stackargs / sizeof *stackargs; k++) cb(stackargs[k].name, ctx);
    for (size_t k = 0; sigdb[k].name; k++) cb(sigdb[k].name, ctx);
    for (size_t k = 0; k < sizeof narrowrets / sizeof *narrowrets; k++) cb(narrowrets[k].name, ctx);
    m27_cxxstr_names(cb, ctx);
}

int m27_tables_plan(const char *name, char *kind, const char **enc)
{
    const char *e = sorted_enc(stackargs, sizeof stackargs / sizeof *stackargs, name);
    if (e) { *kind = 'A'; *enc = e; return M27_BRS_STACKARGS; }
    long k = find_sigdb(name);
    if (k >= 0) { *kind = 'A'; *enc = sigdb[k].enc; return M27_BRS_SIGDB; }   /* the signature path converts the result too */
    char nk = m27_narrowret_kind_for_name(name);
    if (nk) { *kind = nk; *enc = NULL; return M27_BRS_NARROWRET; }
    return 0;
}

/* For tests/host/bridge.c: the tables searched by bisection directly
 * (stackargs, narrowrets) are strictly sorted; every name index in use
 * answers each name with the entry a linear scan finds; and every name
 * m27_interpose_names lists comes from an index (so the lookup that
 * searches that index answers it). 0, or the number of problems (the
 * first described in why). */
typedef struct { int *bad; char *why; size_t n; size_t names; } selfcheck_ctx;

static m27_name_index *ix_list(void)
{
    pthread_mutex_lock(&ix_lock);
    m27_name_index *head = ix_built;
    pthread_mutex_unlock(&ix_lock);
    return head;
}

static void selfcheck_name(const char *name, void *c)
{
    selfcheck_ctx *s = c;
    s->names++;
    for (m27_name_index *ix = ix_list(); ix; ix = ix->next)
        if (ix_find(ix, ix->idx, name) >= 0) return;
    if (!(*s->bad)++) snprintf(s->why, s->n, "%s is listed by m27_interpose_names but in no name index", name);
}

int m27_interpose_selfcheck(char *why, size_t n)
{
    int bad = 0;
    why[0] = 0;
#define NOTE(...) do { if (!bad++) snprintf(why, n, __VA_ARGS__); } while (0)
    for (size_t k = 1; k < sizeof stackargs / sizeof *stackargs; k++)
        if (strcmp(stackargs[k - 1].name, stackargs[k].name) >= 0) NOTE("stackargs not sorted at %s", stackargs[k].name);
    for (size_t k = 1; k < sizeof narrowrets / sizeof *narrowrets; k++)
        if (strcmp(narrowrets[k - 1].name, narrowrets[k].name) >= 0) NOTE("narrowrets not sorted at %s", narrowrets[k].name);
    find_sigdb("");
    selfcheck_ctx s = {&bad, why, n, 0};
    m27_interpose_names(selfcheck_name, &s);   /* builds every index the names come from */
    if (!s.names) NOTE("m27_interpose_names lists nothing");
    for (m27_name_index *ix = ix_list(); ix; ix = ix->next) {
        const char *tab = ix->len ? m27_name_at(ix, ix->idx[0]) : "(empty)";
        for (size_t k = 1; k < ix->len; k++)
            if (ix_cmp(ix, &ix->idx[k - 1], &ix->idx[k]) >= 0) NOTE("index of %s not sorted at %s", tab, m27_name_at(ix, ix->idx[k]));
        for (size_t k = 0; k < ix->n; k++) {
            const char *nm = m27_name_at(ix, k);
            if (!nm) continue;
            long lin = -1;
            for (size_t j = 0; j < ix->n && lin < 0; j++)
                if (ix_kept(ix, j) && !strcmp(m27_name_at(ix, j), nm)) lin = (long)j;
            long got = ix_find(ix, ix->idx, nm);
            if (got != lin) NOTE("index of %s answers %s with entry %ld, a scan with %ld", tab, nm, got, lin);
        }
    }
#undef NOTE
    return bad;
}
