# Runtime issues and measured scope

## Report-only for every uncertified and known-wrong Swift value

Since 75d8039 an uncertified value was refused unless its types were on a
list taken from one boot's logs, and since 63c872d values its new rules call
known-wrong were refused in report-only mode too. Applications that ran on
the 2026-11-14 runtime aborted at open: Weather, Font Book and System
Settings (unlisted types, a known-wrong Optional, a child task's result).
Every uncertified or known-wrong value is again reported once and passed as
found; strict mode (M27_SWIFT_VALUE_STRICT, tests) still refuses them. The
list now only marks the report line. Measured on the laptop (26B131, with
the walk-order and multi-payload enum fixes): Weather, Maps, System
Settings, Font Book and Control Center stay up after opening. Limits: a
value passed as found can still be misread by native code; the constructed
cases in guest/svpolicy (task, unreflected, unrefopt) fault after the report
instead of aborting at it.

## Runtime-laid multi-payload enums with several empty cases

A guest enum with two or more payload cases, one of them a resilient native
type, is laid out at run time by the native runtime
(swift_initEnumMetadataMultiPayload): an extra tag byte after the largest
payload, the empty cases sharing tags with their index in the payload area,
the unused tag values its extra inhabitants. Its witnesses are the runtime's,
and guest code reaches its case only through them, so the tag and the empty
cases are one encoding on both sides. The walk accepted this layout only
with at most one empty case; with more (Weather 26B131: a 33-byte view-state
enum, two payloads and three empty cases, xi 253, at offset 16 of a struct
whose Optional guest code copies through a native witness) it called the
value unresolved, and since the type was on no report-only list the process
aborted at start. The rule now takes any number of empty cases with the
runtime's tag count (Enum.cpp getEnumTagCounts), confirms an empty case by
swift_getEnumCaseMultiPayload, and walks an active payload as before, so
such a value is certified, not reported. Test: `guest/svmpenum` (refused
before, equal to native under JIT, `--interp`, AOT and strict after);
`guest/svguest` without rows now passes for the same reason. Limits: one
extra tag byte only (fewer than 256 tags); a compiler-laid enum is still
rule C's; the laptop run of Weather is not yet recorded here.

## Report-only Swift values: patches from the walk after the report

63c872d moved the partial walk in certified_patches ahead of the report so
that its flags could choose the refusal reason; the same walk's result also
became the patches applied to a value passed as found. With that order a
Catalyst SwiftUI app (Maps, 26B131) faulted on open in a native preference
lookup during layout, right after the report-only survey of
UIKit._Glass._GlassVariant values from a guest call of a native witness.
The patches again come from a partial walk run after the report; the walk
before it only supplies the flags. Measured on the laptop with the JIT-arena
runtime: without the change Maps segfaulted at every start, with it Maps
stayed up at every start (45 s each). Why the walk before the report finds
other patches is not established: the trace line (M27_VERBOSE, "nils to
convert after the report") did not reach the unified log from the
sandboxed app, whose post-start lines the fallback channel dropped. No host
test reproduces the SwiftUI path.

## Copy-on-write defeatured processes run interpreted

A process whose signature carries `com.apple.security.hardened-process.containment.vm.cow-defeatured`
(WebKit's content processes) may not take a memory entry of its private memory: on an Intel Mac xnu ends it
with `EXC_GUARD` (`GUARD_EXC_COW_DEFEATURED_EXTRACT_DENIED`) inside `mach_make_memory_entry_64`, so the W^X
setup of the code cache killed it before the guest ran. `m27_wx_region` now refuses every region there before
asking: the code cache is not made, guest code is interpreted and native-to-guest calls take the fault path.

- Measured: `make wx-cow-test` (host, Rosetta) shows the refusal with the entitlement and JIT without it. The
  host kernel does not raise the guard, so the kill itself is shown only by the Intel crash report.
- Limitation: these processes lose JIT and AOT speed. A W^X scheme that needs no memory entry of private memory
  is not written yet.

## JIT arena data redirected outside relative-address reach

At 256dd30 the MAP_JIT code cache could succeed while the separate ordinary
anonymous mapping for thunk tables landed more than 2 GB away. The near-map
helper correctly rejected the table, but initialization discarded the code
cache and reported a fabricated mmap ENOMEM. The recorded gamed trace has
eight such failures, each with two distant table results. The daemon-specific
kernel policy responsible for redirecting the hints remains unverified.

The cache, plain/signature thunk tables, and Swift async function records now
occupy one MAP_JIT allocation. Only the page-aligned code prefix enters
m27_wx_region. The data tail retains RW current and maximum protection,
never RX; transient code-write aliases exclude it. Code allocation and
code-address classification stop before the data. Guest mapping guards cover
both spans. Compile-time bounds tie the maximum code size to the rel32 reach
of the whole arena. Failure cleanup clears the carved pointers and unmaps
the allocation once. This fixes placement without relying on a rebuilt system
shared cache, reversed allocation order, smaller-cache retries or interpreter
fallback. Existing behavior for a genuine JIT denial is unchanged.

The async record pool used the same plain-data near search and is included
in the repair. Image-relative Swift islands still use checked, best-effort
MAP_JIT placement: their image/cache reservations are released before a new
mapping is requested. Those paths can fail under fragmentation, races or
policy; they retain their existing fallback and are not claimed infallible.
The global arena cannot establish proximity to arbitrary image metadata.

Validation: the new host/jit-arena fixture persistently redirects
hinted data allocations 8 GB away. It fails against the shipped 256dd30
library with its original ENOMEM diagnostic and passes the repair at 1,
256 and 1024 MiB code sizes. It inspects emitted plain/signature thunk
references, async record reach, RX code/RW data protections and guest mapping
guards and fork inheritance/COW; injected data-protection and code-memory-entry
failures leave no published arena. Its W^X positive control detects a real writable alias of
an executable page. The guest W^X scanner now compares backing-object offset
ranges, allowing disjoint pages of one object without overlooking overlapping
aliases. guest/wx agrees with native ARM for C and Swift in JIT, interpreter
and AOT modes. With the redirected-data policy, Swift task groups and native
async callers match native output, with task and async-argument records made
and zero unmade records. make test and make check pass (151 guest-suite passes,
0 failures, 3 expected skips; sanitizer oracle also passes). On an Intel QEMU
boot of a stock-cache integration image, the standalone
probe passes at 1/256/1024 MiB, including data maximum protections, real alias
detection, fork inheritance/COW and both injected initialization failures.
The C W^X and Swift task-group outputs match the native ARM references there.
No system runtime was replaced. The daemon reproduction on Intel hardware,
application acceptance and release-image acceptance remain untested with this
repair.

## Refusals leave one public record

A refusal was visible only in macOS27Tool's diagnostics: stderr, the `m27_crash=1` log, or private unified-log
records, which `log show` prints as `<private>`. Counting refusals needed crash reports or `m27_crash=1`. Now
each refusal also writes one public error record (subsystem `com.m27`, category `refusal`) and the same line to
macOS27Tool's diagnostics: `m27-refusal v1 kind=KIND process="NAME" key="KEY" reason="REASON"`. Kinds: `startup` (the
program does not run, status 126; keyed by its path), `binding` (a REFUSED binding called; its symbol), `sig`
(a native call whose signature abi.c cannot place; the type encoding), `callback` and `callback-registration`
(a guest function or block with such a signature; the encoding), `swift-value` (the Swift value boundary; the
type's name), `swift-uncertified` (refused only because no row certifies it and no report-only list names it),
and `syscall` (a raw thread or sigreturn system call, refused with ENOTSUP; its name). A record is written once
per (kind, key) in a process, through a fixed 1024-entry table; later keys past that are not recorded. Values
are escaped and cut (key 480 bytes, reason 320). The refusals themselves are unchanged. `guest/refuse` (exact
form for `sig`, `callback`, `callback-registration`, `startup`, and `syscall` made three times with two keys),
`guest/svpolicy` (one record per refusal; exact form for `swift-value` and `swift-uncertified`). Limits: the
record is written with `os_log` on a handle made at start-up, from the refusing thread, which may be in a
signal handler; libtrace does not allocate there, but this is not a documented guarantee. A fork child
records through `OS_LOG_DEFAULT` (its parent's handle faults there), so its records carry no subsystem;
match records by their `m27-refusal v1` prefix. A Swift type without a printable name
is keyed `<<< invalid type >>>`, as in the refusal line. A signature refusal names the encoding, not the
class and selector. The guarded VM traps and calls (`syscall.c`, `interpose.c`) refuse without a record.

## Swift keys the value walk meets

There was no record of which Swift types the value walk met without a row in its facts table, only of the
values it then refused or reported. Now every metadata the walk looks up is counted once per process by the
table's answer and by where the metadata lies (`--stats`: `m27-swift-keys`), and `M27_SWIFT_KEYS=1` or the boot
argument `m27_swift_keys=1` writes one `m27-swift-key` record each (docs/swift-metadata.md, "Recording the Swift
keys a program meets"). `tools/m27_swift_keys.py` turns the records into coverage and generator input. Cost: one
lock-free map lookup per walk lookup; the first sight of a metadata takes the table's lock and, for `where`,
`dladdr`. Limits: types are recorded only where the walk looks them up, not at every metadata request; the map
of metadata met holds 196,608 entries, later ones are counted as `uncounted`; a fork child does not record again
what its parent recorded. `host/swift-keys`, `guest/svfacts` (keys).

## CPU profiles for translation and AOT caches

The JIT knew one optional CPU feature, AES-NI, from a global flag, and an AOT
cache named it by XORing the last byte of the libm27 UUID. A second feature
would have needed 2^n identities, a cache could not say which feature was
missing, and fault recovery re-emitted an AOT block with the process's
features rather than the ones it was made with. Now `m27_cpu_host()`
(`src/cpufeat.c`) computes one feature word from CPUID leaves 1, 7.0 and
0x80000001, with OSXSAVE and XCR0 for the VEX and EVEX forms. Each
translation takes its profile from its context: the process's for the JIT,
the file's for an AOT block. AOT format 8 records `cpu_profile` in the header
and keeps the plain libm27 UUID as `gen`. A cache loads only if the host has
every recorded feature; the rejection names the missing ones. The integrity
hash covers the header too, so an edited profile is rejected. A cache's
profile is published before any of its blocks can run.
`m27 --aot --cpu=baseline|host|HEX` can only drop features the host has.
Release payloads use `baseline`, the Ivy Bridge set. `M27_CPU_FEATURES=HEX`
(test-switch builds only) can only clear features. New lowerings: CRC32C to
SSE4.2 `crc32` (no gate) and PMULL/PMULL2 .1Q to `pclmulqdq` (gated on
PCLMULQDQ). The interpreter's CRC32 and CRC32C use a table per byte position
instead of a bit loop. Measured on the development host (Rosetta), 20 million
iterations per guest loop, wall time including about 0.05 s of start-up:
CRC32CX 1.6 s to 0.10 s, CRC32X 1.6 s to 0.28 s, CRC32B 0.32 s to 0.26 s,
PMULL .1Q 1.47 s to 0.29 s. Tests: the oracle's dp records now include every
CRC32/CRC32C form. Before this change, a field filter skipped CRC32W
natively. `make oracle` runs simd again with the JIT under profile 0.
`aot/cpu-profile`, `aot/crypto-mutations`, the policy test and `aot` P1-P5
cover the rest. `aot/cpu-haswell` uses `ROSETTA_ADVERTISE_AVX=1` for a
Haswell-class host. Limits: PMULL .8H and CRC32 (IEEE) still run in the
helper. SHA, FMA, BMI and AVX lowerings are not written. They need VEX
encoders and their own oracle modes. Every existing AOT cache (format 7) is
rejected and must be generated again. Caches keep the `<LC_UUID>.aot` name,
one per guest, so a user cache made for a newer Mac replaces a shipped
baseline one in its own directory only. Nothing here ran on AVX-512
hardware.

## Guest signals on several threads at once in translated code

A guest handler's context gets the exact pc by re-emitting the interrupted
block (`m27_jit_locate`). The re-emission used one shared buffer behind a
try-flag, so when two threads took a signal at the same time one of them
got `cpu.pc` instead: the last block exit, possibly many blocks back, and
NZCV from memory while the live flags were in RFLAGS. The re-emission now
only measures (`xb_init_count`) at the block's own address and keeps its
records on the stack, so it shares nothing and its RIP displacements are the
first emission's; it counts no statistics and leaves the image-lookup hint
alone. Test: `guest/signals` mode `locate` (8 threads spinning in
one loop, a signal to each, 400 rounds): before the fix 140-380 contexts per
run had a pc outside the loop; after it none, under JIT and AOT. Mode
`locatefp` does the same in a loop of FADD, FMAX and FCVTNS, whose blocks
carry an interpreter fallback; with `--stats` its JIT leg must count native + helper
= guest_insns (before, each locate there took one off `helper`, which
wrapped below zero). Limits:
in the interpreter (`--interp`, no JIT memory, the JIT's helper) an
asynchronous signal can see a register written at the instruction's own pc,
or the next pc before the write (the mode counts 300-400 such contexts a
run; it compares only its first line there). Resumption is not affected: a handler that does not
move the pc resumes where the thread stood.

## Fork child: disposition and name-index locks, half-made cache slots

A fork while another thread held `disp_lock` (guest `sigaction`, signals.c)
or `ix_lock` (interposer name indexes, interpose.c) left the child's first
use waiting forever: neither was re-made in the fork child. Both are now,
and the child drops the disposition records' page cursor (a fork between
its two updates left a count past the page's end) and maps a new page.
A built name index is linked after it is published, so a child whose parent
was building one rebuilds it without linking it twice. The lock-free caches
of constant formats (vafmt.c), BOOL type strings (objc.c) and async function
records (swiftmeta.c) free, in the child, a slot another thread had claimed
but not filled; a lookup of it waited forever. Tests: `test_fork` modes
`sigaction` and `names` (in `all`, so in `make test`); before the fix 23 of
60 children hung in `sigaction` and 60 of 60 in `names`, after it none.
`tests/host/fork_locks.py` (in `make test`) fails when a `static
pthread_mutex_t` in src/ is in no `*_fork_child` function of its file and
not on its list of exceptions (the recursive `load_lock`, re-made through
its init function; the oracle-only `scratch_lock`), or when a hook is called
from no other hook's body and not registered with `pthread_atfork`; it first
checks that four mutations of the tree are reported. Limits: the half-made
slots and the cursor have no failing test (the windows are a few
instructions; `sigaction` children now take 400 new records each);
guest initializers still run with `load_lock` held.

## Diagnostic writes from signal handlers

`m27_diag_write`, which signal handlers use, was said to be
async-signal-safe but formatted the log's cap line with `snprintf`, and
while the log waited for its volume (PID 1 before the Data volume) it
opened it, formatting the boot header and the kept-lines note the same way;
the fault, abort and sigreturn reports open it too. All three lines are now
built from fixed strings and hand-converted numbers. A plain
`m27_diag_write` no longer opens a waiting log (its lines are kept); stdio,
report blocks and the fatal reports (`m27_diag_write_fatal`) do. A writer
that found the log waiting and paused before keeping its line lost it once
the log opened: the reservation and the close are now one atomic word, and
such a writer writes to the opened log. A writer stopped for over 2 s
mid-copy is reported in the note ("bytes still being written may be
incomplete"). Test: `host/diagsig` inserts a library that counts formatting
and allocation calls made inside the handler (none allowed); with the old
boot header it fails. Limits: the unified-log ring (`uni_put`, sandboxed
processes) has one writer at a time; a writer whose owner is suspended
waits up to 2 s, then drops its line (counted). A fatal report that
interrupts the log being opened on the same thread, before the open is
published, is sent to the unified-log ring; if no drain thread was started
yet (the log was waiting for its volume and nothing had fallen back before),
the process ends before the ring is drained and that report is lost. With
`m27_crash` the console then has only its one-line notice.

## Signature parsing on the native-call path

A native function an interface unit types by aggregate signature kept the
encoding unparsed in its plan; its first call parsed it (`abi.c` `m27_sig`:
`malloc`, `strdup`), against the rule that the call path does not allocate
(a guest signal handler may interrupt a thread inside malloc). The plan now
parses it when it is made, at bind time; plans typed from ObjC methods and
blocks were already parsed then. Limits: a native IMP called with another
selector, or an invoke called by another block, is still retyped per call
(`m27_bridge_objc_recheck`, `class_copyMethodList`; a new encoding parsed),
also in a guest signal handler.

## Shared-cache header bounds

`dsc.c` took the arm64e cache header's mapping table on trust: a range
check that could wrap, file offsets not checked against the file's size (a
truncated subcache mapped pages that fault with SIGBUS on first read), an
unbounded subcache count, and mappings past macOS27Tool's 512 and image segments
past `M27_MAX_RANGES` dropped silently. Every mapping is now checked against
the shared region and its file before anything is reserved or mapped, at
most 1024 subcaches are read, and a cache or image over a limit is refused
with the reason. Only `M27_GUEST_ROOT` (open tier) points macOS27Tool at a cache
other than the system's. The main file must also map its own header, which
macOS27Tool reads. Test: `guest/dsc` refuses a header whose mapping lies past the
end of its file and one with no mappings (before: SIGBUS in `dsc_open`).

## Unchecked protection changes

Five protection and handler changes ignored failure: the guest stack's
guard page, the final segment protections of a loaded image (a failure
left `__TEXT` and `__DATA_CONST` writable), the read-only copy of a slice,
the emulated commpage, and the SIGSEGV/SIGBUS handler every native-to-guest
call goes through. A failed segment or slice protection now fails the load
with the reason; a commpage page that cannot be made read-only is released
and treated as not mapped; a guard page or fault handler that cannot be set
ends the process with a message. No test makes these calls fail.

## Long demangled Swift names

The bind-time rules that read a native Swift function's demangled name
(narrow async results, async parameters, NSTextAlignment, generic Optional
results, View self) demangled into stack buffers of 1 to 4 KB, and
`swift_demangle` cuts a longer name there. The result type is at the end,
so a narrow async result with a long name was not extended. A name that
does not fit is now demangled again on the heap. Test: `test_bridge`
(`demangle`, a 3000-character module).

## Swift value witness table and nil ring capacity

The native value witnesses whose guest calls convert Optional nils were a
fixed table of 160 (pc, slot) pairs; set-up takes 44 on the host, and each
native frozen struct a guest lends adds up to six. Past 160 a witness was
not intercepted, silently. The table is now a growable map keyed by pc
(lock-free reads), up to about 49 000 functions; past that macOS27Tool says so once.
The per-thread ring of nils a witness made for a callback's result held 16
and was shared by nested callbacks, so an inner one could overwrite an outer
one's entries unseen. It holds 64, each entry keeps its index, and a lost
entry is counted, with one fixed line through the async-signal-safe
diagnostic write (a callback may return inside a guest signal handler; the
`M27_BRIDGE_CHECK` line there is built on the stack the same way).
`--stats` prints both (`m27-swift-witness: entries dropped nils_lost`). Limits: an entry lost past
64 is still lost (its value keeps the guest's nil); no test reaches either
bound in a guest; `test_bridge` (`nilring`) drives the ring directly.

## Nesting depth in C++ mangled names

The C++ name reader (`bridge.c`, used for `this`-returning constructors and
`bool` parameters) bounded every nesting at 64 except template argument
packs (`J...E`) and parameter declarations (`Ty`, `Tn`), which recursed
once per character. A name of a million nested packs overflowed the stack.
Packs now count toward the same bound and declarations are read in a loop;
a deeper name is refused (no rewrite) as other over-deep names are. Test:
`test_bridge` (`cxxbool`).

## On/off environment switches set to 0

An on/off `M27_*` switch was on whenever it was present, so `M27_INTERP=0`
or `M27_NO_AOT=0` turned it on. An empty value and `0` now count as absent;
any other value turns the switch on. Numeric switches (`M27_VERBOSE`,
`M27_WATCHDOG`, ...) and boot arguments (`m27_<knob>=1` only) are unchanged.
Test: `tests/aot/opts_test.c`.

## Diagnostics of `m27_crash=1` in the unified log, and their cost

The boot argument `m27_crash=1` sends macOS27Tool's diagnostics (crash reports with
register dumps, guest and host addresses, verbose lines) to `/dev/console`
and `/private/var/log/m27`. A process that cannot write a log there (an App
Sandbox one) starts a drain thread at startup and sent each line to the unified log as a public record, which any
user can read with `log show`. The records are now private: `log show`
prints `<private>` unless the Mac logs private data (a configuration
profile). A log directory that a user other than its owner may write, a
`console.log` owned by another user, or one whose mode cannot be made 0600 is
no longer used. The console (`/dev/console`, PID 1's stderr) no longer gets
the lines themselves, only one line per process and destination naming where
they went (the system log by path, a user's log or the unified log without
one, or a log at its cap). Each write to the log is made under the log's
lock (and, within a process, one thread at a time; a signal handler on the
writing thread sends its lines to the unified log) and cut at the 64 MB cap,
which now holds
for all the processes that share the file, kept lines flushed after the Data
volume mounts included; one line says the cap was reached. That line, the
console notice and the kept-lines note are built without stdio, as the
other lines `m27_diag_write` sends ("Diagnostic writes from signal handlers").
`m27_crash=1` is now
read with the other switches (`m27/opts.h`); `M27_CRASH=1` sets it in a test
build. Test: `tests/aot/run.sh` case M (a 0777 and a 0555 log directory:
no log in the first, every record private; before the change the first got a
log and the second a public record; a log just under the cap gets one cap
line and stays under it, where before a process wrote past it and no cap
line). Not tested on the host: the console notice (nothing here captures
`/dev/console`) and a failed `fchmod`. Some hardening of this area is in progress for the next release.

Measured on the 27.2 host under Rosetta (load about 30 on 16 CPUs), test
build, 40 interleaved runs per cell, medians, with switch off / with a log
file / with the unified-log fallback (the drain thread):
- C `hello`: 26.1 / 26.2 / 26.1 ms wall, 19.9 / 19.8 / 20.0 ms CPU, maximum
  RSS 5.71 / 5.71 / 5.81 MB;
- Objective-C (Foundation): 33.1 / 33.3 / 33.4 ms, 26.0 / 26.2 / 26.4 ms CPU,
  9.12 / 9.11 / 9.26 MB;
- Swift (Foundation): 39.6 / 39.2 / 39.8 ms, 32.3 / 32.2 / 32.5 ms CPU,
  9.78 / 9.79 / 9.86 MB.
Start time is within the noise (under 0.5 ms); the drain thread adds about
0.1 MB of RSS. A process that reports nothing writes 0 bytes (the first one
of a boot writes the 62-byte header); a crash report of a small guest is
about 1.1 KB. The log is capped at 64 MB per boot and directory. Not
measured: the target Mac, and how many programs report lines there.

## The Swift value survey is opt-in

The `Swift value survey:` lines for a Swift value macOS27Tool passes to native code
unpatched (see "Refusal policy" below) were printed in every process, and
with `m27_crash=1` reached the console, the log and the unified log. They
are now printed only with `M27_SWIFT_VALUE_SURVEY=1` (ordinary processes:
the lines carry guest data and addresses to the caller's stderr) or boot
argument `m27_swift_value_survey=1` (every process). The
pass-through itself is unchanged. Without the switch a declined value costs
no lock, walk or output. With it, each first (type, reason) pair costs the
survey walk and the schema dump: for a three-field value with two refusing
fields (`swiftlayout` section S's), 26 us and 1.43 ms on the host, and
about 8 KB of output; a process reports up to 1024 pairs. No guest test
reaches a declined value, so the switch is tested only by `opts_test`.
Superseded by "Swift values macOS27Tool cannot certify are refused again": the
pass-through is no longer the default and `M27_SWIFT_VALUE_SURVEY` is gone.
A refused value prints its survey lines with the abort report; listing
without refusing is the audit of a survey build (`m27_swift_value_audit=1`).

## `m27 --aot --auto` and free space

`m27 --aot --auto` (the `m27.aot` LaunchDaemon, at every start-up until done)
wrote caches with no regard for free space; a full default set is about
3.5 GB. It now starts only with 6 GB free on the cache directory's volume
(4 GB for the set and 2 GB kept), and starts no further program once less
than 2 GB is free; the up to four running ones finish. In both cases it
writes no marker and logs one line, so the next start-up tries again and
skips the caches already valid. The space is the volume's available blocks
(`statfs`; purgeable space is not counted) for the directory the caches go
to, or its nearest existing ancestor. `M27_AOT_FREE_MB=N[,N...]` (test
builds) replaces each measurement in turn. Test: `guest/aotdefault` (short at
the start: nothing runs; short after one program: the second waits; then the
rest and the marker). Limits: the 4 GB is the payload's list measured once,
not an estimate from the programs left to cache; a single cache larger than
the 2 GB kept is not foreseen.

## AOT chosen from recorded use

The payload's AOT list was fixed (every embedded program, or a hand-made
`--aot-list`); nothing said which programs a Mac runs. With `M27_AOT_USE=1`
(guarded processes too) or boot argument `m27_aot_use=1`, every macOS27Tool process
logs AOT use records to the unified log (subsystem `com.m27`, category `use`;
`src/aot_use.c`): per guest image, once at initialisation, the run, its
LC_UUID, what AOT found (off, aot, none, rejected, unfit) and its path; at
exit, 60 s after the start and then every 10 minutes while it grows, the
blocks the JIT translated per image. The hot path adds one atomic add per
translated block under the JIT lock; nothing runs in a signal handler.
`tools/m27-aot-use` turns the records of any number of boots into a list
(most runs first, then most translated blocks; `--root` keeps files with an
arm64 slice, `--base` adds a fixed list, `--report` the per-image table),
which `m27-image-payload --aot-list` takes; the caches stay bound to cdhash
and libm27 and load only from trusted directories. Tests: `aot` (U),
`tests/tools/test_aot_use.py`. Limits: paths are logged public (a test-image
switch, off by default); a process killed before its first report (60 s)
leaves only its image records; a fork child reports only at its exit;
arm64e shared-cache images have no file of their own and are left out.

## A listed native program failed `m27 --aot --check` and `--auto`

A program of the list with no arm64 or arm64e slice (an image that ships a
native build) was "not checkable": `--check` exited 1 on a complete set and
`--auto` never wrote its done marker. Such a program is now counted apart
("native, nothing to cache") and fails neither. Test: `guest/aotdefault`.

## Guest files read before or around the signature check

Five checks of guest files and their metadata were weaker than their
documented rule. Each now refuses or copies; tests run on the 27.2
development Mac under Rosetta, none on an Intel kernel yet.

- libm27_identity reads the main executable's carried sections (CLI route)
  before macOS27Tool checks the file. Carried `__TEXT` sections more than 64 MiB
  apart got a one-byte buffer, and the first section was copied into it
  (ASan: heap-buffer-overflow, a 4096-byte write). The header and load
  commands are now read once into memory, a span over 64 MiB or an address
  that wraps is not carried, and each section is read only into its
  allocation. Test: `tests/loader/test_identity.c` (12 crafted files, ASan).
- An embedded stub without a `__m27_slice` record ran its ARM slice
  checked by that slice's own signature only, and an unsigned slice with
  library validation off. The front end now says how the process started
  (`m27-stub` or `m27`), and a stub without a record exits with status 126.
  Test: `tests/guest/stubself.sh`, such a stub with A's signed and with an
  unsigned slice: status 7 (the program ran) before, 126 after; and
  `test_macho` gate_entry.
- A program that requires library validation, in a process where
  `CS_REQUIRE_LV` could not be set, ran with library validation for guest
  images only; it is now refused. The kernel took the flag in every run on
  this host; the refusal is tested with a test hook (`test_macho` gate_setlv).
- A root-owned file without write bits or ACL on any local volume was
  mapped, not copied. Only the read-only volume the system booted from is
  mapped now. Measured: the Command Line Tools' `clang --version` (124 MB
  slice, data volume) 51 MB to 142 MB peak footprint, 1.00 s either way;
  `git --version` (3.8 MB) 7.4 MB to 10.2 MB, 0.06 s.
- An ACL that could not be read counted as no ACL for AOT caches, their
  directories and the identity lists; only ENOENT does now
  (`tests/aot/policy.c`). A segment other than a read-only `__LINKEDIT`, a
  section of any segment (initializer offsets), or linkedit data reaching
  past the hashed range into the signature is invalid in `src/libval.c` and
  `tools/m27_codesig.py` alike (`test_macho`; `tests/tools/test_codesig.py`,
  8204 cases agree).
- `M27_NO_LIBVAL` in an open-tier process turned library validation off
  for any program; it is now ignored, with a diagnostic, for a program that
  requires it (`test_macho` gate_nolv_hardened). So are `M27_CACHE`,
  `M27_GUEST_ROOT`, `M27_IF_DIR`, `M27_ASYNC_CONTRACT_LIBRARY` and
  `M27_TRUST_LIST`, before anything they name loads: a `.thunks` library in
  `M27_IF_DIR` ran its initializer in a hardened program
  (`guest/lvswitches`, the marker before, none after).

Limits: some hardening is in progress.

A program that requires library validation no longer reads the user's own
AOT cache directory either, only the system ones, and an embedded program's
ARM slice is verified against its stub's record before anything the
environment selects loads (`guest/lvswitches`: a replaced or corrupted
slice with `M27_IF_DIR` ran the thunk library's initializer before its
status 126; now nothing loads). Cost: such programs run translated afresh
unless a system cache exists. In `tests/`, only `guest/libval`'s `aot` mode
for its library-validation variants loses its cache (it compares output,
which is unchanged). The Command Line Tools' `git log` (library flag, 771
blocks) ran in 0.26 s from its cache and 0.24 s under the JIT.
`m27 --aot --check` and `m27 --aot` decide valid or skipped with the same
directories, after verifying the signature (`tests/aot/run.sh` V: a
hardened program's cache in `M27_CACHE` was "valid" and skipped before).
`--check` checks the cache against the file it verified: a path repointed
in between is refused (V, with `tests/aot/swapclose.c`).

## macOS27Tool --aot --auto marked failed runs done

`m27 --aot --auto` wrote its done marker even when programs failed, so
they were not tried again until libm27 changed, and `m27 --aot` with no
FILE took `aot-list` and `stub-identities` by owner and mode alone: an ACL
granting write, or a directory above them others can write, was not
noticed. A failed run now leaves no marker (the next start-up retries;
valid caches are skipped; so does a listed file that is not there or a
list that cannot be read to its end), the lists need every directory from /
to pass the cache directories' rules (owner, mode, ACL; `m27_aot_dir_ok`)
and no write-granting ACL of their own (one that cannot be read refuses the
list), the marker's directory is held to the same rules, a marker others
could write is ignored and replaced, and its temporary file is created
exclusively. Test:
`guest/aotdefault`. Limits: a program that always fails is retried at
every start-up.

## m27-trust-list hashed one read and verified another

`m27-trust-list` computed a file's cdhash from one read and then ran
`codesign --verify -R='anchor apple'` on the path, which codesign opened
again. A file replaced between the two (an ad hoc program read, an Apple one
verified) put the ad hoc program's cdhash in `trusted-cdhashes`. It now
writes the bytes it hashed to a new file in a private directory (with the
bundle's Info.plist beside it when the signature binds one: a bundle's
Contents/Info.plist or a framework version's Resources/Info.plist) and
verifies that copy, in a directory made only under a parent nobody else
can change (TMPDIR; a shared one such as /tmp is refused) and checked by
inode before codesign runs; `m27-embed` signs stubs the same way. The
copy's layout is built from plain names (the file's,
its bundle's and version's, each one path component, the path resolved
once), so nothing is written outside that directory. Test: `tests/tools/test_trustlist.py` (the change is
listed by the old tool, not by the new one). Measured on 26B131: the list
is byte-identical to the one the old tool made (1,183 of 1,196 files).

## Launch constraints were left out of stub signatures

A program's launch and library constraints (code-signature slots 8-11:
self, parent, responsible, library) are evaluated on the signature the
kernel validates, the stub's, and `m27-embed` signed stubs without them,
so an embedded program could be started by a parent its own constraint
refuses. `m27-embed` now gives codesign each constraint's requirements and
checks that the stub seals the program's blob byte for byte. codesign
expresses only a constraint of requirements (category 0); a program with
another kind is refused unless `releases/dropped-constraints.txt`
(`--allow-dropped-constraints`) pins it: path, slot, the arm slice's cdhash
and the constraint blob's sha256, so a new or changed constraint of the same
program is refused. The manifest records what was carried and dropped;
`stub_identity_gate.py --dropped-constraints` compares the slots against the
same list (not the manifest) and fails a stub missing any other. Measured on 26B131: of 963 embedded programs, 29 carry
constraints (25 self, 26 parent, none responsible or library); 49 blobs are
carried byte for byte and one is dropped, the category self constraint of
usr/libexec/xpcproxy. The App cryptex's 2 constrained programs are
byte-identical copies of two of those 29. Test:
`tests/tools/run.sh` (a parent constraint carried; a category one refused,
then dropped when listed; the gate). Limits: the carried self constraints
ask for a platform binary on the system volume, which an ad hoc stub is not,
so where the kernel enforces launch constraints those programs will not
start; not run on an Intel image yet. Some hardening of this area is in progress for the next release.

## Stubs linked native libraries from storage others can change

Every stub has `disable-library-validation`, and macOS27Tool sets `CS_REQUIRE_LV`
only when it loads the program's ARM slice. A native dependency the stub
linked (a bundle's x86_64 framework through `@rpath`, a file under
/Library) was loaded by dyld, initializers included, before that, so
whoever could replace it ran code in the program's process with its
identity and entitlements. `m27-embed` now links a native dependency
(from disk or the shared cache) only when every path dyld tries before it,
every directory and symbolic link on the way, the file itself and, with the
rpaths each image owns, its own non-lazy dependencies are in protected
storage: the sealed system volume less its firmlinks (`usr/share/firmlinks`
of the root), and the OS and App cryptexes; the x86_64 shared cache counts
as protected. Names are compared case-insensitively in their on-disk
spelling; every path dyld could try for a dependency (each rpath
expansion and the default fallback paths: /usr/lib and
/System/Library/Frameworks for a hardened stub, also /usr/local/lib and
/Library/Frameworks otherwise) must be protected, whether or not an earlier
one looks loadable, since a build cannot prove what dyld will load; a
path is walked as dyld opens it (no lexical "..") and is a shared-cache hit
only as that exact string; a payload stub names libm27 and libm27_identity
by their /usr/lib/m27 paths, so no rpath is searched for them; each x86_64 slice of a library, in each
rpath context it is reached in, is judged on its own. Any other is not
linked (manifest `not_linked`: "outside protected storage") and macOS27Tool's binder
loads it with the program's image, after library validation is set.
Measured on 26B131: 963 embedded programs, 5 link a library from disk, all
in protected storage, so no stub of that image changes.
A program whose signature requires library validation (the library flag,
with or without the hardened runtime) now also gets a hardened-runtime stub,
without allow-dyld-environment-variables, so dyld ignores
DYLD_INSERT_LIBRARIES for it as natively (26B131: 2 more stubs, 956 of
963 hardened; test: the insert does not reach this stub, and macOS27Tool still
runs it).
`stub_identity_gate.py` fails a stub that loads anything else at launch
(`dylibs.protected`: libm27 only from /usr/lib/m27), and needs the x86_64
cache to say so (without one it fails). Test:
`tests/tools/stubdeps.sh` (linked from an image root's usr/bin; not from
/Library, behind a /Library rpath, through /usr/LOCAL, through a link
under /Library or from a temporary folder, where the program still runs as
natively; the gate on such a stub). Some hardening of this area is in progress for the next release.

## A sandbox applied at exec refused CS_REQUIRE_LV

A program whose entitlements name a sandbox profile the kernel applies at exec
(`com.apple.private.sandbox.profile`, also `:macos`) runs sandboxed before
macOS27Tool starts. A profile may deny the process changing its own code-signing
status. Then macOS27Tool could not set `CS_REQUIRE_LV` after libm27 loaded, and
refused every start with status 126. On a 27.2 Intel image, sandboxd exited
this way about every 10 s, which launchd logged as a respawn loop. Now
`m27-embed` signs the stub of such a program with the library flag when
the program requires library validation, so the kernel sets `CS_REQUIRE_LV`
at exec. `src/libval.c` reads the status first and sets the flag only when
it is missing. The private entitlement works on an ad hoc stub only where
AMFI is relaxed, and libm27 loads there under the flag (measured on the
image). Start-up refusals also go to the unified log as a public record
(now `m27-refusal v1 kind=startup`, "Refusals leave one public record"), because a sandboxed daemon's stderr
goes nowhere and its private records show nothing. Tests: `test_macho` (flag set at exec,
setting refused: library validation on) and `tests/tools/run.sh` (library
flag only on such a stub). Limits: stubs from older payloads keep refusing
until embedded again; with the JIT also denied (`dynamic-code-generation`),
the program runs in the interpreter.

## m27-embed -o wrote through a fixed temporary name

`m27-embed -o` opened `OUT.m27-embed` for writing (following a symbolic
link there, truncating its target), set its owner and mode and renamed it
over OUT. Run with privileges in a directory others can write, that let
them choose which file was overwritten. It now writes through a descriptor
of OUT's directory: a new file created exclusively there, renamed over OUT,
which replaces a link instead of writing through it; a directory owned by
someone else, writable by group or others, or with an ACL granting write is
refused (also for m27-runtime-on-mac's outputs).
`--stubs` and `--save-skeletons` write the same way; `--in-place` opens the
file without following a link. Test:
`tests/tools/run.sh` ("-o: a symlink at the output is replaced").

## m27-runtime-on-mac checked only the files the manifest lists

`tools/m27-runtime-on-mac` compared each file of `payload-manifest.json`
with its sha256 but accepted any other file in the payload, wrote its
stubs and the dyld fix with plain opens that follow a symbolic link at the
output path, and ran as root if started so. It now refuses root, writes
each output to a new file in its private work directory and renames it into
place through descriptors of the payload's directories (a link there is
replaced, not written through; a directory others could change is
refused), makes `replace/dyld`
only when the manifest lists it, and fails when the payload holds a file the
manifest does not list, a link or special file, or a listed file that is
missing (AOT caches excepted) or changed. Test: `tests/tools/run.sh`
(m27-runtime-on-mac cases). Some hardening of this area is in progress for the next release.

## Updating a running Mac's payload needed a new image

A changed runtime reached an installed Mac only through a rebuilt image. `m27-runtime-on-mac --install-live
PAYLOAD` updates it in place: it refuses a dirty payload, one for another os_build or x86_64 cache UUID than the
system's (SystemVersion.plist, the cache header) and a system without `usr/lib/m27/install.json`; it plans with
m27-install.py's own functions (refactored into `load_payload`, `embed_programs`, `replace_files`, `install_record`,
`write_record`; its CLI and record are unchanged), refuses any embed or replace error before the first write, then
writes only root/ files whose sha256 or mode differs, programs to embed or restub and pending replacements, removes
usr/lib/m27/aot caches not bound to the new libm27 (the payload's own caches replace theirs by name) and rewrites
install.json as m27-install.py would write it for the new payload (every runtime file counted, `already_embedded` as
the first install found it) plus `live` (what this run wrote, the previous payload). m27-install.py now records the
payload's identity (`payload`: version, commit, os_build, cache_uuid, layout_version) that the next update compares;
a record without it (a hand-edited one, an older image) is updated once, then reported as installed. Without `--system`
it checks `csrutil authenticated-root status`, mounts the booted system volume (`mount_apfs -o nobrowse`) at a
private mount point, installs there and runs `bless --mount MNT --bootefi --create-snapshot`. Test:
`tests/tools/test_install_live.py` (`tests/tools/run.sh`). Limits: the running-Mac path is tested only as far as
the commands `--dry-run` prints; its first real run is on a laptop or QEMU. An installed image has no Python
(`/usr/bin/python3` is the developer-tools shim): the tool needs a Python 3.12 or later brought along. Files a newer payload no longer has
are not deleted; the whole-volume legacy-stub scan of m27-install.py step 5 is not repeated;
`/private/var/db/m27` caches on the Data volume are left for macOS27Tool to reject and remake.

## A payload update had no form the live-patch backend applies

`m27 patch --live` applies pack overlays (manifest.json format 1 + files/) with its own snapshot, backups, check
after writing and revert; the runtime pack's embedded stubs and install.json were made only on the target, by
m27-install.py writing in place. `m27-install.py --overlay OUT SYSTEM PAYLOAD` now plans the install with the same
steps and checks and writes the result as such an overlay (pack m27_runtime, live-capable): changed root/ files,
programs to embed or restub and pending replacements with the target's attributes, and the new install.json;
"remove" lists the old libm27's AOT caches. install.json records the payload identity; `--installed SYSTEM`
prints it. Test: `tests/tools/test_install_overlay.py` (an applied overlay equals `--install-live`'s result).
Limits: a changed file with another hard link refuses the overlay (a rename would split the link) where
m27-install.py writes in place; extended attributes of a rewritten program are those the backend gives a new
file; the live patch does not yet act on "remove"; the whole-volume legacy-stub scan (step 5) is not repeated.

## The payload tools needed the cryptexes grafted into ROOT

`m27-image-payload`, `m27-embed`, `m27-trust-list`, `stub_identity_gate.py` and the AOT list read the OS and
App cryptexes' programs under `ROOT/System/Volumes/Preboot/Cryptexes/NAME`, where the installed system mounts
them. A read-only mount of the IPSW's system image has nothing there (each cryptex is an image of its own), so
a build from the IPSW's images alone found fewer programs and failed on the AOT list. Each tool, and
`m27-runtime-from-source` and `m27-runtime-on-mac`, now takes `--cryptex NAME=DIR`: paths under that mount
point are read from DIR and recorded as under ROOT (`tools/m27_root.py`), so the payload is byte for byte the
one built from a grafted root. `m27-runtime-from-source --checkout DIR` rebuilds an archive of an older commit
with these tools. Measured: the 26B131 archive of af5aa59 rebuilt identical from the system image with the
OS and App cryptexes mounted beside it, and from a grafted root. Test: `tests/tools/run.sh` (`--cryptex`).
Limits: a cryptex's absolute symbolic links resolve on the host, as with a grafted root; `--units` without
`--x86-cache` still looks for the x86_64 cache only under ROOT.

## The installer took every file under the payload's root/

`m27-install.py` copied every regular file under `PAYLOAD/root` into the
System volume as root without reading `payload-manifest.json`, so a file
added beside the listed ones (a LaunchDaemon and its program) was installed
although the manifest check passed. It now refuses a payload that holds a
file the manifest does not list, a link or special file, a missing listed
file other than an AOT cache, a set-ID or sticky runtime file, a listed
file whose sha256 differs, or two runtime names that are one file on a
case-insensitive volume, before any write. Each file it reads is copied
once into a private directory, used through a descriptor and checked by
inode when read back; only the copies are installed or embedded. Runtime
files are written to new files and renamed into place through directory
descriptors (0755 or 0644; another hard link to an old file keeps its
bytes); programs to embed and files to replace are opened through directory
descriptors that follow no link, and a file to replace with another hard
link is refused. Every directory written in must be root's (or the running
user's), writable by nobody else and without an ACL granting write. Files
already in the AOT directories (other than the payload's own caches just
installed) are removed, not made root's: macOS27Tool trusts a cache there because
root owns it, and `m27 --aot` makes them again. A macOS27Tool stub without a `__m27_slice` record (a legacy
stub) is no longer kept: a manifest program gets this payload's stub when
that gives the recorded result, any other such stub in the System volume
fails the install (`legacy_stubs` in install.json), and no payload stub
without the record is embedded. Every x86 slice of a file is examined (a
second x86_64 subtype does not hide a stub); a stub is any executable slice
that names libm27 (a library command of any kind, or the name as a string);
the launcher's `__m27_cli` marker exempts only the payload's own
usr/libexec/m27, and a file the scan cannot read fails it. Test: `tests/tools/test_install.py` (14
of its cases fail with the old installer), `tests/tools/bundle.sh`. Limits:
the scan reads the whole System volume once. Some hardening of this area is in progress for the next release.

## Constant data of guest images stayed writable

The loader gave every segment its initial protection, so the
SG_READ_ONLY segments (`__DATA_CONST`, `__AUTH_CONST`: GOT entries,
global blocks and their descriptors, ObjC and Swift constant metadata)
stayed writable for the life of the process, where dyld makes them
read-only once the image is bound. macOS27Tool adapts some of that data itself
(ObjC and Swift registration, block invokes and helpers, function
slots), so the segments now stay writable through those steps and are
made read-only (`m27_image_seal`) just before the image's initializers
run. blocks.c, which may meet a guest block's descriptor or a global
block long after, writes such a word with `m27_image_sealed_cas`: the
page writable for that one store, then read-only again. The Swift
Optional witnesses (swiftvalue.c) converted a value's nils in place
before a native destroy; a static value in sealed data (an array a
`let` initializes at compile time) is now destroyed as a converted
copy (`guest/optwitness` faulted there with the seal and without this);
only for a bitwise-takable type (value witness flag IsNonBitwiseTakable
clear): weak references and the C++ values that may not move need
run-time registration and cannot be static constants, so those stay in
place. An image whose constant data cannot be sealed now stops the
process before its initializers run; sealing again seals only what is
left. The late Swift field rewrites of swiftmeta.c use the same guest
writer as these stores (code.c, see the guest code entry).

Test: `test_macho` (writable after the load, read-only after the seal, a
sealed store leaves the page read-only), `guest/wx` (the program's
`__DATA_CONST` reads back read-only in main, as natively; it was
writable). Limits: the slots a sealed store
writes are found only by blocks.c, and any other late writer into a
sealed segment would fault (none other was seen in the 119 guest and
host entries of tests/check.list). Some hardening of this area is in progress for the next release.

## Calls macOS27Tool could not place went through the register bridge

A guest call of a native function or ObjC method whose signature macOS27Tool had
read but could not place (more arguments than it handles, an aggregate
over 64 KB, more stack arguments than its buffer, a malformed encoding)
was made through the register bridge all the same, which put the
arguments in the wrong places. A native call of a guest function or
block with such a signature got a plain thunk. Both now stop the process
with `bridge: REFUSED call to NAME ...` or `bridge: REFUSED callback into
guest ...`, as a REFUSED binding does. The refusal and the W^X
failures write their line with `m27_fatal_safe` (no stdio, no dladdr),
as they may happen in a callback a signal interrupted; the log's cap
line is written without snprintf, and the guest writer's lock (code.c)
is taken only inside a macOS27Tool critical section, so a guest signal handler
cannot wait on it while it interrupts its holder. A fork child that
cannot restore an open write's protection stops. An encoding macOS27Tool cannot read at all
still takes the register bridge, as any call without a signature.

A callback without a signature whose native caller gave no result buffer
(a C caller's rax is not one) let the guest write an indirect result 1 KB
below the guest's live stack; a larger result overwrote the caller's
frames. x8 is now the caller's rax only for a Swift callee by its own
symbol or entry: an island entry (r10 = M27_CB_SWIFTCC), a guest function
whose defined symbol is a Swift mangled name (read from the image's
symbol table, no dladdr), one handed to a native function whose own
exported symbol is a Swift mangled name (its entry is marked the same
way: `m27_swift_thunk_for`), or a native function the guest called that
jumped on to guest code (its return address is m27_native_call's, which
put the guest's own x8 in rax), or a guest function whose own code takes
x8 as an input called from native code in an image with Swift metadata
(`__swift5_types`, `__swift5_typeref` or `__swift5_proto`). A function
takes x8 as an input when a walk of its first 64 instructions
(`a64_x8_live_in`, `src/a64_regs.c`: straight-line code, B, and both ways
of B.cond, CBZ/CBNZ and TBZ/TBNZ; hints such as PACIBSP and BTI are
neutral) reads x8 on some path before writing it; a write to x8, a call,
an indirect branch or return, or an unclassified instruction naming
register 8 ends a path first. The answer is remembered per address. A
value that cannot be a data pointer is never taken. Guest functions handed
to native Swift code get the marked entry wherever macOS27Tool sees them cross:
in x0-x7 and in the stack arguments of a native Swift callee (by its
symbol or the import's bound name; the 8-byte stack arguments of the
call's packed layout, else as many words as the callee's code reads), in
the closure fields of a guest-made Swift object, in the closure fields
of self lent to a native View modifier, and in the closure fields of the
Body a guest body witness returns to native code (View, ViewModifier
and the other SwiftUI protocols with a `body` returning `Body`; Body's
metadata from the witness table). Fields are found from the type's
reflection metadata, through structs and tuples, and swapped in place.
Otherwise x8 points into the thread's own area: 64 KB for each of the
first 16 nesting levels, each followed by a 64 KB guard, so a larger
result faults in its level's guard; a deeper level gets a guard itself.
The area is made without a lock (a signal handler's callback that makes
it first wins). The value the native caller reads is still not the
guest's result: that needs the signature.

An unsupported signature that cannot get its refusing signature thunk
(M27_NO_CLOSURES, the area full) is refused when it is registered,
never given a plain thunk or a signature noted for its address before.

Test: `guest/indirect-x8` (JIT and --interp) calls guest functions with a
pointer in rax from a native image with a `__swift5_types` section and from
one without: only the function that reads x8 at its entry, called from the
first, writes through it; one that stores through x8 only in a callee it
calls, and one called from the second, leave the pointed-to word intact.
`guest/stripview` passes with the hand-off sites' entries and also with
this rule alone (a local build without the sites). Unit cases of the walk
are in `tests/a64/test_imm_cond.c`.

Test: `guest/refuse` (JIT and --interp). An 8 KB result: the guest's
stack canary was overwritten, now intact. A 96 KB result: it ran over
another level's part, now it faults in the guard. A 70000-byte ObjC
argument: SIGSEGV, now refused. A guest block with a 70000-byte
parameter: printed 0 (native 11), now refused; with M27_NO_CLOSURES at
registration. A release-style build (local symbols stripped) of
`guest/swiftthunks`, whose closures native Swift generics call: same
output as native (it relies on the native callee's symbol).
`guest/indirect-x8` and the guest and host entries of tests/check.list
pass. `guest/stripview` (stripped): an alert's message closure in a
stack slot, GeometryReader contents in self lent to `sheet` (in a body
and in main), in a bare body, in a `background` argument, behind a guest
View's @ViewBuilder property and in a guest ViewModifier's body, all
called by SwiftUI: swift_retain of 0x20 (the Calculator and Bluetooth
Settings alert crash) without these entries, now the same output as
native under JIT, `--interp` and AOT. Limits: a stripped guest Swift
function that reaches native code by none of these paths gets macOS27Tool's
area, and a result it returns in memory is lost: a closure inside an
enum payload or existential, or in a value passed to a native generic
function as an ordinary argument outside a body (`ImageRenderer(content:)`
given a GeometryReader built in main).

## Translated code, thunks and Swift island entries were writable and executable

The code cache (translated blocks, the dispatcher stubs, plain and
signature thunks) and the Swift island rooms were mapped
read/write/execute for the life of the process: any write primitive in
a guest process could place x86 code there. Each such region is now
MAP_JIT memory mapped read/write, never executable, until
`m27_wx_region` (src/jit.c) takes a memory entry of it and makes it
read/execute only (on an Intel Mac its maximum protection too). macOS27Tool
writes it through a read/write mapping of just the pages a write
changes, made from the memory entry at a random page of a free 8 MB slot
of a 256 MB window reserved at a random address (no access; a guest may
not map there), and put back to the reservation when the write ends: a
burst of up to 8 translated blocks (the block asked for and the blocks
its direct branches reach in the same image, chained to each other and
entered in the translation table only once the mapping is gone), one
chain patch, a page of thunk code, one island fill. Thunk code no longer
holds its guest function: a slot loads it (and a signature thunk its
hsig) from a table of its own read/write mapping, so a thunk only fills
its table entries, and the code is made a page at a time. A region whose
memory entry cannot be had is refused: the code cache runs interpreted,
an island leaves its entries on the NX-fault path; nothing is written
through the executable mapping.

Measured on the development host: `mach_vm_remap` of MAP_JIT memory is
refused (KERN_PROTECTION_FAILURE); `pthread_jit_write_protect_np` does
nothing on x86_64; toggling MAP_JIT pages between read/execute and
read/write/execute around each write faults under Rosetta (SIGBUS on
the store whenever another thread runs the page); a memory entry of an
executable mapping (read/execute) is refused, so the region is made from
read/write memory; a mapping of a named memory entry cannot be MAP_JIT
(KERN_INVALID_ARGUMENT), and executing a plain one kills a hardened
process with only allow-jit. Under Rosetta a write through another
mapping is not seen by code Rosetta already translated (999 of 1000
rewrites ran the old code) until the page is made writable: after each
write macOS27Tool makes the written pages read/write/execute and read/execute
again, writing nothing through them, and the maximum protection stays
read/write/execute there. That is a weakening of the development host
only. A new random address for every write mapping left 19 MB of page
tables (`guest/footprint` spread); the 256 MB window keeps them bounded.

A guest could still change these mappings itself: mprotect, munmap or
mmap MAP_FIXED of a code cache page reached the kernel unchanged (and
under JIT unmapping one ended the process with SIGBUS). Guest calls of
mprotect, munmap, mmap with MAP_FIXED, mach_vm_/vm_protect, _deallocate,
_allocate, _map and _remap with VM_FLAGS_OVERWRITE, a remap of macOS27Tool's
memory, and the raw system calls and Mach traps behind them are now
refused (EACCES, KERN_PROTECTION_FAILURE) where they overlap macOS27Tool's
executable memory or the thunks' table, and where they would make an
image's sealed constant data writable or executable or remap it
(natively a program may make its own `__DATA_CONST` writable). Test:
`guest/wxguard` (9 of 9 refused; before, 0 of 9 and JIT died). A remap
of sealed constant data (a second, shared view the guest could make
writable) is refused too. The address argument of allocate, map and
remap (libsystem calls and raw traps) is read once into macOS27Tool's storage,
checked and passed from there, and the result written back: another
guest thread changing it meanwhile does not move an allowed overwrite
onto protected memory. Sealed segments keep their maximum protection:
macOS27Tool still writes them after the seal (block descriptors, Swift fields).

A lazily installed AOT block is marked filled only once its links to
blocks not yet copied are cut and its write mapping is gone (before, a
fork in between left a child a filled block jumping into unfilled code).
The threat model these defend is in docs/security-model.md (Executable
memory).

A fork child has no memory entries (they are not inherited). Under
Rosetta it takes them again (the region briefly read/write, not
executable, while the child's only thread is in macOS27Tool). On an Intel Mac
the maximum protection does not allow that: the child's executable
memory is frozen; new guest code there is interpreted and new callbacks
take the NX-fault path.

Test: `guest/wx` (C and Swift, native/JIT/--interp/AOT): no region of
the process is writable and executable, and no writable mapping of
executable memory stays, after translated code, chained branches,
thunks and island entries have run (before: 3 to 6 regions; with the
persistent write view of the previous version, 1). `test_jitlock sigs`
reads the thunk tables. Measured on the development host (Rosetta, load
14 to 29), clang compiling one file, interleaved, fastest of 7: before
1.21 s, after 0.91 s (13,000 W^X writes for 28,000 blocks, 32,000 links
and 56,000 thunks); a steady loop 1.68 to 1.71 s both. No Intel run yet.

Not verified on Intel hardware: block chaining rewrites a 4-aligned
rel32 in code other threads may be running, with one store and no
serializing instruction on the threads that run it. That keeps the
store whole (it never crosses 8 bytes or a cache line), and both the
old and the new target are complete translations, but it is not the
cross-modifying-code protocol Intel documents (the executing processor
synchronizes). Rosetta runs on the development host say nothing about
Intel processors; this needs a stress run on one.

## Patched guest code pages stayed writable

`m27_code_write` (the one writer of guest instructions: the shared-cache
selector and GOT-load rewrites, and the compatibility patch of one
image) made each page it touched readable and writable and never made it
read-only again, so those guest code pages stayed writable for the life
of the process, and no protection call was checked. It now writes page
by page: the page's protection is read, the page is writable for the
copy only and gets that protection back (a poisoned `M27_CODE_ALIAS`
page stays `PROT_NONE`). A page that cannot be made writable is reported
and the write refused; one that cannot be made read-only again stops the
process. These writes, the sealed-data stores of blocks.c and the Swift
metadata field rewrites of swiftmeta.c go through one writer in code.c
(`m27_guest_write_begin`/`_end`), one at a time, which reads a page's
protection under its lock and records the interval it made writable: a
fork child gives that interval its protection back and frees the lock
(`m27_code_fork_child`; before, a fork during such a write left the
page writable and the lock held in the child). A fork during
`m27_wx_region` leaves at most a region that is read/write and not
executable, or read/execute with no memory entry, which nothing in the
child writes. The fork-lock audit script of another branch
(tests/host/fork_locks.py) is not in this tree. The patches are applied before any of the image's code runs
and an image patched this way gets no AOT cache. Test: `test_macho`
(page read-only again at the guest address and in the alias, a patch
across a page boundary, an unmapped page refused). Some hardening of this area is in progress for the next release.

## @ paths in a restricted process, now that app libraries are guest code

dyld expands no `@executable_path`, no `@loader_path` from the main
executable's LC_RPATHs and no relative path in a restricted process: set-ID,
or one with a `__RESTRICT` segment (which an embedded stub carries over).
macOS27Tool's own loader applied that rule to set-ID processes only. While an app
library ran natively, dyld refused such a path for it; since app libraries
with an ARM slice load as guest code (below), macOS27Tool's loader resolved
`@rpath/` through the main executable's `@executable_path` rpath in a
`__RESTRICT` program, where native arm64 fails. The loader now refuses
@ paths for a set-ID program and a main executable with a `__RESTRICT`
segment, as dyld does. Test:
`tests/tools/identity.sh` case `restrict` (`dlopen @rpath/libidplug.dylib`
failed natively, succeeded under JIT and `--interp`; now fails in all three).

## App libraries share the guest ARM representation domain

`guest/xinhab` linked a universal Swift helper whose x86_64 slice macOS27Tool opened
natively. ARM Swift stores pointer extra inhabitant i as i; x86_64 Swift
stores it as i << 1. Passing the address of `[Int]??` or `Three` through
`UnsafeRawPointer` loses the type at the crossing, so the helper and program
read different enum cases. Rewriting words based on their location cannot
supply the missing type.

Dependency candidates outside OS locations now load their usable ARM slice
as guest code, even if an x86_64 slice exists. The rule uses resolved paths
and the existing candidate expansion, without app or library names. System,
/usr/lib, /Library/Apple, cryptex and shared-cache libraries retain the
existing policy (including guest libc++). Guest run-time `dlopen` follows
the same rule. Normal guest signature and library-validation checks still
apply; a rejected ARM image cannot fall back to native loading. Native-only
app libraries retain native binding. `M27_NATIVE_APP_LIBS=1`, OPEN tier only,
restores the earlier native-first policy for diagnosis unless the guest signature
requires library validation; that case clears the option before dependency
loading and reports it once, with the other switches such a program ignores
(`m27_guest_switches_for`, security-model.md). OS classification uses only canonical disk paths,
excludes writable `/System/Volumes` aliases (Preboot retains OS policy), and
checks cache-only names separately. Native callers try dyld before ARM-only
fallback. An already loaded native app library retains its single native
instance, with one verbose diagnostic.

`sh tests/guest/appdomain.sh` covers Data-volume aliases, native caller search
overrides, native instance reuse and the runtime/library-validation signature
flags. These review regressions await coordinator execution.

The regression requires all 14 lines to equal native arm64 under JIT,
`--interp` and AOT; measured 2026-11-17: all three match. Its diagnostic runs
with `M27_NATIVE_APP_LIBS=1` assert that the untyped-pointer mismatch remains
(`guest wrote [Int]?? case 0, native read 2`, and output differing from
native). `guest/dlrpath` also distinguishes the ARM and x86_64 slices of a
universal run-time helper. Bridge fixtures that use a universal helper as a
stand-in for a native library set `M27_NATIVE_APP_LIBS=1`. Remaining limit:
values shared through untyped pointers with native OS libraries still cannot
be converted.

This change does not supply type information or load OS Swift frameworks
as guest images.

## Open (high): guest-written Swift values copied by native code in storage

macOS27Tool certifies a Swift value where it crosses a boundary it intercepts, and
the contents of array storage and generic boxes at their final destruction
(entry below). Before that, native code can still copy, assign or destroy
an element itself: an array's copy on write and `swift_arrayInitWithCopy`
or `swift_arrayAssignWith*` called inside libswiftCore, and the element
witnesses those call. A nil guest code wrote there in the arm64 encoding
(an `Any` holding a `C??` nil in an `[Any]`, for example) then reaches a
native witness unconverted, which can retain or release an invalid
reference. Since storage of an element type with a nil whose encoding
differs is admitted as a carrier (entry below: `[Data?]`, `[C??]`, a struct
holding them) instead of refused when made, this gap covers those element
types too: a native copy of such an element out of guest-made storage reads
the guest's nil. Also not covered: Dictionary and Set storage, boxes whose
metadata no guest-made box hooked, and storage of an element type guest
code never made storage of. In storage native code made, a value the walk
cannot read is destroyed as found; one it finds in the guest's encoding
but cannot convert (in a shared existential box) is refused. Hooking a
storage type and registering guest-made storage are conditions of
admitting it: when either fails, the storage is refused. Coverage of
native copies and assignments (initialized-storage tracking and the
runtime's array operations) is the next step.

Report-only (v0.0.1). A value no row or rule certifies either way is
reported and passed as found, as before the refusal policy, instead of
refused (`swiftvalue.c` `uncertified`): an unresolved active representation
(at any boundary: a guest call of a native witness, a result, a lent value,
an array element, a stored value at its final destruction), an unresolved
assignment destination, a type graph or guest-defined fields past the
walk's bounds, storage of an unsettled type whose destruction cannot be
hooked, and a child task result that only needs certifying. It prints `Swift value survey: not
certified, passed as found (report-only): REASON (...)` and its
`m27-swift-audit` records once per (type, reason), where the diagnostics
go; such a value can still be misread (entry "refused again" below).
Known-wrong values stay refused: a walk failure the walk knows is right
(`Recipe.h` `M27_SV_KNOWN_WRONG`: a REFUSE row, an architecture-different
layout, an outer nil or invalid existential that is no value of its type,
a patch over a tag bit or past the patch capacity, a guest-encoded nil in a
shared box), invalid type metadata, a storage element type or child task
result with a nil to convert and no rule or hook, a lent value that needs
conversion and cannot be copied, the ownership and ABI cases of an
activation whose value needs conversion, malformed storage (null,
overlapping, array extent), missing Optional metadata and failed
allocations. A value holding a type whose fields are not known (no
reflection metadata) is refused when beside it lies a nil to convert or a
part the walk cannot read, such as an Optional around it whose case it
cannot tell: such an Optional is refused also when it holds a value
(over-refusal, the safe side). A published existential of a native
protocol with the guest's conformance (its witness table arm64 code native
code calls through macOS27Tool's callbacks), or of a special representation such as
the Error box, is not certified but not known wrong: reported, its payload
still walked for a known-wrong part; only a witness table word that is no
conformance is known wrong. Beside a type whose fields are not known it is
still refused, as above. The test
switch `M27_SWIFT_VALUE_STRICT=1` (test builds) refuses uncertified values
as before, and the Swift value tests run under it. Test: `guest/svpolicy`
(report-only, and a known-wrong refusal either way), `guest/svfacts`,
`guest/svconformance` (the existential verdicts).

Strict refusal returns per type (v0.0.2). Report-only now applies only to a
value whose innermost uncertified types (those its `m27-swift-audit`
records name) are all on the report-only list, `src/swiftvalue_report.inc`:
the types one boot of the 27.2.1 image logged as uncertified, written by
`tools/m27_sv_reportlist.py` from those records; a generic type outside
the standard library is listed with all its instantiations (by its name
without generic arguments: an app's `ForEach` of its own element type is
the boot's `ForEach`'s generator type). Any other uncertified
value is refused, after its audit record and a `Swift value survey: not
certified and not listed for report-only` line. A type leaves the list
when a row certifies it. The boot argument `m27_swift_value_report=1`
(every process and build; `M27_SWIFT_VALUE_REPORT=1` in an open process)
restores report-only for every type: for the boot that collects a list,
or when an unlisted type stops a program. The admission is made once per
(type, reason), as the report is. Limits: the list covers only what that
boot ran and logged; App-Sandboxed processes log to the unified log as
private records, so their types are missing until a boot with private
data logging collects them (until then such a process needs the boot
argument); a guest type is
listed by name, so another program's type of the same name is admitted
too. Test: `guest/svpolicy` (an unlisted value refused by default,
admitted listed and under `M27_SWIFT_VALUE_REPORT=1`), `aot/opts`.

## Swift value walk: per-type facts, carrier rules, the survey image's audit

The walk (`src/swiftvalue/Recipe.c`) consults a per-type facts table before
its own rules: `src/swiftwalk_gen.inc` (generated for one OS build, keyed by
mangled type name with private contexts' addresses removed, applied only in
a process whose x86_64 shared cache is the table's and only while the live
value witness table has the row's size, stride, flags and XI count;
`src/swiftvalue/Facts.h`). A row decides before any rule, the small-POD one
included: SAME passes the type as found and settles its node at the gate;
DYNAMIC walks it by the rules (an existential's contained value as its
dynamic type); REFUSE refuses; CONVERT (Optionals) lists every case with
each architecture's image and defined-bit mask, and a value whose bits
under an empty case's mask are its image is patched, only those bits
rewritten, each patched word inside the value (any size). An empty case
whose mask is empty, or whose x86_64 image or mask is not what the type's
own witness writes over zeros and ones, is refused. An Optional the table
does not list (a guest's instantiation) over a listed type of XI class
POINTER has its nil translated by the pointer rule at the row's word (q on
arm64, 2q on x86_64, any depth; the offset checked against the Optional's
own witness). A type with no row (every guest type, and native types not
listed) keeps the rules, which refuse what they cannot certify.
A noncopyable type (value witness flag IsNonCopyable) was refused at the
gate before its row was read; a SAME row now settles it there, and without
one it is still refused (`guest/svnoncopy`: boxes of `Mutex<Int>` and of
`Mutex<AsyncStream<@Sendable () -> ()>.Continuation>`, the latter under the
generated table's key, equal native under JIT, `--interp`, AOT with fixture
rows; refused without them). A SAME row, any type, applies only to the
native type it names, proven positively (`Facts.c` `native_identity`): a
non-generic type's metadata in a native image; a generic one's what
`swift_getGenericMetadata` returns for its native descriptor and arguments,
each argument native in turn and each conformance the one
`swift_conformsToProtocol` finds; tuples, metatypes, existentials and ObjC
wrappers the runtime's own; a native destroy witness. A guest `Mutex<Int>`
of a module named Synchronization, a `Mutex<Guest>` and heap copies of
native metadata are refused (`guest/svnoncopy`, `host/svidentity`). A
function type's row admits any signature (its value's layout is fixed).
Not measured: the generated rows on 26B131.

Guest-defined types (`src/swiftguest_gen.inc`, generated; under the test
switch `M27_SWIFT_GUEST_FACTS` a fixture's rows): a guest struct or enum with
no walk row gets the row of its identity, never of its name: its nominal
descriptor in a loaded guest image of the row's LC_UUID at the row's offset,
the image's verified CodeDirectory hash the row's, a non-generic type's
metadata its descriptor's singleton metadata cache, or, for a type with no
metadata initialization, static metadata at the row's offset whose words
and value witness table lie in the slice's sealed constant data (`SG_READ_ONLY`, read-only
since its fixups: a writable copy, or static metadata linked into
`__DATA`, has no row); the row's metadata initialization (NONE or
SINGLETON) must be the descriptor's. A generic one's is what
`swift_getGenericMetadata` returns for the row's arguments (native ones by
walk key and native row, guest ones by their rows), and the live witness
table's size, stride, flags and XI count the row's. Every field (an enum's
cases, by its field descriptor) must be the row's, through each nested guest
row, bounded at 9 levels and 256 nodes; a native generic over a guest type
(`Sa` with a guest index: `[K]`) is checked by its native descriptor, its
argument's row and its key. A row whose fields are not the live type's is
REFUSE, and none of it (XI class, images) is used; a remembered row is
used again only while identity, layout and fields still hold (a walk plan
built from it is not rebuilt: rows assume guest metadata is not rewritten
after the runtime completes it, nor its image unloaded while in use). A SAME field needs a
SAME row (a native generic over a guest type: Array, Dictionary, Set
storage, whose elements are certified where the storage is made, an
Optional proven SAME with its argument's XIs, or a SAME argument row). SAME settles the type (also storage element types); CONVERT walks a
struct field by field at the live offsets, an enum by its case images (one
case must match; differing tag words patched) and then the active payload by
its field row, only where no tag bit lies inside the payload; an Optional of
a guest row's type of XI class SAME has its nil read from its own injected
image. `guest/svguest`: multi-payload enums over a resilient native struct
(runtime-laid, native witnesses), one with a `Data?` payload, and a struct
of `Status?`, `Data?`, `String?`, `[Fault]`, an enum whose payload has
static metadata, through native Optional and Array witnesses, and nils
alone: equal to native under JIT, `--interp`, AOT with them, and since the
runtime-laid enum rule below also without rows or with rows of another
UUID, cdhash, offset, size or metadata initialization; refused with a row
of another field or static metadata offset, and with the static metadata
linked into writable `__DATA`. The shipped table has no rows yet. Not covered: an indirect case
other than SAME, payload walks of spare-bit tags, guest classes.

Source encoding: from three Optional levels a pointer word's encodings
overlap (arm64's 2 is x86_64's first inhabitant). The walk is told who wrote
the bytes (`Recipe.h` `M27_SV_SOURCE_*`): guest storage (results of guest
callbacks, guest calls of native witnesses) is read in the guest's encoding,
a value native code made (`witness_to_guest`: nils native witnesses make,
native generic results) in the native one, and a word two readings of a
value of unknown source give different meanings is refused. So native
`T???.some(.none)` (word 2) becomes guest 1, not guest `.none`. CONVERT
images take the same reading.

ABI rules added to the walk, needing no table: an existential metatype with
witness tables (`any P.Type`, metadata word then tables) has a thick
metatype's inhabitants at its first word (k against 2k; the carrier of
`Optional<BoundInputsView>`); an Optional whose inhabitants are a one-byte
carrier's values (Bool, an enum with no payload case) has the same nil on
both, when arm64's choice of most-inhabited field is the same (the carrier
of `Optional<ToolbarItemGroup<V>>`, its `isEmpty` Bool).

The survey image's audit: boot argument `m27_swift_value_audit=1` (every
process, every tier; `M27_SWIFT_VALUE_AUDIT=1` in an open process), read
only by a survey build (`make SURVEY=1`) or a test build; a release build
ignores it, says so once and refuses. It lets a value macOS27Tool would refuse go
on, as `M27_SWIFT_VALUE_PASSTHROUGH=1` does, and writes one
`m27-swift-audit {JSON}` line per (refused type, reason) with the type's
table key, kind, size, flags, XI count, offset and depth, the keys from the
root, the boundary and the guest caller and native witness by image UUID and
offset: no address, no path; private records in the unified log
(`swiftvalue.c` `audit_record`; CONTRIBUTING.md, Debugging).

Measured on the host (27.2, whose caches are not the table's):
`host/swiftlayout` sections M (both carriers on arm64 and x86_64, walked;
refused before), K (table keys, table order) and F (fixture rows in a test
build: `FBox???`'s word 2 is `.some(.none)` read as native, `.none` read as
guest, refused unknown; a 9-byte CONVERT row by its masks; an empty mask and
a stale x86_64 mask refused; a REFUSE row on `Int8` unsettled);
`guest/svcarriers` (the carriers through native tuple witnesses, equal to
native under JIT, `--interp`, AOT; refused before); `guest/svfacts`
(fixture rows SAME, CONVERT, REFUSE; the audit record; a release build
ignoring the audit); `guest/overlaynil` with a fixture row for its
placeholder (POINTER at word 16) equals native by default. Not measured: the
generated rows themselves (their cache is 26B131's), the native-source path
through a real native generic result, and a whole image under the audit.

## Swift values macOS27Tool cannot certify are refused again

Partly superseded by report-only (Open (high) entry above) for values no
rule covers.

A Swift value crossing to native code that the walk could not certify
passed through unpatched by default. That is not "at worst a low-address
crash": an arm64 nil can be another valid value of the x86_64 type (a third
pointer extra inhabitant: arm64's 2 is x86_64's `.some(.none)`), spare-bit
enum tags select another case, and a wrong case releases what its owner
releases again. Now (`swiftvalue.c` `decline`) such a value is refused: the
survey lines and schema, then `Swift value boundary refused: REASON (...)`
and abort. Refused: an active representation with no rule (including
metadata kinds the walk has no rule for: extended existentials, fixed-size
arrays, functions other than the measured closures and blocks), layout,
spare-bit and extra-inhabitant counts that differ by architecture, an
ambiguous witness ABI or ownership, an unresolved assignment destination,
null or overlapping storage, and a failed allocation a needed conversion
depends on. A value is passed as found only when the walk proves each part
of it is a patched nil or in one of three classes (`Recipe.h`
`M27_SV_PASS_*`; named under `M27_BRIDGE_CHECK` as `Swift value passed as
found: CLASS`): identical representation and ownership, an inactive payload
behind a discriminator both sides read alike, or opaque storage only its
owner touches (a live object of the shared native domain, an existential a
native witness only copies, an out-of-line box, and an `Optional` of a
guest struct or enum whose tag witnesses are guest code, read by the code
that wrote it).

Which values are examined: every value whose type graph has a node not
settled from metadata alone (`Recipe.c` `settled_node`: a POD under 8
bytes with no extra inhabitants, a type of integers and floats only,
structs and tuples by their fields, an `Optional` whose nil reads alike,
functions, objects, metatypes, Builtins, and a native struct positively
resilient with no generic argument: the frozen-struct table covers its
image's build and does not list it; an uncovered image or an enum is no
evidence). A type declared differently on arm64 is settled only where macOS27Tool
installed and read back its arm64 layout (`Swift.Float16`). So
an enum or existential, or a kind with no rule, is examined even with no
nil to convert. A type graph past the walk's bounds (depth 32, 1024 nodes,
64 fields, 4096 bytes) and a failed allocation of the type walk are
refused, never cached as unaffected. A live existential is certified by
walking its inline value as the dynamic type (native copies call that
type's witnesses on it); an out-of-line value is walked in its box and must
need no conversion (a box is shared, and its last release destroys the
value natively); a class-bound object and an Error box pass as owner-opaque, and so does a guest type, inside an
existential or at a guest call of a native witness, whose witnesses are
all guest code. Nils native witnesses make for guest code (`witness_to_guest`)
and native generic results take the same decision on the way back. A child
task's result is written by guest code and copied by the concurrency
runtime before any boundary macOS27Tool sees, so `swift_task_create` and
`swift_asyncLet_begin` refuse a result type that needs certification
(converting the result where the guest writes it is not done). Storage
guest code fills and the runtime destroys with native witnesses wherever
its last reference goes (array storage from `swift_allocObject` of
`_ContiguousArrayStorage<E>` or `_allocateUninitializedArray<E>`, a
generic box from `swift_allocBox`) is refused when it is made if its
element type is past the walk's bounds. An element type with a nil whose
encoding differs is admitted as a carrier when every such nil has a
certified conversion (a walk rule, or a facts row with case images; a row
without them, or a REFUSE row, still refuses) and the storage's destroy hook
can be had: hooking and registering it are then conditions of admitting it,
and its final destruction converts those nils (below). Before, such storage
was refused when made (`guest/carrierdestroy`: arrays of `Data?`, `C??` and
structs holding both, one of 241 stored fields, and generic boxes of them,
released by native code). Nils inside a positively resilient native type are written by its
native witnesses and do not count. An element type that is only not settled
(an enum, an existential) is not refused there: its storage is certified at
its final destruction instead. Once guest code makes array storage or a
generic box of such a type, macOS27Tool takes over that metadata's destroy function
(one per instantiated element type, so storage native code made is covered
too) and, before the runtime destroys the contents, walks each live element
and rewrites its nils in place to the native encoding (the destruction is
exclusive and final). A shared existential box is never rewritten; an
element the walk cannot certify is refused in storage guest code made; in
other storage one in the guest's encoding that cannot be converted is
refused and anything else left as found (the open entry above). Registered
storage is kept in a set whose removed slots are reused and compacted
(`svpolicy` anymany: 200000 arrays); a rebuild publishes the new table
before freeing the old one, and a fork child recounts the table it holds.
Metadata in a guest image's sealed constant data (prespecialized storage
metadata) gets its hook through the loader's one-store window; before, its
storage was refused when made (`guest/sealedstorage`, metadata hand-laid as
swiftc prespecializes no stdlib class; a daemon's own copy is not measured).
A box macOS27Tool may not rewrite passes when every nil in it is already in its
reader's encoding (`host/swiftvalue`: an `Any` boxing a native `C??` nil). This hook replaces symbol interposition of
`swift_arrayDestroy`: the array storage's deinit calls it directly inside
libswiftCore (measured), where no interposition reaches. Guest calls of an
opaque existential's own witnesses (`Any`, `any P`) are intercepted like an
Optional's. A struct or tuple whose reflection reports no fields but
has bytes (built without reflection metadata) has unknown fields: refused,
not taken as empty. An element of a trivially destroyed (POD) type is not
walked at its storage's final destruction, which reads nothing; before,
such storage of `UnsafePointer<Int8>?` was refused there
(`guest/poddestroy`: arrays and a generic box released by native code).
The walk reads structs and tuples of up to 256 stored fields (before, 64:
a larger type was uncertifiable); a final destruction takes its patches
from a heap buffer of that many. A guest struct with layout-string value
witnesses whose layout string the runtime builds from its fields' metadata
(`swift_cvw_initStructMetadataWithLayoutString`, a struct holding a UUID)
has its fields of native types read by the native witnesses in the native
encoding (measured: a `C??` nil of 1 in it makes `swift_cvw_destroy`
release address 1): its nils are converted at a final destruction, and
guest calls of its witnesses convert like a frozen native struct's. One
whose layout string guest code compiled has guest functions read its enum
fields' cases (both encodings of a `C??` nil destroy cleanly): it keeps the
guest's encoding, as one with guest witnesses does.

Closed gaps: guest calls of native Optional, tuple and array witnesses
handed an uncertified value over unchanged without any decision; a lent
view that needed conversion but was not bitwise-takable went unchanged; a
failed scratch allocation left an assignment destination or array elements
half converted. All are refused now. `M27_SWIFT_VALUE_PASSTHROUGH=1` (open
tier, no boot argument; it replaces `M27_SWIFT_VALUE_STRICT`) is an
experimental triage switch that accepts memory corruption: such a value goes
on, reported once per (type, reason). It no longer drops the patches of the
parts the walk certified (a refusing field's siblings).

Measured: `guest/svpolicy` copies tuples of a `C??` outer nil through the
native tuple witnesses. Beside an ObjC object, a closure and a nil `Int?`,
and as an `Any` holding a `C??` nil, each is converted and the output equals
native arm64 under JIT, `--interp` and AOT (the `Any` faulted before the
payload walk). Refused: beside an `InlineArray` (no rule for its kind; with
the switch it equals native, its sibling nil converted), an `InlineArray`
beside a class reference only (passed unexamined before), a 65-element tuple
(faulted before), an AsyncStream's `next()` returning such a value, an `Any`
whose boxed value holds a `C??` nil destroyed in a tuple (passed before) and
a task group of `C??` (faulted before). A native frozen enum the guest
built (`_PlaygroundQuickLook`) is examined (taken as native-made before).
`guest/asyncnil` runs its `Task<Node??>` case on its own: refused by
default, equal to native with the switch. Also refused: an array of `C??`
filled with a nil and released by guest code (faulted before), a generic
captured `C??` variable (its box), and a struct built without reflection
metadata holding an `Any.Type??` (passed as scalars before). An `[Any]` holding guest-written `C??` nils
dropped, its value copied and dropped, or assigned over, and a generic
captured `Any` holding one, equal native arm64 (all four faulted before);
`M27_BRIDGE_CHECK` names the conversion at destruction.
`guest/optwitness` keeps its values in arrays of nested Optionals and
`guest/sitepack` in arrays holding an Optional of a native struct no table
covers: both are refused by default (checked for `optwitness`), and their
engines run with the switch. `guest/overlaynil` now stops by default at an
`Optional<Optional<P>>` whose nil is a third pointer inhabitant; its three
engines run with the switch. Since storage of such element types is admitted as a
carrier (entry above), `svpolicy`'s array of `C??` and captured `C??` and
`optwitness` by default equal native arm64, converted at destruction, and
`svpolicy`'s past-the-bounds tuple has 257 elements.

Impact, from the survey lines of 26B131 runs (types seen, all of the
"unresolved active representation" reason, in calls and in published
results): refused now: a published `SwiftUI.DropDelegate` existential (a
native protocol, guest conformance), `Optional<SwiftUI.BoundInputsView>`
(88 bytes, no `Optional` rule), `Optional<SwiftUI.ToolbarItemGroup<G>>`
(42 bytes, xi 0xfd; refused on the host too), `SwiftUI._Glass.Variant.Role`
(an 8-byte native enum whose case the walk cannot read) and a published
guest-protocol existential of 40 bytes that the guest-protocol rule did not
admit. Each of those programs now stops at that boundary. Certified since
their survey (no refusal): `Optional<(Swift.Bool) -> ()>` (function rule)
and `Optional<SwiftUI.Binding<Swift.Bool>>` (measured on the host). Not
measured again: `Optional<SwiftUI.Binding<Optional<SwiftUI.SwipeActionResultToken>>>`.
Limits: `InlineArray` of anything but scalars has no rule and is refused;
task results of any type that needs certification are refused, not
converted; copies and assignments of stored elements inside native code
(an array's copy on write, `swift_arrayInitWithCopy` and the witnesses it
calls) are not intercepted, so a guest-written nil there can still be read
natively; Dictionary and Set storage and boxes made by native code are not
covered; storage of an element type guest code never made storage of is not
hooked; an uncertifiable element in storage native code made is destroyed
as found; the tag witnesses of an enclosing
enum with more than one empty case are not intercepted. More
values are walked at each intercepted call than before. The classes are
host-tested only; an image run is needed to see which programs stop.

## Swift `dynamic` functions under the image's interface units

A Swift `dynamic` function begins with `swift_getFunctionReplacement(&link,
itself)`. The runtime compares `itself` with `*link`, so that argument must
reach the native runtime as the guest address. macOS27Tool binds this function and
`swift_getOrigOfReplaceable` EXACT with no argument scan. That rule ran only
when no interface unit typed the function. The 26B131 libswiftCore unit
types both EXACT with argument mask 0x3 and 0x1, so on the image `itself`
was replaced by a native thunk. The comparison failed and the function
tail-called itself forever. Music hung this way at launch: no window, 100 %
CPU, with and without AOT. The rule now comes before the unit. Test:
`guest/dynfunc` writes a unit with the image's rows for the host's
libswiftCore (the same 26B131 build); without the fix, JIT hangs under both
-O and -Onone. Limits: guest `@_dynamicReplacement` records are still not
applied, and the generated unit's masks for these two rows are a generator
finding.

## `m27 --aot` with no FILE

The install instructions say to run `sudo /usr/libexec/m27 --aot` once
after the first start-up, but `m27 --aot` needed FILE arguments and printed
its usage. With no FILE it now caches the image's default set: each path of
`/usr/lib/m27/aot-list` (the programs the payload was built to cache), or,
on an image without that list, each program of `/usr/lib/m27/stub-identities`.
It runs `m27 --aot FILE` for each, up to four at a time. As root the caches
go to `/private/var/db/m27`. A listed file that is not present is counted and
skipped. A program that already has a cache it would load (same identity,
same libm27) is skipped, so a rerun writes only missing and stale caches;
each program prints an `[N/M]` line. `m27 --aot --check [FILE...]` writes
nothing and reports each cache valid, missing or stale (exit 1 if any is
not valid; for one FILE, 3 missing and 4 stale). Test: `guest/aotdefault`.
The payload's LaunchDaemon `m27.aot` (/System/Library/LaunchDaemons) runs
`m27 --aot --auto` at each start-up: background priority and low-priority
I/O; after a user has logged in (and 2 minutes more) it runs the default
set, then writes /private/var/db/m27/auto-aot.done naming this libm27's
generation. With that marker present it exits at once, so it runs again only
after an update brings another libm27. Limits: the time on the target Mac
has not been measured; a stale cache is replaced, not removed, so a program
that left the list keeps its old file; no notification when it finishes.

## libswiftos `_swift_os_log` and `_swift_os_signpost_with_format` from guest code

The os overlay's `os_log()` and `os_signpost()` with `CVarArg` arguments end
in two libswiftos functions that take a `va_list`:
`_swift_os_log(dso, ra, log, type, format, va_list)` and
`_swift_os_signpost_with_format(dso, ra, log, type, name, id, format,
va_list)`. Guest code that calls them itself (a C variadic wrapper that
forwards its `va_start` list, or Swift that inlines `withVaList`) bound them
directly: the native function got the guest's arm64 `va_list`, a pointer to
8-byte slots, as an x86_64 `va_list` and faulted in libswiftos
`_os_log_encode` reading its fields. Dock does this from its display
reconfiguration callback, so every display change ended it with SIGSEGV.
Neither name is in an SDK header, so neither is in `src/vlist_gen.inc`.

Both are now hand rows of the `va_list` table (index 5 and 7, read from the
arm64e code; the tests below check the x86_64 side). `call_with_va` passes arguments past the sixth in
SysV stack slots, so a `va_list` may now be the seventh or eighth argument
(x6, x7).

`guest/oslog` calls both from a C variadic (`oslog`, with the signpost's
format and `va_list` in x6/x7) and from Swift `withVaList` (`oslogswift`),
with integer, 64-bit, double and object arguments and a null signpost format.
Before the change both programs ended with SIGSEGV at the instruction of
Dock's reports under JIT and `--interp`; after it, their `log show` records
equal native arm64's under JIT, `--interp`, AOT and the old-stub mode.

Limits: `%s` with a C string is not a valid libswiftos argument (native arm64
faults in the same encoder); the tests do not use it. As for every row of
the table, a list from Swift's `getVaList` (already an x86_64 `va_list`,
`src/valist_builder.c`) is not converted correctly. Not yet measured in Dock
itself.

## Native blocks that share one invoke function

A guest call of a native block's invoke is typed on its first call by
that block's ObjC signature (`bridge.c` `type_by_objc`, or
`m27_note_native_block` when the block reached guest code as a `@?`
value), and the plan was kept for the invoke's address. One invoke can
serve blocks of different types: every block made by
`__NSMakeSpecialForwardingCaptureBlock`, NSXPC's reply blocks among them,
has CoreFoundation's `__forwarding_prep_b___` as invoke, which reads its
arguments as the calling block's own signature says. Once one reply
typed it with a signature the register bridge cannot place (a struct of
doubles), later replies of other types were placed by that signature:
arguments arrived as zeros or as whatever lay above the call's stack
area. gamed's exported object crashed in NSXPC's reply decoding
(`objc_opt_isKindOfClass` or `objc_lookUpImpOrForward` under
`_replacedWithDistantObject`, with a stack address or a libm27 address
as the argument).

Now every call through a block-typed plan reads the signature address of
the block in x0 (four guarded word reads, no Mach call). When it is the
plan's own string, in the shared cache, the plan is used. Otherwise the
block's signature is read and compared: another type is placed by that
signature for this call only, and the first such call in a process is
logged (`typed per call`). `M27_BRIDGE_STATS` counts these calls. A
signature noted from a block is now copied, as one found at a first call
was: a heap block's signature is freed with it.

`guest/xpcreply` has a guest exported object call reply blocks of five
types over an anonymous listener in the same process, twice: a CGSize
with a string first, then two strings, a double and a long between
strings, seven strings and nine strings (NSXPC answers the two-string
reply with a block of its own, not a forwarding block). JIT, `--interp`
and AOT print what native arm64 prints. Before the change the mixed reply
lost its last two arguments and the seven-string reply crashed as gamed
did.

Limits: a block-typed invoke whose blocks keep their signature outside
the shared cache (a native library not in it) reads the whole signature
through Mach on every call. On the development host a native
`dispatch_block_create` block called 200000 times took about 45 ns more
per call (about 240 ns before). Which reply type gamed's first one was is
not known; the crash reports match this failure, not a traced value.

## Packed stack arguments in one merged store

A native Swift function with no interface-unit record gets its packed arm64
stack arguments from the guest call site's stores (swiftcc.c
`m27_swift_sitepack`). Two call-site shapes still got the word copy:
- a store that holds several arguments at multiples of 8: four constant
  `Int32` zeros stored by one `stp xzr, xzr`. Every store looked
  word-aligned, so no layout was looked for;
- the store that also allocates the outgoing area (`stp xzr, xzr,
  [sp, #-32]!`), emitted when the caller's frame has no reserved call area.
  The scan stopped before it.

`AppSubscriptions` `UserSubscriptionContextData.init` has this shape: four
`Int32` at `[sp]`..`[sp+12]`, then the address of its `OfferType?` at
`[sp+16]`. The word copy passed the `Int32` from the wrong words and a stale
stack word as the `OfferType?` address. Encoding the value with the native
`JSONEncoder` then read a tag byte out of range and jumped through the
enum's `rawValue` table: SIGBUS under `RawRepresentable.encode(to:)`.

Now:
- A store wider than the callee's read of its first slot is split into
  several arguments when the x86_64 callee's read widths, each at its
  natural alignment, fill it exactly. Anything else (a read of unknown
  width, a remainder, a single argument) refuses as before.
- The callee's slots are read whenever a site has stores, so a merged store
  at a multiple of 8 is found. Until a split is tried, such a site keeps the
  word copy without a refusal line.
- A pre-index store that writes sp (not a frame push of x29/x30, not at a
  function start) ends the window. Its offsets count from the sp it writes.

`guest/sitepack` has a new case `encode`. A guest builds that shape with
constant zeros (`stp xzr, xzr, [sp, #-32]!`, then `str` of the `Offer?`
address). The values go into a guest `Codable` board (keyed and unkeyed
containers, an enum with payloads, optionals), which native `JSONEncoder`
encodes and `JSONDecoder` decodes. Before the change JIT, `--interp` and AOT
faulted (rc 139) in `Offer.rawValue`. Now all three print what native arm64
prints (layout `0.4,4.4,8.4,12.4,16.8`).

Five earlier cases had merged constant Bools and were expected to refuse:
`pair0`, `pair16`, `quad`, `opts` and `mgr`. Their output differed from
native. `box` was expected to keep the word copy and faulted. All six now
take a layout and equal native.

Limits:
- A callee that reads only part of a wider argument (a truncating
  conversion) next to a narrow one could split a merged store wrongly. The
  split trusts the x86_64 read widths; no case seen does this.
- A merged store whose callee does not show its slots (no frame-pointer
  prologue, code the decoder refuses) still gets the word copy.
- So do FP/SIMD stores among the arguments (`str q0` of four `Int32`).
- An interface-unit record of kind K remains the exact source. The unit
  generator leaves this initializer UNKNOWN, because its arm64e code reads
  the four `Int32` with one `ldr q0`.

## Guest calls of a frozen native struct's own value witnesses

An optimized guest build that inlines `View.overlay(alignment:content:)`
into a specialized `body` builds `_OverlayModifier<P?>` itself, with P a
SwiftUI struct whose nil is an inner guest Optional's extra inhabitant: the
nil is written inline in the arm64 encoding (1 at offset 16, where x86_64's
witnesses expect 2). Guest code then copies and destroys the value through
an outlined copy that calls SwiftUICore's own value witnesses for the frozen
struct, which macOS27Tool did not intercept: only libswiftCore's Optional, tuple and
array witnesses and those of views lent to native modifiers were known by
address. The native copy took the 1 for a live payload and `swift_retain`
faulted at 0x8.

Now the first guest call of a native function without an exported name
(`src/bridge.c` bare bind) is checked by `m27_swift_witness_probe`
(`src/swiftvalue.c`): when its metadata argument (x1 for destroy, x2 for the
copies, assigns and takes) is a struct's metadata whose value witness table
holds that very function in that slot, the struct is native and its module
freezes it (`frozenstruct_gen.inc`), its slots 0-5 join the witnesses whose
guest calls convert (`m27_swift_witness_native`): the value goes to the
witness with its outer nils in the native encoding, and a value it produces
gets back the source's bits. Reads of the candidate metadata use the guarded
probe. A resilient native struct is left alone: guest code cannot build it
inline, so its nils are its witnesses' own.

`tests/guest/overlaynil.swift` adds four `inlined` lines (a generic `Tile`
View whose specialized body inlines overlay, hovered or not, inner value
present or not): JIT, `--interp` and AOT crashed in `swift_retain` at 0x8 on
0e75f64; with the change all 16 lines equal native arm64.

Limits:
- Only frozen native structs; a frozen native enum's witnesses, and
  witnesses with an exported name (libswiftCore's layout-string
  `swift_cvw_*`), are not probed.
- A guest-made value passed by value to another native generic function
  (`AnyView(body)` with the inlined body above) is still not converted; it
  faults the same way inside that function's copy.

## Swift.Float16 through native metadata

x86_64 macOS libswiftCore declares `Swift.Float16` as a stub: its metadata
(`$ss7Float16VN`) is a struct with no fields whose value witnesses are the
empty tuple's (size 0, stride 1), and it has none of the type's members or
conformances (only `init()`, the metadata accessor and the descriptor are
exported). Guest code binds its Float16 metadata to it, directly and through
mangled names. Generic code saw size 0: `MemoryLayout<Float16>.size` was 0,
a generic copy copied nothing (`copied(1.5)` returned a stale 2.25), and
`Float16?`, tuples and collections holding Float16 were laid out wrong
(`(Float16, Int8, Float16)` size 1; a copied `Float16?` nil read as present).

Now (`src/swift.c` `float16_layout`), when the first Swift guest image is
registered and libswiftCore is loaded, that metadata's value witness pointer
is set to `Builtin.Int16`'s table (`$sBi16_WV`: size and stride 2, alignment
2, POD, no extra inhabitants), which is Float16's arm64 layout
(`Builtin.FPIEEE16`). Only a stub is changed: a struct with no fields whose
witnesses have size 0. Native x86_64 code cannot use the type.

`tests/guest/svarchdiff.swift` compares generic sizes, strides and
alignments (`Float16`, `Float16?`, a tuple, an array), copies, Optionals,
a dictionary, a tuple and an `Any` cast with native arm64 under JIT,
`--interp` and AOT: on 0e75f64 they differed; now they are equal. The walk
still refuses values holding Float16 (`archdiff_gen.inc`, entry
"Multi-payload enum rules from generated tables").

Limits: x86_64 libswiftCore has no Float16 members or conformances.
- Printing or interpolating a Float16 through `Any` finds no conformance and
  prints the reflected stub, `Float16()`; native arm64 prints the number.
- Guest code that imports a Float16 conformance or member (generic code over
  `BinaryFloatingPoint`, `Float16.SIMD*Storage`) gets an unresolved-import
  message at load; a call of a missing member stops at that trap, and a
  missing conformance descriptor faults in `swift_getWitnessTable`.
  Providing them would take a native implementation of each member.

## Rosetta, MAP_JIT and fork

On the development host, `test_fork` (`make test` and `guest/fork`) died
with SIGBUS (KERN_PROTECTION_FAILURE) in JIT emission: 13 of 200 runs, six
at a time. Each of the 12 crash reports shows the same state. A worker is
writing a block into the code cache (`emit_block`). The address lies in an
`r-x/rwx` map entry over the part of the cache that has run. The main
thread is inside `fork`. Rosetta's exception handler ended the process.

The protection is Rosetta's. Once x86 code on a MAP_JIT page has run, the
page reads back `r-x` (`mach_vm_region`). After the next write, which raises
no signal, it reads `rwx` again: Rosetta catches writes to code it has
translated. When the write comes on another thread while the process forks,
it is not resolved. The process ends, and a SIGBUS handler does not run.
`tests/host/mapjit_fork.c` has no macOS27Tool linked and does the same: 28 of 200
runs fail with writers that run their code, 0 of 200 with writers that do
not (`noexec`; interleaved, eight at a time). An Intel Mac has no such
protection: MAP_JIT memory stays `rwx`, and the kernel resolves fork's
copy-on-write faults itself. macOS27Tool's fork handling (no prepare handler; the
child re-initialises the locks) is not involved, and the runtime does not
change.

Under Rosetta, the parent's JIT workers in `test_fork` now translate without
running (`m27_jit_translate`, for host tests). Code that has not run is not
protected. The workers are throttled so that they still translate at the
last fork (about 110,000 blocks a run, against about 50,000 when they run
their code). Each child still translates and runs a block. With a child
handler that leaves `jit_lock` alone, 6 of 300 children hang in translation
(10 of 300 when the parent runs its code), so the test still catches an
inherited JIT lock. After the change 500 of 500 runs pass, six at a time
(load average 20 to 90), with no crash report. `JIT_RUN=1` makes the parent
run its code under Rosetta again.

Remaining: under Rosetta, a macOS27Tool process can still die this way if it forks
while another thread writes the code cache. `guest/fork` does this (four
guest threads translate while the main thread forks); it has not failed in
the gate. No Intel run confirms the Intel side yet.

## C++ imports with BOOL parameters from native libraries

ObjC `BOOL` is `bool` on arm64 and `signed char` on x86_64 (objc.h
`OBJC_BOOL_IS_BOOL`). A C++ function with `BOOL` in its signature therefore
has two mangled names: `b` in the arm64 slice, `a` in the x86_64 one. A guest
import of such a function from a native library did not resolve. Books'
reader framework logged `unresolved import
__Z53TSTCellSetRichTextPayloadClearingIDConvertToPlaintextP7TSTCellP18TSTRichTextPayloadbb`
on every launch: the x86_64 TSReading exports it as `...aa`, and a call
would have reached the unresolved-import trap. In TSReading alone, 45 arm64e
C++ exports are missing from the x86_64 slice under the same name, all for
this reason (measured on the 27.2 arm64e and x86_64 caches).

When the import's own name is not found natively, macOS27Tool now reads the
function's encoding (the Itanium mangling walk in `src/bridge.c`,
`m27_cxx_bool_types`) and finds where the builtin type `b` occurs:
parameters, pointees, template arguments, function types, and a template
function's result. Not every `b` is a `BOOL`, so each choice of them spelled
`a` is looked up. Exactly one native function must answer. Two different
functions (another overload) leave the import unresolved, as before.
The binding uses the native name for interface-unit lookups. All 45 TSReading
names resolve this way, each to one function. `-vv` prints each rewrite.

`tests/guest/cxxbool.sh` builds a universal ObjC++ helper whose x86_64 slice
exports the `a` spellings: two `BOOL`s, a C++ `bool` next to a `BOOL`,
`BOOL *`, a static member, two template instantiations and a plain C++
`bool` function. JIT, `--interp` and AOT print what native arm64 prints.
Before the change, all three modes aborted on the unresolved imports.
`bridgetest` checks the positions the walk reports.

Limits:
- At most six `b`s per name (`M27_CXX_BOOL_MAX`); a longer name is not
  rewritten.
- A name the walk does not read (local names, expressions in template
  arguments, vendor suffixes) is not rewritten.
- Data symbols carry no parameter types and are unaffected.
- Imports only: a guest's `dlsym` of the arm64 name on a native library
  handle is not rewritten.
- A `BOOL` value crosses as it is: arm64 passes `bool` as 0 or 1 extended to
  32 bits, which is the same `signed char` value on x86_64.

## dlopen of @rpath, @loader_path and @executable_path names from guest code

Guest code's `dlopen` reaches dyld through `libm27_identity`'s interposer.
dyld expands `@rpath`, `@loader_path` and `@executable_path` against the
image that called it. That image was `libm27_identity`, so the names
resolved in `/usr/lib/m27`. Xcode 27.2 aborts at launch on this:
`dlopen(@rpath/Frameworks/libIDEApplicationLoader.dylib)` tried
`/usr/lib/m27/Frameworks/...`. Two more steps were missing:
- a guest dlopen of an ARM-only `MH_DYLIB` failed, because the guest
  fallback after native dyld accepted only `MH_BUNDLE`;
- `dlsym` refused any guest function's address, also to guest code, which
  calls the function itself.

Now:
- The interposers pass their return address to the runtime
  (`m27_identity_bundle_hooks2`). A call from the bridge's native-call
  trampolines is a guest caller.
- For a guest caller, such a name is expanded with the dependency
  resolver (`for_each_candidate`: the calling image's `LC_RPATH`s, its
  loaders' and the main executable's, and the set-ID restrictions). dyld
  then opens the first existing file by its absolute path, so a universal
  library still loads natively.
- When dyld cannot open the file, an ARM-only bundle or dylib loads as a
  guest image, through the loader dependencies use, for native callers too:
  NSBundle loading a framework (an `MH_DYLIB`) is how Xcode loads its
  plug-ins (`DVTUserInterfaceKit`: "incompatible architecture" ->
  NSCocoaErrorDomain 3585 before). `guest/native-bundle` checks a native
  caller's dlopen of an ARM-only dylib.
- `dlsym` returns a guest function's address to a guest caller; native
  callers are still refused one (no untyped function ABI).
- A runtime with an older `libm27_identity` keeps the previous behaviour.

`guest/dlrpath` builds an app bundle (`Test.app/Contents/MacOS`,
`LC_RPATH @executable_path/../Frameworks`). Its program opens an ARM-only
library by `@rpath` and again by `@executable_path`; that library opens its
sibling by `@loader_path`; the program also opens a universal library by
`@rpath` and a missing name. JIT, `--interp` and AOT print what native arm64
prints. Before the change the `@rpath` and `@loader_path` opens failed with
dyld's `/usr/lib/m27/...` candidates.

Limits: native code that dlopens an `@`-name keeps dyld's own expansion
(against that native caller). A guest dylib loaded this way stays loaded, as
dependencies do.

## The host-code check of a first-call bind reads the image, not the kernel

A native address that no import bound (a pointer from dlsym, a native
function pointer, a block's invoke) is bound on its first call
(`bridge.c` `bind_bare`). Before calling it macOS27Tool checks that it is
executable host memory, so data or arm64 code is never run as x86 code.
The check asked the kernel with `mach_vm_region_recurse`, descending into
the shared-region submap. On Intel hardware (MacBookPro9,2, 26B131), in a
translated process's map, that took tens of milliseconds per call. `M27_PERF`
there (ControlCenter) put 4.1 s of a first open after a
restart in plan lookups, against 0.1 s warm, and 9.3 s of ControlCenter's
launch. All of that time was in `mach_vm_region_recurse` under
`m27_bridge_plan_for_call`, about 46 ms for each of the open's 53
first-call binds.

The check now asks first which native image holds the address (`dladdr`,
which on the development host takes under 0.04 ms). The answer is the
initial protection of the segment of that image's load commands that
contains it. Only an address in no native image (macOS27Tool's own code areas,
generated code, guest images) still goes to the kernel. A pointer into a
non-executable segment is refused as before. `M27_BRIDGE_STATS` reports
`host-code checks=N by image, M by the kernel`.

`guest/hostcode` calls `strlen`, `sqrt` and `CFAbsoluteTimeGetCurrent`
through dlsym pointers under JIT, `--interp` and AOT. It prints what native
arm64 prints, with all three checks answered by the image and none by the
kernel. A call through a pointer to libc's `optarg` (`__DATA`) is still
refused ("not executable host memory").

Limits: the time saved is known only as the cost removed (the profile
above); a before/after on Intel hardware is not measured. Some hardening of this area is in progress for the next release.

## Swift value checks looked their symbols up on every call

The Swift value and witness code (`src/swiftvalue.c`, `src/swiftvalue/`,
`swiftschema.c`, `swiftobjects.c`, `swiftresult.c`) compared metadata
and witnesses with libswiftCore, Foundation, CoreGraphics and ObjectiveC
symbols. It named each one with `dlsym(RTLD_DEFAULT, ...)` at the point
of use. That lookup walks every loaded image's export trie, through
libm27_identity's dlsym interposer. `common_byte_optional_case` alone
made ten lookups for each value a guest witness call passes.

On Intel hardware (MacBookPro9,2, 26B131) these lookups were most of
the CPU of the interactions measured:
- ControlCenter's panel layout: at least 80 of the 127 samples under the
  witness-patch collection were in `dlsym`'s trie search.
- Dock's animation thread during a hover sweep: 142 of 222 samples.

Each such site now resolves its symbol once, with `M27_DLSYM("name")`
(`include/m27/dlsym_once.h`): a static word per call site, written
atomically. A found address is kept, since these libraries are never
unloaded. A symbol not found is looked up again on the next call, since
its library may load later. 134 call sites use it, among them the four
integer types `c_integer_enum` looped over. The behaviour is otherwise unchanged:
the same symbols, compared the same way.

Measured on the development host (Rosetta), with a guest calling
unspecialized generic code on `(any P)??` values (copy and `isSome`
through libswiftCore's Optional witnesses), 20,000 iterations, JIT:
10.45 s and 10.50 s before, 0.52 s after (1.28 s on a cold first run).
That is about 520 us -> 26 us per iteration. `make check` covers
correctness.

Limits:
- The other files' literal `dlsym(RTLD_DEFAULT, ...)` calls (bridge,
  interpose, signals, ...) are unchanged; they are not on these paths.
- The remaining 26 us per iteration is not attributed yet; the host's
  sampler sees only Rosetta's frames. The reflection walk
  (`swift_reflectionMirror_*` per field) and the crossings are the
  candidates.
- The time saved is not yet measured on Intel hardware.

## A guest C callback that returns a struct indirectly: SIPathFilterCreate

SpotlightIndex keeps a path filter's `evaluate(ctx, path)` callback, made
by `SIPathFilterCreate(alloc, info, copy, release, evaluate)`. It calls the
callback later (`SISearchCtx_FSI::vinitContext`) with a zeroed 28-byte
result `{u64, u64, u16 x6}` that is returned indirectly: on x86_64 the
buffer is in rdi and ctx and path move to rsi and rdx; on arm64 the buffer
is in x8. mds passes a guest function. macOS27Tool gave it an untyped thunk, so
the guest received the result buffer as ctx. mds sent a message to it,
whose isa is 0, got a NULL IMP and crashed at address 0 (26B131, twice
while Finder searched).

`src/callbacks.c` now binds `_SIPathFilterCreate`'s argument 4 with that
signature (`{?=QQSSSSSS}^vr*`). A callback signature whose result is not
void takes the general signature-thunk path (`m27_guest_entry_for_sig`),
which moves rdi to x8 and the rest to x0 and up; void callbacks keep their
register-exact path. The signature comes from both 26B131 slices and the
native ObjC metadata of `-[MDPathFilter filterFullPath:]`, which mds's
evaluator forwards to. Over all arm64-only userland programs of 26B131 it
is the only C-ABI indirect-result callback handed to native code on the
paths used.

`guest/aggspi6` gains `si-path-filter`: a native `SIPathFilterCreate` with
the real prototype keeps the guest's copy, release and evaluate, and a
test-only native function calls evaluate the way vinitContext does. With
the binding, JIT, `--interp` and AOT print what native arm64 prints,
through a signature thunk with no NX faults. Without the binding all three
crash in `strlen` on the shifted arguments.

Limits: a guest function pointer stored into a structure that native code
calls later with an indirect result is not covered unless its API is
listed. Swift closures with indirect results go through the swiftcc
bridge, not this path.

## A 2064-byte record by value: MRMediaRemoteRequestVideoThumbnails

`_MRMediaRemoteRequestVideoThumbnails` (MediaRemote) takes a 2064-byte
record `{double[256]; uint64_t; float; float}` first, three pointers and a
completion block, which it invokes as `block(thumbnails, error)`. On x86_64
the record is on the stack at 0x10(%rbp); on arm64e a pointer to it is in
x0. `src/aggspi_gen.inc` gains its row (`v{?=[256d]Qff}^v^v^v@?`), the first
with a block argument.

The row alone was not enough: the signature marshaller kept a fixed
256-slot (2 KB) area for SysV stack arguments and refused the call ("too
many stack arguments"; the record needs 258 slots), so the UNKNOWN route
still passed x0 as a scalar. The area is now sized from the signature, an
upper bound of each argument's slots with alignment, up to 1024 slots
(8 KB). An ordinary call's frame is smaller than before.

`guest/aggspi6` gains `mr-thumbs`: a native stand-in with the real name
and prototype checks the record and calls the guest's block. With the
row and the change, JIT, `--interp` and AOT print what native arm64
prints, and the block arrives through its thunk with no NX faults. On
9568ead all three crash.

Limits: a signature needing more than 1024 stack slots is still refused.
NowPlayingTouchUI, the only guest importer in 26B131, is a Touch Bar UI;
this call is not exercised on the MacBookPro9,2.

## A client context by value: NodeCreateSemanticNodeQuery

`_NodeCreateSemanticNodeQuery` (DesktopServicesPriv) takes five pointers and
then a 24-byte client context `{info, retain, release}` by value: on x86_64
the record is on the stack at 0x10(%rbp), on arm64e a pointer to it is in
x5. Both slices pass it on as `NodeClientContext&`, and the query calls its
retain and release. Without a row the call took the UNKNOWN route: the
native side read the record from stack words the guest never wrote and
called one as `retain`. Finder on 26B131 faulted this way. `src/aggspi_gen.inc`
gains one row of generator output (`^v^v^v^v^v^v{?=^v^?^?}`). The record is
copied onto the native stack and its two function slots get thunks: the
guest's retain and release arrive as thunk callbacks, with no NX faults.

`guest/aggspi6` gains `node-query`: a native stand-in with the real name and
prototype calls the guest's retain and release, with a tagged and a counted
info and with no callbacks. With the row, JIT, `--interp` and AOT print what
native arm64 prints. On 399e78e all three crash, calling a word of the
guest's stack (0xdead...5b).

Limits: other functions that only forward a record to their callee stay
untyped. Equal size alone does not type a record that may carry callbacks.

## Nils in the results of native generic functions

A native generic function the guest calls through its unspecialized entry
point builds its result in the guest's storage with the native witnesses of
the result type, so an empty case there is in the x86_64 encoding. For a
result `G?` whose G gets its inhabitants from a pointer word (`C?`, `(Int,
C?)`, C a class), the Optional's nil is G's first extra inhabitant: 1 on
arm64, 2 on x86_64. Guest code specialized for G reads the word inline,
takes 2 for a live object and retains or releases it. Finder on 26B131
died this way twice in an hour (`objc_retain(0x2)` from guest code at
Finder+0x793ddc): the end of a `for try await (offset, node)` over
`ThrowingTaskGroup<(offset: Int, node: FINode?), any Error>`, whose
`Iterator.next()` is libswift_Concurrency's.

A binding now qualifies when its demangled name is a method or getter of a
type whose result is an Optional of one of the type's depth-0 generic
parameters (`Swift.ThrowingTaskGroup.Iterator.next(isolation:) async
throws(B) -> Swift.Optional<A>`; `src/swiftcc.c` `m27_swift_genres_*`).
At the first call macOS27Tool finds Self's metadata among the argument registers
and x20 (a generic native struct or enum named like the entity's context;
the position is the signature's, so it holds for every call), instantiates
`G?` in that context with Self's generic arguments, and converts the value
at the result address with the rule of a nil a witness makes
(`witness_to_guest`: outer nils only, where guest code reads them inline).
The result address is x8 for a synchronous call, converted when it returns,
and x0 for an async one: its continuation (ResumeParent) is replaced for
that invocation and restored when the native callee resumes it; the value
is converted then, unless an error was thrown (the result is not
initialized then).

Shapes covered, measured under JIT, `--interp` and AOT:
`ThrowingTaskGroup.next()`, `ThrowingTaskGroup.Iterator.next()` (typed
throws), `TaskGroup.Iterator.next()`, `AsyncStream.Iterator.next()`,
`AsyncThrowingStream.Iterator.next()`, and at `-Onone`
`Dictionary.Values.Iterator.next()` and `Set.Iterator.next()`, each with
`C?` or `(Int, C?)` elements, plus a child that throws and a stream that
finishes with an error. `tests/guest/asyncnil.swift` runs them built `-O`
and `-Onone`: on 399e78e every mode crashes at the first group's end; after
the change all 11 lines equal native arm64 in both builds. A Finder-shaped
loop (`(offset: Int, node: Node?)`, node used after the store) gave
Finder's exact fault on 399e78e (`objc_retain+0x22`, x0=0x2).

Limits:
- A function whose result is not spelled `G?` of a depth-0 parameter of its
  own type: associated types (`A.Element?`), the function's own generic
  parameters (free functions, `withCheckedContinuation<T>`), protocol
  extension methods, results wrapping G further (`[G]?`, `(G, Int)?`).
- Methods that receive their type's generic arguments rather than Self's
  metadata (a non-mutating method of a struct passed by value, such as
  `AnyIterator.next()`): no Self metadata is found and nothing is converted.
  AnyIterator's results come from the guest's closure, already in its
  encoding.
- An element whose own nil is two levels deep (`AsyncStream<C??>`, result
  `C???`, whose nil is 2 on arm64 and 4 on x86_64) is beyond the walk's
  bound of two consumed inhabitants and still faults.
- Guest code that reaches these functions through a protocol witness
  (`AsyncIteratorProtocol.next()` from generic code) handles the result with
  the Optional witnesses (entry below), not here.
- Native code that later reads the converted value itself, not through a
  witness the guest calls, sees the guest's encoding, as for the entries
  below.

## Swift callees that dladdr cannot name

A guest function passed to a native Swift function is a Swift function
value: its entry is marked so that a native call into it passes rax (the
x86_64 indirect result) as x8. Whether the callee was Swift came from
dladdr of the native address, which names no symbol for many exported
shared-cache functions. A closure given to such a generic function then
wrote its result into macOS27Tool's scratch area, and the native caller read its
own uninitialized buffer (a `swift_retain` fault at 0x10).

The plan now also records it from the Swift mangled name the guest bound
the import under (`m27_plan.swiftfn`, `src/bridge.c` make_plan), kept by
every later plan of the address; dladdr still answers for the rest.
`tests/guest/swiftcallee` empties a helper's symbol table and strips the
guest's local symbols. Limits: a Swift function reached only through a
bare native pointer or a non-Swift alias that dladdr cannot name still
gets a plain entry; its indirect results still go to the scratch area.

## Guest-made views lent to native View modifiers

A native protocol extension method of SwiftUI.View (`sheet`, `padding`,
every modifier) takes self indirectly in x20 and copies it with Self's
native value witnesses. Guest code specialized for Self built that value
inline, so a nil whose inhabitants come from a pointer word is in arm64's
encoding: `HStack { if show { acc }; Spacer() }` with `acc: AnyView?` holds
`AnyView??`, whose outer nil is 1 on arm64 and 2 on x86_64. The Bluetooth
Settings pane on 26B131 called `sheet(isPresented:onDismiss:content:)` on
such an HStack; the copy took 1 for a live AnyView and `swift_retain`
faulted at 0x8. Behind it, the guest's own destroy of the temporary went
through the view type's native destroy witness and `swift_release(0x1)`
faulted.

Such a binding is recognized by its mangled prefix (`$s7SwiftUI4ViewP`) and
demangled name (`(extension in M):SwiftUI.View.`; `src/swiftcc.c`
`m27_swift_viewself_*`). At its first call macOS27Tool finds Self's metadata among
x0-x7 and the first eight stack words: struct, enum or Optional metadata
of a native type, followed by a witness table whose conformance descriptor
is SwiftUI.View's for that type (the positions are the signature's, so they
hold for every call). self is then lent as a copy whose nils native
witnesses read are in the native encoding (`m27_swift_borrow_to_native`,
the walk of a value handed to a native witness); the guest's value is not
written. Self's native value witnesses (slots 0-5) join the guest-witness
interception, so the guest's later copies and destroys of it convert like
an Optional's. A nil inside a field of a guest-defined struct or enum
(reached through struct and tuple fields) keeps the guest's bits in every
walk of a value handed to native witnesses: that field's witnesses are
guest code. An Optional around a guest type is read by its own native
witnesses and is converted as before (`tests/guest/overlaynil`'s `Leaf?`).

`tests/guest/viewselfnil.swift`: views with `AnyView??` built inline and
passed to `sheet`, nested in a VStack conditional, and a guest View struct
holding the field. On f30d604 JIT, `--interp` and AOT crash in
`swift_retain`; after the change all lines equal native arm64.

Limits:
- Guest-made values passed to other native generic functions (not View
  protocol extension methods) are not converted.
- Guest calls of libswiftCore's exported layout-string witnesses
  (`swift_cvw_initWithCopy`, `swift_cvw_destroy`, ...) are not intercepted.
- An Optional around a guest struct whose own fields hold such a nil, when
  present, has those fields converted although guest witnesses read them.
- The copy needs a bitwise-takable Self of at most 16-byte alignment;
  others are lent as the guest wrote them.

## Optional witness nils returned to native code as a callback's result

Guest calls of libswiftCore's Optional witnesses (`src/swiftvalue.c`
`m27_swift_witness_native`) leave the nils they make or copy in the guest's
encoding: a store or inject of an empty case gets the arm64 extra
inhabitant (`witness_to_guest`), and a copied or taken value gets back the
source's bits (`witness_restore_produced`), so that guest code reading the
value inline sees its own encoding. A value made that way can leave the
guest as the indirect result of a callback. ControlCenter on 26B131
(`CompactModuleSliderView.body`, hovering the Sound module) passes
`View.overlay(alignment:content:)` a closure `{ if hovered { placeholder } }`
whose result is `V?` with V itself an Optional over frozen SwiftUI structs
(their inhabitants come from an inner guest Optional's pointer). Its
unspecialized generic code builds the result in place through the
Optional's witnesses: the nil of a pointer word as arm64's inhabitant 1,
where x86_64's witnesses expect 2 (the low bit is the ObjC tagged-pointer
bit there). overlay's copy of the result then took the 1 for a live
payload and `swift_retain` faulted at 0x8 inside SwiftUICore's value
witnesses, with no value-walk refusal logged.

Each word macOS27Tool sets to the guest's bits is noted with its value's address in
a per-thread ring (`m27_thread.swift_made`). When a callback's guest code
returns to native code (`m27_callback`, `callback_swift`), every word noted
during that activation in a value at the callback's indirect-result address
that still holds the bits macOS27Tool wrote gets back the bits the native witness
produced (`m27_swift_witness_result`); the ring is then reset to the
activation's entry.

`tests/guest/overlaynil.swift` calls overlay from unspecialized generic code
with `P` and `P?` placeholders (P a SwiftUI struct whose nil is an inner
guest Optional's inhabitant), hovered or not, present or nil: on 1de47eb
JIT, `--interp` and AOT crash in `swift_retain`; after the change all lines
equal native arm64.

Limits: only nils macOS27Tool itself wrote through a witness call, in a value whose
storage is the indirect result, are restored. A value the guest builds
elsewhere and copies into the result with its own code, or one returned in
registers, is not tracked. Guest code that calls a native type's own value
witnesses (not libswiftCore's Optional, tuple and array ones) is not
intercepted: an optimized build that inlines overlay builds
`_OverlayModifier<P?>` itself with the arm64 nil and copies it through
SwiftUICore's witness, which still faults the same way (now converted:
"Guest calls of a frozen native struct's own value witnesses"); and native code's
nils read inline by specialized guest code (`-Onone` and concrete callers
of a native generic result) are not converted either, except the results
of the entry below.

## Guest single-payload enums and guest-protocol existentials in the value walk

After 9dce413 ControlCenter still refused two kinds of value at every
start, each dropping the whole value's plan (a sibling nil then reaches
native witnesses in the arm64 encoding, as in the entry below):

- `ControlCenterApp.ControlCenterDisplayableGridSizes`: a guest enum with
  one payload case whose empty cases are the payload's extra inhabitants
  (8 bytes, 0x7ffffffd: a reference payload and two empty cases). The walk
  decoded only multi-payload enums. Now (Recipe.c `collect_inner`, Enum.c
  `guest_single_payload_enum`) a guest enum with one payload case, no extra
  tag bits and the payload's inhabitants left over is decided from the
  word `selected()` finds for the payload: empty case e is that word equal
  to c + e on arm64 (c the inhabitants the payload consumed itself), with
  no patch, since the enum's witnesses are arm64 code; the next eight
  values are an outer Optional's nils and are refused; anything else is
  the payload, walked.
- `any ControlCenterApp.ControlCenterDisplayable`: a live existential in a
  published value needed every witness table and conformance descriptor in
  no guest image (7be71ac), and this one is a guest protocol with guest
  conformances. Native code cannot name a guest protocol, so it never calls
  through its tables; it only copies the container. Now an existential whose
  protocols are all Swift protocols defined in a guest image (the protocol
  references after the existential metadata's count, no ObjC protocol, no
  superclass constraint) admits guest tables. A native protocol's table must
  still be native.

`tests/guest/optwitness.swift` adds `(E, C??)` tuples for guest enums with
an `[Int]` or a class payload and two or three empty cases: JIT, `--interp`
and AOT crashed in `swift_retain` at 0x8 on 9dce413, and all 227 lines equal
native arm64 after. `tests/guest/svconformance` keeps refusing guest
conformances to native protocols (`Identifiable & AnyObject`, static and
generic; `CustomStringConvertible` in an opaque existential) and now admits
a guest protocol's existential, class-bound and opaque (all refused on
9dce413).

Limits: a guest single-payload enum whose payload `selected()` does not plan
(a payload whose inhabitants are not a pointer-like word) is still refused,
and so is one with extra tag bits. The existential rule does not walk the
boxed value, as before.

## Optionals over guest spare-bit enums

The Swift value walk (`src/swiftvalue/Recipe.c` `collect_inner`) had no rule
for an Optional whose payload is a guest-defined multi-payload enum with its
tag in the payloads' spare bits, when the Optional's nil is one of that
enum's extra inhabitants. 9e983eb taught the walk to decode such an enum's
cases (Enum.c `guest_spare_bit_case`), but an Optional over one still fell
through to the last rule and was refused. A refusal drops the whole value's
plan: the nil of a sibling nested Optional then reached native witnesses in
the arm64 encoding, and `swift_retain` faulted at 0x8 inside
`tuple_initializeWithCopy`. ControlCenter on 26B131 crashed this way on
opening a module's list (`Optional<ControlCenterUI.ModuleStackListDisclosureControl>`,
17 bytes, 0x3ffd inhabitants), from builds that walk the values it publishes.

The Optional's nil is the enum's XI k, k the inhabitants inner Optionals
consumed, computed from the image's `__swift5_mpenum` record (Enum.c
`guest_spare_bit_xi`, over the same layout checks as the case decoder). The
enum's witnesses are arm64 code and read the encoding guest code wrote, so
that nil needs no patch; a deeper XI is an outer Optional's nil and is
refused; any other value is walked as the enum's case. The search for the
enum behind an Optional's inhabitants (through Optionals and the field with
the most inhabitants) is now one function, `xi_carrier`, shared with the
tag-byte and translated spare-bit rules.

`tests/guest/optwitness.swift` adds `(E?, C??)` tuples, E a 17-byte enum
of `(C, Int, Bool)` payloads: two cases (0x3ffe inhabitants on arm64, the
Optional 0x3ffd: ControlCenter's shape), three, or two and an empty case
(0x3ffd), copied, destroyed and assigned through the native tuple
witnesses. Before the change JIT, `--interp` and AOT crashed in
`swift_retain`; after it every line equals native arm64.

Limits: an Optional over such an enum held inside a native struct is not
covered: the enum's witnesses would then be reached through native code
that may read the Optional inline. Enums whose tag needs extra tag bits
after the payload are decoded by neither rule and are still refused.

## Float HFAs on the arm64 stack at their natural size

Once v0-v7 are taken, an HFA argument goes to the stack. AAPCS64 rounds its
stack size up to a multiple of 8; Apple's arm64 ABI does not, and packs it at
its natural size and alignment (clang: a `{float,float,float}` takes 12
bytes, a `{float}` 4, and a float after them is packed in 4). `src/abi.c`
rounded in all three places it lays out arm64 stack arguments: reading a
guest's arguments for a native call (`arm64_get_arg`), finding the stack
slots that hold code pointers (`arm64_code_slots`), and writing them for a
native call into guest code. Every stack argument after such an HFA was read
or written 4 bytes off. Double HFAs and float HFAs with an even member count
were unaffected, since their size is already a multiple of 8.

`tests/guest/stackargs.sh` now passes eight doubles, then `{float x3}`,
`{float x3}`, `{float}`, `{float}`, a float, `{float x3}` and an int, both to
a native Objective-C method and from native code to a guest block, under JIT
and `--interp`. Before the change both directions differed from native arm64
from the second HFA on.

Limits: `arm64_code_slots` changed with the others but has no test of its
own; a code pointer on the stack after such an HFA needs eight integer
arguments before it as well.

## Native stack per level of native->guest callbacks

Each level of guest -> native -> guest recursion puts macOS27Tool's frames on the
native stack between the native caller and the guest code it called:
`m27_callback_entry`, `m27_callback`, `m27_run`, `run_loop`, `native_step`,
`native_call`, `m27_native_call`. Guest frames are on the guest stack, so
the native thread's own stack pays only for those. They took about 4.2 KB a
level, where native arm64 needs about 200 bytes for the whole level: a
512 KB thread ran out at 125 levels. WallpaperAgent on 26B131 did so at 134
levels of value-witness destroys calling back into guest code (the report's
`depth=134`, SIGBUS in `___chkstk_darwin`), a chain of values released one
inside the other: the cause the entry below left open.

The big frames were state that is idle while the guest runs:
- a 1040-byte copy of the guest CPU state in `m27_callback` and
  `callback_swift`, restored when the guest returns. From the fifth level on
  it is kept in a per-thread LIFO in a mapping made at first use
  (`cpu_save_push`, 4096 slots); each segment records the count at entry
  and resets it after every native step and on re-entry, so an exception
  or longjmp that skips a callback's pop does not leak slots. The first four
  levels keep the copy on the stack, so threads that never nest deeper map
  nothing. A thread's mapping is removed with its guest stack.
- `guest_fault`'s report, inlined into `run_loop` (1160 -> 56 bytes),
  `callee_pop`'s diagnostics and the `M27_VERBOSE` callback lines (632 -> 88
  bytes in the callback), and the packed-stack-argument path of
  `native_call` (320 bytes of arrays): now out of line.

A level now takes about 1.75 KB: 293 levels fit in 512 KB under JIT,
`--interp` and AOT. `tests/guest/deepcallback.c` recurses through qsort's
comparator 250 levels deep on a 512 KB thread: on 399e78e JIT, `--interp`
and AOT die with SIGBUS in `run_loop`; after the change all equal native
arm64.

`tests/guest/faultstack.sh` scans depths on a 64 KB thread until the stack
overflows before its fault: that edge moved from 14 to 32 levels. With no
frame left above a page, the overflow is no longer taken by a
`___chkstk_darwin` probe but by a push in some prologue, and on the
development host Rosetta aborts on such a fault ("unexpectedly need to
EmulateForward") instead of delivering it; the scan accepts that as its edge.
It also accepts a first report inside `m27_on_fault` (the signal frame fit,
the handler's own 664-byte frame did not: the nested fault is reported), a
window the earlier frame sizes happened to skip.

Limits: still ~8x native arm64 per level, so a deeper recursion still ends
the thread where native code would not (`m27_cb_frame`, `m27_seg` with its
`jmp_buf`, and the native-call frames remain). A thread past 4096 nested
levels falls back to the stack copy. WallpaperAgent's own depth is not
known; 134 levels now fit with room to spare, deeper chains do not.

## A fatal fault's report has a stack of its own

A thread deep in nested native->guest callbacks can have little native stack
left. One case is a 512 KB dispatch worker running Swift jobs. WallpaperAgent
used one up in three callback levels; why it took so much is still open, and
the frames between macOS27Tool's are not walkable. (Later, with the report in place:
134 levels at about 4 KB each, see the entry above.) A fatal fault there ran macOS27Tool's
report (`fault_diag`) on that same stack. The report overflowed it, and the
process ended with SIGBUS and no report: no guest pc and no backtrace.

The report now runs on a 256 KB stack of its own, mapped at startup with a
guard page. One thread at a time uses it; another thread's report runs on its
own stack, as before.

Limits:
- When the kernel cannot fit the signal frame for the fault, the handler never
  sees it. The first report is then that overflow, at `_sigtramp+0`. Only a
  handler on an alternate stack could see it, and macOS27Tool's is not `SA_ONSTACK`
  (`signals.c` gives the reasons).
- After the report, the give-up path resumes on the thread's stack through
  `sig_resume`, which has a 2.6 KB frame. On a nearly full stack that
  overflows. The process then ends with SIGBUS instead of the fault's own
  signal, after a second report.

`tests/guest/faultstack.sh` faults in strlen at each callback depth on a 64 KB
thread, under JIT and `--interp`, until the stack overflows before the fault.
Every run must report. Before the change, depth 12 had no report.

## os_log_set_client_type is not applied for guest code

libsystem_trace's `os_log_set_client_type(type, flags)` ends the process
(`_os_crash`) unless it is still pristine: not threaded
(`pthread_is_threaded_np`), dispatch not multithreaded, and libtrace not
started. A native program calls it first thing in main. A guest's main runs
after macOS27Tool's setup and the native initializers of the x86_64 libraries it binds
to, so either can break that contract:
- macOS27Tool's own threads: `m27_bridge_stats=1` and `m27_nx_stats=1` start one each;
- libtrace started by an initializer: CoreFoundation's logs when
  `__CF_USER_TEXT_ENCODING` does not name the user.

gssd called it and crash-looped (SIGILL every few seconds) on a boot with the
stats switches. In 26B131 the only callers are GSS.framework's and
Heimdal.framework's helpers: gssd, GSSCred and kcm.

macOS27Tool now answers a guest's call itself: the request is not applied, and `-v`
prints it once. The process keeps libtrace's default client type, which is a
known difference from native.

`tests/guest/logclient.sh` checks the native traps (the control) and the
pristine native run, then macOS27Tool under JIT, `--interp` and AOT, and with a macOS27Tool
thread running. Before the change, all four macOS27Tool modes ended with SIGILL.

## AOT caches installed block by block

An AOT cache was installed whole. macOS27Tool read the file, copied its code into the
code cache and entered every block in the translation table, about twice the
file's size however little of the program ran. So under a memory limit a cache
was skipped whenever twice its size did not fit in half of what the limit left.
On 26B131, 11 daemons ran translated as they went, among them kernelmanagerd
(13 MB cache, 25 MB limit) and kernelmanager_helper.

Now the file is mapped read-only. Its clean pages are file-backed and do not
count in the footprint. The blob's place in the code cache is reserved (pages
not yet touched cost nothing), and a block is copied in and entered when the
program first needs it: on a table miss, before the JIT would translate.
- The blob's direct links between blocks stay valid between copied blocks.
- A link to a block not yet copied is cut back to its exit stub, and the
  dispatcher chains it once the target is in.
- `m27_jit_locate` finds a copied block through the blob's own index.
- Under a limit, a lazy install is charged its index and table entries: about
  21 bytes a block.

Measured (`tests/guest/footprint.sh`, 6000 functions never run, 15.9 MB
cache, Rosetta on the 27.2 host): overhead over native 2.4 MB, against 18.6 MB
installed whole. Under a 16 MB limit the cache now loads, where before it was
skipped, and the case stays in its 3 MB budget.

Limits:
- A blob whose links are out of order, or whose first block overlaps its base
  slot, is still installed whole, as is any blob when the file cannot be mapped
  (it is then read). More than 4096 lazily installed blobs in one process fall
  back the same way.
- Each block's first entry leaves translated code once, through the
  dispatcher, where an installed blob's blocks were found by the inline probe.
- The mapping stays for the life of the process. A cache file must not be
  rewritten in place; macOS27Tool's own writer replaces caches by rename.

## Timing a process's start, PID 1 included

Before the Data volume is mounted, a root process's log file
(`/private/var/log/m27`) cannot be opened. That covers PID 1 and the programs
launchd's boot tasks start. Their lines went only to the console, which nothing
records on hardware, so nothing showed where PID 1 spent its time before
launchd's first line. macOS27Tool's log also had no timestamps.

- Lines written while the log waits for its volume are now kept in memory
  (256 KB). They are written to the file first when it opens, after a line that
  counts them, and any bytes that did not fit are counted as lost.
- With `M27_DIAG_TIME` (boot argument `m27_diag_time=1`), each line starts with
  `@SECONDS ` on the mach clock, and each startup step prints a `phase` line.
  The exec time comes from the process's start time.
- From the diag phase on, each phase line is followed by a `usage` line: user
  and system CPU time, page-ins and kilobytes read from disk since the previous
  one (proc_pid_rusage). The first covers the exec to diag, which includes
  dyld and the initializers that run before macOS27Tool's front end. In PID 1 that
  stretch took 9.0 s on a first boot, against 20-200 ms in other processes,
  and nothing else in macOS27Tool can divide it.
- With the switch, a process other than PID 1 also sends its kept lines to the
  unified log, which records them with the kernel's timestamps. A boot task
  exits before the volume is mounted, so those are its only record.

`tests/guest/diagtime.sh` checks:
- a log whose parent directory appears only after the guest starts: the kept
  phase lines come first, before the report that opened the log;
- the phases in order, and the stamps;
- one well-formed `usage` line after each phase from diag on, in the same order;
- that without the switch nothing changes.

Limits:
- PID 1's kept lines reach the file at its next diagnostics write after the
  mount, at the latest with the periodic report of `m27_nx_stats=1` or
  `m27_bridge_stats=1`.
- A boot task's lines exist only in the unified log, and only with the switch.
- Under the switch, each line a process other than PID 1 writes before the
  mount waits for the unified log's drain, about 2 ms a line.

## Guest frameworks found by bundle identifier

A guest framework is not a dyld image, so CoreFoundation never created its
bundle as it does for every framework dyld loads. As a result:
- `CFBundleGetBundleWithIdentifier` and `+[NSBundle bundleWithIdentifier:]`
  returned nil for it;
- `Bundle.allFrameworks` did not list it.

A framework that finds its own resources by its identifier then got no URL. An
app-embedded framework that loads its Core Data model this way
(`bundleWithIdentifier:` then `URLForResource:withExtension:`) stopped in a
Swift `fatalError` ("unable to load model"). `Bundle(for:)` already worked:
the identity library answers `class_getImageName` for guest classes.

macOS27Tool now creates the framework's `CFBundle` once, when it loads the framework's
executable (`.../NAME.framework/[Versions/V/]NAME`), and keeps it. CF's tables
then answer the identifier, and CF returns the same bundle to a native caller
that opens it.

`tests/guest/fwbundle.sh` checks a fat guest framework with a resource:
- by identifier, its bundle and resource;
- by class, for a plain, a resilient-ancestry, a generic and a pure Swift
  class;
- in `Bundle.allFrameworks`.

JIT, `--interp` and AOT equal native arm64. Without the change, the identifier
lookup is nil and `allFrameworks` misses the framework.

Limits:
- Only a framework's own executable registers its bundle. A loadable bundle
  (`.bundle`) or a plain dylib inside a framework is not covered.
- The bundle is created at load. A framework whose `Info.plist` is missing or
  unreadable gets no bundle, as natively.

## Swift `__VaListBuilder` in arm64 guest code

libswiftCore implements `__VaListBuilder`, behind `withVaList`,
`String(format:)` with `CVarArg` arguments and `getVaList`, per architecture:
- On arm64 a `va_list` is a pointer to a word buffer. The class holds that
  buffer: in the 27.x arm64e libswiftCore, the allocated word count is at
  offset 32, the storage at 40, and the instance is 48 bytes.
- On x86_64 it is a SysV register-save structure, with another layout and no
  `deallocStorage(wordCount:storage:)`.

Most of the class is `@inlinable`, so guest code allocates the object and
writes its fields with the arm64 layout. It imports only the metadata
accessor, `va_list()` and `deallocStorage`.

Bound to x86_64 libswiftCore:
- `deallocStorage` stayed unresolved, and the first list long enough to grow
  aborted;
- `va_list()` read x86_64 fields;
- releasing the object ran the x86_64 destroyer over arm64 fields.

`src/valist_builder.c` answers the three imports with the arm64 semantics:
- `va_list()` returns the storage, or an empty word, which is the arm64
  `va_list` the bridge converts for native calls;
- `deallocStorage` is `swift_slowDealloc(storage, wordCount * 8, 7)`;
- the accessor returns a copy of the x86_64 class metadata, made once, with
  instance size 48 and a destroyer that frees the storage and then the object,
  as the arm64 deinit does.

The x86_64 class that native code uses is unchanged. `--stats` prints the
builders made, `va_list`s, deallocs and destroyed objects.

`tests/guest/valist.sh` checks `withVaList` into `vsnprintf`, a 40-word list
that grows, `String(format:)` with mixed arguments, an empty list, and 2,000
builders made and released: JIT, `--interp` and AOT equal native arm64. Before
the change all three aborted on the unresolved `deallocStorage`.

Limits:
- `getVaList(_:)` is not inlinable. It runs in x86_64 libswiftCore and returns
  an x86_64 `va_list`, which is not converted: a guest that passes it to a
  native function gets the wrong arguments.
- The metadata copy is not registered with the ObjC runtime. The builder is
  internal to the stdlib and is not sent ObjC messages.
- The offsets were read from the 27.x arm64e libswiftCore. A libswiftCore with
  another layout needs them checked again.

## Half fused multiply-add in JIT and AOT

Half FMLA/FMLS vector and indexed .4H/.8H forms now admit subnormal inputs
and wide product/addend spans under round to nearest. Finite halves widen
exactly to normal binary64; the product is exact, TwoSum rounds the sum to
odd at 53 bits, and integer logic rounds once to binary16 with exact sticky
flags. Indexed multipliers widen once per instruction. A late decline
restores MXCSR before the helper; no partial destination is committed.

NaN/infinity, FZ16/AHP and inexact binary64 sums in directed rounding modes
retain the C/reference path. Active-lane admission, aliases, signed zeros,
live NZCV, full FPSR and adjacent FP32 constants are covered. The emitter
bound is 320 KiB for a 96-instruction block, including signal recovery.

1,054,947 complete-state comparisons and native ARM/JIT/interpreter/AOT
half-FMA comparisons pass. Controls detect omitted round-to-odd and wrong
subnormal widening; tiny-product vectors with clear FPSR isolate lost IXC.
The 16 admitted benchmark forms remove 192,000 JIT/AOT helper calls at 1,000
iterations; their forced-C control makes 256,000 calls. Twelve intentional
fallback forms still make 192,000 calls in every build. Ordinary lanes were
already admitted by the baseline JIT.

Static helper coverage stays 99.868562% (16,510 sites); this change widens
runtime admission. Generated code is 657,124 -> 657,730 KiB for the same
12,561,074-instruction program. Rosetta .8H indexed FMLA medians against a
control that routes only half FMA through C are 70.62 -> 55.01 ns/op for
ordinary lanes, 73.60 -> 54.76 for subnormals, and 74.80 -> 64.26 for wide
spans. These include loop/reset/entry costs and are information only.

## Immediate right-shift narrowing

SHRN/RSHRN, SQSHRUN/SQRSHRUN, SQSHRN/SQRSHRN and UQSHRN/UQRSHRN
now share shifting, rounding and saturation in JIT/AOT, including both vector
halves and allocated scalar forms. Rounding adds the discarded top bit after
the wide shift, so unsigned carry is retained. The clamp is shared with
SQXTN/UQXTN/SQXTUN; only active lanes contribute to sticky QC. Aliased
sources are read before the 2 forms preserve the destination low half.

All 474 static sites are covered: overall coverage is 99.868562% ->
99.872336%, the tail is 16,510 -> 16,036, and generated code is
657,730 -> 657,750 KiB across 12,561,074 instructions. The 132-form workload
at 1,000 iterations reduces JIT/AOT helpers from 1,920,000 to zero.
92,160 directed cases cover every shift, saturation/rounding boundaries,
reserved encodings, aliases, full FPSR and live NZCV within 1,147,107 passing
full-state cases. All 1,576 native instruction-comparison hashes match;
wrong rounding and omitted saturation are detected by mutation controls.
All valid operands execute inline; scalar SHRN/RSHRN and 128-bit input
lanes remain undefined through the helper.

## Integer across-lanes reductions

SADDLV/UADDLV and SMAXV/UMAXV/SMINV/UMINV now execute inline for every
allocated arrangement. Long sums widen before combining halves; extrema
reduce only active lanes, without introducing zero padding into a signed
maximum or unsigned minimum. Results clear every unused destination bit.
The existing ADDV and byte UADDLV paths remain covered. Aliases, live NZCV,
FPCR and complete FPSR are preserved.

All 277 remaining static sites are covered: overall coverage is
99.872336% -> 99.874541%, the tail is 16,036 -> 15,759, and generated code
is 657,750 -> 657,754 KiB across 12,561,074 instructions. The 30-form
workload at 1,000 iterations reduces JIT/AOT helpers from 448,000 to zero.
32,768 directed cases within 1,179,875 passing full-state comparisons cover
widths, signed/unsigned boundaries, aliases and reserved neighbours. All
1,606 native instruction-comparison hashes match. Reversed extrema and
incorrect widening are detected by independent mutation controls.
The complete branch passes `make check`, including `make test`, all native
and sanitizer oracle modes (zero IEEE-flag differences), and 104 manifest
passes with one known failure and three expected skips. The combined directed
workload reduces JIT/AOT helpers from 5,616,000 to 192,000; the remainder is
the twelve intentional FP16 fallback forms, not unimplemented integer forms.
Application/release-image acceptance and Intel performance remain separate.
All valid integer operands execute inline; reserved .2S/.1D/.2D arrangements
and the unallocated unsigned ADDV remain undefined through the helper.

## Generated tables regenerated for 26B131, with generated.lock

All 16 `src/*_gen.inc` tables are now generator output for one stated set of
inputs. Each carries its own stamped header, and `generated.lock` lists each
table's sha256, export id, format and inputs:
- the nine tables derived from a shared cache come from the 27.2.1 (26B131)
  arm64e and x86_64 caches (cache UUID 262FA161...);
- six come from the SDK 27.2 (26B118) headers, checked against the 26B131
  import census;
- gss comes from the SDK headers only.

`include/m27/gen_stamp.h` moves from 26A428 to 26B131, the build every cache
table was derived from. Before this, aggspi carried 26B131 rows under a 26A428
stamp, and several tables carried no stamp of their own. The files are taken
byte for byte; no row is edited here.

Row changes against the previous tables:
- `_MKMapRectIntersection` moves from aggspi to sigdb, typed from
  `MKGeometry.h` with the same marshalling.
- sigdb gains `___sincospif_stret`.
- narrowret gains `_CFURLIsFileReferenceURL` and `_CGColorSpaceIsPQBased`, and
  drops `_nw_txt_record_remove_key`, which nothing imports on 26B131.
- intvarargs drops `__os_log_internal`, which `src/interpose.c` traps.
- Only importer counts in comments change in variants.

The contract checker's lock check (sha256 per file, a cache table's build
equal to `M27_GEN_OS_BUILD`, the format equal to `M27_GEN_FORMAT`) passes.

