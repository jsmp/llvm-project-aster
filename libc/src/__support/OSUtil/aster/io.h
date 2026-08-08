//===------------- Aster implementation of IO utils -------------*- C++ -*-===//

#ifndef LLVM_LIBC_SRC___SUPPORT_OSUTIL_ASTER_IO_H
#define LLVM_LIBC_SRC___SUPPORT_OSUTIL_ASTER_IO_H

#include "src/__support/CPP/string_view.h"
#include "src/__support/macros/config.h"

#include <unistd.h>

namespace LIBC_NAMESPACE_DECL {

LIBC_INLINE void write_to_stderr(cpp::string_view msg) {
  const char *data = msg.data();
  size_t remaining = msg.size();
  while (remaining != 0) {
    ssize_t written = ::write(2, data, remaining);
    if (written <= 0)
      return;
    data += written;
    remaining -= static_cast<size_t>(written);
  }
}

} // namespace LIBC_NAMESPACE_DECL

#endif
