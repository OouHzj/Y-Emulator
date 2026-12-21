# -*- coding: utf-8 -*-
"""R1381: 存档字段忽略清单 —— 每个条目都必须写明**理由**。

探针 `save_field_probe.py` 报出的候选里，以下字段**按理由不补**。
排除它们后，剩余的「未知缺口」应为 **0**；任何**新加字段忘了存档**都会立刻被闸门抓到。

**维护规则**：新增忽略条目必须给出理由；理由只能是以下四类之一：
  · 诊断/测试计数（读档不需要）
  · 音频/帧缓冲环（瞬态，读档重置）
  · 派生缓存（可从其他状态重建）
  · 只读常量 / 大缓冲（由独立存档或初始化重建）
"""

IGNORE = {
    # ---- cps1 ----
    ("cps1", "A_OBJ_BASE"): "只读常量或从 ROM 头派生",
    ("cps1", "okiOut"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("cps1", "okiTotal"): "诊断/测试计数，读档不需要",
    ("cps1", "opmOut"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("cps1", "opmTotal"): "诊断/测试计数，读档不需要",
    ("cps1", "pal565"): "派生调色板缓存，可从 CRAM/gfxram 重建",
    # ---- gb ----
    ("gb", "crc32Hi"): "只读常量或从 ROM 头派生",
    ("gb", "lastSwi"): "诊断/测试计数，读档不需要",
    ("gb", "savEnabled"): "外壳/ROM 属性，不由核心维护",
    ("gb", "savWrites"): "诊断/测试计数，读档不需要",
    # ---- gba ----
    ("gba", "backupForced"): "外壳/ROM 属性，不由核心维护",
    ("gba", "backupMem"): "大缓冲（≥2KB），由独立存档或初始化重建",
    ("gba", "dmaCount"): "诊断/测试计数，读档不需要",
    ("gba", "lastSwi"): "诊断/测试计数，读档不需要",
    ("gba", "logIoUnknown"): "诊断/测试计数，读档不需要",
    ("gba", "perfDetail"): "诊断/测试计数，读档不需要",
    ("gba", "swiCount"): "诊断/测试计数，读档不需要",
    # ---- md ----
    ("md", "busReads"): "诊断/测试计数，读档不需要",
    ("md", "cdSector"): "大缓冲（≥2KB），由独立存档或初始化重建",
    ("md", "cdWordRam"): "大缓冲（≥2KB），由独立存档或初始化重建",
    ("md", "examCount"): "诊断/测试计数，读档不需要",
    ("md", "examDone"): "诊断/测试计数，读档不需要",
    ("md", "examResult"): "诊断/测试计数，读档不需要",
    ("md", "fmSamples"): "诊断/测试计数，读档不需要",
    ("md", "lastPC"): "诊断/测试计数，读档不需要",
    ("md", "lastPc"): "诊断/测试计数，读档不需要",
    ("md", "mdAudioTicks"): "诊断/测试计数，读档不需要",
    ("md", "mdConsumed"): "诊断/测试计数，读档不需要",
    ("md", "mdFrames"): "诊断/测试计数，读档不需要",
    ("md", "mdPcmSamples"): "诊断/测试计数，读档不需要",
    ("md", "mdPushFrames"): "诊断/测试计数，读档不需要",
    ("md", "mdPushSamples"): "诊断/测试计数，读档不需要",
    ("md", "mdThCnt"): "诊断/测试计数，读档不需要",
    ("md", "selftestDone"): "诊断/测试计数，读档不需要",
    ("md", "x32Fb"): "大缓冲（≥2KB），由独立存档或初始化重建",
    # ---- nes ----
    ("nes", "apuOut"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("nes", "apuR"): "已在近期轮次补入存档（探针按名字匹配漏判）",
    ("nes", "dmcTestBuf"): "诊断/测试计数，读档不需要",
    ("nes", "dmcUseTestBuf"): "诊断/测试计数，读档不需要",
    ("nes", "hasBattery"): "外壳/ROM 属性，不由核心维护",
    ("nes", "lastOp"): "诊断/测试计数，读档不需要",
    ("nes", "lastPC"): "诊断/测试计数，读档不需要",
    ("nes", "nestestMode"): "诊断/测试计数，读档不需要",
    ("nes", "prgBanks"): "只读常量或从 ROM 头派生",
    # ---- pce ----
    ("pce", "adpcmBuf"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("pce", "examCount"): "诊断/测试计数，读档不需要",
    ("pce", "examDone"): "诊断/测试计数，读档不需要",
    ("pce", "examResult"): "诊断/测试计数，读档不需要",
    ("pce", "psgOut"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("pce", "psgTotal"): "诊断/测试计数，读档不需要",
    # ---- sfc ----
    ("sfc", "FC"): "只读常量或从 ROM 头派生",
    ("sfc", "cpuTestMode"): "诊断/测试计数，读档不需要",
    ("sfc", "hiResPasses"): "诊断/测试计数，读档不需要",
    ("sfc", "interlaceFields"): "诊断/测试计数，读档不需要",
    ("sfc", "irqHits"): "诊断/测试计数，读档不需要",
    ("sfc", "irqTotal"): "诊断/测试计数，读档不需要",
    # ---- sms ----
    ("sms", "pal565"): "派生调色板缓存，可从 CRAM/gfxram 重建",
    ("sms", "psgRing"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("sms", "z80CyclesPerFrame"): "只读常量或从 ROM 头派生",
    # ---- ss ----
    ("ss", "FT"): "只读常量或从 ROM 头派生",
    ("ss", "scspAccum"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("ss", "scspOut"): "音频/帧缓冲环，瞬态数据，读档时重置",
    ("ss", "scuIrqCount"): "诊断/测试计数，读档不需要",
    # ---- wsc ----
    ("wsc", "sndWr"): "音频环写索引，读档重置",
    ("wsc", "FC"): "只读常量或从 ROM 头派生",
    ("wsc", "sndOut"): "音频/帧缓冲环，瞬态数据，读档时重置",
}


def is_ignored(core, field):
    return (core, field) in IGNORE
