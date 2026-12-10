/*
 * m27 — run an arm64/arm64e Mach-O on x86_64 with native x86_64 libraries.
 *   m27 [-v] [--interp] PROGRAM [ARGS...]
 */
#include "m27/runtime.h"
#include "m27/swiftvalue.h"
#include "m27/identity.h"
#include "m27/native_bundle.h"
#include "m27/bridge.h"
#include "m27/cpufeat.h"
#include <cpuid.h>
#include <crt_externs.h>
#include <sys/sysctl.h>
#include <errno.h>
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mach-o/dyld.h>
#include <fcntl.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <mach/vm_prot.h>
#include <sys/param.h>
#include <sys/mount.h>
#include <sys/proc_info.h>
#include <sys/stat.h>
#include <sys/sysctl.h>

static void usage(void)
{
    fprintf(stderr, "usage: m27 [-v|-vv] [--interp] [--stats] [--allow-unsigned] [--] PROGRAM [ARGS...]\n"
                    "       m27 --aot [--check] [--cache DIR] [--cpu=baseline|host|HEX] [--] [FILE...] | m27 --aot --auto\n"
                    "(internal: use `m27 run` / `m27 aot`)\n");
    exit(64);
}

#include <signal.h>
#include <stdarg.h>
#include <dlfcn.h>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/acl.h>
static void watchdog(int sig)
{
    (void)sig;
    m27_thread *t = m27_current_peek();
    if (!t) { fprintf(stderr, "m27: watchdog: (no guest thread)\n"); _exit(124); }
    m27_cpu *c = &t->cpu;
    m27_image *im = m27_image_for_code(c->pc);
    fprintf(stderr, "m27: watchdog: guest pc=%#llx", (unsigned long long)c->pc);
    if (im) fprintf(stderr, " (file vmaddr %#llx)", (unsigned long long)(c->pc - im->slide));
    else { Dl_info di; if (dladdr((void *)(uintptr_t)c->pc, &di) && di.dli_sname) fprintf(stderr, " (native %s)", di.dli_sname); }
    fprintf(stderr, " lr=%#llx", (unsigned long long)c->x[30]);
    if (im) fprintf(stderr, " (file vmaddr %#llx)", (unsigned long long)(c->x[30] - im->slide));
    fprintf(stderr, "\n");
    for (int k = 0; k < 31; k += 4)
        fprintf(stderr, "  x%-2d %016llx x%-2d %016llx x%-2d %016llx x%-2d %016llx\n", k, (unsigned long long)c->x[k], k + 1,
                (unsigned long long)c->x[k + 1], k + 2, (unsigned long long)c->x[k + 2], k + 3, (unsigned long long)c->x[k + 3]);
    _exit(124);
}
static void print_stats(void)
{
    m27_thread *t = m27_current();
    fprintf(stderr, "m27: blocks=%llu steps=%llu native_calls=%llu callbacks=%llu traps=%llu\n",
            (unsigned long long)t->blocks, (unsigned long long)t->steps, (unsigned long long)t->native_calls,
            (unsigned long long)t->callbacks, (unsigned long long)t->traps);
    fprintf(stderr, "m27: threads live=%llu freed=%llu\n", (unsigned long long)m27_threads_live,
            (unsigned long long)m27_threads_freed);
    if (m27_use_jit) m27_jit_stats();
    m27_blocks_stats();
    m27_fnslots_stats();
    m27_swiftmeta_stats();
    m27_callbacks_stats();
    m27_signals_stats();
    m27_code_stats();
    if (!m27_opt.bridge_stats) m27_bridge_stats();   /* with it, the atexit report prints this */
}

/*
 * Per-image guest initialisation (dyld's job for native images), the same
 * steps for the main executable and for guest dylibs. m27_run_initializers
 * (runtime.c) calls it once per image after every image is bound,
 * dependencies first: TLV, Swift, ObjC, global blocks, function-pointer
 * slots, the AOT cache, then the initializers. Every initializer gets the program's argc, argv, envp,
 * apple and ProgramVars, as from dyld.
 */
static int g_argc; static char **g_argv, **g_envp; static const char *g_apple[2];
static struct { uint64_t mh, argc, argv, envp, progname; } g_progvars;
extern bool m27_ids_prepare(m27_image *img);
void m27_guest_image_init(m27_image *img)
{
    bool prepared = m27_ids_prepare(img);
    m27_tlv_setup(img);
    /* Swift records first: ObjC registration runs the metadata
     * initializers of Swift classes laid out at run time (objc.c), which
     * may look up this image's types and conformances. */
    extern void m27_swift_register_image(m27_image *);
    m27_swiftmeta_image(img);   /* relative pointers to guest functions -> island thunks, before the runtime reads them */
    m27_swift_register_image(img);
    m27_swift_witness_setup();   /* the Optional witnesses guest calls are recognized by (swiftvalue.c) */
    m27_objc_register_image(img);
    m27_blocks_register_image(img);
    m27_fnslots_image(img);
    /* M27_DIAG_TIME: "registered NAME" covers the steps above and the previous image's initializers */
    char what[160];
    const char *base = strrchr(img->path, '/') ? strrchr(img->path, '/') + 1 : img->path;
    if (m27_opt.diag_time) { snprintf(what, sizeof what, "registered %s", base); m27_phase(what); }
    if (m27_use_jit) {
        if (!prepared) m27_aot_load(img);
        if (m27_opt.diag_time) { snprintf(what, sizeof what, "aot %s", base); m27_phase(what); }
    }
    m27_aot_use_image(img);   /* M27_AOT_USE: which images run, and whether a cache served them */
    /* every adaptation is made: constant data becomes read-only, as dyld leaves it for initializers */
    if (!m27_image_seal(img)) {   /* fail closed: no initializer runs over writable constant data */
        M27_LOG(0, "%s: constant data cannot be made read-only; stopping\n", base);
        fflush(M27_DIAG);
        abort();
    }
    m27_thread *t = m27_current();
    g_progvars.mh = m27_main_image ? m27_main_image->base : img->base;
    g_progvars.argc = (uint64_t)(uintptr_t)_NSGetArgc();
    g_progvars.argv = (uint64_t)(uintptr_t)_NSGetArgv();
    g_progvars.envp = (uint64_t)(uintptr_t)_NSGetEnviron();
    g_progvars.progname = (uint64_t)(uintptr_t)_NSGetProgname();
    uint64_t args[5] = {(uint64_t)g_argc, (uint64_t)(uintptr_t)g_argv, (uint64_t)(uintptr_t)g_envp,
                        (uint64_t)(uintptr_t)g_apple, (uint64_t)(uintptr_t)&g_progvars};
    for (uint64_t k = 0; k < img->init_ptrs_count; k++)
        m27_call_guest(t, ((uint64_t *)(uintptr_t)img->init_ptrs)[k], args, 5);
    for (uint64_t k = 0; k < img->init_offs_count; k++)
        m27_call_guest(t, img->base + ((uint32_t *)(uintptr_t)img->init_offs)[k], args, 5);
}

