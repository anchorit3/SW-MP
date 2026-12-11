# Cross-compile toolchain: 32-bit Windows (i686-w64-mingw32).
# Used by scripts/build_linux.sh; requires the i686-w64-mingw32 compilers on PATH
# (e.g. via: nix-shell -p pkgsCross.mingw32.buildPackages.gcc).
#
# NOTE: the injected mod (sw_mp.dll / src/hooks/MpHooks.cpp) uses MSVC
# __try/__except SEH which stock MinGW cannot compile, so this toolchain is used
# for the WEBVIEW2 LAUNCHER (sw_mp_launcher.exe) only. sw_mp.dll is still built
# with MSVC on Windows.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)

set(CMAKE_C_COMPILER   i686-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER i686-w64-mingw32-g++)
set(CMAKE_RC_COMPILER  i686-w64-mingw32-windres)
set(CMAKE_AR           i686-w64-mingw32-ar)
set(CMAKE_RANLIB       i686-w64-mingw32-ranlib)

# Cross-compiled binaries can't run on the host; tell CMake the pointer width
# directly (needed by the 32-bit guard in CMakeLists.txt).
set(CMAKE_SIZEOF_VOID_P 4)

# Statically link the MinGW runtime (libgcc/libstdc++/mcfgthread) so the result
# has no extra DLL dependencies at runtime under Wine/Proton.
set(CMAKE_EXE_LINKER_FLAGS_INIT    "-static")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-static")