Limits: a system older than 26B131 runs with tables describing 26B131 (`-v`
says so); the earlier 26A428 tables are in git history.
## SIMD tail translations

Shared packed arithmetic now covers these families in JIT and AOT. Sources
are staged before aliased destinations; scalar and short-vector writes clear
inactive lanes. Integer saturation preserves sticky QC, and all paths
preserve live NZCV and the complete FPSR.

| Family | Static helper sites before -> after | Implementation and remaining limits |
|---|---:|---|
| FABD S/D, scalar and vector | 198 -> 0 | Round subtraction before clearing its sign; special/tiny cases and half FABD retain helpers |
| SQADD/UQADD/SQSUB/UQSUB | 77 -> 0 | Wrapping arithmetic, overflow masks and exact saturation endpoints |
| SABD/UABD/SABA/UABA and long forms | 230 -> 0 | Compare in original signed/unsigned order before subtraction; widen before long arithmetic |
| ADDHN/RADDHN/SUBHN/RSUBHN | 645 -> 0 | Wide modular arithmetic and rounding before high-half selection; preserve low destination for the 2 forms |
| Vector ADDP | 123 -> 0 | Adjacent pair sums in B/H/S/D, modulo lane width |
| Indexed FMUL .2D | 102 -> 0 | Broadcast the selected lane before input admission; special/tiny cases retain helpers |
| Double vector compares | 86 -> 0 | Ordered register and zero predicates; nonfinite/subnormal inputs retain helpers |
| Integer dot and matrix products | 358 -> 0 | Exact byte-to-word products and dword sums; signed/unsigned/mixed forms, including I8MM |

