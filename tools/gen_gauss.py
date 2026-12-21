import re
src = open(r"tools/ref/fullsnes.txt", encoding="utf-8", errors="replace").read()
i = src.index("The Gauss table contains the following values (in hex):")
j = src.index("The gauss table is slightly bugged")
block = src[i:j]
vals = re.findall(r"\b([0-9A-F]{3})\b", block)
vals = [v for v in vals if len(v) == 3]
print("parsed", len(vals))
assert len(vals) == 512, len(vals)
out = ["// ============================================================================",
       "// sdsp_gauss.h —— ★ 第 112 轮：S-DSP 的 4 点高斯插值系数表（512 项）",
       "//",
       "// 出处：tools/ref/fullsnes.txt「4-Point Gaussian Interpolation」一节原文表格，",
       "// 由 tools/gen_gauss.py 自动解析生成（**不是手抄**，避免转录错误）。",
       "// 原文同时给出插值公式：i = 音高计数器 bit4-11（00h..FFh）",
       "//   out  = (gauss[0FFh-i] * oldest) SAR 10",
       "//   out += (gauss[1FFh-i] * older)  SAR 10",
       "//   out += (gauss[100h+i] * old)    SAR 10",
       "//   out += (gauss[000h+i] * new)    SAR 10",
       "//   out >>= 1                      （16 位结果转 15 位）",
       "// ============================================================================",
       "#pragma once",
       "#include \"../common.h\"",
       "",
       "static const u16 kGaussTab[512] = {"]
for k in range(0, 512, 16):
    row = ", ".join("0x%03X" % int(v, 16) for v in vals[k:k+16])
    out.append("    " + row + ",")
out.append("};")
open(r"src/core/sdsp_gauss.h", "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
print("wrote src/core/sdsp_gauss.h")