/* Native ObjC tagged pointers use bit 0 on x86_64 but bit 63 on arm64.
 * Without obfuscation x86 tagged pointers keep bit 63 clear, so translated
 * code treats them as opaque objects and hands them back to native code.
 * libobjc reads this before any code of ours runs: the exec that starts a
 * m27 process must pass it. Translated parents pass it to every m27 stub
 * they exec (src/process_identity.c); otherwise the stub re-execs itself
 * (m27_self_main), and the CLI's first stage sets it for the second. The
 * guest never sees it in its environment, as natively. */
#define M27_TAG_ENV "OBJC_DISABLE_TAG_OBFUSCATION"

/* 1: libobjc's obfuscator is zero (the exec passed the switch and libobjc
 * took it); 0: tagged pointers are obfuscated; -1: no libobjc here. */
static int plain_tags(void)
{
    const uintptr_t *obf = (const uintptr_t *)dlsym(RTLD_DEFAULT, "objc_debug_taggedpointer_obfuscator");
    return obf ? *obf == 0 : -1;
}

static int oslog_is_guest(const void *p) { return m27_image_for_addr((uint64_t)(uintptr_t)p) != NULL; }
/* [p, p+n) inside one segment of a guest image that its load commands map without write access
 * (__TEXT; a shared-cache image's read-only segments): what dyld calls immutable for its own images */
static int oslog_immutable(const void *p, size_t n)
{
    uint64_t a = (uint64_t)(uintptr_t)p;
    m27_image *im = m27_image_for_addr(a);
    if (!im || a + n < a) return 0;
    const struct mach_header_64 *mh = (const struct mach_header_64 *)(uintptr_t)im->base;
    if (mh->magic != MH_MAGIC_64) return 0;
    uint64_t slide = im->base - im->pref_base;
    const uint8_t *lc = (const uint8_t *)(mh + 1), *end = lc + mh->sizeofcmds;
    for (uint32_t k = 0; k < mh->ncmds && lc + sizeof(struct load_command) <= end; k++) {
        const struct load_command *c = (const struct load_command *)lc;
        if (c->cmdsize < sizeof *c || lc + c->cmdsize > end) return 0;
        if (c->cmd == LC_SEGMENT_64 && c->cmdsize >= sizeof(struct segment_command_64)) {
            const struct segment_command_64 *sg = (const struct segment_command_64 *)lc;
            uint64_t lo = sg->vmaddr + slide, hi = lo + sg->vmsize;
            if (a >= lo && a + n <= hi) return !(sg->initprot & VM_PROT_WRITE) && (sg->initprot & VM_PROT_READ);
        }
        lc += c->cmdsize;
    }
    return 0;
}

static int run_guest(const char *path, int fd, int entry, int argc, char **argv, char **envp);
static int refuse(const char *exe, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/*
 * The file this process runs, from the kernel: the device and inode of the
 * vnode that backs the main executable's Mach-O header (proc_pidinfo's
 * region information about this process), and that vnode's path as the
 * kernel resolves it now (kpath; "" when it has none). Where the query is
 * denied (a sandbox), the pair the kernel put in apple[] at exec answers
 * ("executable_file=FSID,FILEID", which dyld reads for the same purpose; the
 * device is the low word of the file system ID). Neither is a path the
 * caller of exec chose. false: not known.
 */
static bool self_vnode(char **apple, dev_t *dev, ino_t *ino, char *kpath, size_t n)
{
    struct proc_regionwithpathinfo ri;
    uint64_t hdr = (uint64_t)(uintptr_t)_NSGetMachExecuteHeader();
    memset(&ri, 0, sizeof ri);
    kpath[0] = 0;
    if (proc_pidinfo(getpid(), PROC_PIDREGIONPATHINFO, hdr, &ri, sizeof ri) == (int)sizeof ri &&
        ri.prp_prinfo.pri_address <= hdr && hdr - ri.prp_prinfo.pri_address < ri.prp_prinfo.pri_size &&
        ri.prp_vip.vip_vi.vi_stat.vst_ino) {
        *dev = (dev_t)ri.prp_vip.vip_vi.vi_stat.vst_dev;
        *ino = (ino_t)ri.prp_vip.vip_vi.vi_stat.vst_ino;
        ri.prp_vip.vip_path[sizeof ri.prp_vip.vip_path - 1] = 0;
        snprintf(kpath, n, "%s", ri.prp_vip.vip_path);
        return true;
    }
    for (char **a = apple; a && *a; a++) {
        unsigned long long fsid, id;
        char tail;
        if (!strncmp(*a, "executable_file=", 16) && sscanf(*a + 16, "%llx,%llx%c", &fsid, &id, &tail) == 2 && id) {
            *dev = (dev_t)(uint32_t)fsid;
            *ino = (ino_t)id;
            return true;
        }
    }
    return false;
}

/* path names that file now */
static bool names_vnode(const char *path, dev_t dev, ino_t ino)
{
    struct stat st;
    return path && path[0] && stat(path, &st) == 0 && st.st_dev == dev && st.st_ino == ino;
}

static int self_path(char *out, size_t n)
{
    char raw[1100];
    uint32_t sz = sizeof raw;
    if (_NSGetExecutablePath(raw, &sz) != 0) return -1;
    if (!realpath(raw, out)) snprintf(out, n, "%s", raw);
    return 0;
}

/* PATH made absolute as dyld makes the main executable's path (what native
 * _NSGetExecutablePath, CFBundle and NSProcessInfo report): an absolute path
 * as given, else the working directory, "/" and the path without leading
 * "./"; symlinks and ".." are not resolved. */
static void dyld_abs_path(const char *path, char *out, size_t n)
{
    char cwd[1100];
    if (path[0] == '/' || !getcwd(cwd, sizeof cwd)) { snprintf(out, n, "%s", path); return; }
    while (path[0] == '.' && path[1] == '/') path += 2;
    snprintf(out, n, "%s/%s", cwd, path);
}

/* The default set of `m27 --aot` with no FILE: the image's list of programs
 * (/usr/lib/m27/aot-list, absolute paths, one per line), else the paths of
 * its embedded programs (the fourth field of /usr/lib/m27/stub-identities).
 * Either file must be root's and writable by no one else, by its mode or an
 * ACL (one that cannot be read counts as granting); its directories are
 * checked by the caller (aot_dir_ok). */
/* fd is a regular file of uid owner that no one else can write: by its mode
 * or an ACL (one that cannot be read counts as granting). */
static bool aot_file_ok(int fd, uid_t owner)
{
    struct stat st;
    acl_t acl = NULL;
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == owner && !(st.st_mode & 022);
    if (ok) {
        acl = acl_get_fd_np(fd, ACL_TYPE_EXTENDED);
        ok = !m27_aot_acl_allows(acl, errno);   /* none: only ENOENT means no ACL */
    }
    if (acl) acl_free(acl);
    return ok;
}

static FILE *aot_open_list(const char *path, uid_t owner)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return NULL;
    if (!aot_file_ok(fd, owner)) {
        fprintf(stderr, "m27-aot: %s is not a file of uid %u writable only by it: not used\n", path, (unsigned)owner);
        close(fd);
        return NULL;
    }
    FILE *f = fdopen(fd, "r");
    if (!f) close(fd);
    return f;
}

