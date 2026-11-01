# Cross-compiles Wind Waker HD for RedotOS (Arch Linux ARM, aarch64) on an x86_64
# PC with clang + lld, against an Arch Linux ARM tree as the sysroot.
#
#   REDOTOS_SYSROOT=/path/to/alarm-tree/root REDOTOS_LLD=/path/to/ld.lld \
#     cmake -G Ninja -S . -B build/redotos -DCMAKE_TOOLCHAIN_FILE=platforms/redotos/aarch64-toolchain.cmake
#
# platforms/redotos/build.sh sets all of this up.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

if (NOT DEFINED ENV{REDOTOS_SYSROOT})
  message(FATAL_ERROR "Set REDOTOS_SYSROOT to an Arch Linux ARM (aarch64) root with Wind Waker HD's build dependencies installed")
endif ()
set(CMAKE_SYSROOT "$ENV{REDOTOS_SYSROOT}")

set(_target aarch64-unknown-linux-gnu)
set(CMAKE_C_COMPILER clang)
set(CMAKE_C_COMPILER_TARGET ${_target})
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_CXX_COMPILER_TARGET ${_target})
set(CMAKE_ASM_COMPILER clang)
set(CMAKE_ASM_COMPILER_TARGET ${_target})
set(CMAKE_AR llvm-ar)
set(CMAKE_RANLIB llvm-ranlib)
set(CMAKE_STRIP llvm-strip)
set(CMAKE_OBJCOPY llvm-objcopy)

# The host's binutils ld can't link aarch64; lld can.
if (DEFINED ENV{REDOTOS_LLD})
  set(_ld "--ld-path=$ENV{REDOTOS_LLD}")
else ()
  set(_ld "-fuse-ld=lld")
endif ()
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_ld}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_ld}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_ld}")

# Libraries, headers and CMake packages come from the sysroot; programs run
# during the build (python, git, ...) from the host.
set(CMAKE_FIND_ROOT_PATH "${CMAKE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CMAKE_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR} "${CMAKE_SYSROOT}/usr/lib/pkgconfig:${CMAKE_SYSROOT}/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")
