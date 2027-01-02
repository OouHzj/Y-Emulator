<div align="center">

<img src="assets/banner.png" alt="Y-Emulator Banner" width="100%" />

<h1>Y-Emulator</h1>

<p>
  <strong>Cross-Platform C++20 Multi-System Retro Game Emulator</strong><br />
  <sub>Unified Multi-Core Architecture (21 Classic Systems + J2ME) · Native Windows &amp; Android Frontends · NDS HD 2.0 External 2K Engine</sub>
</p>

<p>
  <a href="README.md">简体中文</a> &nbsp;·&nbsp;
  <a href="README_EN.md"><strong>English</strong></a> &nbsp;·&nbsp;
  <a href="https://oouhzj.github.io/Y-Emulator/">Website</a> &nbsp;·&nbsp;
  <a href="https://github.com/OouHzj/Y-Emulator/releases">Releases</a> &nbsp;·&nbsp;
  <a href="docs/USER_GUIDE.md">User Guide</a> &nbsp;·&nbsp;
  <a href="THIRD_PARTY_NOTICES.md">Third-Party Notices</a>
</p>

<p>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0-10B981?style=for-the-badge" alt="License GPL-3.0" /></a>
  <a href="https://github.com/OouHzj/Y-Emulator/releases"><img src="https://img.shields.io/badge/Release-v1.5.0-0EA5E9?style=for-the-badge" alt="Release v1.5.0" /></a>
  <a href="https://github.com/OouHzj/Y-Emulator/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/OouHzj/Y-Emulator/ci.yml?branch=main&style=for-the-badge&label=CI" alt="CI Status" /></a>
  <img src="https://img.shields.io/badge/Cores-21_%2B_J2ME-14B8A6?style=for-the-badge" alt="21 Cores + J2ME" />
  <img src="https://img.shields.io/badge/C%2B%2B20-Win64_%7C_Android_%7C_Linux_%7C_macOS-1F2937?style=for-the-badge" alt="Platforms" />
</p>

</div>

---

> 🌱 **Ongoing Development**: This release is not the final version — **Y-Emulator** will continue to receive steady, unhurried updates over time.

