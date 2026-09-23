// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Subsystem: native Aster Scudo platform services.
// Owns no heap or descriptors. Mutex state has acquire/release publication;
// atomic_wait compares/registers in the kernel and may block without other
// adapter locks. Entropy is complete or fatal; no weak-seed fallback exists.
// Fatal reporting uses only the native scalar terminal path. Optional text,
// environment options and RSS queries are deliberately unavailable.
#include "platform.h"
#if SCUDO_ASTER
#include "common.h"
#include "mutex.h"
#include <aster/atomic_wait.h>
#include <aster/runtime.h>
#include <aster/syscall.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>
namespace scudo {
void NORETURN die() { aster_runtime_abort(0x53430001U); }
const char *getEnv(const char *) { return nullptr; }
void outputRaw(const char *) {}
void setAbortMessage(const char *) {}
u64 getResidentPages(uptr, uptr) { return 0; }
u32 getNumberOfCPUs() { return 0; }
u32 getThreadID() {
  // No libc-to-libpthread dependency. Aster's x86_64 syscall preserves all
  // registers except RAX, RCX and R11; memory is clobbered at the ABI boundary.
  long Result;
  __asm__ volatile("syscall" : "=a"(Result) : "a"(SYS_CURRENT_THREAD)
                   : "rcx", "r11", "memory");
  if (Result <= 0 || static_cast<unsigned long>(Result) > UINT32_MAX) die();
  return static_cast<u32>(Result);
}
bool getRandom(void *Buffer, uptr Length, bool) {
  if (Length > MaxRandomLength || (Length && !Buffer) ||
      getentropy(Buffer, Length) != 0)
    aster_runtime_abort(0x53430002U);
  return true;
}
u64 getMonotonicTime() {
  timespec T = {};
  if (clock_gettime(CLOCK_MONOTONIC, &T) != 0 || T.tv_sec < 0 ||
      T.tv_nsec < 0 || T.tv_nsec >= 1000000000 ||
      static_cast<u64>(T.tv_sec) > (UINT64_MAX - static_cast<u64>(T.tv_nsec)) / 1000000000)
    die();
  return static_cast<u64>(T.tv_sec) * 1000000000 + static_cast<u64>(T.tv_nsec);
}
u64 getMonotonicTimeFast() { return getMonotonicTime(); }
bool HybridMutex::tryLock() {
  return atomic_compare_exchange_strong(&M, 0U, 1U, memory_order_acquire) == 0;
}
void HybridMutex::lockSlow() {
  u32 Value = atomic_compare_exchange_strong(&M, 0U, 1U,
                                             memory_order_acquire);
  if (Value == 0U) return;
  if (Value != 2U) Value = atomic_exchange(&M, 2U, memory_order_acquire);
  while (Value != 0U) {
    int Error = atomic_wait(&M, 2U, sizeof(M), 0);
    if (Error != 0 && Error != EINTR && Error != EAGAIN) die();
    Value = atomic_exchange(&M, 2U, memory_order_acquire);
  }
}
void HybridMutex::unlock() {
  // Preserve the upstream three-state transition. A contended owner changes
  // Sleeping (2) to Locked (1) before publishing Unlocked (0), so a barging
  // tryLock cannot make the pending wake look like an uncontended unlock.
  u32 Previous = atomic_fetch_sub(&M, 1U, memory_order_release);
  if (Previous == 0 || Previous > 2) die();
  if (Previous != 1U) {
    atomic_store(&M, 0U, memory_order_release);
    if (atomic_wake(&M, 1U) != 0) die();
  }
}
void HybridMutex::assertHeldImpl() {
  if (atomic_load(&M, memory_order_relaxed) == 0) die();
}
static_assert(sizeof(atomic_u32) == 4 && alignof(atomic_u32) >= 4, "wait ABI");
} // namespace scudo
#endif
