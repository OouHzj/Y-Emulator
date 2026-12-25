# Third-Party Components & License Notices

Y-Emulator is licensed as a whole under the [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE).
While the majority of the emulator cores, engine glue, UI frontends, and NDS HD 2.0 renderer are original code written for this project, Y-Emulator directly incorporates and adapts the following open-source third-party components in `src/core/`.

All binary releases of Y-Emulator include both `LICENSE` and this `THIRD_PARTY_NOTICES.md` file alongside corresponding source availability in this repository.

---

## Summary Table

| Component | Version | Upstream Author / Copyright | License | Location in Repo | Used By |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Musashi** | 4.60 | Karl Stenerud | MIT License | `src/core/md_m68kcpu.cpp`, `src/core/md_m68k_cpu/*`, `src/core/m68k*.h`, `src/core/md_m68k*.{h,c,cpp}` | MD, CPS1, CPS2, NeoGeo (Motorola 68000 CPU) |
| **MAME PMMU Helper** *(bundled with Musashi)* | — | R. Belmont; Nicola Salmoria & the MAME Team | BSD-3-Clause / GPL-2.0-or-later *(upstream MAME relicensing)* | `src/core/m68kmmu.h` | Included by Musashi 680x0 core |
| **Nuked-OPM** | 1.0 | Nuke.YKT | LGPL-2.1-or-later | `src/core/opm.c`, `src/core/opm.h` | CPS1 (Yamaha YM2151 FM audio) |
| **Berkeley SoftFloat** *(bundled with Musashi FPU)* | Release 2b | John R. Hauser (ICSI / UC Berkeley) | SoftFloat 2b Permissive Notice | `src/core/softfloat/*` | Musashi 68881/68040 FPU support |

### License Compatibility & Binary Distribution Notes

- **Musashi (MIT)** is permissive and fully compatible with GPL-3.0.
- **Nuked-OPM (LGPL-2.1-or-later)** is compatible with GPL-3.0 (LGPL-2.1 Section 3 permits redistribution under GPL, and Y-Emulator distributes complete corresponding source code under GPL-3.0).
- **Berkeley SoftFloat (Release 2b)** permits derivative works (including redistribution under GPL-3.0) provided the derivative-work notice and the four-paragraph copyright/disclaimer text below are prominently retained.
- **MAME `m68kmmu.h`** originates from MAME (bundled upstream inside Musashi v4.60). Upstream MAME relicensed its codebase to BSD-3-Clause / GPL-2.0-or-later in 2016, compatible with GPL-3.0.

---

## 1. Musashi (Version 4.60)

- **Files**: `src/core/md_m68kcpu.cpp`, `src/core/md_m68k_cpu/m68kops.cpp`, `src/core/md_m68k_cpu/m68kops.h`, `src/core/m68k.h`, `src/core/m68kconf.h`, `src/core/m68kcpu.h`, `src/core/md_m68k.h`, `src/core/md_m68kconf.h`, `src/core/md_m68kcpu.h`, `src/core/md_m68kfpu.cpp`, `src/core/md_m68k_in.cpp` (and reference C originals)
- **Derivative Notice**: Y-Emulator adapts Musashi v4.60 with bus-hook routing (`g_m68kAlt`) so a single 68000 emulation core serves Mega Drive, CPS1, CPS2, and NeoGeo cores.

```text
                                 MUSASHI
                               Version 4.60

A portable Motorola M680x0 processor emulation engine.
Copyright Karl Stenerud.  All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

---

## 2. MAME PMMU Helper (`m68kmmu.h`)

- **File**: `src/core/m68kmmu.h`
- **Source**: Bundled upstream with Musashi v4.60 (`m68kmmu.h`).

```text
m68kmmu.h - PMMU implementation for 68851/68030/68040

By R. Belmont

Copyright Nicola Salmoria and the MAME Team.
Visit http://mamedev.org for licensing and usage restrictions.
```

---

## 3. Nuked-OPM (Version 1.0)

- **Files**: `src/core/opm.c`, `src/core/opm.h`
- **Upstream**: Nuked-OPM (`https://github.com/nukeykt/Nuked-OPM`)
- **License**: GNU Lesser General Public License v2.1 or later (`LGPL-2.1-or-later`)

```text
Nuked OPM
Copyright (C) 2020, 2026 Nuke.YKT

This file is part of Nuked OPM.

Nuked OPM is free software: you can redistribute it and/or modify
it under the terms of the GNU Lesser General Public License as
published by the Free Software Foundation, either version 2.1
of the License, or (at your option) any later version.

Nuked OPM is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Lesser General Public License for more details.

You should have received a copy of the GNU Lesser General Public License
along with Nuked OPM. If not, see <https://www.gnu.org/licenses/>.

Nuked OPM emulator.
Thanks:
    John McMaster (siliconpr0n.org):
        YM2151 and other FM chip decaps and die shots.
    gtr3qq (https://github.com/gtr3qq):
        YM2164 decap
```

---

## 4. Berkeley SoftFloat (Release 2b)

- **Files**: `src/core/softfloat/softfloat.cpp`, `src/core/softfloat/softfloat.h`, `src/core/softfloat/milieu.h`, `src/core/softfloat/softfloat-macros`, `src/core/softfloat/softfloat-specialize`, `src/core/softfloat/softfloat.c`
- **Prominent Derivative-Work Notice**: The files under `src/core/softfloat/` are a derivative integration of John R. Hauser's SoftFloat Release 2b, adapted (via Musashi) to compile as C++20 within Y-Emulator. Per the SoftFloat Release 2b license terms, the four original notice paragraphs are reproduced verbatim below:

```text
This C source file is part of the SoftFloat IEC/IEEE Floating-point Arithmetic
Package, Release 2b.

Written by John R. Hauser.  This work was made possible in part by the
International Computer Science Institute, located at Suite 600, 1947 Center
Street, Berkeley, California 94704.  Funding was partially provided by the
National Science Foundation under grant MIP-9311980.  The original version
of this code was written as part of a project to build a fixed-point vector
processor in collaboration with the University of California at Berkeley,
overseen by Profs. Nelson Morgan and John Wawrzynek.  More information
is available through the Web page `http://www.cs.berkeley.edu/~jhauser/
arithmetic/SoftFloat.html'.

THIS SOFTWARE IS DISTRIBUTED AS IS, FOR FREE.  Although reasonable effort has
been made to avoid it, THIS SOFTWARE MAY CONTAIN FAULTS THAT WILL AT TIMES
RESULT IN INCORRECT BEHAVIOR.  USE OF THIS SOFTWARE IS RESTRICTED TO PERSONS
AND ORGANIZATIONS WHO CAN AND WILL TAKE FULL RESPONSIBILITY FOR ALL LOSSES,
COSTS, OR OTHER PROBLEMS THEY INCUR DUE TO THE SOFTWARE, AND WHO FURTHERMORE
EFFECTIVELY INDEMNIFY JOHN HAUSER AND THE INTERNATIONAL COMPUTER SCIENCE
INSTITUTE (possibly via similar legal warning) AGAINST ALL LOSSES, COSTS, OR
OTHER PROBLEMS INCURRED BY THEIR CUSTOMERS AND CLIENTS DUE TO THE SOFTWARE.

Derivative works are acceptable, even for commercial purposes, so long as
(1) the source code for the derivative work includes prominent notice that
the work is derivative, and (2) the source code includes prominent notice with
these four paragraphs for those parts of this code that are retained.
```
