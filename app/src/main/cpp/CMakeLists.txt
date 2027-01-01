cmake_minimum_required(VERSION 3.22.1)
project(deepest LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

set(ENET_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/enet)
set(LUA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua54)

set(ENET_SRC
    ${ENET_DIR}/callbacks.c
    ${ENET_DIR}/compress.c
    ${ENET_DIR}/host.c
    ${ENET_DIR}/list.c
    ${ENET_DIR}/packet.c
    ${ENET_DIR}/peer.c
    ${ENET_DIR}/protocol.c
    ${ENET_DIR}/unix.c
)

set(LUA_SRC
    ${LUA_DIR}/lapi.c
    ${LUA_DIR}/lauxlib.c
    ${LUA_DIR}/lbaselib.c
    ${LUA_DIR}/lcode.c
    ${LUA_DIR}/lcorolib.c
    ${LUA_DIR}/lctype.c
    ${LUA_DIR}/ldblib.c
    ${LUA_DIR}/ldebug.c
    ${LUA_DIR}/ldo.c
    ${LUA_DIR}/ldump.c
    ${LUA_DIR}/lfunc.c
    ${LUA_DIR}/lgc.c
    ${LUA_DIR}/linit.c
    ${LUA_DIR}/liolib.c
    ${LUA_DIR}/llex.c
    ${LUA_DIR}/lmathlib.c
    ${LUA_DIR}/lmem.c
    ${LUA_DIR}/loadlib.c
    ${LUA_DIR}/lobject.c
    ${LUA_DIR}/lopcodes.c
    ${LUA_DIR}/loslib.c
    ${LUA_DIR}/lparser.c
    ${LUA_DIR}/lstate.c
    ${LUA_DIR}/lstring.c
    ${LUA_DIR}/lstrlib.c
    ${LUA_DIR}/ltable.c
    ${LUA_DIR}/ltablib.c
    ${LUA_DIR}/ltm.c
    ${LUA_DIR}/lundump.c
    ${LUA_DIR}/lutf8lib.c
    ${LUA_DIR}/lvm.c
    ${LUA_DIR}/lzio.c
)

if(DISCORD_SDK_ENABLED)
    message(STATUS "Deepest: Discord Social SDK enabled, building rich presence bridge")
    find_package(discord_partner_sdk REQUIRED CONFIG)
    set(DISCORD_PRESENCE_SRC discord_presence.cpp)
else()
    message(STATUS "Deepest: Discord Social SDK disabled, building no-op presence bridge")
    set(DISCORD_PRESENCE_SRC discord_presence_stub.cpp)
endif()

add_library(deepest SHARED
    jni_bridge.cpp
    jni_util.cpp
    native_compat.cpp
    gt_http.cpp
    gt_protocol.cpp
    gt_login.cpp
    itemdb.cpp
    multibot_manager.cpp
    bot_engine.cpp
    bot_store.cpp
    socks5_udp.cpp
    socks5_relay.cpp
    ${DISCORD_PRESENCE_SRC}
    ${ENET_SRC}
    ${LUA_SRC}
)

set_target_properties(deepest PROPERTIES OUTPUT_NAME "mediaext")

target_include_directories(deepest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ENET_DIR}/include
    ${LUA_DIR}
)

target_compile_options(deepest PRIVATE
    -O2
    -fexceptions
    -frtti
    -Wno-deprecated-declarations
    -Wno-unused-function
    -Wno-sign-compare
    -fvisibility=hidden
    -ffunction-sections
    -fdata-sections
)

target_link_options(deepest PRIVATE -Wl,--gc-sections -Wl,--strip-all)

target_link_libraries(deepest PRIVATE log c++_static c++abi)

if(DISCORD_SDK_ENABLED)
    target_link_libraries(deepest PRIVATE discord_partner_sdk::discord_partner_sdk)
endif()
