// RUN: %clang_cc1 -E -dM -triple x86_64-unknown-aster < /dev/null | FileCheck %s

// CHECK-DAG: #define __aster__ 1
// CHECK-DAG: #define __unix__ 1
// CHECK-DAG: #define __ELF__ 1
// CHECK-DAG: #define __WCHAR_TYPE__ int
// CHECK-DAG: #define __WINT_TYPE__ unsigned int
