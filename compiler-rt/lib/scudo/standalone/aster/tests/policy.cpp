#include "flags.h"

extern "C" __attribute__((visibility("default"))) bool
aster_scudo_test_policy() {
  const auto *Flags = scudo::getFlags();
  return Flags->quarantine_size_kb == 256 &&
         Flags->thread_local_quarantine_size_kb == 64 &&
         Flags->quarantine_max_chunk_size == 2048 && Flags->may_return_null &&
         Flags->release_to_os_interval_ms == 5000 &&
         Flags->delete_size_mismatch && !Flags->dealloc_type_mismatch &&
         !Flags->zero_contents && !Flags->pattern_fill_contents;
}
