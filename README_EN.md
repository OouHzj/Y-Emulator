<div align="center">

<img src="assets/banner.png" alt="Y-Emulator Banner" width="100%" />

<h1>Y-Emulator</h1>

<p>
  <strong>From-Scratch, Zero-Dependency C++20 Multi-Core Retro Emulator</strong><br />
  <sub>18 Classic Console / Handheld / Arcade / Microcomputer Cores + J2ME · Windows &amp; Android · NDS HD 2.0 2K Engine</sub>
</p>

<p>
  <a href="README.md">简体中文</a> &nbsp;·&nbsp;
  <a href="README_EN.md"><strong>English</strong></a> &nbsp;·&nbsp;
  <a href="https://oouhzj.github.io/Y-Emulator/">Website</a> &nbsp;·&nbsp;
  <a href="https://github.com/OouHzj/Y-Emulator/releases">Releases</a> &nbsp;·&nbsp;
  <a href="docs/USER_GUIDE.md">User Guide</a>
</p>

<p>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0-10B981?style=for-the-badge" alt="License GPL-3.0" /></a>
  <a href="https://github.com/OouHzj/Y-Emulator/releases"><img src="https://img.shields.io/badge/Version-v1.3.0_(R1911)-0EA5E9?style=for-the-badge" alt="Version v1.3.0" /></a>
  <img src="https://img.shields.io/badge/Cores-18_%2B_J2ME-14B8A6?style=for-the-badge" alt="18 Cores + J2ME" />
  <img src="https://img.shields.io/badge/C%2B%2B20-Zero_Core_Deps-6366F1?style=for-the-badge" alt="C++20 Zero Core Deps" />
  <img src="https://img.shields.io/badge/Platforms-Win64_%7C_Android_%7C_Linux_%7C_macOS-1F2937?style=for-the-badge" alt="Platforms" />
  <img src="https://img.shields.io/badge/Regression_Gates-497_Passing-22C55E?style=for-the-badge" alt="497 Regression Gates" />
</p>

</div>

---

> 🌱 **Ongoing Development**: This release is not the final version — **Y-Emulator** will continue to receive steady, unhurried updates over time.

## ✨ Highlights

**Y-Emulator** (**Y**) is a cross-platform multi-system retro emulator engineered across **1,900+ iterative rounds** from raw CPU/PPU/SPU hardware logic up to modern native desktop & mobile frontends. No libretro wrappers, no external emulation core dependencies — just clean, deterministic C++20:

- 🎮 **18 Cores + J2ME Under One Unified C++20 Engine**: Shared core layer powering Windows x64, Android ARM64/ARMv7/x86_64, and Linux/macOS CLI — spanning NDS, GBA, GB/GBC, NES, SNES/SFC, Mega Drive, PS1, Saturn, N64, PCE, WSC, SMS, CPS1, CPS2, NeoGeo, MSX, ZX Spectrum, DOS, and J2ME (MIDP).
- 🎨 **NDS HD 2.0 External 2K Texture Engine**: Non-invasive display-layer replacement supporting 1×–6× (`1536×1152` per screen), 256-color extended palette BGs + OAM sprites, 16K high-speed texture atlases (`atlas.txt`), write-epoch key caching, and scanline run-merging with zero-redundancy 2D skip. **Native VRAM, ROMs, and save states remain 100% bit-identical.**
- 🖥️ **Modern Zero-Framework Win64 Frontend**: Pure Win32 + GDI+ dark emerald game library with in-place multi-file import, instant search, favorites & tags, read-only 2K atlas probing, translucent glass in-game HUD with live HD hit rate, XInput controller support, rewind, save states, and built-in Action Replay cheat engine + memory scanner.
- 📱 **Flagship Android Frontend (Pure Java + JNI + OpenGL ES)**: 36 dependency-free Java modules with OpenGL ES hardware shaders (Sharp Bilinear / CRT / LCD / Vibrant), low-latency AAudio, 120 Hz hardware PPU subframe interpolation, per-core adaptive virtual controls, free screen dragging, software lid/zero-permission mic blow/RTC offset, offline cheat database, and **automatic 2K pack loading on game start**.
- 🧪 **497 Automated Regression Gates**: Validated against 1,490,200 external 65816 CPU vectors, 3,000 SPC700 tests, self-authored diagnostic ROM fixtures, golden VRAM dual-hash guards, and save-state layout probes at a strict **0 compiler warnings** baseline.
- 🔒 **100% Offline & Privacy-First**: Zero telemetry, zero analytics, zero network calls, zero microphone or invasive runtime permissions.

