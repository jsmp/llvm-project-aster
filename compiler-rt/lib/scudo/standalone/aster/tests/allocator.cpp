// Isolated allocator contract/containment fixture; dedicated images only.
// PID 1 never initializes Scudo: every fork precedes first allocator use in
// its child, so this test does not depend on the future allocator fork hooks.
// Workers transfer live blocks to the joining thread; only that owner frees.
// Deliberate invalid accesses are confined to fatal-case child processes.
#include "entrypoints.h"
#include "allocator_config.h"
#include "chunk.h"
#include <aster/sysctl.h>
#include <sys/mman.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern "C" int __sysctl(const int *, unsigned int, void *, size_t *, const void *, size_t);
extern "C" bool aster_scudo_test_policy();
#define TEST(X) do { if (!(X)) return __LINE__ % 100 + 1; } while (0)
static_assert(scudo::Config::Primary::RegionSizeLog == 28U);
static_assert(scudo::Config::Primary::GroupSizeLog == 21U);
static_assert(scudo::Config::Primary::MapSizeIncrement == 256U * 1024U);
static_assert(scudo::Config::Secondary::Cache::EntriesArraySize == 32U);
static_assert(scudo::Config::Secondary::Cache::DefaultMaxEntriesCount == 32U);
static_assert(scudo::Config::Secondary::Cache::DefaultMaxEntrySize ==
              512U * 1024U);
