// MinGW-w64 ships the Windows SDK header "EventToken.h" as lowercase
// <eventtoken.h>. The WebView2 SDK includes it as "EventToken.h" (the MSVC
// Windows SDK spelling), which only resolves on case-insensitive Windows —
// so remap it for MinGW cross-compiles.
#pragma once
#include <eventtoken.h>