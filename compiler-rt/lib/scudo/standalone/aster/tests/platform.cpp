// Native adapter contract fixture; test images only. Backend substitutions
// compile the production adapter unchanged and preserve real syscalls except
// at the selected failure boundary. Child processes contain fatal cases.
#include "mem_map.h"
#include "mutex.h"
#include <aster/atomic_wait.h>
#include <aster/vm.h>
#include <aster/sysctl.h>
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
// The native umbrella header collides with Scudo's private aster.h.
extern "C" int __sysctl(const int *, unsigned int, void *, size_t *, const void *, size_t);
using namespace scudo;
static int MapError, ProtectError, DiscardError, UnmapError, EntropyError, WaitError;
static bool ReleaseOnWait;
static unsigned WaitCalls;
extern "C" void *scudo_test_mmap(void *P, size_t N, int Prot, int Flags, int Fd, off_t Off) {
  if (MapError) { errno = MapError; return MAP_FAILED; }
  return mmap(P, N, Prot, Flags, Fd, Off);
}
extern "C" int scudo_test_mprotect(void *P, size_t N, int Prot) {
  if (ProtectError) { errno = ProtectError; return -1; }
  return mprotect(P, N, Prot);
}
extern "C" int scudo_test_munmap(void *P, size_t N) {
  if (UnmapError) { errno = UnmapError; return -1; }
  return munmap(P, N);
}
extern "C" int scudo_test_discard(void *P, size_t N) {
  if (DiscardError) { errno = DiscardError; return -1; }
  return aster_vm_discard(P, N);
}
extern "C" int scudo_test_entropy(void *P, size_t N) {
  if (EntropyError) { errno = EntropyError; return -1; }
  return getentropy(P, N);
}
extern "C" int scudo_test_wait(const volatile void *P, uint64_t V, unsigned N, uint64_t T) {
  __atomic_fetch_add(&WaitCalls, 1U, __ATOMIC_RELAXED);
  if (ReleaseOnWait) {
    __atomic_store_n(static_cast<volatile uint32_t *>(const_cast<volatile void *>(P)), 0U, __ATOMIC_RELEASE);
    return WaitError;
  }
  if (WaitError) return WaitError;
  return atomic_wait(P, V, N, T);
}
#define TEST(X) do { if (!(X)) return __LINE__ % 100 + 1; } while (0)
static HybridMutex Mutex;
static unsigned Counter;
static void *worker(void *) {
  for (unsigned I = 0; I < 2000; ++I) {
    ScopedLock L(Mutex);
    ++Counter;
    if ((I % 100) == 0) usleep(1000); // Force real wait/wake contention.
  }
  return nullptr;
}
static bool resources(uint32_t Out[2]) {
  const int Keys[] = {VM_MEMSTAT_VM_ANON_OBJECTS, VM_MEMSTAT_VM_ANON_RESIDENT_PAGES};
  for (unsigned I = 0; I < 2; ++I) {
    int Mib[] = {CTL_VM, VM_MEMSTAT, Keys[I]};
    size_t Size = sizeof Out[I];
    if (__sysctl(Mib, 3, Out + I, &Size, nullptr, 0) || Size != sizeof Out[I]) return false;
  }
  return true;
}
static void guard(int) { _exit(0); }
static void death(unsigned Mode) {
  MemMapT M;
  if (Mode == 0) { MapError = EINVAL; M.map(0, 4096, nullptr, MAP_ALLOWNOMEM); }
  if (Mode == 1) { M.map(0, 4096, nullptr, MAP_MEMTAG); }
  if (Mode == 2) { M.map(0, 4096, nullptr, MAP_PRECOMMIT); }
  M.map(0, 3 * 4096, nullptr);
  if (Mode == 3) M.unmap(M.getBase() + 4096, 4096);
  if (Mode == 4) M.remap(M.getBase(), UINTPTR_MAX, nullptr);
  if (Mode == 5) { ProtectError = EINVAL; M.remap(M.getBase(), 4096, nullptr, MAP_ALLOWNOMEM); }
  if (Mode == 6) { DiscardError = EBUSY; M.releaseAndZeroPagesToOS(M.getBase(), 4096); }
  if (Mode == 7) { UnmapError = EIO; M.unmap(); }
  if (Mode == 8) { EntropyError = EAGAIN; unsigned char B; getRandom(&B, 1); }
  if (Mode == 9) { WaitError = EINVAL; HybridMutex L; L.lock(); L.lock(); }
  if (Mode == 10) { unsigned char B[257]; getRandom(B, sizeof B); }
  if (Mode == 11) M.remap(M.getBase() + 1, 4096, nullptr);
  if (Mode == 12) M.remap(M.getBase(), 0, nullptr);
  if (Mode == 13) M.remap(UINTPTR_MAX - 4095, 8192, nullptr);
  _exit(50);
}
int main() {
  const auto Start = getMonotonicTime();
  uint32_t Baseline[2], After[2];
  // Count mapping ownership without fork's legitimate stack-COW changes.
  for (unsigned Cycle = 0; Cycle < 4; ++Cycle) {
    TEST(resources(Baseline));
    MemMapT M; TEST(M.map(0, 5 * 4096, nullptr));
    *reinterpret_cast<volatile unsigned char *>(M.getBase()) = 91;
    M.releaseAndZeroPagesToOS(M.getBase(), M.getCapacity());
    M.unmap();
    TEST(resources(After) && After[0] == Baseline[0] && After[1] == Baseline[1]);
  }
  for (unsigned Cycle = 0; Cycle < 4; ++Cycle) {
    ReservedMemoryT R;
    TEST(R.create(0, 5 * 4096, nullptr));
    MemMapT M = R.dispatch(R.getBase(), R.getCapacity());
    TEST(M.remap(M.getBase(), M.getCapacity(), nullptr));
    auto *B = reinterpret_cast<volatile unsigned char *>(M.getBase());
    B[0] = 91;
    M.setMemoryPermission(M.getBase(), 4096, MAP_NOACCESS);
    pid_t Guard = fork(); TEST(Guard >= 0);
    if (!Guard) { signal(SIGSEGV, guard); (void)*B; _exit(51); }
    int Status; TEST(waitpid(Guard, &Status, 0) == Guard && Status == 0);
    M.setMemoryPermission(M.getBase(), 4096, 0);
    TEST(B[0] == 91);
    DiscardError = EBUSY; M.releasePagesToOS(M.getBase(), 4096); TEST(B[0] == 91); DiscardError = 0;
    M.releaseAndZeroPagesToOS(M.getBase(), 4096); TEST(B[0] == 0);
    uptr OldBase = M.getBase();
    ProtectError = ENOMEM; TEST(!M.remap(OldBase, 4096, nullptr, MAP_ALLOWNOMEM)); ProtectError = 0;
    TEST(M.getBase() == OldBase && M.getCapacity() == 5 * 4096);
    M.unmap(OldBase, 4096); TEST(M.getBase() == OldBase + 4096);
    M.unmap(M.getBase() + 3 * 4096, 4096); TEST(M.getCapacity() == 3 * 4096);
    M.unmap(); TEST(!M.isAllocated()); // R's ownership was dispatched in full.
    MemMapT Failed; MapError = ENOMEM;
    TEST(!Failed.map(0, 4096, nullptr, MAP_ALLOWNOMEM) && !Failed.isAllocated()); MapError = 0;
    for (unsigned Mode = 0; Mode < 14; ++Mode) {
      pid_t Child = fork(); TEST(Child >= 0);
      if (!Child) death(Mode);
      TEST(waitpid(Child, &Status, 0) == Child && WIFEXITED(Status) && WEXITSTATUS(Status) == 127);
    }
  }
  const int Errors[] = {EINTR, EAGAIN};
  for (int Error : Errors) {
    HybridMutex M; M.lock(); ReleaseOnWait = true; WaitError = Error;
    M.lock(); M.unlock(); ReleaseOnWait = false; WaitError = 0;
  }
  pid_t Peer = fork(); TEST(Peer >= 0);
  if (!Peer) {
    for (unsigned I = 0; I < 200; ++I) {
      void *P = mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
      if (P == MAP_FAILED) _exit(52);
      *static_cast<volatile unsigned char *>(P) = 1;
      if (munmap(P, 4096)) _exit(53);
      usleep(1000);
    }
    _exit(0);
  }
  pthread_t Threads[4];
  for (auto &T : Threads) TEST(pthread_create(&T, nullptr, worker, nullptr) == 0);
  for (auto T : Threads) TEST(pthread_join(T, nullptr) == 0);
  TEST(Counter == 8000 && WaitCalls > 2);
  int PeerStatus; TEST(waitpid(Peer, &PeerStatus, 0) == Peer && PeerStatus == 0);
  TEST(getRandom(nullptr, 0));
  unsigned char Random[256]; TEST(getRandom(Random, sizeof Random));
  auto Before = getMonotonicTime();
  TEST(getThreadID() != 0 && getMonotonicTimeFast() >= Before);
  TEST(getEnv("SCUDO_OPTIONS") == nullptr && getNumberOfCPUs() == 0 && getResidentPages(0, 0) == 0);
  int Fd = open("/dev/klog", O_WRONLY); TEST(Fd >= 0);
  char Timing[128];
  int Length = snprintf(Timing, sizeof Timing, "scudo-platform: ticks=%llu cleanup_cycles=4 peer_ops=200 counter=%u",
    static_cast<unsigned long long>((getMonotonicTime() - Start) / 10000000), Counter);
  TEST(Length > 0 && static_cast<size_t>(Length) < sizeof Timing);
  TEST(write(Fd, Timing, Length) == Length);
  const char Msg[] = "scudo-platform: PASS";
  TEST(write(Fd, Msg, sizeof Msg - 1) == sizeof Msg - 1);
  close(Fd);
  return 0;
}
