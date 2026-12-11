"""Rewrites AMDMTLBronzeDriver's -[BronzeMtlDevice supportsSharedStorageHeapResources] to return YES.

The Tahoe driver reads the answer from a per-device capability byte, which is 0 on the RX 580, so Metal refuses
every MTLHeap in MTLStorageModeShared ("Heap Descriptor Validation: Shared storage mode disallowed", an abort in
-[MTLHeapDescriptorInternal validateWithDevice:]). macOS 27's MetalPerformanceShadersGraph allocates its memref heaps
Shared unconditionally (-[MPSGraphExecutable createMemrefHeap]), so mediaanalysisd and every other MPSGraph client
on the RX 580 abort. Shared resources (buffers and textures) already work on this GPU; on the PC, with the getter
returning YES, Shared heaps allocate and an MPSGraph 64x64 matmul and a Shared heap texture both check out.

The 21-byte getter body (`mov rax, [rip+ivar]; movsx eax, byte [rdi+rax+0x25a0]`) becomes `mov eax, 1` padded with
NOPs inside the same prologue/epilogue. Usage: shared_heaps.py FILE   (in place; refuses unless the original
sequence occurs exactly once)"""
import sys

# push rbp; mov rbp,rsp; mov rax,[rip+0x3307243f]; movsx eax,byte [rdi+rax+0x25a0]; pop rbp; ret
OLD = bytes.fromhex('554889e5' '488b053f240733' '0fbe8407a0250000' '5d' 'c3')
# push rbp; mov rbp,rsp; mov eax,1; nop dword [rax+rax+0] (8-byte NOP); nop word (2 bytes); pop rbp; ret
NEW = bytes.fromhex('554889e5' 'b801000000' '0f1f840000000000' '6690' '5d' 'c3')


def patch(data):
    assert len(OLD) == len(NEW) == 21
    out = bytearray(data)
    n, at = out.count(OLD), out.find(OLD)
    if n != 1:
        if out.count(NEW) == 1:
            raise SystemExit('shared_heaps: supportsSharedStorageHeapResources already patched')
        raise SystemExit(f'shared_heaps: supportsSharedStorageHeapResources: {n} matches, want 1')
    out[at:at + len(OLD)] = NEW
    return bytes(out)


if __name__ == '__main__':
    p = sys.argv[1]
    d = open(p, 'rb').read()
    open(p, 'wb').write(patch(d))
