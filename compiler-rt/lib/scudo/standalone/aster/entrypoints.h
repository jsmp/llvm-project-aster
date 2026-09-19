// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#ifndef SCUDO_ASTER_ENTRYPOINTS_H_
#define SCUDO_ASTER_ENTRYPOINTS_H_
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
// Test-only allocator domain. Do not exchange pointers with libc allocation.
__attribute__((visibility("default"))) void *aster_scudo_malloc(size_t);
__attribute__((visibility("default"))) void aster_scudo_free(void *);
__attribute__((visibility("default"))) void *aster_scudo_calloc(size_t, size_t);
__attribute__((visibility("default"))) void *aster_scudo_realloc(void *, size_t);
__attribute__((visibility("default"))) void *aster_scudo_aligned_alloc(size_t, size_t);
__attribute__((visibility("default"))) size_t aster_scudo_malloc_usable_size(void *);
// Explicit test-only reclamation; no public malloc extension is installed.
__attribute__((visibility("default"))) void aster_scudo_release_to_os(void);
#ifdef __cplusplus
}
#endif
#endif
