cmake_minimum_required(VERSION 3.16)
project(YCore LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Explicit core translation unit list (kept in sync with tools/build.py).
# Template/included fragments such as md_m68k_in.cpp and md_m68kfpu.cpp are
# intentionally excluded; C sources such as Nuked-OPM (opm.c) are explicitly included.
set(YCORE_SOURCES
    src/core/nds.cpp
    src/core/nds_boot.cpp
    src/core/nds_hd.cpp
    src/core/retro_hd_pack.cpp
    src/core/netplay.cpp
    src/core/nds_swi.cpp
    src/core/nds_hw3d.cpp
    src/core/cheat.cpp
    src/core/nds_state.cpp
    src/core/scanner.cpp
    src/core/json.cpp
    src/core/memlib.cpp
    src/core/gba.cpp
    src/core/gba_sound.cpp
    src/core/gb.cpp
    src/core/gb_sound.cpp
    src/core/nes.cpp
    src/core/md.cpp
    src/core/md_vdp.cpp
    src/core/md_z80.cpp
    src/core/md_snd.cpp
    src/core/core_api.cpp
    src/core/pce.cpp
    src/core/wsc.cpp
    src/core/sfc.cpp
    src/core/ss.cpp
    src/core/cps1.cpp
    src/core/psx.cpp
    src/core/psx_gte.cpp
    src/core/psx_gpu.cpp
    src/core/psx_spu.cpp
    src/core/psx_cd.cpp
    src/core/psx_sweep.cpp
    src/core/psx_wav.cpp
    src/core/sms.cpp
    src/core/msx.cpp
    src/core/zx.cpp
    src/core/zx_exam.cpp
    src/core/video_yuv.cpp
    src/core/yuv_exam.cpp
    src/core/reset_exam.cpp
    src/core/core_audio.cpp
    src/core/core_sample.cpp
    src/core/core_romtest.cpp
    src/core/nds_spu_exam.cpp
    src/core/nds_3d_exam.cpp
    src/core/nds_exam.cpp
    src/core/gba_exam.cpp
    src/core/gb_nes_psx_exam.cpp
    src/core/core_contract.cpp
    src/core/cheat_text.cpp
    src/core/core_save_contract.cpp
    src/core/core_perf.cpp
    src/core/yeng_selfcheck_cli.cpp
    src/core/md_fm_exam.cpp
    src/core/md_fm_reg_exam.cpp
    src/core/md_eg_exam.cpp
    src/core/md_fb_pan_exam.cpp
    src/core/md_ssg_exam.cpp
    src/core/neogeo.cpp
    src/core/cps2.cpp
    src/core/core_registry.cpp
    src/core/cps2_exam.cpp
    src/core/neogeo_exam.cpp
    src/core/core_status.cpp
    src/core/core_soak.cpp
    src/core/msx_exam.cpp
    src/core/opm.c
    src/core/spc700.cpp
    src/core/sdsp.cpp
    src/core/state_simple.cpp
    src/core/md_m68kcpu.cpp
    src/core/md_m68k_cpu/m68kops.cpp
    src/core/softfloat/softfloat.cpp
    src/core/library.cpp
    src/core/rewind.cpp
    src/core/classfile.cpp
    src/core/zipfile.cpp
    src/core/archive7z.cpp
    src/core/jvm.cpp
    src/core/midp.cpp
    src/core/rms.cpp
    src/core/png.cpp
    src/core/engine.cpp
    src/core/n64.cpp
    src/core/dos.cpp
    src/core/c64.cpp
    src/core/ngp.cpp
    src/core/vb.cpp
    src/core/psp.cpp
    src/core/android_bridge.cpp
    src/core/audio_dsp.cpp
)

add_library(ycore STATIC ${YCORE_SOURCES})
target_include_directories(ycore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/md_m68k_cpu"
)
if(MSVC)
    target_compile_options(ycore PRIVATE /utf-8)
endif()

option(YBUILD_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang)" OFF)
if(YBUILD_SANITIZERS AND NOT MSVC)
    set(YSAN_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_compile_options(ycore PUBLIC ${YSAN_FLAGS})
    target_link_options(ycore PUBLIC ${YSAN_FLAGS})
endif()

add_executable(ycore-cli "${CMAKE_CURRENT_SOURCE_DIR}/tools/cli_main.cpp")
target_link_libraries(ycore-cli PRIVATE ycore)

add_executable(ycore-safety-test "${CMAKE_CURRENT_SOURCE_DIR}/tools/safety_test.cpp")
target_link_libraries(ycore-safety-test PRIVATE ycore)

option(YBUILD_SDL "Build optional SDL2 desktop shell (ycore-sdl)" ON)
if(YBUILD_SDL)
    find_package(SDL2 QUIET)
    add_executable(ycore-sdl "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/sdl_main.cpp")
    target_link_libraries(ycore-sdl PRIVATE ycore)
    if(SDL2_FOUND)
        if(TARGET SDL2::SDL2)
            target_link_libraries(ycore-sdl PRIVATE SDL2::SDL2)
        else()
            target_include_directories(ycore-sdl PRIVATE ${SDL2_INCLUDE_DIRS})
            target_link_libraries(ycore-sdl PRIVATE ${SDL2_LIBRARIES})
        endif()
        message(STATUS "SDL2 found: building windowed ycore-sdl")
    else()
        message(STATUS "SDL2 not found: ycore-sdl built with stub fallback")
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME ycore-cli-selftest COMMAND ycore-cli --selftest)
    add_test(NAME ycore-safety-test COMMAND ycore-safety-test)
    set_tests_properties(ycore-safety-test PROPERTIES TIMEOUT 30)
    add_test(
        NAME sample-md-deterministic
        COMMAND ycore-cli --core md --rom "${CMAKE_CURRENT_SOURCE_DIR}/gba/hmds-mddemo.bin" --frames 60 --hash
    )
    add_test(
        NAME sample-nds-2d-dualscreen
        COMMAND ycore-cli --core nds --rom "${CMAKE_CURRENT_SOURCE_DIR}/samples/nds-2d.nds" --frames 20 --hash --json
    )
    set_tests_properties(sample-nds-2d-dualscreen PROPERTIES
        PASS_REGULAR_EXPRESSION "\"hash\":\"F8A625B558C62943\""
    )
    add_test(
        NAME sample-nds-2d-input
        COMMAND ycore-cli --core nds --rom "${CMAKE_CURRENT_SOURCE_DIR}/samples/nds-2d-input.nds" --frames 5 --key-at 1:1 --key-at 3:0 --hash --json
    )
    set_tests_properties(sample-nds-2d-input PROPERTIES
        PASS_REGULAR_EXPRESSION "\"hash\":\"115D4869CC0B3943\""
    )
    add_test(
        NAME sample-ngp-color
        COMMAND ycore-cli --core ngp --rom "${CMAKE_CURRENT_SOURCE_DIR}/samples/ngp-demo.ngc" --frames 20 --hash --json
    )
    set_tests_properties(sample-ngp-color PROPERTIES
        PASS_REGULAR_EXPRESSION "\"hash\":\"B92AA9479C1B0D1B\""
    )
    add_test(
        NAME sample-vb-stereo
        COMMAND ycore-cli --core vb --rom "${CMAKE_CURRENT_SOURCE_DIR}/samples/vb-demo.vb" --frames 20 --hash --json
    )
    set_tests_properties(sample-vb-stereo PROPERTIES
        PASS_REGULAR_EXPRESSION "\"hash\":\"B933429EC0BEB083\""
    )
    add_test(
        NAME sample-psp-pbp
        COMMAND ycore-cli --core psp --rom "${CMAKE_CURRENT_SOURCE_DIR}/samples/psp-demo.pbp" --frames 20 --hash --json
    )
    set_tests_properties(sample-psp-pbp PROPERTIES
        PASS_REGULAR_EXPRESSION "\"hash\":\"0B30A546A5887AB4\""
    )
endif()
