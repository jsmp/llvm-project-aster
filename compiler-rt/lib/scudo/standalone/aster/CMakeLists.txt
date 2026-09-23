cmake_minimum_required(VERSION 3.20)
# Explicit, fork-owned construction profile; never included by normal runtimes.
# No sanitizer, libc++, unwinder, pthread or public malloc provider is added.
option(ASTER_SCUDO_BUILD "Build experimental Aster Scudo archives" OFF)
if(NOT ASTER_SCUDO_BUILD)
  message(FATAL_ERROR "This experimental profile requires -DASTER_SCUDO_BUILD=ON")
endif()
get_filename_component(ASTER_LLVM_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
list(APPEND CMAKE_MODULE_PATH "${ASTER_LLVM_SOURCE_DIR}/cmake/Modules")
set(CMAKE_SYSTEM_NAME Aster)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_CXX_COMPILER_TARGET x86_64-unknown-aster)
project(AsterScudo LANGUAGES CXX)
# Aster user images live above 4 GiB; startup modules use static initial-exec TLS.
add_compile_options(-mcmodel=large -ftls-model=initial-exec)
if(NOT CMAKE_SYSROOT OR NOT EXISTS "${CMAKE_SYSROOT}/usr/include/aster/vm.h"
    OR NOT EXISTS "${CMAKE_SYSROOT}/usr/include/aster/runtime.h"
    OR NOT EXISTS "${CMAKE_SYSROOT}/usr/include/aster/atomic_wait.h")
  message(FATAL_ERROR "A current Aster sysroot with runtime/VM contracts is required")
endif()
set(core ../aster.cpp ../mem_map_aster.cpp ../checksum.cpp ../common.cpp
  ../crc32_hw.cpp ../flags.cpp ../flags_parser.cpp ../mem_map.cpp ../release.cpp
  ../report.cpp ../string_utils.cpp ../timing.cpp)
set_source_files_properties(../crc32_hw.cpp PROPERTIES COMPILE_OPTIONS -mcrc32)
foreach(mode IN ITEMS static pic)
  add_library(scudo_aster_core_${mode} STATIC ${core})
  add_library(scudo_aster_wrappers_${mode} STATIC wrappers.cpp)
  foreach(part IN ITEMS core wrappers)
    set(t scudo_aster_${part}_${mode})
    target_include_directories(${t} PUBLIC .. ../include .)
    target_compile_features(${t} PRIVATE cxx_std_17)
    target_compile_options(${t} PRIVATE -O2 -Wall -Wextra -Werror
      -nostdinc++ -fno-exceptions -fno-rtti -fno-stack-protector
      -fno-omit-frame-pointer -fvisibility=hidden -fno-emulated-tls)
    if(mode STREQUAL "pic")
      set_property(TARGET ${t} PROPERTY POSITION_INDEPENDENT_CODE ON)
    else()
      target_compile_options(${t} PRIVATE -fno-pic -fno-pie)
    endif()
  endforeach()
endforeach()

