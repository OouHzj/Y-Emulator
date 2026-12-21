# ============================================================================
# CMakeLists.txt —— ★ 第 158 轮：跨平台构建（Linux / macOS；Windows 也可用）
#
#   目标：
#     ycore      静态库，包含 src/core 下**全部**核心（与 tools/build.py 的 CORE 列表同源）
#     ycore-cli  无窗口运行器（跑帧 / 出 BMP / 哈希 / 自检），不依赖任何窗口系统
#
#   用法：
#     cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
#     cmake --build build-linux -j
#     ./build-linux/ycore-cli --core md --rom gba/hmds-mddemo.bin --frames 60 --hash
#
#   注意：桌面**窗口外壳**（src/main.cpp + src/ui）目前仍是 Win32 专用，
#        这里刻意不编它 —— Linux/macOS 先用 CLI 跑核心，窗口壳后续用 SDL/GTK 另做。
# ============================================================================
cmake_minimum_required(VERSION 3.16)
project(YCore LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

file(GLOB_RECURSE YCORE_SOURCES CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp")

add_library(ycore STATIC ${YCORE_SOURCES})
target_include_directories(ycore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
if(MSVC)
    target_compile_options(ycore PRIVATE /utf-8)
endif()

add_executable(ycore-cli "${CMAKE_CURRENT_SOURCE_DIR}/tools/cli_main.cpp")
target_link_libraries(ycore-cli PRIVATE ycore)

# Linux/macOS 上核心不需要任何额外库；Windows 下 mingw 会自动带上 msvcrt。
message(STATUS "YCore: ${CMAKE_CURRENT_SOURCE_DIR} 核心源 ${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp")

# ---- ★ 第 162 轮：可选 SDL2 桌面外壳（Linux / macOS）----
#   没有 SDL2 时仍然能编（sdl_main.cpp 里有 __has_include 降级分支），只是窗口版不可用。
option(YBUILD_SDL "构建 SDL2 窗口版 ycore-sdl" ON)
if(YBUILD_SDL)
    find_package(SDL2 QUIET)
    add_executable(ycore-sdl "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/sdl_main.cpp")
    target_link_libraries(ycore-sdl PRIVATE ycore)
    if(SDL2_FOUND)
        target_include_directories(ycore-sdl PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(ycore-sdl PRIVATE ${SDL2_LIBRARIES})
        message(STATUS "SDL2 找到：将构建带窗口的 ycore-sdl")
    else()
        message(STATUS "SDL2 未找到：ycore-sdl 编成占位程序（见 src/platform/sdl_main.cpp 的降级分支）")
    endif()
endif()