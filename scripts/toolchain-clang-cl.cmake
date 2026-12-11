# Cross-compile sw_mp.dll on Linux with clang-cl + lld-link against the real
# MSVC CRT / Windows SDK fetched by `xwin` (so __try/__except uses MSVC SEH,
# which clang's i686-mingw target cannot compile).
#
# One-time setup (done by scripts/build_dll_linux.sh): 
#   xwin --accept-license --arch x86 --sdk-version 10.0.22621 \
#        --cache-dir ~/.cache/xwin/dl splat --output ~/.cache/xwin/sdk
# (SDK 10.0.22621 is pinned: xwin 0.9.0 cannot parse the newest manifest.)
#
# XWIN_SDK (env) = splat output dir; defaults to ~/.cache/xwin/sdk.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR X86)
set(CMAKE_SIZEOF_VOID_P 4)

if(DEFINED ENV{XWIN_SDK})
    set(_xwin "$ENV{XWIN_SDK}")
else()
    set(_xwin "$ENV{HOME}/.cache/xwin/sdk")
endif()

set(CMAKE_C_COMPILER   clang-cl)
set(CMAKE_CXX_COMPILER clang-cl)
set(CMAKE_RC_COMPILER  llvm-rc)
set(CMAKE_AR           llvm-lib)
set(CMAKE_LINKER       lld-link)
set(CMAKE_C_COMPILER_TARGET   i686-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET i686-pc-windows-msvc)

set(_sdkver 10.0.22621)
set(_inc
    "/imsvc ${_xwin}/crt/include"
    "/imsvc ${_xwin}/sdk/include/ucrt"
    "/imsvc ${_xwin}/sdk/include/um"
    "/imsvc ${_xwin}/sdk/include/shared")
string(REPLACE ";" " " _inc "${_inc}")
# /FIintrin.h: minhook's hde32.c uses __stosb without including <intrin.h>
set(CMAKE_C_FLAGS_INIT   "--target=i686-pc-windows-msvc -fms-compatibility ${_inc} /FIintrin.h")
set(CMAKE_CXX_FLAGS_INIT "--target=i686-pc-windows-msvc -fms-compatibility ${_inc}")

set(_libs "/libpath:${_xwin}/crt/lib/x86 /libpath:${_xwin}/sdk/lib/um/x86 /libpath:${_xwin}/sdk/lib/ucrt/x86")
set(CMAKE_EXE_LINKER_FLAGS_INIT    "${_libs}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_libs}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_libs}")

# Static CRT: the injected DLL must not depend on a VC redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
cmake_policy(SET CMP0091 NEW)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
