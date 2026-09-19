// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Subsystem: Aster Scudo virtual-memory handles and legacy bridges.
// Caller owns and serializes each handle. Validate before crossing the native
// VM ABI, retain ownership until successful unmap, and never replace an owned
// reservation through an unmap/map gap. All VM calls can block; no adapter lock
// is held here. Kernel exclusion supplies discard atomicity, not these handles.
// Only ENOMEM is recoverable with MAP_ALLOWNOMEM. Optional release may defer
// busy pager work; release-and-zero must establish zero semantics or terminate.
#include "platform.h"
#if SCUDO_ASTER
#include "mem_map_aster.h"
#include "aster.h"
#include <aster/vm.h>
#include <errno.h>
#include <sys/mman.h>
namespace scudo {
static void checkRange(uptr Addr, uptr Size) {
  if (!Size || !isAligned(Addr, SCUDO_PAGE_SIZE) ||
      !isAligned(Size, SCUDO_PAGE_SIZE) || Size > UINTPTR_MAX - Addr) die();
}
static void checkOwned(uptr Base, uptr Capacity, uptr Addr, uptr Size) {
  checkRange(Base, Capacity);
  checkRange(Addr, Size);
  if (!Base || Addr < Base || Addr - Base > Capacity ||
      Size > Capacity - (Addr - Base)) die();
}
static void checkFlags(uptr Flags) {
  if (Flags & ~(MAP_ALLOWNOMEM | MAP_NOACCESS | MAP_RESIZABLE)) die();
}
static int protection(uptr Flags) {
  return (Flags & MAP_NOACCESS) ? PROT_NONE : PROT_READ | PROT_WRITE;
}
static bool protect(uptr Addr, uptr Size, uptr Flags) {
  checkRange(Addr, Size);
  checkFlags(Flags);
  if (mprotect(reinterpret_cast<void *>(Addr), Size, protection(Flags)) == 0)
    return true;
  if ((Flags & MAP_ALLOWNOMEM) && errno == ENOMEM) return false;
  die();
}
bool MemMapAster::mapImpl(uptr Addr, uptr Size, const char *, uptr Flags) {
  checkRange(Addr, Size);
  checkFlags(Flags);
  if (Base) die();
  void *P = mmap(reinterpret_cast<void *>(Addr), Size, protection(Flags),
                 MAP_PRIVATE | MAP_ANON, -1, 0);
  if (P == MAP_FAILED) {
    if ((Flags & MAP_ALLOWNOMEM) && errno == ENOMEM) return false;
    die();
  }
  if (!P) die();
  checkRange(reinterpret_cast<uptr>(P), Size);
  Base = reinterpret_cast<uptr>(P);
  Capacity = Size;
  return true;
}
void MemMapAster::unmapImpl(uptr Addr, uptr Size) {
  checkOwned(Base, Capacity, Addr, Size);
  if (Addr != Base && Addr - Base + Size != Capacity) die();
  if (munmap(reinterpret_cast<void *>(Addr), Size) != 0) die();
  Capacity -= Size;
  Base = Capacity == 0 ? 0 : (Addr == Base ? Base + Size : Base);
}
bool MemMapAster::remapImpl(uptr Addr, uptr Size, const char *, uptr Flags) {
  checkOwned(Base, Capacity, Addr, Size);
  return protect(Addr, Size, Flags);
}
void MemMapAster::setMemoryPermissionImpl(uptr Addr, uptr Size, uptr Flags) {
  checkOwned(Base, Capacity, Addr, Size);
  if (!protect(Addr, Size, Flags)) die();
}
void MemMapAster::releasePagesToOSImpl(uptr Addr, uptr Size) {
  checkOwned(Base, Capacity, Addr, Size);
  if (aster_vm_discard(reinterpret_cast<void *>(Addr), Size) != 0 && errno != EBUSY)
    die();
}
void MemMapAster::releaseAndZeroPagesToOSImpl(uptr Addr, uptr Size) {
  checkOwned(Base, Capacity, Addr, Size);
  if (aster_vm_discard(reinterpret_cast<void *>(Addr), Size) != 0) die();
}
bool ReservedMemoryAster::createImpl(uptr Addr, uptr Size, const char *Name, uptr Flags) {
  if (Base) die();
  MemMapAster M;
  if (!M.map(Addr, Size, Name, Flags | MAP_NOACCESS)) return false;
  Base = M.getBase();
  Capacity = M.getCapacity();
  return true;
}
void ReservedMemoryAster::releaseImpl() {
  MemMapAster M(Base, Capacity);
  M.unmap();
  Base = Capacity = 0;
}
ReservedMemoryAster::MemMapT ReservedMemoryAster::dispatchImpl(uptr Addr, uptr Size) {
  checkOwned(Base, Capacity, Addr, Size);
  return MemMapT(Addr, Size);
}
// Legacy map with nonzero Addr means commitment, not a fresh arbitrary map.
// A descriptor is required so that the owned range can be validated.
void *map(void *Addr, uptr Size, const char *Name, uptr Flags, MapPlatformData *Data) {
  if (Addr && !(Flags & MAP_NOACCESS)) {
    if (!Data) die();
    MemMapAster M(Data->Base, Data->Capacity);
    return M.remap(reinterpret_cast<uptr>(Addr), Size, Name, Flags) ? Addr : nullptr;
  }
  MemMapAster M;
  if (!M.map(reinterpret_cast<uptr>(Addr), Size, Name, Flags)) return nullptr;
  if (Data) *Data = {M.getBase(), M.getCapacity()};
  return reinterpret_cast<void *>(M.getBase());
}
void unmap(void *Addr, uptr Size, uptr Flags, MapPlatformData *) {
  if (Flags & ~UNMAP_ALL) die();
  MemMapAster M(reinterpret_cast<uptr>(Addr), Size);
  M.unmap();
}
void setMemoryPermission(uptr Addr, uptr Size, uptr Flags, MapPlatformData *) {
  if (!protect(Addr, Size, Flags)) die();
}
void releasePagesToOS(uptr Base, uptr Offset, uptr Size, MapPlatformData *) {
  if (Offset > UINTPTR_MAX - Base) die();
  checkRange(Base + Offset, Size);
  if (aster_vm_discard(reinterpret_cast<void *>(Base + Offset), Size) != 0 && errno != EBUSY)
    die();
}
} // namespace scudo
#endif