option(ASTER_SCUDO_BUILD_TESTS "Build native test-only link/adapter probes" OFF)
if(ASTER_SCUDO_BUILD_TESTS)
  # Use the native zero-based DSO link, as Aster's runtime build does. The
  # currently pinned Clang driver applies its executable script even to -shared.
  add_library(scudo_aster_test_objects OBJECT wrappers.cpp tests/policy.cpp)
  target_include_directories(scudo_aster_test_objects PRIVATE .. ../include .)
  target_compile_options(scudo_aster_test_objects PRIVATE -O2 -nostdinc++ -fPIC
    -fno-exceptions -fno-rtti -fno-stack-protector -fvisibility=hidden)
  set(test_dso "${CMAKE_CURRENT_BINARY_DIR}/libscudo_aster_test.so")
  add_custom_command(OUTPUT "${test_dso}"
    COMMAND "${CMAKE_LINKER}" -shared --no-undefined -soname libscudo_aster_test.so
      -o "${test_dso}" $<TARGET_OBJECTS:scudo_aster_test_objects>
      --whole-archive $<TARGET_FILE:scudo_aster_core_pic> --no-whole-archive
      "${CMAKE_SYSROOT}/usr/lib/aster_elf_note.o" "${CMAKE_SYSROOT}/usr/lib/libc.so"
    DEPENDS scudo_aster_test_objects scudo_aster_core_pic
      $<TARGET_OBJECTS:scudo_aster_test_objects>
      "${CMAKE_SYSROOT}/usr/lib/aster_elf_note.o" "${CMAKE_SYSROOT}/usr/lib/libc.so"
    COMMAND_EXPAND_LISTS VERBATIM)
  add_custom_target(scudo_aster_test_image DEPENDS "${test_dso}")
  add_library(scudo_aster_test SHARED IMPORTED)
  set_target_properties(scudo_aster_test PROPERTIES IMPORTED_LOCATION "${test_dso}")
  add_dependencies(scudo_aster_test scudo_aster_test_image)
  foreach(mode IN ITEMS static shared)
    add_executable(scudo_link_${mode} tests/link.cpp)
    target_include_directories(scudo_link_${mode} PRIVATE .)
    target_compile_options(scudo_link_${mode} PRIVATE -O2 -nostdinc++ -fno-exceptions -fno-rtti -fno-stack-protector)
    target_link_options(scudo_link_${mode} PRIVATE -nostdlib++ --unwindlib=none)
    if(mode STREQUAL "static")
      target_compile_options(scudo_link_${mode} PRIVATE -fno-pic -fno-pie)
      target_link_options(scudo_link_${mode} PRIVATE -static)
      target_link_libraries(scudo_link_${mode} PRIVATE scudo_aster_wrappers_static scudo_aster_core_static)
    else()
      target_link_options(scudo_link_${mode} PRIVATE -no-pie)
      target_link_libraries(scudo_link_${mode} PRIVATE scudo_aster_test)
    endif()
  endforeach()
  add_library(scudo_platform_mock OBJECT ../aster.cpp ../mem_map_aster.cpp)
  target_include_directories(scudo_platform_mock PRIVATE .. ../include)
  target_compile_options(scudo_platform_mock PRIVATE -O2 -nostdinc++ -fno-exceptions -fno-rtti -fno-stack-protector -fPIC)
  target_compile_definitions(scudo_platform_mock PRIVATE mmap=scudo_test_mmap
    mprotect=scudo_test_mprotect munmap=scudo_test_munmap aster_vm_discard=scudo_test_discard
    getentropy=scudo_test_entropy atomic_wait=scudo_test_wait)
  add_executable(scudo_platform tests/platform.cpp $<TARGET_OBJECTS:scudo_platform_mock>)
  target_include_directories(scudo_platform PRIVATE .. ../include)
  target_compile_options(scudo_platform PRIVATE -O2 -nostdinc++ -fno-exceptions -fno-rtti -fno-stack-protector)
  target_link_options(scudo_platform PRIVATE -nostdlib++ --unwindlib=none -no-pie)
  target_link_libraries(scudo_platform PRIVATE scudo_aster_core_pic pthread)
endif()

if(ASTER_SCUDO_BUILD_TESTS)
  add_executable(scudo_allocator tests/allocator.cpp)
  target_include_directories(scudo_allocator PRIVATE . .. ../include)
  target_compile_options(scudo_allocator PRIVATE -O2 -nostdinc++ -fno-exceptions -fno-rtti -fno-stack-protector)
  target_link_options(scudo_allocator PRIVATE -nostdlib++ --unwindlib=none -no-pie)
  target_link_libraries(scudo_allocator PRIVATE scudo_aster_test pthread)
endif()

if(ASTER_SCUDO_BUILD_TESTS)
  add_executable(scudo_capacity tests/capacity.cpp)
  target_include_directories(scudo_capacity PRIVATE . .. ../include)
  target_compile_options(scudo_capacity PRIVATE -O2 -Wall -Wextra -Werror -nostdinc++ -fno-exceptions -fno-rtti -fno-stack-protector)
  target_link_options(scudo_capacity PRIVATE -nostdlib++ --unwindlib=none -no-pie -Wl,--no-as-needed)
  target_link_libraries(scudo_capacity PRIVATE scudo_aster_test pthread)
endif()