Reserved encodings remain on the helper. All integer operands in the listed
valid forms execute inline. FP result declines restore MXCSR before fallback.
No instructions beyond x86-64-v2 are required.

Across 12,561,074 instructions, the combined static helper tail is
18,329 -> 16,510 (99.854081% -> 99.868562% coverage); generated code is
656,950 -> 657,124 KiB. The eight directed workloads remove 2,864,000 JIT/AOT
helper calls at 1,000 iterations; these counts do not measure application use.
1,046,755 full-state comparisons pass, alongside native ARM/JIT/interpreter/AOT
checks and each family's mutation controls. `make check` passes: 104 manifest
passes, one known failure and three expected skips, with zero unexpected
failures. Native and sanitizer oracles have zero IEEE-flag differences.

## Categories on Swift class stubs

A Swift class whose superclass comes from another module built with library
evolution (resilient ancestry) has no entry in `__objc_classlist`. The
compiler emits an ObjC class stub for it instead (`__objc_stublist`, isa 1),
and puts an `@objc` extension on it in `__objc_catlist2` as a category on that
stub. objc4 keeps such a category under the stub. libswiftCore finds the stub
through the class descriptor (`TargetObjCResilientClassStubInfo`) and passes it
to `_objc_realizeClassFromSwift`, which moves the category onto the realized
class.