/* Free space for m27 --aot --auto, which runs at every start-up until it
 * has cached the default set. It starts only with AOT_AUTO_NEED_MB free on
 * the cache directory's volume beyond AOT_AUTO_KEEP_MB: a full default set
 * writes about 3.5 GB (965 caches of the payload's list). While it runs,
 * it starts no further program once less than AOT_AUTO_KEEP_MB is free
 * (each of the up to four running ones may still finish its cache). Either
 * way it writes no marker, so the next start-up tries again, skipping the
 * caches already valid. M27_AOT_FREE_MB=N[,N...] (tests) replaces each
 * measurement in turn with the next value, the last one repeated. */
#define AOT_AUTO_NEED_MB 4096
#define AOT_AUTO_KEEP_MB 2048
static bool aot_space_watch;      /* aot_auto: aot_default checks before each program it starts */
static unsigned aot_space_left;   /* programs not started for lack of space */
static unsigned aot_free_reads;

/* Free megabytes on the volume of the directory the caches go to (cache, else
 * this process's default; its nearest existing ancestor while it does not exist). */
static bool aot_free_mb(const char *cache, uint64_t *mb, char *dir, size_t n)
{
    if (cache) snprintf(dir, n, "%s", cache);
    else if (!m27_aot_write_dir(dir, n)) return false;
    const char *v = m27_opt.aot_free_mb;
    if (v[0]) {
        for (unsigned k = 0; k < aot_free_reads && strchr(v, ','); k++) v = strchr(v, ',') + 1;
        aot_free_reads++;
        *mb = strtoull(v, NULL, 10);
        return true;
    }
    char at[PATH_MAX];
    struct statfs fs;
    snprintf(at, sizeof at, "%s", dir);
    while (statfs(at, &fs) != 0) {
        char *sl = strrchr(at, '/');
        if (errno != ENOENT || !sl || !strcmp(at, "/")) return false;
        if (sl == at) at[1] = 0;   /* "/private": "/" next */
        else *sl = 0;
    }
    *mb = (uint64_t)fs.f_bavail * fs.f_bsize >> 20;
    return true;
}

/* Before --auto starts: true when there is room for the default set. */
static bool aot_space_start(void)
{
    uint64_t mb;
    char dir[PATH_MAX];
    if (!aot_free_mb(NULL, &mb, dir, sizeof dir) || mb >= AOT_AUTO_NEED_MB + AOT_AUTO_KEEP_MB) return aot_space_watch = true;
    fprintf(stderr, "m27-aot: --auto: %llu MB free on the volume of %s, %u MB needed: not run, tried again at the next start-up\n",
            (unsigned long long)mb, dir, AOT_AUTO_NEED_MB + AOT_AUTO_KEEP_MB);
    return false;
}

/* Before aot_default starts a program under --auto: true when it must not (and from then on). */
static bool aot_space_stop(const char *cache)
{
    uint64_t mb;
    char dir[PATH_MAX];
    if (!aot_space_watch) return false;
    if (!aot_space_left) {
        if (!aot_free_mb(cache, &mb, dir, sizeof dir) || mb >= AOT_AUTO_KEEP_MB) return false;
        fprintf(stderr, "m27-aot: --auto: %llu MB free on the volume of %s, under %u MB: no further program is started\n",
                (unsigned long long)mb, dir, AOT_AUTO_KEEP_MB);
    }
    aot_space_left++;
    return true;
}

/* DIR (the lists' or the marker's directory) as a canonical path whose every
 * directory from / is owned by root (or, under M27_AOT_LIST_DIR, the user)
 * and writable by no one else (m27_aot_dir_ok: modes and ACLs); false and a
 * message otherwise. */
static bool aot_dir_ok(const char *dir, char *canon)
{
    char w[512];
    bool test = m27_opt.aot_list_dir[0] != 0;
    if (!realpath(dir, canon)) snprintf(w, sizeof w, "%s: %s", dir, strerror(errno));
    else if (m27_aot_dir_ok(canon, test ? M27_AOT_EXPLICIT : M27_AOT_SYS, geteuid(), w, sizeof w)) return true;
    fprintf(stderr, "m27-aot: %s: not used\n", w);
    return false;
}

/* PATH is a Mach-O with no arm64 or arm64e slice: a native program, which m27 never runs, so it has no
 * cache to make or check (an image may ship a native build of a program its list still names). */
static bool aot_native_only(const char *path)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st;
    uint64_t off, size;
    uint32_t sub;
    char why[160];
    bool r = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
             !m27_macho_choose_slice(fd, (uint64_t)st.st_size, &off, &size, &sub, why, sizeof why) &&
             !strcmp(why, "no arm64/arm64e slice");
    close(fd);
    return r;
}

/* strict (--auto): a list that cannot be read to its end, or a listed file
 * that is not there, fails the run as a failed program does. */
