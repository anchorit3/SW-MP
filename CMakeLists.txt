cmake_minimum_required(VERSION 3.20)
project(StarWolvesMP LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
foreach(OUTPUTCONFIG IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG} "${CMAKE_BINARY_DIR}")
endforeach()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "StarWolvesMP targets 32-bit x86 (Win32) StarWolves.exe")
endif()

include(FetchContent)

# MinHook v1.3.3
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(minhook)

add_library(minhook STATIC
    "${minhook_SOURCE_DIR}/src/buffer.c"
    "${minhook_SOURCE_DIR}/src/hook.c"
    "${minhook_SOURCE_DIR}/src/trampoline.c"
    "${minhook_SOURCE_DIR}/src/hde/hde32.c"
)
target_include_directories(minhook PUBLIC
    "${minhook_SOURCE_DIR}/include"
)

# ENet v1.3.18
FetchContent_Declare(
    enet
    GIT_REPOSITORY https://github.com/lsalzman/enet.git
    GIT_TAG v1.3.18
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(enet)

add_library(enet_static STATIC
    "${enet_SOURCE_DIR}/callbacks.c"
    "${enet_SOURCE_DIR}/compress.c"
    "${enet_SOURCE_DIR}/host.c"
    "${enet_SOURCE_DIR}/list.c"
    "${enet_SOURCE_DIR}/packet.c"
    "${enet_SOURCE_DIR}/peer.c"
    "${enet_SOURCE_DIR}/protocol.c"
    "${enet_SOURCE_DIR}/win32.c"
)
target_include_directories(enet_static PUBLIC
    "${enet_SOURCE_DIR}/include"
)
target_compile_definitions(enet_static PUBLIC
    WIN32_LEAN_AND_MEAN
    _WINSOCK_DEPRECATED_NO_WARNINGS
)
target_link_libraries(enet_static PUBLIC
    ws2_32
    winmm
)

# Shared MP DLL injected into StarWolves.exe
add_library(sw_mp SHARED
    src/dllmain.cpp
    src/core/Logger.cpp
    src/game/ContractCatalog.cpp
    src/game/ContractMail.cpp
    src/game/CoopCampaignSave.cpp
    src/game/FleetProfile.cpp
    src/game/HangarCatalog.cpp
    src/game/IntermissionTrade.cpp
    src/game/MercenaryPool.cpp
    src/game/PortShop.cpp
    src/net/EnetTransport.cpp
    src/net/MpSession.cpp
    src/hooks/ActivePauseController.cpp
    src/hooks/CampaignHooks.cpp
    src/hooks/EscapePodHooks.cpp
    src/hooks/FleetTransfer.cpp
    src/hooks/MpHooks.cpp
    src/ui/LobbyWindow.cpp
    src/ui/HangarWindow.cpp
)

set_target_properties(sw_mp PROPERTIES
    OUTPUT_NAME "sw_mp"
    PREFIX ""
)

target_include_directories(sw_mp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(sw_mp PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(sw_mp PRIVATE /W3 /MP /EHsc /utf-8)
endif()

target_link_libraries(sw_mp PRIVATE
    minhook
    enet_static
    ws2_32
    winmm
    user32
    gdi32
    comctl32
)

# miniz v3.0.2 (ZIP reader for Star Wolves DATA\Data.dat)
set(CMAKE_POLICY_VERSION_MINIMUM "3.5")
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(INSTALL_PROJECT OFF CACHE BOOL "" FORCE)
set(AMALGAMATE_SOURCES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    miniz
    GIT_REPOSITORY https://github.com/richgel999/miniz.git
    GIT_TAG 3.0.2
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(miniz)

# Microsoft Edge WebView2 SDK (NuGet package, header + Win32 x86 loader DLL)
set(WEBVIEW2_DIR "${CMAKE_BINARY_DIR}/_deps/webview2")
if(NOT EXISTS "${WEBVIEW2_DIR}/build/native/include/WebView2.h")
    set(WEBVIEW2_NUPKG "${CMAKE_BINARY_DIR}/_deps/webview2.nupkg")
    message(STATUS "Downloading Microsoft.Web.WebView2 1.0.4370.26...")
    file(DOWNLOAD
        "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4370.26/microsoft.web.webview2.1.0.4370.26.nupkg"
        "${WEBVIEW2_NUPKG}"
        SHOW_PROGRESS
        TLS_VERIFY ON
    )
    file(MAKE_DIRECTORY "${WEBVIEW2_DIR}")
    file(ARCHIVE_EXTRACT INPUT "${WEBVIEW2_NUPKG}" DESTINATION "${WEBVIEW2_DIR}")
endif()

# Unified Star Wolves Multiplayer GUI Client / Launcher (LoL-style pre-game Hangar + Launcher)
add_executable(sw_mp_launcher WIN32
    src/launcher/LauncherMain.cpp
    src/launcher/ClientWindow.cpp
    src/launcher/GameLocator.cpp
    src/launcher/LocalWebServer.cpp
    src/launcher/Updater.cpp
    src/launcher/Localization.cpp
    src/launcher/GameAssets.cpp
    src/game/HangarCatalog.cpp
    src/net/EnetTransport.cpp
    src/core/Logger.cpp
)

target_include_directories(sw_mp_launcher PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WEBVIEW2_DIR}/build/native/include"
)

if(MINGW)
    # MinGW headers are lowercase on a case-sensitive FS; shims map <Windows.h> etc.
    target_include_directories(sw_mp_launcher PRIVATE "${CMAKE_SOURCE_DIR}/src/mingw-compat")
endif()

target_compile_definitions(sw_mp_launcher PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(sw_mp_launcher PRIVATE /W3 /MP /EHsc /utf-8)
endif()

target_link_libraries(sw_mp_launcher PRIVATE
    enet_static
    miniz
    ws2_32
    winhttp
    winmm
    user32
    gdi32
    comctl32
    comdlg32
    dwmapi
    uxtheme
    shell32
    msimg32
    ole32
    shlwapi
    advapi32
    kernel32
)

add_custom_command(TARGET sw_mp_launcher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/lang"
        "$<TARGET_FILE_DIR:sw_mp_launcher>/lang"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/ui"
        "$<TARGET_FILE_DIR:sw_mp_launcher>/ui"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:sw_mp_launcher>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/mod_data"
        "$<TARGET_FILE_DIR:sw_mp_launcher>/mod_data"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${WEBVIEW2_DIR}/build/native/x86/WebView2Loader.dll"
        "$<TARGET_FILE_DIR:sw_mp_launcher>/WebView2Loader.dll"
)

if(NOT MINGW)
    add_executable(test_fleet_profile
        tests/test_fleet_profile.cpp
        src/game/FleetProfile.cpp
    )
    target_include_directories(test_fleet_profile PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_fleet_profile PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_fleet_profile PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

    add_executable(test_active_pause
        tests/test_active_pause.cpp
        src/hooks/ActivePauseController.cpp
    )
    target_include_directories(test_active_pause PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_active_pause PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_active_pause PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

    add_executable(test_coop_campaign_save
        tests/test_coop_campaign_save.cpp
        src/game/ContractCatalog.cpp
        src/game/ContractMail.cpp
        src/game/CoopCampaignSave.cpp
        src/game/FleetProfile.cpp
        src/game/HangarCatalog.cpp
        src/game/IntermissionTrade.cpp
        src/game/MercenaryPool.cpp
    )
    target_include_directories(test_coop_campaign_save PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_coop_campaign_save PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_coop_campaign_save PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

    add_executable(test_contract_mail
        tests/test_contract_mail.cpp
        src/game/ContractCatalog.cpp
        src/game/ContractMail.cpp
    )
    target_include_directories(test_contract_mail PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_contract_mail PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_contract_mail PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

    add_executable(test_intermission_trade
        tests/test_intermission_trade.cpp
        src/game/FleetProfile.cpp
        src/game/HangarCatalog.cpp
        src/game/IntermissionTrade.cpp
    )
    target_include_directories(test_intermission_trade PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_intermission_trade PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_intermission_trade PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

    add_executable(test_mercenary_pool
        tests/test_mercenary_pool.cpp
        src/game/MercenaryPool.cpp
    )
    target_include_directories(test_mercenary_pool PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_mercenary_pool PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_mercenary_pool PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

    add_executable(test_port_shop
        tests/test_port_shop.cpp
        src/game/ContractCatalog.cpp
        src/game/ContractMail.cpp
        src/game/CoopCampaignSave.cpp
        src/game/FleetProfile.cpp
        src/game/HangarCatalog.cpp
        src/game/IntermissionTrade.cpp
        src/game/MercenaryPool.cpp
        src/game/PortShop.cpp
    )
    target_include_directories(test_port_shop PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_port_shop PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_port_shop PRIVATE /W3 /MP /EHsc /utf-8)
    endif()
endif()