macOS27Tool never read `__objc_catlist2`. On 26A428 no app had such a category, but
26B1xx apps do: one app's view controller got its `@objc` protocol
conformance's six property accessors and two more methods from one. Those
methods were missing, so `responds(to:)` and `conforms(to:)` were false and a
protocol send ended the app with "unrecognized selector".

macOS27Tool now reads `__objc_catlist2` with `__objc_catlist`. A category on a stub is
kept under the stub's address. It is attached when the guest's metadata
initialization (`swift_getSingletonMetadata`, `swift_initClassMetadata2` and
siblings) completes the class. The stub is found from the class's descriptor
(`m27_swift_class_stub`, `src/swiftmeta.c`: the class's trailing objects as
`type_descriptor` walks them, up to the stub info), as libswiftCore finds it.

`tests/guest/stubcat.sh` builds a library-evolution NSObject subclass, and a
program whose subclass of it has an `@objc` extension conforming to an `@objc`
protocol. The script checks that the guest has `__objc_stublist` and
`__objc_catlist2`. `responds(to:)`, `conforms(to:)`, protocol get and set, a
method, KVC and a class method all equal native arm64 under JIT, `--interp`
and AOT. Before the change the first send aborted with "unrecognized
selector".

Limits:
- Only non-generic class descriptors are walked; generic classes have no
  stubs.
- Categories are attached only when macOS27Tool sees the class completed through the
  trapped metadata calls above. A class completed by another path keeps its
  stub categories unattached; macOS27Tool's other deferred categories have the same
  limit.

## BOOL type codes passed to NSUnarchiver

`@encode(BOOL)` is "B" on arm64 and "c" on x86_64, and the old non-keyed
`NSUnarchiver` checks each decoded value's type code against the archive.
Measured in native programs, each Foundation accepts one direction of that
mismatch only:
- arm64 decodes an archived 'c' where "B" is asked for;
- x86_64 throws `NSArchiverArchiveInconsistency` ("read 'c', expecting 'B'"),
  but decodes an archived 'B' where "c" is asked for.

A guest decoding a BOOL with its own `@encode` therefore failed under macOS27Tool on
any archive that holds a 'c', for example one written on x86_64. The same held
for arrays, structs and `decodeValuesOfObjCTypes:`. Keyed archives and
`NSValue` accept either code on both architectures.

macOS27Tool now passes the 'B' type codes of a guest's type string to NSUnarchiver's
four decoders (`decodeValueOfObjCType:at:`, `...at:size:`,
`decodeValuesOfObjCTypes:` and `decodeArrayOfObjCType:count:at:`) as 'c'.
This decodes exactly the archives arm64 does, since both codes are one byte.
Struct and union names and quoted names are left as they are. The rewrite
uses the class-and-selector table that converts `NSTextAlignment`
(`src/objc.c`, kind 3), now also applied before a variadic native method's
call. The converted copy of a string in a guest image is made once and kept.
`--stats` prints `unarchiver BOOL strings=N unconverted=M`.

`tests/guest/unarchbool.sh` decodes archives holding 'c' and 'B' as a value,
an array, a struct, multiple values, a struct whose name contains a 'B', and
without a size. JIT, `--interp` and AOT all print what native arm64 prints.
Without the conversion, the archived 'c' throws in all three.

Limits:
- A type string outside a guest image (built at run time in heap memory) is
  passed unchanged and counted as unconverted.
- Only the four NSUnarchiver decoders are converted. A native caller of a
  guest NSCoder subclass, and other APIs that compare type strings, are not.
- Encoding is unchanged: an archive a guest writes holds 'B', as on arm64.

## Fifteen more aggregate-by-value functions in the aggspi table

`src/aggspi_gen.inc` gains 15 rows of generator output: system functions
that take or return an aggregate whose AAPCS64 and SysV classifications differ.
These are a 32-byte rect or 128-byte transform, a 40-byte callback table, a
24-byte reply chunk, a 32-byte integer rect, or `audit_token_t`. Without a row,
such a call takes the UNKNOWN route, which places the aggregate wrongly on one
side. The rows are:
- `CGContextDrawPDFPageInRect` and `CGContextDrawPDFPageInRect2`
- `IOHIDVirtualServiceClientCreate`
- the two MDS channel reply-chunk readers
- `CA_CGRectApplyTransform`
- `CGRegionGetBoundingBox`
- `AXFGeometryShiftPointFullyWithinContainerRect`
- `NUPixelRectIsNull`
- six audit-token readers

All 15 have no public header. Their signatures come from both slices' code,
and five are confirmed by a native differential. The table header is
unchanged.

Limits: no guest test in this repository calls these 15 functions;
`guest/aggspi6` and `guest/mkgeometry` cover the same marshalling shapes.
Other unsigned functions with a by-value aggregate over 16 bytes still take the
UNKNOWN route.

## Foundation.Data? arguments of native Swift functions (unit kind D)

A live `Data` has the same 16 bytes on arm64 and x86_64 (the tag is the top two
bits of byte 15: 00 inline, 01 slice, 11 empty), but `Optional<Data>.none` does
not: (0, 0xf000000000000000) on arm64, (0, 0xff00000000000000) on x86_64. The
plain bridge passes argument registers unchanged, so an arm64 nil handed to a
native Swift function arrives as a present, empty `Data` (tag 11), and a
callee that checks the argument's length fails. In the cases measured, a nil
result needs no change for arm64 code, but it is converted too.

Interface-unit records now have kind `D` (`m27/bridge.h`, `tools/m27_ifunit.py`):
class TYPED, enc `R` or `.` (whether the result in x0/x1 is a `Data?`), then
one role per argument register x0..x7, `d+` for the two words of a `Data?`.
`native_call` (`src/runtime.c`) rewrites only the exact arm64 nil of each
named argument before the call and the exact x86_64 nil of the result after
it; live values and every other register pass unchanged. The runtime infers
nothing: register positions come from the unit, whose generator reads them
from the function's mangled signature and both slices.

`tests/guest/optdata.sh` builds a universal Swift library (a `Data?` after
three words, two around an `Int`, a `Data?` result), types it with a kind-D
unit and requires native arm64 output under JIT, `--interp`, helpers-only and
AOT; without the unit the nil arrives as an empty `Data`. `test_ifunit`
rejects kind-D records without roles, with invalid roles, or not TYPED.

Limits: only a direct `Data?` in two argument registers (or the result's
two). A `Data?` on the stack (past x7), inside a struct or another enum, or a
`Data??` is not converted; neither is a nil written through memory. Until an
interface unit carries kind-D records for a system framework, its calls stay
untyped.

## JIT tail: nine instruction groups translated

Nine groups that previously always entered the interpreter helper now
translate in the JIT and AOT. The interpreter is unchanged except where noted.
On a large FP/SIMD-heavy arm64 program (12,561,074 static instructions), static
native coverage rises from 99.5283% to 99.8541% (40,921 of 59,250 untranslated
sites closed). Generated code grows by 13,558 KiB (2.1%). A 476-form
ordinary-input workload runs 5,840,000 helper calls before and none after, in
both JIT and AOT, and its checksums match native arm64 in every engine. Static
coverage counts a site as translated even when exceptional operands decline to
its helper. These counts are not execution frequencies.

| Group | Inline contract | Still on the helper |
| --- | --- | --- |
| Scalar single fused, FRECPS/FRSQRTS S/.2S/.4S, FNMUL S | Shares the packed single FMA path: binary64 product, TwoSum, round-to-odd | Special operands (including 0×∞), tiny results, unsupported controls |
| Integer widening/narrowing: add, sub, mul, accumulate; SHLL, SQXTN/UQXTN/SQXTUN, SRI/SLI, REV16/32/64, scalar ADDP, SQDMULH/SQRDMULH; scalar B/H loads and stores | Sticky QC is kept without touching live NZCV, and sources are loaded before an aliased destination is written | Scalar saturating forms and indexed widening forms |
| Conversions: H/S/D integer, scalar to GPR with explicit rounding, H/S/D format, FCVTN/N2, FCVTL/L2 | No lane is published until every lane succeeds | NaN, ∞, subnormal inputs, saturated results, unsigned 64-bit values above INT64_MAX, GPR→H above 65536, FZ16/AHP |
| LD2/3/4 and ST2/3/4, multiple-structure, every allocated arrangement and post-index | Same element order as the interpreter. Loads stay temporary until the last read succeeds; writeback happens only on success | Multi-byte-element stores that cross a 4 KiB boundary; single-structure lane and replicate forms |
| FADD/FSUB/FMUL/FDIV .2D, FSQRT .2S/.4S/.2D | Packed SSE after integer admission of every operand | Nonfinite or tiny results (MXCSR is restored first) |
| Half FMUL/FADD/FSUB (vector, indexed, scalar), FMIN/FMAX/FMINNM/FMAXNM | Exact binary64 result rounded once to binary16, the same machinery as FMLA. Min/max select using integer keys | Subnormal or nonfinite inputs, FZ16/AHP, half division, scalar half fused operations |
| FCCMP/FCCMPE S/D; FPCR/FPSR reads and writes | The condition is tested before the operands. FPCR writes skip FLDCW when the x87 rounding mode is already correct | NaN, ∞, subnormal operands; half FCCMP |
| FRECPE/FRSQRTE S/D | ARM estimate tables reached through a pointer in the CPU structure (offset 0x408), so translated bytes stay position-independent | Zeros, subnormals, NaN, ∞, negative square-root inputs, denormal-output boundaries; half estimates |
| AESE/AESD/AESMC/AESIMC | AES-NI, only when CPUID advertises it | All AES forms on CPUs without AES-NI |

