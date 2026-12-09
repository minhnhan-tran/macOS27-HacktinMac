/* tests/guest/guestbt.sh: a fatal fault in native code (strlen of a bad pointer) three guest frames deep
 * (main -> a -> b -> c). Prints the file vmaddr of a, b and c first so the script can check that the
 * crash trace's guest frames name each of them. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <mach-o/dyld.h>

static const char *volatile bad = (const char *)8;

/* each frame does work after its call so the call is not a tail call and the frame stays on the chain */
/* x0 at the fault is the bad pointer; the report dumps the 32 bytes behind x1 (a readable guest stack slot) */
__attribute__((noinline)) static int c(int n) { int r = (int)strlen(bad); return r + n; }
__attribute__((noinline)) static int b(int n) { int r = c(n + 1); return r * 3 + n; }
__attribute__((noinline)) static int a(int n) { int r = b(n + 1); return r * 5 + n; }

int main(void)
{
    intptr_t slide = _dyld_get_image_vmaddr_slide(0);
    fprintf(stderr, "frames a=%#lx b=%#lx c=%#lx\n", (unsigned long)((uintptr_t)a - slide),
            (unsigned long)((uintptr_t)b - slide), (unsigned long)((uintptr_t)c - slide));
    int r = a(1);       /* not a tail call: main keeps its frame on the chain */
    printf("%d\n", r);
    return r & 1;
}