---

## 🖼️ Gallery

### Windows Desktop Library & Android Real-Device Showcase

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/desktop-library.png" alt="Windows Modern GDI+ Game Library" width="100%" /><br />
      <sub><strong>Win64 Modern GDI+ Game Library</strong> · Hero showcase, instant search &amp; 2K pack toggle</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-home.png" alt="Android Landscape Game Library" width="100%" /><br />
      <sub><strong>Android Landscape Library</strong> (vivo V2199A) · Platform filters, sorting &amp; search</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="assets/android-2k-live.png" alt="Android 4x 1K Live 2K Pack Rendering" width="100%" /><br />
      <sub><strong>Android 4× 1K Live 2K Texture Rendering</strong> · 59.9 FPS measured (P95 15.66 ms)</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-timing.png" alt="Android NDS Tools & Frame Timing Card" width="100%" /><br />
      <sub><strong>NDS Tools Panel</strong> · Auto-load switch, auto scale-up, live hit % &amp; P95 frame telemetry</sub>
    </td>
  </tr>
</table>

### NDS HD 2.0 · 6× 2K Storybook Comparison (Left: Native / Right: External 2K Atlas)

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/hd2k-tent-compare.png" alt="NDS HD 2.0 Outdoor 6x Comparison" width="100%" /><br />
      <sub><strong>Full-Layer 6× Outdoor Remaster</strong> · Seamless terrain, foliage, props &amp; character sprites</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/hd2k-bag-compare.png" alt="NDS HD 2.0 Hand-Painted Bag Tools & Sprites 6x Comparison" width="100%" /><br />
      <sub><strong>OAM Sprites &amp; Vector UI</strong> · Hand-painted inventory tools, HUD icons &amp; crisp numerals</sub>
    </td>
  </tr>
</table>