static int aot_default(const char *cache, bool check, bool strict, const char *cpu_spec, uint64_t cpu)
{
    m27_opts_init(NULL);
    const char *given = m27_opt.aot_list_dir[0] ? m27_opt.aot_list_dir : "/usr/lib/m27";
    char dir[PATH_MAX];
    bool dir_ok = aot_dir_ok(given, dir);
    uid_t owner = m27_opt.aot_list_dir[0] ? geteuid() : 0;
    char lpath[1100], spath[1100];
    snprintf(lpath, sizeof lpath, "%s/aot-list", dir_ok ? dir : given);
    snprintf(spath, sizeof spath, "%s/stub-identities", dir_ok ? dir : given);
    bool stubs = false;
    FILE *f = dir_ok ? aot_open_list(lpath, owner) : NULL;
    if (dir_ok && !f && (f = aot_open_list(spath, owner))) stubs = true;
    if (!f) { fprintf(stderr, "m27-aot: no FILE given and neither %s nor %s is usable\n", lpath, spath); return 1; }
    char self[1100];
    if (self_path(self, sizeof self) != 0) { fprintf(stderr, "m27-aot: cannot find this program's path\n"); fclose(f); return 1; }
    char **paths = NULL, *line = NULL;
    size_t cap = 0, np = 0, pcap = 0;
    ssize_t len;
    int missing = 0;
    while ((len = getline(&line, &cap, f)) > 0) {
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
        char *p = line;
        if (!p[0] || p[0] == '#') continue;
        if (stubs) {
            for (int k = 0; k < 3; k++) {
                while (*p && *p != ' ') p++;
                while (*p == ' ') p++;
            }
            if (!*p) continue;
        }
        char path[PATH_MAX];
        struct stat st;
        if (snprintf(path, sizeof path, "%s%s", p[0] == '/' ? "" : "/", p) >= (int)sizeof path || lstat(path, &st) != 0 ||
            !S_ISREG(st.st_mode)) { missing++; continue; }
        if (np == pcap) {
            char **q = realloc(paths, (pcap = pcap ? 2 * pcap : 1024) * sizeof *paths);
            if (!q) { fprintf(stderr, "m27-aot: out of memory\n"); return 1; }
            paths = q;
        }
        if (!(paths[np] = strdup(path))) { fprintf(stderr, "m27-aot: out of memory\n"); return 1; }
        np++;
    }
    free(line);
    bool unread = ferror(f);
    if (unread) fprintf(stderr, "m27-aot: %s: read error\n", stubs ? spath : lpath);
    fclose(f);
    int jobs = 1;
    size_t jl = sizeof jobs;
    if (sysctlbyname("hw.activecpu", &jobs, &jl, NULL, 0) != 0 || jobs < 1) jobs = 1;
    if (jobs > 4) jobs = 4;
    if (check) fprintf(stderr, "m27-aot: no FILE given: checking the %zu programs %s names\n", np, stubs ? spath : lpath);
    else fprintf(stderr, "m27-aot: no FILE given: the %zu programs %s names, %d at a time\n", np, stubs ? spath : lpath, jobs);
    int running = 0, ok = 0, failed = 0, valid = 0, absent = 0, stale = 0, native = 0;
    for (size_t i = 0; i <= np; i++) {
        if (i < np) {
            if (aot_native_only(paths[i])) {
                native++;
                fprintf(stderr, "m27-aot: [%zu/%zu] %s: native (no arm64 slice), nothing to cache\n", i + 1, np, paths[i]);
                continue;
            }
            int r = m27_aot_check_file(paths[i], cache, false, cpu);
            if (check) {
                const char *what = r == 0 ? "valid" : r == 3 ? "missing" : r == 4 ? "stale" : "not checkable";
                fprintf(stderr, "m27-aot: [%zu/%zu] %s: %s\n", i + 1, np, paths[i], what);
                if (r == 0) valid++; else if (r == 3) absent++; else if (r == 4) stale++; else failed++;
                continue;
            }
            if (r == 0) { valid++; fprintf(stderr, "m27-aot: [%zu/%zu] %s: valid, skipped\n", i + 1, np, paths[i]); continue; }
            if (aot_space_stop(cache)) continue;
            fprintf(stderr, "m27-aot: [%zu/%zu] %s\n", i + 1, np, paths[i]);
            char *av[8], cpu_arg[80];
            int n = 0;
            av[n++] = self;
            av[n++] = "--aot";
            if (cache) { av[n++] = "--cache"; av[n++] = (char *)cache; }
            if (cpu_spec) { snprintf(cpu_arg, sizeof cpu_arg, "--cpu=%s", cpu_spec); av[n++] = cpu_arg; }
            av[n++] = "--";
            av[n++] = paths[i];
            av[n] = NULL;
            pid_t pid;
            if (posix_spawn(&pid, self, NULL, NULL, av, *_NSGetEnviron()) != 0) failed++;
            else running++;
        }
        while (running > 0 && (running >= jobs || i == np)) {
            int status;
            pid_t w = wait(&status);
            if (w < 0) { if (errno == EINTR) continue; running = 0; break; }
            running--;
            if (WIFEXITED(status) && WEXITSTATUS(status) == 0) ok++;
            else failed++;
        }
    }
    for (size_t i = 0; i < np; i++) free(paths[i]);
    free(paths);
    if (check) {
        fprintf(stderr, "m27-aot: %d valid, %d missing, %d stale, %d not checkable, %d listed but not present, %d native\n", valid,
                absent, stale, failed, missing, native);
        return (absent || stale || failed) ? 1 : 0;
    }
    fprintf(stderr, "m27-aot: %d programs cached, %d already valid, %d failed, %d listed but not present, %d native\n", ok, valid,
            failed, missing, native);
    return failed || unread || (strict && missing) ? 1 : 0;
}

/* m27 --aot --auto (the m27.aot LaunchDaemon, root): once a user is logged in, the default set, then a marker
 * naming this libm27's generation, so it runs again only after libm27 changes (an update). Under M27_AOT_LIST_DIR
 * (tests) the marker is kept there, any user may run it, and it does not wait. */
