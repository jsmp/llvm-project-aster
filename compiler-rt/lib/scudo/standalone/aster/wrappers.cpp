// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Subsystem: isolated Aster Scudo allocation entrypoints.
// One constant-initialized allocator per linked test image; pointers must never
// cross to libc malloc/free. These are test entrypoints, not libc providers or
// atfork registrations. Scudo-specific fork coordination is a later milestone.
#include "allocator_config.h"
#include "wrappers_c_checks.h"
#include "entrypoints.h"
namespace {
SCUDO_REQUIRE_CONSTANT_INITIALIZATION scudo::Allocator<scudo::Config> Allocator;
}
extern "C" {
void *aster_scudo_malloc(size_t Size) {
  return scudo::setErrnoOnNull(Allocator.allocate(Size, scudo::Chunk::Origin::Malloc, 16));
}
void aster_scudo_free(void *P) { Allocator.deallocate(P, scudo::Chunk::Origin::Malloc); }
void *aster_scudo_calloc(size_t Count, size_t Size) {
  scudo::uptr Total;
  if (scudo::checkForCallocOverflow(Count, Size, &Total)) { errno = ENOMEM; return nullptr; }
  return scudo::setErrnoOnNull(Allocator.allocate(Total, scudo::Chunk::Origin::Malloc, 16, true));
}
void *aster_scudo_realloc(void *P, size_t Size) {
  if (!P) return aster_scudo_malloc(Size);
  if (!Size) { aster_scudo_free(P); return nullptr; }
  return scudo::setErrnoOnNull(Allocator.reallocate(P, Size, 16));
}
void *aster_scudo_aligned_alloc(size_t Alignment, size_t Size) {
  if (scudo::checkAlignedAllocAlignmentAndSize(Alignment, Size)) { errno = EINVAL; return nullptr; }
  return scudo::setErrnoOnNull(Allocator.allocate(Size, scudo::Chunk::Origin::Memalign, Alignment));
}
void aster_scudo_release_to_os() { Allocator.releaseToOS(scudo::ReleaseToOS::ForceAll); }
size_t aster_scudo_malloc_usable_size(void *P) { return Allocator.getUsableSize(P); }
}
