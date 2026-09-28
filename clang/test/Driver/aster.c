// RUN: %clang --target=x86_64-unknown-aster --sysroot=%S/Inputs/aster-sysroot -### %s 2>&1 | FileCheck %s --check-prefixes=NOPIE,LARGE
// RUN: %clang --target=x86_64-unknown-aster --sysroot=%S/Inputs/aster-sysroot -mcmodel=small -### %s 2>&1 | FileCheck %s --check-prefix=SMALL
// RUN: %clang --target=x86_64-unknown-aster --sysroot=%S/Inputs/aster-sysroot -pie -### %s 2>&1 | FileCheck %s --check-prefix=PIE
// RUN: %clang --target=x86_64-unknown-aster --sysroot=%S/Inputs/aster-sysroot -shared -### %s 2>&1 | FileCheck %s --check-prefix=SHARED
// RUN: %clang --target=x86_64-unknown-aster --sysroot=%S/Inputs/aster-sysroot -static -### %s 2>&1 | FileCheck %s --check-prefix=STATIC
// RUN: %clang --target=x86_64-unknown-aster -fstack-protector -### -c %s 2>&1 | FileCheck %s --check-prefix=SSP-EXPLICIT
// RUN: %clang --target=x86_64-unknown-aster -### -c %s 2>&1 | FileCheck %s --check-prefix=SSP-DEFAULT
// RUN: %clangxx --target=x86_64-unknown-aster --sysroot=%S/Inputs/aster-sysroot -### %s 2>&1 | FileCheck %s --check-prefix=CXX

// PIE: "-cc1" "-triple" "x86_64-unknown-aster"
// PIE-SAME: "-isysroot" "{{.*}}/Inputs/aster-sysroot"
// PIE: "{{.*}}ld.lld" "--sysroot={{.*}}/Inputs/aster-sysroot" "-pie" "--dynamic-linker" "/lib/ld-aster-x86_64.so.1" "-T" "{{.*}}/Inputs/aster-sysroot/usr/lib/aster.ld"
// PIE: "{{.*}}/Inputs/aster-sysroot/usr/lib/crt0.o"
// PIE: "-lc"
// PIE: "{{.*}}libclang_rt.builtins{{.*}}.a"
// NOPIE-NOT: "-pie"
// NOPIE: "--dynamic-linker" "/lib/ld-aster-x86_64.so.1"
// LARGE: "-mcmodel=large"
// SMALL: "-mcmodel=small"
// SMALL-NOT: "-mcmodel=large"
// SHARED: "-shared"
// SHARED-NOT: "--dynamic-linker"
// SHARED-NOT: "/crt0.o"
// STATIC: "-static"
// STATIC-NOT: "--dynamic-linker"
// SSP-EXPLICIT: "-stack-protector" "1"
// SSP-DEFAULT-NOT: "-stack-protector"
// CXX: "-internal-isystem" "{{.*}}/Inputs/aster-sysroot/usr/include/c++/v1"
// CXX: "-lc++" "-lc++abi" "-lunwind" "-lm" "-lc"

int main(void) { return 0; }