> 🚀 **January 3, 2027 · [v1.5.0 release](https://github.com/OouHzj/Y-Emulator/releases/tag/v1.5.0)**　Three Original Cores Verified on Real Open-Source Homebrew (NGPC / VB / PSP) · PS1/N64/Arcade Upgrades · Cross-Platform Retro HD Packs · Pure-LAN Save Sync · 5-Job CI with macOS
>
> Adds and deepens three 100% original cores (**PSP** with 128-reg VFPU, GE swizzled textures/alpha/block-transfer & cooperative multi-threading verified on open-source `PSPalatro`; **NGPC** with 4-ch microDMA & authentic vector slots verified on open-source `Guardians of the Nocturne`; **Virtual Boy** with V810 bit-strings, linear CHR mirror & cross-platform 3D palette UI verified on 3 open-source homebrews), upgrades **PS1** (XA-ADPCM, CD-DA, MDEC video decoder & DualShock while preserving exact `2,775,704` B save states) and **N64** (16-bit Z-Buffer 3D triangles), speeds up **CPS1/MD/NES/PCE/WSC/SMS/CPS2**, introduces non-invasive cross-platform `.yhdp` HD texture packs (`tools/retro_hd_pack.py`), zero-cloud LAN save sync (`tools/lan_sync.py`), dual-gamepad hotplug, deterministic rollback netplay scaffold, automatic cover thumbnails & playtime tracking, and **5-job CI including macOS** (**138** safety & hardware checks).
>
> [Changelog](CHANGELOG.md) · [Save handling](docs/SAVE.md) · [Verification and benchmarks](#-reproducible-verification--benchmark-scope)

## ✨ Overview

**Y-Emulator** (**Y**) is a cross-platform C++20 multi-system retro emulator engineered around a shared core interface (`IEmulatorCore` / `yeng`) powering native Windows x64, Android, and Linux/macOS CLI builds. Most emulation cores, audio DSP, and both native UI shells are original code written for this project, while Motorola 68000 CPU emulation, YM2151 FM audio, and 68k FPU floating-point arithmetic integrate well-known open-source components (see [Third-Party Components](#-third-party-components--licensing) below).

Key features:
- 🎮 **Unified Multi-System Engine (21 Cores + J2ME)**: Covers NDS, GBA, GB/GBC, NES, SNES/SFC, Mega Drive, PS1, Saturn, N64, PCE, WSC, SMS/GG, CPS1, CPS2, NeoGeo, MSX, ZX Spectrum, DOS, **Neo Geo Pocket / Color (NGPC)**, **Virtual Boy (VB)**, **PlayStation Portable (PSP)**, and J2ME (MIDP). The three newest cores (`ngp`, `vb`, `psp`) are 100% original C++20 implementations verified on both bundled fixtures and external open-source homebrew programs (without claiming broad commercial game compatibility). See [docs/CORE_VERDICTS.md](docs/CORE_VERDICTS.md) for honest maturity levels and known boundaries.
- 🎨 **NDS HD 2.0 & Cross-Platform Retro HD Packs (`.yhdp`)**: Non-invasive display-layer replacement supporting NDS 1×–6× (`1536×1152` per screen) 16K paged atlases plus a cross-platform 8×8 tile-hash `.yhdp` texture replacement engine & zero-dependency Python toolchain ([`tools/retro_hd_pack.py`](tools/retro_hd_pack.py)) for GBA/SFC/GBC/NES/MD/PCE/WSC/SMS/NGPC. **Original ROMs, native VRAM, and save states remain completely untouched.**
- 🖥️ **Modern Win64 Desktop Frontend**: Native Win32 + GDI+ dark-emerald library with drag-and-drop import, auto last-frame cover thumbnails & playtime tracking, search, platform filters, favorites & tags, read-only 2K atlas detection, translucent in-game HUD, unified all-core battery persistence, XInput controllers, VB 3D palette toggle (`Ctrl+V`), rewind, save states, NDS mic/lid/RTC hotkeys, and Action Replay cheat engine.
- 🐧 **Playable Linux / macOS SDL2 Desktop Frontend & Pure-LAN Sync**: Complete SDL2 windowing, 48 kHz audio, NDS dual-screen layouts & mouse touch, dual-gamepad hotplug, `.yhdp` HD packs, VB 3D palette (`--vb-palette` / `F6`), auto covers, archive resolution, save states, and rewind, paired with headless `ycore-cli` and zero-cloud PIN-authenticated LAN save sync ([`tools/lan_sync.py`](tools/lan_sync.py)).
- 📱 **Native Android Frontend**: 36 pure-Java UI modules + JNI + OpenGL ES shaders (9-tap xBR / Sharp Bilinear / CRT / LCD / Vibrant) + low-latency AAudio, per-core adaptive virtual controls, free dual-screen dragging, Virtual Boy 3D palette selector, zero-permission software mic blow, offline cheats, and **automatic 2K pack loading on game start**.
- 🧪 **Reproducible 5-Job Verification (Linux / ASan+UBSan / macOS / Windows / Android)**: CMake, CTest, and [`tools/ci_report.py`](tools/ci_report.py) verify 22 bundled open-source fixtures across 20 cores, **138** safety & hardware regression checks, LAN save sync self-tests, Windows 14-suite self-checks, and Android 3-ABI NDK APK permission whitelists.
- 🔒 **Offline & Privacy-First**: Zero telemetry, zero analytics, zero network calls, and documented local sandbox boundaries in [`SECURITY.md`](SECURITY.md).

---

## 📦 Third-Party Components & Licensing

Y-Emulator is distributed as a whole under [**GPL-3.0**](LICENSE). The following open-source components are incorporated in `src/core/` (full notices and license texts are in [**THIRD_PARTY_NOTICES.md**](THIRD_PARTY_NOTICES.md) and bundled in binary releases):

| Component | Version | Upstream Author / Copyright | License | Location | Role |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Musashi** | 4.60 | Karl Stenerud | MIT License | `src/core/md_m68kcpu.cpp`, `src/core/md_m68k_cpu/*` | Motorola 68000 CPU core (MD, CPS1, CPS2, NeoGeo) |
| **MAME `m68kmmu.h`** *(bundled with Musashi)* | — | R. Belmont; Nicola Salmoria & MAME Team | BSD-3-Clause / GPL-2.0+ *(upstream MAME)* | `src/core/m68kmmu.h` | PMMU helper included by Musashi 680x0 |
| **Nuked-OPM** | 1.0 | Nuke.YKT | LGPL-2.1-or-later | `src/core/opm.c`, `src/core/opm.h` | Yamaha YM2151 FM audio (CPS1) |
| **Berkeley SoftFloat** *(bundled with Musashi FPU)* | Release 2b | John R. Hauser (ICSI / UC Berkeley) | SoftFloat 2b Permissive Notice | `src/core/softfloat/*` | Floating-point arithmetic for Musashi FPU |

---

## 🖼️ Gallery

### Windows Desktop Library & Android Real-Device Showcase

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/desktop-library.png" alt="Windows Modern GDI+ Game Library" width="100%" /><br />
      <sub><strong>Win64 Modern GDI+ Game Library</strong> · In-place import, instant search &amp; 2K pack toggle</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-home.png" alt="Android Landscape Game Library" width="100%" /><br />
      <sub><strong>Android Landscape Library</strong> (vivo V2199A) · Platform filters, sorting &amp; search</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="assets/android-2k-live.png" alt="Android 4x 1K Live 2K Pack Rendering" width="100%" /><br />
      <sub><strong>Android 4× (1K) Live 2K Texture Rendering</strong> · Measured 59.9 FPS (P95 15.66 ms)</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-timing.png" alt="Android NDS Tools & Frame Timing Card" width="100%" /><br />
      <sub><strong>NDS Tools Panel</strong> · Auto-load switch, auto scale-up, live hit % &amp; P95 telemetry</sub>
    </td>
  </tr>
</table>

### NDS HD 2.0 · 6× (2K) Comparison (Left: Native / Right: External 2K Atlas)

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/hd2k-tent-compare.png" alt="NDS HD 2.0 Outdoor 6x Comparison" width="100%" /><br />
      <sub><strong>Full-Layer 6× Outdoor Replacement</strong> · Seamless terrain, foliage, props &amp; sprites</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/hd2k-bag-compare.png" alt="NDS HD 2.0 Bag Tools & Sprites 6x Comparison" width="100%" /><br />
      <sub><strong>OAM Sprites &amp; UI Replacement</strong> · Hand-painted icons, sidebar buttons &amp; crisp numerals</sub>
    </td>
  </tr>
</table>

> 💡 Try the interactive before/after slider on the [**Y-Emulator Website**](https://oouhzj.github.io/Y-Emulator/#hd-showcase).

---

## 🧪 Reproducible Verification & Benchmark Scope

Passing minimal open-source fixtures in a clean clone proves build health, core boot, deterministic output, and boundary safety — it does **not** claim broad commercial game compatibility. Every automated report (`python3 tools/ci_report.py`) explicitly distinguishes:

- **Executed & Reproducible in Clean-Clone CI (`PASS / FAIL`)**:
  - `ycore-cli --selftest` & real SDL2 `ycore-sdl` build (Linux, **macOS**, & Windows)
  - [`ycore-safety-test`](tools/safety_test.cpp) runs **138 checks** across Linux, **ASan + UBSan**, **macOS**, and Windows — covering malformed ROMs and archives, DOS sandbox isolation, all-core battery reset/isolation, PS1 XA-ADPCM/CD-DA/MDEC/DualShock, N64 Z-Buffer, `.yhdp` HD texture packs, rollback netplay scaffold, self-developed NGP/VB/PSP hardware regressions, cross-session rewind, dual-screen scaling, and AudioDsp edge cases
  - **22 bundled open-source fixtures across 20 cores** with deterministic screen hash verification (Linux, ASan + UBSan, macOS, & Windows)
  - `python3 tools/lan_sync.py --self-test` (Linux & macOS CI)
  - **Android 3-ABI NDK Debug APK build & whitelist verification** (`arm64-v8a` / `armeabi-v7a` / `x86_64`, `ubuntu-latest` CI)
  - `hmds.exe --selfcheck`: **14 ROM-free suites (688 assertions)** (Windows)
  - `tools/nds_hd_check.py`: **6 NDS HD 2.0 pixel/atlas parity & fallback suites** (Windows)
- **Not Bundled / Hardware-Dependent (`SKIPPED` or `NOT-RUN`)**:
  - External 65816 / SPC700 CPU test vector corpora (not distributed in-repo)
  - Android real-device 60 Hz benchmarks & commercial game compatibility tests (not run in public CI)

### NDS Rewind and 2D Scaling · Win64, December 30, 2026

We ran the [bundled NDS fixture](samples/nds-2d-layers.nds) on one Windows 11 machine, alternating between the [two revisions](https://github.com/OouHzj/Y-Emulator/compare/84627b2...5d7c593) over five rounds. The table shows median times for individual operations. Overall frame rates also depend on emulation, composition and display costs.

| Operation | Before | After | Time saved |
| :--- | ---: | ---: | ---: |
| Serialize and enqueue one rewind snapshot | 2.201 ms | **0.868 ms** | **60.6%** |
| Scale one screen to 4× (`1024×768`) | 162.0 μs | **57.8 μs** | **64.3%** |
| Scale one screen to 5× (`1280×960`) | 230.3 μs | **106.2 μs** | **53.9%** |
| Scale one screen to 6× (`1536×1152`) | 290.6 μs | **134.6 μs** | **53.7%** |

### Earlier Local Developer Benchmarks (3,802-Tile 2K Pack, Non-CI)
- **Android (vivo V2199A · ARM64 · 60 Hz)**: 2× `60.0 FPS` (P95 14.86 ms) · 3× `60.0 FPS` (P95 14.72 ms) · 4× 1K `59.9 FPS` (P95 15.66 ms) · 6× 2K `59.0 FPS` (P95 17.97 ms, GL upload 0.95 ms).
- **Win64 Zero-Redundancy 2K Composition** (60-frame standalone benchmark, 8/8 bitwise-identical): 3× compose P95 `1.843 → 1.412 ms` (-23.4%), 4× `2.578 → 2.153 ms` (-16.5%), 6× `3.497 → 2.838 ms` (-18.9%, total frame P95 `7.818 ms`).

---

## 🚀 Getting Started & Building

### Prebuilt Binaries

Download from [**GitHub Releases**](https://github.com/OouHzj/Y-Emulator/releases) and verify with `SHA256SUMS.txt`:
- **Windows x64**: **`Y-Emulator-v1.5.0-win64.zip`** (portable archive containing `hmds.exe`, `LICENSE`, `THIRD_PARTY_NOTICES.md`, and `TEST_REPORT.md`).
- **Android**: **`Y-Emulator-v1.5.0-android.apk`** (`arm64-v8a` / `armeabi-v7a` / `x86_64`, signed with the same release key for seamless upgrades).

### Build from Source

#### Linux / macOS (CMake + C++20)

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure
python3 tools/ci_report.py --cmake-dir build-cli
```

#### Windows (MinGW-w64 GCC 13+ / UCRT64)

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

python tools/build.py
./build/hmds.exe --selfcheck
python tools/nds_hd_check.py
./build/hmds.exe
```

#### Android (Gradle 8.7 + Android NDK)

```bash
python tools/build_android.py --build
```

---

## ⚖️ License & Legal Notice

- Licensed under the [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE). Third-party attributions and licenses are documented in [**THIRD_PARTY_NOTICES.md**](THIRD_PARTY_NOTICES.md).
- This repository **contains NO commercial game ROMs, proprietary BIOS images, or copyrighted game assets**. Files under `samples/` and `gba/` are minimal original open-source test fixtures.
- Y-Emulator is an independent open-source project not affiliated with Nintendo, Sony, Sega, SNK, Capcom, Bandai, or Marvelous.

---

<div align="center">
  <p>If <strong>Y-Emulator</strong> is useful to you, consider leaving a ⭐ <strong>Star</strong>!</p>
  <p><sub>This is not the final release — slow &amp; steady updates will continue · Built with C++20 · Maintained by <a href="https://github.com/OouHzj">OouHzj</a></sub></p>
</div>