A fix in passing: the shared admission checks now restore MXCSR before
falling back. Previously, under FZ, a scalar D-to-S conversion of a tiny normal
input could raise IXC along with UFC, and a subnormal input could lose IDC.

**AOT format 7.** The AES choice is part of the cache identity. A cache
generated with AES-NI records the libm27 UUID with its last byte XOR 1, and the
runtime accepts only the current CPU's exact profile. `m27-image-payload`,
`m27-install.py`, `m27-aot-extend` and `m27_release.py` accept exactly these
two derived identities, and package dependencies still name the unmodified
runtime UUID. Version 6 caches are rejected before execution. The installer
removes them as stale. (Format 8 replaced the XOR with a CPU profile field; see CPU profiles
for translation and AOT caches.)

**Validation.** About 934,000 complete-state cases pass, covering all
RMode/FZ/DN settings, aliases and sticky FPSR. The native instruction
comparison (1,265 lines) agrees with JIT, interpreter, helpers-only and AOT. The
encoder check passes 41,847 forms. Each group has mutation controls under
`tests/aot/`. Five saved 200,000-record oracle corpora show zero mismatches,
with IEEE-flag difference counts unchanged: interpreter 0 in every mode, JIT 4
(simd) and 4,981 (block).

**Limits.** Speed on Intel hardware is not measured yet, and no application has
been accepted on it. Double fused arithmetic (5,996 sites) stays on the helper
until an exact implementation shows a measured Intel speed advantage. FLDCW
skipping was checked for pending x87 exceptions only on a host that does not
deliver them. 8,552 sites are deliberately excluded: BRK traps, and SVE/SME,
which macOS27Tool neither supports nor advertises. That caps static coverage at
99.9319%. The other 1,211 untranslated sites remain implementation work,
largest families first:
- SHA and PMULL (588)
- indexed widening multiply (240)
- scaled fixed-point conversions (77)
- other integer scalar/count/reverse (76)
- integer halving add (63)
- other register shifts (59)
- single-lane/replicate structures (58)
- SQSHLU (18), half scalar move/compare (12), double FNMUL (12),
  double numeric min/max (8)

## MapKit 32-byte HFA functions in the aggregate-by-value table

`MKMapRectForCoordinateRegion` takes an `MKCoordinateRegion` and returns an
`MKMapRect`, four doubles each. On arm64 both are HFAs in `v0-v3`. On SysV they
are MEMORY class: the argument goes on the stack and the result through a hidden
pointer in `rdi`. No signature described the function, so the call took the
UNKNOWN route. That route's inference cannot tell a 32-byte HFA from four
separate doubles, so the native code wrote its result through the guest's
first argument register value (SIGSEGV).

`src/aggspi_gen.inc` (generator output) now types four groups of functions:
- `MKMapRectForCoordinateRegion`, which has no header and was fixed by a native
  differential
- `MKMapRectBoundingMapPointsWrappingMeridian`, which has no header and was
  generated from both slices' code
- the four public `MKGeometry.h` functions of the same shape that no table typed:
  `MKMapRectIntersection`, `MKMapRectDivide`, `MKMapRectSpans180thMeridian` and
  `MKMapRectRemainder`

The other public functions were already in `sigdb_gen.inc`.

`tests/guest/mkgeometry.sh` compares all six functions and two typed controls
with native arm64 in JIT, `--interp`, helpers-only and AOT. With the previous
table it fails.

Limits: `MKMapRectUnionWrappingMeridian`, `MKMapRectContainsRectWrappingMeridian`,
`MKMapRectIntersectsMapRectWrappingMeridian` and `MKCoordinatesForRegion` take or
return the same aggregates, but their argument order cannot be determined from
the code, so they stay untyped. Other C functions that take or return a by-value
aggregate over 16 bytes and have no signature fail in the same way.

## SIMD coverage: combined validation and measurements

The seven instruction groups below remove interpreter calls for ordinary
operands while retaining the original descriptor helper on every decline.
AOT generation of the same large FP/SIMD-heavy arm64 program at base 678b97a
and the combined change reports 2,332,343 blocks and 12,561,074 instructions:
98.8% -> 99.5% translated natively. Generated code grows from 625,517 to
639,290 KiB (2.2%). Only cache generation was run, and both temporary caches
were removed; these figures do not establish application performance.

The final `make check` returns zero: 83 manifest passes, one expected failure
and three expected skips, with no unexpected failures or fork type-at crash.
This includes the full five-mode oracle, sanitizer oracle, unit, AOT, guest,
host and packaging gates. The combined vector test passes 714,822 complete
state cases with full FPSR and all 16 FPCR RMode/FZ/DN settings. The encoder
check passes 40,555 encodings. The 621-line native instruction test agrees
with JIT, interpreter, helpers-only and AOT. The expanded 112-form benchmark
also agrees in every engine. Its separate statistics runs at 50,000 iterations
count 88,000,000 -> 0 helper calls in both JIT and AOT; translated workload
code grows from 291 to 726 KiB.

All four mutation controls pass and all thirteen independent mutations are
caught. The new mutations produce 1,024 mismatches for ZIP order, 756 for
ADDV width, 3,000 for FADDP pair order, 404 for FDIV result admission and
4,610 for negative register shifts. The eight existing FP32/FP16 mutations
also pass their detection checks. FDIV's mutation includes an exact tiny
result whose required fallback is checked by routing even when result bits
agree. No interpreter behavior was changed. The already-documented reserved
permute/across-lane leniencies remain confined to the existing helper path.

Replay of the identical 200,000-record simd/block/fma corpora captured on
678b97a has zero mismatches and unchanged IEEE-flag difference counts:
interpreter 1/0/0, JIT 9/4,975/0. Separate fresh-corpus oracle runs also pass;
the fixed-corpus comparison isolates flag differences from random sampling.

The following are Rosetta development-host ratios, candidate/base, from
seven interleaved uninstrumented runs per build and engine, four million
instructions per form per run. Lower ratios mean less elapsed time in this
workload. Sixteen identical operations execute per loop; the accumulator
resets every sixteen operations, and loop/reset/entry costs are included.
Inputs are fixed ordinary values. Every measured run matches the native
arm64 checksum. Timing starts after all test jobs finish; statistics run
separately. These ratios do not decide Intel performance acceptance.

FCMGT #0 .4S in AOT is retained for Intel measurement: its median ratio is
1.063. Relative to the baseline median, its baseline observations span
0.944–1.017 and candidate observations 1.006–1.069; the ranges overlap.
Its JIT median ratio is 0.972. No form was discarded on Rosetta evidence.
Intel timing and application acceptance remain unmeasured for these changes.
Other precision variants, double fused arithmetic, reciprocal estimates,
AES, BRK and SVE keep their existing paths, as scoped below.

| Instruction / arrangement (scalar suffix = indexed lane) | JIT ratio | AOT ratio |
| --- | ---: | ---: |
| `zip1_8b` | 0.010 | 0.008 |
| `zip1_16b` | 0.006 | 0.005 |
| `zip1_4h` | 0.012 | 0.010 |
| `zip1_8h` | 0.009 | 0.008 |
| `zip1_2s` | 0.016 | 0.014 |
| `zip1_4s` | 0.013 | 0.011 |
| `zip1_2d` | 0.014 | 0.013 |
| `zip2_8b` | 0.046 | 0.045 |
| `zip2_16b` | 0.009 | 0.008 |
| `zip2_4h` | 0.055 | 0.056 |
| `zip2_8h` | 0.011 | 0.010 |
| `zip2_2s` | 0.069 | 0.067 |
| `zip2_4s` | 0.016 | 0.014 |
| `zip2_2d` | 0.017 | 0.016 |
| `uzp1_8b` | 0.031 | 0.029 |
| `uzp1_16b` | 0.020 | 0.020 |
| `uzp1_4h` | 0.043 | 0.040 |
| `uzp1_8h` | 0.031 | 0.028 |
| `uzp1_2s` | 0.050 | 0.048 |
| `uzp1_4s` | 0.040 | 0.040 |
| `uzp1_2d` | 0.048 | 0.045 |
| `uzp2_8b` | 0.031 | 0.030 |
| `uzp2_16b` | 0.021 | 0.017 |
| `uzp2_4h` | 0.042 | 0.041 |
| `uzp2_8h` | 0.029 | 0.028 |
| `uzp2_2s` | 0.050 | 0.050 |
| `uzp2_4s` | 0.042 | 0.037 |
| `uzp2_2d` | 0.048 | 0.047 |
| `trn1_8b` | 0.033 | 0.030 |
| `trn1_16b` | 0.024 | 0.024 |
| `trn1_4h` | 0.039 | 0.036 |
| `trn1_8h` | 0.035 | 0.033 |
| `trn1_2s` | 0.053 | 0.050 |
| `trn1_4s` | 0.050 | 0.049 |
| `trn1_2d` | 0.048 | 0.045 |
| `trn2_8b` | 0.032 | 0.031 |
| `trn2_16b` | 0.024 | 0.023 |
| `trn2_4h` | 0.041 | 0.039 |
| `trn2_8h` | 0.035 | 0.032 |
| `trn2_2s` | 0.052 | 0.050 |
| `trn2_4s` | 0.050 | 0.045 |
| `trn2_2d` | 0.049 | 0.046 |
| `addv_8b` | 0.106 | 0.108 |
| `addv_16b` | 0.089 | 0.088 |
| `addv_4h` | 0.081 | 0.079 |
| `addv_8h` | 0.077 | 0.078 |
| `addv_4s` | 0.051 | 0.050 |
| `uaddlp_4h` | 0.046 | 0.043 |
| `uaddlp_8h` | 0.033 | 0.032 |
| `uaddlp_2s` | 0.053 | 0.051 |
| `uaddlp_4s` | 0.041 | 0.038 |
| `uaddlp_1d` | 0.059 | 0.058 |
| `uaddlp_2d` | 0.049 | 0.047 |
| `saddlp_4h` | 0.049 | 0.047 |
| `saddlp_8h` | 0.031 | 0.030 |
| `saddlp_2s` | 0.055 | 0.053 |
| `saddlp_4s` | 0.039 | 0.041 |
| `saddlp_1d` | 0.059 | 0.057 |
| `saddlp_2d` | 0.049 | 0.045 |
| `uadalp_4h` | 0.047 | 0.045 |
| `uadalp_8h` | 0.032 | 0.031 |
| `uadalp_2s` | 0.055 | 0.053 |
| `uadalp_4s` | 0.038 | 0.037 |
| `uadalp_1d` | 0.065 | 0.062 |
| `uadalp_2d` | 0.052 | 0.050 |
| `sadalp_4h` | 0.051 | 0.050 |
| `sadalp_8h` | 0.035 | 0.043 |
| `sadalp_2s` | 0.059 | 0.056 |
| `sadalp_4s` | 0.044 | 0.042 |
| `sadalp_1d` | 0.065 | 0.064 |
| `sadalp_2d` | 0.054 | 0.052 |
| `faddp_4s` | 0.102 | 0.102 |
| `faddp_2s` | 0.160 | 0.158 |
| `faddp_s` | 0.305 | 0.301 |
| `faddp_2d` | 0.160 | 0.161 |
| `faddp_d` | 0.270 | 0.269 |
| `fmaxv_4s` | 0.158 | 0.153 |
| `fminv_4s` | 0.155 | 0.156 |
| `fmaxnmv_4s` | 0.158 | 0.156 |
| `fminnmv_4s` | 0.156 | 0.158 |
| `fdiv_2s` | 0.165 | 0.163 |
| `fdiv_4s` | 0.109 | 0.107 |
| `fcmeq_zero_2s` | 0.060 | 0.056 |
| `fcmeq_zero_4s` | 0.045 | 0.038 |
| `fcmge_zero_2s` | 0.068 | 0.065 |
| `fcmge_zero_4s` | 0.048 | 0.045 |
| `fcmgt_zero_2s` | 0.994 | 0.978 |
| `fcmgt_zero_4s` | 0.972 | 1.063 |
| `fcmle_zero_2s` | 0.071 | 0.066 |
| `fcmle_zero_4s` | 0.047 | 0.046 |
| `fcmlt_zero_2s` | 0.066 | 0.064 |
| `fcmlt_zero_4s` | 0.047 | 0.048 |
| `ushl_2s` | 0.132 | 0.126 |
| `ushl_4s` | 0.196 | 0.188 |
| `ushl_2d` | 0.110 | 0.107 |
| `sshl_2s` | 0.134 | 0.129 |
| `sshl_4s` | 0.191 | 0.182 |
| `sshl_2d` | 0.131 | 0.129 |
| `fmul_s0` | 0.216 | 0.218 |
| `fmul_s1` | 0.214 | 0.216 |
| `fmul_s2` | 0.213 | 0.214 |
| `fmul_s3` | 0.216 | 0.213 |
| `fmla_s0` | 0.496 | 0.486 |
| `fmla_s1` | 0.489 | 0.486 |
| `fmla_s2` | 0.484 | 0.482 |
| `fmla_s3` | 0.487 | 0.483 |
| `fmls_s0` | 0.484 | 0.486 |
| `fmls_s1` | 0.485 | 0.490 |
| `fmls_s2` | 0.488 | 0.484 |
| `fmls_s3` | 0.487 | 0.493 |
| `fmul_d0` | 0.210 | 0.210 |
| `fmul_d1` | 0.211 | 0.209 |


## Dynamic helper groups in translated code

`--stats` counts executed interpreter calls by fixed decoder group and reports
up to twenty group/kind entries in descending call count, each with a sample
encoding. Each emitted call carries a fourth ABI argument identifying a
never-translated instruction or a runtime decline from an inline path. The
interpreter descriptor and execution semantics are unchanged. Helpers-only
translations count as untranslated; interpreter execution and whole-block
interpreter fallback are outside these JIT-helper counters. AOT uses the same
call contract and its cache remains bound to the generating runtime.

Counters and representative encodings use relaxed lock-free atomics in a fixed
24-by-2 table; the helper path allocates nothing, takes no lock and uses no TLS.
Updates occur only with statistics enabled. Printing takes an approximate
snapshot if other threads are still executing; it does not synchronize guest
execution. Decoder groups intentionally aggregate arrangements and related
operations; static site counts are separate from these dynamic call counts.

A fixed-loop test in JIT and AOT subtracts N=0 startup counts and observes exactly
1000 each of untranslated reciprocal estimates, FABD and integer ADDP,
1000 subnormal FADD declines, and no
calls for 1000 ordinary FADDs. The initial 35-form SIMD workload matches native in JIT,
interpreter, helpers-only and AOT. Before further translations it makes
27,200,000 helper calls at 50000 iterations: permutes 4,800,000; FP pairwise
4,000,000; pair-long, FP reductions, zero compares, register shifts and scalar
indexed operations each 3,200,000; vector division 1,600,000; ADDV 800,000.
No input declines occur in that ordinary-operand workload.

Validation includes the full default oracle and sanitizer oracle, make test,
all eight existing FMA mutations, and the manifest's execution checks. The
chain test now selects the summary by its `aot_blocks=` prefix rather than
taking the last statistics line; its sites/race/JIT/AOT checks pass. Replay of
the saved 200000-record simd/block/fma corpora has zero mismatches and unchanged
IEEE-flag difference counts: interpreter 1/0/0 and JIT 9/4975/0.

The base AOT measurement of a large FP/SIMD-heavy arm64 program is 2,332,343
blocks and 12,561,074 instructions, 98.8% translated natively. Only cache
generation was run; this is coverage evidence, not application acceptance.


## Inline integer reductions and pairwise long sums

ADDV now translates the five allocated byte, halfword and word
arrangements, summing modulo the source lane width and clearing every
other destination bit. SADDLP/UADDLP and SADALP/UADALP translate all
24 signed/unsigned widening and accumulating arrangements. Byte shuffles
compact the even and odd source elements, SSE4.1 sign- or zero-extension
widens them before addition, and accumulating forms add the old destination
at the wider lane width. Both sources and the old destination are read
before commit, preserving aliases; 64-bit vector results clear the upper
half. These integer-only expansions leave NZCV, FPCR and FPSR unchanged.

The native instruction guest covers every new arrangement and matches
JIT, interpreter, helpers-only and AOT (580 output lines including the
preceding permutes). The complete-state unit test passes 565,318 cases,
including random states, aliases and live NZCV. A private-source mutation changes ADDV to byte-width
addition and must produce result mismatches after an unchanged control
passes (756 state mismatches); the ZIP-order mutation remains detected
(1,024 mismatches). The encoder check passes 40,171 encodings, including
all six signed/unsigned widening operations.

Reserved arrangements remain undefined through the helper. Saturating
pairwise forms and half floating-point reductions remain outside the integer
translations. Intel timing and application acceptance remain separate checks.

## Inline SIMD lane permutes

ZIP1/ZIP2, UZP1/UZP2 and TRN1/TRN2 translate every allocated byte,
halfword, word and doubleword arrangement. ZIP uses unpack operations;
UZP/TRN use constant byte-selection masks. Both operands are loaded before
the destination is committed, including every register-alias case. A
64-bit vector result clears the upper half. The expansion uses only
integer SSE instructions and immediate masks, with no EFLAGS writes,
absolute addresses, runtime allocation or new CPU requirement.

The complete-state unit test passes 557,894 cases, including all 42 forms
with random byte patterns, aliases, live NZCV and full FPSR. The native instruction guest adds all 42
forms and agrees in JIT, interpreter, helpers-only and AOT (551 lines).
The mutation check reverses ZIP1/ZIP2 half selection in a private source
copy; the unchanged control must pass before the mutated test is accepted
as detected (1,024 state mismatches). The encoder check passes 39,787
encodings, including all unpack-high forms.

Reserved size/Q combinations do not gain a translation. The interpreter
already accepts some reserved permute arrangements, listed as a known
leniency in `tests/oracle/known.h`; its behavior is unchanged here.
Performance on Intel and application acceptance remain separate checks.

## Inline floating-point comparisons with zero

FCMEQ/FCMGE/FCMGT/FCMLE/FCMLT #0 on .2S/.4S use integer admission and
CMPPS with the correct operand order. Both signed zeros compare equal;
NaNs, infinities and denormals retain the original helper, including its
IOC/IDC and FZ/DN behavior. The old FCMGT-specific branch in packed
conversions is replaced by this shared comparison path. Accepted code
leaves EFLAGS unchanged, and the helper path materializes and restores live
NZCV through the existing convention. Narrow destinations clear the upper
half; source/destination aliases are read before the result is stored.
Half and double comparisons with zero remain helpers.

Validation: 646,726 complete-state cases pass, covering full FPSR,
all 16 RMode/FZ/DN settings, aliases, signed zeros, special inputs and
live NZCV. Directed zero/subnormal cases assert inline/helper routing.
The 530-line native instruction test passes in JIT, interpreter,
helpers-only and AOT, now under every one of those 16 FPCR settings for
all of its floating-point forms. `make test` passes, including the full
all-mode oracle with zero mismatches and 39,787 encoder checks. Intel
performance and application acceptance remain separate checks.

## Inline single-precision vector division

FDIV .2S/.4S shares the vector arithmetic input/result admission and saved
MXCSR rollback. Every active input must be zero or normal. Results near
underflow, overflow or an invalid division go to the original helper with
the pre-attempt flags. An exact zero numerator divided by a nonzero ordinary
divisor may stay inline. The .2S expansion duplicates its active pair before
DIVPS so inactive 0/0 lanes cannot raise IOC; the destination still clears
its upper half. Guest rounding/FZ and live NZCV are preserved, with no VEX,
absolute addresses, allocation or TLS. Double and half vector division
remain helpers.

Validation: 605,766 complete-state cases pass with full FPSR and all 16
RMode/FZ/DN settings. Directed ordinary and exact-tiny divisions assert
respectively zero and one helper call. All 520 native instruction-test
lines agree in JIT, interpreter, helpers-only and AOT; 39,787 encoder
checks pass. Suppressing FDIV result admission produces 464 mismatches,
including result differences and required-helper-route failures, while
the unmodified mutation control passes. `make test` passes, including the
full all-mode oracle with zero mismatches. Intel speed and application
acceptance remain unmeasured.

## Inline floating-point pairwise sums and extrema reductions

FADDP .2S/.4S/.2D and scalar S/D now select adjacent pairs with integer
shuffles, admit every active operand before floating arithmetic, and issue
one ADDPS/ADDPD under the guest MXCSR. Nonordinary inputs and results with
exponent zero, one or all ones retain the original helper. This conservative
result rule includes exact zeros; it restores the pre-attempt MXCSR before
fallback, without committing a destination or changing live NZCV.

FMAXV/FMINV/FMAXNMV/FMINNMV .4S use the architectural pairwise tree.
Admitted zero/normal inputs share the same selection; bitwise zero handling
retains +0 for maximum and -0 for minimum of opposite-signed zeros. NaNs,
infinities and denormals stay with the original helper, retaining its NaN
selection, DN/FZ and IEEE flag behavior. Scalar outputs clear all unused
lanes, aliases load operands before writing, and no absolute addresses,
VEX instructions, allocation or TLS are introduced. Half forms stay helpers.

Validation at this change: 589,382 complete-state vector cases pass,
including all 16 RMode/FZ/DN controls, aliases, specials, full FPSR and live
NZCV; directed ordinary cases also assert that no helper is invoked. All
518 lines of the extended instruction guest match native arm64 in JIT,
interpreter, helpers-only and AOT. The encoder checks 39,723 encodings.
A passing mutation control and a deliberately wrong FADDP pair shuffle
produce respectively zero and 3,010 state mismatches. `make test` passes,
including the full all-mode oracle with zero mismatches. Performance on Intel
and application acceptance remain separate measurements.

## Scalar indexed floating-point multiplication in translated code

Scalar FMUL S/D and FMLA/FMLS S by element previously always called the
interpreter. FMUL now admits zero/normal operands by integer masks, performs
MULSS/MULSD under the guest MXCSR, and commits only a finite result outside
the zero/subnormal/minimum-normal exponent region. Other results restore
the pre-attempt MXCSR before calling the original descriptor helper. Exact
zero results currently take that conservative decline as well.

Single fused forms share the vector FP32 exact-double product, TwoSum and
round-to-odd expansion, with admission and result checks limited to the
one active lane. Indexed source loading follows H:L for S and H for D;
Vm uses all five register bits, and the reserved D/L=1 encoding retains its
helper. Upper 96/64 result bits are cleared, aliases read original values,
and unused NaN lanes do not affect scalar admission. Double fused, half
precision and FMULX indexed forms remain helpers. No new CPU feature,
EFLAGS write, absolute address, TLS or allocation is used.

The vector test adds 43,008 complete-state cases spanning all indices,
high Vm, aliases, all 16 RMode/FZ/DN settings, full FPSR, random/special
values and directed fused midpoint/underflow/overflow cases. Ordinary
scalar operations with signaling NaNs in inactive lanes explicitly assert
zero helper calls. The combined 607,814-case test passes with zero
mismatches, and native instruction comparison agrees for JIT, interpreter,
helpers-only and AOT (529 output lines). `make test` passes, including the
all-mode 200,000-record oracle and 39,787 encoder cases. The shared FP32
round-to-odd, negation and vector-index mutations are caught with a passing
unmodified control. Intel performance acceptance remains separate from
this correctness scope.


## Per-lane register shifts in translated code

USHL/SSHL .2S/.4S/.2D previously called the interpreter for each operation.
They now split the vector into SSE lanes, extract only each shift operand's
signed low byte, and combine left/right candidates without writing EFLAGS.
Counts at or beyond the lane width produce zero for logical shifts and
sign fill for signed right shifts, including -128. All lanes are staged
before storing Vd, so source/count/destination aliases retain original
operands; .2S clears the upper half. Byte and halfword register shifts,
rounding and saturating forms retain helpers. No VEX, allocation, TLS or
absolute addresses are introduced.

The vector unit test checks all 256 signed-byte counts in every supported
arrangement, random ignored count bits, aliases and live NZCV (12,288 new
full-state cases). The combined 564,806-case test has zero mismatches.
Native comparison agrees across JIT, interpreter, helpers-only and AOT
(515 instruction-test output lines), and the encoder check passes 39,787
encodings. Removing negative-count negation produces 4,618 mismatches;
the unmodified mutation control passes. `make test` passes, including the
all-mode 200,000-record oracle, unit, AOT and host gates. Performance acceptance on Intel
remains separate from correctness and Rosetta observations.


## Half-precision FZ16 and alternative-format conversions

The shared FP environment omitted FZ16, and FP-to-FP conversion treated every
half value as IEEE binary16 regardless of AHP. Half arithmetic now flushes
subnormal inputs to signed zero under FZ16 without raising IDC. Tiny results
flush before rounding with UFC and no added IXC. FZ independently governs
single/double inputs and results; DN retains its NaN behavior. Comparisons,
estimates, integer/fixed conversions and widening FMLAL/FMLSL use the same
input rule. Arithmetic ignores AHP, including widening multiplication.

FP-to-FP FCVT and vector FCVTN/FCVTL ignore FZ16 in both directions, as
specified by FPUnpackCV/FPRoundCV. AHP makes half exponent 31 finite (maximum
131008). Converting NaNs to alternative half returns signed zero with IOC;
infinity and rounded overflow saturate to signed maximum with IOC, suppressing
new IXC/OFC. Finite inexact results below overflow retain normal rounding/IXC.
BFloat16 keeps its existing format and FZ behavior.

