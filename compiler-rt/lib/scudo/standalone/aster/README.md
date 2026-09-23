# Experimental native Aster Scudo construction

This explicit profile builds standalone Scudo for x86_64-unknown-aster. It is
not included by the normal runtime build and does not replace libc malloc.

```sh
cmake -S compiler-rt/lib/scudo/standalone/aster -B build/scudo \
  -DASTER_SCUDO_BUILD=ON -DASTER_SCUDO_BUILD_TESTS=ON \
  -DCMAKE_CXX_COMPILER=/absolute/path/to/aster/clang++ \
  -DCMAKE_SYSROOT=/absolute/path/to/aster/sysroot
cmake --build build/scudo --parallel 4
```

The sysroot must provide the qualified VM discard, atomic wait/wake, entropy,
scalar runtime-abort contracts, CRT, libc and initial-exec TLS loader support.
The platform and allocator contention tests need libpthread. No sanitizer, C++ runtime
or unwinder is introduced. Configuration without explicit opt-in fails.

Four archives separate the core and seven prefixed test entrypoints, each in
PIC and non-PIC form. The test DSO exports only `aster_scudo_*` and imports libc.
Pointers must remain in their originating allocator domain. One constant
initialized allocator uses shared TSD (eight maximum slots, four initially). The
Aster policy keeps the default 44 primary size classes and guards while using
256 MiB regions, 2 MiB groups, 256 KiB primary map increments and a 32-entry,
512 KiB secondary cache. Its compiled-only options enable a 256 KiB global and
64 KiB per-TSD quarantine for chunks through 2 KiB, return null on exhaustion
and release to the OS every five seconds. Environment and weak option hooks
cannot override this policy. The allocator and capacity fixtures verify these
geometry and option values before exercising their behavioral gates.

Aster currently requires the large code model, initial-exec TLS and fixed-base
executables. The test DSO is linked directly with LLD at a zero base because
the pinned driver applies its executable linker script to shared links too.
The dynamic probes require the driver's `/lib/ld-aster-x86_64.so.1` alias.
These probes do not establish late-dlopen support.

VM handles are caller-serialized, page-aligned contiguous ranges. Reservation
dispatch must be disjoint; there is no implicit destructor or reference count.
Commit changes permissions on retained mappings. Only ENOMEM is recoverable
with MAP_ALLOWNOMEM. Ordinary discard may defer EBUSY; release-and-zero fails
closed on any error. Unsupported tagging/precommit flags fail closed.

Entropy is complete or fatal, including calls beyond the 256-byte limit.
Runtime abort reasons are 0x53430001 for contract/corruption failure and
0x53430002 for entropy failure. The fatal reporting constructor terminates
before formatting or reading corrupt chunk storage. Optional textual reports,
RSS sampling, environment options and weak default-option hooks are disabled;
CPU-count zero selects upstream's bounded fallback. No allocator atfork hooks
are installed. Fork with a live Scudo allocator is not yet supported here.

`tests/platform.cpp` substitutes only selected adapter backends to test error
boundaries, then exercises real VM operations and wait/wake contention. It checks
four mapping cleanup cycles, 56 contained fatal cases, 256/257-byte entropy
bounds, 8,000 serialized counter updates and a separate 200-operation VM peer.
`tests/link.cpp` checks bootstrap allocation in static and shared external users.
Run these only in dedicated test images, never as production init.

Qualification and artifact hashes are maintained by Aster in
`docs/security/qualifications/scudo-platform-2026-09-19.md`. This scope excludes
allocator corruption/pressure qualification, libc provider selection, allocator
fork hooks, production enablement and BM10 hardware validation.

The allocator fixture requires the 256-VMA Aster kernel contract. It adds an explicit `aster_scudo_release_to_os` test hook.
It runs four cold child lifetimes, concurrent first use and cross-thread frees,
calloc zero/overflow, realloc growth/shrink/failure preservation, alignment,
forced-release cache plateau, VMA exhaustion/recovery and contained double-free,
misalignment, header-corruption and secondary-guard cases. PID 1 never initializes
Scudo before fork; this does not establish allocator fork-hook support. The
controller polls child completion to demonstrate unrelated progress. See Aster's
`docs/security/qualifications/scudo-allocator-2026-09-19.md` for exact limits.

`tests/capacity.cpp` requires the 256-VMA kernel. It tests fork/COW with a full
native table before any Scudo initialization, then four allocator pressure
cycles with all 44 primary classes, 32 cacheable 256 KiB secondary blocks and
four touched 8 MiB blocks. It reaches the exact VMA ceiling, checks ENOMEM and
realloc preservation, releases capacity, verifies recovery and checks retained
VMA/object/page counts plateau. The parent polls child completion for progress.
See Aster's `docs/security/qualifications/scudo-vma-capacity-2026-09-19.md`.