static_assert(!scudo::Config::MaySupportMemoryTagging);
static unsigned Ready, Start, PressureMappings;
static void *Blocks[4][64];
static void *worker(void *Arg) {
  auto Id = reinterpret_cast<uintptr_t>(Arg);
  __atomic_fetch_add(&Ready, 1U, __ATOMIC_RELEASE);
  while (!__atomic_load_n(&Start, __ATOMIC_ACQUIRE)) usleep(1000);
  for (unsigned I = 0; I < 64; ++I) {
    size_t N = 1 + I * 31;
    auto *P = static_cast<unsigned char *>(aster_scudo_malloc(N));
    if (!P) return reinterpret_cast<void *>(1);
    memset(P, static_cast<int>(Id + 1), N);
    Blocks[Id][I] = P;
  }
  return nullptr;
}
static bool resources(uint32_t Out[2]) {
  const int Keys[] = {VM_MEMSTAT_VM_ANON_OBJECTS, VM_MEMSTAT_VM_ANON_RESIDENT_PAGES};
  for (unsigned I = 0; I < 2; ++I) {
    int Mib[] = {CTL_VM, VM_MEMSTAT, Keys[I]}; size_t N = sizeof Out[I];
    if (__sysctl(Mib, 3, Out + I, &N, nullptr, 0) || N != sizeof Out[I]) return false;
  }
  return true;
}
static int pressure() {
  void *Held[256]; unsigned Count = 0;
  auto *Canary = static_cast<unsigned char *>(aster_scudo_malloc(32)); TEST(Canary);
  memset(Canary, 0x61, 32);
  // Alternating permissions prohibit coalescing, reaching the documented
  // process ceiling (256 VMAs including existing executable/allocator areas).
  for (; Count < 256; ++Count) {
    Held[Count] = mmap(nullptr, 4096, Count % 2 ? PROT_NONE : PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANON, -1, 0);
    if (Held[Count] == MAP_FAILED) break;
  }
  TEST(Count > 0 && Count < 256 && errno == ENOMEM);
  PressureMappings = Count;
  errno = 0; TEST(!aster_scudo_malloc(4 * 1024 * 1024) && errno == ENOMEM);
  errno = 0; TEST(!aster_scudo_realloc(Canary, 4 * 1024 * 1024) && errno == ENOMEM);
  for (unsigned I = 0; I < 32; ++I) TEST(Canary[I] == 0x61);
  while (Count) TEST(munmap(Held[--Count], 4096) == 0);
  void *P = aster_scudo_malloc(4 * 1024 * 1024); TEST(P);
  aster_scudo_free(P); aster_scudo_free(Canary);
  return 0;
}
static int valid() {
  // Force concurrent first use before the main thread touches the allocator.
  pthread_t Threads[4];
  for (uintptr_t I = 0; I < 4; ++I)
    TEST(pthread_create(&Threads[I], nullptr, worker, reinterpret_cast<void *>(I)) == 0);
  while (__atomic_load_n(&Ready, __ATOMIC_ACQUIRE) != 4) usleep(1000);
  __atomic_store_n(&Start, 1U, __ATOMIC_RELEASE);
  for (auto T : Threads) { void *Result; TEST(pthread_join(T, &Result) == 0 && !Result); }
  TEST(aster_scudo_test_policy());
  for (unsigned I = 0; I < 4; ++I) for (unsigned J = 0; J < 64; ++J) {
    auto *P = static_cast<unsigned char *>(Blocks[I][J]);
    for (size_t K = 0; K < 1 + J * 31; ++K) TEST(P[K] == I + 1);
    aster_scudo_free(P);
  }
  aster_scudo_free(nullptr);
  const size_t Sizes[] = {0, 1, 15, 16, 17, 255, 256, 4095, 4096, 65536, 131072, 2 * 1024 * 1024};
  for (size_t N : Sizes) {
    auto *P = static_cast<unsigned char *>(aster_scudo_calloc(1, N));
    TEST(P && !(reinterpret_cast<uintptr_t>(P) & 15));
    TEST(aster_scudo_malloc_usable_size(P) >= N);
    for (size_t I = 0; I < N; ++I) TEST(P[I] == 0);
    memset(P, 0x53, N);
    auto *Q = static_cast<unsigned char *>(aster_scudo_realloc(P, N + 8192));
    TEST(Q);
    for (size_t I = 0; I < N; ++I) TEST(Q[I] == 0x53);
    P = static_cast<unsigned char *>(aster_scudo_realloc(Q, 1)); TEST(P);
    if (N) TEST(P[0] == 0x53);
    errno = 0;
    TEST(!aster_scudo_realloc(P, SIZE_MAX) && errno == ENOMEM);
    if (N) TEST(P[0] == 0x53); // A failed realloc retains its input ownership.
    aster_scudo_free(P);
  }
  errno = 0; TEST(!aster_scudo_calloc(SIZE_MAX, 2) && errno == ENOMEM);
  errno = 0; TEST(!aster_scudo_malloc(SIZE_MAX) && errno == ENOMEM);
  const size_t Alignments[] = {16, 64, 4096, 65536};
  for (size_t A : Alignments) {
    void *P = aster_scudo_aligned_alloc(A, A * 2);
    TEST(P && !(reinterpret_cast<uintptr_t>(P) & (A - 1)));
    memset(P, 0x42, A * 2); aster_scudo_free(P);
  }
  errno = 0; TEST(!aster_scudo_aligned_alloc(0, 16) && errno == EINVAL);
  errno = 0; TEST(!aster_scudo_aligned_alloc(24, 48) && errno == EINVAL);
  errno = 0; TEST(!aster_scudo_aligned_alloc(64, 65) && errno == EINVAL);
  void *P = aster_scudo_realloc(nullptr, 32); TEST(P);
  TEST(!aster_scudo_realloc(P, 0));
  uint32_t Counts[4][2];
  for (unsigned Cycle = 0; Cycle < 4; ++Cycle) {
    void *Batch[32];
    for (auto &B : Batch) {
      B = aster_scudo_calloc(1, 65536); TEST(B);
      for (size_t I = 0; I < 65536; ++I) TEST(static_cast<unsigned char *>(B)[I] == 0);
      memset(B, 0x39, 65536);
    }
    for (auto B : Batch) aster_scudo_free(B);
    aster_scudo_release_to_os();
    TEST(resources(Counts[Cycle]));
  }
  TEST(Counts[2][0] == Counts[3][0] && Counts[2][1] == Counts[3][1]);
  TEST(pressure() == 0);
  int Fd = open("/dev/klog", O_WRONLY); TEST(Fd >= 0);
  char Msg[160]; int N = snprintf(Msg, sizeof Msg,
      "scudo-allocator: plateau_objects=%u plateau_pages=%u pressure_maps=%u",
      Counts[3][0], Counts[3][1], PressureMappings);
  TEST(N > 0 && static_cast<size_t>(N) < sizeof Msg && write(Fd, Msg, N) == N);
  close(Fd);
  return 0;
}
static void guard(int) { _exit(0); }
static void invalid(unsigned Mode) {
  auto *P = static_cast<unsigned char *>(aster_scudo_malloc(Mode == 3 ? 2 * 1024 * 1024 : 64));
  if (!P) _exit(90);
  if (Mode == 0) { aster_scudo_free(P); aster_scudo_free(P); }
  if (Mode == 1) aster_scudo_free(P + 1);
  if (Mode == 2) {
    auto *Header = reinterpret_cast<volatile unsigned char *>(reinterpret_cast<uintptr_t>(P) - scudo::Chunk::getHeaderSize());
    *Header ^= 1; aster_scudo_free(P);
  }
  if (Mode == 3) {
    signal(SIGSEGV, guard);
    size_t N = aster_scudo_malloc_usable_size(P);
    *reinterpret_cast<volatile unsigned char *>(reinterpret_cast<uintptr_t>(P) + N) = 1;
  }
  _exit(91);
}
int main() {
  timespec Before, After; TEST(clock_gettime(CLOCK_MONOTONIC, &Before) == 0);
  unsigned Progress = 0;
  for (unsigned Cycle = 0; Cycle < 4; ++Cycle) {
    for (unsigned Mode = 0; Mode < 5; ++Mode) {
      pid_t P = fork(); TEST(P >= 0);
      if (!P) { if (!Mode) _exit(valid()); invalid(Mode - 1); }
      int Status;
      for (;;) {
        pid_t Collected = waitpid(P, &Status, WNOHANG);
        TEST(Collected >= 0);
        if (Collected == P) break;
        ++Progress; usleep(1000); // Independent controller progress, no VM noise.
      }
      int Expected = Mode >= 1 && Mode <= 3 ? 127 : 0;
      TEST(WIFEXITED(Status) && WEXITSTATUS(Status) == Expected);
    }
  }
  TEST(Progress > 0);
  TEST(clock_gettime(CLOCK_MONOTONIC, &After) == 0);
  long long Ticks = (After.tv_sec - Before.tv_sec) * 100 + (After.tv_nsec - Before.tv_nsec) / 10000000;
  int Fd = open("/dev/klog", O_WRONLY); TEST(Fd >= 0);
  char Msg[128]; int N = snprintf(Msg, sizeof Msg, "scudo-allocator: ticks=%lld cycles=4 cross_thread_frees=1024 peer_ops=%u", Ticks, Progress);
  TEST(N > 0 && static_cast<size_t>(N) < sizeof Msg && write(Fd, Msg, N) == N);
  const char Done[] = "scudo-allocator: PASS";
  TEST(write(Fd, Done, sizeof Done - 1) == sizeof Done - 1); close(Fd);
  return 0;
}