Measured native examples (all other controls clear): half `0001 + 0000`
becomes `0000`, FPSR=0 with FZ16; half `0400 * 3800` becomes `0000`, FPSR=UFC.
The same operations with only FZ retain `0001` and `0200` with no flags.
FCVT S,H of `0001` produces `33800000`, and FCVT H,S of `33800000` produces
`0001`, with no flags whether FZ16 is clear or set. These follow Arm's
[FPUnpack and conversion rules](https://www.scs.stanford.edu/~zyedidia/arm64/shared_pseudocode.html).

`guest/halfops` now exercises all 64 RMode/FZ/DN/FZ16/AHP settings, including
314 existing arithmetic/compare/estimate arrangements and ten conversion or
widening cases over 24 directed patterns. `guest/fma16` runs all 42 FMLA/FMLS
forms over the same controls. Clear and sticky FPSR, signed zeros, denormals,
normal boundaries, infinities, signalling/quiet NaNs and AHP range boundaries
are compared with native ARM in interpreter, JIT, helpers-only and loaded AOT.
The expanded halfops test fails in all four engines without the FP changes
and passes with them. Random oracle modes also generate FZ16 and AHP.

JIT/AOT control guards and emitters are unchanged: cases outside their existing
RMode/FZ/DN contract still decline to the corrected helper. `jit.o` is byte
identical to the baseline build. FEAT_AFP (AH/FIZ/NEP), exception trapping,
SVE/SME, SM3/SM4 and application acceptance are outside this change.

Validation: `make -j8 check` passes, including `make test`, native and
ASan/UBSan oracles, and 102 guest/host passes with one expected failure and
three expected skips. All tested oracle IEEE-flag differences are zero.
A separate full-output comparison under AOT loads 346 cached blocks with
zero JIT blocks and matches native ARM.

Ordinary half helper timing under Rosetta (minimum of three interleaved runs,
200,000 iterations with 16 independent operations, native result equality):
FMUL H 25.25 to 24.09 ns/op; FCVT S,H 8.88 to 8.75 ns/op. These include loop
overhead and concurrent host load and are not Intel performance acceptance.

## FP16 fused multiply-add rounding

The ordinary-input `fp_vec16_muladd` path admits only binary64-exact
products and sums, then needs one rounding to binary16. Its final per-lane
call to the general soft-float converter is replaced by a finite-input
integer converter. Normal results use a fixed mantissa shift; subnormals
use an exponent-dependent shift. All four rounding modes, signed zeros,
overflow selection, and cumulative IXC/UFC/OFC match `round_pack_mode`,
which remains unchanged. Tininess is tested before rounding, including an
inexact tiny value that rounds up to the minimum normal. Values just above
max-finite do not raise OFC unless the rounded exponent overflows.
Flags are accumulated and raised once per vector. No new allocation, TLS,
CPU requirement or floating environment access is introduced by rounding.

Validation: 2,577,664 differential rounding cases cover every finite half
interval's endpoints and rounding midpoint (and adjacent doubles), both
signs and all modes, plus random finite doubles. This exhausts boundary
classes, not every possible interior double. The 42-form native guest test
compares complete vector results and full FPSR under 16 RMode/FZ/DN settings
with JIT, interpreter, helpers-only and AOT. Replay of the same 200,000-record
fma/simd/block corpora as 46054f7 has zero mismatches and unchanged IEEE-flag
differences: interpreter 0/0/0, JIT 0/14/4,963.

Seven interleaved uninstrumented runs on Rosetta, sixteen million operations
per form per run, give these median ns/FMLA .8H:

| Form | JIT base -> C rounding | AOT base -> C rounding |
| --- | --- | --- |
| Three-same | 121.303 -> 55.694 | 120.316 -> 56.193 |
| By element | 125.644 -> 63.007 | 125.188 -> 63.106 |

The normal-input loop resets its half accumulator every sixteen operations;
this overhead is included in both variants. Separate statistics runs of
four million operations per half form report 8,000,000 helper calls in both
variants and both engines. The C change does not yet inline half operations.
The full `make check` gate passes: 78 manifest passes, one expected failure
and three expected skips, with no unexpected failure or fork type-at crash.
On Intel hardware (i5-3210M, 26B131, a bundled macOS27Tool with JIT, seven
interleaved runs), the median ns/FMLA .8H falls from 329 to 178 (three-same)
and from 355 to 205 (by element); FP32 FMLA stays at 19.5 as a control.
Application acceptance is not measured. FZ16/AHP still decline the fast path;
the shared interpreter models them as described in the half-control section.

## Nils of standard Swift types: pointer words, single inhabitants, tag bytes, Data

Among the Optional fields that 26B131 applications store (598 guest
binaries and 187 arm64e-only cache images), the walk refused the nils of
common standard types. Since 596461f a refusal
passes the value through unpatched (logged), so these were unconverted, and
`Data?` the one whose nil differs at the first level: a native-made nil
reads as a present `Data` in guest code, and the reverse.

Rules now (`Recipe.c` `selected`, `collect_inner`):

- Pointer-word inhabitants on every walk, published values included (before,
  existentials and class references only for guest calls of native
  witnesses): Set and Dictionary storage (nominal descriptors `$sShMn`,
  `$sSDMn`), opaque and class-bound existentials (kind and flags, as
  before), `AnyHashable` (through its box existential), Swift class
  references (value witness table `$sBoWV` or `$sBOWV`), thick metatypes
  (kinds 0x304/0x306, table `$sBomWV`), `URL` and `DateComponents` (through
  their fields). XI0 is 0 on both, XI k is k on arm64 and 2k on x86_64, so
  the first nil needs nothing and the second (`AnyObject??`,
  `DateComponents?`) gets the existing two-consumed patch. Only the planned
  word is certified: a present existential's contents and an object's
  fields are not walked, as on the witness path. On the plain walk a live
  existential needs every witness table and its conformance descriptor in
  no guest image (a guest conformance's table is arm64 code), wherever it
  sits (before, only an Optional's leaf rule checked one), and a live Swift
  object word must be a heap pointer (`tests/guest/svconformance.sh` still
  refuses its guest conformances).
- One extra inhabitant, the zero word, identical on both: UnsafeRawPointer,
  UnsafeMutableRawPointer, OpaquePointer, ObjectIdentifier and Selector, by
  nominal descriptor. Only the first Optional uses it; the next one is a tag
  byte (the existing trailing-tag rule).
- Tag-byte inhabitants (`tag_byte_xi`): an Optional whose payload's
  inhabitants come from a multi-payload enum with one extra tag byte and no
  spare bit (Enum.c `tag_byte_layout`), for example `IndexPath` (its storage
  enum: size 17, xi 0xfc) and `Optional<SecondaryText>`. The nils are the
  byte's values 255, 254, ... on both; nothing is patched.
- Translated spare-bit inhabitants (`translated_xi_enum`): an Optional whose
  payload's inhabitants come from a native enum listed in `mpenum_gen.inc`
  without flag 4, whose row applies (live XI count = the row's x86_64 one, no
  extra tag bits on either side) and gives both masks. This Optional's nil
  is the enum's XI k, k the inhabitants inner Optionals consumed; the walk
  computes XI k for both layouts (Enum.c `spare_bit_xi`, IRGen's
  getFixedExtraInhabitantValue) and recognizes either. Each word in which
  they differ is a patch: the bits found, the receiving witness set's
  (materialized with the Optional's own inject witness) and arm64's
  (`empty_patch.arm_bits`, new: guest code's encoding, which
  `witness_to_guest` now writes instead of consumed - 1). An XI with no
  arm64 encoding (k at or past arm64's count; `Data`'s 12) and an outer
  Optional's nil are refused. Foundation's `Data` (`Data._Representation`:
  spare byte 15, ff on x86_64, f0 on arm64): XI 0, 1, 2 are word 1
  ff../bf../7f.. against f0../b0../70... SwiftUI's
  `ContainerBackgroundValue.Content` is translated the same way (both its
  words: ff00..07 against f000..07).
- Guest calls of `Data`'s own single-payload tag witnesses
  (getEnumTagSinglePayload, storeEnumTagSinglePayload with one empty case)
  are intercepted like an Optional's (`payload_witnesses_locked`): guest
  generic code asks a `T` = `Data` whether its `T?` is nil through them.
  `graph()` counts an Optional with a translated nil as affected.

`tests/host/swiftlayout.sh` section N measures on both architectures the
layout and XIs 0-2 of each type and its Optional, and walks `T?` nil and
some, `T??` outer and inner nil for 20 types (80 walks); N2 walks native and
arm64 nils of `Data?`, `Data??`, a struct holding `Data?` and its Optional
(patches equal to the measured words of both), and refuses the nil of 13
nested Optionals of `Data` (XI 12). `tests/host/swiftvalue.sh` now
expects `AnyObject??` (beside an affected enum) walked, with its second nil
a patch. On main c6657a0's libm27 69 of the 80
N walks were refused (`AnyObject?`, `Box?` and `URL?` nil and some and the
outer nils of the raw-pointer types' `T??` were walked); 67 of them walk
now, `DateComponents??` outer and inner nil stay refused (three consumed
inhabitants, past the bound). All 7 N2 walks were refused; 6 walk now. `tests/guest/optwitness.sh` runs `Data??` nil, some(nil) and a
value through native Optional witnesses and `Data`'s own: on c6657a0 a
Data-only build of it gave 2 lines that differ from native arm64 (a guest
nil read as present by native code); now all 179 lines of the test equal
native arm64 under JIT, `--interp` and AOT.

`src/mpenum_gen.inc` now has row format 2 (`M27_MPENUM_ROWS 2`): the
earlier counts and flags plus arm64's XI count, both architectures' extra
tag bits, and for rows without flag 4 both common spare-bit masks.
`Tables.h` `mpenum_row` carries them.

Remaining limitations:
- Data?: only the nils are translated; a `Data??` deeper than 12 Optionals
  has no arm64 encoding and is refused. Other native single-payload types
  whose XI0 differs have no witness interception of their own tag witnesses
  (only Data's); their Optionals are translated when walked.
- Rows with flag 4 carry no masks: their XIs are identical, but an
  Optional of such an enum is still not planned (refused, passed through).
- Measured on the development host (26B123 runtimes), not on the target.

## Multi-payload enum rules from generated tables, and guest spare-bit enums

The Swift value walk (`src/swiftvalue/Recipe.c` `collect`, `Enum.c`
`discover_fixed_enum_case`) refused compiler-laid-out multi-payload enums
with several empty cases behind an extra tag byte (rule C allowed one), with
spare-bit tags outside bits 60-63 of a word or with any empty case (rule B),
and every guest-defined spare-bit enum (rule B needs native witnesses). A
refusal at publication ends the process; on a guest call of a native
generic witness it leaves the value unconverted, so an outer nil beside the
enum reaches the native witness in the arm64 encoding (`swift_retain(0x1)`).
Rule B also admitted an enum whose payload layout differs by architecture as
long as its x86_64 tags lay in bits 60-63, and every rule admitted a frozen
native type declared differently on arm64 inside a guest-laid-out value.

Two generated tables for macOS 27.2.1 (26B131; stamp in
`include/m27/gen_stamp.h`, format 1) are looked up by the defining image's
LC_UUID and the type descriptor's offset from its mach header
(`src/swiftvalue/Tables.c`, a per-descriptor cache). A row matches only the
image build it was generated from: on another build every lookup misses and
the rules fall back to what they do without a row. They are regenerated per
OS build.

- `src/mpenum_gen.inc`: 2525 native spare-bit multi-payload enums with
  payload and empty case counts, the x86_64 XI count of the spare-bit
  layout, and flags (1 payload-case encodings identical on arm64 and x86_64,
  2 empty-case ones too, 4 XIs identical): 1442 rows 1|2|4, 987 rows 1|2,
  91 rows 0 and 5 rows 4.
- `src/archdiff_gen.inc`: 43 native structs and enums whose representation
  differs from the arm64 build's type of the same image and name: fields or
  case indices differ (arm64-only `Float16` cases and fields, `Swift.Float16`
  and `Swift.Float80` themselves), arm64 adds trailing cases, or the
  multi-payload layouts differ (`ComputationalGraph.Output.Errors`: a tag
  byte on x86_64, spare bits on arm64).

`mpenum_gen.inc` has since moved to row format 2 (see the section on nils
of standard Swift types).

Rules now:

- Declared differently (`Recipe.c` `holds_archdiff`, checked first for every
  type the walk meets and in `selected()`): a listed type counts only where
  guest code can lay its bytes out, that is when its module froze it
  (`frozenstruct_gen.inc`, by qualified name). No listed type is defined in
  a guest image (the rows are x86_64 images'), and by a reachability check
  of 26B131 no guest image or application references any
  of them except `Swift.Float16` and `Swift.Float80`, the two frozen ones.
  A resilient listed type is held by guest code only through its native
  witnesses, its bytes are x86_64 throughout, and it is walked by its native
  layout as before. A value whose type is a frozen listed type, or holds
  one inline where guest code lays it out (struct fields, tuple elements,
  Optional payloads, an enum's inline payload cases, at most 16 levels and
  64 fields a level), is refused under every rule, rule D included. The
  search and the walk stop at a native struct or enum its module did not
  freeze (`native_opaque`): inside one everything is native-laid-out. So a
  guest container refuses where it would descend into such a field, and
  also for an inactive Optional payload or enum case it does not walk.
- C, any number of empty cases (layout only, guest types too): size =
  largest payload + 1 and xi = 256 - (payload cases + empty-case tags), where
  the empty cases take one tag when the payload area has 32 bits or more and
  ceil(empty / 2^bits) tags otherwise; at most 256 tags. A tag byte below the
  payload cases is walked as before. A tag byte for empty cases is admitted
  with nothing to walk when its empty case, (tag - payload cases) * 2^bits +
  the index in the payload's first (at most 4) bytes, is below the empty
  case count. Any other tag byte, size or xi is refused.
- B by table (native witnesses only): with a row for the type whose XI count
  is the live one, flags 1 and 2 admit the type wherever its tag bits lie and
  whatever its empty cases (size up to 128 bytes, any alignment; stride at
  least size). A row without flag 1 or 2, or with other case counts, refuses
  it even where the bit-60-63 test passes. A row with another XI count is
  ignored (the type's payloads are not loadable and it has a tag byte).
  The mechanics are B's: tag bits are the union of the native injections of
  each payload case and of empty case 0 (index 0, so only its tag) into
  zeroed storage, each read back with the native `getEnumTag`; the live
  case is the native `getEnumTag`; an empty case has nothing to walk; a
  payload is walked in a copy with the tag bits cleared, and a patch over a
  tag bit refuses. Without a row, B is unchanged.
- Guest spare-bit enums (`Enum.c` `guest_spare_bit_case`, no witness run):
  for an enum whose descriptor lies in a guest image, the common spare-bit
  mask comes from that image's `__swift5_mpenum` record. From the mask and
  the case counts the arm64 layout follows as IRGen computes it
  (GenEnum.cpp: empty-case tags as for C over the non-spare bits; tag bits
  all spare bits or the highest ones; empty case index in the non-spare bits
  from the lowest; XIs 2^spare bits - tags, at most 0x7fffffff). It is used
  only when the enum has no extra tag byte (size = largest payload) and the
  predicted XI count equals the live value witness table's. The case is
  gathered from the value's tag bits; a tag past the cases (an XI) or an
  empty index past the cases is refused, an empty case has nothing to walk,
  a payload case's payload is walked in a copy with the tag bits cleared.
  A tag that also needs extra tag bits is refused.

`tests/host/swiftlayout.sh` (section E) measures in native arm64 and x86_64
programs: `FiveEmpty` (Int / (Int, Int) / five empty cases: size 17, xi
0xfd, empty cases tag 2 with index 0-4 in the first payload byte), tags in a
`Bool`'s spare bits (`Low2`: byte 8 bit 7; `Low3E2` with two empty cases,
bits 6-7, empty case 1 index 1), and four native types of the host whose
26B131 rows apply (the host is 26B123; 1698 of the 2525 rows' images are the
same binaries here): `NWListener.State` (5 bytes, tags in bits 38-39, three
empty cases), `LocalizedStringResource.BundleDescription` (bits 62-63, one
empty case, XIs differ), AppIntents `ResizeBehavior` and `ZoomBehavior` (9
bytes, tags in an `Optional<Double>`'s tag byte). Every injected case of
each is the same on both architectures. Over the x86_64 values, 22 of the
94 walk verdicts of sections A-E changed: the C enums with two and five
empty cases (11 values, refused before), the AppIntents and
BundleDescription values (8, refused before; `NWListener.State` was already
walked by rule D), and the frozen listed `Swift.Float16` (0 bytes on
x86_64; walked before by rule D, alone, in a tuple and as an `Optional`
nil). The resilient listed `ComputationalGraph.Output.Errors` (with a
`String` payload) and `Feature.DataType` (1 byte) are walked as before by
rules C and D, also in a tuple, and `Float16` inside a native struct the
module did not freeze is walked. 18 fixed-enum cases with explicit rows (the exported
`m27_sv_discover_fixed_enum_case_row`) show: a row without flag 1, or with
flag 4 or 1 only, refuses the 16-byte enum rule B admits without one; flags
1|2 admit spare-bit enums with an empty case and Bool-byte tags that rule B
refuses; a row of another XI count is ignored; the 17-case enum (whose
measured cases differ, so its true row has flags 0) stays refused. 18 table
lookups check rows by UUID and offset, including the flags-0 FontParser
`GlyphMap` row and the first and last rows, and the script checks both
tables are sorted. Still refused: a bad tag, an empty index past the cases,
xi - 1.

`tests/guest/optwitness.sh` now also copies, assigns and drops tuples of
guest enums and a `C??` through the native tuple witnesses: a String-payload
tag-byte enum with two empty cases and an Int-payload one with five (rule
C), and spare-bit enums decoded from the guest record (class-reference
tags in bits 62-63 with an empty case, tags in a `Bool`'s spare bits with
two empty cases, and a 17-case enum whose arm64 tag uses bit 2). Before the
change JIT, `--interp` and AOT all crashed in `swift_retain(0x1)`; with only
the guest-record rule removed they still crash at the spare-bit enums; now
all 162 lines equal native arm64.

`tests/guest/svarchdiff.sh` (new) calls the walker from an arm64e guest:
a guest struct with a `Float16` field and an `NSObject??`, `Float16` itself
and an `Optional` nil of the struct are refused (the previous libm27 walked
the first two), the same struct with an `Int16` field is walked with one
patch. Its inline-compiled `Float16` values equal native arm64.

`Swift.Float16` under macOS27Tool, apart from the walk: libswiftCore's x86_64
`Float16` metadata has size 0 (no stored field), and guest code binds its
uses of the type to that native metadata. Inline arithmetic and the guest's
own struct layouts (size 2, offsets as on arm64) are right; anything that
goes through the native metadata is not. Under JIT and `--interp`, generic
`MemoryLayout<Float16>.size` is 0, a `Float16` printed through its native
description prints `Float16()`, and a generic copy through the native
witnesses copies nothing (`copied(1.5)` returned 2.25, a stale value).
The walk refusal does not cause this and does not fix it; the walk of a
guest struct holding `Float16` would itself be sound (the field holds no
pointer and the struct's offsets are the guest's). Not addressed here (see
"Swift.Float16 through native metadata").

Remaining limitations:
- The tables describe 26B131. On another build a native type finds no row:
  B falls back to the bit-60-63 rule, and a type declared differently by
  architecture there is not refused.
- A listed type counts as guest-laid-out only when frozen; a resilient one
  is trusted to reach guest code only through native witnesses (true of
  every listed type on 26B131 by the reachability check above, not
  checked at run time). They are measured on this host's
  26B123 runtimes for the images that are the same binaries, not on the
  target system or Intel hardware.
- A native C enum (no table: layout only) whose payload layout differs by
  architecture is walked by its x86_64 layout; that is right while guest
  code holds it only through native witnesses (`Output.Errors` on 26B131).
  `archdiff_gen.inc` lists the declaring types; the walk finds containers of
  a frozen one by containment.
- Unpaired native spare-bit enums (no row) keep rule B; their XIs and
  `Optional`s are still refused. Optional nils of listed enums whose XIs
  differ are translated since (section above).
- Guest spare-bit enums: the layout is IRGen's as modelled, checked only
  through the XI count, the size and these test enums; a layout that needs
  spare bits and extra tag bits, and a generic (runtime-laid-out) guest enum
  without a record, stay refused.
- An outer nil inside a guest enum's payload (`b(C, C??)`, either guest
  rule) is patched to the native encoding for a native tuple witness, which
  then hands the enum to the guest enum's own arm64 witnesses: the copy
  crashes (also before this change, for a guest tag-byte enum). Not covered
  by a test.
- The containment search for listed types stops at 16 levels and 64 fields;
  what lies beyond is not searched.

## Per-entry jump-cache base in translated code

Each translated indirect branch previously loaded `cpu.rt_jc`, then its
selected cache slot, then the entry PC and code. The cache mapping is
per-thread and stable for the lifetime of an entry and its chained blocks.
The entry stub now loads its base into host R12, which was already saved
and restored by that stub; the hot branch reads the slot directly through
R12. This removes one dependent memory load per BR/BLR/RET. The slot's
full-PC comparison, miss probe, PC store and publication rules are unchanged.
Helpers preserve R12 by the host ABI. Nested callback/signal entries save
and restore it, and a new dispatcher entry binds and reloads its own cache.
No guest integer/vector register is moved out of `m27_cpu`, no new fault
recovery location is introduced, and AOT code uses the same entry contract.

`state_bench` covers two alternating return sites with compact and
8-KiB-spaced table targets, BR tail dispatch, a single return site, and
short arithmetic blocks around XPACI. The helper loop has ordinary guest
register loads/stores around the call, not a full CPU-state flush. Native
arm64 and JIT/interpreter/helpers-only/AOT results agree. Separate `--stats`
runs count eight startup helper calls in the call/return workloads and
N+8 in the XPACI workload, both before and after. The host dispatcher is
not entered per hot call: its block count stays at the startup-scale count
while the iteration count grows.

Two-second, 1-ms `sample` captures on Rosetta put 1,016/1,463 main-thread
samples before and 1,041/1,483 after in `jit_helper` and its callees for the
short helper loop. Call/return samples stay in generated Rosetta code;
those addresses do not identify individual macOS27Tool x86 state moves. AOT
inspection confirms the repeated cache-base load and the existing
per-instruction register stores. Guest-register copying and C dispatch
have not been removed. Cross-block guest-register caching and reduced
helper state materialization are not implemented: the profiles did not
establish a benefit that justified new signal/fault recovery rules.

Performance is provisional. Repeated Rosetta measurements vary materially
between processes, including the helper loop whose hot path this change
does not alter. The results do not establish either a general speedup or
a regression. The implementation is retained for review on the strength
of the completed correctness checks; further performance validation is
needed. Alternative cache-base and helper-pointer register sequences were
also measured, without a reliable basis for selecting them.


One measurement set after the test workload stopped: median ns/iteration,
seven interleaved runs, 100 million iterations per pattern, without
`--stats`. These are observations, not acceptance thresholds or established
performance effects.

| Pattern | JIT before -> after | AOT before -> after |
| --- | --- | --- |
| BLR, two return sites | 5.799 -> 5.675 | 5.957 -> 5.834 |
| BLR, spaced targets | 5.784 -> 5.803 | 5.971 -> 5.562 |
| BR tail dispatch | 5.163 -> 5.675 | 5.683 -> 5.706 |
| XPACI helper blocks | 9.945 -> 9.603 | 10.114 -> 9.709 |
| BLR, one return site | 5.783 -> 4.941 | 4.814 -> 5.466 |

For example, the seven baseline single-return AOT observations range
from 4.389 to 7.586 ns; the candidate ranges from 5.266 to 5.715 ns.
Uncontrolled host/Rosetta effects prevent interpreting the median
difference alone as a regression.

Validation includes the full all-mode oracle and sanitizer oracle,
`make check`, native equality in all five benchmark patterns, and
`signals.sh`, `uresume.sh`, `threads.sh`, `fullcache.sh`, `chain.sh` and
`jitlock.sh`. The manifest reports 76 passed, one expected failure and
three expected skips, with no unexpected failures or fork type-at crash.
Intel hardware, application frame latency and release-image
acceptance remain outside this measured scope.

## Inline FP32 FMLA/FMLS in translated code

Vector FMLA/FMLS .2S/.4S, three-same and by element, now emit the
`fp_vec32_muladd` fast path in `src/jit.c`. Integer admission precedes FP
arithmetic for every active lane. Exact binary64 products, an RN sum,
TwoSum error recovery and an integer round-to-odd step precede one
`cvtpd2ps` per pair under guest rounding/FZ. FMLS flips the multiplicand
sign exactly. The indexed single form uses H:L for the lane and M:Rm for
V0..V31; half precision's restricted Vm encoding is not reused for S.
A .2S result clears the upper half. Nonordinary operands, unsupported
FPCR controls and tiny/zero results retain the existing helper descriptor
and restore the pre-attempt FP environment. Scalar, half and double fused
forms remain helpers. No VEX/AVX instructions or absolute addresses are
emitted; integer branches preserve live NZCV and deterministic re-emission.

The common RN path saves MXCSR but does not reload it; other rounding
modes use the second word of the entry stub's eight-byte slot for RN and
restore guest RC before conversion. The block, oracle scratch and PC
recovery buffers have a common 128 KiB allowance: a maximum 96-instruction
block of these expansions exceeded the previous 64 KiB oracle scratch.
`--stats` adds `helper_calls` for executed interpreter-helper calls, enabled
only when statistics are requested; `helper` remains a translation count.

Validation: the vector unit test checks 303,682 complete-state cases,
including all 16 FPCR settings, full FPSR, directed near-ties, aliases,
every indexed lane, high Vm and maximum-sized blocks. Independent mutations
of the odd step, product negation and H:L decode produce 11,078, 46,930 and
37,404 mismatches respectively. The encoder check covers 39,307 encodings.
`fma32.sh` (226 output lines) and extended `jitinsns.sh` (489 lines) compare
native arm64 with JIT, interpreter, helpers-only and AOT. The million-record
fma/simd/block corpora replay with zero mismatches and unchanged IEEE-flag
difference counts versus 2207f5e: interpreter 0/0/0, JIT 0/53/24,592.
The nonzero counts are existing differences, not new fused-operation
exceptions. Full runtime gates include the all-mode oracle, sanitizer
oracle, unit, AOT, guest, host and packaging checks.

Median ns/FMLA on Rosetta, seven interleaved runs per variant, sixteen
million instructions per form per run, without `--stats`:

| Form | JIT before -> after | AOT before -> after |
| --- | --- | --- |
| Three-same .4S | 23.385 -> 13.123 | 23.228 -> 13.153 |
| By-element .4S | 25.071 -> 13.128 | 24.999 -> 13.047 |

Both runs use the same normal inputs and produce the native arm64 checksum.
The final runtime gate passes with only the documented skips and expected
failure; no `test_fork` type-at crash was observed. A fresh parallel build
exposed a test dependency race (`jitlocktest` started before `m27` existed);
its Makefile prerequisite now includes the executable.

The normal-input benchmark executes sixteen fused operations per loop.
Separate `--stats` runs of four million operations per form report
8,000,000 -> 0 executed helper calls for both JIT and AOT (the baseline
was instrumented with the same counter only). JIT translated helper sites
fall from 64 to 0; AOT execution has no JIT-site counts. The benchmark's
translated code grows from 6 KiB to 48 KiB, including fallback paths.

Limits: the arithmetic is still a multi-instruction SSE2 expansion, with
substantial code size and a helper for cancellation, tiny values and
special operands. Measurements are on the Apple silicon development host
running macOS27Tool under Rosetta, not on Ivy Bridge. Instruction-cache effects
in larger applications and application/release-image acceptance are not
established by these microbenchmarks or runtime gates.

## Swift values with an Array-supplied nil, spare-bit enum tags or an extra tag byte

The Swift value walk (`src/swiftvalue/Recipe.c` `selected`/`collect`, run
on a published value and on a guest call of a native value witness) refused
three shapes, and a refusal at publication ends the process:

- An `Optional` of a struct whose extra inhabitants come from an `Array`
  field. Swift takes a struct's inhabitants from its first field with the
  largest count, and an `Array` ties with most pointer-sized fields and
  comes first. `selected()` planned an `Array` buffer word only for an enum
  Element (any Element on the witness path).
- A compiler-laid-out multi-payload enum whose tag is in the payloads'
  spare bits, for example `SwiftUI.ContainerBackgroundValue.Content`
  (16 bytes, flags 0x210007; a class-reference word, or two of them).
- A compiler-laid-out multi-payload enum with an extra tag byte, for
  example `String` / `(String, String)` / one empty case (33 bytes, stride
  40, flags 0x2230007, xi 0xfd).

`enum_payloads()` accepts only runtime-laid-out enums (the runtime's
multi-payload tag witness and a payload-size word in the metadata, any
number of empty cases), which the two enum shapes do not have.

Measured in one program built natively for arm64 and for x86_64
(`tests/host/swiftlayout.swift`, arm64 natively and x86_64 under Rosetta
on the development host):

- `Array<E>` is one buffer word, size 8, flags 0x10007, xi 0x7fffffff, for
  E a struct, an enum, a Swift class, `AnyObject`, `NSObject` and `Any`.
  XI0 is 0 on both; XI k is k on arm64 and 2k on x86_64. `Optional<S>.none`
  of a struct whose first field is the `Array` writes only that word.
- Spare-bit tags: for the 16-byte enum above (and its SwiftUI original)
  injecting case 0 into zeroed storage writes nothing and case 1 sets bit 63
  of word 1 on both; live values are `[p, 0]` and `[p, 0x8000000000000000|p]`
  on both. A five-case enum of one class reference uses bits 61-63 on both.
  A 17-case one uses bits 60-63 and 2 on arm64, 59-63 on x86_64. The empty
  encodings always differ: xi 0x3ffe against 0x3ffffe for the 16-byte enum,
  XI0 words f000000000000007 against ff00000000000007.
- Extra tag byte: payload cases leave the payload as it is and write the
  case index into byte 32; the empty case is a zero payload with tag 2; the
  inhabitants are tag bytes ff, fe, ... Identical on both, live values too.
  With two empty cases xi is still 0xfd (they share tag 2 and keep their
  index in the payload area).

Rules as implemented:

- A: the `Array` branch of `selected()` admits any Element on both paths.
  It plans the buffer word's empty encodings only. A live `Array` is not
  walked: its elements are still not certified, and an outer nil inside an
  element is no patch of the enclosing value.
- B (`Enum.c` `spare_bit_case`): an enum whose field descriptor is
  MultiPayloadEnum, with 2 to 64 direct payload cases that all resolve and
  no empty case; size a multiple of 8 up to 128 bytes, equal to its stride,
  alignment 8; every value witness (0-7, 11-13) native, in no guest image
  or thunk. Each payload case injected with the native witness into zeroed
  storage must read back as that case and set no bit outside bits 60-63 of
  a word. The live case is the native `getEnumTag`; that case's payload is
  walked as its type from a copy with every injected tag bit cleared
  (`destructiveProjectEnumData` is never run on the live value). A patch
  inside it that would overwrite a tag bit refuses the value.
- C (`Enum.c` `tag_byte_case`): an enum whose field descriptor is
  MultiPayloadEnum, with 2 to 64 direct payload cases that all resolve and
  at most one empty case; size = largest payload + 1 and xi = 256 - (payload
  cases + empty cases), which in Swift's layout means no spare bit carries
  the tag. The byte at the largest payload's size is the case: a payload
  case's payload is walked as its type at offset 0, the empty case needs
  nothing, any other byte is refused. This is layout only, so it applies to
  a guest enum whose witnesses are arm64 code as well.
- D (`Recipe.c` `collect_inner`): a value of fewer than 8 bytes is walked
  with no patch and no verdict on its case. A patch rewrites a pointer word,
  and such a value holds none. Before this rule every enum of that size
  other than a payload-free one was refused, for example a 1-byte guest
  enum with payload cases (flags 0x2200000) inside a SwiftUI value, and an
  `Optional<Bool>` published as a result. Either refusal ended the process.
  `swiftlayout` measures a single-payload enum (1 byte, xi 0xfc), a Bool
  multi-payload enum (2 bytes), a 6-byte struct of them and an `Optional` of
  the first. Each is identical on both architectures. Those 8 walks and 2
  of `Optional<Bool>` were refused before this rule.
- F (`Recipe.c` `function_value`): a function value other than a block, under
  any number of `Optional`s, is walked with no patch. Measured in native
  arm64 and x86_64 programs: a Swift closure is a code word and a context
  word (16 bytes, flags 0x10007), a thin or C function one code word; xi
  0x7fffffff, XI k is code word k on both, context untouched, and each
  `Optional` consumes the next. Its captures live in a separate heap object.
  A block is an ObjC reference whose XI k is k on arm64 and 2k on x86_64, so
  it is excluded. Before, every `Optional` of a closure was refused, for
  example `Optional<(Bool) -> ()>` in a SwiftUI value, which ended the
  process. `swiftlayout` section F: 8 walks refused before, all pass.
  An `Optional` of a struct or tuple whose extra inhabitants come from such
  a function (the first field with the most, down to the function's code
  word, each step checked against the value witness tables) has the same
  nil on both too: the code word equal to the inhabitants its payload
  already consumed (`function_xi_word`). Covers closure fields of every
  kind measured (`@MainActor`, `inout` parameters, generic and `Optional`
  results, `@Sendable async throws`).
- G (`Common.c` `c_integer_enum`): a Clang-imported enum (`__C`, foreign
  metadata, the witnesses of `Int8`/`Int16`/`Int32`/`Int`) is its integer.
  It has no extra inhabitants and holds no pointer word. This rule was
  limited to guest-defined descriptors, so a native framework's imported
  enum (`ComparisonResult`, `NSLineBreakMode`, a `UIInterfaceOrientation?`
  from native metadata) was refused. `swiftlayout` section G: 5 walks
  refused before.

Refusal policy (`swiftvalue.c` `decline`): see "Swift values macOS27Tool cannot
certify are refused again". From 2026-11-12 until that entry a value the walk
could not certify passed through unpatched by default, with `Swift value
survey:` lines the first time per (type, reason); `M27_SWIFT_VALUE_STRICT=1`
restored the refusal. `swiftlayout` section S checks the survey walk itself
(a value with two refusing fields prints both).

On Intel hardware (26B131), Weather, which aborted at
`Swift.Optional<(Swift.Bool) -> ()>` under the refusing default, now passes
`Optional<SwiftUI.Binding<Swift.Bool>>` and
`Optional<SwiftUI.Binding<Optional<SwiftUI.SwipeActionResultToken>>>` through
with survey lines. Its window is not shown (it stops later in native code
outside macOS27Tool), so whether passed-through values render correctly is not
confirmed.

Both enum rules are used by the walk only. The ownership transfers in
`Aggregate.c` and `graph()`, which picks the types whose native witnesses a
publication intercepts, still follow only runtime-laid-out enums.

`tests/host/swiftlayout.sh` (new in `tests/check.list`) checks the
measurements on each architecture, that every other measured line is equal
on both, and 46 walk verdicts over the x86_64 values. Before the change 36
of them were refused: every `Optional` of an `Array`-first struct except
an enum Element, every enum value of shape B and C, nil patches inside
their payloads included. Still refused, as expected: the 17-case enum, an
`Optional` nil of the B enum and of its SwiftUI original, a spare-bit enum
with an empty case, the extra-tag enum with two empty cases, copies of its
metadata with size + 1 or xi - 1, and a tag byte past the cases.
`tests/guest/optwitness.sh` now also copies, assigns and drops tuples of the
C-shaped guest enum and a `C??` through the native tuple witnesses (arm64e
guest under JIT, `--interp` and AOT against native arm64). The walk must get
through the enum to give the `C??` outer nil its native encoding. Before the
change all three modes crashed in `swift_retain(0x1)`; now all 111 lines are
equal.

Remaining limitations:
- Measured on the development host's native Swift runtimes (arm64, and
  x86_64 under Rosetta), not on the target system or Intel hardware.
- An `Optional` of a B or C enum is refused. For B its nil encodings
  differ. For C they are tag bytes that are the same on both, but not part
  of this rule.
- B: a guest-defined spare-bit enum (arm64 witnesses), an empty case, a tag
  that needs a bit outside 60-63 and an enum over 128 bytes are refused.
  The tag-bit patch refusal is not exercised: the payload words that held a
  nil in the measured enums had no spare bits, so no tag landed in them.
  (Changed since: table rows, guest records; see "Multi-payload enum rules
  from generated tables" above.)
- C: only one empty case was measured, and more are refused. (Changed
  since: any number; same section.)

## Table lookups, EXT, integer multiplies and round-to-integral in translated code

Translated code ran TBL/TBX, EXT, the integer vector multiplies (MUL, MLA,
MLS, vector and by element) apart from `MUL .8H/.4H`, every FRINT* (vector
and scalar), the 64-bit lane compares (CMGT, CMGE, CMHI, CMHS, CMTST and the
compares with zero on `.2D`), CMHI/CMHS on 32-bit lanes, SMIN/SMAX/UMIN/UMAX
other than signed halfwords and unsigned bytes, and ABS through the
interpreter helper. None of them has an SSE2 form; all have one in SSSE3,
SSE4.1 or SSE4.2, which macOS27Tool now requires of the CPU (x86-64-v2, checked at
startup by `src/main.c`; no VEX encodings are used).

`src/jit.c` now emits them inline (encoders `x_sse38_rr`, `x_sse3a_rri` in
`src/x86_emit.c`):
- TBL/TBX with one to four table registers, `.8B`/`.16B`: one PSHUFB per
  table register on the indices minus 16k, a saturating add of 0x70 setting
  bit 7 (zero result) for indices outside that register; the results are
  ORed. TBX keeps Vd's byte where the index is at least 16 x len.
- EXT: PALIGNR on Vm:Vn; the 64-bit form rotates the two low halves joined.
  EXT with Q = 0 and imm4 >= 8 is reserved: the interpreter returned
  uninitialized bytes of its staging buffer there and now reports UNDEF as
  hardware does (the oracle's leniency entry for it is removed).
- MUL/MLA/MLS on bytes (two PMULLW on the even and odd bytes), halfwords
  (PMULLW) and words (PMULLD); MUL/MLA/MLS by element on halfwords and words.
- CMEQ/CMTST/CMGT/CMGE (PCMPEQQ/PCMPGTQ) and CMHI/CMHS (the same after
  flipping the sign bits) on `.2D`, CMHI/CMHS on `.4S`/`.2S`, the compares
  with zero on `.2D`; SMIN/SMAX/UMIN/UMAX in every lane size (PMINSB, PMINSD,
  PMINUW, PMINUD and the maxima); ABS (PABSB/W/D; `.2D` as (x ^ s) - s).
- FRINTN/M/P/Z/X/I and FRINTA, vector `.2S`/`.4S`/`.2D` and scalar S/D: the
  fast path of `fp_rint`. Operands with any lane that is subnormal, infinite
  or NaN go to the helper before any FP instruction runs, with nothing
  raised (FZ/IDC, FPProcessNaN and DN stay the interpreter's). For zero and
  normal lanes ROUNDPS/ROUNDPD is FPRoundInt exactly: the fixed modes for
  N/M/P/Z, MXCSR.RC (the guest's FPCR.RMode) for X and I, PE (IXC) only for
  FRINTX. FRINTA (ties away) is trunc(x) plus copysign(1, x) when
  |x - trunc(x)| >= 1/2, else plus x's signed zero; each step is exact for a
  normal x, so it raises nothing. No MXCSR save/restore is needed: a
  declined operand reaches no FP instruction.

Measured on the Apple silicon development host, where macOS27Tool's x86_64 code
runs under Rosetta (not on Intel hardware), so these are ratios, not Intel
timings. `tests/guest/vbench2.c` (2000 repetitions, best of five, host
under load from other jobs):

| Kernel | Before, JIT | After, JIT | Before, AOT | After, AOT |
|---|---:|---:|---:|---:|
| TBL/TBX/EXT (`shuffle`) | 0.095 s | 0.006 s | 0.099 s | 0.005 s |
| MUL/MLA/MLS (`imul`) | 0.394 s | 0.020 s | 0.411 s | 0.020 s |
| FRINT* and `.2D` FP (`round`) | 2.010 s | 0.782 s | 2.074 s | 0.778 s |
| compares, min/max, ABS (`cmpmm`) | 0.700 s | 0.020 s | 0.730 s | 0.018 s |
| total | 3.22 s | 0.83 s | 3.31 s | 0.82 s |

Its static helper instructions went from 178 to 46 of 985 and its dynamic
helper calls (400 repetitions) from 20.1 M to 2.87 M, all of the remainder
double-precision vector FADD/FSUB. `tests/guest/fpscalar -b NAME 300000`
(ns per instruction under the JIT, best of three): `frintn v.4s` 31.7 to
3.6, `frintx s` 17.4 to 4.1, `frinti s` 16.1 to 3.7, `frintm d` 16.7 to
3.8, `frinta s` 18.7 to 8.1, `frinta v.2d` 23.9 to 7.3. `tests/guest/vbench.c`
is unchanged (0.39-0.40 s, JIT and AOT).

Validation: `tests/aot/jit_vector.c` (in `make unit`) now runs 200,000 cases
(120,000 before), adding the integer three-same compares/min/max/multiplies,
the compares with zero and ABS, TBL/TBX (indices mostly in or near range)
and EXT including the reserved encodings, the by-element multiplies with
their neighbours, and FRINT* vector and scalar (all keys, reserved ones
included) over values around the integers in single and double, alone,
before and after single-precision vector FP (the constants one leaves for
the next), under all 16 RMode/DN/FZ settings: translator and interpreter
agree on registers, NZCV, the full FPSR and memory. `tests/guest/jitinsns.sh`
compares 89 more lines (477) with native arm64 under JIT, `--interp`, helpers
only and AOT, FRINT* over halves, quarters and specials under six FPCR
settings among them. `tests/guest/fpscalar.sh` (every FRINT* over corner
values under each rounding mode with FZ and DN, against native arm64) passes
under JIT, `--interp`, helpers only and AOT. The oracle's simd and block
modes, one million records each, checked by the runtime before and after on
the same native records: no mismatches, and the same FPSR IEEE-flag
differences record for record (36 simd, 24,488 block; the known scalar
FZ/IDC gap); 365 more reserved EXT encodings now report UNDEF.

Remaining limitations:
- Double-precision vector arithmetic (FADD/FSUB/FMUL `.2D`, FMLA/FMLS) is
  still helper-bound; it is most of what is left in `vbench2`'s rounding
  kernel.
- FRINT32*/FRINT64*, half-precision FRINT*, PMUL, the pairwise integer
  min/max and the scalar (`D`-register) integer compares, ABS and NEG stay
  with the helper.
- A FRINT* operand with a subnormal, infinite or NaN lane pays the inline
  check and then the helper.

## Vector floating point and structure loads/stores in translated code

Translated code ran every Advanced SIMD floating-point instruction and every
structure load or store (LD1, ST1, LD1R, ...) through the interpreter
helper: an indirect call, `a64_exec`'s and `a64_exec_simd`'s decoders,
copies of the registers, and only then `fp_vec32`/`fp_vec32_select` or the
memory copies of `a64_ldst_simd`. Byte-lane and arithmetic 64-bit shifts,
the shift-and-accumulate and rounding shifts, SHRN, SSHLL/USHLL and XTN went
the same way. A single-precision kernel spent nearly all its time there.

`src/jit.c` now emits these inline, SSE2 only:
- FADD, FSUB, FMUL (vector and by element), FMAX, FMAXNM, FMIN, FMINNM,
  FCMEQ, FCMGE, FCMGT on `.2S`/`.4S`: the fast path of `fp_vec32` and
  `fp_vec32_select` instruction for instruction (integer admission of the
  operands, the SSE operation under the guest's MXCSR, the same result
  check, the MXCSR saved and restored around a declined result). A declined
  case calls the helper, which declines it again and takes the per-lane
  path, so values and FPSR are the interpreter's. The code does not touch
  EFLAGS; the declining path stores NZCV before the call and reloads it
  after only when it is live. FABS and FNEG (`.2S`, `.4S`, `.2D`).
- SHL, USHR, SSHR, USRA, SSRA, URSHR, SRSHR, URSRA, SRSRA by an immediate in
  every lane size (bytes and the arithmetic 64-bit forms emulated), SHRN,
  SHRN2, SSHLL/USHLL (UXTL/SXTL) and their "2" forms, XTN, XTN2.
- LD1/ST1 of one to four registers, LD1R, LD1/ST1 of one lane, without
  offset or post-indexed by an immediate or Xm, SP as base. Registers are
  transferred one at a time and the base written back last, as in
  `a64_ldst_simd`: a fault part way leaves the earlier registers transferred
  and Xn unchanged, at the instruction's pc.

Measured on the Apple silicon development host, where macOS27Tool's x86_64 code
runs under Rosetta (not on Intel hardware): `tests/guest/vbench.c` (FADD,
FSUB, FMUL, FMUL by element, FMAX(NM), FMIN(NM), FCMGT, FCMGE, LD1/ST1 of
one to four registers, LD1R; 4000 repetitions) went from 1.40 s to 0.40 s
under the JIT and from 1.42-1.51 s to 0.39-0.40 s with an AOT cache (best of
five runs each, host under load from other jobs); its dynamic helper calls
from translated code went from 87,062,441 to 6,153 and its static helper
instructions from 124 to 21 of 436 (`--stats`). `tests/guest/bench.c`
(double-precision matrix code, FMLA) is unchanged: 53 to 45 static helper
instructions, 2.20 M to 2.15 M helper calls, wall time within noise.
`tests/aot/jit_vector.c` (in `make unit`) compares 120,000 cases of these
encodings, alone and between a CMP and a CSEL that reads NZCV, through the
translator and the interpreter under all 16 RMode/DN/FZ settings, with the
full FPSR (the IEEE flags the oracle only counts), all registers and memory,
including faulting accesses at a page end: no differences.
`tests/guest/jitinsns.sh` compares 107 more lines (281 before) with native
arm64 under JIT, `--interp`, helpers only and AOT: the vector FP forms over
a corner-value table under five FPCR settings with FPSR and NZCV, the
shifts, the loads and stores (post-index by immediate and register, SP
base) and a faulting post-indexed LD1 in a signal handler that skips or
repairs it.

Remaining limitations:
- Double-precision vector arithmetic, FMLA/FMLS (fused), FDIV, FMULX,
  FRECPS/FRSQRTS, FABD, FACGE/FACGT, the pairwise forms, half precision,
  conversions and the vector compares with zero still go through the
  helper, as do LD2-LD4/ST2-ST4 and LD2R-LD4R.
- A vector FP instruction with any special lane (NaN, infinity, subnormal,
  or a result that is zero, subnormal or near the minimum normal without
  being an exact zero) pays the inline check and then the helper.
- Translated loads and stores, like `t_ldst_reg`'s, use the address as
  given: a tagged (top-byte) address faults where the interpreter strips
  the tag.
- A 16- or 8-byte register store that straddles into an inaccessible page
  stores nothing in translated code; the interpreter's `memcpy` may store
  the bytes before the page end (Arm leaves them UNKNOWN). Registers before
  it in the list are stored by both.
- Each translated single-precision arithmetic instruction is about 250-350
  bytes of x86 code: `vbench`'s translations grew from 13 to 33 KB.

## FEAT_AFP control policy: RES0

The guest commpage advertises no optional CPU features. However,
`FPCR_WRITABLE` includes AH, FIZ and NEP (bits 1, 0 and 2), so macOS27Tool retains
writes to them while executing the baseline FP semantics. Readback alone
therefore suggests behavior the interpreter and translated code do not provide.
No feature policy or runtime behavior is changed here.

Native measurements on an Apple M4 Max reporting `hw.optional.arm.FEAT_AFP=1`
cover all eight AH/FIZ/NEP combinations, FZ clear/set for subnormal and
estimate cases, scalar S min/max and addition, and H/S/D estimates. Each
operation starts with FPSR clear; the probe reads full Qd, FPCR and FPSR and
restores the caller's FPCR. All three bits stick, independently and together.
The following examples use raw IEEE hexadecimal bits and round-to-nearest:

| Operation / inputs | AH=0 | AH=1 |
|---|---|---|
| FMIN S, -0, +0 | -0, FPSR=0 | +0, FPSR=0 |
| FMAX S, +0, -0 | +0, FPSR=0 | -0, FPSR=0 |
| FMIN S, 7fc00123, 3f800000 | 7fc00123, FPSR=0 | 3f800000, IOC |
| FMIN S, 3f800000, 7fc00123 | 7fc00123, FPSR=0 | 7fc00123, IOC |
| FMAX S, 7f800123, 3f800000 | 7fc00123, IOC | 3f800000, IOC |
| FRECPE S, 3f812345 | 3f7d8000 | 3f7db800 |
| FRSQRTE S, 3f812345 | 3f7e8000 | 3f7ed000 |
| FRECPE S, +0 | +infinity, DZC | +infinity, FPSR=0 |
| FRSQRTE S, -1 | 7fc00000, IOC | ffc00000, FPSR=0 |

AH changes the S estimate precision and exception policy. For the measured
H input 4248 and D input 400921fb54442d18, normal estimate values were unchanged;
that observation is not exhaustive validation of either precision. FIZ alone
leaves those ordinary estimates unchanged.

For `FADD S` of the smallest positive subnormal (00000001) and +0:

| AH | FIZ | FZ | Result | FPSR |
|---:|---:|---:|---|---|
| 0 | 0 | 0 | 00000001 | 0 |
| 0 | 0 | 1 | 00000000 | IDC |
| 0 | 1 | 0 | 00000000 | 0 |
| 0 | 1 | 1 | 00000000 | IDC |
| 1 | 0 | 0 | 00000001 | IDC |
| 1 | 0 | 1 | 00000000 | IDC, UFC, IXC |
| 1 | 1 | 0 or 1 | 00000000 | 0 |

NEP independently changes upper-lane merging. With Vn upper 96 bits
`5566778899aabbcc11223344` and Vd initialized to all `dd` bytes,
`FADD S0,S1,S2` preserves Vn's upper bits when NEP=1; NEP=0 clears them.
Scalar FRECPE/FRSQRTE H/S/D instead preserve Vd's inactive bits under NEP.
Implementing one common scalar-result clearing rule would be incorrect.
These measurements agree with Arm's [FPCR description](https://www.df.lth.se/~getz/ARM/SysReg/AArch64-fpcr.html)
and [FP operation pseudocode](https://www.scs.stanford.edu/~zyedidia/arm64/shared_pseudocode.html).

Policy choices:

- **Treat AH/FIZ/NEP as RES0:** recommended for the current baseline feature
  contract. Mask them on writes and readback; keep them unadvertised. This
  gives internally consistent baseline behavior, but intentionally differs
  from newer native CPUs for software writing the bits without feature checks.
- **Model them without advertising:** preserves behavior for direct writers
  while leaving feature discovery unchanged. Requires every affected FP
  operation's result, NaN ordering, flushing, flags and merging semantics,
  with interpreter/JIT/AOT parity; helper fallback alone is insufficient today.
- **Model and advertise FEAT_AFP:** enables feature-detecting software to rely
  on the complete contract. Requires the same semantic work plus a consistent
  guest feature-discovery policy, including non-AFP host validation. Advertising
  the bits before implementing their behavior is not a valid intermediate step.

An implementation decision remains required. The measurements are directed
examples, not a full FEAT_AFP oracle; other rounding modes, DN combinations,
all NaN operand orders and the full operation set remain unmeasured. No
advertisement or control masking has been added.

Validation: the native probe covers 176 AFP records (plus separate half-control
examples), with exact readback for every requested control combination.
`make -j8 check` passes on the unchanged runtime: 102 guest/host passes,
one expected failure, three expected skips, and no unexpected failures.
This validates the analysis branch's baseline, not FEAT_AFP emulation.


Decision: RES0. `FPCR_WRITABLE` (`src/a64_simd.c`) and the JIT's inline MSR
FPCR mask (`src/jit.c`) no longer include bits 0-2. A guest's write to AH,
FIZ or NEP is dropped, and reads back 0, as on a CPU without FEAT_AFP. Before
the change those bits read back as written while every engine ran the baseline
semantics. `test_jit_vector` checks that MSR FPCR with every writable bit set
reads back without bits 0-2, in the interpreter and the JIT; with the old mask
both report the bits kept. Software that writes these bits without checking
for FEAT_AFP gets the baseline results, where newer Apple silicon would apply
AFP's rules.

## Scalar FP conversions, max/min and round-to-integral cost

The translator emitted SSE code for scalar FADD/FSUB/FMUL/FDIV/FSQRT, FCVT
between single and double, FCMP, FCSEL and SCVTF. Every other scalar or
packed floating-point instruction ran through the interpreter helper, and
there the software model did all of the work: FP-to-integer conversions and
round-to-integral unpacked the operand to a 128-bit significand and rounded
it; integer-to-FP conversions went through the general `round_pack_mode`
even when the integer was exactly representable; max/min unpacked both
operands twice and repacked the winner; a compare with zero unpacked both
sides; and `nans()`, which every add, subtract, multiply, divide, max/min and
fused operation calls before anything else, classified each operand up to
four times (two ordered searches, signalling then quiet, each through the
format table) although almost no operation has a NaN operand.

What changed, in two layers.

Translated code (`src/jit.c`, single and double only; JIT and AOT emit the
same bytes). Each form is taken inline only for results the SSE instruction
can vouch for; anything else re-executes the instruction in the helper with
the operands untouched, and a declined attempt leaves in MXCSR only flags the
helper raises again:
- `FCVTZS`/`FCVTZU Wd|Xd, Sn|Dn`: `CVTTSS2SI`/`CVTTSD2SI`. Signed: a result
  equal to the minimum integer (the x86 integer indefinite) goes to the
  helper, which saturates and raises IOC where x86 raised IE. Unsigned: the
  operand's bits are admitted first (`0 <= x < 2^32` or `2^63`, one unsigned
  compare that also rejects negatives, infinities and NaNs), because a
  negative fraction or a double above 32 bits would raise PE where A64 raises
  only IOC. A zero result from a denormal operand goes to the helper (IDC
  instead of IXC under FZ).
- `UCVTF Sd|Dd, Wn|Xn`: `CVTSI2SS`/`CVTSI2SD` of the zero-extended value; an
  `Xn` with bit 63 set goes to the helper.
- `FMOV Sd|Dd, #imm`: a constant store.
- `FMAX`/`FMIN`/`FMAXNM`/`FMINNM`: `MAXSS`/`MINSS` for unequal ordered
  operands, AND (max) or OR (min) of the operands when they compare equal
  (the zero-sign rule). A denormal operand (tested on the bits) or a NaN
  (`UCOMIS` unordered) goes to the helper.
- Packed single (`.4S`, `.2S`): `SCVTF` is `CVTDQ2PS`; `UCVTF` the same when
  no lane has bit 31 set; `FCVTZS` is `CVTTPS2DQ` unless a lane is denormal
  or answers the integer indefinite; `FCMGT #0.0` is the signed integer
  compare of the bits with zero unless a lane is a NaN or denormal.

Interpreter and helper (`src/a64_fp.c`, single and double; half precision
keeps the reference path):
- `nans()` first asks, with one integer compare per operand, whether any
  operand is a NaN.
- `fp_to_int` (every FCVT*S/U rounding mode and the fixed-point forms) and
  `fp_rint` (every FRINT*) work on the bits of a normal operand with 64-bit
  shifts; zero, denormal, infinite, NaN and out-of-range operands keep the
  reference path, which owns IOC, IDC and saturation.
- `fp_from_int` uses the host conversion for an integer that fits `int64`
  with no fraction bits: one rounding in the MXCSR mode, PE for IXC.
- `fp_max`/`fp_min` and the NM forms return the selected operand for zeros,
  normals and infinities; `cmp3` compares sign-magnitude keys unless FZ could
  flush an operand.
- `fp_raise` writes MXCSR only when a flag is new.
- `FJCVTZS` judged its range before truncating: `-2^31 - 0.5` reported IOC,
  where A64 reports IXC (the truncated value is in range). It now tests the
  truncated integer.

Measured with `tests/guest/fpscalar -b NAME 300000` (a loop of eight copies
of the instruction, ns per instruction, best of three). The development host
is Apple silicon and runs macOS27Tool under Rosetta, so these are ratios, not
Intel timings; `STMXCSR`/`LDMXCSR` in particular are much slower there than on
an Intel CPU.

| Instruction | Before, JIT | After, JIT | Before, AOT | After, AOT |
|---|---:|---:|---:|---:|
| `fcvtzs w, s` | 29.7 | 0.73 | 30.9 | 0.63 |
| `fcvtzu x, d` | 28.9 | 0.79 | 30.4 | 0.63 |
| `ucvtf s, w` | 25.3 | 0.32 | 26.3 | 0.23 |
| `fmov s, #1.0` | 13.7 | 0.38 | 13.8 | 0.29 |
| `fmaxnm s, s, s` | 32.6 | 3.49 | 34.8 | 3.45 |
| `scvtf v.4s` | 89.9 | 3.15 | 92.9 | 3.12 |
| `ucvtf v.4s` | 92.4 | 2.54 | 94.2 | 2.67 |
| `fcvtzs v.4s` | 31.2 | 3.80 | 32.3 | 3.42 |
| `fcmgt v.4s, #0.0` | 43.4 | 3.02 | 46.3 | 2.77 |
| `frintn v.4s` (helper) | 68.5 | 27.6 | 72.3 | 28.4 |
| `frintx s` (helper) | 26.2 | 15.4 | 28.8 | 15.6 |
| `ucvtf s, s` (helper) | 43.0 | 19.0 | 44.6 | 20.1 |
| `fcvtns w, s` (helper) | 31.1 | 23.0 | 31.8 | 23.3 |
| `fmaxnm v.2d` (helper) | 62.0 | 26.4 | 61.8 | 25.3 |
| `fmadd s` (helper) | 44.3 | 36.9 | 43.3 | 37.9 |
| `fdiv v.4s` (helper) | 88.3 | 85.1 | 84.2 | 81.1 |

`tests/guest/fpscalar.sh` runs 158 instruction forms (the ones above, every
FCVT* rounding mode, fixed point, every FRINT*, compares, max/min, pairwise
and NaN-selection cases, half-precision controls) over corner values, all
pairs of them for two-operand forms, and random values, under each rounding
mode with FZ and DN off and on and FPSR clear or full beforehand. Results,
FPSR (IOC, DZC, OFC, UFC, IXC, IDC, QC) and NZCV equal native arm64 under JIT,
`--interp`, helper-only JIT and AOT.

Remaining limitations:
- The non-truncating `FCVT*` modes, fixed-point conversions, `FCVTZU` and
  `UCVTF` with large lanes, the double packed conversions, the other
  compares with zero and packed max/min still go through the helper; its
  dispatch is then most of their cost. (`FRINT*` is now inline: see "Table
  lookups, EXT, integer multiplies and round-to-integral" above.)
- Scalar arithmetic now checks operands before inline SSE execution. Cases
  that could lose IDC or add IXC under FZ use the exact helper; the full
  RMode/FZ/DN matrix is compared with native execution.
- FPCR.AH, FIZ and NEP are not modelled; the test leaves them clear.
- The packed tests for denormal lanes also send a lane equal to the minimum
  normal number to the helper (exact, slower).

## Single-precision fused multiply-add cost

The release CPU profile has no FMA instruction, so every fused
multiply-add ran in the exact software path (`fp_muladd` in
`src/a64_fp.c`: unpack, 128-bit exact sum, `round_pack`), once per lane.

Single precision now takes a host path when every operand that takes part is
a normal number or a zero (`fma32`, `fp_vec32_muladd`):

1. the product is computed in binary64, where it is exact (24 + 24 bits);
2. the addend is added in round-to-nearest and Knuth's TwoSum gives the
   exact error of that sum;
3. if the error is nonzero and the sum's last significand bit is 0, the sum
   moves one unit in the last place toward the error (round to odd);
4. one `cvtpd2ps` under the guest's MXCSR rounds to single in FPCR.RMode.

Rounding to odd at 53 bits and then to 24 bits in any mode equals rounding
the exact value once (Boldo and Melquiond; needs 53 >= 24 + 2). The odd
last bit also makes the conversion inexact exactly when the fused result
is, so the conversion's PE and OE are FPSR.IXC and OFC with no further
bookkeeping. The path covers FMLA and FMLS `.4S`/`.2S`, both by element,
the scalar by-element forms, and FMADD, FMSUB, FNMADD and FNMSUB on
singles, in the interpreter and therefore in the JIT's and AOT code's
helper calls. It uses SSE2 only.

It declines, leaving MXCSR as it was, and the software path runs unchanged
when an operand is a NaN, an infinity or a subnormal, when the
result is zero or below 2^-125 (ARM detects tininess before rounding and
SSE after, FZ flushes, and an exact zero takes its sign from the rounding
mode), or when FPCR has a bit set other than RMode, FZ and DN. A zero
operand with a nonzero result needs no rule of its own: the binary64 sum
is then the other term exactly. A vector
whose lanes are not all admitted is computed lane by lane, and each lane
is admitted or declined alone.

Without step 3 the path is wrong. `0xbc000008 * 0xc03ffff4 + 0x483bb5c8`
under round-to-nearest is `0x483bb5c9`; the binary64 sum lands on the
midpoint of two singles and a second rounding gives `0x483bb5ca`.
`0xde800000 * 0x5e800000 + 0x5e800000` under round-toward-zero is
`0xfd7fffff`; the binary64 sum absorbs the addend and converts to
`0xfd800000` with no inexact flag from the conversion.

The software path also no longer calls `nans()` unless `unpack` classified
an operand as a NaN; the call had no effect otherwise. This applies to half
and double precision as well.

Checks against native arm64. `make oracle` has an `fma` mode
(`tests/oracle/fma_cases.h`): every form above with distinct and aliased
registers, all sixteen RMode/FZ/DN settings, clear and preset FPSR, on
ordinary, arbitrary, near-tie, wide exponent gap, 53 to 57 bit sum,
overflowing, tiny, exactly cancelling and special operands, with one lane
in six from another class. For these records FPSR's cumulative flags must
match as well as the registers. 1,000,000 records matched in the
interpreter and through the JIT; 868,009 of them had only normal or zero
operands and results of at least 2^-125 in every lane, and for 68,427 of
those
`(float)((double)a * b + c)` differs from native. With step 3 removed,
9,699 of 100,000 records mismatched. `tests/guest/fma32.sh` runs 25
instruction forms on the same operand classes (675,000 instructions) and
requires the JIT, `--interp` and AOT runs to print native arm64's result
and FPSR hashes. `make oracle ORACLE_MODES="simd dp" ORACLE_N=1000000` had
no mismatch, and `make check` passed (`make test`, `oracle-asan` with the
`fma` mode, and the `TEST_SWITCHES` guest harness: 68 passed, 0 failed, 1
known failure in `guest/xinhab`, 8 expected skips).

Measured on the Apple silicon development host, where x86_64 macOS27Tool runs
under Rosetta (not on Intel hardware), ns per instruction on normal
operands, JIT and AOT alike since both call the interpreter helper:

| Instruction | Before | After |
|---|---|---|
| FMLA/FMLS `.4S` | 128 | 22 |
| FMLA/FMLS `.4S` by element | 130 | 25 |
| FMADD/FMSUB single | 41 | 23 |

Remaining limitations:
- Each fused instruction is still a helper call from translated code; the
  path is not emitted inline.
- A rounding mode other than round-to-nearest needs two extra MXCSR writes
  per instruction (the sum must run in round-to-nearest). Under Rosetta
  `.4S` under RZ went from 167 to 86 ns rather than to 30 in the same run;
  the cost on Intel hardware has not been measured.
- A vector with a subnormal, infinite or NaN lane, or a tiny or zero
  result in a lane, is computed lane by lane. (`.4S` with one zero
  multiplicand lane and nonzero results is admitted whole: 159 to 23 ns.)
- Double precision: see "Double-precision fused multiply-add" below.
- Half precision vectors keep `fp_vec16_muladd`, which admits a lane only
  when the exact sum fits binary64. The round-to-odd step would remove
  that bound (53 >= 11 + 2); the final rounding would stay in `fp_cvt`,
  since the profile has no half-precision conversion instruction. Scalar
  half fused operations are always computed in software.
- Not measured on Intel hardware or in an application.


## Double-precision fused multiply-add

FMADD, FMSUB, FNMADD and FNMSUB on doubles, FMLA/FMLS `.2D` and their
by-element and scalar by-element forms always ran in the exact software
path, and in translated code as a helper call. They now take the
Boldo-Melquiond emulated FMA in binary64, SSE2 only (no FMA3 instruction):
Dekker's exact product of Veltkamp halves (uh + ul = a * b), TwoSum of the
addend and uh (th + tl), tl + ul rounded to odd (TwoSum and the
one-unit step of the single path), and one round-to-nearest addition
th + v. When tl is zero, v = ul exactly; otherwise |tl + ul| <= 1.5 ulp(th)
and every rounding boundary of the result near th is a multiple of
ulp(th) / 4 with at most four significant bits, which the odd v never
crosses or lands on.

- `fma64` (`src/a64_fp.c`), first in `fp_muladd` for the interpreter and
  the helper: round to nearest without FTZ/DAZ, FPCR as for singles, a and
  b normal with exponents in [-970, 994] and a sum in [-918, 1021], c zero
  or normal with an exponent in [-970, 1021]. Every value formed is then a
  multiple of 2^-1022 below 2^1024, so nothing is denormal, tiny or
  infinite and only PE can be raised; when PE was clear, MXCSR is rewritten
  with PE from the TwoSum errors.
- `t_vfp_fma64` (`src/jit.c`) emits the same arithmetic on both lanes
  inline, with a narrower window (a and b exponents in [-459, 510]) checked
  on the bits of every active lane, and only while MXCSR already has PE set:
  the intermediate PE is then not observable and MXCSR is never written.
  With PE clear, another mode, FZ or an operand outside the window it calls
  the helper.

Directed rounding modes, FZ and other operands keep the software path.

Checks: a native arm64 run of the algorithm against `fmadd` (2 x 10^9
cases, 96% admitted, equal results and inexact flags); `make oracle` has an
`fmad` mode (`fma64_case`: ordinary, arbitrary, near-tie by i^2 2^-104,
gaps, 50-60 binade spans, overflow, tiny and window-edge exponents, exact
cancellation, specials; half the records round to nearest without FZ, IXC
preset in half) whose FPSR flags must match: 800,000 records (three seeds)
matched in the interpreter and the JIT. Removing the odd step (JIT 5,536,
C 9,348 mismatches), admitting with PE clear (681) or widening either window
(1,033; 25,316) is detected. `guest/fma64` compares 21 forms (567,000
instructions) with native under JIT, `--interp`, helpers-only and AOT;
`test_jit_vector` requires ordinary operands to stay inline once IXC is
set (fails on the previous translator).

Development host under Rosetta, seconds per guest loop of 20M iterations
(scalar: `s = fma(s, 0.999, x)`, a dependent chain; `fp`:
`s += x*x - 0.5*s/(1+x)`, contracted by clang; `.2D`: two FMLA per
iteration over 1024 doubles); native arm64 0.018 / 0.099 / 0.010.

| Loop | Before | `fma64` only | Inline JIT |
|---|---:|---:|---:|
| scalar FMADD chain | 1.01 | 0.58 | 0.35 |
| `fp` | 1.08 | 0.65 | 0.53 |
| FMLA `.2D` + by element | 1.65 | - | 0.235 |

Remaining limitations: about 40 SSE instructions per pair of lanes and a
dependent chain of about 25; a CPU with FMA3 could use `vfmadd231sd/pd`
behind the same admission (needs VEX encoding and an AOT profile bit).
While IXC is clear (a new thread, or after software clears it) translated
code calls the helper, until an inexact result sets it; code whose fused
results are all exact stays there. Not measured on Intel hardware.

## Upper ymm state at the native boundary

Translated code and libm27 are legacy SSE. A native function that returns
with dirty upper ymm halves (hand-written AVX without `vzeroupper`), or a
native caller that has them when it calls into guest code, would leave
every SSE instruction of the guest with a false dependency from Skylake on.
Where CPUID reports AVX and OSXSAVE and XCR0 enables SSE and AVX state
(the host word's `M27_CPU_AVX`, `src/cpufeat.c`; under Rosetta only with
ROSETTA_ADVERTISE_AVX=1), the JIT entry stub,
`m27_native_call` after its call and `m27_callback_entry` execute
`vzeroupper`; SysV treats the uppers as dead at each point. Without AVX
state nothing is emitted or executed. The flag is set when the JIT stubs
are built, so a process without executable memory for the JIT does not
clear them. `guest/ymmupper` checks both edges with and without
ROSETTA_ADVERTISE_AVX=1 (before: `ff` in both with it set). The
signal-resume path is unchanged. The performance effect has not been
measured: Rosetta has no such penalty.

`-ffp-contract=off` is now in CFLAGS so that plain C arithmetic in the FP
reference code cannot be fused if the target level is ever raised; at
`-march=x86-64-v2` the built `libm27.dylib` is byte-identical.

## Guest calls of private-library functions that take a `va_list`

A guest `va_list` is a pointer to 8-byte stack slots; an x86_64 `va_list` is
a pointer to `{gp_offset, fp_offset, overflow_arg_area, reg_save_area}`. macOS27Tool
converts one only for functions in its `va_list` tables (`src/interpose.c`
`vlists`): hand rows, plus `src/vlist_gen.inc`, which is generated from SDK
declarations. A private library's functions are in neither, so a guest call
of CoreUtils `NSErrorV(domain, code, format, va_list)` handed the native
function the guest pointer itself. CoreUtils' `PrintFCoreVAList` then read
the guest's slots as an x86_64 `va_list` and faulted at the first pointer
conversion (`%@` through `CFGetTypeID`, `%s`).

The hand rows now include the 26 CoreUtils exports that take a `va_list`.
They were found by register flow in the arm64e code: an export whose argument
register reaches the `va_list` position of `PrintFCoreVAList` (index 2), or
of `CFPropertyListBuildFormatted` and `VSNScanF`, which read it in place
(`ldr`, `add #8`, `str` on its spill slot), followed to a fixpoint. Variadic
functions, which make their own `va_list` with `va_start`, are excluded. In
the 26B131 x86_64 cache all 26 names are exported, and only by CoreUtils.
The conversion is the one the SDK `v*` functions use: register save areas
marked exhausted, overflow area at the guest's slots, so integer and floating
arguments are read in the guest's order with no format typing.

`tests/guest/cuvalist.sh` has a guest variadic wrapper hand its `va_list` to
`VSNPrintF`, `VASPrintF`, `NSPrintV` and `NSErrorV` with string, integer,
double, `%.6a` and `%@` conversions. Before the change it crashed with
SIGSEGV under JIT, `--interp` and AOT; after it, all 6 lines equal native
arm64.

`src/vlist_gen.inc` now also has rows derived from code: both slices of the
26B131 caches, x86_64 `__va_list_tag` reads, arm64e `va_arg` loads and
argument forwarding to a fixpoint, kept only when the two slices agree on the
index. Without seeds, that derivation reproduced 55 (x86_64) and 30 (arm64e)
of the 76 SDK and hand rows and never gave a wrong index. It confirms the
CoreUtils hand rows: 23 from both slices, `CFCreateV` and
`CFPropertyListCreateFormattedVAList` from x86_64 only, and none contradicted.
`VSNScanF`, a scanf consumer, is outside what it can derive. Over all 17,745
C/C++ guest imports of 26B131, the only `va_list` parameters beyond the SDK
and hand rows are `NSErrorV`, `NSErrorNestedV` (hand rows) and `_ISDVLog`
(SyncServices, index 3, the one new generated row).

Remaining limitations:
- The derivation does not cover a `va_list` passed as the seventh or a later
  argument, scanf consumers, or ObjC methods (those go through their type
  encoding in `src/objc.c`). A private function of those kinds needs a hand
  row.
- A function with a floating-point argument before its `va_list`, or with more
  than seven integer arguments before it, cannot go through `call_with_va`. No
  CoreUtils row has either.

## Guest calls of native Optional, tuple and array witnesses

A nested Optional whose outer nil is a pointer's extra inhabitant (`C??`,
`[Int]??`, `AnyObject??`, `(any P)??`, the storage of a `lazy var` of
Optional type) is written by guest code inline with the arm64 encoding:
inhabitant 1 is the value 1. libswiftCore's x86_64 witnesses read 2. This
was measured in native programs of both architectures; for an existential
the inhabitants are in its type-metadata word (opaque) or object word
(class-bound). Guest code that is not specialized hands such values to those
witnesses: generic code, and outlined copies and destroys through metadata
from a mangled name, such as a class's ivar destroyer destroying a lazy
property that was never read. The x86_64 witness takes the outer nil for a
live payload and copies or destroys garbage. For `(any P)??` that is a
destroy of an existential whose type is 1, a fault at 0xfffffffffffffff9.

macOS27Tool now recognizes a guest call of these native witnesses:
- the Optional value witnesses, which every Optional instantiation shares
  (`$sSqwCP`, `wxx`, `wcp`, `wca`, `wtk`, `wta`, `wet`, `wst`, `wug`, `wup`,
  `wui`);
- the tuple witnesses, a few `tuple_*` sets chosen by layout;
- the runtime's array operations (`swift_arrayDestroy`,
  `swift_arrayInitWithCopy`, `...WithTake*`, `swift_arrayAssign*`), which
  inlined Array code calls.

The witness addresses are read at image registration from Optional and tuple
instantiations of the converted shapes, and the array operations by name. A
call counts only when its metadata argument's own table holds the called
witness in that slot. For a type that can hold such an outer nil (cached per
metadata), the witness gets each outer nil in its own encoding:
`receiver_empty_bits` asks the type's witnesses, so a guest payload type's
arm64 inhabitants are kept. A borrowed source is converted in a scratch copy
and an owned one in place. A value the witness produces gets back its
source's bits at those offsets, so a value keeps the encoding it came with:
a native-made value passing through guest generic code stays x86_64. A nil
made from nothing (storing or injecting a tag) gets the guest's encoding
where guest code can read it inline: every struct on the path to its word
is defined by a guest image (or is `Array` or `String`). Inside a struct of
a native module, which may be resilient (libswiftos `OSSignposter`), the
nil keeps the native encoding. Only native witnesses read it there,
including those native code reaches while handling an enclosing guest
struct, and no conversion sees those. Converting it anyway once made a
guest `Optional` of a struct whose first field is `OSSignposter?` read as
present when nil: the native tag read took the guest's 1 for a payload,
copies duplicated garbage, and a force unwrap in the guest trapped.
Only the outer-nil words change, never a live payload. A value the walk
cannot prove is handed over unchanged, as before. The walk follows
existential payloads (opaque and class-bound; not the Error box or other
special protocols), Swift class references, and Arrays of any element, but
only for these calls. Published values (below) keep their narrower rules,
because there native code takes the value.

`tests/guest/optwitness.sh` has unspecialized generic guest code copy,
destroy, assign and test values through these witnesses: nested Optionals
of an existential, a class-bound existential, a Swift class, `AnyObject` and
`[Int]`, in each of nil, some(nil) and some(some) form, plus a class whose
lazy `(any P)?` property is destroyed unread, read as nil, and read as a
value. Before the change it crashed under JIT, `--interp` and AOT at the
first copy; after it, all 94 lines equal native arm64. It now also copies,
assigns, tests and drops nil, full and empty values of `Optional` of such a
guest struct, and makes a nil one through generic code. Before the narrower
nil rule that case stopped with "Unexpectedly found nil" in all three modes;
after it all 101 lines equaled native arm64. With the cases added since, the
test prints 179 lines, all equal to native arm64 under JIT, `--interp` and AOT.

Remaining limitations:
- Native code that reads such a value itself, rather than a witness the guest
  calls, still sees the guest's encoding. Examples: native generic code (an
  Array element read through the non-inlined `Array` subscript, which copies
  it with the witness natively) and `swift_dynamicCast` out of `Any`. Memory
  that guest inline code and native code both read can hold only one
  encoding. That is the open part of `guest/xinhab`, which stays `xfail`.
- A native struct counts as guest-readable only when `src/frozenstruct_gen.inc`
  lists it: a table generated from the SDK interfaces' `@frozen` and
  `@_fixed_layout` declarations, joined against the 26B131 x86_64 cache and
  matched at run time by qualified nominal name, since freezing is
  permanent ABI. A frozen struct the table misses (for example in a private
  module without an interface) is treated as resilient and keeps the native
  encoding. Before the table, every native struct was: a nil made through the
  shared Optional witnesses inside `CollectionOfOne<AnyObject>??` read as
  present in guest code.
- Witnesses of native generic structs and enums other than Optional (each
  type has its own) are not recognized: a nil a generic struct's own native
  witness makes (`CollectionOfOne<AnyObject?>?` from unspecialized generic
  code) keeps the native encoding, whatever the frozen table says. Neither are value boxes (an `Any`
  holding such a value is destroyed by the box's witness).
- Two consumed inhabitants are the bound, as for published values: a third
  nesting level is handed over unchanged.

## Cost of the Swift value walk at guest calls of native witnesses

A guest call of a native value witness on a type that is not settled walks
the value (`src/swiftvalue.c` `witness_walk`), and the walk asked the Swift
runtime's reflection for every field of every struct, tuple and class it
passed through, at every call. Each child lookup demangles the field's type
name (`swift_getTypeByMangledName`), so a SwiftUI process whose commit
handlers copy such values in generic code spent most of its CPU there; one
commit handler took minutes. The field count, offsets and child metadata
are now remembered per metadata (`src/swiftvalue/Recipe.c`, reflection
cache; metadata is never freed and the walk sees only complete metadata);
field names are not kept. A guest callback with an indirect result also
looked for a body witness table among its arguments in a 128-entry
protocol table that, once full, recomputed with two `dlsym` lookups per
call: it is now a growable map, and words that are no protocol descriptor
are not entered.

Measured on the development host (under Rosetta): a generic copy of a tuple
of `DateComponents?`, `(any P)??`, `URLComponents?`, `String?` and
`[Int]?`, 20000 times: 17.2 s -> 0.88 s (JIT).

Remaining limitations:
- The walk itself still runs per call for a type that is not settled
  (about 40 us for that tuple); a per-type plan is not made.
- The reflection cache holds at most 49152 fields; past it, lookups are
  made each time as before.

## Native callback-call contracts

A plain callback takes rax as the guest's x8 (an indirect result's buffer)
only when its guest callee is marked, has a Swift symbol, or reads x8 in
its first instructions. A guest function whose read of x8 the machine
outliner moved into a helper it calls first, or a thunk that forwards x8
untouched through a register branch, did neither: its result went to
macOS27Tool's area and the native caller read an uninitialized buffer. Now a
native call site can carry its own contract (`src/native_callback.c`,
`include/m27/native_callback.h`): the native image's LC_UUID, the call's
return-address offset and the lowered signature of the callee (a
`m27_swift_reverse` recipe). Records are bound as dyld adds the image,
only where the UUID matches, the return address lies in the image's
executable `__TEXT` after an indirect call through a register, the recipe
is well formed and no other record names the same call differently. A
callback whose return address has a record takes that recipe whatever
guest function the call reaches; other callbacks keep the inference above.
The records are written by hand per macOS build, not generated: one call
site so far. Test: `test_native_callback` (`make unit`: validation,
binding by UUID and call site, conflicts, lookups). Limits: only recorded
call sites are covered; a guest test through a recorded native call needs
a record for a test library and is not written yet.

## Buffer copies in an associated result's value scope

While guest code produces an associated result (`View.body`), macOS27Tool
intercepts its calls of the native value witnesses of types in the result's
type graph. A guest-defined enum with layout-string value witnesses (native
`swift_cvw_*` code) copied through an existential was refused there, which
ended the process: `unsupported buffer or ambiguous witness ABI`
(`initializeBufferWithCopyOfBuffer`). By the value witness ABI that witness,
for an out-of-line type (flag IsNonInline), copies and retains the buffer's
box reference and reads no value bytes, so it now goes on as found; for an
inline type it is `initializeWithCopy` and is handled as that. Test:
`guest/viewbuffer`, whose value scope opens only where interface units for
the native SwiftUI are installed (an image). Limits: a buffer witness
aliased to another slot stays refused, and so does a guest call of an
enum's `initializeWithCopy` that holds a nil to convert (`non-borrowable
aggregate ownership`), which that test's enum reaches next.

## `Optional<AnyObject>` in a published Swift value

A guest SwiftUI view value that held an `NSNotificationCenter.Publisher`
was refused at publication, which ended the process: `Swift value boundary
refused: result publication has unresolved active representation (...
type=Swift.Optional<Swift.AnyObject>)`. A view value returned by guest code
(`View.body`, an associated result) that holds an enum whose empty cases sit
in a pointer's extra inhabitants is walked whole, and the walk reached the
publisher's `object`, which is `Optional<AnyObject>`. `common_leaf_value`
admitted an `Optional` of a Swift class, of an imported ObjC class, or nil of
a one-witness class existential, but not `AnyObject`.

Native Swift programs on arm64 and x86_64 give the same `AnyObject`:
existential kind 0x303, flags 0, no protocols, the `$sBOWV`
(Builtin.UnknownObject) witnesses (size 8, flags 0x10007, xi 0x7fffffff).
Its first `Optional` has size 8, flags 0x210007 and nil 0 on both. macOS27Tool now
admits exactly that first `Optional`, with the value rule of imported ObjC
references: nil, or a word the witnesses' own tag function calls a live
value, tagged pointers included. `Optional<Optional<AnyObject>>` stays
refused, because its second nil is an extra inhabitant that is 1 on arm64
and 2 on x86_64.

`tests/host/swiftvalue.sh` walks native x86_64 values with an `NSObject??`
field (walked, with extra inhabitants to patch) next to an
`Optional<AnyObject>` holding nil, an NSObject, a Swift object or a tagged
NSNumber. Before the change every case was refused at
`Optional<AnyObject>`, the publication refusal above. After it they are
walked with the patches of an `Optional<NSObject>` control.

Two more first `Optional`s were refused in values crossing the boundary:

- The Optional of an enum with no payload. It is one byte: a case is 0..n-1
  and nil is n, measured identical on both architectures. The byte rule
  needed 9 bytes or more. Now the first Optional of a payload-free enum of up
  to 255 cases is admitted when its byte is at most n.
- `Optional<Foundation.URL>`. URL is a struct whose only
  field is `any _URLProtocol`, a class-bound existential with one witness
  table: 16 bytes, measured identical on both architectures, nil is a zero
  object word. Only nil of a bare such existential had been admitted, and
  only with flags exactly 0x210007, while URL's Optional also has
  0x2000000 (addressable for dependencies), which changes no layout. Now
  that wrapper is admitted with a live value too. The object word must pass
  the existential's own tag function and the witness table must lie in no
  guest image, since a guest conformance's table is arm64 code. A bare
  existential stays nil-only, because a weak field reports the same type and
  its nonzero storage is not a strong pointer.

`tests/host/swiftvalue.sh` covers both (nil and live values beside the
`NSObject??` field): refused before, walked after. Its URLs all have native
witness tables, so the refusal of a guest witness table is not exercised
there.

## `%a` slots of variadics whose format family is assumed

A guest call of CoreUtils' `LogPrintF` with a `%.6a` conversion (an
Ethernet address: `LogPrintF(cat, func, level, "%.6a\n", bytes)`) crashed
with SIGSEGV in CoreUtils' `PrintFCoreVAList`. `LogPrintF` has no SDK format
attribute, so `src/varsniff.c` typed its slots by assuming the last fixed
argument is a printf format. printf's `%a` takes a double, so the pointer
went to xmm0. CoreUtils reads `%a` as a pointer to an address and took r8,
which held 0.

Native arm64 CoreUtils on the development host (27.2, 26B123), read through
`VSNPrintF` with marker slots, gives these rules. `%a` takes one pointer with
any precision or flag: `.4` is IPv4, `.6` Ethernet, `.8` 8 bytes, `.16`
IPv6, `##` a sockaddr, and a bare `%a` prints an error. `%A`, `%D`, `%O` and
the `L` and `q` modifiers are unknown and take no argument. `v` is a
NumVersion conversion, not a modifier. `%m` takes one integer, `%H` takes a
pointer and two integers, and `%N` takes nothing. `%e %f %g %E %F %G` take
doubles.

A `%a`/`%A` slot of a function without an SDK format attribute is typed by
that function's formatter family, from `src/fmtfamily_gen.inc` (generated
from the x86_64 code: which formatter the function's arguments reach, to a
fixpoint; checked against every SDK-attributed function, none wrong):
CoreUtils' PrintF takes a pointer, printf and CFString formats a double. A
function the table does not list is assumed to be printf. An earlier rule
typed such a slot by its value (a user pointer reads as zero or a positive
subnormal double); no rule of that kind can tell a NULL pointer from 0.0 or
an address from a subnormal, and it misrouted both a bare `%a` of NULL to
CoreUtils and a subnormal to printf. Formats with an SDK attribute are typed
as before. `tests/guest/varsniff.sh` checks printf `%a` (zero, precision,
`#`, `%A`, the smallest subnormal and the minimum normal) and CoreUtils
`SNPrintF` (`%.6a`, `%.4a`, `%##a`, a NULL `%.6a` and a bare `%a` of NULL,
each followed by integer, string and double slots) against native arm64.

Remaining limitations:

- A CoreUtils-family function the table misses (not exported, a family
  reached only through a format string such as CoreUtils' `%V`, a va_list
  passed on the stack) is typed as printf: its `%a` pointer goes to an XMM
  register and later slots read one register off.
- CoreUtils conversions outside printf's set (`%m`, `%H`, `%N`, `%{...}`,
  `%v`) still make the typer give up, and every slot then goes to a GPR. A
  real `%f` in such a format prints a wrong value but cannot crash. CoreUtils'
  `%D`, `%O` and `%q` take no argument but are typed as one slot.

## Signal callback reentry during Objective-C enum initialization

The intermittent `tests/guest/uresume.sh` `alarmnx` SIGILL was a runtime
signal-reentrancy defect. Every untyped native-to-guest callback calls
`m27_objc_enum_args`, which lazily registers selectors with `pthread_once`.
A SIGALRM arriving during that first initialization ran a guest handler
that made another native-to-guest callback. That callback entered the same
unfinished `pthread_once` on the same thread.

A JIT diagnostic run with `M27_SIGRETURN_KERNEL=1` on the Apple Silicon
development host captured RIP `0x7ff80af03d4b`, resolving to
`libsystem_platform.dylib`'s `_os_once_gate_recursive_abort+0x17`, with
runtime depth 2, signal depth 2, signal nesting 1 and critical depth 0.
The stack contained both `m27_objc_enum_args` calls and the interrupted
outer `enum_init`. This was not the `ud2` after a failed `__sigreturn`.
The guest PC was the callback target (file VM address `0x1000015e0` in
that build), not an instruction fetched from an incorrectly located JIT
block. Temporary diagnostic instrumentation was removed after capture.

`m27_objc_enum_args` now surrounds the complete `pthread_once` call with
macOS27Tool's existing critical-section protocol. An arriving asynchronous guest
signal is deferred until `pthread_once` has published completion, then
redelivered by `m27_crit_leave`. Guarding only the initializer body would
leave a reentry window before `pthread_once` publishes completion. The
change applies to every caller of the enum bridge, independent of the
program, execution engine and signal-return route.

On 10 November 2026, unmodified `1d230dc` with `TEST_SWITCHES=1` failed
51 of 1,200 fresh processes, in two batches of 100 per route. Every captured
failure had the recursive-once callback stack, including the interpreter
failure. With the fix, all six routes passed 500/500, or 0 failures in
3,000 fresh processes. The native ARM64 reference passed 100/100 fresh
processes.

| Engine | User resume, before | Kernel resume, before | User resume, after | Kernel resume, after |
|---|---:|---:|---:|---:|
| JIT | 20/200 | 19/200 | 0/500 | 0/500 |
| Interpreter | 0/200 | 1/200 | 0/500 | 0/500 |
| AOT | 4/200 | 7/200 | 0/500 | 0/500 |

Additional unmodified-runtime controls used JIT with the same fixture:

| Control | User resume failures | Kernel resume failures |
|---|---:|---:|
| `M27_NO_CHAIN=1` | 1/100 | 1/100 |
| `M27_JIT_HELPERS_ONLY=1` | 0/100 | 0/100 |
| Both `39d42d1` and `09a3420` reverted in a scratch build | 0/100 | 0/100 |

The no-chain failures had the same recursive-once stack. Zero failures in
these smaller controls are timing observations, not evidence that the
controls fix the defect: the second unmodified JIT batch also passed
100/100 on each route after the first batch failed 39/200. The captured
once recursion and the interpreter failure identify a cause independent
of either optimization.

Each AOT build uses its own newly generated cache; the fixed build's
`--stats` check reported `aot_blocks=256 aot_rejected=0`. JIT and
interpreter runs use `M27_NO_AOT=1`. User and kernel routes set
`M27_SIGRETURN_USER=1` and `M27_SIGRETURN_KERNEL=1`, respectively.
Each guest process has a 60-second kill timeout; stdout and exit status
are compared with the native ARM64 `alarmnx` reference. The tests retain
their 100-microsecond timer and require at least 5,000 checked callbacks,
50 alarms and zero callback errors. No retries or relaxed expectations
are used.

`make check` passed: `make test`, `oracle-asan`, and the `TEST_SWITCHES`
guest harness (64 passed, 0 failed, 1 known failure in `guest/xinhab`,
8 expected skips, 73 scripts total). The complete `guest/uresume` script
passed, including its state, mask, nesting, exception, thread and
alternate-stack cases and signal-return counters. The gate's host fork
stress also passed 300/300 without hangs or errors; it does not resolve
the historical fork issue below.

The host was macOS 27.2 (26B123) on ARM64, running x86_64 macOS27Tool through
Rosetta. The captured recursive-once ordering is a runtime bug that also
applies on Intel; execution on an
Intel kernel remains necessary to confirm the fix there. Rosetta's
separate restriction on abandoning nested signal frames still applies,
as described in `src/signals.c`. This result does not establish that all
signal-handler paths are reentrant or change the concurrent fallback in
`m27_jit_locate`. Application and release-image acceptance remain separate.

## Concurrent label initialization and fork stress

The name table used by unlocked re-export readers was rebuilt whenever an
image refresh had not finished. Two startup binders could therefore
reallocate and unmap a table while the first binder still held its address.
Name initialization now publishes its own completion flag under the label
lock; image refresh completion does not govern the name table's lifetime.
The failures in `type_at` and `labels_at` occurred on parent worker threads
before the first fork, rather than in a child with an inherited mutex.

A test-only reader checkpoint forces this interleaving without relying on
scheduler timing. In 200 independent processes, reverting the initialization
guard causes 200 crashes; the fixed guard completes all 200 with no crash.
The gate runs both a passing control and the failing mutation. No thread-local
variables are introduced; the checkpoint is absent from production builds.

JIT-emission failures during fork involve writes to MAP_JIT pages reported
as read-only. A standalone two-writer executable, with no runtime linked,
reproduces the same SIGBUS/KERN_PROTECTION_FAILURE in 8 of 200 Rosetta runs
(300 forks per run); all 200 native arm64 control runs pass. This isolates a
platform failure independently of the runtime's bridge and translation tables.
The original full host stress workload passes 200/200 runs at 300 forks each;
the deterministic label-table control and mutation provide the stronger
regression check for that separate race. The Rosetta MAP_JIT/fork failure is
traced in "Rosetta, MAP_JIT and fork" above. Full validation passes unit tests,
the native and sanitizer oracles, and all 92 applicable guest/host checks;
one unrelated expected failure and three expected platform skips remain.

## Repeated per-call work on guest -> native calls

Every guest branch to a native address went through the same
classification again: `run_loop` asked whether the address was a trap,
guest code (`m27_image_for_code`: the last-image hint, then the range
snapshot), a native entry of a guest function (three thunk tables) or a
shared-cache stub or island (`m27_dsc_redirect`, which takes `dsc_lock` for
an address in the cache), and `native_step` looked the plan up again
(`m27_bridge_plan_for_call`). None of that depends on the call, only on the
address and on state that changes rarely. After the native function
returned, `m27_jit_run_block` probed the whole translation table for the
return address, which no guest `ret` puts in the thread's jump cache.

Now each thread keeps a direct-mapped table in its `m27_thread`
(`src/runtime.c`, native-target cache; 256 entries, 10 KB of the thread's
state mapping): branch address -> native target, the `x1` a redirected
`objc_msgSend` stub sets, and the plan. An entry is
used only while the process-wide generation `m27_ncache_gen` (`m27/macho.h`)
is the one its classification started in; image registration and release
and every plan-table insert or replacement (`tab_put`) increment it after the
change is visible. Traps, guest entries, cache addresses the redirect could
not resolve, macOS27Tool's own code and plans whose lookup still has side effects
(an ObjC probe plan with probes left, no plan) are never stored. Everything
after the plan still runs per call (selector recheck, interposer redirect,
REFUSED, counting with `M27_BRIDGE_STATS`/`M27_BRIDGE_CHECK`, Swift value
and witness hooks, the argument scan), so routes, diagnostics and counters
are unchanged. Also: the dispatcher reads and fills the thread's jump cache
for the block it enters; the argument scan answers "in no guest image" for
a register value with one range search instead of two lookups;
`m27_native_call` copies the usual 16 stack words with vector moves; the
ObjC enum-argument check skips its `pthread_once` critical section once
initialised.

Measured on the development host, where macOS27Tool itself runs under Rosetta
(ns per call, minimum of 7 interleaved runs of 10^6 calls each, before ->
after, JIT / AOT): EXACT unit-typed function 36.9 -> 26.2 / 36.6 -> 24.0;
TYPED narrow result 39.7 -> 26.8 / 39.1 -> 26.1; untyped (`strlen`)
65.0 -> 49.8 / 60.0 -> 49.2; `memcmp` 92.3 -> 73.1 / 90.1 -> 74.3;
`CFStringGetLength` 79.9 -> 69.9 / 79.5 -> 68.2; a function pointer from
`dlsym` 72.2 -> 62.0 / 71.1 -> 57.9; `objc_msgSend` to a native method
394 -> 378 / 405 -> 372 (native arm64: 1-3 ns). In `sample` profiles of
the `strlen` loop, `m27_image_for_code` fell from 8.9% to 1.9% of samples,
and `m27_bridge_plan_for_call` (2.2%), `m27_dsc_redirect` (0.8%), the
thunk-table lookups (2.3%) and `m27_is_guest_function` (6.4% with the
lookups it made) no longer appear. `tests/guest/nccache.sh` checks that a plan typed after five
threads cached the untyped one reaches all of them (it fails, 1000 of 1000
wrong results per thread, with the generation increment left out of
`tab_put`).

Remaining limitations:
- What is left per call is the JIT exit and re-entry, the exception guard,
  `m27_native_call`, and for every untyped or masked slot the argument scan,
  which reads memory the arguments point to and cannot be remembered by
  target. A native call stays about 20-25 times its native cost under
  Rosetta.
- `objc_msgSend` to a native method calls `class_getInstanceMethod` for the
  encoding on every message (about two thirds of its 380 ns here); its
  result is not cached, since a method list can change without a hook macOS27Tool
  sees.
- With `M27_BRIDGE_STATS` or `M27_BRIDGE_CHECK` each call still increments its
  plan's shared counter atomically, which threads calling one function
  contend on.
- Not measured on Intel hardware or with the target's interface units; the
  share each change has there is not established.

The inline FPCR write also mirrors `x87_rc_set`'s unchanged-control-word
check. It skips FLDCW when rounding is already correct: FLDCW is a waiting
x87 instruction and can deliver a pending unmasked native x87 exception,
where FNSTCW cannot. Nine focused state cases retain the pending invalid
flag and cover all four unchanged rounding modes with live/dead NZCV.
This Rosetta host preserves the flag but does not deliver the exception
even for FWAIT; actual Intel exception delivery remains untested.

## Saturating register shifts

The integer three-same decoder admitted SQSHL/UQSHL and SQRSHL/UQRSHL,
including their scalar forms, but the execution switch had no cases for them.
They now share signed-low-byte shift decoding and right-shift rounding with
SSHL/USHL, and check left-shift saturation before shifting. This handles
counts outside the lane width without undefined C shifts and preserves
sticky FPSR.QC. Eight unimplemented-encoding exceptions are removed.

On the same 200,000 native SIMD records, interpreter and JIT known-UNDEF
counts fall from 4,036 to 3,553, with no value or QC mismatch. The directed
native comparison covers all 44 arrangements, both distinct and aliased
shift operands, all 256 low-byte counts, eleven boundary patterns and clear
or preset FPSR (495,616 executions per engine). JIT, interpreter, helper-only
and AOT outputs agree with native arm64. The translated engines were run
under Rosetta; Intel execution and performance are not measured.

Validation also passes `make check`, including `make test`, the sanitizer
oracle and the guest/host manifest (92 passes, one expected failure and
three expected skips).
## Half-precision execution and exception coverage

The half-precision SIMD decoder covered only part of the vector arithmetic
set and did not dispatch scalar half SIMD forms. It now covers FMULX,
register and zero comparisons, absolute comparisons/difference, reciprocal
steps, pairwise arithmetic/extrema, integer conversions and rounding modes,
estimates, square root and fixed-point conversions through shared FP helpers.
Scalar writes clear inactive lanes. The indexed FP16 multiply/FMA execution
paths were already implemented; their stale exceptions are removed.

On identical 200,000 native SIMD records, interpreter and JIT known-UNDEF
counts fall from 4,036 to 3,629, with zero value or QC mismatch. A directed
comparison covers 312 half forms plus S/D FRECPX, all sixteen RMode/FZ/DN
settings, boundary patterns and clear/preset FPSR (813,888 executions per
engine). JIT, interpreter, helper-only and AOT match native arm64. The denormal
FRECPX cases also correct missing interpreter IDC under FZ: exponent selection
is unchanged, but FP unpacking must still report the flushed operand.

The oracle reports actual tolerated outcomes for every known exception, for
both engines. Its full gate includes a targeted sweep of 1,024 candidate
encodings per exception and fails if any entry records zero tolerated outcomes.
This removes 20 previously stale unimplemented entries and one stale leniency
entry, alongside newly implemented forms. A broad FCMEQ mask had also matched
unrelated scalar FP instructions, including BFCVT, which now has its own
execution path. Reserved-encoding execution behavior is otherwise unchanged.

The translated engines run under Rosetta; Intel behavior is not measured.
FZ16/AHP and alternate FP controls are outside this comparison.
## Saturating widening and rounding multiply-accumulate

The interpreter lacked execution cases for SQDMLAL/SQDMLSL/SQDMULL and
SQRDMLAH/SQRDMLSH, including indexed and scalar forms. Widening products now
saturate before accumulation, while rounding high-half accumulates retain the
combined product and accumulator until their single final saturation. Signed
128-bit intermediates cover the doubled minimum product and 64-bit accumulator
overflow. Source snapshots preserve register aliases and upper-half selection;
QC is cumulative and unused scalar destination bits are cleared.

On identical 200,000-record native SIMD input, interpreter and JIT known-UNDEF
counts fall from 4,036 to 2,362 with zero value or QC mismatches. A directed
native comparison covers 222 forms and operand layouts, fourteen boundary
patterns in each source and clear/preset FPSR (87,024 executions per engine).
JIT, interpreter, helper-only and AOT outputs agree. Translated execution was
under Rosetta; Intel execution and performance remain unmeasured.
## Complex floating-point instructions

FCADD and FCMLA had no interpreter execution path. Vector H/S/D FCADD and
FCMLA, and indexed H/S FCMLA, now select adjacent real/imaginary pairs,
apply each encoded rotation before floating-point NaN processing and use the
shared add or fused multiply-add semantics. Reserved sizes, indexed lane
ranges and Q combinations remain undefined. All source registers are read
before the destination is written.

On the same 200,000 native SIMD records, interpreter and JIT known-UNDEF
counts fall from 4,036 to 3,364 without a value or QC mismatch. Directed native
comparisons cover 114 arrangements, rotations, indexed pairs and aliases,
fifteen boundary patterns in each source, all sixteen RMode/FZ/DN settings
and clear/preset FPSR (820,800 executions per engine). JIT, interpreter,
helper-only and AOT outputs agree with native arm64. These use interpreter
helpers; inline translation and Intel performance are not measured. FZ16/AHP
behavior remains outside the existing interpreter contract and this comparison.

The full runtime check passes with these complex operations enabled: native
oracle, sanitizer oracle, unit tests and 92 guest/host checks; one existing
known failure and three platform skips remain.

### Remaining SIMD widening, dot, unary and reduction forms

Missing decoder groups rejected valid saturating unary operations, mixed-sign
integer dot/matrix products, half reductions, bounded FP rounding, half
widening fused arithmetic and BF16 arithmetic. They now use shared interpreter
semantics in every engine. Saturating arithmetic uses wide intermediates and
sets sticky QC; bounded rounding checks the rounded integer before raising
IXC, returning integer indefinite and IOC on invalid input. Half widening
preserves signaling NaNs until the fused operation chooses its result. BF16
narrowing rounds once to its own format. BF16 dots use integer arithmetic,
round-to-odd with infinity on overflow, mandatory flushing and default NaNs,
and leave cumulative exception flags untouched.

Native comparisons cover 141 unary/reduction/rounding forms (4,336,032
executions per engine), 45 integer dot/matrix forms (1,383,840), 183 widening
and narrowing forms (6,769,536), and 33 BF16 dot/matrix forms (2,441,472).
Interpreter, JIT, forced helpers and AOT agree on full output vectors and
FPSR, with aliases, exceptional operands, all four rounding modes, FZ, DN
and initially clear or sticky flags. Each group aborts as undefined on the
previous interpreter. These are Rosetta runtime comparisons against native
arm64 on one processor; Intel execution is unmeasured. FZ16, AHP, alternative
FP behavior and exception traps remain outside the supported environment.
The native processor does not retain FPCR.EBF; extended BF16 rounding is not
established by these comparisons.

On the same saved 200,000-record SIMD oracle corpus, these groups reduce
known-unimplemented records from 4,036 to 3,236, with zero value/QC
mismatches and zero interpreter IEEE-flag differences.


## Exact scalar JIT exception flags

Scalar SSE arithmetic under FZ can omit IDC for flushed inputs and add IXC
when A64 reports only UFC for a flushed result. Integer operand checks now
route denormals and potentially tiny arithmetic to the shared helper before
SSE changes any exception flag. Normal arithmetic remains inline: add/sub
exclude the low exponent range where cancellation can become tiny; mul/div
admit a bounded exponent interval, zeros and nonfinite operands; sqrt,
comparisons and widening reject subnormal inputs. Narrowing checks the
single-precision normal boundary. The checks do not depend on cached FPCR
controls, because native callees can change the shared MXCSR environment.

The saved 200,000-record block corpus has 4,833 JIT flag differences without
these checks: 4,776 missing IDC only, 55 extra IXC only and two with both.
All 15 differences in the saved SIMD corpus are missing IDC. Both corpora
now have zero interpreter or JIT value, QC or IEEE-flag differences. The
158-form scalar comparison includes every touched S/D form, zero comparisons,
admission boundaries, all sixteen RMode/FZ/DN settings and sticky flags;
JIT, interpreter, forced helpers and AOT match native arm64. The oracle now
fails on any IEEE-flag difference in every mode.

With all interpreter groups combined, the same SIMD corpus's 4,036
known-unimplemented records become zero; every one of its 34,309 native-ran
records matches in both engines. All 111,051 native-ran records in the
148,480-record targeted corpus also match, with zero flag differences. The
known-unimplemented table is empty. Nine reserved-encoding exceptions remain;
reserved execution behavior is outside this change. A deliberately stale
implemented-instruction exception makes the full exception audit fail. Linking
the strict checker with the previous JIT also fails on the 15 SIMD flag
differences, while the current JIT passes the same records.

Rosetta timings below are ns per instruction, minimum of seven interleaved
runs of one million eight-instruction loop iterations, with the same
interpreter on both sides. Native arm64 is a
control, not an Intel performance prediction. Loops retain the instruction's
dependency chain, so repeated multiply/divide can reach zero or infinity.

| Form | Before | After | Native ARM |
|---|---:|---:|---:|
| fadd s | 3.83 | 3.92 | 0.61 |
| fadd d | 3.84 | 3.92 | 0.61 |
| fsub s | 3.84 | 3.91 | 0.61 |
| fsub d | 3.82 | 3.91 | 0.61 |
| fmul s | 3.83 | 3.92 | 0.90 |
| fmul d | 3.83 | 3.92 | 0.89 |
| fdiv s | 4.71 | 4.78 | 2.32 |
| fdiv d | 5.24 | 5.29 | 2.89 |
| fsqrt s | 6.65 | 6.78 | 2.88 |
| fsqrt d | 7.55 | 7.53 | 3.68 |
| fcvt ds | 7.11 | 7.07 | 0.83 |
| fcvt sd | 35.02 | 34.77 | 0.87 |
| fcmp s | 1.03 | 1.12 | 0.14 |
| fcmp d | 0.95 | 1.12 | 0.14 |
| fcmp s0 | 1.01 | 0.99 | 0.14 |
| fcmp d0 | 0.95 | 1.01 | 0.14 |
| fcmpe s | 1.03 | 1.12 | 0.14 |
| fcmpe d | 0.95 | 1.11 | 0.14 |
| fcmpe s0 | 1.01 | 0.99 | 0.14 |
| fcmpe d0 | 0.95 | 1.04 | 0.14 |

Large finite products/quotients and cancellation near the normal/subnormal
boundary can use the slower helper even when a particular result would be
safe inline. Register comparisons add about 0.1–0.2 ns in these Rosetta loops;
other timings include host-load variation. Intel performance, FZ16/AHP,
alternative FP controls and exception traps remain unmeasured or unsupported.


Separate measurements keep every source operand fixed and normal, with a
distinct destination. They expose instruction throughput without a floating
point dependency chain or convergence to zero/infinity. Results match native
arm64 in every run. The same interpreter is used before and after; values are
ns per instruction, minimum of seven interleaved runs of eight million
instructions each.

| Form | Before | After | Native ARM |
|---|---:|---:|---:|
| fadd s | 0.43 | 0.80 | 0.07 |
| fadd d | 0.43 | 0.82 | 0.06 |
| fsub s | 0.44 | 0.80 | 0.07 |
| fsub d | 0.43 | 0.78 | 0.07 |
| fmul s | 0.41 | 1.05 | 0.07 |
| fmul d | 0.43 | 1.07 | 0.06 |
| fdiv s | 0.61 | 1.08 | 0.26 |
| fdiv d | 0.64 | 1.09 | 0.26 |
| fsqrt s | 0.68 | 0.68 | 0.54 |
| fsqrt d | 0.60 | 0.72 | 0.53 |
| fcvt ds | 6.76 | 6.67 | 0.07 |
| fcvt sd | 6.99 | 6.95 | 0.06 |
| fcmp s | 0.91 | 1.08 | 0.14 |
| fcmp d | 0.90 | 1.11 | 0.13 |
| fcmp s0 | 0.91 | 0.94 | 0.13 |
| fcmp d0 | 0.91 | 0.98 | 0.13 |
| fcmpe s | 0.89 | 1.09 | 0.13 |
| fcmpe d | 0.88 | 1.14 | 0.13 |
| fcmpe s0 | 0.88 | 0.98 | 0.14 |
| fcmpe d0 | 0.86 | 1.02 | 0.13 |

Independent arithmetic pays about 0.3–0.7 ns for the operand checks under
Rosetta; dependent arithmetic retains approximately its previous latency.
The finite normal cases remain inline. These timings describe a cost of exact
flags, not an Intel acceptance result.

The combined known-UNDEF counts per 200,000-record native oracle mode are:
dp 0 to 0, simd 4,036 to 0, mem 0 to 0, block 0 to 0 and fma 0 to 0.
Full validation passes `make check` from a clean checkout of the runtime:
unit tests, native and sanitizer oracles, and all 99 applicable guest/host
checks. The complete 103-entry manifest retains one unrelated expected
failure and three expected platform skips. Memory-footprint measurements
use MallocMaxMagazines=4 for native and translated processes at the existing
budgets; other checks use the default environment.


## Advanced SIMD reserved selector validation

The two-register miscellaneous, reduction, copy, immediate-shift, permute
and scalar indexed decoders accepted reserved scalar/vector sizes, U values
and opcode combinations. They now enforce the A64 allocation constraints:
scalar non-saturating integer operations require D lanes, vector D operations
require Q, vector-only operations have no scalar counterpart, and copy moves
validate destination widths and scalar DUP's opcode. Ignored INS imm4 low bits
and DUP-general imm5 high bits remain accepted. JIT/AOT already declined the
rejected forms; their descriptor helpers now return UNDEF consistently with
the interpreter. No inline emitter or generated table changes are needed.

The native `reserved` sweep covers all 30,016 non-register selector combinations
in the nine groups at FPCR=0, including ignored immediate bits. All 7,960 allocated
records match register values and FPSR; all 22,056 native SIGILL records return
UNDEF in interpreter and JIT. Before correction, 3,805 of those SIGILL records
executed in each engine. The sweep also exposes URECPE/URSQRTE .2S/.4S, which
the conservative x18 filter excluded because an opcode field equals 18.
Their shared helper now uses the existing nine-bit estimate calculation,
with no FP flags, and rejects non-S sizes. Guest comparisons check all 512
input buckets at both ends, upper clearing, and saturation regions.

Fixed-seed (0x97f984a) before/after counts per engine, written as
`m27-accepts (+known)`, on identical native records:

| Mode | Records | Before | After |
|---|---:|---:|---:|
| dp | 200,000 | 0 (+0) | 0 (+0) |
| simd | 200,000 | 0 (+1,971) | 0 (+0) |
| mem | 200,000 | 0 (+0) | 0 (+0) |
| block | 200,000 | 0 (+0) | 0 (+0) |
| fma | 200,000 | 0 (+0) | 0 (+0) |
| known | 9,216 | 0 (+1,893) | 0 (+0) |

The known sample's nine groups contributed 45, 196, 10, 279, 929, 72, 115,
109 and 138 tolerated executions respectively; each is now zero. The exception
table is empty, and a compile-time assertion rejects any new lenient entry.
The permanent sampled and exhaustive groups are independent of that table.
Architecture constraints were checked against Arm's A64 encoding tables and
instruction pseudocode (2026-03), including [copy ignored bits](https://www.scs.stanford.edu/~zyedidia/arm64/ins_advsimd_elt.html),
[scalar shifts](https://www.scs.stanford.edu/~zyedidia/arm64/sshr_advsimd.html)
and [the encoding index](https://www.scs.stanford.edu/~zyedidia/arm64/encodingindex.html).

Scope limits: selector exhaustion fixes source/destination register choices;
random modes supply additional register and operand coverage. The guest test
checks the runtime's existing undefined-instruction termination, which is
SIGABRT with a diagnostic, not delivery of guest SIGILL. SM3/SM4, SVE/SME,
feature advertisement and application acceptance are outside this validation.

Validation: `make -j8 check` passes (including `make test`, native/sanitizer
oracles and 103 passing guest/host checks, one expected failure and three
expected skips). The exhaustive regression fails against the original core;
a nonempty-exception mutation fails compilation at the new assertion.
A loaded AOT guest run reports 56 cached blocks and zero JIT blocks.

Development-host timings, ns/op, minimum of three interleaved runs of
200,000 iterations with 16 independent operations per iteration and native
result equality. These Rosetta measurements include loop overhead and
concurrent host load; they are informational, not Intel performance acceptance.
The complete translator object is byte-identical before/after.

| Valid neighboring form | Before | After |
|---|---:|---:|
| rev64_16b | 0.73 | 0.70 |
| abs_d | 23.32 | 23.28 |
| addv_16b | 2.39 | 2.20 |
| dup_4s | 0.44 | 0.41 |
| dup_s | 0.32 | 0.26 |
| shl_4s | 0.31 | 0.29 |
| sshr_d | 0.65 | 0.59 |
| zip1_16b | 0.41 | 0.38 |
| sqdmulh_h | 32.82 | 30.43 |

## Narrow results of private functions (`_ISProcessIsRoot`)

Apple's arm64 ABI has the callee extend a 1- or 2-byte result to 32 bits. x86_64 code only defines `al` or `ax`.
`narrowret_gen.inc` lists the imported functions whose result the bridge must extend, but its generator reads SDK
prototypes, so private frameworks are invisible to it. IconServices' `_ISProcessIsRoot` (25G342 x86_64h
0x7ff814ac9476) ends with `movl -0x14(%rbp),%eax; orb %cl,%al; andb $1,%al`, which leaves `SessionGetInfo`'s
attribute bits in bits 8-31. `iconservicesagent` calls it at 0x100004BEC and 0x100004D00, then tests `cbz w0`.

- Before the login session was initialized, the attribute bits were zero, so the answer was right. The first
  agent accepted secinitd at 11:22:46 (PC log boot-0804).
- From then on, every agent believed it was root and cancelled every peer: 7.7 M "Peer connection was rejected by
  the listener". Clients got "Failed to generate image … Code=4097", the Dock had no icons, and Finder re-requested
  the Trash icon about 640 times a second.

Fix: `src/narrowret_extra.inc`, a hand-maintained table in the generated format, which
`m27_narrowret_kind_for_name` consults after the generated one. `tests/host/narrowret.c` keeps both tables sorted
and disjoint. Add an entry only with evidence from disassembly: a dirty x86_64 result and an arm64 caller that
reads the full register.

### `_CPSEqualProcess` (Dock running dots disappearing)

CoreGraphics/SkyLight's `x86_64` `_CPSEqualProcess` returns a 1-byte `Boolean` in `al` and leaves the upper 24 bits of
`eax` dirty (observed live on `26B131` `m27pc`: unequal PSNs return `rax = 0x021dfff84a2ae900`, `al = 0x00`,
`w0 = 0x4a2ae900`; equal PSNs return `0x021dfff84a2ae901`). `Dock` (`arm64e`) calls `__CPSEqualProcess` in
`handleApplicationDeathNotification:time:data:asn:` (`0x10004e240`) and branches on `cbnz w0` (`0x10004e244`).
Whenever any unrelated process exited, `Dock` treated `_CPSEqualProcess == false` as true on the first running tile,
clearing one running indicator dot per process death left-to-right across the Dock. Added `{"__CPSEqualProcess", 'B'}`
to `src/narrowret_extra.inc`.


## WindowManager window-drag lag: per-update bridge overhead (0.5.23–0.5.25)

Symptom: on `m27pc` (RX 580, 26B131), dragging any window was sluggish. `WindowManager` (`arm64e`, translated)
held one core at 100% and produced 17.2 Core Animation commits/s, against a 75 Hz display. The GPU stayed at 0–1%.

Root cause, from a spindump of the original runtime (273 main-thread samples during a drag): the time was m27's
own bridging overhead, not translated code (under 1%) and not the framework work WindowManager asked for (17%).
m27's own code took 62%, and native work it ran for itself took another 21%. Two code paths were the avoidable part:

1. **Swift value walk re-deriving type facts** (`src/swiftvalue.c` `certified_patches` → `collect_patches` →
   `collect`, which reaches `src/swiftvalue/Enum.c` `enum_cases` and `src/swiftvalue/Common.c`
   `resilient_string_enum`). This was **57.5%** of the original main-thread samples (157/273), the majority of
   per-update time. The walk runs on every Swift value crossing the bridge: `m27_swift_witness_native` (55
   samples), `m27_swift_borrow_to_native` (50) and `m27_swift_native_result_to_guest` (36), plus the
   `swift_dynamicCast` hooks. **33.3%** (91 samples) of the main thread was spent inside it in
   `swift_getTypeByMangledName`, re-resolving every enum payload's mangled name on each visit. Those facts depend
   only on the type metadata, which is never freed. Fix: compute them once per type in a lock-free memo
   (`src/swiftvalue/TypeMemo.h`). Unresolved names and the loaded-image check are never memoized (0.5.24 closed a
   case where a transient "no" was).
2. **Symbol-cache eviction** (`src/runtime.c` `native_swift_symbol`, asked on every guest call into native code).
   This was a secondary cost, hidden behind (1) in the original profile. Once (1) was fixed (0.5.24 profile,
   300 samples), it was 6% (18 samples in `dladdr`/`findClosestDefinedSymbol`). The direct-mapped memo indexed by `pc >> 2` aliased functions 16 KB apart, so
   commits that call across many frameworks kept evicting entries and re-running `dladdr`, a dyld symbol-table
   scan (`findClosestDefinedSymbol`). Fix: a hashed 4-way set-associative table.

Measured on `m27pc` (dtrace count of `CA::Transaction::commit()` during a 5 s drag, same boot conditions, caches
rebuilt): 17.2 → 32–34 commits/s, 64–68 → 32–38 ms CPU per commit. In the post-fix profile (300 samples), `swift_getTypeByMangledName` and `dyld` are at 0, and the
value walk is down from 57.5% to 34%. The remaining overhead is per-argument checks in `prepare_arg_in`
(about 16%: `heap_guest_block`, `m27_image_for_addr`) and Swift witness conversion in `m27_swift_witness_native`
(about 17%).

## Weather / WeatherMenu SIGSEGV: native callee reads past the 16-word stack copy (0.5.33)

Symptom: Weather and WeatherMenu died within seconds of launch on m27pc (26B131).
- `M27_CRASH_TRACE` reported `fault sig=11 addr=0` on a native thread.
- The crash report showed `__swift_memcpy16_8` called from WeatherKit (x86_64, cache offset 0x14049b), reached through
  `m27_native_call` from translated code.

Cause:
- Disassembled from the PC's shared cache: the WeatherKit function at 0x140140 reads its SysV stack arguments up to
  `[rbp+0xb0]` (slot 20). At 0x14048e it loads slot 18 (`[rbp+0xa0]`) as the source of a value-witness copy.
- `native_call` called it with `m27_native_invoke(pc, c, 16)`. That copies x6/x7 into slots 0-1 and 16 guest stack
  words into slots 2-17, so slots 18-20 held whatever the native stack held before.

Fix:
- `M27_NATIVE_STACK_WORDS` (`include/m27/runtime.h`) is now 24, so slots 0-25 are filled.
- `bridge_x86_64.S`'s unrolled copy now handles 24 words, using xmm0-11, which are caller-saved.
- The guest stack top has the thread-state block mapped above it, so reading 64 more bytes past the guest sp cannot
  fault.
- Callees with more than 26 SysV stack slots still need a signature (`M27_KIND_SITEPACK`).

Check: `guest/stackargs` calls a 26-argument native C function (`sh_wide26`).

## imagent abort: IMDPersistenceAgent rejects it (-67050), stale codeid carrier path

Symptom:
- `imagent` aborted with an Objective-C exception on m27pc about nine times in two days.
- The crashing call sends `fetchEncodedChatRecordsWithQueryRequest:completionHandler:` (IMDPersistence +0x16a875) to
  a synchronous XPC proxy. That proxy has already failed: "Received error for synchronous proxy to persistence agent".
- IMDPersistenceAgent logged "(XPCSupport) Code validity check error: -67050" and "Rejecting connection attempt from
  client" about 6,200 times in 3 hours. Messages' clients must satisfy `identifier "com.apple.imagent" and anchor
  apple` (the agent's `_AllowedClients`).

Cause:
- The `golden-gate-userspace` shared cache on the PC was built before the hao -> m27 rename (6cddf6e7). Its codeid
  carrier, the `SecCodeCheckValidity` / `SecStaticCodeCheckValidity` hook in Security, therefore reads
  `/usr/lib/hao/{stub,native}-identities`. `/usr/lib/hao` does not exist, so every m27 stub failed its requirement.
- `m27_codeid_decide` from this tree (built into a probe that reads `/usr/lib/m27`) accepts the same stub.

Fix on m27pc (2026-12-05):
- Created `/usr/lib/hao/` on the system volume, with hard links to `/usr/lib/m27/stub-identities` and
  `native-identities`, then blessed and rebooted.
- The x86_64 static check of the `imagent` stub now passes. In the first 7 minutes after the reboot IMDPersistenceAgent
  logged 3 rejections, against about 35 a minute before; which clients those 3 came from was not checked. No
  `imagent` crash report so far.

Repo follow-up: rebuild the `golden_gate_userspace` cache artifact from this tree so the carrier reads `/usr/lib/m27`,
then remove the `/usr/lib/hao` links.

## searchpartyuseragent: duplicate SPDelegatedShareImportContext (guest SPMirrorEntities vs native SPOwner) — open

Symptom: about 8 crash reports in 2 days, usually within minutes of boot.
- SIGSEGV at address 0x10 in translated code, inside an NSXPC exported-object callback.
- At startup libobjc logs: `Class SPDelegatedShareImportContext is implemented in both
  .../SPOwner.framework/.../SPOwner (0x7ff9…) and ?? (0x1aca…)`.

Findings (m27pc, 26B131, M27_VERBOSE=2):
- The native dlopen of `SPMirrorEntities.framework` fails: it isn't in the x86_64 shared cache. `try_candidate`
  (runtime.c) falls back to the arm64e guest copy.
- That guest copy registers a class of the same name as one the native x86_64 SPOwner already provides, so libobjc
  holds two classes with possibly different layouts.
- Nothing in m27 unifies guest and native classes of the same name.
- Not yet proven that the duplicate causes the crash: the faulting guest pc was not captured. Next step: get an
  `M27_CRASH_TRACE` record from a boot-time crash, set via `launchctl setenv` before the agent starts.

## sharingd SIGSEGV in SFProcessCanShareURL: the aggspi row had the token before the URL (0.6.18, lock and test 0.6.19)

Files in Finder showed a Share menu with items missing; sharingd crashed five times in 25 s (2026-12-08 17:43, m27pc,
26B131). Every report faults in Sharing's `SFProcessCanShareURL`, reached from libm27 `m27_sysv_call`, at
`0x000001f500000210`: words 0 and 1 of an audit token (0x210, uid 501) used as an object pointer.

- The real prototype is `BOOL SFProcessCanShareURL(NSURL *, audit_token_t)`. The x86_64 slice sends `isFileURL` to rdi
  and reads the 32-byte token at `0x10(%rbp)`; the arm64e slice keeps the URL in x0 and loads the token by reference
  from x1 (`ldp q0, q1, [x1]`).
- The generated row was `"B" AUDIT_TOKEN "^v"`: the token first, then a pointer. The x86 guest's URL in rdi therefore
  went to the host as the second argument and the token's first words arrived as x0, the URL.
- `src/aggspi_gen.inc` gains the corrected row `"B^v" AUDIT_TOKEN` and `generated.lock` its new sha256; the export id,
  OS build and cache UUID are those of the 26B131 export (as for the NodeClientContext row).
- `guest/aggspi6` gains `sf-share`: a native stand-in with the real name and prototype prints the URL and the eight
  token words. With the old row, JIT, `--interp` and AOT crash (the same fault as sharingd); with the new row all three
  print what native arm64 prints.
- The remaining AUDIT_TOKEN rows in aggspi were not re-typed here.

## A fatal fault's report prints the guest call chain (0.6.20)

AirDrop receive still crashes sharingd on m27pc (26B131) after the SFProcessCanShareURL fix: crash A (20:58:09, pid
2620) is a SIGSEGV in objc_msgSend under swift_unknownObjectRetain, called from guest `sharingd+0x1ca8a8`; crash B
(pid 2410) is objc_retain(NULL) under tuple_initializeWithCopy reached through `m27_swift_witness_native`, from guest
`sharingd+0x1cff58`. The fault line names only the innermost guest lr. For crash A that is a String logging helper
(`0x1001ca798`) with 947 callers in sharingd, so the code that built the bad String cannot be found from it.

- `fault_diag` (runtime.c) now also walks the guest's frame chain from x29: `[x29]` is the caller's x29, `[x29+8]`
  its lr. Up to 24 frames print as `  guest #N <addr> (<image>+<off>, file vmaddr <vmaddr>)`, PAC bits stripped.
  Each read goes through `mach_vm_read_overwrite` (`diag_read`), so a corrupt guest stack ends the walk instead of
  faulting the handler; frames must be 16-byte aligned and grow upward.
- The register line adds x20 (Swift self/context), x29 and sp to x0..x7.
- The chain is part of every fatal fault report (fault_diag already runs for each one); nothing changes for a
  process that does not crash.
- `guest/guestbt`: a fault in native strlen three guest frames deep (main -> a -> b -> c). JIT, `--interp` and
  AOT print the chain b, a, main, checked against the functions' file vmaddrs.
- The two sharingd crashes are not fixed by this; the next crash report from the PC names their callers.

## The fault report and the Swift value survey dump the bytes behind a value (0.6.21)

With the 0.6.20 guest chain, the sharingd AirDrop receive crash (issue #22, 2026-12-09 07:05:55) resolves to
`sharingd+0x3b804c` in `0x1003b7ab0`, which logs the ASK request through
`DefaultStringInterpolation.appendInterpolation<T: CustomStringConvertible>(_: T?)` with T =
`Sharing.SFAirDrop.TransferType` (17 bytes: a String payload in bytes 0-15, the case tag in byte 16, nil = tag 0xff).
A probe that builds every valid `TransferType?` (nil, and the payload case with a native, small, immortal and two
bridged Strings) prints what native prints under JIT and `--interp`, so the layout is not the cause; the value
sharingd passes holds a String the probe does not build (3 ms before the crash the survey reports a String "native
code would misread" whose object word is <= 2). Neither the survey line nor the crash showed the bytes.

- The fault report prints the 32 bytes behind guest x0 and x1 (`  [x0] <addr>: w0 w1 w2 w3`) when they are readable
  (`diag_read`); for a call into a native generic these are the value and its metadata.
- A survey report that refuses or passes a value prints up to 64 bytes of it and, when it differs, the walked type
  (`  value <addr> (<n> bytes): ...`, `  walked type=... metadata=...`), each word read with
  `mach_vm_read_overwrite`.
- `guest/guestbt` checks that an unreadable x0 (the bad pointer) is not dumped and that the chain still prints.

## The Swift call map was never bound to a call plan (0.6.28)

The App Store crashed with `swift_retain(0x2)` when opening an app's page (2026-12-09, reproduced with private data on for
`com.m27` in the unified log, as the App Store is sandboxed): `App Store+0x27db84` in `0x10027bb1c` calls native
`AppStoreKit.ProductTopLockup.expandedOfferTitles.getter`, which returns `(title: String?, subtitle: String?)?` in four
registers. Its nil is String's second extra inhabitant: words `0 2 0 0` on x86_64 and `0 1 0 0` on arm64e (String's
inhabitant k is k on arm64e and 2k on x86_64, as for `Error??` in 0.6.24). The guest tests `x1 == 1` for nil, so it takes
the 2 for a String's object and retains it.

`swiftcall_gen.inc` lists this getter (SWIFTCALL_GETTER, SWIFTWALK_CONVERT, the PC's AppStoreKit UUID) and
`m27_swiftcall_after` converts such a result, but `m27_plan.swiftcall`, which `native_call` reads, was never assigned:
`m27_swiftcall_bind` had no caller in the plan builder, so no listed function was ever converted.

- `make_plan` binds `p->swiftcall = m27_swiftcall_bind(native)` for Swift functions (`p->swiftfn`), once per plan.
- `host/swiftvalue` walks `(String?, String?)?` and `String??` values: the native nil of `(String?, String?)?` is one patch,
  `(nil, nil)` two and `("Get", nil)` one (a `String?` nil inside the tuple is a site of its own).
- Verified (2026-12-09) from a space-free worktree: `host/swiftvalue`, `guest/swiftcallee`, `guest/guestbt`, `guest/faultstack`,
  `guest/aggspi6` and `make aot bridgetest forktest jitlocktest async-contract-test legacy-dyld-test` pass. `make test` from the
  working tree whose path holds a space fails `aot`/`bridgetest`/`forktest` link and AOT paths, with or without this change, and
  `test_jit_vector` takes ~277 s on the M3 Max against its 240 s alarm.

## A borrowed value that is not bitwise-takable is lent as a converted copy (0.6.33)

Freeform aborted with "lent value needs conversion and cannot be borrowed as a copy" for `Freeform.CRLBoardEntity`
(120 B, value witness flags `0x3130007`: not bitwise-takable, not bitwise-borrowable, not inline, not POD), lent by guest
code to a native generic function (`genres_lend`). `m27_swift_borrow_to_native` refused every value that is not
bitwise-takable, because its converted copy is made with `memcpy`, which is not a valid way to *move* such a value.

A borrowed (guaranteed) argument is not moved: the callee may only read it, copy out of it (through the value's own
witnesses, reading the words), and must not take, assign or destroy it. So the copy is never owned by anyone; it is
freed with `free` after the call and the original keeps the only ownership. `genres_lend` therefore calls
`m27_swift_borrow_shared_to_native` for every parameter that is not `GENRES_INOUT`; an `inout` value keeps the refusal,
and so does an initializer's argument (0.6.34): Swift passes those owned, so the callee may take the copy.

Limit: address-sensitive storage (an ObjC `weak` reference's side-table registration) is not re-registered for the
copy. A callee that loads such a reference reads the same object pointer (the words are the same), which is right for
the call's duration; one that compares the value's address with the original sees a different address (inferred
harmless: Swift does not expose a borrowed value's address).

## A merged store at an odd offset is split, not refused (0.6.37)

Reminders' call of native `ListInfo.init` (27 parameters) stores two constant Bools as one `sturh w,[sp,#0x11]`. The
packed-stack-argument scan refused every store not aligned to its own width, so the call fell back to a word copy, which
shifted every later argument by a slot: the callee's 7th stack slot read 0 and it faulted. A store is now refused for
misalignment only when it is not one the merged-store split handles (a store wider than the callee's reads at that slot);
the split places each piece at its read width. Test: `guest/sitepack pairodd`.
