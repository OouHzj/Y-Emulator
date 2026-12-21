// ============================================================================
// src/exams/exams_common.h —— R1775/R1778: 从 src/main.cpp 拆出的独立考卷公共头
//   仅被桌面端考卷单元（src/exams/*.cpp）包含，不进入 src/core/ 或 --cli 产物。
// ============================================================================
#pragma once

#include "common.h"
#include "version.h"
#include "core/nds.h"
#include "core/core_api.h"
#include "core/core_registry.h"
#include "core/ss.h"
#include "core/ss_cd.h"
#include "core/cps1.h"
#include "core/sms.h"
#include "core/msx_exam.h"
#include "core/psx.h"
#include "core/psx_sweep.h"
#include "core/psx_wav.h"
#include "core/psx_gte.h"
#include "core/psx_gpu.h"
#include "core/psx_spu.h"
#include "core/psx_cd.h"
#include "core/gba.h"
#include "core/gb.h"
#include "core/nes.h"
#include "core/md.h"
#include "core/pce.h"
#include "core/wsc.h"
#include "core/sfc.h"
#include "core/n64.h"
#include "core/dos.h"
#include "core/neogeo.h"
#include "core/cps2.h"
#include "core/sdsp.h"
#include "core/spc700.h"
#include "core/classfile.h"
#include "core/zipfile.h"
#include "core/jvm.h"
#include "core/midp.h"
#include "core/rms.h"
#include "core/png.h"
#include "core/engine.h"
#include "core/json.h"
#include "ui/memstat.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

extern SMS g_sms;
extern SS g_ss;
extern NeoGeo g_neo;
extern CPS2 g_cps2core;
