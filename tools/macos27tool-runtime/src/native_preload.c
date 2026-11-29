/*
 * m27 — per-program native libraries (m27/bridge.h: m27_native_preload_init).
 *
 * A native x86_64 library NAME.dylib in the native directory loads into the
 * programs its NAME.programs file lists (one absolute path per line, '#'
 * starts a comment), and into no other. It loads at the same point as the
 * thunk libraries (thunks.c): before the main image binds, because after that
 * a platform or hardened guest has library validation on (src/libval.c) and
 * the kernel would refuse an ad hoc library.
 *
 * The directory is /usr/lib/m27/native, or DIR/native when the open-tier
 * M27_IF_DIR=DIR names the interface-unit directory (so it is ignored exactly
 * when M27_IF_DIR is, docs/security-model.md). Both files open under the
 * interface-unit trust rules (m27_aot_open_trusted). Nothing here is fatal: a
 * library that is refused or fails to load is named on the log and skipped.
 */
#include "m27/runtime.h"
#include "m27/bridge.h"
#include <dirent.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PROGRAMS_MAX (64 * 1024)

/* Does the list (NUL-terminated text) name `path` or `real` on a line of its own? */
static bool lists_program(char *text, const char *path, const char *real)
{
    for (char *line = text, *next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        while (*line == ' ' || *line == '\t') line++;
        size_t l = strlen(line);
        while (l && (line[l - 1] == ' ' || line[l - 1] == '\t' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l || line[0] != '/') continue;
        if (!strcmp(line, path) || (real && !strcmp(line, real))) return true;
    }
    return false;
}

/* Reads NAME.programs (trusted) and says whether it lists this program. */
static bool wanted(const m27_aot_dir *dir, const char *base, const char *path, const char *real)
{
    char name[NAME_MAX + 1], why[512];
    if ((size_t)snprintf(name, sizeof name, "%s.programs", base) >= sizeof name) return false;
    struct stat st;
    int fd = m27_aot_open_trusted(dir, name, &st, why, sizeof why);
    if (fd < 0) {
        if (why[0]) M27_LOG(1, "native library %s/%s.dylib: program list refused: %s\n", dir->path, base, why);
        return false;
    }
    bool hit = false;
    if (st.st_size > 0 && st.st_size <= PROGRAMS_MAX) {
        char *text = malloc((size_t)st.st_size + 1);
        if (text) {
            size_t got = 0;
            while (got < (size_t)st.st_size) {
                ssize_t r = read(fd, text + got, (size_t)st.st_size - got);
                if (r <= 0) break;
                got += (size_t)r;
            }
            text[got] = 0;
            hit = got == (size_t)st.st_size && lists_program(text, path, real);
            free(text);
        }
    }
    close(fd);
    return hit;
}

void m27_native_preload_init(const char *program)
{
    if (!program || !program[0]) return;
    char realbuf[PATH_MAX];
    const char *real = realpath(program, realbuf);
    if (program[0] != '/') {                    /* a relative path names the program by its real path only */
        if (!real) return;
        program = real;
    }
    m27_aot_dir dir;
    char why[512];
    if (!m27_if_dirs_for(m27_env_tier(), m27_opt.if_dir, &dir, why, sizeof why)) return;
    if (dir.kind == M27_AOT_SYS_RO) {
        snprintf(dir.path, sizeof dir.path, "%s", M27_NATIVE_SYS_DIR);
    } else if (strlen(dir.path) + sizeof "/native" > sizeof dir.path) {
        return;
    } else {
        strcat(dir.path, "/native");
    }
    DIR *d = opendir(dir.path);
    if (!d) return;                             /* the usual case: no per-program libraries */
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l <= 6 || e->d_name[0] == '.' || strcmp(e->d_name + l - 6, ".dylib")) continue;
        char base[NAME_MAX + 1];
        snprintf(base, sizeof base, "%.*s", (int)(l - 6), e->d_name);
        if (!wanted(&dir, base, program, real)) continue;
        struct stat st;
        int fd = m27_aot_open_trusted(&dir, e->d_name, &st, why, sizeof why);
        if (fd < 0) {
            M27_LOG(0, "native library %s/%s refused: %s\n", dir.path, e->d_name, why[0] ? why : "not found");
            continue;
        }
        close(fd);
        char path[2048];
        if ((size_t)snprintf(path, sizeof path, "%s/%s", dir.path, e->d_name) >= sizeof path) continue;
        if (!dlopen(path, RTLD_NOW | RTLD_LOCAL)) {
            M27_LOG(0, "native library %s not loaded: %s\n", path, dlerror());
            continue;
        }
        M27_LOG(1, "native library %s loaded for %s\n", path, program);
    }
    closedir(d);
}
