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

# miniz v3.0.2 (ZIP reader for the updater in sw_mp_starter)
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

# Shared MP DLL injected into StarWolves.exe
add_library(sw_mp SHARED
    src/dllmain.cpp
    src/core/Logger.cpp
    src/core/TextEncoding.cpp
    src/game/ContractCatalog.cpp
    src/game/ContractMail.cpp
    src/game/CoopCampaignSave.cpp
    src/game/FleetEditor.cpp
    src/game/FleetProfile.cpp
    src/game/HangarCatalog.cpp
    src/game/IntermissionTrade.cpp
    src/game/ItemArt.cpp
    src/game/LobbyProfile.cpp
    src/game/MercenaryPool.cpp
    src/game/PortShop.cpp
    src/net/EnetTransport.cpp
    src/net/LocalAddress.cpp
    src/net/MpSession.cpp
    src/hooks/ActivePauseController.cpp
    src/hooks/CampaignHooks.cpp
    src/hooks/EscapePodHooks.cpp
    src/hooks/HangarPages.cpp
    src/hooks/FleetTransfer.cpp
    src/hooks/GuiKit.cpp
    src/hooks/LobbyModel.cpp
    src/hooks/LobbyPages.cpp
    src/hooks/LobbyScreen.cpp
    src/hooks/LobbyText.cpp
    src/hooks/LobbyTiles.cpp
    src/hooks/DragTracker.cpp
    src/hooks/HooksArena.cpp
    src/hooks/HooksCombat.cpp
    src/hooks/HooksDock.cpp
    src/hooks/HooksEntity.cpp
    src/hooks/HooksFlight.cpp
    src/hooks/HooksUI.cpp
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

add_executable(sw_mp_starter WIN32
    src/starter/StarterMain.cpp
    src/starter/Download.cpp
    src/starter/GameProcess.cpp
    src/starter/ModData.cpp
    src/starter/Package.cpp
    src/starter/ProgressWindow.cpp
    src/starter/ReleaseFeed.cpp
    src/starter/Updater.cpp
)

target_compile_features(sw_mp_starter PRIVATE cxx_std_17)

target_compile_definitions(sw_mp_starter PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
)

if(MINGW)
    target_include_directories(sw_mp_starter PRIVATE "${CMAKE_SOURCE_DIR}/src/mingw-compat")
    target_link_options(sw_mp_starter PRIVATE -static)
endif()

if(MSVC)
    target_compile_options(sw_mp_starter PRIVATE /W3 /MP /EHsc /utf-8)
endif()

target_link_libraries(sw_mp_starter PRIVATE miniz winhttp comctl32 gdi32 user32 kernel32)

if(NOT MINGW)
    add_executable(test_updater
        tests/test_updater.cpp
        src/starter/Package.cpp
        src/starter/ReleaseFeed.cpp
    )
    target_include_directories(test_updater PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(test_updater PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    target_link_libraries(test_updater PRIVATE miniz)
    if(MSVC)
        target_compile_options(test_updater PRIVATE /W3 /MP /EHsc /utf-8)
    endif()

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

    add_executable(test_lobby_model
        tests/test_lobby_model.cpp
        src/game/FleetEditor.cpp
        src/game/HangarCatalog.cpp
        src/game/ItemArt.cpp
        src/game/LobbyProfile.cpp
        src/net/LocalAddress.cpp
    )
    target_include_directories(test_lobby_model PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(test_lobby_model PRIVATE ws2_32)
    target_compile_definitions(test_lobby_model PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    if(MSVC)
        target_compile_options(test_lobby_model PRIVATE /W3 /MP /EHsc /utf-8)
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
