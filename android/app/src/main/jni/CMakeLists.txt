# ★ 第 156 轮：Android 端 CMake —— 直接复用桌面端的 src/core
cmake_minimum_required(VERSION 3.22)
project(ycore C CXX)   # R1211e: opm.c 是 C 源（Nuked-OPM），必须启用 C 语言

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ★ 第 197 轮：源列表由 tools/build.py 的 SOURCES 生成（单一事实来源）
set(YCORE_SOURCES
    ../../../../../src/core/nds.cpp
    ../../../../../src/core/nds_boot.cpp
    ../../../../../src/core/nds_hd.cpp
    ../../../../../src/core/retro_hd_pack.cpp
    ../../../../../src/core/netplay.cpp
    ../../../../../src/core/nds_swi.cpp
    ../../../../../src/core/nds_hw3d.cpp
    ../../../../../src/core/cheat.cpp
    ../../../../../src/core/nds_state.cpp
    ../../../../../src/core/scanner.cpp
    ../../../../../src/core/json.cpp
    ../../../../../src/core/memlib.cpp
    ../../../../../src/core/gba.cpp
    ../../../../../src/core/gba_sound.cpp
    ../../../../../src/core/gb.cpp
    ../../../../../src/core/gb_sound.cpp
    ../../../../../src/core/nes.cpp
    ../../../../../src/core/md.cpp
    ../../../../../src/core/md_vdp.cpp
    ../../../../../src/core/md_z80.cpp
    ../../../../../src/core/md_snd.cpp
    ../../../../../src/core/core_api.cpp
    ../../../../../src/core/pce.cpp
    ../../../../../src/core/wsc.cpp
    ../../../../../src/core/sfc.cpp
    ../../../../../src/core/ss.cpp
    ../../../../../src/core/cps1.cpp
    ../../../../../src/core/psx.cpp
    ../../../../../src/core/psx_gte.cpp
    ../../../../../src/core/psx_gpu.cpp
    ../../../../../src/core/psx_spu.cpp
    ../../../../../src/core/psx_cd.cpp
    ../../../../../src/core/psx_sweep.cpp
    ../../../../../src/core/psx_wav.cpp
    ../../../../../src/core/sms.cpp
    ../../../../../src/core/msx.cpp
    ../../../../../src/core/zx.cpp
    ../../../../../src/core/zx_exam.cpp
    ../../../../../src/core/video_yuv.cpp
    ../../../../../src/core/yuv_exam.cpp
    ../../../../../src/core/reset_exam.cpp
    ../../../../../src/core/core_audio.cpp
    ../../../../../src/core/core_sample.cpp
    ../../../../../src/core/core_romtest.cpp
    ../../../../../src/core/nds_spu_exam.cpp
    ../../../../../src/core/nds_3d_exam.cpp
    ../../../../../src/core/nds_exam.cpp
    ../../../../../src/core/gba_exam.cpp
    ../../../../../src/core/gb_nes_psx_exam.cpp
    ../../../../../src/core/core_contract.cpp
    ../../../../../src/core/cheat_text.cpp
    ../../../../../src/core/core_save_contract.cpp
    ../../../../../src/core/core_perf.cpp
    ../../../../../src/core/yeng_selfcheck_cli.cpp
    ../../../../../src/core/md_fm_exam.cpp
    ../../../../../src/core/md_fm_reg_exam.cpp
    ../../../../../src/core/md_eg_exam.cpp
    ../../../../../src/core/md_fb_pan_exam.cpp
    ../../../../../src/core/md_ssg_exam.cpp
    ../../../../../src/core/neogeo.cpp
    ../../../../../src/core/cps2.cpp
    ../../../../../src/core/ngp.cpp
    ../../../../../src/core/vb.cpp
    ../../../../../src/core/psp.cpp
    ../../../../../src/core/core_registry.cpp
    ../../../../../src/core/cps2_exam.cpp
    ../../../../../src/core/neogeo_exam.cpp
    ../../../../../src/core/core_status.cpp
    ../../../../../src/core/core_soak.cpp
    ../../../../../src/core/msx_exam.cpp
    ../../../../../src/core/opm.c
    ../../../../../src/core/spc700.cpp
    ../../../../../src/core/sdsp.cpp
    ../../../../../src/core/state_simple.cpp
    ../../../../../src/core/md_m68kcpu.cpp
    ../../../../../src/core/md_m68k_cpu/m68kops.cpp
    ../../../../../src/core/softfloat/softfloat.cpp
    ../../../../../src/core/library.cpp
    ../../../../../src/core/rewind.cpp
    ../../../../../src/core/classfile.cpp
    ../../../../../src/core/zipfile.cpp
    ../../../../../src/core/archive7z.cpp
    ../../../../../src/core/jvm.cpp
    ../../../../../src/core/midp.cpp
    ../../../../../src/core/rms.cpp
    ../../../../../src/core/png.cpp
    ../../../../../src/core/engine.cpp
    ../../../../../src/core/n64.cpp
    ../../../../../src/core/dos.cpp
    ../../../../../src/core/c64.cpp
    ../../../../../src/core/android_bridge.cpp
    ../../../../../src/core/audio_dsp.cpp
)

add_library(ycore SHARED ${YCORE_SOURCES} ycore_jni.cpp aaudio_out.cpp gl_renderer.cpp)
target_compile_options(ycore PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3 -fomit-frame-pointer -fno-math-errno>)
target_include_directories(ycore PRIVATE
    ../../../../../src
    ../../../../../src/core
    ../../../../../src/core/md_m68k_cpu)
target_link_libraries(ycore android log EGL GLESv2)
