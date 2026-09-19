// Subsystem: isolated Scudo mapping-capacity and bounded-memory-pressure probe.
// Dedicated image only; no additional authority. Parent owns child collection
// and never initializes Scudo before fork. Child owns bounded allocation arrays
// and mappings; each cycle frees them. Waits block in native thread context.
// Runtime classes/guards/caches are unchanged. No live Scudo state crosses fork.
#include "entrypoints.h"
#include "allocator_config.h"
#include "chunk.h"
#include <aster/sysctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern "C" int __sysctl(const int *, unsigned, void *, size_t *, const void *, size_t);
#define TEST(X) do { if (!(X)) return __LINE__ % 100 + 1; } while (0)
static constexpr unsigned VmaLimit = 256;
static bool snapshot(unsigned Out[3]) {
  int Mib[] = {CTL_VM, VM_PROC_VMMAP, getpid()}; size_t N = 0;
  if (__sysctl(Mib, 3, nullptr, &N, nullptr, 0)) return false;
  Out[0] = N / sizeof(vmmap_info);
  const int Keys[] = {VM_MEMSTAT_VM_ANON_OBJECTS, VM_MEMSTAT_VM_ANON_RESIDENT_PAGES};
  for (unsigned I = 0; I < 2; ++I) {
    Mib[1] = VM_MEMSTAT; Mib[2] = Keys[I]; N = sizeof Out[I + 1];
    if (__sysctl(Mib, 3, Out + I + 1, &N, nullptr, 0) || N != sizeof Out[I + 1]) return false;
  }
  return true;
}
static int fullTableFork() {
  void *Mappings[VmaLimit]; unsigned Count = 0;
  for (; Count < VmaLimit; ++Count) {
    Mappings[Count] = mmap(nullptr, 4096, Count % 2 ? PROT_NONE : PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANON, -1, 0);
    if (Mappings[Count] == MAP_FAILED) break;
    if (!(Count % 2)) *static_cast<volatile unsigned char *>(Mappings[Count]) = 0x51;
  }
  TEST(Count > 0 && Count < VmaLimit && errno == ENOMEM);
  unsigned Full[3]; TEST(snapshot(Full) && Full[0] == VmaLimit);
  // No Scudo state exists yet. Exercise the largest native fork scratch/index
  // path and COW ownership independently of future allocator fork hooks.
  pid_t Child = fork(); TEST(Child >= 0);
  if (!Child) {
    for (unsigned I = 0; I < Count; I += 2)
      if (*static_cast<volatile unsigned char *>(Mappings[I]) != 0x51) _exit(90);
    *static_cast<volatile unsigned char *>(Mappings[0]) = 0x61;
    _exit(0);
  }
  int Status; TEST(waitpid(Child, &Status, 0) == Child && WIFEXITED(Status) && WEXITSTATUS(Status) == 0);
  TEST(*static_cast<volatile unsigned char *>(Mappings[0]) == 0x51);
  while (Count) TEST(munmap(Mappings[--Count], 4096) == 0);
  return 0;
}

static int capacity() {
  using Map = scudo::Config::Primary::SizeClassMap;
  unsigned Retained[4][3];
  int Fd = open("/dev/klog", O_WRONLY); TEST(Fd >= 0);
  for (unsigned Cycle = 0; Cycle < 4; ++Cycle) {
    void *Primary[Map::NumClasses] = {}, *Secondary[32], *Large[4], *Mappings[VmaLimit];
    for (unsigned I = 1; I < Map::NumClasses; ++I) {
      size_t N = Map::getSizeByClassId(I) - scudo::Chunk::getHeaderSize();
      Primary[I] = aster_scudo_malloc(N); TEST(Primary[I]); memset(Primary[I], 0x53, N);
    }
    for (auto &P : Secondary) { P = aster_scudo_malloc(256 * 1024); TEST(P); memset(P, 0x37, 256 * 1024); }
    for (auto &P : Large) { P = aster_scudo_malloc(8 * 1024 * 1024); TEST(P); memset(P, 0x79, 8 * 1024 * 1024); }
    unsigned Peak[3]; TEST(snapshot(Peak));
    unsigned Count = 0;
    for (; Count < VmaLimit; ++Count) {
      Mappings[Count] = mmap(nullptr, 4096, Count % 2 ? PROT_NONE : PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANON, -1, 0);
      if (Mappings[Count] == MAP_FAILED) break;
    }
    TEST(Count > 0 && Count < VmaLimit && errno == ENOMEM);
    unsigned Full[3]; TEST(snapshot(Full) && Full[0] == VmaLimit);
    errno = 0; TEST(!aster_scudo_malloc(4 * 1024 * 1024) && errno == ENOMEM);
    errno = 0; TEST(!aster_scudo_realloc(Large[0], 16 * 1024 * 1024) && errno == ENOMEM);
    for (auto P : Large) {
      auto *B = static_cast<unsigned char *>(P);
      for (size_t I = 0; I < 8 * 1024 * 1024; I += 4096) TEST(B[I] == 0x79);
    }
    while (Count) TEST(munmap(Mappings[--Count], 4096) == 0);
    void *Recovered = aster_scudo_malloc(4 * 1024 * 1024); TEST(Recovered); aster_scudo_free(Recovered);
    for (auto P : Large) aster_scudo_free(P);
    for (auto P : Secondary) aster_scudo_free(P);
    for (unsigned I = 1; I < Map::NumClasses; ++I) aster_scudo_free(Primary[I]);
    aster_scudo_release_to_os(); TEST(snapshot(Retained[Cycle]));
    char Msg[192]; int N = snprintf(Msg, sizeof Msg,
      "scudo-capacity: cycle=%u classes=%u peak_vmas=%u full_vmas=%u retained_vmas=%u objects=%u pages=%u",
      Cycle, static_cast<unsigned>(Map::NumClasses - 1), Peak[0], Full[0], Retained[Cycle][0], Retained[Cycle][1], Retained[Cycle][2]);
    TEST(N > 0 && static_cast<size_t>(N) < sizeof Msg && write(Fd, Msg, N) == N);
  }
  for (unsigned I = 0; I < 3; ++I) TEST(Retained[2][I] == Retained[3][I]);
  close(Fd); return 0;
}
int main() {
  timespec Before, After; TEST(clock_gettime(CLOCK_MONOTONIC, &Before) == 0);
  TEST(fullTableFork() == 0);
  pid_t Child = fork(); TEST(Child >= 0); if (!Child) _exit(capacity());
  unsigned Progress = 0; int Status;
  for (;;) {
    pid_t P = waitpid(Child, &Status, WNOHANG); TEST(P >= 0);
    if (P == Child) break;
    ++Progress; usleep(1000);
  }
  TEST(WIFEXITED(Status) && WEXITSTATUS(Status) == 0 && Progress > 0);
  TEST(clock_gettime(CLOCK_MONOTONIC, &After) == 0);
  long long Ticks = (After.tv_sec - Before.tv_sec) * 100 + (After.tv_nsec - Before.tv_nsec) / 10000000;
  int Fd = open("/dev/klog", O_WRONLY); TEST(Fd >= 0);
  char Msg[128]; int N = snprintf(Msg, sizeof Msg, "scudo-capacity: ticks=%lld peer_ops=%u", Ticks, Progress);
  TEST(N > 0 && static_cast<size_t>(N) < sizeof Msg && write(Fd, Msg, N) == N);
  const char Done[] = "scudo-capacity: PASS"; TEST(write(Fd, Done, sizeof Done - 1) == sizeof Done - 1);
  close(Fd); return 0;
}
