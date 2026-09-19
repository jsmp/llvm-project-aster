// Isolated allocator construction/link/boot probe, not allocator qualification.
#include "entrypoints.h"
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
int main() {
  auto *P = static_cast<unsigned char *>(aster_scudo_calloc(16, 16));
  if (!P || (reinterpret_cast<uintptr_t>(P) & 15)) return 1;
  for (unsigned I = 0; I < 256; ++I) { if (P[I]) return 2; P[I] = 0x53; }
  P = static_cast<unsigned char *>(aster_scudo_realloc(P, 512));
  if (!P) return 3;
  for (unsigned I = 0; I < 256; ++I) if (P[I] != 0x53) return 4;
  if (aster_scudo_malloc_usable_size(P) < 512) return 5;
  aster_scudo_free(P);
  void *A = aster_scudo_aligned_alloc(4096, 8192);
  if (!A || (reinterpret_cast<uintptr_t>(A) & 4095)) return 6;
  aster_scudo_free(A);
  int Fd = open("/dev/klog", O_WRONLY); if (Fd < 0) return 7;
  const char Msg[] = "scudo-link: PASS";
  if (write(Fd, Msg, sizeof Msg - 1) != sizeof Msg - 1) return 8;
  close(Fd);
  return 0;
}
