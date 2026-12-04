"""Rewrites AMDMTLBronzeDriver's -[BronzeMtlDevice newBufferWithLength:options:] and
-[BronzeMtlDevice newBufferWithBytes:length:options:] so a Managed buffer (MTLResourceStorageModeManaged, 0x10) is
created Shared (0x00). macOS 27's QuartzCore writes Liquid Glass vertex/uniform ring buffers after (or outside) its
didModifyRange: flushes; on a discrete GPU a Managed buffer then reaches the GPU stale on alternate frames (ABAB glass
flicker). Shared buffers are GPU-visible system memory: nothing to flush.

Each site's 22-byte argument setup for the inner initializer call is re-encoded to the same registers plus
`and r9b, 0xef` (clears storage bit 4 only: Managed -> Shared, Private 0x20 untouched, cache/hazard bits kept).
Usage: managed_to_shared.py FILE   (in place; refuses unless each original sequence occurs exactly once)"""
import sys

SITES = {
    # newBufferWithLength:options:  opts in rbx, len in r14, device in r15
    'newBufferWithLength:options:': (
        '48c7042400000000' '4889c7' '4c89fa' '31c9' '4d89f0' '4989d9',
        '4889c7' '4c89fa' '31c9' '48890c24' '4d89f0' '4989d9' '4180e1ef'),
    # newBufferWithBytes:length:options:  opts in r15, len in rbx, device in r12
    'newBufferWithBytes:length:options:': (
        '48c7042400000000' '4889c7' '4c89e2' '31c9' '4989d8' '4d89f9',
        '4889c7' '4c89e2' '31c9' '48890c24' '4989d8' '4d89f9' '4180e1ef'),
}


def patch(data):
    out = bytearray(data)
    for name, (old, new) in SITES.items():
        old, new = bytes.fromhex(old), bytes.fromhex(new)
        assert len(old) == len(new) == 22, name
        n, at = out.count(old), out.find(old)
        if n != 1:
            if out.count(new) == 1:
                raise SystemExit(f'managed_to_shared: {name} already patched')
            raise SystemExit(f'managed_to_shared: {name}: {n} matches, want 1')
        out[at:at + 22] = new
    return bytes(out)


if __name__ == '__main__':
    p = sys.argv[1]
    d = open(p, 'rb').read()
    open(p, 'wb').write(patch(d))