static int aot_auto(void)
{
    m27_opts_init(NULL);
    bool test = m27_opt.aot_list_dir[0] != 0;
    if (!test && geteuid() != 0) { fprintf(stderr, "m27-aot: --auto runs as root\n"); return 1; }
    uint8_t g[16];
    if (!m27_aot_generation(g)) { fprintf(stderr, "m27-aot: this m27 build has no LC_UUID\n"); return 1; }
    char want[64], have[64] = "", marker[PATH_MAX + 16], tmp[PATH_MAX + 32], mdir[PATH_MAX];
    int l = snprintf(want, sizeof want, "libm27 ");
    for (int k = 0; k < 16; k++) l += snprintf(want + l, sizeof want - (size_t)l, "%02x", g[k]);
    if (!aot_dir_ok(test ? m27_opt.aot_list_dir : M27_AOT_SYS_DIR, mdir)) return 1;
    snprintf(marker, sizeof marker, "%s/auto-aot.done", mdir);
    uid_t owner = test ? geteuid() : 0;
    int fd = open(marker, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0 && !aot_file_ok(fd, owner)) {   /* a marker others could have written says nothing */
        fprintf(stderr, "m27-aot: --auto: %s is not a file of uid %u writable only by it: ignored\n", marker, (unsigned)owner);
        close(fd);
        fd = -1;
    }
    if (fd >= 0) {
        ssize_t n = read(fd, have, sizeof have - 1);
        close(fd);
        have[n > 0 ? n : 0] = 0;
        char *nl = strchr(have, '\n');
        if (nl) *nl = 0;
        if (!strcmp(have, want)) { fprintf(stderr, "m27-aot: --auto: done already for %s\n", want); return 0; }
    }
    if (!test) {
        struct stat st;
        while (stat("/dev/console", &st) != 0 || st.st_uid < 501) sleep(30);
        sleep(120);   /* the first login's own start-up first */
    }
    if (!aot_space_start()) return 0;
    fprintf(stderr, "m27-aot: --auto: start for %s\n", want);
    int rc = aot_default(NULL, false, true, NULL, m27_cpu_features());
    if (aot_space_left) {
        fprintf(stderr, "m27-aot: --auto: %u programs not started for lack of space: tried again at the next start-up\n", aot_space_left);
        return rc;
    }
    if (rc) {   /* no marker: the next start-up tries again (valid caches are skipped) */
        fprintf(stderr, "m27-aot: --auto: some programs failed or were not found (see above): not marked done for %s\n", want);
        return rc;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", marker);
    fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0 && errno == EEXIST && unlink(tmp) == 0)   /* left by a run that stopped; the directory is checked */
        fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) { fprintf(stderr, "m27-aot: --auto: %s: %s\n", tmp, strerror(errno)); return 1; }
    char line[96];
    int m = snprintf(line, sizeof line, "%s\n", want);
    bool ok = write(fd, line, (size_t)m) == m;
    if (close(fd) != 0 || !ok || rename(tmp, marker) != 0) { fprintf(stderr, "m27-aot: --auto: cannot write %s\n", marker); unlink(tmp); return 1; }
    fprintf(stderr, "m27-aot: --auto: done for %s\n", want);
    return 0;
}

static int aot_main(int argc, char **argv)
{
    /* m27 --aot [--cache DIR] [--cpu=SPEC] [--] BINARY...: generate AOT caches (no execution).
     * --cache names the output directory on the command line: a guarded
     * process (root, for one) ignores M27_CACHE, and would otherwise write
     * into the system directory of the machine it runs on.
     * --cpu names the optional CPU features the code may use (m27/cpufeat.h):
     * host (the default), baseline (the Ivy Bridge set every supported Mac
     * has; what release payloads use, so their caches do not depend on the
     * build machine) or a hexadecimal mask. Each can only drop features this
     * host has: a cache is never made with code this machine cannot run. */
    int bad = 0, k = 2;
    const char *cache = NULL, *cpu_spec = NULL;
    bool check = false;
    if (argc == 3 && !strcmp(argv[k], "--auto")) return aot_auto();
    char abs[PATH_MAX];
    for (; k < argc; k++) {
        if (!strcmp(argv[k], "--check")) check = true;
        else if (!strncmp(argv[k], "--cpu=", 6) && argv[k][6]) cpu_spec = argv[k] + 6;
        else if (!strcmp(argv[k], "--cache")) {
            if (k + 1 >= argc || !argv[k + 1][0]) usage();
            cache = argv[++k];
            if (cache[0] != '/') {          /* relative to where the command was typed */
                char cwd[PATH_MAX];
                if (!getcwd(cwd, sizeof cwd) || snprintf(abs, sizeof abs, "%s/%s", cwd, cache) >= (int)sizeof abs) {
                    fprintf(stderr, "m27-aot: --cache %s: cannot make the path absolute\n", cache);
                    return 1;
                }
                cache = abs;
            }
        } else break;
    }
    m27_opts_init(NULL);
    uint64_t cpu = m27_cpu_features();
    if (cpu_spec) {
        char why[160];
        if (!m27_cpu_profile_parse(cpu_spec, cpu, &cpu, why, sizeof why)) { fprintf(stderr, "m27-aot: %s\n", why); return 64; }
    }
    if (k < argc && !strcmp(argv[k], "--")) k++;
    if (k >= argc) return aot_default(cache, check, false, cpu_spec, cpu);
    m27_opts_init(NULL);
    m27_verbose = 1;
    if (check) {
        int worst = 0;
        for (; k < argc; k++) {
            int r = m27_aot_check_file(argv[k], cache, true, cpu);
            if (r < 0) worst = 1;
            else if (r > worst && worst != 1) worst = r;
        }
        return worst;
    }
    for (; k < argc; k++)
        if (m27_aot_generate_file(argv[k], true, cache, cpu) < 0) bad++;   /* maps a private copy of the file (jit.c) */
    return bad ? 1 : 0;
}

/*
 * CLI / kext-launcher form: m27 [opts] PROGRAM ARGS...
 * The process is m27, so it re-execs itself with the guest's argv and the
 * tag-obfuscation switch; the second stage finds M27_EXEC and runs the
 * guest. libm27_identity.dylib (linked by m27, so its dyld interposers apply
 * process-wide while the main executable stays dyld image 0) presents the
 * guest's path and its carried sections to native code.
 *
 * Anyone can start m27 as its own second stage, so the hand-off carries a
 * path and switches and no trust: stage 2 opens the file, checks the
 * guest's signature on that descriptor (guest_sig.c) and loads the image
 * from it. Stage 1 checks nothing.
 */
