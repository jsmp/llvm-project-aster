//===------------ Aster implementation of an exit function ------*- C++ -*-===//

#include "src/__support/OSUtil/exit.h"
#include "src/__support/macros/config.h"

#include <unistd.h>

namespace LIBC_NAMESPACE_DECL {
namespace internal {

[[noreturn]] void exit(int status) { _exit(status); }

} // namespace internal
} // namespace LIBC_NAMESPACE_DECL