> 💡 Try the interactive before/after slider live on the [**Y-Emulator Official Website**](https://oouhzj.github.io/Y-Emulator/#hd-showcase).

---

## 🏗️ Architecture Overview

```mermaid
flowchart TB
    subgraph Cores["Emulation Cores · C++20 Zero Core Dependencies (src/core/)"]
        direction LR
        C1["Handhelds<br/>NDS · GBA · GB/GBC · WSC"]
        C2["Home Consoles<br/>NES · SFC/SNES · MD · PCE · SMS · PS1 · SS · N64"]
        C3["Arcade, Micros &amp; JVM<br/>CPS1 · CPS2 · NeoGeo · MSX · ZX · DOS · J2ME"]
    end

    subgraph Engine["Unified Core Bus (yeng)"]
        direction LR
        V["Video Pipeline<br/>Frame Sync · PPU Subframe Interp"]
        HD["NDS HD 2.0 Layer<br/>ROM Fingerprint Isolation · 16K Atlas<br/>Zero-Redundancy 2D Skip"]
        A["48kHz AudioDsp<br/>Stereo Mix · Soft Limiter · Resampler"]
        S["State &amp; Tools<br/>Save States · Rewind · Cheats · Scanner"]
    end

    subgraph Shells["Native Frontends"]
        direction LR
        W["Windows x64<br/>Win32 + GDI+ Library<br/>waveOut / XInput"]
        M["Android<br/>36 Pure-Java Modules + JNI<br/>OpenGL ES + AAudio"]
        L["Linux / macOS<br/>CMake Headless CLI<br/>+ Optional SDL2 Shell"]
    end

    Cores --> Engine
    Engine --> Shells
```

---

## 📊 Real-Device & Desktop Benchmarks (R1911)

### Android Real-Device Timing (vivo V2199A · ARM64 · 60 Hz · 3,802-Tile 2K Atlas)

| Scale | Per-Screen Output | GL Upload / Frame | Measured FPS | Frame P95 | Sim / Display P95 | GL Upload P95 | Verdict |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :--- |
| **2× HD** | `512 × 384` | 0.75 MiB | **59.9–60.0** | **14.86 ms** | 12.25 / 2.88 ms | 0.19 ms | Full 60 fps |
| **3× Ultra** | `768 × 576` | 1.69 MiB | **59.9–60.0** | **14.72 ms** | 11.64 / 3.30 ms | 0.33 ms | **Full 60 fps (Auto-upgrade default)** |
| **4× 2D (1K)** | `1024 × 768` | 3.00 MiB | **59.9** | **15.66 ms** | 11.28 / 4.76 ms | 0.55 ms | **Full 60 fps (1K real-device sweet spot)** |
| **6× 2D (2K)** | `1536 × 1152` | 6.75 MiB | **59.0** | **17.97 ms** | 11.35 / 6.75 ms | 0.95 ms | Near-60 fps (within 1.27 ms of budget) |

### Win64 Zero-Redundancy 2K Composition Speedup (`tools/nds_hd_bench.py`, 60 frames, 8/8 Bitwise-Identical)

| Scale (3,802-Tile Pack) | Compose Median | Compose P95 | Speedup | Total Frame P95 |
| :---: | :---: | :---: | :---: | :---: |
| **2×** | 1.552 → **1.381 ms** | 1.651 → 1.800 ms | **-11.0%** (median) | 7.389 ms |
| **3×** | 1.648 → **1.332 ms** | 1.843 → **1.412 ms** | **-23.4%** (P95) | **6.499 ms** |
| **4×** | 2.447 → **1.968 ms** | 2.578 → **2.153 ms** | **-16.5%** (P95) | **7.396 ms** |
| **6× (2K)** | 3.321 → **2.638 ms** | 3.497 → **2.838 ms** | **-18.9%** (P95) | **7.818 ms** |

---

## 🚀 Getting Started & Building

### Prebuilt Binaries

Download portable releases from [**GitHub Releases**](https://github.com/OouHzj/Y-Emulator/releases):
- **Windows x64**: Extract and launch `hmds.exe`, then click `+ Add Game` to add your legally dumped ROMs.
- **Android APK**: Install `Y-1.1911-arm64-release.apk` (`arm64-v8a` / `armeabi-v7a` / `x86_64`) and import ROMs from local storage.

### Build from Source

#### Windows (MinGW-w64 GCC 13+ / UCRT64)

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

python tools/build.py
./build/hmds.exe --selfcheck
./build/hmds.exe
```

#### Linux / macOS (CMake + C++20)

```bash
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli -j

# Verify deterministic core execution with bundled open-source test fixture
./build-cli/ycore-cli --core md --rom gba/hmds-mddemo.bin --frames 60 --hash
```

#### Android (Gradle 8.7 + Android NDK)

```bash
python tools/build_android.py --build
# Or build directly inside android/ with Android SDK & NDK configured
```

---

## ⚖️ License & Disclaimer

- Licensed under the [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE).
- **Legal Notice**: This repository **contains NO commercial game ROMs, proprietary BIOS images, or copyrighted game assets**. All files under `samples/` and `gba/` are original minimal open-source test fixtures authored solely for deterministic hardware verification.
- Y-Emulator is an independent community open-source project and is not affiliated with Nintendo, Sony, Sega, SNK, Capcom, Bandai, or Marvelous.

---

<div align="center">
  <p>If <strong>Y-Emulator</strong> inspires you or helps your work, consider leaving a ⭐ <strong>Star</strong>!</p>
  <p><sub>This is not the final release — slow &amp; steady updates will continue · Crafted in C++20 · Maintained by <a href="https://github.com/OouHzj">OouHzj</a></sub></p>
</div>