int m27_cli_main(int argc, char **argv, char **envp)
{
    m27_phase_mark();
    if (argc >= 2 && !strcmp(argv[1], "--aot")) return aot_main(argc, argv);
    /* M27_EXEC is stage 1's hand-off to stage 2, which stage 1 runs with
     * argv[0] = the program: it is the absolute path stage 1 made of that
     * argv[0]. Any other M27_EXEC was not set by stage 1 for this exec:
     * drop it and start at stage 1. (The comparison is of the two strings,
     * not of the files they name: a program that does not exist is still
     * stage 2's to report, not a reason to read its arguments as m27's.) */
    const char *path = getenv("M27_EXEC");
    char own[1100] = "";
    if (path && argc >= 1 && argv[0]) dyld_abs_path(argv[0], own, sizeof own);
    if (path && (path[0] != '/' || strcmp(own, path) != 0)) {
        unsetenv("M27_EXEC");
        path = NULL;
    }
    if (!path) {
        /* The options go to stage 2 as letters (v, V, i, s, u, as in
         * M27_FLAGS) in M27_EXEC_FLAGS, apart from an inherited M27_FLAGS:
         * stage 2 honours each where its tier honours the environment
         * switch of the same effect, while M27_FLAGS is all or nothing
         * (trust.c). M27Exec's "#! /usr/libexec/m27 --" line makes the
         * routed file argv[i] after "--", so a file named like an option is
         * still the program. */
        static const char letters[] = "vVisu";
        bool on[sizeof letters - 1] = {false};
        int i = 1;
        for (; i < argc && argv[i][0] == '-'; i++) {
            if (!strcmp(argv[i], "-v")) on[0] = true;
            else if (!strcmp(argv[i], "-vv")) on[0] = on[1] = true;
            else if (!strcmp(argv[i], "--interp")) on[2] = true;
            else if (!strcmp(argv[i], "--stats")) on[3] = true;
            else if (!strcmp(argv[i], "--allow-unsigned")) on[4] = true;
            else if (!strcmp(argv[i], "--")) { i++; break; }
            else usage();
        }
        if (i >= argc) usage();
        char flags[sizeof letters] = "";
        for (size_t k = 0, n = 0; k < sizeof on; k++) if (on[k]) flags[n++] = letters[k];
        char self[1100];
        if (self_path(self, sizeof self) != 0) { fprintf(stderr, "m27: cannot find own path\n"); return 126; }
        /* The guest's path as dyld would present it had the kernel run the program. */
        char abs[1100];
        dyld_abs_path(argv[i], abs, sizeof abs);
        setenv("M27_EXEC", abs, 1);
        setenv("M27_EXEC_FLAGS", flags, 1);
        setenv(M27_TAG_ENV, "YES", 1);
        execv(self, argv + i);
        perror("m27: re-exec");
        return 126;
    }
    char guest_path[1100];
    snprintf(guest_path, sizeof guest_path, "%s", path);
    m27_opts_init_cli(getenv("M27_FLAGS"), getenv("M27_EXEC_FLAGS"));
    unsetenv("M27_EXEC");
    unsetenv("M27_EXEC_FLAGS");
    unsetenv("M27_FLAGS");
    unsetenv(M27_TAG_ENV);
    /* a hand-off stage 1 did not make may lack the switch */
    if (plain_tags() == 0) {
        m27_diag_prefix(M27_DIAG);
        fprintf(M27_DIAG, "%s: started without " M27_TAG_ENV " (not by `m27 PROGRAM`): ObjC tagged pointers are "
                "obfuscated, which translated ObjC and Swift code does not handle\n", guest_path);
    }
    /* This process has m27's code identity, not the guest's, and nothing
     * before this point is evidence about the file: check the guest's own
     * signature here (guest_sig.c), on the descriptor run_guest hands to
     * the loader. */
    int fd = open(guest_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return refuse(guest_path, "open %s: %s", guest_path, strerror(errno));
    if (m27_guest_sig_enforce(fd, guest_path) != 0) return 126;
    /* The kernel named this process after m27's file. Its long name (p_name:
     * proc_name, proc_pidinfo's pbi_name) is settable, as setprogname does:
     * give it the program file's own name, as an exec of the program would.
     * p_comm stays "m27". */
    char real[MAXPATHLEN];
    const char *base = fcntl(fd, F_GETPATH, real) == 0 ? real : guest_path;
    base = strrchr(base, '/') ? strrchr(base, '/') + 1 : base;
    int procname[2] = {CTL_KERN, KERN_PROCNAME};
    sysctl(procname, 2, NULL, NULL, (void *)base, strlen(base));
    return run_guest(guest_path, fd, M27_ENTRY_CLI, argc, argv, envp);
}

/*
 * Embedded form: this process's main executable is a fat file whose x86_64
 * slice is the m27 stub and whose arm64e slice is the program itself. The
 * kernel already recorded the program's path, name and code signature
 * (the stub slice is signed with the program's identifier and
 * entitlements, and carries the sections native code reads from the main
 * executable: tools/m27-embed CARRY), so no identity interposition is
 * needed. The ObjC tagged-pointer switch must be on before libobjc
 * initialises. A translated parent's exec passes it (process_identity.c),
 * so libobjc's obfuscator is already zero at main and the program runs in
 * the process its parent exec'd: launchd, RunningBoard and LaunchServices
 * see one exec per spawn, as natively. Otherwise (a native parent) one
 * re-exec sets it; it execs the path the kernel was given (apple[]
 * "executable_path="), so the process name and dyld's executable path stay
 * what the caller's exec made them. If that path no longer names this file
 * (a link repointed since the exec), it execs the vnode's own path as the
 * kernel resolves it, and never another file.
 *
 * A process whose credentials changed at exec (set-user-ID, set-group-ID)
 * does not re-exec: a second exec by path would hand the caller, who may
 * own a link in that path, the choice of what runs with those credentials,
 * and where issetugid() is set libobjc ignores its environment, so the
 * switch could not take effect anyway. Such a program runs with obfuscated
 * tagged pointers unless its stub is marked __m27_noreexec
 * (docs/security-model.md, limitations).
 *
 * The ARM slice is read from a descriptor proven to be the file the kernel
 * is running (self_vnode), never from whatever the executable's path names
 * by the time it is opened.
 */
/*
 * PID 1 (launchd) starts with no descriptors: m27's own diagnostics go to
 * the console on a high close-on-exec descriptor. Its switches come from the
 * boot arguments (m27_opts_parse: m27=FLAGS with v/V/i/s as for the CLI,
 * m27_verbose=N, and m27_<knob>=1 as in every process).
 */
static void pid1_setup(void)
{
    if (fcntl(2, F_GETFD) == -1) {
        int fd = open("/dev/console", O_WRONLY | O_NOCTTY | O_CLOEXEC);
        if (fd >= 0) {
            int hi = fcntl(fd, F_DUPFD_CLOEXEC, 200);
            if (hi >= 0) { close(fd); fd = hi; }
            FILE *f = fdopen(fd, "w");
            if (f) { setvbuf(f, NULL, _IOLBF, 0); stderr = f; }
        }
    }
}

static void pid1_report(void)
{
    char on[256] = "";
    static const struct { const char *n; const bool *v; } k[] = {
        {"nx_stats", &m27_opt.nx_stats}, {"crash_trace", &m27_opt.crash_trace}, {"jit_helpers_only", &m27_opt.jit_helpers_only},
        {"no_aot", &m27_opt.no_aot}, {"no_chain", &m27_opt.no_chain}, {"no_msgsend", &m27_opt.no_msgsend},
        {"no_closures", &m27_opt.no_closures}, {"no_swiftreg", &m27_opt.no_swiftreg},
        {"no_block_thunks", &m27_opt.no_block_thunks}, {"aot_learn", &m27_opt.aot_learn}, {"aot_use", &m27_opt.aot_use},
        {"no_libval", &m27_opt.no_libval}, {"bridge_stats", &m27_opt.bridge_stats}, {"bridge_check", &m27_opt.bridge_check},
        {"no_ifunits", &m27_opt.no_ifunits}, {"libval_user", &m27_opt.libval_user}};
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (*k[i].v) snprintf(on + strlen(on), sizeof on - strlen(on), "%s%s", on[0] ? "," : "", k[i].n);
    fprintf(stderr, "m27: PID 1 running translated (verbose=%d jit=%d opts=%s)\n", m27_opt.verbose, !m27_opt.interp,
            on[0] ? on : "none");
}

/* A start-up refusal: the line to m27's diagnostics, and its public record (m27_refusal_record, kind
 * startup, keyed by the program's path) for the unified log (a sandboxed daemon's stderr goes nowhere and
 * its private records show nothing); status 126. */
static int refuse(const char *exe, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static int refuse(const char *exe, const char *fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    m27_diag_prefix(M27_DIAG);
    fprintf(M27_DIAG, "%s\n", line);
    fflush(M27_DIAG);
    m27_refusal_log_init();
    m27_refusal_record("startup", exe, line);
    return 126;
}

int m27_self_main(int argc, char **argv, char **envp, char **apple)
{
    char exe[1100], vpath[MAXPATHLEN], self[64];
    m27_phase_mark();
    int pid1 = getpid() == 1;
    if (pid1) pid1_setup();
    uint32_t esz = sizeof exe;
    if (_NSGetExecutablePath(exe, &esz) != 0) {
        fprintf(stderr, "m27: cannot find own path\n");
        return 126;
    }
    dev_t dev = 0;
    ino_t ino = 0;
    if (!self_vnode(apple, &dev, &ino, vpath, sizeof vpath)) {
        return refuse(exe, "%s: the kernel does not say which file this process runs; refusing to run", exe);
    }
    /* the re-exec's loop guard: this file, whatever path reaches it */
    snprintf(self, sizeof self, "%llu:%llu", (unsigned long long)dev, (unsigned long long)ino);
    const char *kpath = exe;
    for (char **a = apple; a && *a; a++)
        if (!strncmp(*a, "executable_path=", 16) && (*a)[16]) { kpath = *a + 16; break; }
    const char *stage = getenv("M27_SELF");
    /* Programs that do not use ObjC (no libobjc/CoreFoundation/Foundation;
     * m27-embed marks their stub with __TEXT,__m27_noreexec) need no
     * tagged-pointer switch, and their re-exec would look to launchd like the
     * spawn of an xpcproxy-managed service. */
    unsigned long marker = 0;
    int noreexec = getsectiondata((const struct mach_header_64 *)_NSGetMachExecuteHeader(), "__TEXT",
                                  "__m27_noreexec", &marker) != NULL;
    /* 1: the exec passed the switch and libobjc took it: no re-exec. */
    int tags = plain_tags();
    bool setid = issetugid() || getuid() != geteuid() || getgid() != getegid();
    /* PID 1 does not re-exec: dyld's PID-1 bootstrap (Preboot, cryptex
     * graft) runs once, and launchd itself does not touch ObjC objects. */
    if (!pid1 && !noreexec && !setid && tags != 1) {
        if (!stage || strcmp(stage, self) != 0) {
            const char *target = names_vnode(kpath, dev, ino) ? kpath : names_vnode(vpath, dev, ino) ? vpath : NULL;
            int e = ENOENT;
            if (target) {
                setenv("M27_SELF", self, 1);
                setenv(M27_TAG_ENV, "YES", 1);
                extern char **environ;
                execve(target, argv, environ);
                e = errno;
            }
            /* exec refused (e.g. resource limits), or no path names this file any more: run with obfuscated tags */
            fprintf(stderr, "m27: %s: re-exec failed (%s); ObjC tagged pointers stay obfuscated, which translated "
                    "ObjC and Swift code does not handle\n", exe, strerror(e));
        } else if (tags == 0) {
            /* re-exec'd (or started with M27_SELF naming this file), and libobjc still obfuscates */
            fprintf(stderr, "m27: %s: ObjC tagged pointers are still obfuscated after the re-exec with " M27_TAG_ENV
                    ", which translated ObjC and Swift code does not handle\n", exe);
        }
    }
    unsetenv("M27_SELF");
    unsetenv(M27_TAG_ENV);
    m27_opts_init(getenv("M27_FLAGS"));
    if (pid1) pid1_report();
    /* exe is the path the exec was given, made absolute. What it names now
     * need not be what the kernel started: load only this process's own file. */
    int fd = open(exe, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0) {
        return refuse(exe, "open %s: %s", exe, strerror(errno));
    }
    if (fstat(fd, &st) != 0 || st.st_dev != dev || st.st_ino != ino) {
        return refuse(exe, "%s no longer names the file this process runs; refusing to load its ARM code from another file", exe);
    }
    /* The slice is taken once, here, and left for the loader. It is authenticated first, before anything
     * the environment selects can load: its signature verified and its cdhash the one the stub names (the
     * loader's gate asks again and gets the same answer). Its policy then decides which switches stand. */
    char w[600];
    m27_slice *sl = m27_slice_open(fd, w, sizeof w);
    if (!sl || m27_libval_stub_bound(sl, w, sizeof w) != 0) {
        m27_slice_close(sl);
        return refuse(exe, "%s: %s", exe, w);
    }
    m27_guest_switches_for(&sl->sig);
    m27_slice_hand(sl);
    return run_guest(exe, fd, M27_ENTRY_EMBEDDED, argc, argv, envp);
}

/* fd: the open main executable, checked by the caller; the loader takes it.
 * entry: which front end started the process (M27_ENTRY_CLI, M27_ENTRY_EMBEDDED). */
/* The CPU profile (docs/releases.md): libm27 and translated code use SSSE3, SSE4.1, SSE4.2, POPCNT
 * and CMPXCHG16B (x86-64-v2), and 128-bit atomics rely on movdqa being single-copy atomic, which
 * Intel guarantees on CPUs that enumerate AVX. Rosetta enumerates no AVX; it runs the x86-64-v2
 * subset and is where the tests run, so AVX is required on Intel hardware only. */
static const char *cpu_profile_missing(void)
{
    unsigned a, b, c, d;
    if (!__get_cpuid(1, &a, &b, &c, &d)) return "CPUID leaf 1";
    if (!(d & bit_SSE2)) return "SSE2";
    if (!(c & bit_SSE3)) return "SSE3";
    if (!(c & bit_SSSE3)) return "SSSE3";
    if (!(c & bit_CMPXCHG16B)) return "CMPXCHG16B";
    if (!(c & bit_SSE41)) return "SSE4.1";
    if (!(c & bit_SSE42)) return "SSE4.2";
    if (!(c & bit_POPCNT)) return "POPCNT";
    int translated = 0;
    size_t n = sizeof translated;
    if (sysctlbyname("sysctl.proc_translated", &translated, &n, NULL, 0) != 0) translated = 0;
    if (!translated && !(c & bit_AVX)) return "AVX";
    return NULL;
}

static int run_guest(const char *path, int fd, int entry, int argc, char **argv, char **envp)
{
    const char *missing = cpu_profile_missing();
    if (missing) {
        fprintf(stderr, "m27: this CPU lacks %s; m27 needs an Intel CPU with AVX (Sandy Bridge or later)\n", missing);
        return 126;
    }
    g_argc = argc; g_argv = argv; g_envp = envp;
    m27_opts_init(NULL);          /* the front end already took the snapshot */
    m27_verbose = m27_opt.verbose;
    if (m27_opt.interp) m27_use_jit = 0;
    m27_fork_init();

    m27_install_fault_handler();
    m27_phase_begin();
    extern void m27_commpage_init(void);
    m27_commpage_init();
    if (m27_opt.watchdog) { signal(SIGALRM, watchdog); alarm(m27_opt.watchdog); }
    m27_bridge_init();            /* plan table, interface units, m27_bridge_stats */
    m27_phase("bridge");
    /* The code cache (translated code and the native-callable thunks) is
     * mapped before the guest runs, also for --interp: a sandbox the guest
     * applies later may deny dynamic code. Without it m27_use_jit drops to 0. */
    m27_jit_init();
    m27_phase("jit");
    /* images with Swift metadata are mapped with room for their island entries (macho.c) */
    m27_island_reserve = !m27_opt.no_swift_thunks && m27_have_thunks();
    m27_island_note = m27_log_line;
    /* generated thunk pairs: before the main image sets library validation */
    m27_thunks_init();
    m27_native_preload_init(path);  /* per-program native libraries, same constraint */
    m27_phase("thunks");

    /* Publish the resolver before loading: a native initializer can query a
     * just-mapped guest dependency before its application entry point runs. */
    void (*identity_lookup)(m27_identity_lookup_fn) =
        (void (*)(m27_identity_lookup_fn))dlsym(RTLD_DEFAULT, "m27_identity_set_image_lookup");
    if (identity_lookup) identity_lookup(m27_identity_guest_image);
    /* the real path of the file being loaded: the kernel's path for this
     * descriptor, not a second resolution of PATH (the loader closes fd) */
    char err[512], real[MAXPATHLEN];
    if (fcntl(fd, F_GETPATH, real) != 0 && !realpath(path, real)) snprintf(real, sizeof real, "%s", path);
    m27_image *img = m27_load_main_image(path, fd, entry, err, sizeof err);
    if (!img) return refuse(path, "%s", err);
    m27_phase("load");
    /* PATH is absolute and unresolved, as dyld presents the main executable */
    extern char m27_guest_exec_path[1024], m27_guest_image_path[1024];
    snprintf(m27_guest_exec_path, sizeof m27_guest_exec_path, "%s", path);
    snprintf(m27_guest_image_path, sizeof m27_guest_image_path, "%s", real);
    /* native lookups on the main executable's header fall back to the guest's
     * mapped image (src/process_identity.c, linked by m27 and m27-stub) */
    void (*identity_image)(const void *) = (void (*)(const void *))dlsym(RTLD_DEFAULT, "m27_identity_image");
    if (identity_image) identity_image((const void *)(uintptr_t)img->base);
    /* os_log records whose dso is a guest image are composed in process (src/oslog.c) */
    void (*oslog_hook)(int (*)(const void *), int (*)(const void *, size_t)) =
        (void (*)(int (*)(const void *), int (*)(const void *, size_t)))dlsym(RTLD_DEFAULT, "m27_identity_oslog_hook");
    if (oslog_hook) oslog_hook(oslog_is_guest, oslog_immutable);
    m27_native_bundles_init();
    if (m27_verbose)
        fprintf(stderr, "m27: loaded %s at %#llx (slide %#llx): %llu rebases, %llu binds, %llu auth, %llu unresolved\n",
                path, (unsigned long long)img->base, (unsigned long long)img->slide, (unsigned long long)img->n_rebase,
                (unsigned long long)img->n_bind, (unsigned long long)img->n_auth, (unsigned long long)img->n_unresolved);
    if (m27_verbose) {
        static const char *const lv[] = {"undecided", "off", "on (kernel)"};
        int m = m27_libval_mode();
        fprintf(stderr, "m27: library validation %s (%s)\n", lv[m >= 0 && m <= 2 ? m : 0], m27_libval_reason());
    }
    if (!img->entry) { fprintf(stderr, "m27: %s has no LC_MAIN entry point\n", path); return 126; }

    /* getprogname is the basename of argv[0], as libc's startup made it for
     * this argv; an empty argv (argc 0, argv[0] NULL) is legal: name the
     * process after the file. Not setprogname(), which also renames the
     * process in the kernel (KERN_PROCNAME): natively that name stays the
     * file's own. */
    const char *name = argc > 0 && argv[0] ? argv[0] : path;
    *_NSGetProgname() = (char *)(strrchr(name, '/') ? strrchr(name, '/') + 1 : name);
    m27_aot_use_init();
    if (m27_opt.stats) { atexit(print_stats); extern void m27_nx_stats_atexit(void); m27_nx_stats_atexit(); }

    static char exe_path[1100];
    snprintf(exe_path, sizeof exe_path, "executable_path=%s", path);
    g_apple[0] = exe_path;

    /* guest dylibs bottom-up, then the main executable */
    m27_phase("bound");
    m27_run_initializers();
    m27_phase("main");
    uint64_t args[4] = {(uint64_t)argc, (uint64_t)(uintptr_t)argv, (uint64_t)(uintptr_t)envp, (uint64_t)(uintptr_t)g_apple};
    uint64_t rc = m27_call_guest(m27_current(), img->entry, args, 4);
    exit((int)rc);
}
