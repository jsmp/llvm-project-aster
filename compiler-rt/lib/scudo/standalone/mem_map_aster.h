// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef SCUDO_MEM_MAP_ASTER_H_
#define SCUDO_MEM_MAP_ASTER_H_
#include "platform.h"
#if SCUDO_ASTER
#include "mem_map_base.h"
namespace scudo {
// Handles describe contiguous owned ranges. Dispatched ranges are disjoint by
// caller contract, as for other Scudo platforms; no destructor implicitly unmaps.
class MemMapAster final : public MemMapBase<MemMapAster> {
public:
  constexpr MemMapAster() = default;
  MemMapAster(uptr Base, uptr Capacity) : Base(Base), Capacity(Capacity) {}
  bool mapImpl(uptr Addr, uptr Size, const char *Name, uptr Flags);
  void unmapImpl(uptr Addr, uptr Size);
  bool remapImpl(uptr Addr, uptr Size, const char *Name, uptr Flags);
  void setMemoryPermissionImpl(uptr Addr, uptr Size, uptr Flags);
  void releasePagesToOSImpl(uptr Addr, uptr Size);
  void releaseAndZeroPagesToOSImpl(uptr Addr, uptr Size);
  uptr getBaseImpl() { return Base; }
  uptr getCapacityImpl() { return Capacity; }
private:
  uptr Base = 0;
  uptr Capacity = 0;
};
class ReservedMemoryAster final
    : public ReservedMemory<ReservedMemoryAster, MemMapAster> {
public:
  bool createImpl(uptr Addr, uptr Size, const char *Name, uptr Flags);
  void releaseImpl();
  MemMapT dispatchImpl(uptr Addr, uptr Size);
  uptr getBaseImpl() { return Base; }
  uptr getCapacityImpl() { return Capacity; }
private:
  uptr Base = 0;
  uptr Capacity = 0;
};
}
#endif
#endif
