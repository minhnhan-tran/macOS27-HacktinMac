"""edit_vce_irq.py KC: AtiFbInterrupt::enable(void*) always re-runs doEnable() (edits/system-kc.json), in AMDSupport's
member of the System kernel collection darwin27-kernel linked. The file is edited in place.

At WindowServer's first framebuffer open the VCE encoder engine is powered down, so the timestamp-interrupt enable
write for its source (VCE_SYS_INT_EN, 0x21500) is lost while the source's enabled flag (+0x84) is set. The first
encode session's enable() then skipped doEnable() on that flag and every waitForStamp ran to its 5 s timeout. The
`jne` that skips it (enable+0xca) becomes two nops; doEnable() is a read-modify-write of the enable register that
sets the flag itself. Exactly one match in AMDSupport's __text, or it refuses; an already edited collection is left
as it is. Standard library only (runs in the builder VM's and the Recovery's Python)."""
import struct
import sys

MEMBER = b'com.apple.kext.AMDSupport'
FIND = bytes.fromhex('488b45d08a80840000002401' '0fb6c831c039c8750b488b7dd0e8')
DONE = bytes.fromhex('488b45d08a80840000002401' '0fb6c831c039c89090488b7dd0e8')
JNE = 19                                      # offset of `75 0b` in FIND
MH_MAGIC_64, CPU_X86_64, MH_FILESET = 0xfeedfacf, 0x01000007, 12
LC_SEGMENT_64, LC_FILESET_ENTRY = 0x19, 0x80000035


def commands(data, at):
    magic, cpu, _, filetype, ncmds, sizeofcmds = struct.unpack_from('<6I', data, at)
    if magic != MH_MAGIC_64 or cpu != CPU_X86_64:
        raise SystemExit('edit_vce_irq: not an x86_64 Mach-O at %#x' % at)
    o, end = at + 32, at + 32 + sizeofcmds
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', data, o)
        if size < 8 or o + size > end:
            raise SystemExit('edit_vce_irq: invalid load commands at %#x' % at)
        yield cmd, o, size
        o += size


def text(data):
    """(file offset, size) of AMDSupport's __text in the collection."""
    if struct.unpack_from('<I', data, 12)[0] != MH_FILESET:
        raise SystemExit('edit_vce_irq: not a kernel collection')
    member = None
    for cmd, o, size in commands(data, 0):
        if cmd == LC_FILESET_ENTRY:
            fileoff, name_at = struct.unpack_from('<QI', data, o + 16)
            if data[o + name_at:o + size].split(b'\0', 1)[0] == MEMBER:
                member = fileoff
    if member is None:
        raise SystemExit('edit_vce_irq: the collection has no %s' % MEMBER.decode())
    hits = []
    for cmd, o, size in commands(data, member):
        if cmd == LC_SEGMENT_64:
            for i in range(struct.unpack_from('<I', data, o + 64)[0]):
                s = o + 72 + 80 * i
                if data[s:s + 16].rstrip(b'\0') == b'__text':
                    hits.append((struct.unpack_from('<I', data, s + 48)[0], struct.unpack_from('<Q', data, s + 40)[0]))
    if len(hits) != 1:
        raise SystemExit('edit_vce_irq: %d __text sections in %s, want 1' % (len(hits), MEMBER.decode()))
    off, size = hits[0]
    if off + size > len(data):
        raise SystemExit('edit_vce_irq: __text past the end of the collection')
    return off, size


def sites(data, pattern, lo, hi):
    out, i = [], data.find(pattern, lo, hi)
    while i >= 0:
        out.append(i)
        i = data.find(pattern, i + 1, hi)
    return out


def edit(data):
    """(edited bytes, file offset of the jne), or (DATA, None) when it is already edited."""
    lo, size = text(data)
    found, done = sites(data, FIND, lo, lo + size), sites(data, DONE, lo, lo + size)
    if not found and len(done) == 1:
        return data, None
    if len(found) != 1 or done:
        raise SystemExit('edit_vce_irq: %d matches of enable(void*)\'s flag check in AMDSupport (%d edited), want 1'
                         % (len(found), len(done)))
    at = found[0] + JNE
    return data[:at] + b'\x90\x90' + data[at + 2:], at


if __name__ == '__main__':
    path = sys.argv[1]
    with open(path, 'r+b') as f:
        data = f.read()
        out, at = edit(data)
        if at is None:
            print('edit_vce_irq: AMDSupport enable(void*) already re-runs doEnable()')
        else:
            f.seek(at)
            f.write(out[at:at + 2])
            print('edit_vce_irq: AMDSupport enable(void*) jne at file offset %#x -> nop nop' % at)
