# Growtopia ENet fork (lsalzman/enet + GT new-packet framing) with the SOCKS5
# UDP relay patch (the relay registry lives in src/bot/botsocks5.cpp).
cmake_minimum_required(VERSION 3.15)
project(enet C)

add_library(enet STATIC
  callbacks.c
  compress.c
  host.c
  list.c
  packet.c
  peer.c
  protocol.c
  win32.c
  nxrth_socks5_stub.c)

target_include_directories(enet PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(WIN32)
  target_link_libraries(enet PUBLIC winmm ws2_32)
  target_compile_definitions(enet PRIVATE
    _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
  target_compile_options(enet PRIVATE /w)
endif()
