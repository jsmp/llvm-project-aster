// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef SCUDO_ASTER_H_
#define SCUDO_ASTER_H_
#include "platform.h"
#if SCUDO_ASTER
#include "internal_defs.h"
namespace scudo {
// Legacy bridge callers retain this mapping description through all subranges.
struct MapPlatformData { uptr Base = 0; uptr Capacity = 0; };
}
#endif
#endif
