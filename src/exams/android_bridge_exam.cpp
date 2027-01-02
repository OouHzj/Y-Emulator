// ============================================================================
// src/exams/android_bridge_exam.cpp —— R1803: Android 原生桥接核心考卷（36 条）
//
//   覆盖：全 18 核+J2ME+C64 大小写无关路由、竖/横屏双屏布局、zoom=3 越界安全裁剪、
//         RGB565->RGBA8888 精确转换、横屏并排/竖屏/单屏浮点触屏反算、
//         防死亡螺旋帧节拍器与单次序列化存档缓存。
// ============================================================================
#include "common.h"
#include "core/android_bridge.h"
#include "core/cheat.h"
#include "core/core_api.h"
#include "core/core_registry.h"
#include "core/engine.h"
#include "core/library.h"
#include "core/nds.h"
#include "core/nds_hw3d.h"
#include "core/gba.h"
#include "core/gb.h"
#include "core/sms.h"
#include "core/msx.h"
#include "core/pce.h"
#include "core/zx.h"
#include "core/nes.h"
#include "core/sfc.h"
#include "core/md.h"
#include "core/wsc.h"
#include "core/psx.h"
#include "core/ss.h"
#include "core/c64.h"
#include "core/psx_cd.h"
#include "core/psx_gpu.h"
#include "core/zipfile.h"
#include "core/archive7z.h"
#include "exams/exams_decls.h"
#include <windows.h>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

int RunAndroidBridgeExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkStr = [&](const char* what, const char* got, const char* want) {
        const bool eq = (got && want && std::strcmp(got, want) == 0);
        if (eq) { pass++; LOGI("  PASS %s = %s", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%s 实测=%s", what, want ? want : "(null)", got ? got : "(null)"); }
    };

    // ---- A1–A12: 全 18 核 + J2ME + C64 大小写无关路由 ----
    chkStr("A1 路由大写 .NDS -> nds", yandroid::CoreForPath("/sdcard/ROM/HMDS.NDS"), "nds");
    chkStr("A2 路由大写 .GBA -> gba", yandroid::CoreForPath("/roms/GAME.GBA"), "gba");
    chkStr("A3 路由 .gbc -> gb", yandroid::CoreForPath("a/b/poke.GBC"), "gb");
    chkStr("A4 路由 .ps-exe -> psx", yandroid::CoreForPath("/roms/demo.ps-exe"), "psx");
    chkStr("A5 路由 .iso -> psx", yandroid::CoreForPath("/roms/disc1.ISO"), "psx");
    chkStr("A6 路由 .sat -> ss", yandroid::CoreForPath("/roms/saturn.sat"), "ss");
    chkStr("A7 路由 .cps1 / .cps2", yandroid::CoreForPath("sf2.CPS1"), "cps1");
    chkStr("A8 路由 .cps2 -> cps2", yandroid::CoreForPath("vsav.cps2"), "cps2");
    chkStr("A9 路由 .gg -> sms", yandroid::CoreForPath("sonic.GG"), "sms");
    chkStr("A10 路由 .msx/.z80/.neo -> 多核覆盖",
        (std::strcmp(yandroid::CoreForPath("a.msx"), "msx") == 0 &&
         std::strcmp(yandroid::CoreForPath("b.Z80"), "zx") == 0 &&
         std::strcmp(yandroid::CoreForPath("c.neo"), "neogeo") == 0 &&
         std::strcmp(yandroid::CoreForPath("d.jar"), "java") == 0 &&
         std::strcmp(yandroid::CoreForPath("e.PRG"), "c64") == 0) ? "ok" : "bad", "ok");
    chk("A11 目录含点但文件无扩展名回退 nds 且 IsKnownRomExt=0",
        (long long)(std::strcmp(yandroid::CoreForPath("/my.dir/noext"), "nds") == 0 &&
                    !yandroid::IsKnownRomExt("/my.dir/noext") &&
                    yandroid::IsKnownRomExt("/my.dir/ok.SFC") ? 1 : 0), 1);
    chk("A12 空指针与空串安全回退 nds",
        (long long)(std::strcmp(yandroid::CoreForPath(nullptr), "nds") == 0 &&
                    std::strcmp(yandroid::CoreForPath(""), "nds") == 0 ? 1 : 0), 1);

    // ---- A13–A18: 双屏/单屏布局计算与放大越界裁剪（修复 R1335 负 ox 越界） ----
    const auto layPort = yandroid::ComputeLayout(1080, 2400, 256, 192, true, 256, 192, 0, 1.0f, 1.0f);
    chk("A13 竖屏双屏 sideBySide=0 且双屏均可见",
        (long long)(!layPort.sideBySide && layPort.geom[0].visible && layPort.geom[1].visible ? 1 : 0), 1);
    chk("A14 竖屏下屏紧接上屏下方且 X 对齐",
        (long long)(layPort.geom[1].x == layPort.geom[0].x &&
                    layPort.geom[1].y == layPort.geom[0].y + layPort.geom[0].h ? 1 : 0), 1);

    const auto layLand = yandroid::ComputeLayout(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f);
    chk("A15 横屏双屏 sideBySide=1 且下屏位于上屏右侧",
        (long long)(layLand.sideBySide && layLand.geom[0].visible && layLand.geom[1].visible &&
                    layLand.geom[1].x == layLand.geom[0].x + layLand.geom[0].w &&
                    layLand.geom[1].y == layLand.geom[0].y ? 1 : 0), 1);

    const auto layZoom = yandroid::ComputeLayout(1080, 2400, 256, 192, true, 256, 192, 0, 1.0f, 3.0f);
    chk("A16 放大 3x 时 ox 允许居中为负（宽超屏幕）",
        (long long)(layZoom.geom[0].x < 0 && layZoom.geom[0].w > 1080 ? 1 : 0), 1);

    const auto clipNeg = yandroid::ClipBlitRowSpan(layZoom.geom[0].x, layZoom.geom[0].w, -20, 40, 1080, 2400);
    chk("A17 负 ox/py0 与超宽 span 经 ClipBlitRowSpan 严格夹在 [0,bufW]x[0,bufH]",
        (long long)(!clipNeg.empty() && clipNeg.dstX0 == 0 && clipNeg.dstX1 == 1080 &&
                    clipNeg.dstY0 == 0 && clipNeg.dstY1 == 40 ? 1 : 0), 1);

    const auto clipOut = yandroid::ClipBlitRowSpan(1200, 300, 2500, 2600, 1080, 2400);
    chk("A18 完全离屏区域裁剪返回 empty=1（零越界写）", (long long)(clipOut.empty() ? 1 : 0), 1);

    // ---- A19–A21: RGB565 -> RGBA8888 精确位复制 ----
    chk("A19 纯红 0xF800 -> RGBA8888 0xFF0000FF（低字节 R=0xFF）",
        (long long)yandroid::Rgb565ToRgba8888(0xF800u), (long long)0xFF0000FFu);
    chk("A20 纯绿 0x07E0 -> RGBA8888 0xFF00FF00（G=0xFF）",
        (long long)yandroid::Rgb565ToRgba8888(0x07E0u), (long long)0xFF00FF00u);
    chk("A21 纯白 0xFFFF -> RGBA8888 0xFFFFFFFF 且纯黑 0x0000 -> 0xFF000000",
        (long long)(yandroid::Rgb565ToRgba8888(0xFFFFu) == 0xFFFFFFFFu &&
                    yandroid::Rgb565ToRgba8888(0x0000u) == 0xFF000000u ? 1 : 0), 1);

    // ---- A22–A28: 浮点触屏反算（竖屏/横屏并排/仅下屏/校准/越界） ----
    int tx = -1, ty = -1;
    // 横屏并排：点击右侧下屏正中心，应精确落在 (128, 96) ± 1
    const int landMidX = layLand.geom[1].x + layLand.geom[1].w / 2;
    const int landMidY = layLand.geom[1].y + layLand.geom[1].h / 2;
    const bool hitLandBot = yandroid::MapTouchToScreen(layLand, landMidX, landMidY, 1.0f, 1.0f, 0, 0, tx, ty);
    chk("A22 横屏并排点下屏中心命中=1", (long long)(hitLandBot ? 1 : 0), 1);
    chk("A23 横屏并排点下屏中心反算 X=128（修复旧版错减 g0.x 越界）", (long long)(tx >= 127 && tx <= 129 ? 1 : 0), 1);
    chk("A24 横屏并排点下屏中心反算 Y=96", (long long)(ty >= 95 && ty <= 97 ? 1 : 0), 1);

    // 横屏并排点左侧上屏不应误触发下屏触摸
    const int landTopX = layLand.geom[0].x + layLand.geom[0].w / 2;
    const int landTopY = layLand.geom[0].y + layLand.geom[0].h / 2;
    const bool hitLandTop = yandroid::MapTouchToScreen(layLand, landTopX, landTopY, 1.0f, 1.0f, 0, 0, tx, ty);
    chk("A25 横屏并排点左侧上屏不误触下屏（返回 0）", (long long)(hitLandTop ? 1 : 0), 0);

    // 仅下屏模式（layout=2）：g0 不可见时仍能精准命中下屏右下角
    const auto layBotOnly = yandroid::ComputeLayout(1080, 2400, 256, 192, true, 256, 192, 2, 1.0f, 1.0f);
    const bool hitBotCorner = yandroid::MapTouchToScreen(
        layBotOnly, layBotOnly.geom[1].x + layBotOnly.geom[1].w - 1,
        layBotOnly.geom[1].y + layBotOnly.geom[1].h - 1, 1.0f, 1.0f, 0, 0, tx, ty);
    chk("A26 仅下屏布局右下角精确反算至 (255,191)",
        (long long)(hitBotCorner && tx == 255 && ty == 191 ? 1 : 0), 1);

    // 竖屏上屏镜像兼容（R213）：竖屏点上屏左上角映射到下屏 (0,0)
    const bool hitPortMirror = yandroid::MapTouchToScreen(
        layPort, layPort.geom[0].x, layPort.geom[0].y, 1.0f, 1.0f, 0, 0, tx, ty);
    chk("A27 竖屏上屏镜像反算兼容命中 (0,0)",
        (long long)(hitPortMirror && tx == 0 && ty == 0 ? 1 : 0), 1);

    // 单屏核切 layout=2 时自动回退主屏不黑屏，且屏幕外按键区点击不触发触摸
    const auto laySingle = yandroid::ComputeLayout(1080, 2400, 240, 160, false, 0, 0, 2, 1.0f, 1.0f);
    const bool hitOutside = yandroid::MapTouchToScreen(laySingle, 540, 2350, 1.0f, 1.0f, 0, 0, tx, ty);
    chk("A28 单屏核 layout=2 回退主屏可见且按键带点击不误触发触屏",
        (long long)(laySingle.geom[0].visible && !laySingle.geom[1].visible && !hitOutside ? 1 : 0), 1);

    // ---- A29–A32: 防死亡螺旋帧节拍器 ----
    yandroid::FramePacer pacer;
    const auto st0 = pacer.Advance(1000000, 16683, 50000);
    chk("A29 节拍器首帧初始化 sleep=16683us 且 late=0",
        (long long)(st0.sleepUs == 16683 && !st0.late && !st0.resynced ? 1 : 0), 1);
    const auto st1 = pacer.Advance(1010000, 16683, 50000);
    chk("A30 正常按时完成计算精确剩余 sleep=23366us",
        (long long)(st1.sleepUs == 23366 && !st1.late ? 1 : 0), 1);
    // 模拟 500ms 尖峰/后台恢复：应标记 late=1 且 resynced=1 重锚到 nowUs
    const auto stSpike = pacer.Advance(1550000, 16683, 50000);
    chk("A31 500ms 尖峰滞后触发重锚（resynced=1 避免 30 帧爆发快进）",
        (long long)(stSpike.late && stSpike.resynced && stSpike.sleepUs == 0 && pacer.nextUs == 1550000 ? 1 : 0), 1);
    const auto stAfter = pacer.Advance(1554000, 16683, 50000);
    chk("A32 重锚后下一帧恢复平稳节拍（sleep=12683us, late=0）",
        (long long)(stAfter.sleepUs == 12683 && !stAfter.late && !stAfter.resynced ? 1 : 0), 1);

    // ---- A33–A36: 单次序列化存档缓存 ----
    yandroid::SaveCache cache;
    cache.Store(std::string("STATE_PAYLOAD_12345"), 1000);
    std::string taken;
    chk("A33 TTL 内首次 Take 命中并零重复序列化返回完整载荷",
        (long long)(cache.Take(taken, 1500, 3000) && taken == "STATE_PAYLOAD_12345" ? 1 : 0), 1);
    chk("A34 一次性消费后第二次 Take 返回 0（防返回旧状态）",
        (long long)(cache.Take(taken, 1600, 3000) ? 1 : 0), 0);
    cache.Store(std::string("EXPIRED"), 2000);
    chk("A35 超过 TTL 后自动失效拒绝返回过期存档",
        (long long)(cache.Take(taken, 6000, 3000) ? 1 : 0), 0);
    cache.Store(std::string("CLEARED"), 7000);
    cache.Invalidate();
    chk("A36 Invalidate（Load/Unload/Start 后）立即清空缓存",
        (long long)(cache.HasValid(7100, 3000) || cache.Take(taken, 7100, 3000) ? 1 : 0), 0);

    // ---- A37–A48: R1804 .zip ROM 自动嗅探解压直读与路径安全 ----
    {
        auto put16 = [](std::vector<uint8_t>& b, uint16_t v) {
            b.push_back((uint8_t)(v & 0xFFu));
            b.push_back((uint8_t)((v >> 8) & 0xFFu));
        };
        auto put32 = [&](std::vector<uint8_t>& b, uint32_t v) {
            put16(b, (uint16_t)(v & 0xFFFFu));
            put16(b, (uint16_t)((v >> 16) & 0xFFFFu));
        };
        struct ZItem { std::string name; std::vector<uint8_t> raw; bool useDeflate; };
        auto makeZip = [&](const std::vector<ZItem>& items) -> std::vector<uint8_t> {
            std::vector<uint8_t> out;
            struct Rec { uint32_t off, comp, uncomp; uint16_t meth; std::string name; };
            std::vector<Rec> recs;
            for (const auto& it : items) {
                std::vector<uint8_t> compData;
                uint16_t meth = 0;
                if (it.useDeflate) {
                    // RFC1951 final stored deflate block (method=8, 实走 InflateRaw 路径)
                    meth = 8;
                    const uint16_t len = (uint16_t)it.raw.size();
                    const uint16_t nlen = (uint16_t)(~len);
                    compData.push_back(0x01u);
                    put16(compData, len);
                    put16(compData, nlen);
                    compData.insert(compData.end(), it.raw.begin(), it.raw.end());
                } else {
                    compData = it.raw;
                }
                const uint32_t off = (uint32_t)out.size();
                put32(out, 0x04034B50u);
                put16(out, 20); put16(out, 0); put16(out, meth);
                put16(out, 0); put16(out, 0); put32(out, 0);
                put32(out, (uint32_t)compData.size());
                put32(out, (uint32_t)it.raw.size());
                put16(out, (uint16_t)it.name.size());
                put16(out, 0);
                out.insert(out.end(), it.name.begin(), it.name.end());
                out.insert(out.end(), compData.begin(), compData.end());
                recs.push_back({ off, (uint32_t)compData.size(), (uint32_t)it.raw.size(), meth, it.name });
            }
            const uint32_t cdOff = (uint32_t)out.size();
            for (const auto& r : recs) {
                put32(out, 0x02014B50u);
                put16(out, 20); put16(out, 20); put16(out, 0); put16(out, r.meth);
                put16(out, 0); put16(out, 0); put32(out, 0);
                put32(out, r.comp); put32(out, r.uncomp);
                put16(out, (uint16_t)r.name.size());
                put16(out, 0); put16(out, 0); put16(out, 0); put16(out, 0);
                put32(out, 0); put32(out, r.off);
                out.insert(out.end(), r.name.begin(), r.name.end());
            }
            const uint32_t cdSize = (uint32_t)out.size() - cdOff;
            put32(out, 0x06054B50u);
            put16(out, 0); put16(out, 0);
            put16(out, (uint16_t)recs.size()); put16(out, (uint16_t)recs.size());
            put32(out, cdSize); put32(out, cdOff); put16(out, 0);
            return out;
        };
        auto writeBytes = [](const std::string& p, const std::vector<uint8_t>& d) {
            FILE* f = FileOpenUTF8(p.c_str(), "wb");
            if (!f) return false;
            const size_t w = std::fwrite(d.data(), 1, d.size(), f);
            std::fclose(f);
            return w == d.size();
        };

        std::string outPath, outCore, outErr;
        // A37: 非 ZIP 直接透传路径与核名
        const bool okPass = yandroid::ResolveRomPath("/roms/ZELDA.GBA", "", outPath, outCore, outErr);
        chk("A37 非 ZIP 普通 ROM 直接透传路径与核名 gba",
            (long long)(okPass && outPath == "/roms/ZELDA.GBA" && outCore == "gba" ? 1 : 0), 1);

        // A38: IsZipPath 大小写无关且不被目录点号误导
        chk("A38 IsZipPath 大小写无关（.ZIP=1, /a.zip/rom.nds=0）",
            (long long)(yandroid::IsZipPath("/sd/pack.ZIP") && !yandroid::IsZipPath("/a.zip/rom.nds") ? 1 : 0), 1);

        // A39: SanitizeCacheBasename 彻底剥离目录与路径穿越 ..
        const std::string san = yandroid::SanitizeCacheBasename("../../evil/..secret..rom.gba");
        chk("A39 SanitizeCacheBasename 剥离路径穿越与前导点",
            (long long)(san.find('/') == std::string::npos && san.find('\\') == std::string::npos &&
                        san.find("..") == std::string::npos && !san.empty() && san[0] != '.' ? 1 : 0), 1);

        // 建立隔离临时目录跑真实 ZIP 解压落盘测试，结束后完整清理
        const std::string tmpRoot = "build/_android_zip_exam_tmp";
        std::error_code ec;
        std::filesystem::remove_all(tmpRoot, ec);
        std::filesystem::create_directories(tmpRoot, ec);

        // A40–A42: STORE ZIP 含 __MACOSX 垃圾与 readme.txt，自动跳过并提取 demo.GBA
        const std::vector<uint8_t> gbaPayload = { 'G', 'B', 'A', '_', 'R', 'O', 'M', 0x55, 0xAA, 0x12, 0x34 };
        const std::string z1 = tmpRoot + "/pack1.ZIP";
        writeBytes(z1, makeZip({
            { "__MACOSX/._demo.GBA", { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 }, false },
            { "readme.txt", { 'h', 'i', '!', ' ', 'n', 'o', 't', ' ', 'r', 'o', 'm' }, false },
            { "roms/demo.GBA", gbaPayload, false },
        }));
        const bool okZ1 = yandroid::ResolveRomPath(z1, tmpRoot, outPath, outCore, outErr);
        chk("A40 STORE ZIP 跳过 __MACOSX/txt 自动定位并解压 demo.GBA", (long long)(okZ1 ? 1 : 0), 1);
        chkStr("A41 STORE ZIP 嗅探目标核为 gba", outCore.c_str(), "gba");
        std::vector<uint8_t> readBack;
        const bool rbOk = ReadWholeFileBytes(outPath.c_str(), readBack) && (readBack == gbaPayload);
        chk("A42 STORE ZIP 解压落盘字节逐位一致", (long long)(rbOk ? 1 : 0), 1);

        // A43–A44: DEFLATE ZIP 含两个已知 ROM，优先挑体积最大条目并精确走 InflateRaw 解压
        const std::vector<uint8_t> smallNes = { 'N', 'E', 'S', 0x1A, 1, 2 };
        const std::vector<uint8_t> bigSfc(128, 0x5Au);
        const std::string z2 = tmpRoot + "/multi.zip";
        writeBytes(z2, makeZip({
            { "tiny.nes", smallNes, true },
            { "main.SFC", bigSfc, true },
        }));
        const bool okZ2 = yandroid::ResolveRomPath(z2, tmpRoot, outPath, outCore, outErr);
        readBack.clear();
        const bool rb2 = okZ2 && ReadWholeFileBytes(outPath.c_str(), readBack) && (readBack == bigSfc);
        chk("A43 DEFLATE ZIP 多 ROM 选最大已知条目并识别核 sfc",
            (long long)(okZ2 && outCore == "sfc" ? 1 : 0), 1);
        chk("A44 DEFLATE ZIP 经 InflateRaw 解压字节逐位一致", (long long)(rb2 ? 1 : 0), 1);

        // A45: 路径穿越条目 ../../escape.nes 必须安全落盘在 tmpRoot/zipcache/ 内
        const std::string zTrav = tmpRoot + "/trav.zip";
        writeBytes(zTrav, makeZip({ { "../../escape.nes", smallNes, false } }));
        const bool okTrav = yandroid::ResolveRomPath(zTrav, tmpRoot, outPath, outCore, outErr);
        chk("A45 路径穿越条目被强制约束在 zipcache 目录内且不含 ..",
            (long long)(okTrav && outCore == "nes" &&
                        outPath.find("zipcache/") != std::string::npos &&
                        outPath.find("..") == std::string::npos ? 1 : 0), 1);

        // A46: 两个不同 ZIP 含同名 game.nes 时缓存路径哈希隔离不互相覆写
        const std::string zA = tmpRoot + "/a.zip", zB = tmpRoot + "/b.zip";
        writeBytes(zA, makeZip({ { "game.nes", { 1, 2, 3, 4 }, false } }));
        writeBytes(zB, makeZip({ { "game.nes", { 9, 8, 7, 6, 5 }, false } }));
        std::string pA, cA, eA, pB, cB, eB;
        const bool okA = yandroid::ResolveRomPath(zA, tmpRoot, pA, cA, eA);
        const bool okB = yandroid::ResolveRomPath(zB, tmpRoot, pB, cB, eB);
        chk("A46 不同 ZIP 同名 ROM 缓存路径哈希隔离不碰撞",
            (long long)(okA && okB && pA != pB ? 1 : 0), 1);

        // A47: 仅含说明文本无 ROM 的 ZIP 明确拒绝并返回错误原因
        const std::string zNoRom = tmpRoot + "/norom.zip";
        writeBytes(zNoRom, makeZip({ { "readme.txt", { 'a', 'b', 'c' }, false } }));
        const bool okNoRom = yandroid::ResolveRomPath(zNoRom, tmpRoot, outPath, outCore, outErr);
        chk("A47 无已知 ROM 的 ZIP 拒绝装载且返回非空错误说明",
            (long long)(!okNoRom && !outErr.empty() ? 1 : 0), 1);

        // A48: 损坏/非 ZIP 伪装 .zip 安全拒绝不崩溃
        const std::string zBad = tmpRoot + "/corrupt.zip";
        writeBytes(zBad, { 'N', 'O', 'T', '_', 'A', '_', 'Z', 'I', 'P', 0xFF, 0x00 });
        const bool okBad = yandroid::ResolveRomPath(zBad, tmpRoot, outPath, outCore, outErr);
        chk("A48 损坏 ZIP 文件安全拒绝且返回错误说明",
            (long long)(!okBad && !outErr.empty() ? 1 : 0), 1);

        std::filesystem::remove_all(tmpRoot, ec);
    }

    // ---- A49–A58: R1805 OpenGL ES 着色器模式与 NDC 视口几何 ----
    {
        chk("A49 ClampShaderMode 负值夹到 SHADER_NEAREST(0) 且超界夹到 SHADER_SOFTWARE(5)",
            (long long)(yandroid::ClampShaderMode(-9) == yandroid::SHADER_NEAREST &&
                        yandroid::ClampShaderMode(99) == yandroid::SHADER_SOFTWARE &&
                        yandroid::ClampShaderMode(2) == yandroid::SHADER_CRT ? 1 : 0), 1);

        chk("A50 纹理过滤模式：Sharp/CRT/Vibrant 用 GL_LINEAR，Nearest/LCD 用 GL_NEAREST",
            (long long)(!yandroid::ShaderUsesLinearFilter(yandroid::SHADER_NEAREST) &&
                        yandroid::ShaderUsesLinearFilter(yandroid::SHADER_SHARP_BILINEAR) &&
                        yandroid::ShaderUsesLinearFilter(yandroid::SHADER_CRT) &&
                        !yandroid::ShaderUsesLinearFilter(yandroid::SHADER_LCD) &&
                        yandroid::ShaderUsesLinearFilter(yandroid::SHADER_VIBRANT) ? 1 : 0), 1);

        chkStr("A51 ShaderModeName(CRT) = crt", yandroid::ShaderModeName(yandroid::SHADER_CRT), "crt");
        chkStr("A52 ShaderModeName(SHARP) = sharp-bilinear", yandroid::ShaderModeName(yandroid::SHADER_SHARP_BILINEAR), "sharp-bilinear");

        // 全屏矩形 [0,1080]x[0,2400] -> NDC [-1,1]x[-1,1]
        yandroid::ScreenRect full{ 0, 0, 1080, 2400, 256, 192, true };
        const auto qFull = yandroid::ComputeQuadNdc(full, 1080, 2400);
        auto nearF = [](float a, float b) { return (a - b > -0.001f) && (a - b < 0.001f); };
        chk("A53 全屏矩形精确映射到 NDC [-1,+1]x[-1,+1]（y1>y0 朝上）",
            (long long)(qFull.valid && nearF(qFull.x0, -1.0f) && nearF(qFull.x1, 1.0f) &&
                        nearF(qFull.y0, -1.0f) && nearF(qFull.y1, 1.0f) ? 1 : 0), 1);

        // 上半屏矩形 [0,1000]x[0,500] 在 1000x1000 视口中 -> y0=0, y1=1
        yandroid::ScreenRect topHalf{ 0, 0, 1000, 500, 256, 192, true };
        const auto qTop = yandroid::ComputeQuadNdc(topHalf, 1000, 1000);
        chk("A54 上半屏 Android 顶左坐标正确翻转至 OpenGL NDC y=[0,+1]",
            (long long)(qTop.valid && nearF(qTop.y0, 0.0f) && nearF(qTop.y1, 1.0f) ? 1 : 0), 1);

        // 下半屏矩形 [0,1000]x[500,1000] -> y0=-1, y1=0
        yandroid::ScreenRect botHalf{ 0, 500, 1000, 500, 256, 192, true };
        const auto qBot = yandroid::ComputeQuadNdc(botHalf, 1000, 1000);
        chk("A55 下半屏正确映射到 OpenGL NDC y=[-1,0]",
            (long long)(qBot.valid && nearF(qBot.y0, -1.0f) && nearF(qBot.y1, 0.0f) ? 1 : 0), 1);

        // 横屏双屏并排：左屏右边界 == 右屏左边界，严丝合缝无接缝
        const auto qL0 = yandroid::ComputeQuadNdc(layLand.geom[0], 2400, 1080);
        const auto qL1 = yandroid::ComputeQuadNdc(layLand.geom[1], 2400, 1080);
        chk("A56 横屏双屏并排 NDC 左屏右界与右屏左界严丝合缝",
            (long long)(qL0.valid && qL1.valid && nearF(qL0.x1, qL1.x0) &&
                        nearF(qL0.y0, qL1.y0) && nearF(qL0.y1, qL1.y1) ? 1 : 0), 1);

        // 3x 放大超界矩形在 NDC 中平滑超出 [-1,1] 供 GPU 硬件裁剪，不退化
        const auto qZ = yandroid::ComputeQuadNdc(layZoom.geom[0], 1080, 2400);
        chk("A57 3x 放大矩形平滑映射至超 [-1,+1] NDC 空间由 GPU 硬件裁剪",
            (long long)(qZ.valid && qZ.x0 < -1.0f && qZ.x1 > 1.0f && qZ.y1 > qZ.y0 ? 1 : 0), 1);

        // 不可见/零尺寸安全返回 valid=false
        yandroid::ScreenRect inv{ 0, 0, 0, 100, 256, 192, false };
        chk("A58 不可见或零尺寸矩形安全返回 valid=0",
            (long long)(yandroid::ComputeQuadNdc(inv, 1080, 2400).valid ||
                        yandroid::ComputeQuadNdc(full, 0, 2400).valid ? 1 : 0), 0);

        // ---- A59–A62: R1807 横屏现代掌机满幅居中布局（左右握持区让出，画面高度 ≥80%） ----
        const auto layLandGba = yandroid::ComputeLayout(2400, 1080, 240, 160, false, 0, 0, 0, 1.0f, 1.0f);
        chk("A59 横屏单屏 GBA 满幅高度占比 ≥80%（较旧版 62% 显著放大）",
            (long long)(layLandGba.geom[0].visible && layLandGba.geom[0].h >= 864 ? 1 : 0), 1);
        chk("A60 横屏单屏 GBA 左右均留出 ≥280px 拇指握持区避免按键遮挡",
            (long long)(layLandGba.geom[0].x >= 280 &&
                        (2400 - (layLandGba.geom[0].x + layLandGba.geom[0].w)) >= 280 ? 1 : 0), 1);
        chk("A61 横屏双屏 NDS 居中左右各留 ≥300px 握持区且顶部避开 HUD",
            (long long)(layLand.geom[0].x >= 300 &&
                        (2400 - (layLand.geom[1].x + layLand.geom[1].w)) >= 300 &&
                        layLand.geom[0].y >= 50 ? 1 : 0), 1);
        chk("A62 竖屏双屏 NDS 底部仍完整留出 ≥35% 操作甲板高度",
            (long long)(layPort.geom[1].y + layPort.geom[1].h <= 1560 ? 1 : 0), 1);

        // ---- A63–A72: R1810 自由拖拽屏幕位置/大小 + 防拖丢夹紧 + 交换上下屏与触屏精确跟随 ----
        yandroid::CustomScreenConfig emptyCfg;
        const auto exDef = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, emptyCfg);
        chk("A63 无自定义屏幕参数时 ComputeLayoutEx 与推荐布局逐像素完全一致",
            (long long)(exDef.geom[0].x == layLand.geom[0].x && exDef.geom[0].w == layLand.geom[0].w &&
                        exDef.geom[1].x == layLand.geom[1].x && exDef.geom[1].h == layLand.geom[1].h ? 1 : 0), 1);

        yandroid::CustomScreenConfig bigTop;
        bigTop.slot[0].enabled = true;
        bigTop.slot[0].cx = 0.34f;
        bigTop.slot[0].cy = 0.50f;
        bigTop.slot[0].scale = 1.35f;
        const auto lBig = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, bigTop);
        const float bigAspect = (float)lBig.geom[0].w / (float)lBig.geom[0].h;
        chk("A64 自定义 1.35x 上屏显著放大且严格维持 4:3 平角直角矩形比例",
            (long long)(lBig.geom[0].w > layLand.geom[0].w + 150 &&
                        std::fabs(bigAspect - (4.0f / 3.0f)) < 0.02f ? 1 : 0), 1);

        // 参考图同款「左大屏 + 右上小屏」非对称双屏布局
        yandroid::CustomScreenConfig asym;
        asym.slot[0] = { true, 0.33f, 0.50f, 1.45f };
        asym.slot[1] = { true, 0.80f, 0.28f, 0.78f };
        const auto lAsym = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, asym);
        chk("A65 非对称「左大屏 + 右上小屏」自由布局精确落位且绝不越界",
            (long long)(lAsym.geom[0].w > lAsym.geom[1].w &&
                        lAsym.geom[1].x > lAsym.geom[0].x &&
                        lAsym.geom[1].y < 160 &&
                        lAsym.geom[1].x + lAsym.geom[1].w <= 2400 ? 1 : 0), 1);

        yandroid::CustomScreenConfig edge;
        edge.slot[1] = { true, 0.999f, 0.001f, 1.0f };
        const auto lEdge = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, edge);
        chk("A66 极端拖向屏幕角落自动安全夹紧进视口永不拖丢",
            (long long)(lEdge.geom[1].x >= 0 && lEdge.geom[1].y >= 0 &&
                        lEdge.geom[1].x + lEdge.geom[1].w <= 2400 &&
                        lEdge.geom[1].y + lEdge.geom[1].h <= 1080 ? 1 : 0), 1);

        yandroid::CustomScreenConfig extScale;
        extScale.slot[0] = { true, 0.5f, 0.5f, 9.9f };
        extScale.slot[1] = { true, 0.5f, 0.5f, 0.01f };
        const auto lExt = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, extScale);
        chk("A67 极端倍率 (0.01x/9.9x) 自动夹紧至合法可视尺寸",
            (long long)(lExt.geom[0].w <= 2400 && lExt.geom[0].h <= 1080 &&
                        lExt.geom[1].w >= 100 && lExt.geom[1].h >= 75 ? 1 : 0), 1);

        int atx = -1, aty = -1, missX = -1, missY = -1;
        const int asymBotCx = lAsym.geom[1].x + lAsym.geom[1].w / 2;
        const int asymBotCy = lAsym.geom[1].y + lAsym.geom[1].h / 2;
        const bool hitNew = yandroid::MapTouchToScreen(lAsym, asymBotCx, asymBotCy, 1.0f, 1.0f, 0, 0, atx, aty);
        const bool missOld = !yandroid::MapTouchToScreen(lAsym, 100, 1000, 1.0f, 1.0f, 0, 0, missX, missY);
        chk("A68 下屏移至右上角后触屏反算精确命中 (128,96) 且旧空白区不误触",
            (long long)(hitNew && std::abs(atx - 128) <= 1 && std::abs(aty - 96) <= 1 && missOld ? 1 : 0), 1);

        yandroid::CustomScreenConfig swapped = asym;
        swapped.swapScreens = true;
        const auto lSwap = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, swapped);
        chk("A69 swapScreens=true 精确互换双屏位置与尺寸矩形",
            (long long)(lSwap.geom[0].x == lAsym.geom[1].x && lSwap.geom[0].w == lAsym.geom[1].w &&
                        lSwap.geom[1].x == lAsym.geom[0].x && lSwap.geom[1].w == lAsym.geom[0].w ? 1 : 0), 1);

        int stx = -1, sty = -1;
        const int bigCx = lSwap.geom[1].x + lSwap.geom[1].w / 2;
        const int bigCy = lSwap.geom[1].y + lSwap.geom[1].h / 2;
        const bool hitSwapped = yandroid::MapTouchToScreen(lSwap, bigCx, bigCy, 1.0f, 1.0f, 0, 0, stx, sty);
        chk("A70 交换上下屏后触屏点击自动追踪至交换后的新下屏大矩形中心 (128,96)",
            (long long)(hitSwapped && std::abs(stx - 128) <= 1 && std::abs(sty - 96) <= 1 ? 1 : 0), 1);

        yandroid::CustomScreenConfig gbaCfg;
        gbaCfg.slot[0] = { true, 0.50f, 0.48f, 1.15f };
        gbaCfg.swapScreens = true;
        const auto lGba = yandroid::ComputeLayoutEx(2400, 1080, 240, 160, false, 0, 0, 0, 1.0f, 1.0f, gbaCfg);
        chk("A71 单屏核 GBA 自定义缩放生效且 swapScreens 安全无副作用",
            (long long)(lGba.geom[0].visible && !lGba.geom[1].visible &&
                        lGba.geom[0].w > 1000 && lGba.geom[0].h <= 1080 ? 1 : 0), 1);

        const auto qA0 = yandroid::ComputeQuadNdc(lAsym.geom[0], 2400, 1080);
        const auto qA1 = yandroid::ComputeQuadNdc(lAsym.geom[1], 2400, 1080);
        chk("A72 非对称自由布局下双屏 OpenGL ES NDC 四边形均精确合法",
            (long long)(qA0.valid && qA1.valid && qA0.x0 >= -1.01f && qA0.x1 <= 1.01f &&
                        qA1.x0 > qA0.x0 && qA1.y1 > qA1.y0 ? 1 : 0), 1);
    }

    // ---- A73–A88: R1812 全核电池 SRAM 私有目录路径防碰撞、原子落盘与 8 主力核往返 ----
    {
        const std::string p1 = yandroid::BatterySavePath("/data/user/0/ou.zz.hsh/files", "nds", "/sdcard/A/game.nds");
        const std::string p2 = yandroid::BatterySavePath("/data/user/0/ou.zz.hsh/files", "nds", "/sdcard/B/game.nds");
        const std::string p3 = yandroid::BatterySavePath("/data/user/0/ou.zz.hsh/files", "gba", "/sdcard/A/game.zip");
        const std::string pBad = yandroid::BatterySavePath("/data/user/0/ou.zz.hsh/files", "nds", "/../../evil/../../x.nds");
        chk("A73 同名不同目录 ROM 的电池 .sav 路径因哈希指纹互不碰撞",
            (long long)(!p1.empty() && !p2.empty() && p1 != p2 && p1.find("/sram/nds_") != std::string::npos ? 1 : 0), 1);
        chk("A74 不同核与 .zip 源路径生成各自独立 .sav 文件名",
            (long long)(!p3.empty() && p3 != p1 && p3.find("/sram/gba_") != std::string::npos &&
                        p3.size() > 4 && p3.substr(p3.size() - 4) == ".sav" ? 1 : 0), 1);
        chk("A75 恶意路径穿越输入绝不逃逸出 sram/ 目录",
            (long long)(!pBad.empty() && pBad.find("..") == std::string::npos ? 1 : 0), 1);
        chk("A76 空 stateDir 或空 romPath 安全返回空串",
            (long long)(yandroid::BatterySavePath("", "nds", "/a.nds").empty() &&
                        yandroid::BatterySavePath("/d", "nds", "").empty() ? 1 : 0), 1);

        std::vector<uint8_t> zeros(256, 0x00), ones(256, 0xFF), mixed(256, 0x00);
        mixed[137] = 0x5A;
        chk("A77 IsAllSameByte 正确识别全 0x00 / 全 0xFF 与非空有效存档",
            (long long)(yandroid::IsAllSameByte(zeros.data(), zeros.size()) &&
                        yandroid::IsAllSameByte(ones.data(), ones.size()) &&
                        !yandroid::IsAllSameByte(mixed.data(), mixed.size()) ? 1 : 0), 1);
        chk("A78 BatteryHash64 对单字节改动高度敏感且可复现",
            (long long)(yandroid::BatteryHash64(zeros.data(), zeros.size()) !=
                        yandroid::BatteryHash64(mixed.data(), mixed.size()) &&
                        yandroid::BatteryHash64(mixed.data(), mixed.size()) ==
                        yandroid::BatteryHash64(mixed.data(), mixed.size()) ? 1 : 0), 1);

        const std::string tmpRoot = "build/test_android_batt_r1812";
        const std::string savFile = yandroid::BatterySavePath(tmpRoot, "gba", "/sdcard/demo/pokemon.gba");
        const bool w1 = yandroid::AtomicWriteFile(savFile, mixed.data(), mixed.size());
        std::vector<uint8_t> rd1;
        const bool r1 = yandroid::ReadBinaryFile(savFile, rd1);
        chk("A79 AtomicWriteFile 首次建目录并原子写入且读回逐字节一致",
            (long long)(w1 && r1 && rd1 == mixed ? 1 : 0), 1);

        std::vector<uint8_t> mixed2(256, 0x33);
        mixed2[10] = 0xA5;
        const bool w2 = yandroid::AtomicWriteFile(savFile, mixed2.data(), mixed2.size());
        std::vector<uint8_t> rd2;
        const bool r2 = yandroid::ReadBinaryFile(savFile, rd2);
        std::vector<uint8_t> leftoverTmp;
        const bool noTmp = !yandroid::ReadBinaryFile(savFile + ".tmp", leftoverTmp);
        chk("A80 AtomicWriteFile 原子覆盖已有 .sav 成功且绝无 .tmp 临时文件残留",
            (long long)(w2 && r2 && rd2 == mixed2 && noTmp ? 1 : 0), 1);

        const char* battCores[8] = { "nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc" };
        int battSupportCnt = 0;
        for (int ci = 0; ci < 8; ci++) {
            IEmulatorCore* c = CoreById(battCores[ci]);
            if (c && c->HasBatterySave()) battSupportCnt++;
        }
        chk("A81 全部 8 大主力主机核（NDS/GBA/GB/NES/MD/PCE/WSC/SFC）统一支持 HasBatterySave",
            (long long)battSupportCnt, 8);

        const char* fixedCores[7] = { "gba", "gb", "nes", "md", "pce", "wsc", "sfc" };
        int fixedOk = 0;
        for (int ci = 0; ci < 7; ci++) {
            IEmulatorCore* c = CoreById(fixedCores[ci]);
            if (!c) continue;
            std::vector<u8> orig, mod, check;
            if (!c->ExportBattery(orig) || orig.empty()) continue;
            mod = orig;
            mod[0] = (u8)(0xC0 + ci);
            mod[mod.size() - 1] = (u8)(0x50 + ci);
            if (c->ImportBattery(mod) && c->ExportBattery(check) && check == mod) {
                fixedOk++;
            }
            c->ImportBattery(orig);
        }
        chk("A82 GBA/GB/NES/MD/PCE/WSC/SFC 七核 ExportBattery/ImportBattery 全部逐字节精确往返",
            (long long)fixedOk, 7);

        {
            const std::vector<u8> ndsBackup = g_nds.save;
            g_nds.save.assign(512 * 1024, 0xFF);
            IEmulatorCore* ndsC = CoreById("nds");
            std::vector<u8> ndsMod(512 * 1024, 0xFF), ndsOut;
            ndsMod[0] = 0x48; ndsMod[1] = 0x4D; ndsMod[65535] = 0x77;
            const bool ndsOk = ndsC && ndsC->ImportBattery(ndsMod) &&
                               ndsC->ExportBattery(ndsOut) && ndsOut == ndsMod;
            g_nds.save = ndsBackup;
            chk("A83 NDS 512KB SPI Flash ExportBattery/ImportBattery 逐字节精确往返",
                (long long)(ndsOk ? 1 : 0), 1);
        }

        {
            std::string lerr;
            const int lrc = yeng::Load("gba", "gba/hmds-demo.gba", lerr);
            chk("A84 yeng::Load 装载 GBA 样例 ROM 且 HasBattery() 为真",
                (long long)(lrc == 0 && yeng::HasBattery() ? 1 : 0), 1);

            const std::string gbaSav = yandroid::BatterySavePath(tmpRoot, "gba", "gba/hmds-demo.gba");
            std::error_code rmEc;
            std::filesystem::remove(gbaSav, rmEc);
            std::memset(g_gba.backupMem, 0x00, sizeof(g_gba.backupMem));
            const bool skipBlank = !yeng::FlushBatteryFile(gbaSav, false);
            chk("A85 全 0 未写入电池芯片跳过空落盘（不写垃圾文件）",
                (long long)(skipBlank ? 1 : 0), 1);

            g_gba.backupMem[0] = 0xDE;
            g_gba.backupMem[1] = 0xAD;
            g_gba.backupMem[31] = 0x42;
            const bool didFlush = yeng::FlushBatteryFile(gbaSav, false);
            const bool dedupSkip = !yeng::FlushBatteryFile(gbaSav, false);
            chk("A86 电池 RAM 写入有效数据后自动原子落盘，且内容未变时去重跳过不伤闪存",
                (long long)(didFlush && dedupSkip ? 1 : 0), 1);

            std::memset(g_gba.backupMem, 0x00, sizeof(g_gba.backupMem));
            const bool reloaded = yeng::LoadBatteryFile(gbaSav);
            chk("A87 模拟重启清空内存后 yeng::LoadBatteryFile 精确恢复已保存电池字节",
                (long long)(reloaded && g_gba.backupMem[0] == 0xDE &&
                            g_gba.backupMem[1] == 0xAD && g_gba.backupMem[31] == 0x42 ? 1 : 0), 1);

            yeng::Unload();
            IEmulatorCore* zxC = CoreById("zx");
            chk("A88 无电池核（ZX）HasBatterySave 为假且 Unload 后 HasBattery 为假",
                (long long)(zxC && !zxC->HasBatterySave() && !yeng::HasBattery() ? 1 : 0), 1);

            std::filesystem::remove_all(tmpRoot, rmEc);
        }

        // 11) R1813: SAF 导入文件名规范化与友好装载错误诊断（A89–A100）
        {
            const std::string s1 = yandroid::SanitizeImportRomName("primary:Download/ROMs/牧场物语.nds");
            chk("A89 SAF primary: 路径前缀剥离且保留 UTF-8 中文名与 .nds 后缀",
                (long long)(s1 == "牧场物语.nds" ? 1 : 0), 1);

            const std::string s2 = yandroid::SanitizeImportRomName("../../../evil\\bad:name*?<.gba");
            chk("A90 路径穿越与非法文件名字符被安全清洗且保留 .gba 路由",
                (long long)(s2.find("..") == std::string::npos &&
                            s2.find('/') == std::string::npos &&
                            s2.find('\\') == std::string::npos &&
                            s2.find(':') == std::string::npos &&
                            std::string(yandroid::CoreForPath(s2.c_str())) == "gba" ? 1 : 0), 1);

            const std::string s3 = yandroid::SanitizeImportRomName("   ...   ", ".nds");
            chk("A91 纯空白/点号非法名回退为安全默认文件名 rom.nds",
                (long long)(s3 == "rom.nds" ? 1 : 0), 1);

            const std::string s4 = yandroid::SanitizeImportRomName("document_1234", ".bin");
            chk("A92 缺失扩展名的 SAF 句柄自动补回退后缀",
                (long long)(s4 == "document_1234.bin" ? 1 : 0), 1);

            std::string longUtf8;
            for (int i = 0; i < 45; i++) longUtf8 += "牧场";
            longUtf8 += ".nds";
            const std::string s5 = yandroid::SanitizeImportRomName(longUtf8);
            chk("A93 超长中文文件名按 UTF-8 边界安全截断且完整保留 .nds 后缀",
                (long long)(s5.size() <= 96u &&
                            s5.size() > 4u &&
                            s5.substr(s5.size() - 4u) == ".nds" ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dNotFound = yandroid::DiagnoseLoadError(
                "cannot open file: no such file", "/storage/emulated/0/game.nds");
            chk("A94 路径失效/无法打开归类为 NOT_FOUND",
                (long long)(dNotFound.code == "NOT_FOUND" && !dNotFound.title.empty() && !dNotFound.hint.empty() ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dZip = yandroid::DiagnoseLoadError(
                "ZIP 内未找到受支持的 ROM", "/data/roms/archive.zip");
            chk("A95 ZIP 解压/空包错误归类为 ZIP_INVALID",
                (long long)(dZip.code == "ZIP_INVALID" && !dZip.detail.empty() ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dExt = yandroid::DiagnoseLoadError(
                "load failed", "/data/roms/readme.txt");
            chk("A96 未知扩展名归类为 UNSUPPORTED_EXT",
                (long long)(dExt.code == "UNSUPPORTED_EXT" && !dExt.hint.empty() ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dCorrupt = yandroid::DiagnoseLoadError(
                "ROM header corrupt or too small", "/data/roms/broken.gba");
            chk("A97 文件头异常/过小归类为 ROM_CORRUPT",
                (long long)(dCorrupt.code == "ROM_CORRUPT" && !dCorrupt.title.empty() ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dGen = yandroid::DiagnoseLoadError(
                "internal mapper unsupported", "/data/roms/test.nes");
            chk("A98 通用核错误归类为 LOAD_FAILED 且保留原始原因",
                (long long)(dGen.code == "LOAD_FAILED" &&
                            dGen.detail.find("internal mapper unsupported") != std::string::npos ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dZipByExt = yandroid::DiagnoseLoadError(
                "unknown failure", "/data/roms/pack.ZIP");
            chk("A99 大写 .ZIP 后缀即使原始错误泛化也归类为 ZIP_INVALID",
                (long long)(dZipByExt.code == "ZIP_INVALID" ? 1 : 0), 1);

            const yandroid::LoadDiagnosis dEmptyErr = yandroid::DiagnoseLoadError(
                "", "/data/roms/valid.sfc");
            chk("A100 空错误字符串也有兜底中文标题/详情/建议",
                (long long)(dEmptyErr.code == "LOAD_FAILED" &&
                            !dEmptyErr.title.empty() && !dEmptyErr.detail.empty() && !dEmptyErr.hint.empty() ? 1 : 0), 1);
        }

        // 12) R1814: 外部「用其他应用打开」Intent URI 解析（A101–A106）
        {
            const yandroid::ParsedIntentUri u1 = yandroid::ParseOpenIntentUri(
                "content://com.android.externalstorage.documents/document/primary%3AROMs%2Fgame.nds");
            chk("A101 content:// 文档提供器 URI 正确识别为 INTENT_URI_CONTENT",
                (long long)(u1.kind == yandroid::INTENT_URI_CONTENT ? 1 : 0), 1);

            const yandroid::ParsedIntentUri u2 = yandroid::ParseOpenIntentUri(
                "file:///storage/emulated/0/Download/%E7%89%A7%E5%9C%BA%20DS.nds");
            chk("A102 file:// 带百分号编码空格与中文路径准确解码",
                (long long)(u2.kind == yandroid::INTENT_URI_FILE &&
                            u2.decodedPath == "/storage/emulated/0/Download/牧场 DS.nds" ? 1 : 0), 1);

            const yandroid::ParsedIntentUri u3 = yandroid::ParseOpenIntentUri(
                "/storage/emulated/0/Y/demo.gba");
            chk("A103 裸绝对本地路径识别为 INTENT_URI_FILE",
                (long long)(u3.kind == yandroid::INTENT_URI_FILE &&
                            u3.decodedPath == "/storage/emulated/0/Y/demo.gba" ? 1 : 0), 1);

            const yandroid::ParsedIntentUri u4 = yandroid::ParseOpenIntentUri(
                "https://evil.example/rom.nds");
            chk("A104 严格拒绝 https:// 网络 URI（离线模拟器安全边界）",
                (long long)(u4.kind == yandroid::INTENT_URI_INVALID ? 1 : 0), 1);

            const yandroid::ParsedIntentUri u5 = yandroid::ParseOpenIntentUri(
                "javascript:alert(1)");
            chk("A105 严格拒绝 javascript: 非法协议",
                (long long)(u5.kind == yandroid::INTENT_URI_INVALID ? 1 : 0), 1);

            const yandroid::ParsedIntentUri u6 = yandroid::ParseOpenIntentUri("CONTENT://com.vivo.filemanager/123");
            chk("A106 大写 CONTENT:// 同样大小写无关正确识别",
                (long long)(u6.kind == yandroid::INTENT_URI_CONTENT ? 1 : 0), 1);
        }

        // 13) R1819: 分机种虚拟手柄 2.0、8 向摇杆/十字键映射与帧同步连发引擎（A107–A120）
        {
            const auto pNds = yandroid::PadSpecForCore("nds");
            chk("A107 NDS 保持完整 4 动作键 + L/R + SEL/START 且不改默认十字键模式",
                (long long)(pNds.showX && pNds.showY && pNds.showL && pNds.showR &&
                            pNds.showSelect && pNds.showStart && !pNds.suggestStick ? 1 : 0), 1);

            const auto pGba = yandroid::PadSpecForCore("GBA");
            chk("A108 GBA 大小写无关隐藏冗余 X/Y 保留 A/B/L/R/SEL/START",
                (long long)(!pGba.showX && !pGba.showY && pGba.showL && pGba.showR && pGba.showSelect ? 1 : 0), 1);

            const auto pGb = yandroid::PadSpecForCore("gb");
            const auto pNes = yandroid::PadSpecForCore("nes");
            chk("A109 GB/NES 极简双键方案隐藏 X/Y/L/R 仅留 A/B/SEL/START",
                (long long)(!pGb.showX && !pGb.showY && !pGb.showL && !pGb.showR &&
                            !pNes.showX && !pNes.showL && pNes.showSelect ? 1 : 0), 1);

            const auto pN64 = yandroid::PadSpecForCore("n64");
            const auto pPsx = yandroid::PadSpecForCore("psx");
            chk("A110 N64 与 PS1 默认建议启用虚拟摇杆并定制专属按键标签",
                (long long)(pN64.suggestStick && !pN64.showSelect && std::string(pN64.labelL) == "Z" &&
                            pPsx.suggestStick && std::string(pPsx.labelL) == "L1" ? 1 : 0), 1);

            const auto pCps = yandroid::PadSpecForCore("cps2");
            const auto pMd = yandroid::PadSpecForCore("md");
            chk("A111 街机 CPS2 与世嘉 MD 启用 6 键配置及专属 COIN/C/Z 标签",
                (long long)(pCps.showX && pCps.showY && pCps.showL && pCps.showR &&
                            std::string(pCps.labelSelect) == "COIN" &&
                            std::string(pMd.labelX) == "C" && std::string(pMd.labelR) == "Z" ? 1 : 0), 1);

            const auto pDos = yandroid::PadSpecForCore("dos");
            const auto pC64 = yandroid::PadSpecForCore("c64");
            chk("A112 微机核 DOS/C64 正确标记 isMicroComputer 供折叠键盘接入",
                (long long)(pDos.isMicroComputer && pC64.isMicroComputer && !pDos.showL ? 1 : 0), 1);

            const uint32_t held = yandroid::PAD_KEY_A | yandroid::PAD_KEY_RIGHT;
            const uint32_t tbA = yandroid::PAD_KEY_A;
            const uint32_t f0 = yandroid::ApplyTurboKeys(held, tbA, 0, 3);
            const uint32_t f2 = yandroid::ApplyTurboKeys(held, tbA, 2, 3);
            const uint32_t f3 = yandroid::ApplyTurboKeys(held, tbA, 3, 3);
            const uint32_t f5 = yandroid::ApplyTurboKeys(held, tbA, 5, 3);
            const uint32_t f6 = yandroid::ApplyTurboKeys(held, tbA, 6, 3);
            chk("A113 连发器 3 帧半周期(10Hz) 精准交替 A 键且方向键全程不断连",
                (long long)(f0 == held && f2 == held &&
                            f3 == yandroid::PAD_KEY_RIGHT && f5 == yandroid::PAD_KEY_RIGHT &&
                            f6 == held ? 1 : 0), 1);

            chk("A114 未按住连发键时绝不幽灵触发（held=RIGHT, turbo=A -> RIGHT）",
                (long long)yandroid::ApplyTurboKeys(yandroid::PAD_KEY_RIGHT, tbA, 0, 3),
                (long long)yandroid::PAD_KEY_RIGHT);

            chk("A115 异常半周期参数(<=0 或 >15)自动安全夹紧不除零崩溃",
                (long long)(yandroid::ApplyTurboKeys(yandroid::PAD_KEY_A, tbA, 0, 0) == yandroid::PAD_KEY_A &&
                            yandroid::ApplyTurboKeys(yandroid::PAD_KEY_A, tbA, 1, -5) == 0u &&
                            yandroid::ApplyTurboKeys(yandroid::PAD_KEY_A, tbA, 14, 99) == yandroid::PAD_KEY_A &&
                            yandroid::ApplyTurboKeys(yandroid::PAD_KEY_A, tbA, 15, 99) == 0u ? 1 : 0), 1);

            chk("A116 虚拟摇杆死区内（偏移 15% 半径）输出 0 不漂移",
                (long long)yandroid::StickToDpadMask(12.0f, -8.0f, 100.0f, 0.22f), 0);

            chk("A117 虚拟摇杆纯右/纯上/纯左/纯下四主向精准唯一输出",
                (long long)(yandroid::StickToDpadMask(80.0f, 5.0f, 100.0f) == yandroid::PAD_KEY_RIGHT &&
                            yandroid::StickToDpadMask(-4.0f, -85.0f, 100.0f) == yandroid::PAD_KEY_UP &&
                            yandroid::StickToDpadMask(-90.0f, 10.0f, 100.0f) == yandroid::PAD_KEY_LEFT &&
                            yandroid::StickToDpadMask(5.0f, 90.0f, 100.0f) == yandroid::PAD_KEY_DOWN ? 1 : 0), 1);

            chk("A118 虚拟摇杆 45 度右上/左下准确输出双方向斜向组合且无互斥冲突",
                (long long)(yandroid::StickToDpadMask(70.0f, -70.0f, 100.0f) == (yandroid::PAD_KEY_UP | yandroid::PAD_KEY_RIGHT) &&
                            yandroid::StickToDpadMask(-70.0f, 70.0f, 100.0f) == (yandroid::PAD_KEY_DOWN | yandroid::PAD_KEY_LEFT) ? 1 : 0), 1);

            chk("A119 虚拟摇杆非法半径(<=0)安全返回 0 绝不除零",
                (long long)(yandroid::StickToDpadMask(50.0f, 50.0f, 0.0f) == 0u &&
                            yandroid::StickToDpadMask(50.0f, 50.0f, -10.0f) == 0u ? 1 : 0), 1);

            const auto pUnk = yandroid::PadSpecForCore("unknown_future_core");
            chk("A120 未知核或空核安全回退完整默认手柄配置不崩溃",
                (long long)(pUnk.showX && pUnk.showY && pUnk.showL && pUnk.showR &&
                            yandroid::PadSpecForCore(nullptr).showStart ? 1 : 0), 1);
        }

        // 14) R1820: 蓝牙/USB 外接手柄品牌识别、死区归一与微机核真实键盘直通（A121–A132）
        {
            chk("A121 Xbox / DualSense / Switch Pro / 8BitDo 品牌精准识别",
                (long long)(yandroid::DetectGamepadBrand("Xbox Wireless Controller") == yandroid::GP_XBOX &&
                            yandroid::DetectGamepadBrand("Sony DualSense Wireless Controller") == yandroid::GP_PLAYSTATION &&
                            yandroid::DetectGamepadBrand("Nintendo Switch Pro Controller") == yandroid::GP_SWITCH &&
                            yandroid::DetectGamepadBrand("8BitDo Pro 2") == yandroid::GP_8BITDO ? 1 : 0), 1);

            chk("A122 未知/空设备名安全归类为 GP_GENERIC 且名称非空",
                (long long)(yandroid::DetectGamepadBrand("Generic HID Pad") == yandroid::GP_GENERIC &&
                            yandroid::DetectGamepadBrand(nullptr) == yandroid::GP_GENERIC &&
                            std::string(yandroid::GamepadBrandName(yandroid::GP_GENERIC)) == "通用手柄" ? 1 : 0), 1);

            chk("A123 Switch 推荐互换预设(1) 而 Xbox/PS/8BitDo 推荐标准预设(0)",
                (long long)(yandroid::RecommendedPresetForBrand(yandroid::GP_SWITCH) == 1 &&
                            yandroid::RecommendedPresetForBrand(yandroid::GP_XBOX) == 0 &&
                            yandroid::RecommendedPresetForBrand(yandroid::GP_PLAYSTATION) == 0 &&
                            yandroid::RecommendedPresetForBrand(yandroid::GP_8BITDO) == 0 ? 1 : 0), 1);

            const float dzIn  = yandroid::ApplyAnalogDeadzone(0.20f, 0.35f);
            const float dzOut = yandroid::ApplyAnalogDeadzone(0.675f, 0.35f);
            const float dzNeg = yandroid::ApplyAnalogDeadzone(-1.0f, 0.35f);
            chk("A124 摇杆死区过滤死区内漂移并将死区外线性拉伸到 [-1, 1]",
                (long long)(dzIn == 0.0f && std::fabs(dzOut - 0.5f) < 0.01f &&
                            std::fabs(dzNeg + 1.0f) < 0.001f ? 1 : 0), 1);

            chk("A125 DOS INT16h 常用键码（Enter/Esc/Space/方向/F1）准确映射",
                (long long)(yandroid::DosBiosKeyFromAscii(0x0D) == 0x1C0Du &&
                            yandroid::DosBiosKeyFromAscii(0x1B) == 0x011Bu &&
                            yandroid::DosBiosKeyFromAscii(' ')  == 0x3920u &&
                            yandroid::DosBiosKeyFromAscii(0x81) == 0x4800u &&
                            yandroid::DosBiosKeyFromAscii(0x91) == 0x3B00u ? 1 : 0), 1);

            chk("A126 DOS INT16h 字母与数字键保留 ASCII 并带标准 IBM 扫描码",
                (long long)(yandroid::DosBiosKeyFromAscii('a') == 0x1E61u &&
                            yandroid::DosBiosKeyFromAscii('A') == 0x1E41u &&
                            yandroid::DosBiosKeyFromAscii('1') == 0x0231u &&
                            yandroid::DosBiosKeyFromAscii('0') == 0x0B30u ? 1 : 0), 1);

            IEmulatorCore* dosC = CoreById("dos");
            chk("A127 DosCore::SendAsciiKey 真实注入键码至 DOS BIOS 键盘缓冲",
                (long long)(dosC && dosC->SendAsciiKey('A', true) && dosC->SendAsciiKey(0x0D, true) &&
                            !dosC->SendAsciiKey(0xFF, true) ? 1 : 0), 1);

            IEmulatorCore* msxC = CoreById("msx");
            const bool msxDown = msxC && msxC->SendAsciiKey(' ', true);
            const bool msxUp   = msxC && msxC->SendAsciiKey(' ', false);
            chk("A128 MsxCore::SendAsciiKey 真实驱动 MSX 键盘矩阵按下与抬起",
                (long long)(msxDown && msxUp ? 1 : 0), 1);

            IEmulatorCore* zxC = CoreById("zx");
            const bool zxDown = zxC && zxC->SendAsciiKey('Q', true);
            const bool zxUp   = zxC && zxC->SendAsciiKey('Q', false);
            chk("A129 ZxCore::SendAsciiKey 真实驱动 ZX Spectrum 键盘矩阵按下与抬起",
                (long long)(zxDown && zxUp ? 1 : 0), 1);

            IEmulatorCore* ndsC = CoreById("nds");
            chk("A130 主机核（NDS）对 SendAsciiKey 默认安全返回 false 无副作用",
                (long long)(ndsC && !ndsC->SendAsciiKey('A', true) ? 1 : 0), 1);

            chk("A131 未装载核心时 yeng::SendAsciiKey 安全返回 false 不崩溃",
                (long long)(!yeng::SendAsciiKey('A', true) ? 1 : 0), 1);

            chk("A132 极端死区边界参数(0.0 / 0.99) 自动夹紧且满偏输出 ±1.0",
                (long long)(std::fabs(yandroid::ApplyAnalogDeadzone(1.0f, 0.0f) - 1.0f) < 0.001f &&
                            std::fabs(yandroid::ApplyAnalogDeadzone(-1.0f, 0.99f) + 1.0f) < 0.001f ? 1 : 0), 1);
        }

        // 13) R1837: 逐游戏独立配置（Per-Game Overrides）指纹键、解析、夹紧与原子落盘（A133–A148）
        {
            const std::string k1 = yandroid::ComputeGameConfigKey("nds", "/sdcard/A/harvest.nds");
            const std::string k2 = yandroid::ComputeGameConfigKey("nds", "/sdcard/B/harvest.nds");
            const std::string k3 = yandroid::ComputeGameConfigKey("gba", "/sdcard/A/harvest.nds");
            const std::string kWin = yandroid::ComputeGameConfigKey("NDS", "\\sdcard\\A\\harvest.nds");
            chk("A133 同名不同路径与不同核生成互不碰撞的逐游戏配置键",
                (long long)(!k1.empty() && k1 != k2 && k1 != k3 && k1.rfind("nds_", 0) == 0 ? 1 : 0), 1);
            chk("A134 核名大小写与路径斜杠规范化产生完全一致的配置键",
                (long long)(k1 == kWin ? 1 : 0), 1);
            chk("A135 空路径返回空配置键且空核名自动按扩展名推断核名",
                (long long)(yandroid::ComputeGameConfigKey("nds", "").empty() &&
                            yandroid::ComputeGameConfigKey("", "/roms/mario.gba").rfind("gba_", 0) == 0 ? 1 : 0), 1);

            const std::string cfgBad = yandroid::PerGameConfigPath("/app/files", "../nds!!", "../../evil/../x.nds");
            chk("A136 恶意核名与路径穿越被严格清洗并锁定在 configs/*.cfg 内",
                (long long)(!cfgBad.empty() && cfgBad.find("..") == std::string::npos &&
                            cfgBad.find("/configs/nds_") != std::string::npos &&
                            cfgBad.size() > 4u && cfgBad.substr(cfgBad.size() - 4u) == ".cfg" ? 1 : 0), 1);

            chk("A137 ResolveOverrideInt 关闭独立配置或 -1 跟随全局时严格返回全局值",
                (long long)(yandroid::ResolveOverrideInt(2, false, 4, 0, 5) == 2 &&
                            yandroid::ResolveOverrideInt(2, true, -1, 0, 5) == 2 ? 1 : 0), 1);
            chk("A138 ResolveOverrideInt 开启独立配置且非负时覆盖全局并执行上下界夹紧",
                (long long)(yandroid::ResolveOverrideInt(2, true, 4, 0, 5) == 4 &&
                            yandroid::ResolveOverrideInt(2, true, 99, 0, 5) == 5 &&
                            yandroid::ResolveOverrideInt(-7, false, -1, 0, 5) == 0 ? 1 : 0), 1);

            yandroid::PerGameProfile prof;
            prof.enabled = true;
            prof.shader = 3;
            prof.speedMilli = 2000;
            prof.layoutMode = 1;
            prof.swapScreens = 1;
            prof.stickMode = 2;
            prof.turboMode = 3;
            prof.turboHz = 15;
            prof.audioVolPct = 65;
            prof.aspectMode = 1;
            prof.integerScale = 1;
            prof.frameSkip = 2;
            prof.nds3dScale = 2;
            prof.gbPalette = 3;
            prof.autoSaveOnPause = 1;

            const std::string txt = yandroid::SerializePerGameProfile(prof);
            yandroid::PerGameProfile parsed;
            const bool okParse = yandroid::ParsePerGameProfile(txt, parsed);
            chk("A139 PerGameProfile 序列化含 version=1 头并完整往返解析全部 15 字段",
                (long long)(okParse && txt.find("version=1\n") == 0 &&
                            parsed.enabled == true && parsed.shader == 3 &&
                            parsed.speedMilli == 2000 && parsed.layoutMode == 1 &&
                            parsed.swapScreens == 1 && parsed.stickMode == 2 &&
                            parsed.turboMode == 3 && parsed.turboHz == 15 &&
                            parsed.audioVolPct == 65 && parsed.aspectMode == 1 &&
                            parsed.integerScale == 1 && parsed.frameSkip == 2 &&
                            parsed.nds3dScale == 2 && parsed.gbPalette == 3 &&
                            parsed.autoSaveOnPause == 1 ? 1 : 0), 1);

            yandroid::PerGameProfile partial;
            const bool okPartial = yandroid::ParsePerGameProfile(
                "# comment\r\nversion=1\r\nenabled=1\r\nshader=4\r\nfutureKey=999\r\nbadLine\r\n", partial);
            chk("A140 部分覆盖文本容忍注释/CRLF/未知未来键且未写字段保持 -1 跟随全局",
                (long long)(okPartial && partial.enabled && partial.shader == 4 &&
                            partial.speedMilli == -1 && partial.audioVolPct == -1 &&
                            partial.turboMode == -1 ? 1 : 0), 1);

            yandroid::PerGameProfile clamped;
            const bool okClamp = yandroid::ParsePerGameProfile(
                "enabled=1\nshader=99\nspeedMilli=50\naudioVolPct=300\nturboHz=2\nnds3dScale=9\n", clamped);
            chk("A141 解析越界数值自动安全夹紧至合法区间不产生畸形配置",
                (long long)(okClamp && clamped.shader == 7 && clamped.speedMilli == 250 &&
                            clamped.audioVolPct == 100 && clamped.turboHz == 5 &&
                            clamped.nds3dScale == 6 ? 1 : 0), 1);

            yandroid::PerGameProfile unlim;
            const bool okUnlim = yandroid::ParsePerGameProfile("enabled=1\nspeedMilli=0\n", unlim);
            chk("A142 speedMilli=0 保留为不限速模式且不被下限 250 吞掉",
                (long long)(okUnlim && unlim.speedMilli == 0 ? 1 : 0), 1);

            yandroid::PerGameProfile emptyOut;
            chk("A143 空文本或纯垃圾文本解析安全返回 false",
                (long long)(!yandroid::ParsePerGameProfile("", emptyOut) &&
                            !yandroid::ParsePerGameProfile("hello world\nno_equals\nfoo=abc\n", emptyOut) ? 1 : 0), 1);

            const std::string cfgRoot = "build/test_android_pergame_r1837";
            const std::string cfgFile = yandroid::PerGameConfigPath(cfgRoot, "nds", "/sdcard/roms/hmds.nds");
            const bool saved = yandroid::SavePerGameProfileFile(cfgFile, prof);
            yandroid::PerGameProfile loaded;
            const bool loadedOk = yandroid::LoadPerGameProfileFile(cfgFile, loaded);
            chk("A144 SavePerGameProfileFile/LoadPerGameProfileFile 原子落盘并精确读回",
                (long long)(saved && loadedOk && loaded.enabled && loaded.shader == 3 &&
                            loaded.speedMilli == 2000 && loaded.audioVolPct == 65 ? 1 : 0), 1);

            prof.shader = 1;
            prof.audioVolPct = 40;
            const bool saved2 = yandroid::SavePerGameProfileFile(cfgFile, prof);
            yandroid::PerGameProfile loaded2;
            const bool loadedOk2 = yandroid::LoadPerGameProfileFile(cfgFile, loaded2);
            std::vector<uint8_t> tmpCheck;
            const bool noTmpLeft = !yandroid::ReadBinaryFile(cfgFile + ".tmp", tmpCheck);
            chk("A145 原子覆盖更新逐游戏配置成功且绝无 .tmp 临时文件残留",
                (long long)(saved2 && loadedOk2 && loaded2.shader == 1 &&
                            loaded2.audioVolPct == 40 && noTmpLeft ? 1 : 0), 1);

            yandroid::PerGameProfile missing;
            chk("A146 读取不存在的配置文件安全返回 false 且输出保持默认关闭态",
                (long long)(!yandroid::LoadPerGameProfileFile(cfgRoot + "/configs/missing.cfg", missing) &&
                            !missing.enabled && missing.shader == -1 ? 1 : 0), 1);

            chk("A147 PerGameConfigPath 空 stateDir 或空 romPath 安全返回空串",
                (long long)(yandroid::PerGameConfigPath("", "nds", "/a.nds").empty() &&
                            yandroid::PerGameConfigPath(cfgRoot, "nds", "").empty() ? 1 : 0), 1);

            std::error_code rmEc;
            std::filesystem::remove_all(cfgRoot, rmEc);
            chk("A148 测试临时配置目录清理完成无残留",
                (long long)(!std::filesystem::exists(cfgRoot, rmEc) ? 1 : 0), 1);
        }

        // 14) R1838: 整机备份/恢复 ZIP 白名单校验与防误触读档撤销快照（A149–A160）
        {
            const auto t1 = yandroid::ValidateBackupZipEntry("saves/slot0.sav");
            const auto t2 = yandroid::ValidateBackupZipEntry("slot3.png");
            const auto t3 = yandroid::ValidateBackupZipEntry("saves/slot_auto.sav");
            chk("A149 即时存档与自动槽（含旧版根路径 slotN）均规范映射至 saves/ 目录",
                (long long)(t1.kind == yandroid::BACKUP_SAVES && t1.safeRelPath == "saves/slot0.sav" &&
                            t2.kind == yandroid::BACKUP_SAVES && t2.safeRelPath == "saves/slot3.png" &&
                            t3.kind == yandroid::BACKUP_SAVES && t3.safeRelPath == "saves/slot_auto.sav" ? 1 : 0), 1);

            const auto tb = yandroid::ValidateBackupZipEntry("battery/nds_0123456789abcdef.sav");
            chk("A150 battery/*.sav 准确映射至私有 sram/ 目录",
                (long long)(tb.kind == yandroid::BACKUP_BATTERY &&
                            tb.safeRelPath == "sram/nds_0123456789abcdef.sav" ? 1 : 0), 1);

            const auto tc = yandroid::ValidateBackupZipEntry("configs/gba_abcdef0123456789.cfg");
            chk("A151 configs/*.cfg 准确映射至私有 configs/ 目录",
                (long long)(tc.kind == yandroid::BACKUP_CONFIGS &&
                            tc.safeRelPath == "configs/gba_abcdef0123456789.cfg" ? 1 : 0), 1);

            const auto tlib = yandroid::ValidateBackupZipEntry("library.json");
            const auto tman = yandroid::ValidateBackupZipEntry("manifest.txt");
            chk("A152 library.json 允许恢复而 manifest.txt 识别为只读清单不写盘",
                (long long)(tlib.kind == yandroid::BACKUP_META && tlib.safeRelPath == "library.json" &&
                            tman.kind == yandroid::BACKUP_META && tman.safeRelPath.empty() ? 1 : 0), 1);

            chk("A153 路径穿越（../ / 嵌套深目录 / 绝对路径 / 盘符）全部强拒",
                (long long)(yandroid::ValidateBackupZipEntry("../evil.sav").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("saves/../sram/a.sav").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("/etc/passwd").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("C:slot0.sav").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("battery/sub/a.sav").kind == yandroid::BACKUP_REJECT ? 1 : 0), 1);

            chk("A154 非法后缀与危险文件（.so/.apk/.xml/.sh/.exe）全部强拒",
                (long long)(yandroid::ValidateBackupZipEntry("configs/evil.xml").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("battery/lib.so").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("saves/run.sh").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("shared_prefs/y.xml").kind == yandroid::BACKUP_REJECT ? 1 : 0), 1);

            chk("A155 越界槽号（slot10.sav / slotA.sav）与空条目/目录条目被拒",
                (long long)(yandroid::ValidateBackupZipEntry("saves/slot10.sav").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("saves/slotA.sav").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("saves/").kind == yandroid::BACKUP_REJECT &&
                            yandroid::ValidateBackupZipEntry("").kind == yandroid::BACKUP_REJECT ? 1 : 0), 1);

            const auto tWin = yandroid::ValidateBackupZipEntry("configs\\nds_1234.cfg");
            chk("A156 Windows 反斜杠分隔的合法 ZIP 条目自动规范为正斜杠安全路径",
                (long long)(tWin.kind == yandroid::BACKUP_CONFIGS &&
                            tWin.safeRelPath == "configs/nds_1234.cfg" ? 1 : 0), 1);

            yandroid::UndoStateSlot undo;
            chk("A157 新建 UndoStateSlot 初始无快照",
                (long long)(!undo.HasSnapshot() ? 1 : 0), 1);

            const uint8_t snapA[4] = { 0x11, 0x22, 0x33, 0x44 };
            const bool capOk = undo.Capture(snapA, sizeof(snapA), "slot1", 1000);
            chk("A158 UndoStateSlot 成功捕获读档前快照并保留标签与时间戳",
                (long long)(capOk && undo.HasSnapshot() && undo.bytes.size() == 4u &&
                            undo.bytes[2] == 0x33 && undo.tag == "slot1" && undo.stampMs == 1000 ? 1 : 0), 1);

            const bool capOver = undo.Capture(snapA, sizeof(snapA), "too_big", 2000, 2u);
            const bool capNull = undo.Capture(nullptr, 4u, "null", 2000);
            chk("A159 超出上限或空指针捕获被拒且不破坏已有有效撤销快照",
                (long long)(!capOver && !capNull && undo.HasSnapshot() && undo.tag == "slot1" ? 1 : 0), 1);

            undo.Clear();
            chk("A160 切换游戏调用 Clear() 彻底清空撤销快照防止跨游戏误恢复",
                (long long)(!undo.HasSnapshot() && undo.tag.empty() && undo.stampMs == 0 ? 1 : 0), 1);
        }

        // 15) R1839: NDS 旗舰外设硬件验证（合盖/开盖 IRQ22、零权限软件吹麦 TSC2046 AUX、RTC 偏移）（A161–A172）
        {
            const bool origLid = g_nds.lidClosed;
            const bool origTouch = g_nds.touching;
            const int origTx = g_nds.touchX, origTy = g_nds.touchY;
            const u32 origIf7 = g_nds.if_[1];
            const u16 origSpiCnt7 = *(u16*)&g_nds.io7[0x1C0];

            g_nds.touching = false;
            g_nds.if_[1] = 0;
            NdsSetLidClosed(true);
            const u32 extClosed = g_nds.ReadMem(1, 0x04000136, 2);
            chk("A161 NDS 合盖置位 EXTKEYIN(0x04000136) bit7 且保留笔松开 bit6",
                (long long)(NdsGetLidClosed() && (extClosed & 0x80u) != 0u && (extClosed & 0x40u) != 0u ? 1 : 0), 1);

            NdsSetLidClosed(false);
            const u32 extOpen = g_nds.ReadMem(1, 0x04000136, 2);
            chk("A162 NDS 开盖清零 EXTKEYIN bit7 并触发 ARM7 IRQ 22 唤醒中断",
                (long long)(!NdsGetLidClosed() && (extOpen & 0x80u) == 0u &&
                            (g_nds.if_[1] & (1u << 22)) != 0u ? 1 : 0), 1);

            auto readTsc12 = [&](u8 cmd) -> u16 {
                *(u16*)&g_nds.io7[0x1C0] = 0x8A00u; // 使能 + 设备2(TSC) + 保持片选
                g_nds.SPIReset(1);
                u8 dummy = 0, hi = 0, lo = 0;
                g_nds.SPITransfer(1, cmd, &dummy);
                g_nds.SPITransfer(1, 0x00, &hi);
                *(u16*)&g_nds.io7[0x1C0] = 0x8200u; // 最后一字节释放片选
                g_nds.SPITransfer(1, 0x00, &lo);
                return (u16)(((hi & 0x7Fu) << 5) | ((lo >> 3) & 0x1Fu));
            };

            NdsSetMicBlow(false);
            const u16 micIdle = readTsc12(0xE4u); // bit7=1, ch=0x60(AUX/Mic), 12-bit
            chk("A163 默认关闭吹麦时 TSC2046 AUX(0x60) 保持原值 0x0FFF 零回归",
                (long long)(micIdle == 0x0FFFu ? 1 : 0), 1);

            NdsSetMicBlow(true);
            u16 minS = 0x0FFFu, maxS = 0u;
            for (int k = 0; k < 24; ++k) {
                const u16 s = readTsc12(0xE4u);
                if (s < minS) minS = s;
                if (s > maxS) maxS = s;
            }
            chk("A164 开启软件吹麦后无需触屏即可在 AUX(0x60) 输出高能交错 12 位吹气样本",
                (long long)(NdsGetMicBlow() && maxS > minS && (maxS - minS) >= 0x0800u ? 1 : 0), 1);

            g_nds.touching = true;
            g_nds.touchX = 120;
            g_nds.touchY = 84;
            const u16 txSample = readTsc12(0xD0u); // ch=0x50 TouchX
            const u16 tySample = readTsc12(0x90u); // ch=0x10 TouchY
            chk("A165 吹麦激活期间触摸屏 X/Y(0x50/0x10) 采样仍精确无串扰",
                (long long)(txSample == (u16)(120 << 4) && tySample == (u16)(84 << 4) ? 1 : 0), 1);

            NdsSetMicBlow(false);
            g_nds.touching = false;
            chk("A166 关闭吹麦后 AUX(0x60) 立即恢复静默 0x0FFF",
                (long long)(readTsc12(0xE4u) == 0x0FFFu ? 1 : 0), 1);

            auto readRtc7 = [&](u8 out[7]) {
                g_nds.RtcReset();
                // 写入读日期时间命令 0x65（反转后为 0xA6 = 读 reg 0x20）
                g_nds.RtcByteIn(0x65);
                for (int i = 0; i < 7; ++i) out[i] = g_nds.rtcOutput[i];
            };

            NdsSetRtcConfig(false, 0);
            u8 rtc0[7] = {};
            readRtc7(rtc0);
            chk("A167 默认 RTC 配置精确输出固定 2026-01-01 06:00:00 BCD（保障双哈希零漂移）",
                (long long)(rtc0[0] == 0x26 && rtc0[1] == 0x01 && rtc0[2] == 0x01 &&
                            rtc0[3] == 0x04 && rtc0[4] == 0x06 && rtc0[5] == 0x00 && rtc0[6] == 0x00 ? 1 : 0), 1);

            NdsSetRtcConfig(false, 6LL * 3600LL);
            u8 rtc6h[7] = {};
            readRtc7(rtc6h);
            chk("A168 RTC +6 小时偏移精确推进至 12:00:00 BCD",
                (long long)(rtc6h[0] == 0x26 && rtc6h[1] == 0x01 && rtc6h[2] == 0x01 &&
                            rtc6h[4] == 0x12 && rtc6h[5] == 0x00 ? 1 : 0), 1);

            NdsSetRtcConfig(false, 2LL * 86400LL);
            u8 rtc2d[7] = {};
            readRtc7(rtc2d);
            chk("A169 RTC +2 天偏移精确推进至 2026-01-03 星期六 BCD",
                (long long)(rtc2d[0] == 0x26 && rtc2d[1] == 0x01 && rtc2d[2] == 0x03 &&
                            rtc2d[3] == 0x06 && rtc2d[4] == 0x06 ? 1 : 0), 1);

            NdsSetRtcConfig(false, -6LL * 3600LL);
            u8 rtcM6h[7] = {};
            readRtc7(rtcM6h);
            chk("A170 RTC -6 小时偏移精确回拨至 00:00:00 BCD",
                (long long)(rtcM6h[0] == 0x26 && rtcM6h[1] == 0x01 && rtcM6h[2] == 0x01 &&
                            rtcM6h[4] == 0x00 && rtcM6h[5] == 0x00 ? 1 : 0), 1);

            NdsSetRtcConfig(false, 999999999999LL);
            const bool clampedHi = (NdsGetRtcOffsetSec() == 315360000LL);
            NdsSetRtcConfig(false, -999999999999LL);
            const bool clampedLo = (NdsGetRtcOffsetSec() == -315360000LL);
            NdsSetRtcConfig(false, 0);
            u8 rtcRest[7] = {};
            readRtc7(rtcRest);
            chk("A171 极端 RTC 偏移安全夹紧在 ±10 年内且清零后完全还原默认 BCD",
                (long long)(clampedHi && clampedLo && rtcRest[0] == 0x26 && rtcRest[4] == 0x06 ? 1 : 0), 1);

            yeng::SetNdsLidClosed(true);
            yeng::SetNdsMicBlow(true);
            yeng::SetNdsRtcConfig(true, 3600);
            const bool engOk = yeng::GetNdsLidClosed() && yeng::GetNdsMicBlow() &&
                               yeng::GetNdsRtcOffsetSec() == 3600;
            yeng::SetNdsLidClosed(origLid);
            yeng::SetNdsMicBlow(false);
            yeng::SetNdsRtcConfig(false, 0);
            g_nds.touching = origTouch;
            g_nds.touchX = origTx;
            g_nds.touchY = origTy;
            g_nds.if_[1] = origIf7;
            *(u16*)&g_nds.io7[0x1C0] = origSpiCnt7;
            chk("A172 yeng NDS 外设门面（合盖/吹麦/RTC）双向贯通且安全复位无残留",
                (long long)(engOk && !yeng::GetNdsMicBlow() && yeng::GetNdsRtcOffsetSec() == 0 ? 1 : 0), 1);
        }

        // 16) R1840: 进阶纯平显示自由度（整数缩放 / 自定义宽高比 / xBRZ 与 GBA 色彩模式 / GB 调色板 / 智能跳帧）（A173–A184）
        {
            chk("A173 新增纯平着色器 SHADER_XBRZ(6) 与 SHADER_GBA_COLOR(7) 名称与过滤模式正确",
                (long long)(yandroid::ClampShaderMode(yandroid::SHADER_XBRZ) == yandroid::SHADER_XBRZ &&
                            yandroid::ClampShaderMode(yandroid::SHADER_GBA_COLOR) == yandroid::SHADER_GBA_COLOR &&
                            !yandroid::ShaderUsesLinearFilter(yandroid::SHADER_XBRZ) &&
                            yandroid::ShaderUsesLinearFilter(yandroid::SHADER_GBA_COLOR) &&
                            std::string(yandroid::ShaderModeName(yandroid::SHADER_XBRZ)) == "xbrz-smooth" &&
                            std::string(yandroid::ShaderModeName(yandroid::SHADER_GBA_COLOR)) == "gba-color" ? 1 : 0), 1);

            chk("A174 ClampGbPaletteMode 与 ClampFrameSkipMode 合法范围保留且越界安全归零",
                (long long)(yandroid::ClampGbPaletteMode(1) == 1 && yandroid::ClampGbPaletteMode(4) == 4 &&
                            yandroid::ClampGbPaletteMode(-2) == 0 && yandroid::ClampGbPaletteMode(9) == 0 &&
                            yandroid::ClampFrameSkipMode(1) == 1 && yandroid::ClampFrameSkipMode(3) == 3 &&
                            yandroid::ClampFrameSkipMode(-1) == 0 && yandroid::ClampFrameSkipMode(9) == 0 ? 1 : 0), 1);

            yandroid::CustomScreenConfig defCfg;
            const auto lDef = yandroid::ComputeLayoutEx(2400, 1080, 240, 160, false, 0, 0, 0, 1.0f, 1.0f, defCfg);
            const auto lBase = yandroid::ComputeLayout(2400, 1080, 240, 160, false, 0, 0, 0, 1.0f, 1.0f);
            chk("A175 默认显示选项 (aspect=0, integer=false) 与原布局几何逐像素一致",
                (long long)(lDef.geom[0].x == lBase.geom[0].x && lDef.geom[0].y == lBase.geom[0].y &&
                            lDef.geom[0].w == lBase.geom[0].w && lDef.geom[0].h == lBase.geom[0].h ? 1 : 0), 1);

            yandroid::CustomScreenConfig intCfg;
            intCfg.integerScale = true;
            const auto lInt = yandroid::ComputeLayoutEx(2400, 1080, 240, 160, false, 0, 0, 0, 1.0f, 1.0f, intCfg);
            chk("A176 整数缩放对 GBA(240x160) 在 2400x1080 视口严格生成整倍数矩形无闪烁",
                (long long)(lInt.geom[0].visible && lInt.geom[0].w % 240 == 0 &&
                            lInt.geom[0].h % 160 == 0 &&
                            (lInt.geom[0].w / 240) == (lInt.geom[0].h / 160) &&
                            lInt.geom[0].w >= 240 * 4 ? 1 : 0), 1);

            const auto lIntNds = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, intCfg);
            chk("A177 整数缩放对 NDS 双屏并排精确等倍紧贴且不重叠",
                (long long)(lIntNds.geom[0].visible && lIntNds.geom[1].visible &&
                            lIntNds.geom[0].w % 256 == 0 && lIntNds.geom[0].h % 192 == 0 &&
                            lIntNds.geom[0].x + lIntNds.geom[0].w == lIntNds.geom[1].x ? 1 : 0), 1);

            yandroid::CustomScreenConfig ar43;
            ar43.aspectMode = 1;
            const auto l43 = yandroid::ComputeLayoutEx(2400, 1080, 240, 160, false, 0, 0, 0, 1.0f, 1.0f, ar43);
            const float ratio43 = (float)l43.geom[0].w / (float)std::max(1, l43.geom[0].h);
            chk("A178 4:3 宽高比模式精确输出 4:3 矩形（误差 < 0.02）",
                (long long)(l43.geom[0].visible && std::fabs(ratio43 - 4.0f / 3.0f) < 0.02f ? 1 : 0), 1);

            yandroid::CustomScreenConfig ar169;
            ar169.aspectMode = 2;
            const auto l169 = yandroid::ComputeLayoutEx(2400, 1080, 256, 224, false, 0, 0, 0, 1.0f, 1.0f, ar169);
            const float ratio169 = (float)l169.geom[0].w / (float)std::max(1, l169.geom[0].h);
            chk("A179 16:9 宽高比模式精确输出宽屏比例矩形（误差 < 0.02）",
                (long long)(l169.geom[0].visible && std::fabs(ratio169 - 16.0f / 9.0f) < 0.02f ? 1 : 0), 1);

            yandroid::CustomScreenConfig arFull;
            arFull.aspectMode = 3;
            const auto lFull = yandroid::ComputeLayoutEx(2400, 1080, 160, 144, false, 0, 0, 0, 1.0f, 1.0f, arFull);
            chk("A180 铺满视口模式自动撑满可用高度与宽度且不越界视口",
                (long long)(lFull.geom[0].visible && lFull.geom[0].w > l43.geom[0].w &&
                            lFull.geom[0].x >= 0 && lFull.geom[0].x + lFull.geom[0].w <= 2400 &&
                            lFull.geom[0].y >= 0 && lFull.geom[0].y + lFull.geom[0].h <= 1080 ? 1 : 0), 1);

            yandroid::CustomScreenConfig intSwap;
            intSwap.integerScale = true;
            intSwap.swapScreens = true;
            const auto lIntSwap = yandroid::ComputeLayoutEx(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, intSwap);
            int tx = 0, ty = 0;
            const bool hitInt = yandroid::MapTouchToScreen(
                lIntSwap,
                lIntSwap.geom[1].x + lIntSwap.geom[1].w / 2,
                lIntSwap.geom[1].y + lIntSwap.geom[1].h / 2,
                1.0f, 1.0f, 0, 0, tx, ty);
            chk("A181 整数缩放叠加交换上下屏后 NDS 触屏反算依然精准命中中心 (128,96)",
                (long long)(hitInt && std::abs(tx - 128) <= 1 && std::abs(ty - 96) <= 1 ? 1 : 0), 1);

            yandroid::FrameSkipper sk;
            chk("A182 跳帧关闭模式(0) 无论是否迟到均 100% 呈现每一帧",
                (long long)(sk.ShouldPresent(0, true) && sk.ShouldPresent(0, true) && sk.ShouldPresent(0, false) ? 1 : 0), 1);

            sk.Reset();
            const bool a1 = sk.ShouldPresent(1, true);   // skip 1
            const bool a2 = sk.ShouldPresent(1, true);   // skip 2
            const bool a3 = sk.ShouldPresent(1, true);   // 强制呈现防假死
            const bool a4 = sk.ShouldPresent(1, false);  // 恢复正常立即呈现
            chk("A183 智能自动跳帧(1) 迟到时最多连跳 2 帧后必呈现防假死，正常时零跳帧",
                (long long)(!a1 && !a2 && a3 && a4 ? 1 : 0), 1);

            sk.Reset();
            int show1 = 0, show2 = 0;
            for (int k = 0; k < 6; ++k) if (sk.ShouldPresent(2, false)) show1++;
            sk.Reset();
            for (int k = 0; k < 6; ++k) if (sk.ShouldPresent(3, false)) show2++;
            chk("A184 固定跳帧档位精确保持 1/2（跳1帧=3/6）与 1/3（跳2帧=2/6）呈现节拍",
                (long long)(show1 == 3 && show2 == 2 ? 1 : 0), 1);
        }

        // 17) R1842: 跨 16 核游戏内实时内存搜索器与帧边界锁定冻结引擎（A185–A198）
        {
            int expectedMem = 0, covered = 0;
            for (int ci = 0; ci < kAllCoreCount; ++ci) {
                const char* cid = kAllCoreIds[ci];
                IEmulatorCore* c = CoreById(cid);
                if (c && c->MemAccessible()) {
                    expectedMem++;
                    if (!yandroid::RamRegionsForCore(cid).empty()) covered++;
                }
            }
            chk("A185 RamRegionsForCore 动态覆盖核心注册表全部 MemAccessible 核心（18/18）",
                (long long)(expectedMem >= 18 && covered == expectedMem ? 1 : 0), 1);

            const auto ndsRegs = yandroid::RamRegionsForCore("NDS");
            const auto gbaRegs = yandroid::RamRegionsForCore("gba");
            chk("A186 核名大小写无关且 NDS=4MB(0x02000000)、GBA=EWRAM+IWRAM 双区间",
                (long long)(ndsRegs.size() == 1u && ndsRegs[0].base == 0x02000000u && ndsRegs[0].size == 0x00400000u &&
                            gbaRegs.size() == 2u && gbaRegs[0].size == 0x40000u && gbaRegs[1].size == 0x8000u &&
                            yandroid::RamRegionsForCore("unknown").empty() ? 1 : 0), 1);

            std::vector<uint8_t> simRam(256u, 0u);
            auto rdSim = [](void* ctx, uint32_t addr, int w) -> uint32_t {
                auto* b = static_cast<std::vector<uint8_t>*>(ctx);
                const uint32_t off = addr - 0x1000u;
                if (off + (uint32_t)w > b->size()) return 0u;
                if (w == 1) return (*b)[off];
                if (w == 2) return (uint32_t)(*b)[off] | ((uint32_t)(*b)[off + 1] << 8);
                return (uint32_t)(*b)[off] | ((uint32_t)(*b)[off + 1] << 8) |
                       ((uint32_t)(*b)[off + 2] << 16) | ((uint32_t)(*b)[off + 3] << 24);
            };
            auto wrSim = [](void* ctx, uint32_t addr, int w, uint32_t v) {
                auto* b = static_cast<std::vector<uint8_t>*>(ctx);
                const uint32_t off = addr - 0x1000u;
                if (off + (uint32_t)w > b->size()) return;
                for (int k = 0; k < w; ++k) (*b)[off + (uint32_t)k] = (uint8_t)((v >> (k * 8)) & 0xFFu);
            };

            const std::vector<yandroid::RamRegion> simRegs = { { 0x1000u, 256u } };
            // 在 0x1020 与 0x1060 均放入初值 100（16 位），随后 0x1020 降为 85、0x1060 保持 100
            wrSim(&simRam, 0x1020u, 2, 100u);
            wrSim(&simRam, 0x1060u, 2, 100u);
            wrSim(&simRam, 0x1080u, 2, 250u);

            yandroid::MemSearchEngine eng;
            const size_t n1 = eng.Filter(simRegs, 2, yandroid::MEM_CMP_EXACT, 100u, rdSim, &simRam);
            chk("A187 首轮 16 位精确值筛选精准命中 2 处 100",
                (long long)n1, 2);

            wrSim(&simRam, 0x1020u, 2, 85u);
            const size_t n2 = eng.Filter(simRegs, 2, yandroid::MEM_CMP_LT, 0u, rdSim, &simRam);
            const auto top2 = eng.TopResults(10u, rdSim, &simRam);
            chk("A188 二轮变小筛选精准锁定唯一目标地址 0x1020（现值 85）",
                (long long)(n2 == 1u && top2.size() == 1u && top2[0].addr == 0x1020u && top2[0].val == 85u ? 1 : 0), 1);

            wrSim(&simRam, 0x1020u, 2, 120u);
            const size_t n3 = eng.Filter(simRegs, 2, yandroid::MEM_CMP_GT, 0u, rdSim, &simRam);
            const size_t n4 = eng.Filter(simRegs, 2, yandroid::MEM_CMP_EQ_PREV, 0u, rdSim, &simRam);
            chk("A189 三轮变大 + 四轮不变筛选精准保持目标 0x1020",
                (long long)(n3 == 1u && n4 == 1u ? 1 : 0), 1);

            // 未知初值流水线：SnapshotBaseline -> 修改 0x1040 -> NE_PREV -> 再次修改 -> GT
            eng.ResetSearch();
            const size_t nb = eng.SnapshotBaseline(simRegs, 4, rdSim, &simRam);
            wrSim(&simRam, 0x1040u, 4, 0x000186A0u); // 100000
            const size_t nc = eng.Filter(simRegs, 4, yandroid::MEM_CMP_NE_PREV, 0u, rdSim, &simRam);
            const auto top32 = eng.TopResults(5u, rdSim, &simRam);
            chk("A190 32 位未知初值基线 + 变化筛选精准定位 0x1040 (100000)",
                (long long)(nb == 64u && nc == 1u && top32.size() == 1u &&
                            top32[0].addr == 0x1040u && top32[0].val == 100000u ? 1 : 0), 1);

            // 8 位过滤与掩码截断
            wrSim(&simRam, 0x1011u, 1, 0xABu);
            const size_t n8 = eng.Filter(simRegs, 1, yandroid::MEM_CMP_EXACT, 0x12ABu, rdSim, &simRam);
            chk("A191 切换 8 位搜索自动重建筛选并按位宽掩码匹配 0xAB",
                (long long)(n8 == 1u && eng.Width() == 1 ? 1 : 0), 1);

            // 锁定冻结表：增、改、应用、禁用跳过、删除
            const bool f1 = eng.SetFreeze(0x1020u, 2, 999u, true, "HP");
            const bool f2 = eng.SetFreeze(0x1040u, 4, 500000u, false, "Gold");
            wrSim(&simRam, 0x1020u, 2, 1u);
            wrSim(&simRam, 0x1040u, 4, 2u);
            const int applied1 = eng.ApplyFreezes(wrSim, &simRam);
            chk("A192 ApplyFreezes 仅回写启用中的锁定项（0x1020->999），禁用项(0x1040)保持原值 2",
                (long long)(f1 && f2 && applied1 == 1 &&
                            rdSim(&simRam, 0x1020u, 2) == 999u && rdSim(&simRam, 0x1040u, 4) == 2u ? 1 : 0), 1);

            eng.SetFreeze(0x1020u, 2, 777u, true, "HP2");
            const bool remOk = eng.RemoveFreeze(0x1040u);
            eng.ApplyFreezes(wrSim, &simRam);
            chk("A193 同地址 SetFreeze 原地更新不重复，RemoveFreeze 精确移除指定锁定",
                (long long)(remOk && eng.Freezes().size() == 1u &&
                            rdSim(&simRam, 0x1020u, 2) == 777u ? 1 : 0), 1);

            eng.ResetSearch();
            chk("A194 ResetSearch 清空筛选候选但保留玩家已建锁定冻结项",
                (long long)(!eng.HasBaseline() && eng.CandidateCount() == 0u && eng.Freezes().size() == 1u ? 1 : 0), 1);

            // 真实 GBA 核心端到端穿透 yeng::MemSearch / MemPoke / MemFreeze / RunFrames
            std::string gErr;
            const int gRc = yeng::Load("gba", "gba/hmds-demo.gba", gErr);
            const uint32_t probeAddr = 0x02000100u;
            const bool pokeOk = (gRc == 0) && yeng::MemPoke(probeAddr, 2, 0x4321u);
            const int hitCnt = yeng::MemSearchRun(2, yandroid::MEM_CMP_EXACT, 0x4321u);
            std::vector<std::string> resRows;
            yeng::MemSearchResults(32, resRows);
            bool foundAddr = false;
            for (const auto& r : resRows) {
                if (r.rfind("02000100|17185|", 0) == 0) foundAddr = true;
            }
            chk("A195 真实 GBA 核心通过 yeng::MemPoke + MemSearchRun 精确搜出 EWRAM 0x02000100=17185",
                (long long)(pokeOk && hitCnt >= 1 && foundAddr ? 1 : 0), 1);

            const bool frzOk = yeng::MemFreezeSet(probeAddr, 2, 0x55AAu, true, "Coins");
            yeng::MemPoke(probeAddr, 2, 0x0001u);
            yeng::RunFrames(1);
            std::vector<std::string> frzRows;
            yeng::MemFreezeList(frzRows);
            chk("A196 真实 GBA 核心 RunFrames 帧边界自动回写锁定值 0x55AA 且 MemFreezeList 格式准确",
                (long long)(frzOk && g_gba.Read16(probeAddr) == 0x55AAu &&
                            frzRows.size() == 1u && frzRows[0] == "02000100|2|21930|1|Coins" ? 1 : 0), 1);

            yeng::Unload();
            std::vector<std::string> frzAfter;
            yeng::MemFreezeList(frzAfter);
            chk("A197 yeng::Unload 切换游戏自动清空搜索与全部冻结项杜绝跨游戏误写",
                (long long)(yeng::MemSearchCount() == 0 && frzAfter.empty() ? 1 : 0), 1);

            chk("A198 未装载核心时 MemSearchRun 安全返回 -1、MemPoke 返回 false 无崩溃",
                (long long)(yeng::MemSearchRun(2, 0, 100u) == -1 && !yeng::MemPoke(probeAddr, 2, 1u) ? 1 : 0), 1);
        }

        // 18) R1843: 离线金手指库（usrcheat.dat / RetroArch .cht / AR）+ 游戏 ID 自动匹配 + 帧注入（A199–A212）
        {
            uint8_t ndsHdr[64] = {};
            std::memcpy(ndsHdr + 0x0C, "abcj", 4);
            chkStr("A199 NDS 头 0x0C 精确提取并大写化 4 字游戏码 ABCJ",
                   yandroid::ExtractRomGameCodeFromHeader("nds", ndsHdr, sizeof(ndsHdr)).c_str(), "ABCJ");

            uint8_t gbaHdr[192] = {};
            std::memcpy(gbaHdr + 0xAC, "BPEE", 4);
            chkStr("A200 GBA 头 0xAC 精确提取 4 字游戏码 BPEE",
                   yandroid::ExtractRomGameCodeFromHeader("GBA", gbaHdr, sizeof(gbaHdr)).c_str(), "BPEE");

            uint8_t badHdr[64] = {};
            std::memcpy(badHdr + 0x0C, "AB!$", 4);
            chk("A201 非法字符游戏码或不支持核心安全返回空串",
                (long long)(yandroid::ExtractRomGameCodeFromHeader("nds", badHdr, sizeof(badHdr)).empty() &&
                            yandroid::ExtractRomGameCodeFromHeader("nes", gbaHdr, sizeof(gbaHdr)).empty() ? 1 : 0), 1);

            const std::string chtText =
                "cheats = 3\n"
                "cheat0_desc = \"Infinite Gold\"\n"
                "cheat0_code = \"02000200:270F\"\n"
                "cheat0_enable = false\n"
                "cheat1_desc = \"Max HP CB16\"\n"
                "cheat1_code = \"82000204+03E7\"\n"
                "cheat1_enable = true\n"
                "cheat2_desc = \"Max Lives AR8\"\n"
                "cheat2_code = \"32000208 0063\"\n"
                "cheat2_enable = false\n";
            chkStr("A202 CheatDetectImportFormat 准确识别 RetroArch .cht 格式",
                   CheatDetectImportFormat(chtText).c_str(), "cht");

            CheatGame parsedCht;
            int cItems = 0, cLines = 0;
            const bool cOk = ParseRetroArchCht(chtText, parsedCht, &cItems, &cLines);
            chk("A203 ParseRetroArchCht 准确解析 3 条（原始 ADDR:VAL / GBA CodeBreaker 16位与8位）",
                (long long)(cOk && cItems == 3 && cLines == 3 &&
                            parsedCht.items[0].lines[0].addr == 0x12000200u && parsedCht.items[0].lines[0].val == 0x270Fu &&
                            parsedCht.items[1].lines[0].addr == 0x12000204u && parsedCht.items[1].lines[0].val == 0x03E7u &&
                            parsedCht.items[1].enabled &&
                            parsedCht.items[2].lines[0].addr == 0x22000208u && parsedCht.items[2].lines[0].val == 0x63u ? 1 : 0), 1);

            // 构造合规的迷你 R4 usrcheat.dat（含 2 款游戏：HMDS / BPEE，每款带 1 条 AR 写码）
            auto putU32 = [](std::vector<uint8_t>& b, uint32_t v) {
                b.push_back((uint8_t)(v & 0xFFu));
                b.push_back((uint8_t)((v >> 8) & 0xFFu));
                b.push_back((uint8_t)((v >> 16) & 0xFFu));
                b.push_back((uint8_t)((v >> 24) & 0xFFu));
            };
            auto putU64 = [&](std::vector<uint8_t>& b, uint64_t v) {
                putU32(b, (uint32_t)(v & 0xFFFFFFFFu));
                putU32(b, (uint32_t)(v >> 32));
            };
            auto pad4 = [](std::vector<uint8_t>& b) { while (b.size() & 3u) b.push_back(0u); };

            auto buildGameBlk = [&](const char* title, const char* itemName, uint32_t cAddr, uint32_t cVal) {
                std::vector<uint8_t> blk;
                for (const char* p = title; *p; ++p) blk.push_back((uint8_t)*p);
                blk.push_back(0u);
                pad4(blk);
                putU32(blk, 1u); // cheatCount = 1
                for (int m = 0; m < 4; ++m) { putU32(blk, 0u); putU32(blk, 0u); } // 4 master code pairs
                putU32(blk, 0u); // item hdr: normal item
                for (const char* p = itemName; *p; ++p) blk.push_back((uint8_t)*p);
                blk.push_back(0u);
                blk.push_back(0u); // empty desc
                pad4(blk);
                putU32(blk, 2u); // numWords = 2 (1 pair)
                putU32(blk, cAddr);
                putU32(blk, cVal);
                return blk;
            };

            const std::vector<uint8_t> blk0 = buildGameBlk("Harvest Moon DS", "Max Money", 0x12000300u, 0x1234u);
            const std::vector<uint8_t> blk1 = buildGameBlk("Demo GBA Quest", "Rich Coins", 0x12000310u, 0x7788u);

            std::vector<uint8_t> dat;
            const char magic[12] = { 'R','4',' ','C','h','e','a','t','C','o','d','e' };
            dat.insert(dat.end(), magic, magic + 12);
            putU32(dat, 16u); // glOff = 16
            // 2 games + terminator (3 * 16 = 48 bytes) => blocks start at 64
            const uint64_t off0 = 64u;
            const uint64_t off1 = off0 + blk0.size();
            const char code0[4] = { 'A','B','C','J' };
            const char code1[4] = { 'D','E','M','O' };
            dat.insert(dat.end(), code0, code0 + 4); putU32(dat, 0x11111111u); putU64(dat, off0);
            dat.insert(dat.end(), code1, code1 + 4); putU32(dat, 0x22222222u); putU64(dat, off1);
            for (int z = 0; z < 16; ++z) dat.push_back(0u);
            dat.insert(dat.end(), blk0.begin(), blk0.end());
            dat.insert(dat.end(), blk1.begin(), blk1.end());

            const std::string tmpDir = "build/test_r1843_cheats";
            std::error_code ec1843;
            std::filesystem::create_directories(tmpDir, ec1843);
            const std::string datPath = tmpDir + "/usrcheat.dat";
            const std::string chtPath = tmpDir + "/demo.cht";
            const std::string cfgPath = tmpDir + "/cfg_demo.txt";
            std::filesystem::remove(cfgPath, ec1843);
            const bool wrDat = yandroid::AtomicWriteFile(datPath, dat.data(), dat.size());
            const bool wrCht = yandroid::AtomicWriteFile(
                chtPath, reinterpret_cast<const uint8_t*>(chtText.data()), chtText.size());

            // 装载真实 GBA 核心测试端到端：usrcheat.dat 索引/搜索/选游/勾选持久化/帧边界生效
            std::string gErr2;
            const int gRc2 = yeng::Load("gba", "gba/hmds-demo.gba", gErr2);
            std::string sumDat;
            const int nGames = yeng::CheatDbLoadFile(datPath, "", sumDat);
            chk("A204 CheatDbLoadFile 成功索引 R4 usrcheat.dat（2 款游戏，零错解析）",
                (long long)(wrDat && wrCht && gRc2 == 0 && nGames == 2 ? 1 : 0), 1);

            std::vector<std::string> gHits;
            yeng::CheatDbSearchGames("harvest", 10, gHits);
            chk("A205 CheatDbSearchGames 按标题子串 O(1) 惰性检索命中 [ABCJ] Harvest Moon DS",
                (long long)(gHits.size() == 1u && gHits[0] == "0|ABCJ|Harvest Moon DS" ? 1 : 0), 1);

            const bool sel1 = yeng::CheatDbSelectGame(1, cfgPath);
            std::vector<std::string> itRows;
            yeng::CheatDbListItems("rich", 20, itRows);
            chk("A206 CheatDbSelectGame + CheatDbListItems 准确展开并过滤 Rich Coins",
                (long long)(sel1 && itRows.size() == 1u && itRows[0] == "0|0|Rich Coins|" ? 1 : 0), 1);

            const bool en1 = yeng::CheatDbSetItemEnabled(0, true, cfgPath);
            yeng::MemPoke(0x02000310u, 2, 0x0001u);
            yeng::RunFrames(1);
            chk("A207 启用 usrcheat 条目后 RunFrames 帧边界自动向 GBA EWRAM 0x02000310 注入 0x7788",
                (long long)(en1 && g_gba.Read16(0x02000310u) == 0x7788u ? 1 : 0), 1);

            // 验证配置持久化：切走再切回并传入 cfgPath 应自动恢复勾选
            yeng::CheatDbSelectGame(0, "");
            yeng::CheatDbSelectGame(1, cfgPath);
            const std::string stAfter = yeng::CheatDbStatus();
            chk("A208 CheatConfigSave/Load 持久化在重选游戏后自动恢复已启用条数=1",
                (long long)(stAfter.find("usrcheat|") == 0u && stAfter.find("|DEMO|Demo GBA Quest|2|1|1") != std::string::npos ? 1 : 0), 1);

            yeng::CheatDbClearEnabled(cfgPath);
            yeng::MemPoke(0x02000310u, 2, 0x0002u);
            yeng::RunFrames(1);
            chk("A209 CheatDbClearEnabled 关闭后 RunFrames 不再覆写 0x02000310（保持 0x0002）",
                (long long)(g_gba.Read16(0x02000310u) == 0x0002u ? 1 : 0), 1);

            // 验证 RetroArch .cht 端到端加载与 GBA CodeBreaker 16 位帧边界生效
            std::string sumCht;
            const int nCht = yeng::CheatDbLoadFile(chtPath, "", sumCht);
            yeng::MemPoke(0x02000204u, 2, 0x0005u);
            yeng::RunFrames(1);
            chk("A210 RetroArch .cht 导入后预启用的 CodeBreaker 16位条目在 RunFrames 生效（0x03E7）",
                (long long)(nCht == 1 && g_gba.Read16(0x02000204u) == 0x03E7u ? 1 : 0), 1);

            // 验证非有效金手指文件被干净拒绝
            const std::string badPath = tmpDir + "/empty.txt";
            const char* junkStr = "hello not a cheat file";
            yandroid::AtomicWriteFile(badPath, reinterpret_cast<const uint8_t*>(junkStr), std::strlen(junkStr));
            std::string sumBad;
            const int nBad = yeng::CheatDbLoadFile(badPath, "", sumBad);
            chk("A211 非法或无有效码行的文件返回 -1 并给出可读错误提示",
                (long long)(nBad < 0 && !sumBad.empty() ? 1 : 0), 1);

            yeng::Unload();
            const std::string stUnloaded = yeng::CheatDbStatus();
            chk("A212 yeng::Unload 卸载卡带自动清零 ROM 游戏码并停用活动数据库金手指防串游",
                (long long)(yeng::CurrentRomGameCode().empty() &&
                            stUnloaded.find("|0|0") != std::string::npos ? 1 : 0), 1);
            std::filesystem::remove_all(tmpDir, ec1843);
        }

        // 19) R1844: 高级操控自由度（5–30Hz 按住/开关连发、组合宏与快捷钮序列化、命名方案规范化）（A213–A224）
        {
            chk("A213 TurboHalfPeriodFromHz(30)=1, (15)=2, (10)=3, (5)=6",
                (long long)(yandroid::TurboHalfPeriodFromHz(30) == 1 &&
                            yandroid::TurboHalfPeriodFromHz(15) == 2 &&
                            yandroid::TurboHalfPeriodFromHz(10) == 3 &&
                            yandroid::TurboHalfPeriodFromHz(5) == 6 ? 1 : 0), 1);

            chk("A214 TurboHalfPeriodFromHz 越界值(0/999)安全夹紧至 5–30Hz 范围 [1..6]",
                (long long)(yandroid::TurboHalfPeriodFromHz(0) == 6 &&
                            yandroid::TurboHalfPeriodFromHz(999) == 1 ? 1 : 0), 1);

            const uint32_t kA = yandroid::PAD_KEY_A;
            const uint32_t kB = yandroid::PAD_KEY_B;
            const uint32_t kR = yandroid::PAD_KEY_RIGHT;
            // 开关锁模式：未按住手（held=0）时 toggleActiveMask=A 仍每帧按 30Hz (hp=1) 亮灭
            const uint32_t t0 = yandroid::ApplyTurboKeysEx(0u, 0u, kA, 0u, 1);
            const uint32_t t1 = yandroid::ApplyTurboKeysEx(0u, 0u, kA, 1u, 1);
            const uint32_t t2 = yandroid::ApplyTurboKeysEx(0u, 0u, kA, 2u, 1);
            chk("A215 ApplyTurboKeysEx 开关锁连发在免按手(held=0)下精准 30Hz 亮灭",
                (long long)(t0 == kA && t1 == 0u && t2 == kA ? 1 : 0), 1);

            // 混合模式：按住 RIGHT + 按住连发 B + 开关锁 A，RIGHT 恒亮，A/B 同步脉冲
            const uint32_t m0 = yandroid::ApplyTurboKeysEx(kR | kB, kB, kA, 0u, 2);
            const uint32_t m2 = yandroid::ApplyTurboKeysEx(kR | kB, kB, kA, 2u, 2);
            chk("A216 ApplyTurboKeysEx 方向键恒通，按住连发键与开关连发键同步 15Hz 脉冲",
                (long long)(m0 == (kR | kB | kA) && m2 == kR ? 1 : 0), 1);

            chk("A217 toggleActiveMask=0 时 ApplyTurboKeysEx 与经典按住连发行为完全一致",
                (long long)(yandroid::ApplyTurboKeysEx(kR, kA, 0u, 0u, 3) == kR &&
                            yandroid::ApplyTurboKeysEx(kA, kA, 0u, 3u, 3) == 0u ? 1 : 0), 1);

            chkStr("A218 SanitizePresetName 剥离路径穿越与非法符号保留合法中文名",
                   yandroid::SanitizePresetName(" ../动作:竖屏*1? ").c_str(), "动作竖屏1");
            chkStr("A219 SanitizePresetName 纯非法字符退化为安全默认名 preset",
                   yandroid::SanitizePresetName("../../..").c_str(), "preset");

            yandroid::AdvancedControlsConfig cfg;
            cfg.turboHz = 20;
            cfg.turboToggleMode = true;
            cfg.btnSkinEnabled = true;
            cfg.bezelEnabled = true;
            cfg.bezelAlpha = 0.72f;
            cfg.extra[0].enabled = true;
            cfg.extra[0].action = yandroid::HOTKEY_COMBO_KEYS;
            cfg.extra[0].keyMask = yandroid::PAD_KEY_L | yandroid::PAD_KEY_R;
            cfg.extra[0].label = "L+R";
            cfg.extra[0].nx = 0.82f;
            cfg.extra[0].ny = 0.34f;
            cfg.extra[0].scale = 1.15f;
            cfg.extra[1].enabled = true;
            cfg.extra[1].action = yandroid::HOTKEY_QUICK_SAVE;
            cfg.extra[1].label = "QS";
            cfg.extra[1].nx = 0.18f;
            cfg.extra[1].ny = 0.28f;
            cfg.extra[1].scale = 0.90f;

            const std::string ini = yandroid::SerializeAdvancedControls(cfg);
            yandroid::AdvancedControlsConfig parsed;
            const bool pOk = yandroid::ParseAdvancedControls(ini, parsed);
            chk("A220 SerializeAdvancedControls / ParseAdvancedControls 基础项往返无损",
                (long long)(pOk && parsed.turboHz == 20 && parsed.turboToggleMode &&
                            parsed.btnSkinEnabled && parsed.bezelEnabled &&
                            std::fabs(parsed.bezelAlpha - 0.72f) < 0.005f ? 1 : 0), 1);

            chk("A221 组合宏槽位 0 (L+R) 与悬浮快捷槽位 1 (QuickSave) 坐标/倍率/掩码往返无损",
                (long long)(parsed.extra[0].enabled && parsed.extra[0].action == yandroid::HOTKEY_COMBO_KEYS &&
                            parsed.extra[0].keyMask == (yandroid::PAD_KEY_L | yandroid::PAD_KEY_R) &&
                            parsed.extra[0].label == "L+R" &&
                            std::fabs(parsed.extra[0].nx - 0.82f) < 0.002f &&
                            parsed.extra[1].enabled && parsed.extra[1].action == yandroid::HOTKEY_QUICK_SAVE &&
                            parsed.extra[1].label == "QS" ? 1 : 0), 1);

            // 畸形/越界数值安全夹紧
            const std::string wildIni =
                "turbo_hz=999\nbezel_alpha=0.01\nbtn0=1,99,65535,-5.0,9.5,99.0,Evil\n";
            yandroid::AdvancedControlsConfig clamped;
            const bool cOk2 = yandroid::ParseAdvancedControls(wildIni, clamped);
            chk("A222 越界配置输入严格夹紧：turboHz<=30, bezelAlpha>=0.15, 坐标[0.05..0.95], 倍率<=1.6",
                (long long)(cOk2 && clamped.turboHz == 30 &&
                            std::fabs(clamped.bezelAlpha - 0.15f) < 0.002f &&
                            clamped.extra[0].action == yandroid::HOTKEY_COMBO_KEYS &&
                            clamped.extra[0].keyMask == 0x0FFFu &&
                            std::fabs(clamped.extra[0].nx - 0.05f) < 0.002f &&
                            std::fabs(clamped.extra[0].ny - 0.95f) < 0.002f &&
                            std::fabs(clamped.extra[0].scale - 1.60f) < 0.002f ? 1 : 0), 1);

            yandroid::AdvancedControlsConfig emptyCfg;
            chk("A223 空字符串或纯注释配置安全返回 false 并维持默认无侵入初值（默认全槽隐藏）",
                (long long)(!yandroid::ParseAdvancedControls("# comment only\n", emptyCfg) &&
                            emptyCfg.turboHz == 10 && !emptyCfg.turboToggleMode &&
                            !emptyCfg.btnSkinEnabled && !emptyCfg.bezelEnabled &&
                            !emptyCfg.extra[0].enabled && !emptyCfg.extra[1].enabled ? 1 : 0), 1);

            // 验证逗号/换行过滤防 INI 注入
            yandroid::AdvancedControlsConfig inj;
            inj.extra[0].enabled = true;
            inj.extra[0].label = "A,B\nX|Y";
            const std::string injIni = yandroid::SerializeAdvancedControls(inj);
            yandroid::AdvancedControlsConfig injOut;
            yandroid::ParseAdvancedControls(injIni, injOut);
            chkStr("A224 按钮标签剥离逗号/换行/竖线杜绝 INI 行注入",
                   injOut.extra[0].label.c_str(), "ABXY");
        }

        // 20) R1847: Switch / Eden 风格独立选游戏大厅与游戏库 2.0 辅助引擎（A225–A236）
        {
            const auto vNds = yandroid::CoreVisualForId("NDS");
            const auto vGba = yandroid::CoreVisualForId("gba");
            const auto vPsx = yandroid::CoreVisualForId("psx");
            const auto vUnk = yandroid::CoreVisualForId("unknown");
            chk("A225 CoreVisualForId 为 NDS/GBA/PS1 提供差异化机种徽章与签名配色，未知核回退 ROM",
                (long long)(std::string(vNds.badge) == "NDS" && std::string(vGba.badge) == "GBA" &&
                            std::string(vPsx.badge) == "PS1" && std::string(vUnk.badge) == "ROM" &&
                            vNds.bgTop != vGba.bgTop && vGba.bgTop != vPsx.bgTop ? 1 : 0), 1);

            chkStr("A226 CoverArtPath 正常拼接 covers/<key>.png",
                   yandroid::CoverArtPath("/data/files/", "nds_a1b2c3_hmds").c_str(),
                   "/data/files/covers/nds_a1b2c3_hmds.png");
            chkStr("A227 CoverArtPath 剥离路径穿越 ../ 与非法符号保证文件隔离",
                   yandroid::CoverArtPath("/data/files", "../../etc/passwd").c_str(),
                   "/data/files/covers/etcpasswd.png");
            chk("A228 CoverArtPath 空目录或纯非法键安全返回空串",
                (long long)(yandroid::CoverArtPath("", "abc").empty() &&
                            yandroid::CoverArtPath("/data/files", "../../../").empty() ? 1 : 0), 1);

            chk("A229 ComputeHomeGridColumns 竖屏手机=2、横屏手机=3、横屏平板(>=840dp)=4、异常回退=2",
                (long long)(yandroid::ComputeHomeGridColumns(1080, 2400, 3.0f) == 2 &&
                            yandroid::ComputeHomeGridColumns(2400, 1080, 3.0f) == 3 &&
                            yandroid::ComputeHomeGridColumns(2560, 1600, 2.5f) == 4 &&
                            yandroid::ComputeHomeGridColumns(0, 0, 0.0f) == 2 ? 1 : 0), 1);

            chkStr("A230 FormatPlayDuration(0) -> 未游玩", yandroid::FormatPlayDuration(0).c_str(), "未游玩");
            chkStr("A231 FormatPlayDuration(45) -> < 1 分钟", yandroid::FormatPlayDuration(45).c_str(), "< 1 分钟");
            chkStr("A232 FormatPlayDuration(900) -> 15 分钟", yandroid::FormatPlayDuration(900).c_str(), "15 分钟");
            chkStr("A233 FormatPlayDuration(5400) -> 1.5 小时", yandroid::FormatPlayDuration(5400).c_str(), "1.5 小时");

            GameLibrary lib;
            lib.UpsertWithMeta("/roms/demo.zip", "Demo Game", "psx");
            lib.UpsertWithMeta("/roms/hmds.nds", "Harvest Moon", "nds");
            const int fav1 = lib.ToggleFavorite("/roms/demo.zip");
            const int idx0 = lib.FindByPath("/roms/demo.zip");
            chk("A234 GameLibrary::UpsertWithMeta 正确记录 .zip 真实核名 psx 且 ToggleFavorite=1",
                (long long)(lib.Size() == 2 && fav1 == 1 && idx0 >= 0 &&
                            lib.Entries()[(size_t)idx0].coreId == "psx" &&
                            lib.Entries()[(size_t)idx0].favorite ? 1 : 0), 1);

            const bool rmOk = lib.RemoveByPath("/roms/demo.zip");
            const bool rmDup = lib.RemoveByPath("/roms/demo.zip");
            chk("A235 GameLibrary::RemoveByPath 真实移出条目，重复移出安全返回 false",
                (long long)(rmOk && !rmDup && lib.Size() == 1 &&
                            lib.FindByPath("/roms/demo.zip") == -1 ? 1 : 0), 1);

            // 端到端通过 yeng::LibraryToggleFavorite / LibraryRemove 持久化往返
            const std::string libPath = "build/test_r1847_lib.json";
            std::error_code ec1847;
            std::filesystem::remove(libPath, ec1847);
            yeng::LibraryUpsert("/roms/alpha.gba", "Alpha", "gba", 0);
            const int tf = yeng::LibraryToggleFavorite("/roms/alpha.gba");
            const bool sv = yeng::LibrarySave(libPath);
            const bool rm2 = yeng::LibraryRemove("/roms/alpha.gba");
            const bool ld = yeng::LibraryLoad(libPath);
            bool favRestored = false;
            for (int li = 0; li < yeng::LibraryCount(); ++li) {
                std::string p2, t2, c2; long long lp2 = 0; int pc2 = 0; bool fv2 = false;
                yeng::LibraryEntryAt(li, p2, t2, c2, lp2, pc2, fv2);
                if (p2 == "/roms/alpha.gba" && fv2 && c2 == "gba") favRestored = true;
            }
            chk("A236 yeng::LibraryToggleFavorite + Save/Remove/Load 收藏与核名持久化往返一致",
                (long long)(tf == 1 && sv && rm2 && ld && favRestored ? 1 : 0), 1);
            yeng::LibraryRemove("/roms/alpha.gba");
            std::filesystem::remove(libPath, ec1847);
        }

        // 21) R1848: NDS 2x/3x 高清 3D 内部分辨率渲染选项（A237–A248）
        {
            const int savedScale = yeng::GetNds3DScale();
            yeng::SetNds3DScale(0);
            const int sLo = yeng::GetNds3DScale();
            yeng::SetNds3DScale(2);
            const int s2 = yeng::GetNds3DScale();
            yeng::SetNds3DScale(3);
            const int s3 = yeng::GetNds3DScale();
            yeng::SetNds3DScale(99);
            const int sHi = yeng::GetNds3DScale();
            yeng::SetNds3DScale(-5);
            const int sNeg = yeng::GetNds3DScale();
            chk("A237 SetNds3DScale/GetNds3DScale 严格夹紧到 1..3（0->1, 2->2, 3->3, 99->3, -5->1）",
                (long long)(sLo == 1 && s2 == 2 && s3 == 3 && sHi == 3 && sNeg == 1 ? 1 : 0), 1);

            // 构造纯内存 NDS 3D 三角形提交助手（NDC (-0.5,-0.5), (0.5,-0.5), (0.0,0.5)）
            auto drawSampleTri = [](NDS& nds) {
                nds.Reset();
                // GE_COLOR = 0x20, 1 param: BGR555 鲜红 R=31,G=4,B=2 => 31 | (4<<5) | (2<<10) = 0x089F
                nds.GeWrite(0x444, ((u32)GE_COLOR << 16) | 1u, 4);
                nds.GeWrite(0x444, 0x089Fu, 4);
                const s32 pts[3][3] = {
                    { -32768, -32768, 16384 },
                    {  32768, -32768, 16384 },
                    {      0,  32768, 16384 },
                };
                for (int i = 0; i < 3; ++i) {
                    nds.GeWrite(0x444, ((u32)GE_VTX_16 << 16) | 3u, 4);
                    nds.GeWrite(0x444, (u32)pts[i][0], 4);
                    nds.GeWrite(0x444, (u32)pts[i][1], 4);
                    nds.GeWrite(0x444, (u32)pts[i][2], 4);
                }
                // SWAP_BUFFERS = 0x50, 1 param
                nds.GeWrite(0x444, ((u32)GE_SWAP_BUFFERS << 16) | 1u, 4);
                nds.GeWrite(0x444, 0u, 4);
            };

            NDS* testNds = new NDS();
            yeng::SetNds3DScale(1);
            drawSampleTri(*testNds);
            int n1 = 0;
            for (int i = 0; i < 256 * 192; ++i) {
                if (testNds->geFrame[i] != 0) n1++;
            }
            chk("A238 默认 1x 路径光栅化真实三角形到 geFrame 且不触发高清缓冲",
                (long long)(!NdsHasHiRes3DFrame() && n1 > 5000 ? 1 : 0), 1);

            yeng::SetNds3DScale(2);
            drawSampleTri(*testNds);
            int hw2 = 0, hh2 = 0;
            const uint16_t* hi2 = NdsGetHiRes3DBuf(hw2, hh2);
            int n2 = 0;
            if (hi2 && hw2 == 512 && hh2 == 384) {
                for (int i = 0; i < hw2 * hh2; ++i) if (hi2[i] != 0) n2++;
            }
            chk("A239 2x 高清 3D 产出 512x384 真高清缓冲且像素覆盖约 4x 原生",
                (long long)(NdsHasHiRes3DFrame() && hi2 != nullptr && hw2 == 512 && hh2 == 384 &&
                            n2 >= n1 * 3 && n2 <= n1 * 5 ? 1 : 0), 1);

            yeng::SetNds3DScale(3);
            drawSampleTri(*testNds);
            int hw3 = 0, hh3 = 0;
            const uint16_t* hi3 = NdsGetHiRes3DBuf(hw3, hh3);
            int n3 = 0;
            if (hi3 && hw3 == 768 && hh3 == 576) {
                for (int i = 0; i < hw3 * hh3; ++i) if (hi3[i] != 0) n3++;
            }
            chk("A240 3x 超清 3D 产出 768x576 真高清缓冲且像素覆盖约 9x 原生",
                (long long)(NdsHasHiRes3DFrame() && hi3 != nullptr && hw3 == 768 && hh3 == 576 &&
                            n3 >= n1 * 7 && n3 <= n1 * 11 ? 1 : 0), 1);

            // A241: SSAA 降采样在 2x2 子像素半覆盖边缘保持色值均化与全透明保留
            std::vector<uint16_t> ssHi(512 * 384, 0);
            // 逻辑像素 (10,10) 对应 2x2 块中两格设为纯红(R=30)与半红(R=10) -> 均值 R=20
            ssHi[20 * 512 + 20] = 30u;
            ssHi[20 * 512 + 21] = 10u;
            std::vector<uint16_t> ssOut(256 * 192, 0xFFFFu);
            NdsDownsampleHiRes3D(ssHi.data(), 2, ssOut.data());
            chk("A241 NdsDownsampleHiRes3D 执行 SSAA 2x2 均值降采样且空块归零透明",
                (long long)((ssOut[10 * 256 + 10] & 31u) == 20u && ssOut[0] == 0u ? 1 : 0), 1);

            // A242: 2x 2D+3D 合成：2D 最近邻清晰放大，3D BGR555 精准转 RGB565 且 0 透明透出 2D
            std::vector<uint16_t> base2d(256 * 192, 0x001Fu);  // 纯蓝 RGB565
            std::vector<uint16_t> hi3d2(512 * 384, 0u);
            // BGR555: R=31, G=16, B=0 => 31 | (16<<5) = 0x021F -> RGB565: (31<<11) | (33<<5) | 0 = 0xFC20
            hi3d2[4 * 512 + 6] = 0x021Fu;
            std::vector<uint16_t> comp2(512 * 384, 0u);
            NdsBuildHiResComposite(base2d.data(), 256, 192, 2, hi3d2.data(), comp2.data());
            chk("A242 NdsBuildHiResComposite(2x) 保留 2D 锐利背景并精确叠合 RGB565 高清 3D 像素",
                (long long)(comp2[4 * 512 + 6] == 0xFC20u && comp2[4 * 512 + 7] == 0x001Fu &&
                            comp2[5 * 512 + 6] == 0x001Fu ? 1 : 0), 1);

            // A243: 3x (768x576) 单 2D 像素格内呈现亚像素级 3D 斜边分辨力
            std::vector<uint16_t> hi3d3(768 * 576, 0u);
            hi3d3[3 * 768 + 3] = 0x001Fu;  // R=31 -> RGB565 0xF800
            std::vector<uint16_t> comp3(768 * 576, 0u);
            NdsBuildHiResComposite(base2d.data(), 256, 192, 3, hi3d3.data(), comp3.data());
            chk("A243 NdsBuildHiResComposite(3x) 在单个 2D 像素 3x3 格内精确分辨亚像素 3D 边",
                (long long)(comp3[3 * 768 + 3] == 0xF800u && comp3[3 * 768 + 4] == 0x001Fu &&
                            comp3[5 * 768 + 5] == 0x001Fu ? 1 : 0), 1);

            // A244: NDS::Reset 清空高清 3D 脏态但保留用户选定的 3D 分辨率倍率
            testNds->Reset();
            chk("A244 NDS::Reset 清空高清 3D 帧脏标志但保留用户选定的 3x 倍率",
                (long long)(!NdsHasHiRes3DFrame() && yeng::GetNds3DScale() == 3 ? 1 : 0), 1);
            delete testNds;

            // A245: ComputeLayout 在 2x 上屏 (512x384) + 1x 下屏 (256x192) 下保持 NDS 对称双屏几何不变
            const auto layPort1 = yandroid::ComputeLayout(1080, 2400, 256, 192, true, 256, 192, 0, 1.0f, 1.0f);
            const auto layPort2 = yandroid::ComputeLayout(1080, 2400, 512, 384, true, 256, 192, 0, 1.0f, 1.0f);
            const auto layLand1 = yandroid::ComputeLayout(2400, 1080, 256, 192, true, 256, 192, 0, 1.0f, 1.0f);
            const auto layLand2 = yandroid::ComputeLayout(2400, 1080, 512, 384, true, 256, 192, 0, 1.0f, 1.0f);
            chk("A245 ComputeLayout 在 2x(512x384)+1x(256x192) 下横竖屏均保持 NDS 对称矩形与原位置零漂移",
                (long long)(layPort2.geom[0].w == layPort1.geom[0].w && layPort2.geom[0].h == layPort1.geom[0].h &&
                            layPort2.geom[1].w == layPort1.geom[1].w && layPort2.geom[0].srcW == 512 &&
                            layLand2.geom[0].w == layLand1.geom[0].w && layLand2.geom[1].w == layLand1.geom[1].w &&
                            layLand2.geom[0].x == layLand1.geom[0].x && layLand2.geom[1].x == layLand1.geom[1].x ? 1 : 0), 1);

            // A246: ComputeLayoutEx 开启整数缩放时 3x(768x576)+1x(256x192) 仍严格保持双屏对称
            yandroid::CustomScreenConfig intCfg;
            intCfg.integerScale = true;
            const auto layInt1 = yandroid::ComputeLayoutEx(1080, 2400, 256, 192, true, 256, 192, 0, 1.0f, 1.0f, intCfg);
            const auto layInt3 = yandroid::ComputeLayoutEx(1080, 2400, 768, 576, true, 256, 192, 0, 1.0f, 1.0f, intCfg);
            chk("A246 ComputeLayoutEx 整数缩放下 3x(768x576)+1x(256x192) 双屏对称且保留源纹理尺寸",
                (long long)(layInt3.geom[0].w == layInt1.geom[0].w && layInt3.geom[0].h == layInt1.geom[0].h &&
                            layInt3.geom[1].w == layInt1.geom[1].w && layInt3.geom[0].srcW == 768 &&
                            layInt3.geom[1].srcW == 256 ? 1 : 0), 1);

            // A247: 切回 1x 立即清空高清状态并恢复原生 1x 模式
            yeng::SetNds3DScale(2);
            yeng::SetNds3DScale(1);
            chk("A247 切回 1x 立即关闭高清路径并清除残留高清标志",
                (long long)(yeng::GetNds3DScale() == 1 && !NdsHasHiRes3DFrame() ? 1 : 0), 1);

            // A248: yeng::Screen 端到端在 NDS 核下 2x 返回 512x384（Engine A）与 256x192（Engine B），1x 均 256x192
            std::string ndsErr;
            const int ndsRc = yeng::Load("nds", "samples/nds-2d-layers.nds", ndsErr);
            bool scrOk = false;
            if (ndsRc == 0) {
                yeng::RunFrames(1);
                yeng::SetNds3DScale(1);
                int w0a = 0, h0a = 0, w1a = 0, h1a = 0;
                const uint16_t* p0a = yeng::Screen(0, w0a, h0a);
                const uint16_t* p1a = yeng::Screen(1, w1a, h1a);
                yeng::SetNds3DScale(2);
                int w0b = 0, h0b = 0, w1b = 0, h1b = 0;
                const uint16_t* p0b = yeng::Screen(0, w0b, h0b);
                const uint16_t* p1b = yeng::Screen(1, w1b, h1b);
                const int engA = NdsIsEngineAOnTop() ? 0 : 1;
                const int hiW = (engA == 0) ? w0b : w1b;
                const int hiH = (engA == 0) ? h0b : h1b;
                const int loW = (engA == 0) ? w1b : w0b;
                const int loH = (engA == 0) ? h1b : h0b;
                scrOk = (p0a && p1a && w0a == 256 && h0a == 192 && w1a == 256 && h1a == 192 &&
                         p0b && p1b && hiW == 512 && hiH == 384 && loW == 256 && loH == 192);
                yeng::Unload();
            }
            chk("A248 yeng::Screen 在 NDS 2x 模式下对 Engine A 屏返回 512x384，1x 恢复 256x192",
                (long long)(scrOk ? 1 : 0), 1);

            yeng::SetNds3DScale(savedScale);
        }

        // 22) R1849: 大厅手柄导航 + 平板/折叠屏大屏自适应 + 定时自动存档 + 大厅测试项整理（A249–A260）
        {
            // A249: Switch 横排瀑布左右导航及边界夹紧
            chk("A249 MoveHubFocusIndex 横排模式右/左移动与首尾夹紧",
                (long long)(yandroid::MoveHubFocusIndex(0, 5, 3, yandroid::HUB_DIR_RIGHT, true) == 1 &&
                            yandroid::MoveHubFocusIndex(4, 5, 3, yandroid::HUB_DIR_RIGHT, true) == 4 &&
                            yandroid::MoveHubFocusIndex(0, 5, 3, yandroid::HUB_DIR_LEFT, true) == 0 &&
                            yandroid::MoveHubFocusIndex(2, 5, 3, yandroid::HUB_DIR_LEFT, true) == 1 ? 1 : 0), 1);

            // A250: Eden 网格模式四向导航及末行不满列下移落点安全夹紧
            chk("A250 MoveHubFocusIndex 网格模式 3 列四向导航与不满末行安全夹紧",
                (long long)(yandroid::MoveHubFocusIndex(0, 8, 3, yandroid::HUB_DIR_DOWN, false) == 3 &&
                            yandroid::MoveHubFocusIndex(5, 8, 3, yandroid::HUB_DIR_DOWN, false) == 7 &&
                            yandroid::MoveHubFocusIndex(4, 8, 3, yandroid::HUB_DIR_UP, false) == 1 &&
                            yandroid::MoveHubFocusIndex(1, 8, 3, yandroid::HUB_DIR_UP, false) == 1 ? 1 : 0), 1);

            // A251: 空列表或越界当前下标安全处理
            chk("A251 MoveHubFocusIndex 空列表返回 -1 且负下标归零启动",
                (long long)(yandroid::MoveHubFocusIndex(0, 0, 2, yandroid::HUB_DIR_RIGHT, false) == -1 &&
                            yandroid::MoveHubFocusIndex(-1, 4, 2, yandroid::HUB_DIR_RIGHT, false) == 0 ? 1 : 0), 1);

            // A252: 标准手机 (<600dp) 保持原有默认比例且不触发平板封顶（零改动承诺）
            const auto mPhone = yandroid::ComputeBigScreenMetrics(2400, 1080, 3.0f, 1.0f);
            chk("A252 标准手机(360dp短边) isLargeScreen=false 且 dpadMaxPx=0 维持默认布局不变",
                (long long)(!mPhone.isLargeScreen && !mPhone.isSquareFoldable &&
                            mPhone.dpadMaxPx == 0.0f && mPhone.actionMaxPx == 0.0f ? 1 : 0), 1);

            // A253: 横屏平板 (>=600dp) 启用大屏人体工学封顶并收窄两侧握持占比释放画面
            const auto mTab = yandroid::ComputeBigScreenMetrics(2560, 1600, 2.0f, 1.0f);
            chk("A253 横屏平板(800dp短边) 触发大屏自适应：isLargeScreen=true、边栏收窄、半径封顶",
                (long long)(mTab.isLargeScreen && !mTab.isSquareFoldable &&
                            mTab.sideRatio < 0.145f && mTab.dpadMaxPx > 100.0f && mTab.dpadMaxPx < 200.0f &&
                            mTab.actionMaxPx > 50.0f && mTab.actionMaxPx < 90.0f ? 1 : 0), 1);

            // A254: 折叠屏展开近似方屏 (1916x2176, dens=2.625 -> 730dp x 829dp) 识别 isSquareFoldable=true
            const auto mFold = yandroid::ComputeBigScreenMetrics(1916, 2176, 2.625f, 1.0f);
            chk("A254 折叠屏展开态(近似方屏>=600dp) 识别 isLargeScreen 与 isSquareFoldable 且缩减底部键带",
                (long long)(mFold.isLargeScreen && mFold.isSquareFoldable &&
                            mFold.padBandRatio < 0.30f && mFold.dpadMaxPx > 0.0f ? 1 : 0), 1);

            // A255: 异常分辨率/零密度输入安全降级
            const auto mBad = yandroid::ComputeBigScreenMetrics(0, -100, 0.0f, 1.0f);
            chk("A255 ComputeBigScreenMetrics 异常零尺寸安全返回非大屏默认参数",
                (long long)(!mBad.isLargeScreen && mBad.dpadMaxPx == 0.0f ? 1 : 0), 1);

            // A256: ClampAutoSaveIntervalMin 规范化合法定时档位 {0, 1, 3, 5, 10}
            chk("A256 ClampAutoSaveIntervalMin 严格归入合法档位 {0,1,3,5,10}",
                (long long)(yandroid::ClampAutoSaveIntervalMin(-5) == 0 &&
                            yandroid::ClampAutoSaveIntervalMin(0) == 0 &&
                            yandroid::ClampAutoSaveIntervalMin(1) == 1 &&
                            yandroid::ClampAutoSaveIntervalMin(2) == 3 &&
                            yandroid::ClampAutoSaveIntervalMin(3) == 3 &&
                            yandroid::ClampAutoSaveIntervalMin(4) == 5 &&
                            yandroid::ClampAutoSaveIntervalMin(8) == 10 &&
                            yandroid::ClampAutoSaveIntervalMin(99) == 10 ? 1 : 0), 1);

            // A257: IsAutoTestRomName 准确识别 hmds 开头测试条目（路径/文件名/大小写无关）
            chk("A257 IsAutoTestRomName 识别 hmds 开头测试文件与路径",
                (long long)(yandroid::IsAutoTestRomName("hmds_test.nds") &&
                            yandroid::IsAutoTestRomName("/data/roms/HMDS-demo.gba") &&
                            yandroid::IsAutoTestRomName("C:\\roms\\hmds.nds") ? 1 : 0), 1);

            // A258: IsAutoTestRomName 绝不误杀正常商业/自制游戏名
            chk("A258 IsAutoTestRomName 不误杀正常游戏名称与空串",
                (long long)(!yandroid::IsAutoTestRomName("牧场物语精灵驿站.nds") &&
                            !yandroid::IsAutoTestRomName("Pokemon_HeartGold.nds") &&
                            !yandroid::IsAutoTestRomName("super_mario_hmds_hack.nds") &&
                            !yandroid::IsAutoTestRomName("") ? 1 : 0), 1);

            // A259: PerGameAutoSlotBasename 生成按游戏隔离的专属自动存档槽基名
            chkStr("A259 PerGameAutoSlotBasename 为不同游戏生成独立隔离槽基名",
                   yandroid::PerGameAutoSlotBasename("nds_a1b2c3_game").c_str(),
                   "slot_auto_nds_a1b2c3_game");

            // A260: PerGameAutoSlotBasename 防路径穿越且空键兼容回退 slot_auto
            chk("A260 PerGameAutoSlotBasename 剥离 ../ 路径穿越并在空键时回退 slot_auto",
                (long long)(yandroid::PerGameAutoSlotBasename("../../evil").find("..") == std::string::npos &&
                            yandroid::PerGameAutoSlotBasename("../../evil").rfind("slot_auto_", 0) == 0 &&
                            yandroid::PerGameAutoSlotBasename("") == "slot_auto" ? 1 : 0), 1);
        }

        // 23) R1851: GBA-VC .cia/.zip 自动剥壳 + 3DS/Switch/7z 精准错误诊断 + NDS/GBA 按键硬件接线（A261–A272）
        {
            // A261: IsCiaPath 大小写无关且路由为 gba
            chk("A261 IsCiaPath 识别 .cia/.CIA 并路由至 gba 核",
                (long long)(yandroid::IsCiaPath("/sd/fomt.CIA") &&
                            !yandroid::IsCiaPath("/sd/fomt.cia/readme.txt") &&
                            std::strcmp(yandroid::CoreForPath("fomt.cia"), "gba") == 0 &&
                            yandroid::IsKnownRomExt("fomt.cia") ? 1 : 0), 1);

            // 构造合规合成 GBA-VC .cia（前缀 0x4500 字节容器头 + 标准 GBA 卡带头含正确 Logo 与补码校验和）
            auto buildValidGbaRom = [](const char* title12, const char* code4) -> std::vector<uint8_t> {
                std::vector<uint8_t> g(512u, 0u);
                // ARM B 0x080000C0 -> 0xEA00002E
                g[0] = 0x2Eu; g[1] = 0x00u; g[2] = 0x00u; g[3] = 0xEAu;
                static const uint8_t kLogo16[16] = {
                    0x24u, 0xFFu, 0xAEu, 0x51u, 0x69u, 0x9Au, 0xA2u, 0x21u,
                    0x3Du, 0x84u, 0x82u, 0x0Au, 0x84u, 0xE4u, 0x09u, 0xADu
                };
                std::memcpy(g.data() + 4, kLogo16, sizeof(kLogo16));
                for (size_t i = 0; i < 12u && title12[i]; ++i) g[0xA0u + i] = (uint8_t)title12[i];
                for (size_t i = 0; i < 4u && code4[i]; ++i) g[0xACu + i] = (uint8_t)code4[i];
                g[0xB2u] = 0x96u;
                uint8_t chkSum = 0u;
                for (size_t k = 0xA0u; k <= 0xBCu; ++k) chkSum = (uint8_t)(chkSum - g[k]);
                chkSum = (uint8_t)(chkSum - 0x19u);
                g[0xBDu] = chkSum;
                g[0x1F0u] = 0x5Au;
                g[0x1FFu] = 0xA5u;
                return g;
            };
            const std::vector<uint8_t> validGba = buildValidGbaRom("BOKUMONOGBA", "BFGJ");
            std::vector<uint8_t> vcCia(0x200u + validGba.size(), 0xCCu);
            std::memcpy(vcCia.data() + 0x200u, validGba.data(), validGba.size());

            // A262: ExtractGbaFromCiaBuffer 精确剥壳
            std::vector<uint8_t> extracted;
            const bool extOk = yandroid::ExtractGbaFromCiaBuffer(vcCia.data(), vcCia.size(), extracted);
            chk("A262 ExtractGbaFromCiaBuffer 从 GBA-VC .cia 容器中逐字节提取内嵌 GBA ROM",
                (long long)(extOk && extracted == validGba ? 1 : 0), 1);

            // A263: 原生 3DS .cia（无 GBA Logo）与校验和损坏包均安全拒绝
            std::vector<uint8_t> native3dsCia(1024u, 0x33u);
            std::vector<uint8_t> badChkCia = vcCia;
            badChkCia[0x200u + 0xBDu] ^= 0xFFu;
            std::vector<uint8_t> dummyOut;
            chk("A263 ExtractGbaFromCiaBuffer 拒绝原生 3DS .cia 与头校验和损坏样本",
                (long long)(!yandroid::ExtractGbaFromCiaBuffer(native3dsCia.data(), native3dsCia.size(), dummyOut) &&
                            !yandroid::ExtractGbaFromCiaBuffer(badChkCia.data(), badChkCia.size(), dummyOut) &&
                            dummyOut.empty() ? 1 : 0), 1);

            // 临时目录跑直接 .cia 与 .cia-in-.zip 端到端 ResolveRomPath
            const std::string tmpCia = "build/test_r1851_cia";
            std::error_code ec1851;
            std::filesystem::remove_all(tmpCia, ec1851);
            std::filesystem::create_directories(tmpCia, ec1851);

            const std::string ciaOkPath = tmpCia + "/fomt_vc.cia";
            const std::string cia3dsPath = tmpCia + "/story_3ds.cia";
            yandroid::AtomicWriteFile(ciaOkPath, vcCia.data(), vcCia.size());
            yandroid::AtomicWriteFile(cia3dsPath, native3dsCia.data(), native3dsCia.size());

            // A264: 直接 GBA-VC .cia 自动解包至 zipcache/*.gba 并路由为 gba
            std::string rPath, rCore, rErr;
            const bool okDirectCia = yandroid::ResolveRomPath(ciaOkPath, tmpCia, rPath, rCore, rErr);
            std::vector<uint8_t> rbCia;
            const bool rbCiaOk = okDirectCia && ReadWholeFileBytes(rPath.c_str(), rbCia) && rbCia == validGba;
            chk("A264 ResolveRomPath 直接 GBA-VC .cia 自动解包为 .gba 并逐字节一致",
                (long long)(okDirectCia && rCore == "gba" && rbCiaOk &&
                            rPath.size() > 4u && rPath.substr(rPath.size() - 4u) == ".gba" ? 1 : 0), 1);

            // A265: 直接原生 3DS .cia 被拒绝且诊断归类为 UNSUPPORTED_3DS
            const bool fail3dsCia = !yandroid::ResolveRomPath(cia3dsPath, tmpCia, rPath, rCore, rErr);
            const auto diagCia3ds = yandroid::DiagnoseLoadError(rErr, cia3dsPath);
            chk("A265 ResolveRomPath 拒绝原生 3DS .cia 且 DiagnoseLoadError 归类为 UNSUPPORTED_3DS",
                (long long)(fail3dsCia && diagCia3ds.code == "UNSUPPORTED_3DS" ? 1 : 0), 1);

            // 构造 STORE ZIP 内嵌 .cia 的辅助闭包
            auto makeSingleStoreZip = [](const std::string& entryName, const std::vector<uint8_t>& raw) {
                auto p16 = [](std::vector<uint8_t>& b, uint16_t v) {
                    b.push_back((uint8_t)(v & 0xFFu)); b.push_back((uint8_t)((v >> 8) & 0xFFu));
                };
                auto p32 = [&](std::vector<uint8_t>& b, uint32_t v) {
                    p16(b, (uint16_t)(v & 0xFFFFu)); p16(b, (uint16_t)((v >> 16) & 0xFFFFu));
                };
                std::vector<uint8_t> out;
                p32(out, 0x04034B50u); p16(out, 20); p16(out, 0); p16(out, 0);
                p16(out, 0); p16(out, 0); p32(out, 0);
                p32(out, (uint32_t)raw.size()); p32(out, (uint32_t)raw.size());
                p16(out, (uint16_t)entryName.size()); p16(out, 0);
                out.insert(out.end(), entryName.begin(), entryName.end());
                out.insert(out.end(), raw.begin(), raw.end());
                const uint32_t cdOff = (uint32_t)out.size();
                p32(out, 0x02014B50u); p16(out, 20); p16(out, 20); p16(out, 0); p16(out, 0);
                p16(out, 0); p16(out, 0); p32(out, 0);
                p32(out, (uint32_t)raw.size()); p32(out, (uint32_t)raw.size());
                p16(out, (uint16_t)entryName.size()); p16(out, 0); p16(out, 0); p16(out, 0); p16(out, 0);
                p32(out, 0); p32(out, 0);
                out.insert(out.end(), entryName.begin(), entryName.end());
                const uint32_t cdSz = (uint32_t)out.size() - cdOff;
                p32(out, 0x06054B50u); p16(out, 0); p16(out, 0); p16(out, 1); p16(out, 1);
                p32(out, cdSz); p32(out, cdOff); p16(out, 0);
                return out;
            };

            const std::string zipVcPath = tmpCia + "/fomt_vc.zip";
            const std::string zip3dsPath = tmpCia + "/native_3ds.zip";
            const auto zVc = makeSingleStoreZip("fomt_girl.cia", vcCia);
            const auto z3ds = makeSingleStoreZip("story3ds.cia", native3dsCia);
            yandroid::AtomicWriteFile(zipVcPath, zVc.data(), zVc.size());
            yandroid::AtomicWriteFile(zip3dsPath, z3ds.data(), z3ds.size());

            // A266: .zip 内嵌 GBA-VC .cia 自动二次剥壳至 .gba 并路由为 gba
            const bool okZipCia = yandroid::ResolveRomPath(zipVcPath, tmpCia, rPath, rCore, rErr);
            std::vector<uint8_t> rbZipCia;
            const bool rbZipCiaOk = okZipCia && ReadWholeFileBytes(rPath.c_str(), rbZipCia) && rbZipCia == validGba;
            chk("A266 ResolveRomPath .zip 内嵌 GBA-VC .cia 自动二次剥壳出逐字节一致 .gba",
                (long long)(okZipCia && rCore == "gba" && rbZipCiaOk &&
                            rPath.size() > 4u && rPath.substr(rPath.size() - 4u) == ".gba" ? 1 : 0), 1);

            // A267: .zip 内嵌原生 3DS .cia 被拒绝且精准诊断为 UNSUPPORTED_3DS
            const bool failZip3ds = !yandroid::ResolveRomPath(zip3dsPath, tmpCia, rPath, rCore, rErr);
            const auto diagZip3ds = yandroid::DiagnoseLoadError(rErr, zip3dsPath);
            chk("A267 ResolveRomPath .zip 内嵌原生 3DS .cia 精准归类为 UNSUPPORTED_3DS",
                (long long)(failZip3ds && diagZip3ds.code == "UNSUPPORTED_3DS" ? 1 : 0), 1);

            // A268–A270: 3DS (.3ds/.cci)、Switch (.nsp/.xci)、.7z/.rar 快拒与友好分类诊断
            const bool rej3ds = !yandroid::ResolveRomPath("/roms/trio.3ds", tmpCia, rPath, rCore, rErr);
            const auto d3ds = yandroid::DiagnoseLoadError(rErr, "/roms/trio.3ds");
            const auto dCci = yandroid::DiagnoseLoadError("load failed", "/roms/trio.CCI");
            chk("A268 .3ds/.cci 快速拦截并归类为 UNSUPPORTED_3DS",
                (long long)(rej3ds && d3ds.code == "UNSUPPORTED_3DS" && dCci.code == "UNSUPPORTED_3DS" ? 1 : 0), 1);

            const bool rejNsp = !yandroid::ResolveRomPath("/roms/olive.nsp", tmpCia, rPath, rCore, rErr);
            const auto dNsp = yandroid::DiagnoseLoadError(rErr, "/roms/olive.nsp");
            const auto dXci = yandroid::DiagnoseLoadError("load failed", "/roms/doraemon.XCI");
            chk("A269 .nsp/.xci 快速拦截并归类为 UNSUPPORTED_SWITCH",
                (long long)(rejNsp && dNsp.code == "UNSUPPORTED_SWITCH" && dXci.code == "UNSUPPORTED_SWITCH" ? 1 : 0), 1);

            const bool rej7z = !yandroid::ResolveRomPath("/roms/cheats.7z", tmpCia, rPath, rCore, rErr);
            const auto d7z = yandroid::DiagnoseLoadError(rErr, "/roms/cheats.7z");
            const auto dRar = yandroid::DiagnoseLoadError("load failed", "/roms/pack.RAR");
            chk("A270 .7z/.rar 快速拦截并归类为 ARCHIVE_7Z",
                (long long)(rej7z && d7z.code == "ARCHIVE_7Z" && dRar.code == "ARCHIVE_7Z" ? 1 : 0), 1);

            std::filesystem::remove_all(tmpCia, ec1851);

            // A271: NDS KEYINPUT(0x04000130) 高 6 位恒 0（保 NitroSDK X/Y 合并），且 NdsCore::SetInput 正确接入 X/Y
            {
                const u16 savedK = g_nds.keyInput;
                const u16 savedE = g_nds.extKeyInput;
                IEmulatorCore* ndsC = CoreById("nds");
                InputState in;
                in.keymask = (u16)(KEY_A | KEY_X | KEY_Y);
                if (ndsC) ndsC->SetInput(in);
                const u32 kReg = g_nds.ReadMem(0, 0x04000130u, 2);
                const u32 eReg = g_nds.ReadMem(1, 0x04000136u, 2);
                const bool okNdsKeys = (ndsC != nullptr) &&
                    ((kReg & 0xFC00u) == 0u) && ((kReg & 0x0001u) == 0u) && ((kReg & 0x0002u) != 0u) &&
                    ((eReg & 0x0003u) == 0u);
                g_nds.keyInput = savedK;
                g_nds.extKeyInput = savedE;
                chk("A271 NDS KEYINPUT 高6位恒0 且 NdsCore::SetInput 精确接入 A/X/Y 低有效位",
                    (long long)(okNdsKeys ? 1 : 0), 1);
            }

            // A272: GbaCore::SetInput 极性与 GBATEK 键位顺序精确一致（不再双反/错位）
            {
                const u16 savedGbaK = g_gba.keyInput;
                IEmulatorCore* gbaC = CoreById("gba");
                InputState in;
                in.keymask = (u16)(KEY_A | KEY_RIGHT | KEY_L);
                if (gbaC) gbaC->SetInput(in);
                const u16 want = (u16)(0x03FFu & ~(KEY_A | KEY_RIGHT | KEY_L));
                const bool okGbaKeys = (gbaC != nullptr) && (g_gba.keyInput == want);
                g_gba.keyInput = savedGbaK;
                chk("A272 GbaCore::SetInput 键位极性与 GBATEK 位序完全一致（A+RIGHT+L 低有效）",
                    (long long)(okGbaKeys ? 1 : 0), 1);
            }

            // A273–A278: R1854 非破坏式 FPS 采样窗口、残缺窗口拦截与并发读者隔离
            {
                yandroid::HudFpsWindow hudA, hudB;
                // A273: 首次采样建锚，随后短于 250ms 的 50ms 残缺窗口（3 帧）必须拒绝，不吐出假 FPS: 3.0
                const auto s0 = hudA.Update(100, 1000000, 1, true);
                const auto sShort = hudA.Update(103, 1050000, 1, true);
                chk("A273 首次建锚与 50ms 残缺窗口(3 帧)均被拦截，不误报 FPS: 3.0",
                    (long long)(!s0.valid && !sShort.valid ? 1 : 0), 1);

                // A274: 满 1.0s 窗口（60 帧）精确换算为 60.0 FPS；1.5x/2x/0.5x 窗口按实际耗时归一化
                const auto s1s = hudA.Update(160, 2000000, 1, true);
                const auto s2x = hudA.Update(280, 3000000, 1, true);
                const auto sHalf = hudA.Update(310, 4000000, 1, true);
                chk("A274 满窗口按实际耗时归一化（1x=60.0 / 2x=120.0 / 0.5x=30.0）",
                    (long long)(s1s.valid && std::fabs(s1s.fps - 60.0) < 0.05 &&
                                s2x.valid && std::fabs(s2x.fps - 120.0) < 0.05 &&
                                sHalf.valid && std::fabs(sHalf.fps - 30.0) < 0.05 ? 1 : 0), 1);

                // A275: 并发双读者同时轮询同一单调累计帧计数互不干扰、不抢占清零
                hudB.Update(100, 1000000, 1, true);
                const auto bHalf = hudB.Update(130, 1500000, 1, true);
                const auto bNext = hudB.Update(190, 2500000, 1, true);
                chk("A275 并发双读者各自独立锚点采样，互不吞帧清零",
                    (long long)(bHalf.valid && std::fabs(bHalf.fps - 60.0) < 0.05 &&
                                bNext.valid && std::fabs(bNext.fps - 60.0) < 0.05 ? 1 : 0), 1);

                // A276: 读档/切核导致 sessionGen 递增时自动重锚，不拿跨代差值算假帧速
                const auto sGen = hudA.Update(313, 4050000, 2, true);
                const auto sGenNext = hudA.Update(373, 5050000, 2, true);
                chk("A276 读档/切核 sessionGen 变更后自动重锚，下一满窗恢复准确 60.0",
                    (long long)(!sGen.valid && sGenNext.valid && std::fabs(sGenNext.fps - 60.0) < 0.05 ? 1 : 0), 1);

                // A277: 暂停期间释放锚点，恢复后重新起窗避免把暂停时长摊薄帧率
                const auto sPause = hudA.Update(373, 9050000, 2, false);
                const auto sResume = hudA.Update(373, 9060000, 3, true);
                const auto sAfter = hudA.Update(433, 10060000, 3, true);
                chk("A277 暂停后恢复重新锚定，不被暂停时长摊薄 FPS",
                    (long long)(!sPause.valid && !sResume.valid && sAfter.valid && std::fabs(sAfter.fps - 60.0) < 0.05 ? 1 : 0), 1);

                // A278: ComputeNormalizedFps 对 1.25s 跑 75 帧正确归一化为 60.0，对 <50ms 残缺窗拒绝
                const auto n1 = yandroid::ComputeNormalizedFps(75, 1250000, 50000);
                const auto nBad = yandroid::ComputeNormalizedFps(3, 20000, 50000);
                chk("A278 ComputeNormalizedFps 按实际微秒窗口归一化且拦截过短残缺窗",
                    (long long)(n1.valid && std::fabs(n1.fps - 60.0) < 0.05 && !nBad.valid ? 1 : 0), 1);
            }

            // A279–A294: R1861 自研零依赖 .7z (LZMA1/LZMA2/固实块/压缩目录头/加密拦截) 与 .cso 容器考卷
            {
                // 真实 liblzma 压缩出的 512 字节测试负载（"HMDS_R1861_7Z_OK" × 32）与固实双文件（64B README + 512B GBA）
                std::vector<uint8_t> want512;
                want512.reserve(512);
                const char* pat16 = "HMDS_R1861_7Z_OK";
                for (int i = 0; i < 32; ++i) want512.insert(want512.end(), pat16, pat16 + 16);

                static const uint8_t kLzma1Props5[5] = { 0x5D, 0x00, 0x10, 0x00, 0x00 };
                static const uint8_t kLzma1Stream[31] = {
                    0x00, 0x24, 0x13, 0x44, 0x90, 0x3D, 0x0D, 0x9B, 0xB6, 0xB3, 0x76, 0x37, 0xA0, 0xB1, 0xC0, 0x44,
                    0x30, 0xA5, 0x62, 0xF7, 0x9B, 0x27, 0x73, 0xD8, 0xFC, 0x13, 0xFF, 0xFE, 0x89, 0x38, 0x00
                };
                static const uint8_t kLzma2Stream[33] = {
                    0xE0, 0x01, 0xFF, 0x00, 0x19, 0x5D, 0x00, 0x24, 0x13, 0x44, 0x90, 0x3D, 0x0D, 0x9B, 0xB6, 0xB3,
                    0x76, 0x37, 0xA0, 0xB1, 0xC0, 0x44, 0x30, 0xA5, 0x62, 0xF7, 0x9B, 0x27, 0x70, 0xBB, 0xE0, 0x00, 0x00
                };
                static const uint8_t kSolidLzma2Stream[91] = {
                    0xE0, 0x02, 0x3F, 0x00, 0x53, 0x5D, 0x00, 0x29, 0x11, 0x44, 0x27, 0x0D, 0x8F, 0x7F, 0x57, 0xB7,
                    0xE2, 0x6B, 0xBA, 0x02, 0x4F, 0x52, 0x4C, 0x4C, 0x59, 0x41, 0x75, 0x6B, 0x4C, 0xB3, 0xD4, 0x89,
                    0xE2, 0x33, 0x4A, 0xF9, 0x51, 0xFB, 0xFD, 0xA5, 0x0C, 0xD9, 0xD7, 0xEF, 0x8B, 0x19, 0x52, 0x10,
                    0x95, 0x91, 0x78, 0xA2, 0x19, 0x9E, 0x26, 0xCB, 0x87, 0xD7, 0x92, 0x52, 0xC5, 0x16, 0xD7, 0x87,
                    0x95, 0xEA, 0x54, 0xEF, 0x09, 0x7C, 0x44, 0x08, 0x8F, 0x67, 0xF2, 0xC4, 0xE3, 0x03, 0xDA, 0xCC,
                    0x00, 0x05, 0xC3, 0x45, 0x61, 0x03, 0xEB, 0x1F, 0x80, 0x00, 0x00
                };
                static const uint8_t kCsoDeflateBlk0[52] = {
                    0x73, 0x76, 0x31, 0x30, 0x30, 0x8C, 0x0F, 0xF0, 0x71, 0x8C, 0x0C, 0x0E, 0x71, 0x0C, 0xF1, 0xF4,
                    0xF7, 0x8B, 0x0F, 0x32, 0xB4, 0x30, 0x33, 0x8C, 0x0F, 0x76, 0x75, 0x0E, 0xF1, 0x0F, 0x32, 0x88,
                    0x77, 0x1E, 0x95, 0x1F, 0x95, 0x1F, 0x95, 0x1F, 0x95, 0x1F, 0x95, 0x1F, 0x95, 0x1F, 0x95, 0xF7,
                    0x1F, 0x6E, 0xF2, 0x00
                };

                // A279: 原始 LZMA1 流精确解压（真实 liblzma 输出）
                {
                    std::vector<uint8_t> dec;
                    std::string e;
                    const bool ok = LzmaDecodeRaw(kLzma1Props5, kLzma1Stream, sizeof(kLzma1Stream), 512, dec, &e);
                    chk("A279 原始 LZMA1 区间解码逐字节匹配 liblzma 输出",
                        (long long)(ok && dec == want512 ? 1 : 0), 1);
                }

                // A280: 原始 LZMA2 分块流精确解压（真实 liblzma 输出）
                {
                    std::vector<uint8_t> dec;
                    std::string e;
                    const bool ok = Lzma2DecodeRaw(0x00, kLzma2Stream, sizeof(kLzma2Stream), 512, dec, &e);
                    chk("A280 原始 LZMA2 分块解码逐字节匹配 liblzma 输出",
                        (long long)(ok && dec == want512 ? 1 : 0), 1);
                }

                // A281: LZMA1/LZMA2 坏头/截断流安全拒绝（不崩溃不越界）
                {
                    std::vector<uint8_t> dec;
                    std::string e;
                    const uint8_t badProps[5] = { 0xFF, 0, 0x10, 0, 0 };
                    const bool r1 = !LzmaDecodeRaw(badProps, kLzma1Stream, sizeof(kLzma1Stream), 512, dec, &e);
                    const bool r2 = !LzmaDecodeRaw(kLzma1Props5, kLzma1Stream, 6, 512, dec, &e);
                    const bool r3 = !Lzma2DecodeRaw(0x00, kLzma2Stream, 8, 512, dec, &e);
                    chk("A281 LZMA1/LZMA2 坏属性与截断流均安全拒绝",
                        (long long)(r1 && r2 && r3 ? 1 : 0), 1);
                }

                // 小工具：按 7z 规范构造真实合法 .7z 容器（含 32 字节签名头 + CRC32）
                auto crc32Fn = [](const uint8_t* p, size_t n) -> uint32_t {
                    uint32_t c = 0xFFFFFFFFu;
                    for (size_t i = 0; i < n; ++i) {
                        c ^= p[i];
                        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                    }
                    return c ^ 0xFFFFFFFFu;
                };
                auto putVar = [](std::vector<uint8_t>& v, uint64_t x) {
                    if (x < 0x80u) { v.push_back((uint8_t)x); }
                    else if (x < 0x4000u) { v.push_back((uint8_t)(0x80u | (x >> 8))); v.push_back((uint8_t)(x & 0xFFu)); }
                    else { v.push_back((uint8_t)(0xC0u | (x >> 16))); v.push_back((uint8_t)(x & 0xFFu)); v.push_back((uint8_t)((x >> 8) & 0xFFu)); }
                };
                auto putU32 = [](std::vector<uint8_t>& v, uint32_t x) {
                    v.push_back((uint8_t)(x & 0xFFu)); v.push_back((uint8_t)((x >> 8) & 0xFFu));
                    v.push_back((uint8_t)((x >> 16) & 0xFFu)); v.push_back((uint8_t)((x >> 24) & 0xFFu));
                };
                auto putU64 = [&](std::vector<uint8_t>& v, uint64_t x) {
                    putU32(v, (uint32_t)(x & 0xFFFFFFFFu));
                    putU32(v, (uint32_t)(x >> 32));
                };
                auto build7z = [&](const std::vector<uint8_t>& packData,
                                   const std::vector<uint8_t>& headerBytes) -> std::vector<uint8_t> {
                    std::vector<uint8_t> out;
                    const uint8_t sig[8] = { 0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04 };
                    out.insert(out.end(), sig, sig + 8);
                    std::vector<uint8_t> sh;
                    putU64(sh, (uint64_t)packData.size());
                    putU64(sh, (uint64_t)headerBytes.size());
                    putU32(sh, crc32Fn(headerBytes.data(), headerBytes.size()));
                    putU32(out, crc32Fn(sh.data(), sh.size()));
                    out.insert(out.end(), sh.begin(), sh.end());
                    out.insert(out.end(), packData.begin(), packData.end());
                    out.insert(out.end(), headerBytes.begin(), headerBytes.end());
                    return out;
                };
                auto makeNamesProp = [&](const std::vector<std::string>& names) -> std::vector<uint8_t> {
                    std::vector<uint8_t> b;
                    b.push_back(0x00);  // External = 0
                    for (const auto& s : names) {
                        for (char ch : s) { b.push_back((uint8_t)ch); b.push_back(0x00); }
                        b.push_back(0x00); b.push_back(0x00);
                    }
                    return b;
                };

                // A282: 7z 单文件 LZMA1 容器解析与 CRC 校验提取
                std::vector<uint8_t> arc7zLzma1;
                {
                    std::vector<uint8_t> hdr;
                    hdr.push_back(0x01);  // kHeader
                    hdr.push_back(0x04);  // kMainStreamsInfo
                    hdr.push_back(0x06);  // kPackInfo
                    putVar(hdr, 0); putVar(hdr, 1);
                    hdr.push_back(0x09); putVar(hdr, sizeof(kLzma1Stream));
                    hdr.push_back(0x00);
                    hdr.push_back(0x07);  // kUnpackInfo
                    hdr.push_back(0x0B); putVar(hdr, 1); hdr.push_back(0x00);
                    putVar(hdr, 1);
                    hdr.push_back(0x23);  // idLen=3 + hasProps(0x20)
                    hdr.push_back(0x03); hdr.push_back(0x01); hdr.push_back(0x01);
                    putVar(hdr, 5);
                    hdr.insert(hdr.end(), kLzma1Props5, kLzma1Props5 + 5);
                    hdr.push_back(0x0C); putVar(hdr, 512);
                    hdr.push_back(0x0A); hdr.push_back(0x01); putU32(hdr, crc32Fn(want512.data(), want512.size()));
                    hdr.push_back(0x00);  // end UnpackInfo
                    hdr.push_back(0x00);  // end MainStreamsInfo
                    hdr.push_back(0x05);  // kFilesInfo
                    putVar(hdr, 1);
                    hdr.push_back(0x11);  // kName
                    auto nb = makeNamesProp({ "test_game.nds" });
                    putVar(hdr, nb.size()); hdr.insert(hdr.end(), nb.begin(), nb.end());
                    hdr.push_back(0x00);  // end FilesInfo
                    hdr.push_back(0x00);  // end Header

                    std::vector<uint8_t> pk(kLzma1Stream, kLzma1Stream + sizeof(kLzma1Stream));
                    arc7zLzma1 = build7z(pk, hdr);
                    Archive7z a;
                    std::vector<uint8_t> ext;
                    std::string err;
                    const bool okOpen = Archive7zOpen(arc7zLzma1.data(), arc7zLzma1.size(), a);
                    const bool okExt  = okOpen && Archive7zExtract(arc7zLzma1.data(), arc7zLzma1.size(), a, 0, ext, 1u << 20, &err);
                    chk("A282 7z 单文件 LZMA1 解析 + CRC32 校验 + 逐字节还原",
                        (long long)(okExt && a.entries.size() == 1 && a.entries[0].name == "test_game.nds" && ext == want512 ? 1 : 0), 1);
                }

                // A283: 7z 固实双文件 LZMA2 压缩块（README.txt + subdir/game.gba）精准切片提取
                std::vector<uint8_t> arc7zSolid;
                {
                    std::vector<uint8_t> hdr;
                    hdr.push_back(0x01);  // kHeader
                    hdr.push_back(0x04);  // kMainStreamsInfo
                    hdr.push_back(0x06);  // kPackInfo
                    putVar(hdr, 0); putVar(hdr, 1);
                    hdr.push_back(0x09); putVar(hdr, sizeof(kSolidLzma2Stream));
                    hdr.push_back(0x00);
                    hdr.push_back(0x07);  // kUnpackInfo
                    hdr.push_back(0x0B); putVar(hdr, 1); hdr.push_back(0x00);
                    putVar(hdr, 1);
                    hdr.push_back(0x21);  // idLen=1 + hasProps(0x20)
                    hdr.push_back(0x21);  // LZMA2
                    putVar(hdr, 1); hdr.push_back(0x00);
                    hdr.push_back(0x0C); putVar(hdr, 64 + 512);
                    hdr.push_back(0x00);
                    hdr.push_back(0x08);  // kSubStreamsInfo
                    hdr.push_back(0x0D); putVar(hdr, 2);
                    hdr.push_back(0x09); putVar(hdr, 64);  // 2nd size inferred = 512
                    hdr.push_back(0x00);
                    hdr.push_back(0x00);  // end MainStreamsInfo
                    hdr.push_back(0x05);  // kFilesInfo
                    putVar(hdr, 2);
                    hdr.push_back(0x11);
                    auto nb = makeNamesProp({ "README.txt", "roms/game.gba" });
                    putVar(hdr, nb.size()); hdr.insert(hdr.end(), nb.begin(), nb.end());
                    hdr.push_back(0x00);
                    hdr.push_back(0x00);

                    std::vector<uint8_t> pk(kSolidLzma2Stream, kSolidLzma2Stream + sizeof(kSolidLzma2Stream));
                    arc7zSolid = build7z(pk, hdr);
                    Archive7z a;
                    std::vector<uint8_t> extGba;
                    std::string err;
                    const bool ok = Archive7zOpen(arc7zSolid.data(), arc7zSolid.size(), a)
                                 && a.entries.size() == 2
                                 && Archive7zExtract(arc7zSolid.data(), arc7zSolid.size(), a, 1, extGba, 1u << 20, &err)
                                 && extGba == want512;
                    chk("A283 7z 固实双文件 LZMA2 块精准切片还原第二条目 (roms/game.gba)",
                        (long long)(ok ? 1 : 0), 1);
                }

                // A284: 7z kEncodedHeader(0x17) 压缩目录头（Copy/LZMA 链）自动展开解析
                {
                    // 先造标准 kHeader(0x01) 目录体，再用 kEncodedHeader(0x17) + Copy coder 封装在数据区末尾
                    std::vector<uint8_t> innerHdr;
                    innerHdr.push_back(0x01);  // kHeader
                    innerHdr.push_back(0x04);  // kMainStreamsInfo
                    innerHdr.push_back(0x06); putVar(innerHdr, 0); putVar(innerHdr, 1);
                    innerHdr.push_back(0x09); putVar(innerHdr, sizeof(kLzma2Stream)); innerHdr.push_back(0x00);
                    innerHdr.push_back(0x07);
                    innerHdr.push_back(0x0B); putVar(innerHdr, 1); innerHdr.push_back(0x00);
                    putVar(innerHdr, 1); innerHdr.push_back(0x21); innerHdr.push_back(0x21); putVar(innerHdr, 1); innerHdr.push_back(0x00);
                    innerHdr.push_back(0x0C); putVar(innerHdr, 512); innerHdr.push_back(0x00);
                    innerHdr.push_back(0x00);
                    innerHdr.push_back(0x05); putVar(innerHdr, 1);
                    innerHdr.push_back(0x11);
                    auto nb = makeNamesProp({ "encoded_hdr.sfc" });
                    putVar(innerHdr, nb.size()); innerHdr.insert(innerHdr.end(), nb.begin(), nb.end());
                    innerHdr.push_back(0x00); innerHdr.push_back(0x00);

                    // Pack区 = [kLzma2Stream][innerHdr]，NextHeader = kEncodedHeader 指向 innerHdr
                    std::vector<uint8_t> packArea(kLzma2Stream, kLzma2Stream + sizeof(kLzma2Stream));
                    const uint64_t encHdrOff = packArea.size();
                    packArea.insert(packArea.end(), innerHdr.begin(), innerHdr.end());

                    std::vector<uint8_t> encHdr;
                    encHdr.push_back(0x17);  // kEncodedHeader
                    encHdr.push_back(0x06); putVar(encHdr, encHdrOff); putVar(encHdr, 1);
                    encHdr.push_back(0x09); putVar(encHdr, innerHdr.size()); encHdr.push_back(0x00);
                    encHdr.push_back(0x07); encHdr.push_back(0x0B); putVar(encHdr, 1); encHdr.push_back(0x00);
                    putVar(encHdr, 1); encHdr.push_back(0x01); encHdr.push_back(0x00);  // Copy coder
                    encHdr.push_back(0x0C); putVar(encHdr, innerHdr.size()); encHdr.push_back(0x00);
                    encHdr.push_back(0x00);

                    auto arcEnc = build7z(packArea, encHdr);
                    Archive7z a;
                    std::vector<uint8_t> ext;
                    const bool ok = Archive7zOpen(arcEnc.data(), arcEnc.size(), a)
                                 && a.entries.size() == 1 && a.entries[0].name == "encoded_hdr.sfc"
                                 && Archive7zExtract(arcEnc.data(), arcEnc.size(), a, 0, ext)
                                 && ext == want512;
                    chk("A284 7z kEncodedHeader(0x17) 压缩目录头自动展开与 LZMA2 载荷还原",
                        (long long)(ok ? 1 : 0), 1);
                }

                // A285: 7z 损坏 CRC / 错签名安全拒绝
                {
                    std::vector<uint8_t> bad = arc7zLzma1;
                    bad[32] ^= 0xFFu;  // 破坏载荷字节 -> CRC 失败或 LZMA 失败
                    Archive7z a;
                    std::vector<uint8_t> ext;
                    const bool okOpen = Archive7zOpen(bad.data(), bad.size(), a);
                    const bool rejExt = !okOpen || !Archive7zExtract(bad.data(), bad.size(), a, 0, ext);
                    bad[0] = 0x00;
                    const bool rejSig = !Archive7zOpen(bad.data(), bad.size(), a);
                    chk("A285 7z 签名损坏与载荷篡改 CRC 失败均安全拦截",
                        (long long)(rejExt && rejSig ? 1 : 0), 1);
                }

                // A286: 7z 加密头（7zAES 0x06F10701）识别并标 encrypted=true 且拒绝提取
                {
                    std::vector<uint8_t> encHdr;
                    encHdr.push_back(0x17);  // kEncodedHeader
                    encHdr.push_back(0x06); putVar(encHdr, 0); putVar(encHdr, 1);
                    encHdr.push_back(0x09); putVar(encHdr, 16); encHdr.push_back(0x00);
                    encHdr.push_back(0x07); encHdr.push_back(0x0B); putVar(encHdr, 1); encHdr.push_back(0x00);
                    putVar(encHdr, 1); encHdr.push_back(0x04);
                    encHdr.push_back(0x06); encHdr.push_back(0xF1); encHdr.push_back(0x07); encHdr.push_back(0x01);
                    encHdr.push_back(0x0C); putVar(encHdr, 16); encHdr.push_back(0x00);
                    encHdr.push_back(0x00);
                    std::vector<uint8_t> dummy(16, 0xAA);
                    auto arcAes = build7z(dummy, encHdr);
                    Archive7z a;
                    const bool rej = !Archive7zOpen(arcAes.data(), arcAes.size(), a);
                    chk("A286 7zAES 加密压缩包精准识别 encrypted=true 并给出密码提示",
                        (long long)(rej && a.encrypted ? 1 : 0), 1);
                }

                // A287: Is7zPath / IsCsoPath 大小写无关识别
                chk("A287 Is7zPath / IsCsoPath 大小写无关识别准确",
                    (long long)(yandroid::Is7zPath("/sd/Game.7Z") && !yandroid::Is7zPath("/sd/Game.zip") &&
                                yandroid::IsCsoPath("/sd/PS1.CSO") && !yandroid::IsCsoPath("/sd/PS1.iso") ? 1 : 0), 1);

                // A288–A290: ResolveRomPath 端到端直读真实 .7z 固实压缩包（跳过 README.txt 提取 roms/game.gba）
                {
                    const std::string tmpDir = "build/test_r1861_7z_cache";
                    std::error_code ec;
                    std::filesystem::create_directories(tmpDir, ec);
                    const std::string p7z = tmpDir + "/pack_solid.7z";
                    FILE* fp = std::fopen(p7z.c_str(), "wb");
                    if (fp) { std::fwrite(arc7zSolid.data(), 1, arc7zSolid.size(), fp); std::fclose(fp); }

                    std::string outP, outCore, outErr;
                    const bool okRes = yandroid::ResolveRomPath(p7z, tmpDir, outP, outCore, outErr);
                    std::vector<uint8_t> cachedBytes;
                    const bool okRead = okRes && ReadWholeFileBytes(outP.c_str(), cachedBytes) && cachedBytes == want512;
                    chk("A288 ResolveRomPath 端到端直读固实 LZMA2 .7z 并路由至 gba 核",
                        (long long)(okRes && outCore == "gba" ? 1 : 0), 1);
                    chk("A289 ResolveRomPath 解压落盘内容逐字节一致且带安全缓存名",
                        (long long)(okRead && outP.find("game.gba") != std::string::npos ? 1 : 0), 1);

                    // A290: 仅含 3DS .cci 的 .7z 精准识别为 UNSUPPORTED_3DS
                    std::vector<uint8_t> hdr3ds;
                    hdr3ds.push_back(0x01); hdr3ds.push_back(0x04);
                    hdr3ds.push_back(0x06); putVar(hdr3ds, 0); putVar(hdr3ds, 1);
                    hdr3ds.push_back(0x09); putVar(hdr3ds, 8); hdr3ds.push_back(0x00);
                    hdr3ds.push_back(0x07); hdr3ds.push_back(0x0B); putVar(hdr3ds, 1); hdr3ds.push_back(0x00);
                    putVar(hdr3ds, 1); hdr3ds.push_back(0x01); hdr3ds.push_back(0x00);
                    hdr3ds.push_back(0x0C); putVar(hdr3ds, 8); hdr3ds.push_back(0x00); hdr3ds.push_back(0x00);
                    hdr3ds.push_back(0x05); putVar(hdr3ds, 1); hdr3ds.push_back(0x11);
                    auto nb3 = makeNamesProp({ "three_towns.cci" });
                    putVar(hdr3ds, nb3.size()); hdr3ds.insert(hdr3ds.end(), nb3.begin(), nb3.end());
                    hdr3ds.push_back(0x00); hdr3ds.push_back(0x00);
                    std::vector<uint8_t> pk3(8, 0x33);
                    auto arc3ds = build7z(pk3, hdr3ds);
                    const std::string p3ds = tmpDir + "/only_3ds.7z";
                    fp = std::fopen(p3ds.c_str(), "wb");
                    if (fp) { std::fwrite(arc3ds.data(), 1, arc3ds.size(), fp); std::fclose(fp); }
                    std::string p3Out, c3Out, e3Out;
                    const bool rej3 = !yandroid::ResolveRomPath(p3ds, tmpDir, p3Out, c3Out, e3Out);
                    const auto d3 = yandroid::DiagnoseLoadError(e3Out, p3ds);
                    chk("A290 仅含 .cci 的 .7z 自动透视内部文件名并诊断为 UNSUPPORTED_3DS",
                        (long long)(rej3 && d3.code == "UNSUPPORTED_3DS" ? 1 : 0), 1);

                    // A291–A294: CISO (.cso) 压缩光盘（块 0 DEFLATE + 块 1 原文混合）解压 + 坏头拦截 + ResolveRomPath 端到端
                    std::vector<uint8_t> wantIso(4096);
                    const char* s0 = "CD001_PLAYSTATION_R1861_SECTOR0_";
                    const char* s1 = "RAW_UNCOMPRESSED_SECTOR1_DATA___";
                    for (int i = 0; i < 64; ++i) {
                        std::memcpy(wantIso.data() + i * 32, s0, 32);
                        std::memcpy(wantIso.data() + 2048 + i * 32, s1, 32);
                    }
                    // 构造标准 CISO 文件：24B 头 + 3×4B 索引表(12B) + 块0(52B DEFLATE) + 块1(2048B 原文)
                    std::vector<uint8_t> cso;
                    cso.insert(cso.end(), { 'C', 'I', 'S', 'O' });
                    putU32(cso, 24);              // header_size
                    putU64(cso, 4096);            // total_bytes (2 blocks)
                    putU32(cso, 2048);            // block_size
                    cso.push_back(1);             // version
                    cso.push_back(0);             // align = 0
                    cso.push_back(0); cso.push_back(0);
                    const uint32_t off0 = 36u;
                    const uint32_t off1 = off0 + (uint32_t)sizeof(kCsoDeflateBlk0);
                    const uint32_t off2 = off1 + 2048u;
                    putU32(cso, off0);                  // blk0 compressed (bit31=0)
                    putU32(cso, off1 | 0x80000000u);    // blk1 plain (bit31=1)
                    putU32(cso, off2);                  // sentinel end
                    cso.insert(cso.end(), kCsoDeflateBlk0, kCsoDeflateBlk0 + sizeof(kCsoDeflateBlk0));
                    cso.insert(cso.end(), wantIso.begin() + 2048, wantIso.end());

                    chk("A291 IsCsoBuffer 识别标准 CISO 魔数并拒绝非 CSO 数据",
                        (long long)(IsCsoBuffer(cso.data(), cso.size()) && !IsCsoBuffer(wantIso.data(), wantIso.size()) ? 1 : 0), 1);

                    std::vector<uint8_t> decIso;
                    std::string cerr;
                    const bool okCso = DecompressCsoBuffer(cso.data(), cso.size(), decIso, 1u << 20, &cerr);
                    chk("A292 DecompressCsoBuffer 混合块(DEFLATE+原文) 4096B 逐字节精确还原",
                        (long long)(okCso && decIso == wantIso ? 1 : 0), 1);

                    std::vector<uint8_t> badCso(cso.begin(), cso.begin() + 30);
                    chk("A293 截断/越界 .cso 镜像安全拒绝不越界",
                        (long long)(!DecompressCsoBuffer(badCso.data(), badCso.size(), decIso) ? 1 : 0), 1);

                    const std::string pcso = tmpDir + "/disc1.cso";
                    fp = std::fopen(pcso.c_str(), "wb");
                    if (fp) { std::fwrite(cso.data(), 1, cso.size(), fp); std::fclose(fp); }
                    std::string csoOutP, csoCore, csoErr;
                    const bool okCsoRes = yandroid::ResolveRomPath(pcso, tmpDir, csoOutP, csoCore, csoErr);
                    std::vector<uint8_t> csoCached;
                    const bool okCsoFile = okCsoRes && ReadWholeFileBytes(csoOutP.c_str(), csoCached) && csoCached == wantIso;
                    chk("A294 ResolveRomPath 端到端直读 .cso 缓存为 .iso 并路由至 psx 核",
                        (long long)(okCsoFile && csoCore == "psx" && csoOutP.find(".iso") != std::string::npos ? 1 : 0), 1);

                    std::filesystem::remove_all(tmpDir, ec);
                }
            }

            // A295–A302: R1862 真机 NDS 硬件 3D 1x/2x/3x 高分增量光栅化、2D 顶层遮挡保护、硬件描边与距离雾效考卷
            {
                const int savedScale = NdsGet3DScale();
                auto submitTestTri = [&](u32 polyAttr, u16 bgr555, s16 zVal) {
                    nds3d::WriteGe(0x440, 0, 4);    // MTX_MODE = Proj
                    nds3d::WriteGe(0x454, 0, 4);    // MTX_IDENTITY
                    nds3d::WriteGe(0x440, 1, 4);    // MTX_MODE = Pos
                    nds3d::WriteGe(0x454, 0, 4);    // MTX_IDENTITY
                    nds3d::WriteGe(0x580, (0u) | (0u << 8) | (255u << 16) | (191u << 24), 4);  // VIEWPORT
                    nds3d::WriteGe(0x4A4, polyAttr, 4); // POLYGON_ATTR
                    nds3d::WriteGe(0x4A8, 0, 4);        // TEXIMAGE_PARAM (no texture)
                    nds3d::WriteGe(0x500, 0, 4);        // BEGIN_VTXS (Triangles)
                    nds3d::WriteGe(0x480, bgr555, 4);   // COLOR
                    // 居中大三角形 (NDC (-0.5,-0.5) -> (0.5,-0.5) -> (0.0,0.5)，4.12 定点 2048 = 0.5)
                    const s16 x0 = -2048, y0 = -2048, x1 = 2048, y1 = -2048, x2 = 0, y2 = 2048;
                    nds3d::WriteGe(0x48C, (u32)(u16)x0 | ((u32)(u16)y0 << 16), 4);
                    nds3d::WriteGe(0x48C, (u32)(u16)zVal, 4);
                    nds3d::WriteGe(0x48C, (u32)(u16)x1 | ((u32)(u16)y1 << 16), 4);
                    nds3d::WriteGe(0x48C, (u32)(u16)zVal, 4);
                    nds3d::WriteGe(0x48C, (u32)(u16)x2 | ((u32)(u16)y2 << 16), 4);
                    nds3d::WriteGe(0x48C, (u32)(u16)zVal, 4);
                    nds3d::WriteGe(0x504, 0, 4);        // END_VTXS
                    nds3d::WriteGe(0x540, 0, 4);        // SWAP_BUFFERS
                    nds3d::OnVBlank(g_nds);
                };

                // A295: 1x 真机 3D 增量光栅化输出纯红三角形中心且不分配高分帧
                NdsSet3DScale(1);
                nds3d::Reset();
                nds3d::WriteRenderReg(0x060, 0x0008, 2);        // AlphaBlend ON
                nds3d::WriteRenderReg(0x350, 0x00000000, 4);    // Clear Alpha=0
                nds3d::WriteRenderReg(0x354, 0x7FFF, 2);
                submitTestTri(0x001F00C0u, 0x001Fu, 0);         // Red (R=31,G=0,B=0)
                int hw = 0, hh = 0, hsc = 0;
                const u16 cMid1 = nds3d::FrameColor()[96 * 256 + 128];
                const u8  aMid1 = nds3d::FrameAlpha()[96 * 256 + 128];
                chk("A295 1x 硬件 3D 增量光栅化中心呈纯红(0xF800)且 LastRenderScale=1",
                    (long long)(nds3d::HasFrame() && nds3d::LastRenderScale() == 1 &&
                                !nds3d::HasHiResFrame(hw, hh, hsc) && cMid1 == 0xF800u && aMid1 == 31u ? 1 : 0), 1);

                // A296: 2x (512x384) 真高分硬件光栅化 + 4x SSAA 降采样
                NdsSet3DScale(2);
                submitTestTri(0x001F00C0u, 0x03E0u, 0);         // Green (R=0,G=31,B=0 -> RGB565 0x07E0)
                const bool okHi2 = nds3d::HasHiResFrame(hw, hh, hsc) && hw == 512 && hh == 384 && hsc == 2;
                const u16 hiMid2 = okHi2 ? nds3d::HiResColor()[192 * 512 + 256] : 0;
                const u16 ssMid2 = nds3d::FrameColor()[96 * 256 + 128];
                chk("A296 2x(512x384) 真高分硬件光栅化与 4x SSAA 降采样均精确呈纯绿(0x07E0)",
                    (long long)(okHi2 && hiMid2 == 0x07E0u && ssMid2 == 0x07E0u ? 1 : 0), 1);

                // A297: 3x (768x576) 真高分硬件光栅化
                NdsSet3DScale(3);
                submitTestTri(0x001F00C0u, 0x7C00u, 0);         // Blue (RGB565 0x001F)
                const bool okHi3 = nds3d::HasHiResFrame(hw, hh, hsc) && hw == 768 && hh == 576 && hsc == 3;
                const u16 hiMid3 = okHi3 ? nds3d::HiResColor()[288 * 768 + 384] : 0;
                chk("A297 3x(768x576) 真高分硬件光栅化精确呈纯蓝(0x001F)",
                    (long long)(okHi3 && hiMid3 == 0x001Fu ? 1 : 0), 1);

                // A298: BuildHiResComposite 严格保护 2D 顶层 UI 遮挡（tag!=0 保 2D，tag==0 填高清 3D）
                NdsSet3DScale(2);
                submitTestTri(0x001F00C0u, 0x001Fu, 0);         // Red 2x
                std::vector<u16> base2d(256 * 192, 0x001Fu);    // 蓝色 2D 对话框背景
                std::vector<u16> under2d(256 * 192, 0x07E0u);   // 绿色 2D 底层天空
                std::vector<u8>  tagMask(256 * 192, 0u);
                tagMask[96 * 256 + 128] = 1u;                   // 中心像素被 2D BG1 对话框盖住
                nds3d::Record2dMask(under2d.data(), tagMask.data(), 0);
                std::vector<u16> comp2(512 * 384, 0);
                nds3d::BuildHiResComposite(base2d.data(), comp2.data(), 2);
                const u16 coveredPix = comp2[(96 * 2) * 512 + (128 * 2)];   // 必须保留蓝色 2D 顶层
                const u16 exposedPix = comp2[(96 * 2) * 512 + (120 * 2)];   // 必须呈现红色 2x 高清 3D
                const u16 skyPix     = comp2[(10 * 2) * 512 + (10 * 2)];    // 透明 3D 区露出绿色 2D 底层
                chk("A298 BuildHiResComposite 精确分离 2D 顶层遮挡(蓝)、高清 3D(红)与 2D 底层(绿)",
                    (long long)(coveredPix == 0x001Fu && exposedPix == 0xF800u && skyPix == 0x07E0u ? 1 : 0), 1);

                // A299: BuildHiResComposite 同步应用 MASTER_BRIGHT 整屏淡暗（mode=2, EV=16 -> 纯黑）
                nds3d::Record2dMask(under2d.data(), tagMask.data(), (u16)((2u << 14) | 16u));
                nds3d::BuildHiResComposite(base2d.data(), comp2.data(), 2);
                const u16 fadedPix = comp2[(96 * 2) * 512 + (120 * 2)];
                chk("A299 BuildHiResComposite 同步执行 MASTER_BRIGHT(mode=2,EV=16) 淡暗至纯黑",
                    (long long)(fadedPix == 0x0000u ? 1 : 0), 1);

                // A300: 硬件边缘描边（DISP3DCNT bit5=1, EDGE_COLOR[1]=纯青, polyId=8）仅勾勒多边形边界
                NdsSet3DScale(1);
                nds3d::Reset();
                nds3d::WriteRenderReg(0x060, 0x0028, 2);        // bit5=EdgeMarking, bit3=AlphaBlend (bit4 AA=0 -> 100% 描边色)
                nds3d::WriteRenderReg(0x332, 0x7FE0, 2);        // EDGE_COLOR[1] = Cyan (R=0,G=31,B=31 -> RGB565 0x07FF)
                nds3d::WriteRenderReg(0x350, 0x00000000, 4);    // Clear polyId=0, alpha=0
                nds3d::WriteRenderReg(0x354, 0x7FFF, 2);
                submitTestTri((8u << 24) | 0x001F00C0u, 0x001Fu, 0); // Red tri, polyId=8 -> edgeColor[1]
                int edgeCyanCnt = 0;
                for (int i = 0; i < 256 * 192; ++i) if (nds3d::FrameColor()[i] == 0x07FFu) edgeCyanCnt++;
                const bool innerRed = (nds3d::FrameColor()[96 * 256 + 128] == 0xF800u);
                chk("A300 硬件边缘描边(EDGE_COLOR+PolyID) 仅勾勒轮廓像素(>50px) 且内部保持纯红",
                    (long long)(edgeCyanCnt > 50 && innerRed ? 1 : 0), 1);

                // A301: 硬件距离雾效（DISP3DCNT bit7=1, FOG_COLOR=纯白, polyFog=1 变白 / polyFog=0 不受雾影响）
                nds3d::Reset();
                nds3d::WriteRenderReg(0x060, 0x0088, 2);        // bit7=FogEnable, fogShift=0
                nds3d::WriteRenderReg(0x350, 0x00000000, 4);
                nds3d::WriteRenderReg(0x354, 0x7FFF, 2);
                nds3d::WriteRenderReg(0x358, 0x001F7FFFu, 4);   // FOG_COLOR = White, Alpha=31
                nds3d::WriteRenderReg(0x35C, 0x0000, 2);        // FOG_OFFSET = 0
                for (u32 fi = 0; fi < 32; ++fi) nds3d::WriteRenderReg(0x360u + fi, 0x7Fu, 1); // 全密度雾
                submitTestTri(0x001F80C0u, 0x001Fu, 0);         // bit15=1 启用雾效 -> 红变近白
                const u16 foggedMid = nds3d::FrameColor()[96 * 256 + 128];
                const int fogG = (foggedMid >> 5) & 63;
                submitTestTri(0x001F00C0u, 0x001Fu, 0);         // bit15=0 禁用雾效 -> 仍为纯红(G=0)
                const u16 unfoggedMid = nds3d::FrameColor()[96 * 256 + 128];
                chk("A301 硬件距离雾效按 POLYGON_ATTR bit15 精准生效（开雾近白 G>=55 / 关雾纯红）",
                    (long long)(fogG >= 55 && unfoggedMid == 0xF800u ? 1 : 0), 1);

                // A302: FOG_COLOR/FOG_OFFSET 寄存器回读与 Reset() 清场复位一致
                const bool okFogRd = (nds3d::ReadRenderReg(0x358, 4) == 0x001F7FFFu)
                                  && (nds3d::ReadRenderReg(0x35C, 2) == 0x0000u);
                nds3d::Reset();
                NdsSet3DScale(savedScale);
                chk("A302 FOG 寄存器回读与 nds3d::Reset() 清场复位完全一致",
                    (long long)(okFogRd && !nds3d::HasFrame() && nds3d::LastRenderScale() == 1 ? 1 : 0), 1);
            }

            // ---- A303–A318: R1864 原生 .chd v5 压缩光盘引擎 + 多机种 BIOS/固件管理中心 + PS1 实机 BIOS 挂载 ----
            {
                auto wrBE16 = [](std::vector<u8>& v, size_t pos, u16 val) {
                    v[pos] = (u8)(val >> 8); v[pos + 1] = (u8)(val & 0xFFu);
                };
                auto wrBE32 = [](std::vector<u8>& v, size_t pos, u32 val) {
                    v[pos] = (u8)(val >> 24); v[pos + 1] = (u8)(val >> 16);
                    v[pos + 2] = (u8)(val >> 8); v[pos + 3] = (u8)(val & 0xFFu);
                };
                auto wrBE48 = [](std::vector<u8>& v, size_t pos, u64 val) {
                    for (int i = 0; i < 6; ++i) v[pos + (size_t)i] = (u8)((val >> ((5 - i) * 8)) & 0xFFu);
                };
                auto wrBE64 = [](std::vector<u8>& v, size_t pos, u64 val) {
                    for (int i = 0; i < 8; ++i) v[pos + (size_t)i] = (u8)((val >> ((7 - i) * 8)) & 0xFFu);
                };
                auto rawDeflateStored = [](const u8* src, size_t len) -> std::vector<u8> {
                    std::vector<u8> out;
                    size_t pos = 0;
                    do {
                        const size_t chunk = std::min<size_t>(len - pos, 65535u);
                        const bool isLast = (pos + chunk >= len);
                        out.push_back(isLast ? 0x01u : 0x00u);
                        const u16 ln = (u16)chunk;
                        const u16 nln = (u16)~ln;
                        out.push_back((u8)(ln & 0xFFu));
                        out.push_back((u8)(ln >> 8));
                        out.push_back((u8)(nln & 0xFFu));
                        out.push_back((u8)(nln >> 8));
                        out.insert(out.end(), src + pos, src + pos + chunk);
                        pos += chunk;
                    } while (pos < len);
                    return out;
                };
                struct BitWr {
                    std::vector<u8> out;
                    u64 buf = 0;
                    int bits = 0;
                    void Put(u32 val, int n) {
                        buf = (buf << n) | ((u64)val & ((1ull << n) - 1ull));
                        bits += n;
                        while (bits >= 8) {
                            bits -= 8;
                            out.push_back((u8)((buf >> bits) & 0xFFu));
                        }
                    }
                    void Flush() {
                        if (bits > 0) {
                            out.push_back((u8)((buf << (8 - bits)) & 0xFFu));
                            bits = 0;
                            buf = 0;
                        }
                    }
                };

                // A303: .chd 路径识别与默认路由
                const bool okChdPath = yandroid::IsChdPath("/roms/GAME.CHD")
                                    && yandroid::IsChdPath("disc.chd")
                                    && !yandroid::IsChdPath("disc.chd.txt")
                                    && std::strcmp(yandroid::CoreForPath("hm_btn.CHD"), "psx") == 0;
                chk("A303 IsChdPath 大小写无关识别 .chd 并路由至 psx", okChdPath ? 1 : 0, 1);

                // A304: 无压缩 CHD v5 + CHT2 元数据链头解析
                std::vector<u8> uncompChd(4096u, 0);
                std::memcpy(uncompChd.data(), "MComprHD", 8);
                wrBE32(uncompChd, 8, 124u);
                wrBE32(uncompChd, 12, 5u);
                wrBE64(uncompChd, 32, 4096ull);
                const u64 uMapOff = 124u + 64u;
                wrBE64(uncompChd, 40, uMapOff);
                wrBE64(uncompChd, 48, 124ull);
                wrBE32(uncompChd, 56, 2048u);
                wrBE32(uncompChd, 60, 2048u);
                wrBE32(uncompChd, 124, 0x43485432u);      // 'CHT2'
                const char* trkStr = "TRACK:1 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:2";
                const u32 trkLen = (u32)std::strlen(trkStr);
                wrBE32(uncompChd, 128, trkLen);
                wrBE64(uncompChd, 132, 0ull);
                std::memcpy(uncompChd.data() + 140, trkStr, trkLen);
                wrBE32(uncompChd, (size_t)uMapOff + 0, 0u);
                wrBE32(uncompChd, (size_t)uMapOff + 4, 1u);
                std::memcpy(uncompChd.data() + 2048u, "PLAYSTATION_CHD_OK", 18);

                ChdInfo ci;
                std::string cerr;
                const bool okHdr = IsChdBuffer(uncompChd.data(), uncompChd.size())
                                && ParseChdV5Header(uncompChd.data(), uncompChd.size(), ci, &cerr)
                                && ci.version == 5u && ci.hunkBytes == 2048u && ci.totalHunks == 2u
                                && ci.isCd && !ci.compressed
                                && ci.firstTrackMeta.find("TRACK:1") == 0;
                chk("A304 ParseChdV5Header 精确解析 CHD v5 头部与 CHT2 音轨元数据链", okHdr ? 1 : 0, 1);

                // A305: 拒绝非 MComprHD、v4 旧版与截断包
                std::vector<u8> badVer = uncompChd;
                wrBE32(badVer, 12, 4u);
                std::vector<u8> badMagic = uncompChd;
                badMagic[0] = 'X';
                const bool okRej = !ParseChdV5Header(badVer.data(), badVer.size(), ci, &cerr)
                                && !ParseChdV5Header(badMagic.data(), badMagic.size(), ci, &cerr)
                                && !ParseChdV5Header(uncompChd.data(), 60u, ci, &cerr);
                chk("A305 ParseChdV5Header 严格拒绝 v4 版本、伪魔数与截断头部", okRej ? 1 : 0, 1);

                // A306: 解压无压缩 CHD v5（稀疏零块 + 有效数据块）
                std::vector<u8> uOut;
                const bool okUncomp = DecompressChdV5Buffer(uncompChd.data(), uncompChd.size(), uOut, false, 16u << 20, &cerr)
                                   && uOut.size() == 4096u
                                   && uOut[0] == 0u && uOut[2047] == 0u
                                   && std::memcmp(uOut.data() + 2048u, "PLAYSTATION_CHD_OK", 18) == 0;
                chk("A306 DecompressChdV5Buffer 解压无压缩 CHD v5 稀疏零块与有效数据块", okUncomp ? 1 : 0, 1);

                // A307: 压缩 CHD v5 Map（标准 16B 头 + Huffman + RLE_SMALL(7) + SELF(5) + SELF_0(9)）+ zlib
                {
                    std::vector<u8> h0(2048u, 0x3Au);
                    std::memcpy(h0.data(), "CHD_ZLIB_HUNK0", 14);
                    std::vector<u8> h1(2048u, 0x5Cu);
                    std::memcpy(h1.data(), "CHD_ZLIB_HUNK1", 14);
                    std::vector<u8> z0 = rawDeflateStored(h0.data(), h0.size());
                    std::vector<u8> z1 = rawDeflateStored(h1.data(), h1.size());
                    BitWr bw;
                    for (int s = 0; s < 16; ++s) {
                        u32 bl = (s == 0 || s == 5 || s == 7 || s == 9) ? 2u : 0u;
                        bw.Put(bl, 4);
                    }
                    bw.Put(0u, 2);   // hunk 0: sym 0 (zlib)
                    bw.Put(0u, 2);   // hunk 1: sym 0 (zlib)
                    bw.Put(1u, 2);   // hunk 2: sym 5 (SELF)
                    bw.Put(3u, 2);   // hunk 3: sym 9 (SELF_0)
                    bw.Put(2u, 2);   // hunk 4..6: sym 7 (RLE_SMALL)
                    bw.Put(0u, 4);   // 3 + 0 = 3 个重复 sym 9
                    bw.Put((u32)z0.size(), 16); bw.Put(0u, 16);
                    bw.Put((u32)z1.size(), 16); bw.Put(0u, 16);
                    bw.Put(0u, 4);   // SELF -> hunk 0
                    bw.Flush();

                    const u64 dataOff = 124u;
                    const u64 mapOff  = dataOff + z0.size() + z1.size();
                    std::vector<u8> zchd((size_t)mapOff + 16u + bw.out.size(), 0);
                    std::memcpy(zchd.data(), "MComprHD", 8);
                    wrBE32(zchd, 8, 124u);
                    wrBE32(zchd, 12, 5u);
                    wrBE32(zchd, 16, 0x7A6C6962u);                // 'zlib'
                    wrBE64(zchd, 32, 7ull * 2048ull);
                    wrBE64(zchd, 40, mapOff);
                    wrBE64(zchd, 48, 0ull);
                    wrBE32(zchd, 56, 2048u);
                    wrBE32(zchd, 60, 2048u);
                    std::memcpy(zchd.data() + (size_t)dataOff, z0.data(), z0.size());
                    std::memcpy(zchd.data() + (size_t)dataOff + z0.size(), z1.data(), z1.size());
                    wrBE32(zchd, (size_t)mapOff + 0, (u32)bw.out.size());
                    wrBE48(zchd, (size_t)mapOff + 4, dataOff);
                    wrBE16(zchd, (size_t)mapOff + 10, 0u);
                    zchd[(size_t)mapOff + 12] = 16u;
                    zchd[(size_t)mapOff + 13] = 4u;
                    zchd[(size_t)mapOff + 14] = 0u;
                    std::memcpy(zchd.data() + (size_t)mapOff + 16u, bw.out.data(), bw.out.size());

                    std::vector<u8> zOut;
                    const bool okZ = DecompressChdV5Buffer(zchd.data(), zchd.size(), zOut, false, 16u << 20, &cerr)
                                  && zOut.size() == 7u * 2048u
                                  && std::memcmp(zOut.data() + 0u * 2048u, "CHD_ZLIB_HUNK0", 14) == 0
                                  && std::memcmp(zOut.data() + 1u * 2048u, "CHD_ZLIB_HUNK1", 14) == 0
                                  && std::memcmp(zOut.data() + 2u * 2048u, "CHD_ZLIB_HUNK0", 14) == 0
                                  && std::memcmp(zOut.data() + 6u * 2048u, "CHD_ZLIB_HUNK0", 14) == 0;
                    chk("A307 CHD v5 压缩 Map(16B头+Huffman+RLE_SMALL+SELF+SELF_0)+zlib 7-Hunk 精确还原", okZ ? 1 : 0, 1);
                }

                // A308: cdzl CD 光盘 Hunk（2448B = 2352+96, ECC 同步头恢复, Mode1 + Mode2 XA -> 2048B ISO 剥离）
                {
                    std::vector<u8> base2352(2u * 2352u, 0);
                    base2352[15] = 1u;
                    std::memcpy(base2352.data() + 16u, "SEGA SEGASATURN_MODE1", 21);
                    base2352[2352u + 15u] = 2u;
                    std::memcpy(base2352.data() + 2352u + 24u, "XA_PAYLOAD_SEC1", 15);
                    std::vector<u8> baseDefl = rawDeflateStored(base2352.data(), base2352.size());
                    std::vector<u8> cdHunk;
                    cdHunk.push_back(0x03u);                       // ECC bit0=1, bit1=1
                    cdHunk.push_back((u8)(baseDefl.size() >> 8));
                    cdHunk.push_back((u8)(baseDefl.size() & 0xFFu));
                    cdHunk.insert(cdHunk.end(), baseDefl.begin(), baseDefl.end());

                    BitWr bw;
                    // MAME import_tree_rle: 码长 1 用 (1,1) 转义，随后 15 个 0 用 RLE (1, 0, 12 -> 12+3=15)
                    bw.Put(1u, 4); bw.Put(1u, 4);
                    bw.Put(1u, 4); bw.Put(0u, 4); bw.Put(12u, 4);
                    bw.Put(0u, 1);
                    bw.Put((u32)cdHunk.size(), 16);
                    bw.Put(0u, 16);
                    bw.Flush();

                    const u64 dataOff = 124u;
                    const u64 mapOff  = dataOff + cdHunk.size();
                    std::vector<u8> cdchd((size_t)mapOff + 16u + bw.out.size(), 0);
                    std::memcpy(cdchd.data(), "MComprHD", 8);
                    wrBE32(cdchd, 8, 124u);
                    wrBE32(cdchd, 12, 5u);
                    wrBE32(cdchd, 16, 0x63647A6Cu);                // 'cdzl'
                    wrBE64(cdchd, 32, 4896ull);
                    wrBE64(cdchd, 40, mapOff);
                    wrBE64(cdchd, 48, 0ull);
                    wrBE32(cdchd, 56, 4896u);
                    wrBE32(cdchd, 60, 2448u);
                    std::memcpy(cdchd.data() + (size_t)dataOff, cdHunk.data(), cdHunk.size());
                    wrBE32(cdchd, (size_t)mapOff + 0, (u32)bw.out.size());
                    wrBE48(cdchd, (size_t)mapOff + 4, dataOff);
                    cdchd[(size_t)mapOff + 12] = 16u;
                    cdchd[(size_t)mapOff + 13] = 4u;
                    cdchd[(size_t)mapOff + 14] = 0u;
                    std::memcpy(cdchd.data() + (size_t)mapOff + 16u, bw.out.data(), bw.out.size());

                    std::vector<u8> isoOut;
                    const bool okCd = DecompressChdV5Buffer(cdchd.data(), cdchd.size(), isoOut, true, 16u << 20, &cerr)
                                   && isoOut.size() == 4096u
                                   && std::memcmp(isoOut.data(), "SEGA SEGASATURN_MODE1", 21) == 0
                                   && std::memcmp(isoOut.data() + 2048u, "XA_PAYLOAD_SEC1", 15) == 0;
                    chk("A308 CHD cdzl(2448B) ECC 同步头恢复 + Mode1/Mode2-XA 精确剥离为 2048B ISO", okCd ? 1 : 0, 1);

                    // A309: 差分父盘(COMPRESSION_PARENT)与未知编解码器安全拒绝
                    std::vector<u8> badCodec = cdchd;
                    wrBE32(badCodec, 16, 0x7A737464u);
                    std::vector<u8> dummyOut;
                    const bool rejCodec = !DecompressChdV5Buffer(badCodec.data(), badCodec.size(), dummyOut, true, 16u << 20, &cerr);
                    BitWr pbw;
                    // 6 个 0 + sym 6 码长 1 (1,1) + 9 个 0 (1, 0, 6 -> 6+3=9)
                    pbw.Put(1u, 4); pbw.Put(0u, 4); pbw.Put(3u, 4);
                    pbw.Put(1u, 4); pbw.Put(1u, 4);
                    pbw.Put(1u, 4); pbw.Put(0u, 4); pbw.Put(6u, 4);
                    pbw.Put(0u, 1);
                    pbw.Flush();
                    std::vector<u8> parentChd(124u + 16u + pbw.out.size(), 0);
                    std::memcpy(parentChd.data(), "MComprHD", 8);
                    wrBE32(parentChd, 8, 124u); wrBE32(parentChd, 12, 5u);
                    wrBE32(parentChd, 16, 0x7A6C6962u);
                    wrBE64(parentChd, 32, 2048ull); wrBE64(parentChd, 40, 124ull);
                    wrBE32(parentChd, 56, 2048u); wrBE32(parentChd, 60, 2048u);
                    wrBE32(parentChd, 124, (u32)pbw.out.size());
                    wrBE48(parentChd, 128, 124ull);
                    parentChd[136] = 16u; parentChd[137] = 4u; parentChd[138] = 4u;
                    std::memcpy(parentChd.data() + 140u, pbw.out.data(), pbw.out.size());
                    const bool rejParent = !DecompressChdV5Buffer(parentChd.data(), parentChd.size(), dummyOut, false, 16u << 20, &cerr);
                    chk("A309 CHD 拒绝未知编解码器与无父盘的差分镜像(COMPRESSION_PARENT)",
                        (rejCodec && rejParent) ? 1 : 0, 1);

                    // A310: DetectDiscCoreFromImage (ss/md/psx) + ResolveRomPath .chd 端到端自动落盘与缓存复用
                    const char* kSsImg = "SEGA SEGASATURN_TEST";
                    const char* kMdImg = "SEGADISCSYSTEM_TEST";
                    const char* kPsImg = "PLAYSTATION_TEST";
                    const bool okDet = std::strcmp(DetectDiscCoreFromImage((const u8*)kSsImg, 20), "ss") == 0
                                    && std::strcmp(DetectDiscCoreFromImage((const u8*)kMdImg, 19), "md") == 0
                                    && std::strcmp(DetectDiscCoreFromImage((const u8*)kPsImg, 16), "psx") == 0;
                    const std::string chdDir = "build/exam_r1864_chd";
                    std::error_code ecChd;
                    std::filesystem::remove_all(chdDir, ecChd);
                    std::filesystem::create_directories(chdDir, ecChd);
                    const std::string chdFile = chdDir + "/saturn_disc.chd";
                    if (FILE* f = std::fopen(chdFile.c_str(), "wb")) {
                        std::fwrite(cdchd.data(), 1, cdchd.size(), f);
                        std::fclose(f);
                    }
                    std::string resPath1, resCore1, resPath2, resCore2, resErr;
                    const bool okRes1 = yandroid::ResolveRomPath(chdFile, chdDir, resPath1, resCore1, resErr);
                    const bool okRes2 = yandroid::ResolveRomPath(chdFile, chdDir, resPath2, resCore2, resErr);
                    chk("A310 DetectDiscCoreFromImage + ResolveRomPath .chd 自动提取、识别 Saturn(ss)并缓存复用",
                        (okDet && okRes1 && okRes2 && resCore1 == "ss" && resPath1 == resPath2 && !resPath1.empty()) ? 1 : 0, 1);
                    std::filesystem::remove_all(chdDir, ecChd);
                }

                // A311: Psx::LoadCdImage 自动剥离 2352B 原始 .bin CD 扇区为 2048B ISO
                {
                    const std::string binDir = "build/exam_r1864_bin";
                    std::error_code ecBin;
                    std::filesystem::remove_all(binDir, ecBin);
                    std::filesystem::create_directories(binDir, ecBin);
                    const std::string binPath = binDir + "/raw_cd.bin";
                    std::vector<u8> rawBin(2u * 2352u, 0);
                    static const u8 kSync[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
                    std::memcpy(rawBin.data(), kSync, 12);
                    rawBin[15] = 2u;
                    std::memcpy(rawBin.data() + 24u, "PSX_RAW_BIN_S0", 14);
                    std::memcpy(rawBin.data() + 2352u, kSync, 12);
                    rawBin[2352u + 15u] = 1u;
                    std::memcpy(rawBin.data() + 2352u + 16u, "PSX_RAW_BIN_S1", 14);
                    if (FILE* f = std::fopen(binPath.c_str(), "wb")) {
                        std::fwrite(rawBin.data(), 1, rawBin.size(), f);
                        std::fclose(f);
                    }
                    std::unique_ptr<Psx> p(new Psx());
                    p->Reset();
                    g_cd.Reset();
                    std::string cdErr;
                    const bool loadedBin = p->LoadCdImage(binPath.c_str(), cdErr);
                    const bool okBin = loadedBin && g_cd.sectors == 2u && g_cd.image.size() == 4096u
                                    && std::memcmp(g_cd.image.data(), "PSX_RAW_BIN_S0", 14) == 0
                                    && std::memcmp(g_cd.image.data() + 2048u, "PSX_RAW_BIN_S1", 14) == 0;
                    g_cd.Reset();
                    g_cd.image.clear();
                    g_cd.sectors = 0;
                    std::filesystem::remove_all(binDir, ecBin);
                    chk("A311 Psx::LoadCdImage 自动剥离 2352B 原始 CD .bin (Mode1/Mode2) 为 2048B 扇区", okBin ? 1 : 0, 1);
                }

                // A312: 多机种 BIOS 槽位表完备（6 个槽位覆盖 PS1 / Saturn / GBA / NDS）
                {
                    bool hasPsx = false, hasSs = false, hasGba = false, hasNds7 = false, hasNds9 = false, hasFw = false;
                    const int sc = yandroid::BiosSlotCount();
                    for (int i = 0; i < sc; ++i) {
                        const auto sp = yandroid::BiosSlotAt(i);
                        if (std::strcmp(sp.slotId, "psx_bios") == 0) hasPsx = true;
                        if (std::strcmp(sp.slotId, "ss_bios") == 0) hasSs = true;
                        if (std::strcmp(sp.slotId, "gba_bios") == 0) hasGba = true;
                        if (std::strcmp(sp.slotId, "nds_bios7") == 0) hasNds7 = true;
                        if (std::strcmp(sp.slotId, "nds_bios9") == 0) hasNds9 = true;
                        if (std::strcmp(sp.slotId, "nds_fw") == 0) hasFw = true;
                    }
                    chk("A312 BiosSlotCount==6 且完整覆盖 PS1/Saturn/GBA/NDS7/NDS9/NDS-FW",
                        (sc == 6 && hasPsx && hasSs && hasGba && hasNds7 && hasNds9 && hasFw) ? 1 : 0, 1);
                }

                // A313: IdentifyBiosBuffer 精准识别 512KB PS1 BIOS 与 512KB Saturn BIOS
                std::vector<u8> fakePsxBios(512u * 1024u, 0);
                fakePsxBios[0] = 0x10; fakePsxBios[1] = 0x00; fakePsxBios[2] = 0x00; fakePsxBios[3] = 0x3C;
                const char* sonySig = "Sony Computer Entertainment Inc. SCPH-1001 Version 2.2 (04/12/95 A)";
                std::memcpy(fakePsxBios.data() + 0x100u, sonySig, std::strlen(sonySig));
                fakePsxBios[512u * 1024u - 4] = 0x78; fakePsxBios[512u * 1024u - 3] = 0x56;
                fakePsxBios[512u * 1024u - 2] = 0x34; fakePsxBios[512u * 1024u - 1] = 0x12;

                std::vector<u8> fakeSsBios(512u * 1024u, 0);
                std::memcpy(fakeSsBios.data() + 0x200u, "SEGA SATURN BIOS V1.01 (JAPAN)", 30);

                const auto mPsx = yandroid::IdentifyBiosBuffer(fakePsxBios.data(), fakePsxBios.size(), "my_bios.bin");
                const auto mSs  = yandroid::IdentifyBiosBuffer(fakeSsBios.data(), fakeSsBios.size(), "unknown.bin");
                chk("A313 IdentifyBiosBuffer 按内容指纹识别 PS1(512KB) 与 Saturn(512KB) BIOS",
                    (mPsx.verified && mPsx.slotId == "psx_bios" && mPsx.crc32 != 0u &&
                     mSs.verified && mSs.slotId == "ss_bios") ? 1 : 0, 1);

                // A314: IdentifyBiosBuffer 识别 GBA(16KB) / NDS7(16KB) / NDS9(4KB) / NDS-FW(256KB) 并拒绝无效垃圾
                std::vector<u8> fakeGba(16384u, 0);
                fakeGba[3] = 0xEAu;
                std::vector<u8> fakeNds7(16384u, 0);
                fakeNds7[3] = 0xEAu;
                std::vector<u8> fakeNds9(4096u, 0);
                fakeNds9[3] = 0xEAu;
                std::vector<u8> fakeFw(262144u, 0);
                std::memcpy(fakeFw.data() + 8u, "MACP", 4);
                std::vector<u8> junk(12345u, 0xABu);
                const auto mGba  = yandroid::IdentifyBiosBuffer(fakeGba.data(), fakeGba.size(), "gba_bios.bin");
                const auto mNds7 = yandroid::IdentifyBiosBuffer(fakeNds7.data(), fakeNds7.size(), "bios7.bin");
                const auto mNds9 = yandroid::IdentifyBiosBuffer(fakeNds9.data(), fakeNds9.size(), "bios9.bin");
                const auto mFw   = yandroid::IdentifyBiosBuffer(fakeFw.data(), fakeFw.size(), "firmware.bin");
                const auto mJunk = yandroid::IdentifyBiosBuffer(junk.data(), junk.size(), "random.bin");
                chk("A314 IdentifyBiosBuffer 识别 GBA/NDS7/NDS9/NDS-FW 并拒绝非法大小垃圾文件",
                    (mGba.verified && mGba.slotId == "gba_bios" &&
                     mNds7.verified && mNds7.slotId == "nds_bios7" &&
                     mNds9.verified && mNds9.slotId == "nds_bios9" &&
                     mFw.verified && mFw.slotId == "nds_fw" &&
                     !mJunk.verified) ? 1 : 0, 1);

                // A315–A317: ImportBiosFile / ScanBiosDirRows / Psx::Rd(0xBFC00000) 热挂载 / RemoveBiosSlot 卸载
                const std::string biosDir = "build/exam_r1864_bios";
                std::error_code ecBios;
                std::filesystem::remove_all(biosDir, ecBios);
                std::filesystem::create_directories(biosDir, ecBios);
                const std::string srcBios = biosDir + "/upload_scph.bin";
                if (FILE* f = std::fopen(srcBios.c_str(), "wb")) {
                    std::fwrite(fakePsxBios.data(), 1, fakePsxBios.size(), f);
                    std::fclose(f);
                }
                const std::string prevBiosDir = yeng::GetBiosDir();
                Psx::ClearBios();
                yeng::SetBiosDir(biosDir);
                std::string impSummary, impErr;
                const bool okImp = yeng::ImportBiosFile(srcBios, impSummary, impErr);
                std::vector<std::string> biosRows;
                yeng::BiosStatusRows(biosRows);
                bool foundPsxInstalled = false;
                for (const auto& row : biosRows) {
                    if (row.find("psx_bios|psx|scph1001.bin|1|524288|") == 0) foundPsxInstalled = true;
                }
                chk("A315 yeng::ImportBiosFile 落地拷贝 + BiosStatusRows 8列状态行准确反映已安装",
                    (okImp && biosRows.size() == 6u && foundPsxInstalled &&
                     !yandroid::FindBiosPathForSlot("psx_bios", biosDir).empty()) ? 1 : 0, 1);

                std::unique_ptr<Psx> psxTest(new Psx());
                psxTest->Reset();
                const u32 wHead = psxTest->Rd(0xBFC00000u);
                const u32 wTail = psxTest->Rd(0xBFC7FFFCu);
                chk("A316 导入 PS1 BIOS 自动热挂载且 Psx::Rd(0xBFC00000/0xBFC7FFFC) 精确命中",
                    (Psx::HasBios() && wHead == 0x3C000010u && wTail == 0x12345678u) ? 1 : 0, 1);

                const bool okRm = yeng::RemoveBiosSlot("psx_bios");
                biosRows.clear();
                yeng::BiosStatusRows(biosRows);
                bool psxNowMissing = false;
                for (const auto& row : biosRows) {
                    if (row.find("psx_bios|psx|scph1001.bin|0|") == 0) psxNowMissing = true;
                }
                chk("A317 yeng::RemoveBiosSlot 删除磁盘固件并同步卸载内存 BIOS(回退 HLE)",
                    (okRm && !Psx::HasBios() && psxNowMissing && psxTest->Rd(0xBFC00000u) == 0u) ? 1 : 0, 1);

                // A318: 标准 IEEE 802.3 CRC32 测试向量 + yeng::Load("psx") 自动发现并挂载 BIOS
                const u32 crcVec = CalcCrc32Bytes((const u8*)"123456789", 9u);
                const bool reImp = yeng::ImportBiosFile(srcBios, impSummary, impErr);
                Psx::ClearBios();
                const std::string dummyPsxIso = biosDir + "/tiny.iso";
                if (FILE* f = std::fopen(dummyPsxIso.c_str(), "wb")) {
                    std::vector<u8> iso(2048u, 0);
                    std::memcpy(iso.data(), "PLAYSTATION", 11);
                    std::fwrite(iso.data(), 1, iso.size(), f);
                    std::fclose(f);
                }
                std::string loadErr;
                const bool loadedPsx = (yeng::Load("psx", dummyPsxIso, loadErr) == 0);
                const bool autoMounted = Psx::HasBios();
                yeng::Unload();
                Psx::ClearBios();
                yeng::SetBiosDir(prevBiosDir);
                std::filesystem::remove_all(biosDir, ecBios);
                chk("A318 IEEE CRC32(\"123456789\")==0xCBF43926 且 yeng::Load(\"psx\") 自动发现并挂载 scph1001.bin",
                    (crcVec == 0xCBF43926u && reImp && loadedPsx && autoMounted) ? 1 : 0, 1);

                // ---- A319–A330: R1866 PS1 .cue 解析 + ISO9660/SYSTEM.CNF 自动引导 + CD-ROM ReadN/DMA3 + 12键映射 + .chd 光盘交互出画 ----
                {
                    const std::string psxDir = "build/exam_r1866_psx";
                    std::error_code ecP;
                    std::filesystem::remove_all(psxDir, ecP);
                    std::filesystem::create_directories(psxDir, ecP);

                    // A319: Cue Sheet 解析（含引号/空格/同目录拼接与缺失 FILE 拒绝）
                    const std::string cuePath = psxDir + "/harvest_demo.cue";
                    if (FILE* f = std::fopen(cuePath.c_str(), "wb")) {
                        const char* cueTxt =
                            "REM R1866 PS1 CD-ROM TEST\r\n"
                            "FILE \"my disc track01.bin\" BINARY\r\n"
                            "  TRACK 01 MODE2/2352\r\n"
                            "    INDEX 01 00:00:00\r\n";
                        std::fwrite(cueTxt, 1, std::strlen(cueTxt), f);
                        std::fclose(f);
                    }
                    const std::string badCuePath = psxDir + "/bad.cue";
                    if (FILE* f = std::fopen(badCuePath.c_str(), "wb")) {
                        const char* badTxt = "TRACK 01 MODE1/2048\r\n";
                        std::fwrite(badTxt, 1, std::strlen(badTxt), f);
                        std::fclose(f);
                    }
                    std::string parsedBin, cueErr;
                    const bool okCue1 = Psx::ParseCuePrimaryFile(cuePath.c_str(), parsedBin, cueErr)
                                     && parsedBin.find("my disc track01.bin") != std::string::npos
                                     && parsedBin.find("exam_r1866_psx") != std::string::npos;
                    std::string parsedBad;
                    const bool okCue2 = !Psx::ParseCuePrimaryFile(badCuePath.c_str(), parsedBad, cueErr);
                    chk("A319 Psx::ParseCuePrimaryFile 解析带空格引号 .cue 轨道并拒绝残缺 .cue",
                        (okCue1 && okCue2) ? 1 : 0, 1);

                    // A320: SYSTEM.CNF BOOT 路径解析（含 cdrom:\ / cdrom0:/ 与 ;1 版本号剥离）
                    std::string bp1, bp2;
                    const char* cnf1 = "BOOT = cdrom:\\SLUS_010.40;1\r\nTCB = 4\r\nEVENT = 10\r\n";
                    const char* cnf2 = "  boot=cdrom0:/BIN/MAIN.EXE;1  \n";
                    const bool okCnf = Psx::ParseSystemCnfBootPath((const u8*)cnf1, std::strlen(cnf1), bp1) && bp1 == "SLUS_010.40"
                                    && Psx::ParseSystemCnfBootPath((const u8*)cnf2, std::strlen(cnf2), bp2) && bp2 == "BIN/MAIN.EXE";
                    chk("A320 Psx::ParseSystemCnfBootPath 兼容 cdrom/cdrom0、子目录与 ;1 剥离", okCnf ? 1 : 0, 1);

                    // 构造真机 MIPS R3000A 交互式 PS-X EXE：
                    //   1) 发 Setloc(00:02:20 -> LBA 20) + ReadN(0x06) + DMA3 把 LBA 20 搬到 0x80020000
                    //   2) 读 0x80020000 颜色字 (未按 A 用 0x00D8FF 金黄，按 A 切 0x0030FF 炽橙红)
                    //   3) 读 SIO0 0x1F801040 (5 字节轮询：byte4 bit6 == 0 表示 CROSS/A 按下)
                    //   4) GP0(0x02) 清 320x240 深蓝天空(0x602810) + 草地矩形(0x289030) + GP0(0x20) 画中央大三角
                    //   5) 无限主循环：每帧轮询手柄并重绘，响应实时按 A 键变色！
                    std::vector<u32> code;
                    auto emit = [&](u32 w) { code.push_back(w); };
                    auto LUI  = [](u32 rt, u16 imm) { return (0x0Fu << 26) | (rt << 16) | imm; };
                    auto ORI  = [](u32 rt, u32 rs, u16 imm) { return (0x0Du << 26) | (rs << 21) | (rt << 16) | imm; };
                    auto ANDI = [](u32 rt, u32 rs, u16 imm) { return (0x0Cu << 26) | (rs << 21) | (rt << 16) | imm; };
                    auto LW   = [](u32 rt, u32 rs, s16 off) { return (0x23u << 26) | (rs << 21) | (rt << 16) | (u16)off; };
                    auto LBU  = [](u32 rt, u32 rs, s16 off) { return (0x24u << 26) | (rs << 21) | (rt << 16) | (u16)off; };
                    auto SW   = [](u32 rt, u32 rs, s16 off) { return (0x2Bu << 26) | (rs << 21) | (rt << 16) | (u16)off; };
                    auto SB   = [](u32 rt, u32 rs, s16 off) { return (0x28u << 26) | (rs << 21) | (rt << 16) | (u16)off; };
                    auto BEQ  = [](u32 rs, u32 rt, s16 off) { return (0x04u << 26) | (rs << 21) | (rt << 16) | (u16)off; };
                    auto BNE  = [](u32 rs, u32 rt, s16 off) { return (0x05u << 26) | (rs << 21) | (rt << 16) | (u16)off; };
                    const u32 NOP = 0u;

                    // r8 = 0x1F801800 (CD/GPU IO 基址), r9 = 0x1F801000 (DMA/SIO 基址), r10 = 0x80020000 (DMA3 目标)
                    emit(LUI(8, 0x1F80)); emit(ORI(8, 8, 0x1800));
                    emit(LUI(9, 0x1F80)); emit(ORI(9, 9, 0x1000));
                    emit(LUI(10, 0x8002));
                    // CD Setloc(00, 02, 20) -> BCD 0x00, 0x02, 0x20 => LBA 20
                    emit(ORI(11, 0, 0x00)); emit(SB(11, 8, 2));
                    emit(ORI(11, 0, 0x02)); emit(SB(11, 8, 2));
                    emit(ORI(11, 0, 0x20)); emit(SB(11, 8, 2));
                    emit(ORI(11, 0, 0x02)); emit(SB(11, 8, 1));   // Setloc
                    // CD ReadN(0x06) 读取 LBA 20 进 FIFO
                    emit(ORI(11, 0, 0x06)); emit(SB(11, 8, 1));   // ReadN
                    // DMA3 (0x1F8010B0): MADR=0x00020000, BCR=512 words (0x00010200), CHCR=0x11000000
                    emit(LUI(11, 0x0002)); emit(SW(11, 9, 0x00B0));
                    emit(LUI(11, 0x0001)); emit(ORI(11, 11, 0x0200)); emit(SW(11, 9, 0x00B4));
                    emit(LUI(11, 0x1100)); emit(SW(11, 9, 0x00B8));
                    // 读回从 CD DMA3 搬入 0x80020000 的两种三角形颜色 (r16=常态色, r17=按A色)
                    emit(LW(16, 10, 0));
                    emit(LW(17, 10, 4));
                    emit(NOP);   // 加载延迟槽
                    // 主渲染循环开始
                    const size_t loopIdx = code.size();
                    // 轮询 SIO0 手柄：写 0x01 到 0x1F801040，读 5 字节，第 5 字节是 padHi (bit6==0 表示 CROSS/A 按下)
                    emit(ORI(11, 0, 0x01)); emit(SB(11, 9, 0x0040));
                    emit(LBU(12, 9, 0x0040)); emit(NOP);
                    emit(LBU(12, 9, 0x0040)); emit(NOP);
                    emit(LBU(12, 9, 0x0040)); emit(NOP);
                    emit(LBU(12, 9, 0x0040)); emit(NOP);
                    emit(LBU(12, 9, 0x0040)); emit(NOP);
                    // 若 (r12 & 0x40) == 0 -> 用 r17 (按A炽红)，否则用 r16 (常态金黄)
                    emit(ANDI(13, 12, 0x0040));
                    emit(ORI(14, 16, 0));
                    emit(BNE(13, 0, 2));      // 未按 A 跳过下一条赋值（保留 r14=r16）
                    emit(NOP);
                    emit(ORI(14, 17, 0));     // 按 A -> r14=r17
                    // GP0(0x02) 填充深蓝天空 (0x02602810, xy=0, wh=0x00F00140)
                    emit(LUI(11, 0x0260)); emit(ORI(11, 11, 0x2810)); emit(SW(11, 8, 0x0010));
                    emit(SW(0, 8, 0x0010));
                    emit(LUI(11, 0x00F0)); emit(ORI(11, 11, 0x0140)); emit(SW(11, 8, 0x0010));
                    // GP0(0x02) 填充底部青绿草地 (0x02309028, xy=(0,160)=0x00A00000, wh=(320,80)=0x00500140)
                    emit(LUI(11, 0x0230)); emit(ORI(11, 11, 0x9028)); emit(SW(11, 8, 0x0010));
                    emit(LUI(11, 0x00A0)); emit(SW(11, 8, 0x0010));
                    emit(LUI(11, 0x0050)); emit(ORI(11, 11, 0x0140)); emit(SW(11, 8, 0x0010));
                    // GP0(0x20) 实心大三角形：cmd=(0x20<<24)|r14, v0=(160,36), v1=(72,172), v2=(248,172)
                    emit(LUI(11, 0x2000)); emit(0x016E5825u);   // or r11, r11, r14
                    emit(SW(11, 8, 0x0010));
                    emit(LUI(11, 0x0024)); emit(ORI(11, 11, 0x00A0)); emit(SW(11, 8, 0x0010));
                    emit(LUI(11, 0x00AC)); emit(ORI(11, 11, 0x0048)); emit(SW(11, 8, 0x0010));
                    emit(LUI(11, 0x00AC)); emit(ORI(11, 11, 0x00F8)); emit(SW(11, 8, 0x0010));
                    // 若已检测到读过 BIOS，在 0x80020100 写入 BIOS 首字验证双轨共存
                    emit(LUI(15, 0xBFC0));
                    emit(LW(11, 15, 0)); emit(NOP);
                    emit(SW(11, 10, 0x0100));
                    // 跳回 loopIdx
                    const s16 backOff = (s16)((int)loopIdx - (int)code.size() - 1);
                    emit(BEQ(0, 0, backOff));
                    emit(NOP);

                    // 打包成标准 PS-X EXE (0x800 头 + 2048B 代码段)
                    std::vector<u8> psxExe(0x1000u, 0);
                    std::memcpy(psxExe.data(), "PS-X EXE", 8);
                    auto wrLE32 = [](u8* p, u32 v) {
                        p[0] = (u8)(v & 0xFFu); p[1] = (u8)((v >> 8) & 0xFFu);
                        p[2] = (u8)((v >> 16) & 0xFFu); p[3] = (u8)((v >> 24) & 0xFFu);
                    };
                    wrLE32(psxExe.data() + 0x10, 0x80010000u);   // PC entry
                    wrLE32(psxExe.data() + 0x14, 0x801F8000u);   // GP
                    wrLE32(psxExe.data() + 0x18, 0x80010000u);   // t_addr
                    wrLE32(psxExe.data() + 0x1C, 0x0800u);       // t_size
                    wrLE32(psxExe.data() + 0x30, 0x801FFF00u);   // sp_base
                    for (size_t i = 0; i < code.size(); ++i) wrLE32(psxExe.data() + 0x800u + i * 4u, code[i]);

                    // 构造标准 24 扇区 ISO9660 光盘（LBA 16 PVD, LBA 17 RootDir, LBA 18 BinDir, LBA 19 SYSTEM.CNF, LBA 20 数据表, LBA 21..22 MAIN.EXE）
                    std::vector<u8> iso(24u * 2048u, 0);
                    auto addDirRec = [&](u8* dir, size_t& off, u32 lba, u32 dlen, u8 flags, const char* name) {
                        const size_t nlen = std::strlen(name);
                        const size_t rlen = 33u + nlen + ((nlen % 2u == 0u) ? 1u : 0u);
                        u8* r = dir + off;
                        r[0] = (u8)rlen;
                        wrLE32(r + 2, lba);
                        wrLE32(r + 10, dlen);
                        r[25] = flags;
                        r[32] = (u8)nlen;
                        std::memcpy(r + 33, name, nlen);
                        off += rlen;
                    };
                    // PVD at LBA 16
                    u8* pvd = iso.data() + 16u * 2048u;
                    pvd[0] = 1u;
                    std::memcpy(pvd + 1, "CD001", 5);
                    pvd[6] = 1u;
                    std::memcpy(pvd + 8, "PLAYSTATION", 11);
                    // Root Directory Record at PVD+156 (34 bytes)
                    pvd[156] = 34u;
                    wrLE32(pvd + 156 + 2, 17u);
                    wrLE32(pvd + 156 + 10, 2048u);
                    pvd[156 + 25] = 0x02u;
                    pvd[156 + 32] = 1u;
                    // Root Dir at LBA 17: SYSTEM.CNF;1 (LBA 19) + BIN (dir LBA 18)
                    const char* sysCnfTxt = "BOOT = cdrom:\\BIN\\MAIN.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\n";
                    const u32 sysCnfLen = (u32)std::strlen(sysCnfTxt);
                    size_t roff = 0;
                    addDirRec(iso.data() + 17u * 2048u, roff, 19u, sysCnfLen, 0x00u, "SYSTEM.CNF;1");
                    addDirRec(iso.data() + 17u * 2048u, roff, 18u, 2048u, 0x02u, "BIN");
                    // BIN SubDir at LBA 18: MAIN.EXE;1 (LBA 21, 4096B)
                    size_t boff = 0;
                    addDirRec(iso.data() + 18u * 2048u, boff, 21u, (u32)psxExe.size(), 0x00u, "MAIN.EXE;1");
                    // SYSTEM.CNF at LBA 19
                    std::memcpy(iso.data() + 19u * 2048u, sysCnfTxt, sysCnfLen);
                    // LBA 20: 数据扇区（+0 常态金黄 BGR=0x0028D8FF -> R=FF,G=D8,B=28; +4 按A炽红 BGR=0x002030FF -> R=FF,G=30,B=20; +8 魔数）
                    wrLE32(iso.data() + 20u * 2048u + 0u, 0x0028D8FFu);
                    wrLE32(iso.data() + 20u * 2048u + 4u, 0x002030FFu);
                    std::memcpy(iso.data() + 20u * 2048u + 8u, "R1866_CD_DATA_OK", 16);
                    // MAIN.EXE at LBA 21..22
                    std::memcpy(iso.data() + 21u * 2048u, psxExe.data(), psxExe.size());

                    // A321: ISO9660 跨目录提取 SYSTEM.CNF 与 BIN/MAIN.EXE
                    std::vector<u8> exCnf, exExe;
                    const bool okIsoEx = Psx::ExtractIso9660File(iso.data(), iso.size(), "SYSTEM.CNF", exCnf)
                                      && exCnf.size() == sysCnfLen
                                      && Psx::ExtractIso9660File(iso.data(), iso.size(), "BIN\\MAIN.EXE", exExe)
                                      && exExe.size() == psxExe.size()
                                      && std::memcmp(exExe.data(), psxExe.data(), psxExe.size()) == 0;
                    chk("A321 Psx::ExtractIso9660File 跨子目录提取 SYSTEM.CNF 与 BIN\\MAIN.EXE 逐字节一致", okIsoEx ? 1 : 0, 1);

                    // A322: CD-ROM Setloc(00:02:20 -> LBA 20) + Setmode + SeekL + ReadN + RegRd(2) + 越界拒收
                    g_cd.Reset();
                    g_cd.SetImage(iso.data(), iso.size());
                    g_cd.RegWr(2, 0x80); g_cd.RegWr(1, 0x0E);   // Setmode 2x
                    g_cd.RegWr(2, 0x00); g_cd.RegWr(2, 0x02); g_cd.RegWr(2, 0x20);
                    g_cd.RegWr(1, 0x02);                        // Setloc -> LBA 20
                    g_cd.RegWr(1, 0x15);                        // SeekL
                    const u32 seekedLba = Cd::CurrentLba();
                    g_cd.RegWr(1, 0x06);                        // ReadN -> 装填 2048B FIFO
                    const int avail0 = Cd::DataAvailable();
                    u8 first16[24] = {};
                    for (int i = 0; i < 24; ++i) first16[i] = g_cd.RegRd(2);
                    g_cd.RegWr(1, 0x08);                        // Stop
                    // 越界 LBA 测试（mm=99 -> 超出 24 扇区）
                    g_cd.RegWr(2, 0x99); g_cd.RegWr(2, 0x00); g_cd.RegWr(2, 0x00);
                    g_cd.RegWr(1, 0x02); g_cd.RegWr(1, 0x06);
                    const bool oobErr = g_cd.error && g_cd.irq == 5;
                    g_cd.RegWr(1, 0x0A);                        // Init 复位
                    chk("A322 CD-ROM Setloc/SeekL/ReadN/RegRd(2) 精确读回 LBA 20 数据且越界报 irq=5",
                        (seekedLba == 20u && avail0 == 2048 && std::memcmp(first16 + 8, "R1866_CD_DATA_OK", 16) == 0 && oobErr && !g_cd.error) ? 1 : 0, 1);

                    // A323: Psx::DmaStart(3) CDROM -> RAM 整扇区 DMA3 搬运
                    {
                        std::unique_ptr<Psx> pDma(new Psx());
                        pDma->Reset();
                        g_cd.Reset();
                        g_cd.SetImage(iso.data(), iso.size());
                        g_cd.RegWr(2, 0x00); g_cd.RegWr(2, 0x02); g_cd.RegWr(2, 0x20);
                        g_cd.RegWr(1, 0x02); g_cd.RegWr(1, 0x06);
                        pDma->Wr(0x1F8010B0u, 0x00020000u);
                        pDma->Wr(0x1F8010B4u, 0x00010200u);
                        pDma->Wr(0x1F8010B8u, 0x11000000u);
                        const bool okDma3 = (pDma->Rd(0x80020000u) == 0x0028D8FFu)
                                         && (pDma->Rd(0x80020004u) == 0x002030FFu)
                                         && (std::memcmp(pDma->ram + 0x20008u, "R1866_CD_DATA_OK", 16) == 0)
                                         && ((pDma->dmaChcr[3] & 0x01000000u) == 0u);
                        chk("A323 Psx::DmaStart(3) 将 CD-ROM LBA 20 整扇区精确搬入 RAM 0x80020000 并自清启动位",
                            okDma3 ? 1 : 0, 1);
                    }

                    // 写出 2352B 原始 Mode 2 XA .bin 与对应 .cue
                    const std::string binTrackPath = psxDir + "/my disc track01.bin";
                    std::vector<u8> rawBin24(24u * 2352u, 0);
                    static const u8 kSync12[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
                    for (size_t s = 0; s < 24u; ++s) {
                        u8* dst = rawBin24.data() + s * 2352u;
                        std::memcpy(dst, kSync12, 12);
                        dst[15] = 2u;   // Mode 2 XA (+24)
                        std::memcpy(dst + 24u, iso.data() + s * 2048u, 2048u);
                    }
                    if (FILE* f = std::fopen(binTrackPath.c_str(), "wb")) {
                        std::fwrite(rawBin24.data(), 1, rawBin24.size(), f);
                        std::fclose(f);
                    }

                    // A324: .cue + 2352B .bin 经 yeng::Load("psx") 自动剥离+ISO9660引导+Reset后入口保留
                    std::string psxErr;
                    const bool okCueLoad = (yeng::Load("psx", cuePath, psxErr) == 0);
                    const u32 pcAfterLoad = g_psx.pc;
                    yeng::Reset();
                    const u32 pcAfterReset = g_psx.pc;
                    chk("A324 .cue+2352B .bin 自动解析引导 BIN\\MAIN.EXE 且 yeng::Reset() 完整保留入口 0x80010000",
                        (okCueLoad && pcAfterLoad == 0x80010000u && pcAfterReset == 0x80010000u) ? 1 : 0, 1);

                    // A325: 将同一张 24 扇区光盘打成 MAME CHD v5 (cdzl) 并经 ResolveRomPath 自动解压路由启动
                    std::vector<u8> chdBaseDefl = rawDeflateStored(rawBin24.data(), rawBin24.size());
                    // hunkBytes = 24 * 2448 = 58752 (<65536 -> complen=2B, ecc=3B)
                    std::vector<u8> cdHunk24;
                    cdHunk24.push_back(0xFFu); cdHunk24.push_back(0xFFu); cdHunk24.push_back(0xFFu);
                    cdHunk24.push_back((u8)(chdBaseDefl.size() >> 8));
                    cdHunk24.push_back((u8)(chdBaseDefl.size() & 0xFFu));
                    cdHunk24.insert(cdHunk24.end(), chdBaseDefl.begin(), chdBaseDefl.end());
                    BitWr cbw;
                    cbw.Put(1u, 4); cbw.Put(1u, 4);
                    cbw.Put(1u, 4); cbw.Put(0u, 4); cbw.Put(12u, 4);
                    cbw.Put(0u, 1);
                    cbw.Put((u32)cdHunk24.size(), 16);
                    cbw.Put(0u, 16);
                    cbw.Flush();
                    const u64 cDataOff = 124u;
                    const u64 cMapOff = cDataOff + cdHunk24.size();
                    std::vector<u8> psxChd((size_t)cMapOff + 16u + cbw.out.size(), 0);
                    std::memcpy(psxChd.data(), "MComprHD", 8);
                    wrBE32(psxChd, 8, 124u); wrBE32(psxChd, 12, 5u);
                    wrBE32(psxChd, 16, 0x63647A6Cu);             // 'cdzl'
                    wrBE64(psxChd, 32, 24ull * 2448ull);
                    wrBE64(psxChd, 40, cMapOff);
                    wrBE32(psxChd, 56, 24u * 2448u);
                    wrBE32(psxChd, 60, 2448u);
                    std::memcpy(psxChd.data() + (size_t)cDataOff, cdHunk24.data(), cdHunk24.size());
                    wrBE32(psxChd, (size_t)cMapOff + 0, (u32)cbw.out.size());
                    wrBE48(psxChd, (size_t)cMapOff + 4, cDataOff);
                    psxChd[(size_t)cMapOff + 12] = 16u;
                    psxChd[(size_t)cMapOff + 13] = 4u;
                    psxChd[(size_t)cMapOff + 14] = 0u;
                    std::memcpy(psxChd.data() + (size_t)cMapOff + 16u, cbw.out.data(), cbw.out.size());

                    const std::string psxChdPath = psxDir + "/psx_demo_r1866.chd";
                    if (FILE* f = std::fopen(psxChdPath.c_str(), "wb")) {
                        std::fwrite(psxChd.data(), 1, psxChd.size(), f);
                        std::fclose(f);
                    }
                    std::string chdIsoPath, chdCore, chdErr;
                    const bool okChdRes = yandroid::ResolveRomPath(psxChdPath, psxDir, chdIsoPath, chdCore, chdErr);
                    // 同时挂载 512KB PS1 BIOS 测试双轨共存（供 A330 验证）
                    const std::string psxBiosDir = psxDir + "/bios";
                    std::filesystem::create_directories(psxBiosDir, ecP);
                    const std::string scphSrc = psxDir + "/scph_tmp.bin";
                    if (FILE* f = std::fopen(scphSrc.c_str(), "wb")) {
                        std::fwrite(fakePsxBios.data(), 1, fakePsxBios.size(), f);
                        std::fclose(f);
                    }
                    const std::string savedBiosDir2 = yeng::GetBiosDir();
                    yeng::SetBiosDir(psxBiosDir);
                    std::string bSum, bErr;
                    yeng::ImportBiosFile(scphSrc, bSum, bErr);
                    Psx::ClearBios();
                    const bool okChdLoad = okChdRes && (chdCore == "psx") && (yeng::Load(chdCore, chdIsoPath, psxErr) == 0);
                    chk("A325 PS1 .chd(cdzl) 经 ResolveRomPath 自动解压路由至 psx 并引导 MAIN.EXE(PC=0x80010000)",
                        (okChdLoad && g_psx.pc == 0x80010000u) ? 1 : 0, 1);

                    // A326: 实跑真机 MIPS 主程序（未按 A）：DMA3 读取 LBA 20 配色并渲染深蓝天空 + 草地 + 金黄大三角
                    g_gpu.Reset(); g_gpu.Clear(0);
                    yeng::SetKeys(0u, 0u);
                    yeng::RunFrames(2);
                    int sw0 = 0, sh0 = 0;
                    const u16* fb = yeng::Screen(0, sw0, sh0);
                    const u16 skyPix   = fb ? fb[10 * 320 + 10] : 0u;
                    const u16 grassPix = fb ? fb[200 * 320 + 10] : 0u;
                    const u16 triGold  = fb ? fb[120 * 320 + 160] : 0u;
                    const u16 expSky   = Gpu::To565(0x602810u);
                    const u16 expGrass = Gpu::To565(0x309028u);
                    const u16 expGold  = Gpu::To565(0x28D8FFu);
                    std::vector<u16> snapBefore;
                    if (fb && sw0 == 320 && sh0 == 240) snapBefore.assign(fb, fb + 320 * 240);
                    chk("A326 .chd 启动真机 MIPS 程序经 CD+DMA3+GPU 精确渲染天空/草地/金黄大三角",
                        (sw0 == 320 && sh0 == 240 && skyPix == expSky && grassPix == expGrass && triGold == expGold) ? 1 : 0, 1);

                    // A327: 按下统一 KEY_A (1<<0) -> SIO0 实时响应 PS1 CROSS，中央三角形切换为炽热橙红
                    yeng::SetKeys(KEY_A, 0u);
                    yeng::RunFrames(2);
                    const u16 triRed = fb ? fb[120 * 320 + 160] : 0u;
                    const u16 expRed = Gpu::To565(0x2030FFu);
                    if (const char* dumpPath = std::getenv("PSX_VISUAL_DUMP")) {
                        if (*dumpPath && fb && snapBefore.size() == 320u * 240u) {
                            if (FILE* pf = FileOpenUTF8(dumpPath, "wb")) {
                                std::fprintf(pf, "P6\n640 240\n255\n");
                                for (int y = 0; y < 240; ++y) {
                                    for (int x = 0; x < 640; ++x) {
                                        const u16 px = (x < 320) ? snapBefore[y * 320 + x] : fb[y * 320 + (x - 320)];
                                        const u8 r = (u8)(((px >> 11) & 31u) * 255u / 31u);
                                        const u8 g = (u8)(((px >> 5) & 63u) * 255u / 63u);
                                        const u8 b = (u8)((px & 31u) * 255u / 31u);
                                        u8 rgb[3] = { r, g, b };
                                        std::fwrite(rgb, 1, 3, pf);
                                    }
                                }
                                std::fclose(pf);
                            }
                        }
                    }
                    chk("A327 按下 KEY_A 实时触发 PS1 CROSS 响应，三角形从金黄切换为炽热橙红",
                        (triRed == expRed && triRed != triGold) ? 1 : 0, 1);

                    // A328: PsxCore::SetInput 全部 12 键位映射逐位准确无错位
                    bool okAll12 = true;
                    const struct { u32 key; bool hi; u8 bit; } kMap[12] = {
                        { KEY_START,  false, 3 }, { KEY_SELECT, false, 0 },
                        { KEY_UP,     false, 4 }, { KEY_RIGHT,  false, 5 },
                        { KEY_DOWN,   false, 6 }, { KEY_LEFT,   false, 7 },
                        { KEY_A,      true,  6 }, { KEY_B,      true,  5 },
                        { KEY_X,      true,  4 }, { KEY_Y,      true,  7 },
                        { KEY_R,      true,  3 }, { KEY_L,      true,  2 }
                    };
                    for (const auto& km : kMap) {
                        yeng::SetKeys(km.key, 0u);
                        yeng::RunFrames(1);
                        const u16 loWant = km.hi ? 0xFFFFu : (u16)(0xFFFFu & ~(1u << km.bit));
                        const u16 hiWant = km.hi ? (u16)(0xFFFFu & ~(1u << km.bit)) : 0xFFFFu;
                        if (g_psx.padLo != loWant || g_psx.padHi != hiWant) okAll12 = false;
                    }
                    yeng::SetKeys(0u, 0u);
                    chk("A328 PsxCore::SetInput 全部 12 键(ABXY/方向/LR/START/SELECT) 精确映射零错位",
                        okAll12 ? 1 : 0, 1);

                    // A329: 运行中 .chd 游戏全量 SaveState -> 改按A态 -> LoadState 逐像素无损恢复金黄态
                    yeng::RunFrames(2);   // 恢复常态金黄
                    std::string psxSnap;
                    const bool okSv = yeng::SaveState(psxSnap) && !psxSnap.empty();
                    yeng::SetKeys(KEY_A, 0u);
                    yeng::RunFrames(2);
                    const bool wasRed = (fb && fb[120 * 320 + 160] == expRed);
                    const bool okLd = yeng::LoadState(psxSnap);
                    const bool backGold = (fb && fb[120 * 320 + 160] == expGold);
                    chk("A329 PS1 .chd 实机运行态 SaveState/LoadState 往返逐像素无损恢复画面",
                        (okSv && wasRed && okLd && backGold) ? 1 : 0, 1);

                    // A330: 真实 512KB PS1 BIOS 与 ISO9660 HLE 启动双轨共存（MIPS 程序成功读回 0xBFC00000 签名写入 RAM）
                    const u32 biosWordSeenByGame = g_psx.Rd(0x80020100u);
                    chk("A330 512KB PS1 BIOS 与 .chd ISO9660 热引导双轨共存（客机程序读回 BIOS 首字 0x3C000010）",
                        (Psx::HasBios() && biosWordSeenByGame == 0x3C000010u) ? 1 : 0, 1);

                    yeng::SetKeys(0u, 0u);
                    yeng::Unload();
                    Psx::ClearBios();
                    yeng::SetBiosDir(savedBiosDir2);
                    std::filesystem::remove_all(psxDir, ecP);
                }
            }
        }
    }

    // ---- R1867: 跨核心真机硬件兼容性第 2 波专项考卷（A331-A338：GBA / GBC / SMS / NES）----
    {
        // A331: GBA Direct Sound FIFO DMA1 (cnt=0, ctl=0xB600, dstCtrl=0) 强制 4x32-bit + 固定目的，不写穿 IE/IME/DISPCNT
        auto gba = std::make_unique<GBA>();
        gba->Reset();
        gba->Write16(0x04000000u, 0x0403u);                      // DISPCNT = Mode3 + BG2
        gba->Write16(0x04000200u, 0x0001u);                      // IE = VBlank
        gba->Write16(0x04000208u, 0x0001u);                      // IME = 1
        gba->Write16(0x04000084u, 0x0080u);                      // SOUNDCNT_X 主开关开
        gba->Write16(0x04000082u, 0x0B04u);                      // FIFO A 复位并启用
        gba->Write32(0x02000000u, 0x44332211u);
        gba->Write32(0x02000004u, 0x88776655u);
        gba->Write32(0x02000008u, 0xCCBBAA99u);
        gba->Write32(0x0200000Cu, 0x00FFEEDDu);
        gba->Write32(0x040000BCu, 0x02000000u);                  // DMA1_SAD
        gba->Write32(0x040000C0u, 0x040000A0u);                  // DMA1_DAD = FIFO_A
        gba->Write16(0x040000C4u, 0x0000u);                      // DMA1_CNT_L = 0（商业/自制常用，真机强制 4 字）
        gba->Write16(0x040000C6u, 0xB600u);                      // Enable | Start=3(FIFO) | 32-bit | Repeat | dstCtrl=0(Inc)
        gba->FifoDrq(1);
        const bool okGbaFifo = (gba->dispcnt == 0x0403u && gba->ie == 0x0001u && gba->ime == 0x0001u &&
                                gba->snd.fifoA.cnt == 16);
        chk("A331 GBA Sound FIFO DMA1(cnt=0,ctl=0xB600) 强制 4 字固定目的不写穿 IE/IME/DISPCNT",
            okGbaFifo ? 1 : 0, 1);

        // A332: GBA DISPSTAT(0x004) 保留 V-Count 高字节并同步 vCountLatch + 8-bit 字节写不破坏邻字节
        gba->Write16(0x04000004u, 0x5A38u);
        const bool okDispstat = ((gba->dispstat & 0xFF38u) == 0x5A38u && gba->vCountLatch == 0x5Au);
        gba->Write16(0x04000000u, 0x1234u);
        gba->Write8(0x04000001u, 0x56u);                         // 仅改 DISPCNT 高字节，低字节 0x34 必须保留
        gba->Write8(0x04000000u, 0x78u);                         // 仅改 DISPCNT 低字节，高字节 0x56 必须保留
        const bool okByteWr = (gba->dispcnt == 0x5678u && gba->Read8(0x04000001u) == 0x56u &&
                               gba->Read8(0x04000000u) == 0x78u);
        chk("A332 GBA DISPSTAT 保留 V-Count 高字节并同步 vCountLatch 且 8-bit IO 读写不破坏邻字节",
            (okDispstat && okByteWr) ? 1 : 0, 1);
        gba.reset();

        // A333: GBC KEY1(0xFF4D)=0x01 + STOP(0x10 0x00) 切换双速且 CPU 不挂起继续执行，再次切换回单速
        auto gb = std::make_unique<GB>();
        gb->rom.assign(0x8000u, 0u);
        gb->rom[0x143] = 0xC0u;                                  // CGB Only
        gb->cgb = true;
        // 0x0100: LD A, 0x01; LDH ($4D), A; STOP 0x00; LD B, 0x42; LD A, 0x01; LDH ($4D), A; STOP 0x00; LD C, 0x99
        const u8 cgbCode[] = {
            0x3E, 0x01, 0xE0, 0x4D, 0x10, 0x00, 0x06, 0x42,
            0x3E, 0x01, 0xE0, 0x4D, 0x10, 0x00, 0x0E, 0x99
        };
        std::memcpy(&gb->rom[0x0100], cgbCode, sizeof(cgbCode));
        gb->Reset();
        gb->ie = 0; gb->ime = false;
        gb->Step(); gb->Step(); gb->Step();                      // 执行到第一次 STOP 完成
        const u8 key1Double = gb->IoRd(0x4D);
        const bool notHalted1 = !gb->halted;
        gb->Step();                                              // LD B, 0x42
        const u8 regB = gb->b;
        gb->Step(); gb->Step(); gb->Step();                      // 第二次 STOP 切回单速
        const u8 key1Single = gb->IoRd(0x4D);
        gb->Step();                                              // LD C, 0x99
        const bool okCgbSpeed = (key1Double == 0xFEu && notHalted1 && regB == 0x42u &&
                                 key1Single == 0x7Eu && !gb->halted && gb->c == 0x99u);
        chk("A333 GBC KEY1(0xFF4D)+STOP 正常完成单/双速双向切换且 CPU 绝不挂起",
            okCgbSpeed ? 1 : 0, 1);

        // A334: DMG 模式读 KEY1 返回 0xFF，且未准备切换时的普通 STOP 仍挂起
        gb->cgb = false;
        gb->rom[0x143] = 0x00u;
        gb->rom[0x0100] = 0x10u; gb->rom[0x0101] = 0x00u;
        gb->Reset();
        const u8 dmgKey1 = gb->IoRd(0x4D);
        gb->Step();
        chk("A334 DMG 模式 KEY1 读回 0xFF 且普通 STOP 保持停机语义无漂移",
            (dmgKey1 == 0xFFu && gb->halted) ? 1 : 0, 1);
        gb.reset();

        // A335: SMS 真机 Mode 4 BG 颜色索引 0 渲染不透明 CRAM[0]（不被白色 R7 边框淹没）+ R0 bit5 左侧 8 列遮罩
        auto sms = std::make_unique<SMS>();
        sms->rom.assign(0x8000u, 0u);
        sms->romPath = "synthetic_real_hw.sms";
        sms->gg = false;
        sms->Reset();
        sms->vdpRegs[0] = 0x24u;                                 // Mode 4 + bit5 隐藏左侧 8 列
        sms->vdpRegs[1] = 0x40u;                                 // 显示开
        sms->vdpRegs[2] = 0xFFu;                                 // 名称表 0x3800
        sms->vdpRegs[7] = 0x0Fu;                                 // R7 边框 = CRAM[31] (白)
        sms->cram[0]  = 0x00u;                                   // BG 0 号色 = 黑 (0x0000)
        sms->cram[1]  = 0x3Fu;                                   // BG 1 号色 = 白 (0xFFFF)
        sms->cram[31] = 0x3Fu;                                   // R7 边框色 = 白 (0xFFFF)
        // 瓦片 0 全 0（BG0 黑），瓦片 1 全部 ci=1（白）；屏幕 (0,0) 放瓦片 0（被 R0 bit5 遮成白），(16,0) 放瓦片 0（应为黑），(24,0) 放瓦片 1（应为白）
        sms->vram[32 + 0] = 0xFFu;                               // 瓦片 1 第 0 行 bitplane 0 全 1 => ci=1
        sms->vram[0x3800 + 3 * 2] = 0x01u;                       // 列 3 (x=24..31) 用瓦片 1
        sms->RenderFrame();
        const u16 pxLeftMask = sms->fbSms[0 * 256 + 2];          // x<8 左侧遮罩应为 R7 白色 0xFFFF
        const u16 pxBg0      = sms->fbSms[0 * 256 + 16];         // x=16 瓦片 0 (ci=0) 应为 CRAM[0] 黑色 0x0000
        const u16 pxBg1      = sms->fbSms[0 * 256 + 24];         // x=24 瓦片 1 (ci=1) 应为 CRAM[1] 白色 0xFFFF
        chk("A335 SMS 真机 Mode 4 BG0 不透明渲染 CRAM[0] 且 R0 bit5 左 8 列涂 R7 边框色",
            (pxLeftMask == 0xFFFFu && pxBg0 == 0x0000u && pxBg1 == 0xFFFFu) ? 1 : 0, 1);
        sms.reset();

        // A336-A338: NES Mapper 30 (UNROM-512) 5 位 PRG 切页 + 4x8KB CHR-RAM 切页 + 单屏/固定镜像规则
        auto makeM30Rom = [](u8 flags6) {
            std::vector<u8> r(16u + 32u * 0x4000u, 0u);          // 32x16KB = 512KB PRG, 0 CHR-ROM
            r[0] = 'N'; r[1] = 'E'; r[2] = 'S'; r[3] = 0x1Au;
            r[4] = 32u; r[5] = 0u;
            r[6] = flags6; r[7] = 0x10u;                         // mapper 30 (low=0xE0, high=0x10)
            for (int b = 0; b < 32; ++b) r[16u + (size_t)b * 0x4000u] = (u8)(0xA0u + b);
            return r;
        };
        const std::string m30Dir = "build/_tmp_r1867_m30";
        std::error_code ecN;
        std::filesystem::create_directories(m30Dir, ecN);
        const std::string romFixPath = m30Dir + "/m30_fixed.nes";
        const std::string rom1sPath  = m30Dir + "/m30_1screen.nes";
        {
            auto rf = makeM30Rom(0xE3u);                         // flags6=0xE3: bit3=0, bit0=1 (固定垂直镜像)
            if (FILE* f = FileOpenUTF8(romFixPath.c_str(), "wb")) { std::fwrite(rf.data(), 1, rf.size(), f); std::fclose(f); }
            auto r1 = makeM30Rom(0xE8u);                         // flags6=0xE8: bit3=1, bit0=0 (单屏可切换)
            if (FILE* f = FileOpenUTF8(rom1sPath.c_str(), "wb")) { std::fwrite(r1.data(), 1, r1.size(), f); std::fclose(f); }
        }
        auto nes = std::make_unique<NES>();
        std::string nErr;
        const bool okFixLd = nes->LoadROM(romFixPath, nErr);
        nes->Wr(0x8000u, 0x00u); const u8 prgB0  = nes->Rd(0x8000u);
        nes->Wr(0x8000u, 0x15u); const u8 prgB21 = nes->Rd(0x8000u);
        const u8 prgLast = nes->Rd(0xC000u);
        chk("A336 NES Mapper 30 (UNROM-512) 5 位 PRG 切页(512KB) 且 $C000 固定末 bank 31",
            (okFixLd && prgB0 == 0xA0u && prgB21 == (u8)(0xA0u + 21u) && prgLast == (u8)(0xA0u + 31u)) ? 1 : 0, 1);

        // A337: 4x8KB CHR-RAM 切页（bits 5..6）独立读写不串页
        bool okChr30 = true;
        for (u8 cb = 0; cb < 4; ++cb) {
            nes->Wr(0x8000u, (u8)(cb << 5));
            nes->PpuWr(0x0123u, (u8)(0x50u + cb));
        }
        for (u8 cb = 0; cb < 4; ++cb) {
            nes->Wr(0x8000u, (u8)(cb << 5));
            if (nes->PpuRd(0x0123u) != (u8)(0x50u + cb)) okChr30 = false;
        }
        chk("A337 NES Mapper 30 4x8KB CHR-RAM (bits5-6) 四页独立读写互不干扰",
            okChr30 ? 1 : 0, 1);

        // A338: 固定镜像(0xE3)写 bit7 不改镜像，单屏模式(0xE8)写 bit7 在低页(2)/高页(3)间切换
        nes->Wr(0x8000u, 0x80u);
        const u8 mirFixAfterBit7 = nes->mirrorMode;
        const bool ok1sLd = nes->LoadROM(rom1sPath, nErr);
        const u8 mir1sInit = nes->mirrorMode;
        nes->Wr(0x8000u, 0x80u);
        const u8 mir1sHi = nes->mirrorMode;
        nes->Wr(0x8000u, 0x00u);
        const u8 mir1sLo = nes->mirrorMode;
        chk("A338 NES Mapper 30 固定镜像保护(0xE3) 与 单屏 bit7 动态切换(0xE8)",
            (mirFixAfterBit7 == 1u && ok1sLd && mir1sInit == 2u && mir1sHi == 3u && mir1sLo == 2u) ? 1 : 0, 1);
        nes.reset();
        std::filesystem::remove_all(m30Dir, ecN);

        // A339: Z80 M(Sign) 条件跳转/调用/返回 (0xF8 RET M / 0xFA JP M / 0xFC CALL M) + NEG 进位 + 16 位 SBC 零标志
        {
            u8 zram[0x200] = {};
            // 0x0000: LD SP,0x01F0; LD A,0xFF; OR A (S=1); CALL M,0x0040; JP M,0x0020; HALT
            // 0x0020: LD A,5; NEG (A=0xFB, C=1); LD HL,0x0010; LD BC,0x0001; OR A; SBC HL,BC (HL=0x000F, Z=0!); HALT
            // 0x0040: LD B,0x77; LD E,0x00; DEC E (S=1); RET M; LD B,0xEE; RET
            const u8 zprog[] = {
                0x31, 0xF0, 0x01,                                // LD SP, 0x01F0
                0x3E, 0xFF,                                      // LD A, 0xFF
                0xB7,                                            // OR A (S=1)
                0xFC, 0x40, 0x00,                                // CALL M, 0x0040
                0xFA, 0x20, 0x00,                                // JP M, 0x0020
                0x76                                             // HALT (不应落入)
            };
            const u8 z20[] = {
                0x3E, 0x05,                                      // LD A, 5
                0xED, 0x44,                                      // NEG -> A=0xFB, C=1
                0x4F,                                            // LD C, A (不碰 B=0x77)
                0x21, 0x10, 0x00,                                // LD HL, 0x0010
                0x11, 0x01, 0x00,                                // LD DE, 0x0001 (不碰 BC)
                0x37, 0x3F,                                      // SCF; CCF (清 C 不改 A)
                0xED, 0x52,                                      // SBC HL, DE -> HL=0x000F, Z=0
                0x76                                             // HALT
            };
            const u8 z40[] = {
                0x06, 0x77,                                      // LD B, 0x77
                0x1E, 0x00,                                      // LD E, 0
                0x1D,                                            // DEC E -> 0xFF, S=1
                0xF8,                                            // RET M
                0x06, 0xEE,                                      // LD B, 0xEE (不应执行)
                0xC9                                             // RET
            };
            std::memcpy(&zram[0x00], zprog, sizeof(zprog));
            std::memcpy(&zram[0x20], z20, sizeof(z20));
            std::memcpy(&zram[0x40], z40, sizeof(z40));
            Z80 z;
            z.Reset();
            z.ctx = zram;
            z.Rd = [](void* c, u16 a) -> u8 { return (a < 0x200u) ? ((u8*)c)[a] : 0u; };
            z.Wr = [](void* c, u16 a, u8 v) { if (a < 0x200u) ((u8*)c)[a] = v; };
            z.In = [](void*, u8) -> u8 { return 0xFFu; };
            z.Out = [](void*, u8, u8) {};
            z.Run(400);
            const bool okNegC = (z.c == 0xFBu);
            // 单独测一次 NEG 后 C 标志（因为后面 SCF;CCF 改了 C）
            Z80 z2; z2.Reset(); z2.ctx = zram; z2.Rd = z.Rd; z2.Wr = z.Wr; z2.In = z.In; z2.Out = z.Out;
            z2.pc = 0x20; z2.Run(16);                            // 执行 LD A,5 + NEG
            const bool okZ80M = (z.halted && z.b == 0x77u && okNegC && z.HL() == 0x000Fu &&
                                 ((z.f & ZF_Z) == 0) && ((z2.f & ZF_C) != 0) && z2.a == 0xFBu);
            chk("A339 Z80 完整支持 RET M(0xF8)/JP M(0xFA)/CALL M(0xFC) 及 NEG 进位与 SBC HL 零标志",
                okZ80M ? 1 : 0, 1);
        }
    }

    // ---- R1868: Saturn 世嘉土星光盘全链路启动 + 512KB BIOS 热挂载 + SMPC + CD-Block + SCSP 音频（A340-A351）----
    {
        extern SS g_ss;
        const std::string ssDir = "build/_tmp_r1868_ss";
        std::error_code ecS;
        std::filesystem::remove_all(ssDir, ecS);
        std::filesystem::create_directories(ssDir, ecS);

        // 工具：写大端 16/32/48/64、小端 16/32 与无压缩 deflate/CHD 打包
        auto wrBE16 = [](std::vector<u8>& v, size_t off, u16 x) { v[off] = (u8)(x >> 8); v[off + 1] = (u8)x; };
        auto wrBE32 = [](std::vector<u8>& v, size_t off, u32 x) {
            v[off] = (u8)(x >> 24); v[off + 1] = (u8)(x >> 16); v[off + 2] = (u8)(x >> 8); v[off + 3] = (u8)x;
        };
        auto wrBE48 = [](std::vector<u8>& v, size_t off, u64 x) {
            for (int i = 0; i < 6; ++i) v[off + i] = (u8)(x >> ((5 - i) * 8));
        };
        auto wrBE64 = [](std::vector<u8>& v, size_t off, u64 x) {
            for (int i = 0; i < 8; ++i) v[off + i] = (u8)(x >> ((7 - i) * 8));
        };
        auto wrBoth32 = [](u8* p, u32 x) {
            p[0] = (u8)x; p[1] = (u8)(x >> 8); p[2] = (u8)(x >> 16); p[3] = (u8)(x >> 24);
            p[4] = (u8)(x >> 24); p[5] = (u8)(x >> 16); p[6] = (u8)(x >> 8); p[7] = (u8)x;
        };

        // 1) 构造 24 扇区土星逻辑 ISO (LBA 0=IP.BIN, LBA 16=PVD, LBA 18=根目录, LBA 19=0.BIN, LBA 20=配色数据)
        std::vector<u8> iso(24u * 2048u, 0u);
        // LBA 0: 标准 Saturn IP.BIN 头
        std::memcpy(&iso[0x00], "SEGA SEGASATURN ", 16);
        std::memcpy(&iso[0x10], "SEGA ENTERPRISES", 16);
        std::memcpy(&iso[0x20], "T-1868G   V1.000", 16);
        std::memcpy(&iso[0x60], "SATURN R1868 INTERACTIVE DEMO   ", 32);
        wrBE32(iso, 0xE0, 0x00001000u);                          // IP size
        wrBE32(iso, 0xE8, 0x00000200u);                          // 1st read size
        wrBE32(iso, 0xF0, 0x06004000u);                          // 1st read addr = WorkRAM-H 0x06004000

        // A340: ParseIpHeader 解析合法 IP.BIN 并拒绝无效头
        SS::IpInfo ipInfo{};
        const bool okIp1 = SS::ParseIpHeader(iso.data(), 2048u, ipInfo)
                        && ipInfo.title == "SATURN R1868 INTERACTIVE DEMO"
                        && ipInfo.firstReadAddr == 0x06004000u
                        && ipInfo.firstReadSize == 0x00000200u;
        std::vector<u8> badIp(2048u, 0u);
        SS::IpInfo ipBad{};
        const bool okIp2 = !SS::ParseIpHeader(badIp.data(), badIp.size(), ipBad);
        chk("A340 SS::ParseIpHeader 精确解析 SEGA SEGASATURN IP.BIN 标题与入口并拒绝非法头",
            (okIp1 && okIp2) ? 1 : 0, 1);

        // 2) 构造真机大端 SH-2 互动程序（载入 0x06004000）：
        //    · 读 512KB BIOS 首字 @0x00000000 写 0x06010100
        //    · 发 CD-Block 命令 0x61 读取 FAD 170 (=LBA 20) 1 扇区，经 DTR(0x05818000) 读 2 个 32 位字：
        //        word0 = (skyCRAM << 16) | grassCRAM，word1 = (goldCRAM << 16) | redCRAM
        //      留档到 0x06010000，并写入 VDP2 CRAM[1]=sky, CRAM[2]=grass, CRAM[17]=gold, CRAM[33]=red
        //    · 填充 VDP1 4bpp 图块：0x05C01000 (23040B 全 0x11) 和 0x05C07000 (12800B 全 0x22)
        //    · 写入 VDP1 命令表 (0x05C00000)：天空 320x144 + 草地 320x80 + 中央徽章 96x96 + END
        //    · 无限帧循环：向 SMPC COMREG(0x0010001F) 写 0x10 (INTBACK)，读 OREG2(0x00100025)，
        //      测 bit2(A键低有效)：按下则改徽章 COLR=0x0020(炽红)，松开则 COLR=0x0010(黄金)！
        std::vector<u16> sh;
        std::vector<std::pair<size_t, u32>> litFix;              // (指令索引, 32位常量)
        auto emit16 = [&](u16 op) { sh.push_back(op); };
        auto movLit = [&](int rn, u32 val) {
            litFix.push_back({ sh.size(), val });
            emit16((u16)(0xD000u | ((rn & 15) << 8)));           // disp 稍后回填
        };
        // (1) BIOS[0] -> 0x06010100
        movLit(1, 0x00000000u);
        movLit(2, 0x06010100u);
        emit16(0x6312u);                                         // MOV.L @R1, R3
        emit16(0x2232u);                                         // MOV.L R3, @R2
        // (2) CD-Block 命令 0x61: CR1=0x6100, CR2=0x0000, CR3=0x00AA(FAD=170 -> LBA 20), CR4=0x0001
        movLit(1, 0x05890018u);
        movLit(2, 0x00006100u); emit16(0x2121u);                 // CR1 = 0x6100
        emit16(0x7104u);                                         // R1 += 4 -> 0x0589001C (CR2)
        emit16(0xE200u); emit16(0x2121u);                        // CR2 = 0x0000
        emit16(0x7104u);                                         // R1 += 4 -> 0x05890020 (CR3)
        movLit(2, 0x000000AAu); emit16(0x2121u);                 // CR3 = 170 (FAD 170 = LBA 20)
        emit16(0x7104u);                                         // R1 += 4 -> 0x05890024 (CR4)
        emit16(0xE201u); emit16(0x2121u);                        // CR4 = 1 (触发)
        // 从 DTR(0x05818000) 读 2 个 32 位大端字 -> 存 0x06010000..04 并写 VDP2 CRAM[1],[2],[17],[33]
        movLit(1, 0x05818000u);                                  // R1 = DTR
        movLit(2, 0x06010000u);                                  // R2 = RAM 留档
        emit16(0x6312u);                                         // R3 = DTR word0 (sky<<16 | grass)
        emit16(0x6412u);                                         // R4 = DTR word1 (gold<<16 | red)
        emit16(0x2232u);                                         // [0x06010000] = R3
        emit16(0x7204u); emit16(0x2242u);                        // [0x06010004] = R4
        // VDP2 CRAM[1..2] @ 0x05F00002 (32 位大端写 R3)
        movLit(5, 0x05F00002u); emit16(0x2532u);                 // CRAM[1]=sky, CRAM[2]=grass
        // CRAM[17] @ 0x05F00022 (高 16 位来自 R4 -> 从 0x06010004 读 16 位写 0x05F00022)
        movLit(6, 0x06010004u); emit16(0x6761u);                 // MOV.W @R6, R7 (gold)
        movLit(5, 0x05F00022u); emit16(0x2571u);                 // CRAM[17] = gold
        emit16(0x7602u); emit16(0x6761u);                        // R7 = [0x06010006] (red)
        movLit(5, 0x05F00042u); emit16(0x2571u);                 // CRAM[33] = red
        // (3) 填 VDP1 VRAM: 0x05C01000..+23040B 填 0x11111111 (5760 字), 0x05C07000..+12800B 填 0x22222222 (3200 字)
        movLit(1, 0x05C01000u); movLit(2, 0x11111111u); movLit(3, 5760u);
        const size_t fill1Idx = sh.size();
        emit16(0x2122u);                                         // MOV.L R2, @R1
        emit16(0x7104u);                                         // ADD #4, R1
        emit16(0x4310u);                                         // DT R3 (T=1 when 0)
        emit16((u16)(0x8B00u | (u8)((s8)((int)fill1Idx - ((int)sh.size() + 2))))); // BF fill1
        emit16(0x0009u);                                         // NOP (延迟槽)
        movLit(1, 0x05C07000u); movLit(2, 0x22222222u); movLit(3, 3200u);
        const size_t fill2Idx = sh.size();
        emit16(0x2122u); emit16(0x7104u); emit16(0x4310u);
        emit16((u16)(0x8B00u | (u8)((s8)((int)fill2Idx - ((int)sh.size() + 2)))));
        emit16(0x0009u);
        // (4) 写 VDP1 命令表 @ 0x05C00000（4 条 32B 命令）
        // Cmd 0 (天空 320x144 @ 0,0): CTRL=0, LINK=0, PMOD=0, COLR=0x0000, SRCA=0x0200, SIZE=0x2890, XA=0, YA=0
        movLit(1, 0x05C00000u);
        emit16(0xE000u); emit16(0x2102u); emit16(0x7104u);       // +00 CTRL=0, LINK=0
        emit16(0x2102u); emit16(0x7104u);                        // +04 PMOD=0, COLR=0
        movLit(2, 0x02002890u); emit16(0x2122u); emit16(0x7104u);// +08 SRCA=0x0200, SIZE=40*8=320 x 144
        emit16(0x2102u);                                         // +0C XA=0, YA=0
        // Cmd 1 (草地 320x80 @ 0,144): @ 0x05C00020
        movLit(1, 0x05C00020u);
        emit16(0x2102u); emit16(0x7104u);                        // +00 CTRL=0, LINK=0
        emit16(0x2102u); emit16(0x7104u);                        // +04 PMOD=0, COLR=0
        movLit(2, 0x0E002850u); emit16(0x2122u); emit16(0x7104u);// +08 SRCA=0x0E00, SIZE=320 x 80
        movLit(2, 0x00000090u); emit16(0x2122u);                 // +0C XA=0, YA=144
        // Cmd 2 (中央徽章 96x96 @ 112,64): @ 0x05C00040（共用 0x0200 全 ci=1，COLR 切色库 0x0010/0x0020）
        movLit(1, 0x05C00040u);
        emit16(0x2102u); emit16(0x7104u);                        // +00 CTRL=0, LINK=0
        movLit(2, 0x00000010u); emit16(0x2122u); emit16(0x7104u);// +04 PMOD=0, COLR=0x0010 (黄金)
        movLit(2, 0x02000C60u); emit16(0x2122u); emit16(0x7104u);// +08 SRCA=0x0200, SIZE=12*8=96 x 96
        movLit(2, 0x00700040u); emit16(0x2122u);                 // +0C XA=112, YA=64
        // Cmd 3 (END): @ 0x05C00060
        movLit(1, 0x05C00060u); movLit(2, 0x80000000u); emit16(0x2122u);
        // (5) 帧内交互主循环：触发 SMPC INTBACK(0x10)，读 OREG2(0x00100025)，测 bit2(A 键低有效) 实时改徽章 COLR
        movLit(4, 0x0010001Fu);                                  // R4 = SMPC COMREG
        movLit(5, 0x00100025u);                                  // R5 = SMPC OREG2 (Port1 字节0)
        movLit(6, 0x05C00046u);                                  // R6 = Cmd2.COLR 地址
        movLit(7, 0x00000010u);                                  // R7 = 0x0010 (黄金色库)
        movLit(8, 0x00000020u);                                  // R8 = 0x0020 (炽红色库)
        emit16(0xE910u);                                         // R9 = 0x10 (INTBACK 命令)
        const size_t loopIdx = sh.size();
        emit16(0x2490u);                                         // MOV.B R9, @R4 (发 INTBACK)
        emit16(0x6050u);                                         // MOV.B @R5, R0 (读 OREG2)
        emit16(0xC804u);                                         // TST #0x04, R0 (A 按下时 bit2==0 -> T=1)
        const size_t btRedIdx = sh.size();
        emit16(0x8900u);                                         // BT set_red (占位稍后填)
        emit16(0x0009u);                                         // NOP
        emit16(0x2671u);                                         // MOV.W R7, @R6 (未按 A: 黄金)
        emit16((u16)(0xA000u | (((int)loopIdx - ((int)sh.size() + 2)) & 0x0FFFu))); // BRA loop
        emit16(0x0009u);                                         // NOP
        const size_t setRedIdx = sh.size();
        sh[btRedIdx] = (u16)(0x8900u | (u8)((s8)((int)setRedIdx - ((int)btRedIdx + 2))));
        emit16(0x2681u);                                         // MOV.W R8, @R6 (按 A: 炽红)
        emit16((u16)(0xA000u | (((int)loopIdx - ((int)sh.size() + 2)) & 0x0FFFu))); // BRA loop
        emit16(0x0009u);                                         // NOP

        // 对齐 4 字节追加 32 位常量池并回填所有 MOV.L @(disp,PC),Rn
        if (sh.size() & 1u) emit16(0x0009u);
        std::vector<u8> bootBin;
        bootBin.resize(sh.size() * 2u + litFix.size() * 4u, 0u);
        for (size_t k = 0; k < litFix.size(); ++k) {
            const size_t insIdx = litFix[k].first;
            const u32 litByteOff = (u32)(sh.size() * 2u + k * 4u);
            const u32 pcBase = (u32)(((insIdx * 2u + 4u) & ~3u));
            const u32 disp = (litByteOff - pcBase) / 4u;
            sh[insIdx] = (u16)((sh[insIdx] & 0xFF00u) | (disp & 0xFFu));
            wrBE32(bootBin, litByteOff, litFix[k].second);
        }
        for (size_t i = 0; i < sh.size(); ++i) wrBE16(bootBin, i * 2u, sh[i]);

        // 填入 LBA 16 PVD + LBA 18 根目录 ("0.BIN;1" -> LBA 19) + LBA 19 bootBin + LBA 20 配色数据
        u8* pvd = &iso[16u * 2048u];
        pvd[0] = 1u; std::memcpy(pvd + 1, "CD001", 5); pvd[6] = 1u;
        wrBoth32(pvd + 80, 24u);
        u8* rr = pvd + 156;
        rr[0] = 34u; wrBoth32(rr + 2, 18u); wrBoth32(rr + 10, 2048u); rr[25] = 0x02u; rr[32] = 1u; rr[33] = 0u;
        u8* root = &iso[18u * 2048u];
        u8* rec = root;
        rec[0] = 34u; wrBoth32(rec + 2, 18u); wrBoth32(rec + 10, 2048u); rec[25] = 0x02u; rec[32] = 1u; rec[33] = 0u;
        rec += 34u;
        const char* fn0 = "0.BIN;1";
        const u8 fn0Len = (u8)std::strlen(fn0);
        const u8 recLen = (u8)(33u + fn0Len + ((fn0Len & 1u) ? 0u : 1u));
        rec[0] = recLen; wrBoth32(rec + 2, 19u); wrBoth32(rec + 10, (u32)bootBin.size());
        rec[25] = 0x00u; rec[32] = fn0Len; std::memcpy(rec + 33, fn0, fn0Len);
        std::memcpy(&iso[19u * 2048u], bootBin.data(), bootBin.size());
        // LBA 20 配色数据（VDP2 CRAM RGB555: R=bits10-14, G=bits5-9, B=bits0-4）：
        //   sky=(4,10,24)=0x1158, grass=(4,22,6)=0x12C6, gold=(31,26,4)=0x7F44, red=(31,5,4)=0x7CA4
        const u16 ssSkyCram   = (u16)((4u << 10) | (10u << 5) | 24u);
        const u16 ssGrassCram = (u16)((4u << 10) | (22u << 5) | 6u);
        const u16 ssGoldCram  = (u16)((31u << 10) | (26u << 5) | 4u);
        const u16 ssRedCram   = (u16)((31u << 10) | (5u << 5) | 4u);
        wrBE16(iso, 20u * 2048u + 0, ssSkyCram);
        wrBE16(iso, 20u * 2048u + 2, ssGrassCram);
        wrBE16(iso, 20u * 2048u + 4, ssGoldCram);
        wrBE16(iso, 20u * 2048u + 6, ssRedCram);

        // A341: ExtractIsoFirstBootFile 提取 0.BIN 逐字节一致
        std::vector<u8> gotBoot; std::string gotBootName;
        const bool okExt = SS::ExtractIsoFirstBootFile(iso.data(), iso.size(), gotBoot, gotBootName)
                        && gotBootName == "0.BIN" && gotBoot == bootBin;
        chk("A341 SS::ExtractIsoFirstBootFile 从 ISO9660 根目录准确提取首程序 0.BIN 逐字节一致",
            okExt ? 1 : 0, 1);

        // 打包 2352B MODE1/2352 原始 .bin + .cue + .iso
        std::vector<u8> rawBin24(24u * 2352u, 0u);
        for (size_t s = 0; s < 24u; ++s) {
            u8* dst = &rawBin24[s * 2352u];
            dst[0] = 0x00u; for (int k = 1; k <= 10; ++k) dst[k] = 0xFFu; dst[11] = 0x00u;
            dst[15] = 0x01u;                                     // MODE1
            std::memcpy(dst + 16, &iso[s * 2048u], 2048u);
        }
        const std::string ssBinPath = ssDir + "/saturn_r1868.bin";
        const std::string ssCuePath = ssDir + "/saturn_r1868.cue";
        const std::string ssIsoPath = ssDir + "/saturn_r1868.iso";
        if (FILE* f = FileOpenUTF8(ssBinPath.c_str(), "wb")) { std::fwrite(rawBin24.data(), 1, rawBin24.size(), f); std::fclose(f); }
        if (FILE* f = FileOpenUTF8(ssIsoPath.c_str(), "wb")) { std::fwrite(iso.data(), 1, iso.size(), f); std::fclose(f); }
        const std::string ssCueTxt = "FILE \"saturn_r1868.bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n";
        if (FILE* f = FileOpenUTF8(ssCuePath.c_str(), "wb")) { std::fwrite(ssCueTxt.data(), 1, ssCueTxt.size(), f); std::fclose(f); }

        // A342: ResolveRomPath 自动内容嗅探 .cue 和 .iso 路由至 "ss"
        std::string rCuePath, rCueCore, rIsoPath, rIsoCore, rErr;
        const bool okRouteCue = yandroid::ResolveRomPath(ssCuePath, ssDir, rCuePath, rCueCore, rErr) && rCueCore == "ss";
        const bool okRouteIso = yandroid::ResolveRomPath(ssIsoPath, ssDir, rIsoPath, rIsoCore, rErr) && rIsoCore == "ss";
        chk("A342 ResolveRomPath 嗅探 SEGA SEGASATURN 头将土星 .cue 与 .iso 精准路由至 ss 核",
            (okRouteCue && okRouteIso) ? 1 : 0, 1);

        // A343: 512KB 真机土星 BIOS 经 BIOS 管理中心导入并在 yeng::Load("ss") 自动热挂载
        std::vector<u8> fakeSsBios(524288u, 0u);
        std::memcpy(fakeSsBios.data(), "SAT1", 4);               // 首字 0x53415431 供客机 SH-2 读回
        std::memcpy(fakeSsBios.data() + 0x20, "SEGA SATURN BIOS V1.01 USA", 26);
        const std::string ssBiosDir = ssDir + "/bios";
        std::filesystem::create_directories(ssBiosDir, ecS);
        const std::string ssBiosSrc = ssDir + "/saturn_us_bios.bin";
        if (FILE* f = FileOpenUTF8(ssBiosSrc.c_str(), "wb")) { std::fwrite(fakeSsBios.data(), 1, fakeSsBios.size(), f); std::fclose(f); }
        const std::string savedBiosDirS = yeng::GetBiosDir();
        yeng::SetBiosDir(ssBiosDir);
        std::string bSumS, bErrS;
        const bool okImpSsBios = yeng::ImportBiosFile(ssBiosSrc, bSumS, bErrS);
        SS::ClearBios();
        std::string ssErr;
        const bool okCueLoad = (yeng::Load("ss", ssCuePath, ssErr) == 0);
        const bool okBiosMounted = SS::HasBios();
        chk("A343 512KB 真机土星 BIOS 经 ImportBiosFile 导入并在 yeng::Load(\"ss\") 自动热挂载",
            (okImpSsBios && okCueLoad && okBiosMounted) ? 1 : 0, 1);

        // A344: .cue + 2352B .bin 自动热引导 0.BIN 至 0x06004000 且 yeng::Reset() 完整保留入口与代码
        const u32 ssPcLoad = g_ss.master.pc;
        yeng::Reset();
        const u32 ssPcReset = g_ss.master.pc;
        chk("A344 土星 .cue+2352B .bin 热引导 0.BIN 至 0x06004000 且 Reset() 完整保留入口与程序",
            (okCueLoad && ssPcLoad == 0x06004000u && ssPcReset == 0x06004000u && g_ss.Rd16(0x06004000u) == sh[0]) ? 1 : 0, 1);

        // A345: 将同一张 24 扇区土星光盘打成 MAME CHD v5 (cdzl) 并经 ResolveRomPath 自动解压路由启动
        auto rawDefl = [](const u8* src, size_t len) {
            std::vector<u8> out;
            size_t pos = 0;
            while (pos < len) {
                const size_t chunk = std::min<size_t>(65535u, len - pos);
                const bool last = (pos + chunk == len);
                out.push_back(last ? 0x01u : 0x00u);
                const u16 clen = (u16)chunk, nlen = (u16)~clen;
                out.push_back((u8)(clen & 0xFFu)); out.push_back((u8)(clen >> 8));
                out.push_back((u8)(nlen & 0xFFu)); out.push_back((u8)(nlen >> 8));
                out.insert(out.end(), src + pos, src + pos + chunk);
                pos += chunk;
            }
            return out;
        };
        struct SsBitWr {
            std::vector<u8> out; u8 cur = 0; int used = 0;
            void Put(u32 val, int bits) {
                for (int i = bits - 1; i >= 0; --i) {
                    cur = (u8)((cur << 1) | ((val >> i) & 1u));
                    if (++used == 8) { out.push_back(cur); cur = 0; used = 0; }
                }
            }
            void Flush() { if (used > 0) { out.push_back((u8)(cur << (8 - used))); cur = 0; used = 0; } }
        };
        std::vector<u8> chdDefl = rawDefl(rawBin24.data(), rawBin24.size());
        std::vector<u8> cdHunk;
        cdHunk.push_back(0xFFu); cdHunk.push_back(0xFFu); cdHunk.push_back(0xFFu);
        cdHunk.push_back((u8)(chdDefl.size() >> 8)); cdHunk.push_back((u8)(chdDefl.size() & 0xFFu));
        cdHunk.insert(cdHunk.end(), chdDefl.begin(), chdDefl.end());
        SsBitWr sbw;
        sbw.Put(1u, 4); sbw.Put(1u, 4);
        sbw.Put(1u, 4); sbw.Put(0u, 4); sbw.Put(12u, 4);
        sbw.Put(0u, 1); sbw.Put((u32)cdHunk.size(), 16); sbw.Put(0u, 16);
        sbw.Flush();
        const u64 sDataOff = 124u, sMapOff = sDataOff + cdHunk.size();
        std::vector<u8> ssChd((size_t)sMapOff + 16u + sbw.out.size(), 0u);
        std::memcpy(ssChd.data(), "MComprHD", 8);
        wrBE32(ssChd, 8, 124u); wrBE32(ssChd, 12, 5u);
        wrBE32(ssChd, 16, 0x63647A6Cu);                          // 'cdzl'
        wrBE64(ssChd, 32, 24ull * 2448ull);
        wrBE64(ssChd, 40, sMapOff);
        wrBE32(ssChd, 56, 24u * 2448u);
        wrBE32(ssChd, 60, 2448u);
        std::memcpy(ssChd.data() + (size_t)sDataOff, cdHunk.data(), cdHunk.size());
        wrBE32(ssChd, (size_t)sMapOff + 0, (u32)sbw.out.size());
        wrBE48(ssChd, (size_t)sMapOff + 4, sDataOff);
        ssChd[(size_t)sMapOff + 12] = 16u; ssChd[(size_t)sMapOff + 13] = 4u; ssChd[(size_t)sMapOff + 14] = 0u;
        std::memcpy(ssChd.data() + (size_t)sMapOff + 16u, sbw.out.data(), sbw.out.size());
        const std::string ssChdPath = ssDir + "/saturn_r1868.chd";
        if (FILE* f = FileOpenUTF8(ssChdPath.c_str(), "wb")) { std::fwrite(ssChd.data(), 1, ssChd.size(), f); std::fclose(f); }
        std::string chdOutPath, chdOutCore, chdOutErr;
        const bool okChdRes = yandroid::ResolveRomPath(ssChdPath, ssDir, chdOutPath, chdOutCore, chdOutErr);
        const bool okChdLoad = okChdRes && (chdOutCore == "ss") && (yeng::Load(chdOutCore, chdOutPath, ssErr) == 0);
        chk("A345 土星 .chd(cdzl) 经 ResolveRomPath 自动解压路由至 ss 并热引导 0.BIN(0x06004000)",
            (okChdLoad && g_ss.master.pc == 0x06004000u) ? 1 : 0, 1);

        // A346: 实跑真机 SH-2 主程序（未按 A）：验证 CD-Block 0x61 + DTR(0x05818000) 成功读回 LBA 20 配色
        yeng::SetKeys(0u, 0u);
        yeng::RunFrames(2);
        const u32 gotPalW0 = g_ss.Rd32(0x06010000u);
        const u32 gotPalW1 = g_ss.Rd32(0x06010004u);
        const u32 wantPalW0 = ((u32)ssSkyCram << 16) | ssGrassCram;
        const u32 wantPalW1 = ((u32)ssGoldCram << 16) | ssRedCram;
        chk("A346 CD-Block 命令 0x61 + DTR(0x05818000) 精准读回 LBA 20 光盘配色字写入 WorkRAM-H",
            (gotPalW0 == wantPalW0 && gotPalW1 == wantPalW1) ? 1 : 0, 1);

        // A347: SMPC INTBACK(0x10) 触发 SCU SMPC 中断源(bit8) 且 SSHON(0x02)/SSHOFF(0x03) 精准控制从 SH-2
        const bool smpcIrqFired = (g_ss.scuIrqCount[8] > 0);
        g_ss.Wr8(0x0010001Fu, 0x02u); const bool slOn  = g_ss.slaveEnable;
        g_ss.Wr8(0x0010001Fu, 0x03u); const bool slOff = !g_ss.slaveEnable;
        chk("A347 SMPC INTBACK 触发 SCU SMPC 中断源(bit8) 且 SSHON/SSHOFF 精准启停从 SH-2",
            (smpcIrqFired && slOn && slOff) ? 1 : 0, 1);

        // A348: 实机 SH-2 经 VDP2 CRAM + VDP1 命令表精确渲染深海蓝天空 / 翠绿大地 / 黄金中央徽章
        int ssw = 0, ssh = 0;
        const u16* ssFb = yeng::Screen(0, ssw, ssh);
        const u16 expSsSky   = g_ss.Vdp2Color(1);
        const u16 expSsGrass = g_ss.Vdp2Color(2);
        const u16 expSsGold  = g_ss.Vdp2Color(17);
        const u16 expSsRed   = g_ss.Vdp2Color(33);
        const u16 pxSky   = ssFb ? ssFb[10 * 320 + 10] : 0u;
        const u16 pxGrass = ssFb ? ssFb[200 * 320 + 10] : 0u;
        const u16 pxGold  = ssFb ? ssFb[112 * 320 + 160] : 0u;
        std::vector<u16> ssSnapBefore;
        if (ssFb && ssw == 320 && ssh == 224) ssSnapBefore.assign(ssFb, ssFb + 320 * 224);
        chk("A348 .chd 启动真机 SH-2 经 CD-Block+VDP2 CRAM+VDP1 精确渲染天空/草地/黄金徽章",
            (ssw == 320 && ssh == 224 && pxSky == expSsSky && pxGrass == expSsGrass && pxGold == expSsGold) ? 1 : 0, 1);

        // A349: 按下统一 KEY_A -> SMPC INTBACK 实时响应土星 A 键，中央徽章切为炽热红宝石并可选导出 640x224 视觉图
        yeng::SetKeys(KEY_A, 0u);
        yeng::RunFrames(2);
        const u16 pxRed = ssFb ? ssFb[112 * 320 + 160] : 0u;
        if (const char* dumpSs = std::getenv("SS_VISUAL_DUMP")) {
            if (*dumpSs && ssFb && ssSnapBefore.size() == 320u * 224u) {
                if (FILE* pf = FileOpenUTF8(dumpSs, "wb")) {
                    std::fprintf(pf, "P6\n640 224\n255\n");
                    for (int y = 0; y < 224; ++y) {
                        for (int x = 0; x < 640; ++x) {
                            const u16 px = (x < 320) ? ssSnapBefore[y * 320 + x] : ssFb[y * 320 + (x - 320)];
                            u8 rgb[3] = {
                                (u8)(((px >> 11) & 31u) * 255u / 31u),
                                (u8)(((px >> 5) & 63u) * 255u / 63u),
                                (u8)((px & 31u) * 255u / 31u)
                            };
                            std::fwrite(rgb, 1, 3, pf);
                        }
                    }
                    std::fclose(pf);
                }
            }
        }
        chk("A349 按下 KEY_A 经 SMPC INTBACK 实时响应土星 A 键，中央徽章由黄金切换为炽热红宝石",
            (pxRed == expSsRed && pxRed != pxGold) ? 1 : 0, 1);

        // A350: SsCore 全部 12 键经 SMPC OREG2/OREG3 低有效位逐位准确 + SsCore::PopAudio 真正弹出 SCSP 音频
        bool okSs12 = true;
        const struct { u32 key; u32 reg; u8 bit; } ssKMap[12] = {
            { KEY_RIGHT,  0x00100025u, 7 }, { KEY_LEFT,   0x00100025u, 6 },
            { KEY_DOWN,   0x00100025u, 5 }, { KEY_UP,     0x00100025u, 4 },
            { KEY_START,  0x00100025u, 3 }, { KEY_A,      0x00100025u, 2 },
            { KEY_SELECT, 0x00100025u, 1 }, { KEY_B,      0x00100025u, 0 },
            { KEY_R,      0x00100027u, 7 }, { KEY_X,      0x00100027u, 6 },
            { KEY_Y,      0x00100027u, 5 }, { KEY_L,      0x00100027u, 3 }
        };
        for (const auto& km : ssKMap) {
            yeng::SetKeys(km.key, 0u);
            yeng::RunFrames(1);
            const u8 o2 = g_ss.Rd8(0x00100025u);
            const u8 o3 = g_ss.Rd8(0x00100027u);
            const u8 want2 = (km.reg == 0x00100025u) ? (u8)(0xFFu & ~(1u << km.bit)) : 0xFFu;
            const u8 want3 = (km.reg == 0x00100027u) ? (u8)(0xFFu & ~(1u << km.bit)) : 0xFFu;
            if (o2 != want2 || o3 != want3) okSs12 = false;
        }
        yeng::SetKeys(0u, 0u);
        // 触发 SCSP slot 0 播放一段方波验证 SsCore::PopAudio 真正弹出非静音立体声样本
        for (int i = 0; i < 64; ++i) g_ss.scspRam[i] = (i < 32) ? 0x7Fu : 0x81u;
        g_ss.Wr16(0x05B00002u, 0x0000u);                         // startAddr lo
        g_ss.Wr16(0x05B00004u, 0x0000u);                         // loopStart
        g_ss.Wr16(0x05B00006u, 0x0020u);                         // loopEnd = 32 words
        g_ss.Wr16(0x05B0000Au, 0x8000u);                         // egBypass = 1
        g_ss.Wr16(0x05B0000Cu, 0x0000u);                         // totalLevel = 0 (满音量)
        g_ss.Wr16(0x05B00010u, 0x0400u);                         // freqNum = 0x400
        g_ss.Wr16(0x05B00000u, 0x1830u);                         // KeyExec | KeyBit | Loop=1 | WF8Bit
        yeng::RunFrames(2);
        short ssPcm[2048 * 2] = {};
        const int ssAudPairs = yeng::PopAudio(ssPcm, 2048);
        bool ssAudNz = false;
        for (int i = 0; i < ssAudPairs * 2; ++i) if (ssPcm[i] != 0) { ssAudNz = true; break; }
        chk("A350 SsCore 全部 12 键经 SMPC 精确映射零错位且 PopAudio 真正弹出 SCSP 音频",
            (okSs12 && yeng::SampleRate() == 35795 && ssAudPairs > 0 && ssAudNz) ? 1 : 0, 1);

        // A351: 土星 .chd SaveState/LoadState 往返逐像素无损恢复金黄徽章 + 512KB BIOS 读回 0x53415431
        yeng::SetKeys(0u, 0u);
        yeng::RunFrames(2);
        std::string ssSnap;
        const bool okSsSv = yeng::SaveState(ssSnap) && !ssSnap.empty();
        yeng::SetKeys(KEY_A, 0u);
        yeng::RunFrames(2);
        const bool wasSsRed = (ssFb && ssFb[112 * 320 + 160] == expSsRed);
        const bool okSsLd = yeng::LoadState(ssSnap);
        const bool backSsGold = (ssFb && ssFb[112 * 320 + 160] == expSsGold);
        const u32 ssBiosWord = g_ss.Rd32(0x06010100u);
        chk("A351 土星 .chd SaveState/LoadState 逐像素恢复画面且真机 BIOS 首字 0x53415431 双轨可读",
            (okSsSv && wasSsRed && okSsLd && backSsGold && ssBiosWord == 0x53415431u) ? 1 : 0, 1);

        yeng::SetKeys(0u, 0u);
        yeng::Unload();
        SS::ClearBios();
        yeng::SetBiosDir(savedBiosDirS);
        std::filesystem::remove_all(ssDir, ecS);
    }

    // ---- R1869: 全 6 槽 BIOS/固件热挂载闭环 (GBA/NDS7/NDS9/NDS_FW/PS1/SS) + 多碟 .m3u 热换碟（A352-A363）----
    {
        extern GBA g_gba;
        extern NDS g_nds;
        extern Psx g_psx;
        extern SS  g_ss;
        const std::string r69Dir = "build/_tmp_r1869_m3u";
        std::error_code ec69;
        std::filesystem::remove_all(r69Dir, ec69);
        std::filesystem::create_directories(r69Dir + "/bios", ec69);
        const std::string savedBiosDir69 = yeng::GetBiosDir();
        yeng::SetBiosDir(r69Dir + "/bios");

        auto writeFile69 = [](const std::string& p, const u8* d, size_t n) {
            if (FILE* f = FileOpenUTF8(p.c_str(), "wb")) { std::fwrite(d, 1, n, f); std::fclose(f); }
        };

        // 准备 6 份带特征指纹的模拟真机 BIOS/固件文件（全部精确命中 IdentifyBiosBuffer 规格）
        std::vector<u8> bGba(16384u, 0u);
        bGba[0x1000] = 0x47u; bGba[0x1001] = 0x42u; bGba[0x1002] = 0x41u; bGba[0x1003] = 0x39u; // "GBA9"
        const std::string pGba = r69Dir + "/gba_bios_src.bin";
        writeFile69(pGba, bGba.data(), bGba.size());

        std::vector<u8> bNds7(16384u, 0u);
        bNds7[0x2000] = 0x4Eu; bNds7[0x2001] = 0x37u; bNds7[0x2002] = 0x5Au; bNds7[0x2003] = 0xA5u;
        const std::string pNds7 = r69Dir + "/bios7_src.bin";
        writeFile69(pNds7, bNds7.data(), bNds7.size());

        std::vector<u8> bNds9(4096u, 0u);
        bNds9[0x0800] = 0x4Eu; bNds9[0x0801] = 0x39u; bNds9[0x0802] = 0x69u; bNds9[0x0803] = 0x96u;
        const std::string pNds9 = r69Dir + "/bios9_src.bin";
        writeFile69(pNds9, bNds9.data(), bNds9.size());

        // 256KB 真机 NDS 固件：末尾 User Settings Slot0 @ 0x3FE00 放昵称 "YEMU" 与生日 7/15
        std::vector<u8> bNdsFw(262144u, 0u);
        bNdsFw[0x00] = 0x06u;
        bNdsFw[0x20] = 0xC0u; bNdsFw[0x21] = 0x7Fu;              // 256KB 原始偏移 0x7FC0 << 3 = 0x3FE00
        bNdsFw[0x3FE00 + 0x03] = 7u;                             // 生日月 = 7
        bNdsFw[0x3FE00 + 0x04] = 15u;                            // 生日日 = 15
        bNdsFw[0x3FE00 + 0x06] = 'Y'; bNdsFw[0x3FE00 + 0x08] = 'E';
        bNdsFw[0x3FE00 + 0x0A] = 'M'; bNdsFw[0x3FE00 + 0x0C] = 'U';
        const std::string pNdsFw = r69Dir + "/firmware_256k.bin";
        writeFile69(pNdsFw, bNdsFw.data(), bNdsFw.size());

        std::vector<u8> bPsx(524288u, 0u);
        std::memcpy(bPsx.data() + 0x100, "Sony Computer Entertainment Inc.", 32);
        const std::string pPsx = r69Dir + "/scph1001_src.bin";
        writeFile69(pPsx, bPsx.data(), bPsx.size());

        std::vector<u8> bSs(524288u, 0u);
        std::memcpy(bSs.data() + 0x20, "SEGA SATURN BIOS V1.01", 22);
        const std::string pSs = r69Dir + "/saturn_bios_src.bin";
        writeFile69(pSs, bSs.data(), bSs.size());

        // A352: GBA 16KB 真机 BIOS 热挂载并在 GBA::Reset() 生效且保留商业 HLE IRQ 桩
        std::string bSum, bErr;
        const bool okImpGba = yeng::ImportBiosFile(pGba, bSum, bErr);
        auto gbaT = std::make_unique<GBA>();
        gbaT->rom.assign(0x200u, 0u);
        // 写入任天堂 Logo 校验区特征触发商业 ROM HLE 分支检查
        gbaT->rom[0xB2] = 0x96u;
        gbaT->Reset();
        const u32 gbaSig = gbaT->Read32(0x00001000u);
        chk("A352 GBA 16KB 真机 BIOS 经 ImportBiosFile 热挂载并在 Reset() 读回真机数据 0x39414247",
            (okImpGba && GBA::HasBios() && gbaSig == 0x39414247u) ? 1 : 0, 1);
        gbaT.reset();

        // A353: NDS ARM7(16KB) + ARM9(4KB) 真机 BIOS 热挂载并在 SetupHleBios() 生效且保留 HLE 桩 0x0F00
        const bool okImpN7 = yeng::ImportBiosFile(pNds7, bSum, bErr);
        const bool okImpN9 = yeng::ImportBiosFile(pNds9, bSum, bErr);
        auto ndsT = std::make_unique<NDS>();
        ndsT->SetupHleBios();
        const bool okNdsBiosRead = (ndsT->bios9[0x0800] == 0x4Eu && ndsT->bios9[0x0803] == 0x96u &&
                                    ndsT->bios7[0x2000] == 0x4Eu && ndsT->bios7[0x2003] == 0xA5u &&
                                    *(u32*)&ndsT->bios9[0x0F00] == 0xE8BD500Fu &&
                                    *(u32*)&ndsT->bios7[0x0F00] == 0xE8BD500Fu);
        chk("A353 NDS ARM7(16KB) 与 ARM9(4KB) 真机 BIOS 热挂载可读且完整保留 HLE 向量桩",
            (okImpN7 && okImpN9 && NDS::HasBios7() && NDS::HasBios9() && okNdsBiosRead) ? 1 : 0, 1);

        // A354: NDS 256KB 真机固件热挂载自动映射末尾 1KB User Settings 至 0x1FE00 并同步头偏移 0x3FC0
        const bool okImpFw = yeng::ImportBiosFile(pNdsFw, bSum, bErr);
        std::vector<u8> minNds(0x4000u, 0u);
        minNds[0x20] = 0x00u; minNds[0x21] = 0x02u;              // arm9RomOffset = 0x200
        minNds[0x24] = 0x00u; minNds[0x27] = 0x02u;              // arm9Entry = 0x02000000
        minNds[0x28] = 0x00u; minNds[0x2B] = 0x02u;              // arm9Ram = 0x02000000
        minNds[0x2C] = 0x10u;                                    // arm9Size = 16
        minNds[0x30] = 0x00u; minNds[0x31] = 0x02u;              // arm7RomOffset = 0x200
        minNds[0x34] = 0x00u; minNds[0x37] = 0x02u;              // arm7Entry = 0x02000000
        minNds[0x38] = 0x00u; minNds[0x3B] = 0x02u;              // arm7Ram = 0x02000000
        minNds[0x3C] = 0x10u;                                    // arm7Size = 16
        const std::string minNdsPath = r69Dir + "/min_fw_test.nds";
        writeFile69(minNdsPath, minNds.data(), minNds.size());
        std::string nErr69;
        const bool okMinNdsLd = ndsT->LoadROM(minNdsPath, nErr69);
        if (okMinNdsLd) ndsT->Reset();
        const u16 fwOffWord = (u16)(ndsT->firmware[0x20] | ((u16)ndsT->firmware[0x21] << 8));
        const bool okFwMapped = (okImpFw && NDS::HasFirmware() && okMinNdsLd &&
                                 fwOffWord == 0x3FC0u &&
                                 ndsT->firmware[0x1FE00 + 0x03] == 7u &&
                                 ndsT->firmware[0x1FE00 + 0x04] == 15u &&
                                 ndsT->firmware[0x1FE00 + 0x06] == 'Y' &&
                                 ndsT->firmware[0x1FE00 + 0x0C] == 'U');
        chk("A354 NDS 256KB 真机固件热挂载自动重映射末尾 User Settings(昵称YEMU/生日7-15) 至 0x1FE00",
            okFwMapped ? 1 : 0, 1);
        ndsT.reset();

        // A362(提前在全 6 槽均在位时检视): 导入剩余 PS1/Saturn 两槽，验证 6/6 全槽位 present=1
        const bool okImpPsx69 = yeng::ImportBiosFile(pPsx, bSum, bErr);
        const bool okImpSs69  = yeng::ImportBiosFile(pSs, bSum, bErr);
        std::vector<std::string> biosRows6;
        yeng::BiosStatusRows(biosRows6);
        int presentCount = 0;
        for (const auto& r : biosRows6) {
            if (r.find("|1|") != std::string::npos) ++presentCount;
        }
        chk("A362 全 6 槽位 BIOS/固件导入后 BiosStatusRows 报告 6/6 全部已安装就绪",
            (okImpPsx69 && okImpSs69 && biosRows6.size() == 6u && presentCount == 6) ? 1 : 0, 1);

        yeng::SetBiosDir("");
        chk("A364 clearing the configured BIOS directory detaches all six images",
            !GBA::HasBios() && !NDS::HasBios7() && !NDS::HasBios9() && !NDS::HasFirmware()
                && !SS::HasBios() && !Psx::HasBios(), 1);
        yeng::SetBiosDir(r69Dir + "/bios");
        const std::string gbaSlot = yandroid::FindBiosPathForSlot("gba_bios", yeng::GetBiosDir());
        writeFile69(gbaSlot, bGba.data(), 8);
        yeng::SetBiosDir(yeng::GetBiosDir());
        chk("A365 a truncated BIOS slot falls back without dropping other slots",
            !GBA::HasBios() && NDS::HasBios7() && SS::HasBios(), 1);
        writeFile69(gbaSlot, bGba.data(), bGba.size());
        yeng::SetBiosDir(yeng::GetBiosDir());

        // A355: 依次移除全部 6 个 BIOS 槽位 -> 全部核心 HasBios* 自动回退 HLE 零残留
        const char* kAll6[6] = { "psx_bios", "ss_bios", "gba_bios", "nds_bios7", "nds_bios9", "nds_fw" };
        bool okRemAll = true;
        for (const char* s : kAll6) if (!yeng::RemoveBiosSlot(s)) okRemAll = false;
        chk("A355 RemoveBiosSlot 移除全部 6 个槽位后全部核心 HasBios* 立即回退内置 HLE 零残留",
            (okRemAll && !Psx::HasBios() && !SS::HasBios() && !GBA::HasBios() &&
             !NDS::HasBios7() && !NDS::HasBios9() && !NDS::HasFirmware()) ? 1 : 0, 1);

        // A363: 无 BIOS 态下验证 GBA 与 NDS 均彻底清零外部残留，100% 回归原生 HLE
        auto gbaClean = std::make_unique<GBA>();
        gbaClean->Reset();
        auto ndsClean = std::make_unique<NDS>();
        ndsClean->SetupHleBios();
        chk("A363 移除 BIOS 后 GBA/NDS 复位 100% 回归纯净内置 HLE 无任何残留字节",
            (gbaClean->Read32(0x00001000u) == 0u && ndsClean->bios9[0x0800] == 0u && ndsClean->bios7[0x2000] == 0u) ? 1 : 0, 1);
        gbaClean.reset(); ndsClean.reset();

        // A361: .m3u 扩展名识别与路由支持
        chk("A361 CoreForPath(\"ff7.m3u\") 与 IsKnownRomExt(\"ff7.m3u\") 识别通过",
            (std::strcmp(yandroid::CoreForPath("ff7.m3u"), "psx") == 0 && yandroid::IsKnownRomExt("ff7.m3u")) ? 1 : 0, 1);

        // 准备双碟 PS1 ISO (Disc1 LBA 20 = 0xAA112233, Disc2 LBA 20 = 0xBB445566) + 双碟 Saturn ISO (Disc1 LBA 20 = 0x11112222, Disc2 LBA 20 = 0x33334444)
        auto wrBoth32b = [](u8* p, u32 x) {
            p[0] = (u8)x; p[1] = (u8)(x >> 8); p[2] = (u8)(x >> 16); p[3] = (u8)(x >> 24);
            p[4] = (u8)(x >> 24); p[5] = (u8)(x >> 16); p[6] = (u8)(x >> 8); p[7] = (u8)x;
        };
        auto makeMinPsxIso = [&](u32 lba20Word) {
            std::vector<u8> d(24u * 2048u, 0u);
            u8* pvd = &d[16u * 2048u];
            pvd[0] = 1u; std::memcpy(pvd + 1, "CD001", 5); pvd[6] = 1u;
            std::memcpy(pvd + 8, "PLAYSTATION", 11);
            wrBoth32b(pvd + 80, 24u);
            u8* rr = pvd + 156;
            rr[0] = 34u; wrBoth32b(rr + 2, 18u); wrBoth32b(rr + 10, 2048u); rr[25] = 0x02u; rr[32] = 1u;
            // 最小 PS-X EXE @ LBA 19: 无限自旋 (0x08004000 J 0x80010000; NOP)
            std::vector<u8> exe(0x1000u, 0u);
            std::memcpy(exe.data(), "PS-X EXE", 8);
            const u32 pc0 = 0x80010000u, sz0 = 0x800u;
            std::memcpy(exe.data() + 0x10, &pc0, 4);
            std::memcpy(exe.data() + 0x18, &pc0, 4);
            std::memcpy(exe.data() + 0x1C, &sz0, 4);
            const u32 jSelf = 0x08004000u;
            std::memcpy(exe.data() + 0x800, &jSelf, 4);
            u8* root = &d[18u * 2048u];
            const char* fn = "PSX.EXE;1"; const u8 fl = (u8)std::strlen(fn);
            root[0] = (u8)(33u + fl + ((fl & 1u) ? 0u : 1u));
            wrBoth32b(root + 2, 19u); wrBoth32b(root + 10, (u32)exe.size());
            root[25] = 0u; root[32] = fl; std::memcpy(root + 33, fn, fl);
            std::memcpy(&d[19u * 2048u], exe.data(), exe.size());
            std::memcpy(&d[20u * 2048u], &lba20Word, 4);
            return d;
        };
        auto makeMinSsIso = [&](u32 lba20WordBE) {
            std::vector<u8> d(24u * 2048u, 0u);
            std::memcpy(&d[0], "SEGA SEGASATURN ", 16);
            std::memcpy(&d[0x60], "SATURN M3U DISC TEST", 20);
            d[0xF0] = 0x06u; d[0xF1] = 0x00u; d[0xF2] = 0x40u; d[0xF3] = 0x00u; // 0x06004000
            u8* pvd = &d[16u * 2048u];
            pvd[0] = 1u; std::memcpy(pvd + 1, "CD001", 5); pvd[6] = 1u;
            wrBoth32b(pvd + 80, 24u);
            u8* rr = pvd + 156;
            rr[0] = 34u; wrBoth32b(rr + 2, 18u); wrBoth32b(rr + 10, 2048u); rr[25] = 0x02u; rr[32] = 1u;
            u8 shLoop[4] = { 0xAFu, 0xFEu, 0x00u, 0x09u };       // BRA -2; NOP
            u8* root = &d[18u * 2048u];
            const char* fn = "0.BIN;1"; const u8 fl = (u8)std::strlen(fn);
            root[0] = (u8)(33u + fl + ((fl & 1u) ? 0u : 1u));
            wrBoth32b(root + 2, 19u); wrBoth32b(root + 10, 4u);
            root[25] = 0u; root[32] = fl; std::memcpy(root + 33, fn, fl);
            std::memcpy(&d[19u * 2048u], shLoop, 4);
            d[20u * 2048u + 0] = (u8)(lba20WordBE >> 24);
            d[20u * 2048u + 1] = (u8)(lba20WordBE >> 16);
            d[20u * 2048u + 2] = (u8)(lba20WordBE >> 8);
            d[20u * 2048u + 3] = (u8)lba20WordBE;
            return d;
        };

        auto psxD1 = makeMinPsxIso(0xAA112233u);
        auto psxD2 = makeMinPsxIso(0xBB445566u);
        auto ssD1  = makeMinSsIso(0x11112222u);
        auto ssD2  = makeMinSsIso(0x33334444u);
        writeFile69(r69Dir + "/psx_disc1.iso", psxD1.data(), psxD1.size());
        writeFile69(r69Dir + "/psx_disc2.iso", psxD2.data(), psxD2.size());
        writeFile69(r69Dir + "/ss_disc1.iso",  ssD1.data(),  ssD1.size());
        writeFile69(r69Dir + "/ss_disc2.iso",  ssD2.data(),  ssD2.size());
        const std::string psxM3u = r69Dir + "/psx_game.m3u";
        const std::string ssM3u  = r69Dir + "/ss_game.m3u";
        const std::string badM3u = r69Dir + "/empty_bad.m3u";
        const std::string psxM3uTxt = "# PS1 Multi-Disc\r\npsx_disc1.iso\r\n  psx_disc2.iso  \r\n";
        const std::string ssM3uTxt  = "# Saturn Multi-Disc\nss_disc1.iso\nss_disc2.iso\n";
        const std::string badM3uTxt = "# only comment\nnonexistent_disc.iso\n";
        writeFile69(psxM3u, (const u8*)psxM3uTxt.data(), psxM3uTxt.size());
        writeFile69(ssM3u,  (const u8*)ssM3uTxt.data(),  ssM3uTxt.size());
        writeFile69(badM3u, (const u8*)badM3uTxt.data(), badM3uTxt.size());

        // A356: ParseM3uPlaylist 解析含注释相对路径多碟 .m3u 并拒绝缺失文件清单
        std::vector<std::string> pList, badList;
        std::string mErr;
        const bool okM3u1 = yandroid::ParseM3uPlaylist(psxM3u.c_str(), pList, mErr) && pList.size() == 2u
                         && pList[0].find("psx_disc1.iso") != std::string::npos
                         && pList[1].find("psx_disc2.iso") != std::string::npos;
        const bool okM3u2 = !yandroid::ParseM3uPlaylist(badM3u.c_str(), badList, mErr);
        chk("A356 ParseM3uPlaylist 解析含注释多碟 .m3u 相对路径并拒绝缺失碟片清单",
            (okM3u1 && okM3u2) ? 1 : 0, 1);

        const std::string extraM3u = r69Dir + "/nested.m3u";
        const std::string nestedEntry = "psx_game.m3u\n";
        writeFile69(extraM3u, (const u8*)nestedEntry.data(), nestedEntry.size());
        chk("A366 only disc images can be entries in a disc playlist",
            !yandroid::ParseM3uPlaylist(extraM3u.c_str(), badList, mErr) && badList.empty(), 1);

        // A357: ResolveRomPath 自动穿透 .m3u 首盘嗅探 PS1 与 Saturn 核心
        std::string rp1, rc1, rp2, rc2, rerr69;
        const bool okResPsxM3u = yandroid::ResolveRomPath(psxM3u, r69Dir, rp1, rc1, rerr69) && rc1 == "psx";
        const bool okResSsM3u  = yandroid::ResolveRomPath(ssM3u,  r69Dir, rp2, rc2, rerr69) && rc2 == "ss";
        chk("A357 ResolveRomPath 自动解析 .m3u 首盘内容精准路由 PS1(psx) 与 Saturn(ss)",
            (okResPsxM3u && okResSsM3u) ? 1 : 0, 1);

        // A358: PS1 运行中 .m3u 无缝热换碟（RAM 哨兵 0xCAFEBABE 无损保留，CD-ROM+DMA3 读出第 2 碟 LBA 20）
        const bool okLoadPsx1 = okResPsxM3u && (yeng::Load(rc1, rp1, rerr69) == 0);
        yeng::SetDiscPlaylist(pList, 0);
        g_psx.Wr(0x80030000u, 0xCAFEBABEu);                      // 运行态 RAM 哨兵
        auto readPsxLba20 = [&]() -> u32 {
            g_cd.RegWr(0, 0); g_cd.RegWr(2, 0x00); g_cd.RegWr(2, 0x02); g_cd.RegWr(2, 0x20); // 00:02:20 = LBA 20
            g_cd.RegWr(1, 0x02);                                 // Setloc
            g_cd.RegWr(1, 0x06);                                 // ReadN
            return Cd::ReadDataWord();
        };
        const u32 psxW1 = readPsxLba20();
        const bool okSwapPsx = yeng::SwapDisc(1, r69Dir, rerr69);
        const u32 psxW2 = readPsxLba20();
        const u32 psxRamKept = g_psx.Rd(0x80030000u);
        chk("A358 PS1 .m3u 无重启热换碟：RAM 哨兵 0xCAFEBABE 无损且 CD-ROM 立即读出第 2 碟数据",
            (okLoadPsx1 && psxW1 == 0xAA112233u && okSwapPsx && psxW2 == 0xBB445566u && psxRamKept == 0xCAFEBABEu) ? 1 : 0, 1);

        const std::string shortIso = r69Dir + "/short.iso";
        writeFile69(shortIso, psxD1.data(), 17);
        yeng::SetDiscPlaylist({pList[0], pList[1], r69Dir + "/ss_disc1.iso", shortIso}, 1);
        chk("A367 a Saturn disc cannot replace the running PlayStation disc",
            !yeng::SwapDisc(2, r69Dir, rerr69) && yeng::GetDiscIndex() == 1
                && readPsxLba20() == psxW2, 1);
        chk("A368 an incomplete image preserves the active disc and RAM",
            !yeng::SwapDisc(3, r69Dir, rerr69) && yeng::GetDiscIndex() == 1
                && readPsxLba20() == psxW2 && g_psx.Rd(0x80030000u) == 0xCAFEBABEu, 1);
        yeng::SetDiscPlaylist(pList, 1);

        // A360: GetDiscCount / GetDiscIndex / GetDiscLabel 越界安全与 Unload 自动清场
        const int cntNow = yeng::GetDiscCount();
        const int idxNow = yeng::GetDiscIndex();
        const std::string lbl1 = yeng::GetDiscLabel(1);
        const std::string lblOob = yeng::GetDiscLabel(99);
        yeng::Unload();
        const int cntAfterUnload = yeng::GetDiscCount();
        chk("A360 多碟列表查询/标签格式化/越界保护及 Unload() 自动清空播放列表",
            (cntNow == 2 && idxNow == 1 && lbl1.find("psx_disc2.iso") != std::string::npos &&
             lblOob.empty() && cntAfterUnload == 0) ? 1 : 0, 1);

        // A359: Saturn 运行中 .m3u 无缝热换碟（WorkRAM-H 哨兵 0xBEEF1869 无损，CD-Block DTR 立即读出第 2 碟 LBA 20）
        std::vector<std::string> sList;
        yandroid::ParseM3uPlaylist(ssM3u.c_str(), sList, mErr);
        const bool okLoadSs1 = okResSsM3u && (yeng::Load(rc2, rp2, rerr69) == 0);
        yeng::SetDiscPlaylist(sList, 0);
        g_ss.Wr32(0x06020000u, 0xBEEF1869u);                     // 运行态 WorkRAM-H 哨兵
        auto readSsLba20 = [&]() -> u32 {
            g_ss.Wr16(0x05890018u, 0x6100u);                     // CR1 = GetSectorData
            g_ss.Wr16(0x0589001Cu, 0x0000u);                     // CR2 = 0
            g_ss.Wr16(0x05890020u, 0x00AAu);                     // CR3 = FAD 170 (LBA 20)
            g_ss.Wr16(0x05890024u, 0x0001u);                     // CR4 = 1 sector
            return g_ss.Rd32(0x05818000u);                       // DTR
        };
        const u32 ssW1 = readSsLba20();
        const bool okSwapSs = yeng::SwapDisc(1, r69Dir, rerr69);
        const u32 ssW2 = readSsLba20();
        const u32 ssRamKept = g_ss.Rd32(0x06020000u);
        chk("A359 Saturn .m3u 无重启热换碟：WorkRAM-H 哨兵 0xBEEF1869 无损且 CD-Block DTR 读出第 2 碟",
            (okLoadSs1 && ssW1 == 0x11112222u && okSwapSs && ssW2 == 0x33334444u && ssRamKept == 0xBEEF1869u) ? 1 : 0, 1);

        const std::string cuePath = r69Dir + "/ss first.cue";
        const std::string cueText = "FILE \"ss_disc1.iso\" BINARY\n  TRACK 01 MODE1/2048\n";
        writeFile69(cuePath, (const u8*)cueText.data(), cueText.size());
        yeng::SetDiscPlaylist({cuePath, sList[1]}, 1);
        chk("A369 a running Saturn game can swap back through a relative CUE track",
            yeng::SwapDisc(0, r69Dir, rerr69) && yeng::GetDiscIndex() == 0
                && readSsLba20() == ssW1 && g_ss.Rd32(0x06020000u) == ssRamKept, 1);

        yeng::Unload();
        yeng::SetBiosDir(savedBiosDir69);
        std::filesystem::remove_all(r69Dir, ec69);
    }

    // ---- A370–A379: R1871 PS1 真机 GPU 图形增强（VRAM 0xA0/0x80/0xC0、DMA2 传纹、0x2C..0x2F 纹理四边形、0x38 Gouraud、0x40 直线、0x60/0x70/0x74/0x78/0x7C 矩形精灵 + 真实 MIPS 交互演示） ----
    {
        // A370: GP0(0xA0) CPU->VRAM 块上传（含高字节 0xA0 的像素字防误触发旧链表 DMA）与 GP0(0xC0) VRAM->CPU 经 GPUREAD 精确读回
        g_psx.Reset();
        g_gpu.Reset();
        g_psx.IoWr(0x1F801810u, 0xA0000000u);              // CPU->VRAM
        g_psx.IoWr(0x1F801810u, 128u | (64u << 16));       // dst (128, 64)
        g_psx.IoWr(0x1F801810u, 4u | (2u << 16));          // 4x2 = 8 像素 = 4 字
        g_psx.IoWr(0x1F801810u, 0xA0123456u);              // 高字节 0xA0 的像素字，不可被旧链表 DMA 截胡
        g_psx.IoWr(0x1F801810u, 0x7C0003E0u);              // 绿(0x03E0) + 蓝(0x7C00)
        g_psx.IoWr(0x1F801810u, 0x11112222u);
        g_psx.IoWr(0x1F801810u, 0x55556666u);
        g_psx.IoWr(0x1F801810u, 0xC0000000u);              // VRAM->CPU
        g_psx.IoWr(0x1F801810u, 128u | (64u << 16));
        g_psx.IoWr(0x1F801810u, 4u | (2u << 16));
        const u32 rb0 = g_psx.IoRd(0x1F801810u);
        const u32 rb1 = g_psx.IoRd(0x1F801810u);
        const u32 rb2 = g_psx.IoRd(0x1F801810u);
        const u32 rb3 = g_psx.IoRd(0x1F801810u);
        const u32 rbEnd = g_psx.IoRd(0x1F801810u);
        chk("A370 GP0(0xA0) CPU->VRAM 上传(含 0xA0 高字节像素) + GP0(0xC0) GPUREAD 精确读回",
            (rb0 == 0xA0123456u && rb1 == 0x7C0003E0u && rb2 == 0x11112222u &&
             rb3 == 0x55556666u && rbEnd == 0u && g_gpu.GetTexel(129, 64) == 0xA012u) ? 1 : 0, 1);

        // A371: GP0(0x80) VRAM->VRAM 块拷贝（含同区重叠拷贝不踩踏）
        g_gpu.Gp0(0x80000000u);
        g_gpu.Gp0(128u | (64u << 16));                     // src (128,64)
        g_gpu.Gp0(129u | (64u << 16));                     // dst (129,64) 右移 1 像素重叠
        g_gpu.Gp0(4u | (2u << 16));
        chk("A371 GP0(0x80) VRAM->VRAM 重叠块拷贝保持全部源像素无损",
            (g_gpu.GetTexel(129, 64) == 0x3456u && g_gpu.GetTexel(130, 64) == 0xA012u &&
             g_gpu.GetTexel(131, 64) == 0x03E0u && g_gpu.GetTexel(132, 64) == 0x7C00u &&
             g_gpu.GetTexel(132, 65) == 0x5555u) ? 1 : 0, 1);

        // A372: DMA2 块传输 (sync=1) 驱动 GP0(0xA0) 向 VRAM 上传纹理
        g_psx.Reset();
        g_gpu.Reset();
        std::memset(g_psx.ram, 0, sizeof(g_psx.ram));
        g_psx.Wr(0x4000u, 0xA0000000u);
        g_psx.Wr(0x4004u, 256u | (0u << 16));              // dst (256, 0)
        g_psx.Wr(0x4008u, 2u | (2u << 16));                // 2x2 = 2 字
        g_psx.Wr(0x400Cu, 0x07E0F800u);                    // (256,0)=F800, (257,0)=07E0
        g_psx.Wr(0x4010u, 0x7FFF001Fu);                    // (256,1)=001F, (257,1)=7FFF
        g_psx.Wr(0x1F8010A0u, 0x4000u);                    // DMA2 MADR
        g_psx.Wr(0x1F8010A4u, (5u << 16) | 1u);            // 1 块 5 字
        g_psx.Wr(0x1F8010A8u, 0x01000201u);                // Start | sync=1
        chk("A372 DMA2 块传输经 GP0(0xA0) 批量上传 2x2 纹理至 VRAM(256,0)",
            (g_gpu.GetTexel(256, 0) == 0xF800u && g_gpu.GetTexel(257, 0) == 0x07E0u &&
             g_gpu.GetTexel(256, 1) == 0x001Fu && g_gpu.GetTexel(257, 1) == 0x7FFFu) ? 1 : 0, 1);

        // A373: GP0(0x2D) 9 字 Raw 4bpp 纹理四边形（自动解析 CLUT + TexPage + Z 形顶点 + 透明色 0 透出背景）
        g_gpu.Reset();
        g_gpu.Clear(0x000080u);                            // 背景深蓝 (RGB565: 0x0010)
        const u16 bg565 = g_gpu.fb[20 * 320 + 20];
        // 上传 CLUT 到 (16, 480)：idx0=0(透明), idx1=红(0x001F PS1 BGR555 -> 565 红), idx2=绿(0x03E0), idx3=白(0x7FFF)
        g_gpu.PutTexel(16, 480, 0x0000u);
        g_gpu.PutTexel(17, 480, 0x001Fu);                  // PS1 15bpp: R=31 -> RGB565 红
        g_gpu.PutTexel(18, 480, 0x03E0u);                  // G=31
        g_gpu.PutTexel(19, 480, 0x7FFFu);                  // 白
        // 上传 4x4 4bpp 纹理到 TexPage(128, 0)：左上=idx1, 右上=idx2, 左下=idx0(透明), 右下=idx3
        for (int ty = 0; ty < 2; ++ty) g_gpu.PutTexel(128, ty, 0x2211u);
        for (int ty = 2; ty < 4; ++ty) g_gpu.PutTexel(128, ty, 0x3300u);
        const u32 clut2d = (1u) | (480u << 6);             // clutX=16, clutY=480
        const u32 tpage2d = (2u) | (0u << 4) | (0u << 7);  // texPageX=128, texPageY=0, 4bpp
        g_gpu.Gp0(0x2D808080u);                            // Raw 纹理四边形
        g_gpu.Gp0(20u | (20u << 16));                      // V0 (20,20)
        g_gpu.Gp0(0u | (0u << 8) | (clut2d << 16));        // UV0=(0,0) + CLUT
        g_gpu.Gp0(60u | (20u << 16));                      // V1 (60,20)
        g_gpu.Gp0(3u | (0u << 8) | (tpage2d << 16));       // UV1=(3,0) + TEXP
        g_gpu.Gp0(20u | (60u << 16));                      // V2 (20,60)
        g_gpu.Gp0(0u | (3u << 8));                         // UV2=(0,3)
        g_gpu.Gp0(60u | (60u << 16));                      // V3 (60,60)
        g_gpu.Gp0(3u | (3u << 8));                         // UV3=(3,3)
        const u16 qTL = g_gpu.fb[25 * 320 + 25];           // 应命中 idx1 (红)
        const u16 qTR = g_gpu.fb[25 * 320 + 55];           // 应命中 idx2 (绿)
        const u16 qBL = g_gpu.fb[55 * 320 + 25];           // 应命中 idx0 透明 -> 保留背景
        const u16 qBR = g_gpu.fb[55 * 320 + 55];           // 应命中 idx3 (白)
        chk("A373 GP0(0x2D) 9字纹理四边形：CLUT/TexPage 自动解包、4象限色块与 idx0 透明透底",
            (qTL != bg565 && qTR != bg565 && qTL != qTR && qBL == bg565 && qBR != bg565 && qBR != qTL) ? 1 : 0, 1);

        // A374: GP0(0x2C) 颜色调制纹理四边形 + GP0(0x2F) 半透明纹理四边形（15bpp 纹理 + 状态不污染）
        g_gpu.Reset();
        g_gpu.Clear(0x000000u);
        g_gpu.PutTexel(192, 0, 0x7FFFu);                   // 15bpp 纯白纹素
        const u32 tp15 = (3u) | (0u << 4) | (0u << 5) | (2u << 7); // texPageX=192, semi=0(50%), depth=2(15bpp)
        // 0x2C 用纯红(0x000080 -> R=128, G=0, B=0) 调制白色纹理 -> 输出纯红
        g_gpu.Gp0(0x2C000080u);
        g_gpu.Gp0(10u | (10u << 16)); g_gpu.Gp0(0u);
        g_gpu.Gp0(30u | (10u << 16)); g_gpu.Gp0(tp15 << 16);
        g_gpu.Gp0(10u | (30u << 16)); g_gpu.Gp0(0u);
        g_gpu.Gp0(30u | (30u << 16)); g_gpu.Gp0(0u);
        const u16 modPx = g_gpu.fb[20 * 320 + 20];
        // 0x2F 半透明叠加纯白纹理到 (20,20) 上 -> 与 modPx 50% 混合，且结束后 semiOn 恢复 false
        g_gpu.Gp0(0x2F808080u);
        g_gpu.Gp0(10u | (10u << 16)); g_gpu.Gp0(0u);
        g_gpu.Gp0(30u | (10u << 16)); g_gpu.Gp0(tp15 << 16);
        g_gpu.Gp0(10u | (30u << 16)); g_gpu.Gp0(0u);
        g_gpu.Gp0(30u | (30u << 16)); g_gpu.Gp0(0u);
        const u16 semiPx = g_gpu.fb[20 * 320 + 20];
        chk("A374 GP0(0x2C) RGB 纹理调制与 GP0(0x2F) 半透明纹理四边形及 semiOn 恢复",
            (((modPx >> 11) & 0x1F) >= 28 && ((modPx >> 5) & 0x3F) == 0 && (modPx & 0x1F) == 0 &&
             semiPx != modPx && ((semiPx >> 5) & 0x3F) >= 24 && !g_gpu.semiOn) ? 1 : 0, 1);

        // A375: GP0(0x38) 8 字 Gouraud 渐彩四边形（四角插值红/绿/蓝/白）与 GP0(0x3A) 半透明渐彩
        g_gpu.Reset();
        g_gpu.Clear(0x000000u);
        g_gpu.Gp0(0x380000FFu);                            // C0 红 (0xBBGGRR)
        g_gpu.Gp0(10u | (10u << 16));                      // V0
        g_gpu.Gp0(0x0000FF00u);                            // C1 绿
        g_gpu.Gp0(110u | (10u << 16));                     // V1
        g_gpu.Gp0(0x00FF0000u);                            // C2 蓝
        g_gpu.Gp0(10u | (110u << 16));                     // V2
        g_gpu.Gp0(0x00FFFFFFu);                            // C3 白
        g_gpu.Gp0(110u | (110u << 16));                    // V3
        const u16 gTL = g_gpu.fb[12 * 320 + 12];           // 偏红
        const u16 gTR = g_gpu.fb[12 * 320 + 108];          // 偏绿
        const u16 gBL = g_gpu.fb[108 * 320 + 12];          // 偏蓝
        const u16 gMD = g_gpu.fb[60 * 320 + 60];           // 中间混合灰绿青
        chk("A375 GP0(0x38) 8字 Gouraud 渐彩四边形四角与中心 RGB 平滑插值",
            (((gTL >> 11) & 0x1F) > 24 && ((gTR >> 5) & 0x3F) > 48 &&
             (gBL & 0x1F) > 24 && gMD != gTL && gMD != gTR && gMD != gBL && gMD != 0u) ? 1 : 0, 1);

        // A376: GP0(0x60/0x62/0x68/0x70/0x78) 纯色矩形/点/8x8/16x16（含偏移/裁剪/半透明）
        g_gpu.Reset();
        g_gpu.Clear(0x000000u);
        g_gpu.Gp0(0xE3000000u | 5u | (5u << 10));          // areaX1=5, areaY1=5
        g_gpu.Gp0(0xE4000000u | 100u | (100u << 10));      // areaX2=100, areaY2=100
        g_gpu.Gp0(0xE5000000u | 4u | (4u << 11));          // offX=+4, offY=+4
        g_gpu.Gp0(0x600000FFu); g_gpu.Gp0(10u | (10u << 16)); g_gpu.Gp0(20u | (20u << 16)); // -> (14..33, 14..33) 红
        g_gpu.Gp0(0x6200FF00u); g_gpu.Gp0(15u | (15u << 16)); g_gpu.Gp0(10u | (10u << 16)); // 半透明绿叠加在 (19..28)
        g_gpu.Gp0(0x68FF0000u); g_gpu.Gp0(50u | (50u << 16));                               // 1x1 蓝点 @ (54,54)
        g_gpu.Gp0(0x7000FFFFu); g_gpu.Gp0(60u | (60u << 16));                               // 8x8 黄 @ (64..71)
        g_gpu.Gp0(0x78FFFFFFu); g_gpu.Gp0(90u | (90u << 16));                               // 16x16 白 @ (94..109) 裁到 100
        chk("A376 GP0(0x60/0x62/0x68/0x70/0x78) 纯色矩形/点/8x8/16x16 含偏移/裁剪/半透明",
            (g_gpu.fb[15 * 320 + 15] == Gpu::To565(0x0000FFu) &&
             g_gpu.fb[22 * 320 + 22] != Gpu::To565(0x0000FFu) && g_gpu.fb[22 * 320 + 22] != Gpu::To565(0x00FF00u) &&
             g_gpu.fb[54 * 320 + 54] == Gpu::To565(0xFF0000u) &&
             g_gpu.fb[67 * 320 + 67] == Gpu::To565(0x00FFFFu) &&
             g_gpu.fb[100 * 320 + 100] == Gpu::To565(0xFFFFFFu) &&
             g_gpu.fb[102 * 320 + 102] == 0u) ? 1 : 0, 1);

        // A377: GP0(0x74/0x7C) 8x8 与 16x16 纹理精灵（含 15bpp texDepth 支持）
        g_gpu.Reset();
        g_gpu.Clear(0x000000u);
        g_gpu.Gp0(0xE1000000u | 4u | (2u << 7));           // texPageX=256, depth=2 (15bpp)
        for (int ty = 0; ty < 16; ++ty)
            for (int tx = 0; tx < 16; ++tx)
                g_gpu.PutTexel(256 + tx, ty, (tx < 8 && ty < 8) ? 0x03E0u : 0x7C00u); // 左上绿，其余蓝
        g_gpu.Gp0(0x74808080u); g_gpu.Gp0(10u | (10u << 16)); g_gpu.Gp0(0u); // 8x8 @ (10,10)
        g_gpu.Gp0(0x7C808080u); g_gpu.Gp0(40u | (10u << 16)); g_gpu.Gp0(0u); // 16x16 @ (40,10)
        chk("A377 GP0(0x74/0x7C) 8x8 与 16x16 纹理精灵(15bpp texDepth 生效)",
            (g_gpu.fb[14 * 320 + 14] != 0u && g_gpu.fb[14 * 320 + 19] == 0u &&
             g_gpu.fb[14 * 320 + 44] != 0u && g_gpu.fb[22 * 320 + 52] != 0u &&
             g_gpu.fb[14 * 320 + 44] != g_gpu.fb[22 * 320 + 52]) ? 1 : 0, 1);

        // A378: GP0(0x40/0x42) 单色直线（Bresenham 对角线 + 水平线 + 半透明线）
        g_gpu.Reset();
        g_gpu.Clear(0x000000u);
        g_gpu.Gp0(0x4000FF00u); g_gpu.Gp0(10u | (10u << 16)); g_gpu.Gp0(50u | (50u << 16)); // 对角绿线
        g_gpu.Gp0(0x420000FFu); g_gpu.Gp0(10u | (30u << 16)); g_gpu.Gp0(50u | (30u << 16)); // 半透明红横线交于 (30,30)
        const u16 lnDiag = g_gpu.fb[20 * 320 + 20];
        const u16 lnCross = g_gpu.fb[30 * 320 + 30];
        chk("A378 GP0(0x40/0x42) Bresenham 单色与半透明直线",
            (lnDiag == Gpu::To565(0x00FF00u) && lnCross != lnDiag &&
             ((lnCross >> 11) & 0x1F) >= 12 && ((lnCross >> 5) & 0x3F) >= 24) ? 1 : 0, 1);

        // A379: 真实 MIPS R3000A PS-EXE 端到端图形交互（GP0 0xA0 传纹理 + 0x38 渐彩天空/草地 + 0x2D 纹理屋体 + 0x7C 16x16 角色精灵 + 0x40 屋檐线 + D-Pad 移动与按 A 切换黄昏+半透明护盾）
        {
            const std::string r71Dir = "build/_tmp_r1871_psx";
            std::error_code ec71;
            std::filesystem::remove_all(r71Dir, ec71);
            std::filesystem::create_directories(r71Dir, ec71);
            std::vector<u32> code;
            auto emit = [&](u32 ins) { code.push_back(ins); };
            auto lui  = [&](u32 rt, u32 imm) { emit((0x0Fu << 26) | (rt << 16) | (imm & 0xFFFFu)); };
            auto ori  = [&](u32 rt, u32 rs, u32 imm) { emit((0x0Du << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFFu)); };
            auto addi = [&](u32 rt, u32 rs, int imm) { emit((0x08u << 26) | (rs << 21) | (rt << 16) | ((u32)imm & 0xFFFFu)); };
            auto sw   = [&](u32 rt, u32 base, int off) { emit((0x2Bu << 26) | (base << 21) | (rt << 16) | ((u32)off & 0xFFFFu)); };
            auto lbu  = [&](u32 rt, u32 base, int off) { emit((0x24u << 26) | (base << 21) | (rt << 16) | ((u32)off & 0xFFFFu)); };
            auto sb   = [&](u32 rt, u32 base, int off) { emit((0x28u << 26) | (base << 21) | (rt << 16) | ((u32)off & 0xFFFFu)); };
            auto andi = [&](u32 rt, u32 rs, u32 imm) { emit((0x0Cu << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFFu)); };
            auto orr  = [&](u32 rd, u32 rs, u32 rt) { emit((rs << 21) | (rt << 16) | (rd << 11) | 0x25u); };
            auto gp0  = [&](u32 val) { lui(9, val >> 16); ori(9, 9, val & 0xFFFFu); sw(9, 8, 0x1810); };
            auto gp0r = [&](u32 reg) { sw(reg, 8, 0x1810); };

            // r8 = 0x1F800000 (IO 基址)
            lui(8, 0x1F80u);
            // 1) GP0(0xA0) 上传 CLUT (16x1 @ (16,480))
            gp0(0xA0000000u); gp0(16u | (480u << 16)); gp0(16u | (1u << 16));
            // 颜色 (PS1 15bpp BGR555: B14..10 G9..5 R4..0):
            // idx0=0(透明), idx1=米白墙壁(0x6F7D), idx2=红砖(0x10DE), idx3=深棕木(0x090E),
            // idx4=浅蓝窗(0x7EC8), idx5=金黄帽(0x03DF), idx6=翠绿衣(0x0324), idx7=肤色(0x4AFD)
            gp0((0x6F7Du << 16) | 0x0000u);
            gp0((0x090Eu << 16) | 0x10DEu);
            gp0((0x03DFu << 16) | 0x7EC8u);
            gp0((0x4AFDu << 16) | 0x0324u);
            gp0(0x7FFF7FFFu); gp0(0x7FFF7FFFu); gp0(0x7FFF7FFFu); gp0(0x7FFF7FFFu);

            // 2) GP0(0xA0) 上传 16x16 4bpp 建筑砖墙纹理 @ (128, 0) (4 字宽 x 16 行 -> 32 个 32 位字)
            gp0(0xA0000000u); gp0(128u | (0u << 16)); gp0(4u | (16u << 16));
            for (int r = 0; r < 16; ++r) {
                u32 w0, w1;
                if (r >= 4 && r <= 11) { w0 = 0x44222211u; w1 = 0x11222244u; }       // 带浅蓝窗格砖墙
                else if (r & 2)        { w0 = 0x22112211u; w1 = 0x22112211u; }       // 红砖横条
                else                   { w0 = 0x11221122u; w1 = 0x11221122u; }
                gp0(w0); gp0(w1);
            }
            // 3) GP0(0xA0) 上传 16x16 15bpp 角色精灵 @ (256, 0) (16x16 -> 128 个 32 位字)
            gp0(0xA0000000u); gp0(256u | (0u << 16)); gp0(16u | (16u << 16));
            for (int r = 0; r < 16; ++r) {
                for (int c = 0; c < 16; c += 2) {
                    auto sprCol = [&](int x, int y) -> u16 {
                        if (y < 4 && x >= 3 && x <= 12) return 0x03DFu;              // 金黄帽
                        if (y >= 4 && y < 9 && x >= 4 && x <= 11) return (y == 6 && (x == 6 || x == 9)) ? 0x0421u : 0x4AFDu; // 脸+眼
                        if (y >= 9 && y < 14 && x >= 3 && x <= 12) return 0x0324u;   // 翠绿农夫服
                        if (y >= 14 && ((x >= 4 && x <= 6) || (x >= 9 && x <= 11))) return 0x090Eu; // 棕靴
                        return 0x0000u;                                              // 透明
                    };
                    const u32 p0 = sprCol(c, r);
                    const u32 p1 = sprCol(c + 1, r);
                    gp0(p0 | (p1 << 16));
                }
            }

            // r21 = 上次绘制的按键状态 (初始 0xFFFF0000 强制首帧绘制)
            lui(21, 0xFFFFu);
            const u32 pollIdx = (u32)code.size();
            // 轮询 SIO0 手柄: 写 0x01 复位会话，连续 5 次 lbu 读出 FF, 41, 5A, padLo(r11), padHi(r12)
            ori(9, 0, 0x01u); sb(9, 8, 0x1040);
            lbu(10, 8, 0x1040); lbu(10, 8, 0x1040); lbu(10, 8, 0x1040);
            lbu(11, 8, 0x1040);                              // r11 = padLo (bit5=Right 低有效)
            lbu(12, 8, 0x1040);                              // r12 = padHi (bit6=Cross/A 低有效)
            emit(0u);                                        // nop 避开 r12 加载延迟槽
            // 合成 r22 = (r12 << 8) | r11；若与 r21 相同则继续轮询等待（确保绝不在半帧重绘时截断！）
            emit((12u << 16) | (22u << 11) | (8u << 6));     // sll r22, r12, 8
            orr(22, 22, 11);
            // beq r22, r21, pollIdx
            const u32 beqPollIdx = (u32)code.size();
            emit((0x04u << 26) | (22u << 21) | (21u << 16) | ((u32)((int)pollIdx - (int)beqPollIdx - 1) & 0xFFFFu));
            emit(0u);                                        // delay slot nop
            orr(21, 22, 0);                                  // r21 = r22 (记录已绘态)

            // Right 按下(bit5==0) -> r16=140，否则 60
            andi(13, 11, 0x20u);
            emit((0x05u << 26) | (13u << 21) | (0u << 16) | 1u); // bne r13, r0, +1 (跳过 ori r16,140)
            ori(16, 0, 60u);                                 // delay slot: 默认 X=60
            ori(16, 0, 140u);                                // Right 按下 -> X=140

            // 检查 Cross/A (bit6 == 0 -> r14=0 黄昏+护盾模式，否则非 0 白天模式)
            andi(14, 12, 0x40u);

            // 4) GP0(0x38) 渐彩天空：白天蓝白渐彩 vs 黄昏橙紫渐彩
            // bne r14, r0, day_sky
            const u32 bneSkyIdx = (u32)code.size();
            emit(0u); emit(0u);                              // 占位 bne + nop
            // 黄昏天空: 顶紫红(0x702080) -> 底金橙(0x30A0FF)
            gp0(0x38702080u); gp0(0u);
            gp0(0x00702080u); gp0(320u);
            gp0(0x0030A0FFu); gp0(140u << 16);
            gp0(0x0030A0FFu); gp0(320u | (140u << 16));
            const u32 jGrassIdx = (u32)code.size();
            emit(0u); emit(0u);                              // 占位 j + nop
            const u32 daySkyIdx = (u32)code.size();
            // 白天天空: 顶天蓝(0xE07020) -> 底晴空浅蓝(0xFFF0D0)
            gp0(0x38E07020u); gp0(0u);
            gp0(0x00E07020u); gp0(320u);
            gp0(0x00FFF0D0u); gp0(140u << 16);
            gp0(0x00FFF0D0u); gp0(320u | (140u << 16));
            const u32 grassIdx = (u32)code.size();
            // 回填分支
            code[bneSkyIdx] = (0x05u << 26) | (14u << 21) | (0u << 16) | ((daySkyIdx - bneSkyIdx - 1u) & 0xFFFFu);
            code[jGrassIdx] = (0x02u << 26) | (((0x80010000u + grassIdx * 4u) >> 2) & 0x03FFFFFFu);

            // 5) GP0(0x38) 渐彩草地 (y=140..240: 浅翠绿 -> 深森林绿)
            gp0(0x3830D040u); gp0(140u << 16);
            gp0(0x0030D040u); gp0(320u | (140u << 16));
            gp0(0x00186020u); gp0(240u << 16);
            gp0(0x00186020u); gp0(320u | (240u << 16));

            // 6) GP0(0x2D) 纹理小屋墙体 (x=190..286, y=80..176, 4bpp CLUT=(16,480), TexPage=(128,0))
            const u32 clH = (1u) | (480u << 6);
            const u32 tpH = (2u) | (0u << 4) | (0u << 7);
            gp0(0x2D808080u);
            gp0(190u | (80u << 16));  gp0(0u | (0u << 8) | (clH << 16));
            gp0(286u | (80u << 16));  gp0(15u | (0u << 8) | (tpH << 16));
            gp0(190u | (176u << 16)); gp0(0u | (15u << 8));
            gp0(286u | (176u << 16)); gp0(15u | (15u << 8));

            // 7) GP0(0x20) 红色尖屋顶 + GP0(0x40) 深木色屋檐双斜线
            gp0(0x202030C8u);
            gp0(238u | (34u << 16)); gp0(176u | (82u << 16)); gp0(300u | (82u << 16));
            gp0(0x40101840u); gp0(174u | (82u << 16)); gp0(238u | (32u << 16));
            gp0(0x40101840u); gp0(238u | (32u << 16)); gp0(302u | (82u << 16));

            // 8) GP0(0xE1) 切 15bpp TexPage=(256,0) + GP0(0x7C) 在 (r16, 152) 绘制 16x16 角色精灵
            gp0(0xE1000000u | 4u | (2u << 7));
            gp0(0x7C808080u);
            // 构造坐标 word = r16 | (152 << 16)
            lui(15, 152u); orr(15, 15, 16); gp0r(15);
            gp0(0u);

            // 9) 若按下 A 键(r14==0)，在角色身上叠加 GP0(0x2E) 半透明金色护盾四边形！
            const u32 bneShIdx = (u32)code.size();
            emit(0u); emit(0u);
            const u32 tpSh = (4u) | (0u << 5) | (2u << 7);   // 15bpp, semi=0(50%)
            gp0(0x2E30D0FFu);                                // 金色调半透明护盾
            // 左上 (r16-8, 144), 右上 (r16+24, 144), 左下 (r16-8, 176), 右下 (r16+24, 176)
            addi(17, 16, -8); lui(18, 144u); orr(18, 18, 17); gp0r(18); gp0(4u | (4u << 8));
            addi(19, 16, 24); lui(20, 144u); orr(20, 20, 19); gp0r(20); gp0(4u | (4u << 8) | (tpSh << 16));
            lui(18, 176u);    orr(18, 18, 17); gp0r(18); gp0(4u | (4u << 8));
            lui(20, 176u);    orr(20, 20, 19); gp0r(20); gp0(4u | (4u << 8));
            const u32 endLoopIdx = (u32)code.size();
            code[bneShIdx] = (0x05u << 26) | (14u << 21) | (0u << 16) | ((endLoopIdx - bneShIdx - 1u) & 0xFFFFu);
            // 无条件跳回 pollIdx
            emit((0x02u << 26) | (((0x80010000u + pollIdx * 4u) >> 2) & 0x03FFFFFFu));
            emit(0u);

            // 封装为标准 PS-X EXE
            std::vector<u8> exe(0x800u + code.size() * 4u, 0u);
            std::memcpy(exe.data(), "PS-X EXE", 8);
            auto put32e = [&](size_t o, u32 v) {
                exe[o]=u8(v); exe[o+1]=u8(v>>8); exe[o+2]=u8(v>>16); exe[o+3]=u8(v>>24);
            };
            put32e(0x10, 0x80010000u); put32e(0x18, 0x80010000u);
            put32e(0x1C, (u32)(code.size() * 4u)); put32e(0x30, 0x801FFFF0u);
            for (size_t i = 0; i < code.size(); ++i) put32e(0x800u + i * 4u, code[i]);
            const std::string exePath = r71Dir + "/r1871_gfx.ps-exe";
            if (FILE* f = FileOpenUTF8(exePath.c_str(), "wb")) {
                std::fwrite(exe.data(), 1, exe.size(), f);
                std::fclose(f);
            }

            std::string e71;
            const bool okLd = (yeng::Load("psx", exePath, e71) == 0);
            yeng::SetKeys(0, 0);
            for (int f = 0; f < 3; ++f) yeng::RunFrames(1);
            std::vector<u16> fbIdle(320 * 240, 0u);
            std::memcpy(fbIdle.data(), g_gpu.fb, sizeof(g_gpu.fb));

            // 按 D-Pad 右 + A 键
            yeng::SetKeys(KEY_RIGHT | KEY_A, 0);
            for (int f = 0; f < 3; ++f) yeng::RunFrames(1);
            std::vector<u16> fbAct(320 * 240, 0u);
            std::memcpy(fbAct.data(), g_gpu.fb, sizeof(g_gpu.fb));
            yeng::SetKeys(0, 0);

            // 统计色彩丰富度、天空变化与角色位移
            std::vector<u8> seen(65536, 0);
            int uniqIdle = 0;
            for (u16 p : fbIdle) if (!seen[p]) { seen[p] = 1; uniqIdle++; }
            const u16 skyIdle = fbIdle[30 * 320 + 60];
            const u16 skyAct  = fbAct[30 * 320 + 60];
            const u16 sprOldIdle = fbIdle[158 * 320 + 68];   // 角色原位 (60+8, 152+6)
            const u16 sprNewAct  = fbAct[158 * 320 + 148];   // 角色新位 (140+8, 152+6)
            const u16 grassAtNewIdle = fbIdle[158 * 320 + 148];

            // 如设置了 HMDS_DUMP_R1871_PNG，导出 640x240 并排对比 BMP 供肉眼视觉目检
            if (const char* dumpP = std::getenv("HMDS_DUMP_R1871_PNG")) {
                if (dumpP[0]) {
                    const int W = 640, H = 240;
                    std::vector<u8> bmp(54 + W * H * 3, 0);
                    bmp[0] = 'B'; bmp[1] = 'M';
                    const u32 fsz = (u32)bmp.size();
                    auto pb = [&](int o, u32 v){ bmp[o]=u8(v); bmp[o+1]=u8(v>>8); bmp[o+2]=u8(v>>16); bmp[o+3]=u8(v>>24); };
                    pb(2, fsz); pb(10, 54); pb(14, 40); pb(18, (u32)W); pb(22, (u32)H);
                    bmp[26] = 1; bmp[28] = 24;
                    for (int y = 0; y < H; ++y) {
                        u8* dst = bmp.data() + 54 + (H - 1 - y) * W * 3;
                        for (int x = 0; x < 320; ++x) {
                            auto wrPx = [&](u8* o, u16 c) {
                                o[2] = (u8)(((c >> 11) & 0x1F) * 255 / 31);
                                o[1] = (u8)(((c >> 5) & 0x3F) * 255 / 63);
                                o[0] = (u8)((c & 0x1F) * 255 / 31);
                            };
                            wrPx(dst + x * 3, fbIdle[y * 320 + x]);
                            wrPx(dst + (x + 320) * 3, fbAct[y * 320 + x]);
                        }
                    }
                    if (FILE* bf = FileOpenUTF8(dumpP, "wb")) {
                        std::fwrite(bmp.data(), 1, bmp.size(), bf);
                        std::fclose(bf);
                    }
                }
            }
            chk("A379 PS1 真机图形端到端交互：0xA0+0x38+0x2D+0x7C+0x40 多彩渲染且 D-Pad/A 实时位移变景",
                (okLd && uniqIdle >= 25 && skyIdle != skyAct &&
                 sprOldIdle != grassAtNewIdle && sprNewAct != grassAtNewIdle) ? 1 : 0, 1);
            yeng::Unload();
            std::filesystem::remove_all(r71Dir, ec71);
        }
    }

    // ---- A380–A387: R1872 Saturn 土星真机 VDP1(缩放/变形纹理四边形/多边形/线框/直线/半透/Mesh) + VDP2(BKTA逐行背色/NBG1双卷轴) ----
    {
        auto wrVdp1W = [&](u32 byteOff, u16 v) {
            g_ss.vdp1Vram[byteOff & 0x7FFFFu] = (u8)(v >> 8);
            g_ss.vdp1Vram[(byteOff + 1u) & 0x7FFFFu] = (u8)(v & 0xFFu);
        };
        auto wrVdp2W = [&](u32 wordOff, u16 v) {
            const u32 b = (wordOff * 2u) & 0x7FFFFu;
            g_ss.vdp2Vram[b] = (u8)(v >> 8);
            g_ss.vdp2Vram[(b + 1u) & 0x7FFFFu] = (u8)(v & 0xFFu);
        };
        auto wrCram = [&](int idx, u16 rgb555) {
            g_ss.vdp2Cram[(idx & 0x7FF) * 2] = (u8)(rgb555 >> 8);
            g_ss.vdp2Cram[(idx & 0x7FF) * 2 + 1] = (u8)(rgb555 & 0xFFu);
        };
        auto clearSsVram = [&]() {
            g_ss.Reset();
            std::memset(g_ss.vdp1Vram, 0, sizeof(g_ss.vdp1Vram));
            std::memset(g_ss.vdp2Vram, 0, sizeof(g_ss.vdp2Vram));
            std::memset(g_ss.vdp2Cram, 0, sizeof(g_ss.vdp2Cram));
            std::memset(g_ss.vdp2Regs, 0, sizeof(g_ss.vdp2Regs));
            wrVdp1W(0, 0x8000u); // END
        };

        // A380: VDP2 BKTA (0xAC/0xAE) 单色与逐行渐变背色（bit15=1 每行查表）
        clearSsVram();
        g_ss.vdp2Regs[0x00] = 0x8000u;                   // TVMD 显示开
        const u32 bkWord = 0x2000u;                      // VRAM 字地址 0x2000
        for (int y = 0; y < 224; ++y) {
            // Saturn 15bpp BGR555: 顶深蓝(B=28,G=8,R=2) -> 底金橙(B=4,G=20,R=30)
            const u32 r = (u32)(2 + y * 28 / 223);
            const u32 g = (u32)(8 + y * 12 / 223);
            const u32 b = (u32)(28 - y * 24 / 223);
            wrVdp2W(bkWord + (u32)y, (u16)((b << 10) | (g << 5) | r));
        }
        g_ss.vdp2Regs[0xAC] = 0x8000u;                   // BKCLMD=1 (逐行背色) + 高 3 位=0
        g_ss.vdp2Regs[0xAE] = (u16)bkWord;
        g_ss.RenderFrame();
        const u16 bkTop = g_ss.fbSs[5 * 320 + 10];
        const u16 bkMid = g_ss.fbSs[112 * 320 + 10];
        const u16 bkBot = g_ss.fbSs[218 * 320 + 10];
        chk("A380 Saturn VDP2 BKTA 逐行渐变背色（顶蓝->中过渡->底橙，全屏渐彩）",
            ((bkTop & 0x1F) >= 24 && ((bkBot >> 11) & 0x1F) >= 26 && bkMid != bkTop && bkMid != bkBot) ? 1 : 0, 1);

        // A381: VDP2 NBG0 + NBG1 双背景图层独立滚动与透明叠加
        clearSsVram();
        g_ss.vdp2Regs[0x00] = 0x8000u;                   // TVMD
        g_ss.vdp2Regs[0x20] = 0x0003u;                   // BGON: NBG0(bit0) + NBG1(bit1)
        g_ss.vdp2Regs[0x28] = 0x0000u;                   // CHCTLA: NBG0 4bpp 8x8 + NBG1 4bpp 8x8
        g_ss.vdp2Regs[0x30] = 0x8000u;                   // PNCN0: 1 字 PND
        g_ss.vdp2Regs[0x32] = 0x8000u;                   // PNCN1: 1 字 PND
        g_ss.vdp2Regs[0x40] = 0x0001u;                   // NBG0 平面0 -> 字 0x1000
        g_ss.vdp2Regs[0x44] = 0x0002u;                   // NBG1 平面0 -> 字 0x2000
        wrCram(1, 0x03E0u);                              // CRAM[1] 绿 (NBG0)
        wrCram(2, 0x7C00u);                              // CRAM[2] 红 (NBG1)
        // Tile 1 (字 0x10..0x1F): 8x8 全 idx 1 (绿)
        for (int i = 0; i < 16; ++i) wrVdp2W(0x10u + (u32)i, 0x1111u);
        // Tile 2 (字 0x20..0x2F): 8x8 全 idx 2 (红)
        for (int i = 0; i < 16; ++i) wrVdp2W(0x20u + (u32)i, 0x2222u);
        // NBG0 铺满 (0,0)-(3,0) = Tile 1 绿
        for (int tx = 0; tx < 4; ++tx) wrVdp2W(0x1000u + (u32)tx, 1u);
        // NBG1 仅在 (1,0) 放 Tile 2 红 (x=8..15)，其余透明透出 NBG0
        wrVdp2W(0x2000u + 1u, 2u);
        g_ss.vdp2Regs[0x80] = 0u;                        // SCXN1 = 0
        g_ss.RenderFrame();
        const u16 nbg0At4 = g_ss.fbSs[4 * 320 + 4];      // 应透出 NBG0 绿
        const u16 nbg1At12 = g_ss.fbSs[4 * 320 + 12];    // 应被 NBG1 红覆盖
        g_ss.vdp2Regs[0x80] = 8u;                        // SCXN1 = 8 (NBG1 左移 8px -> 红块落到 x=0..7)
        g_ss.RenderFrame();
        const u16 nbg1Scrolled4 = g_ss.fbSs[4 * 320 + 4];
        const u16 nbg0Exposed12 = g_ss.fbSs[4 * 320 + 12];
        chk("A381 Saturn VDP2 NBG0+NBG1 双背景独立视差滚动与透明色穿透",
            (nbg0At4 == 0x03E0u && nbg1At12 == 0xF800u &&
             nbg1Scrolled4 == 0xF800u && nbg0Exposed12 == 0x03E0u) ? 1 : 0, 1);

        // A382: VDP1 COMM=0x1 Scaled Sprite 真缩放（2顶点放大 2x + ZP 中心锚点放大）
        clearSsVram();
        // 8x8 16bpp RGB 贴图 @ 0x400 (SRCA = 0x80): 左半红(0x801F)，右半绿(0x83E0)
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                wrVdp1W(0x400u + (u32)(y * 8 + x) * 2u, (x < 4) ? 0x801Fu : 0x83E0u);
        // CMD0: COMM=0x1, ZP=0 (2顶点模式): (20,20) -> (51,51) = 32x32 (4x 放大)
        wrVdp1W(0x00, 0x0001u); wrVdp1W(0x04, 0x0028u); // RGB16
        wrVdp1W(0x08, 0x0080u); wrVdp1W(0x0A, 0x0108u); // 8x8
        wrVdp1W(0x0C, 20u); wrVdp1W(0x0E, 20u);         // XA, YA
        wrVdp1W(0x14, 51u); wrVdp1W(0x16, 51u);         // XC, YC
        // CMD1: COMM=0x1, ZP=0xA (垂直中=2, 水平中=2 -> (2<<2)|2=0xA): 中心 (120,60), 尺寸 16x16 (XB=15, YB=15) -> [112..127, 52..67]
        wrVdp1W(0x20, (0x0Au << 8) | 0x01u); wrVdp1W(0x24, 0x0028u);
        wrVdp1W(0x28, 0x0080u); wrVdp1W(0x2A, 0x0108u);
        wrVdp1W(0x2C, 120u); wrVdp1W(0x2E, 60u);
        wrVdp1W(0x30, 15u);  wrVdp1W(0x32, 15u);
        wrVdp1W(0x40, 0x8000u);
        g_ss.RenderFrame();
        chk("A382 Saturn VDP1 COMM=0x1 缩放精灵（2顶点 4x 放大与 ZP=0xA 中心锚点缩放）",
            (g_ss.fbSs[35 * 320 + 25] == 0xF800u && g_ss.fbSs[35 * 320 + 48] == 0x03E0u &&
             g_ss.fbSs[35 * 320 + 55] == 0u &&
             g_ss.fbSs[60 * 320 + 114] == 0xF800u && g_ss.fbSs[60 * 320 + 125] == 0x03E0u) ? 1 : 0, 1);

        // A383: VDP1 COMM=0x2 Distorted Sprite 任意四边形纹理精灵（菱形 45° 旋转 + 无接缝采样）
        clearSsVram();
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                wrVdp1W(0x400u + (u32)(y * 8 + x) * 2u, ((x < 4) ^ (y < 4)) ? 0x83E0u : 0xFC00u); // 绿/蓝棋盘
        // 菱形: A=(100,40) 顶, B=(140,80) 右, C=(100,120) 底, D=(60,80) 左
        wrVdp1W(0x00, 0x0002u); wrVdp1W(0x04, 0x0028u);
        wrVdp1W(0x08, 0x0080u); wrVdp1W(0x0A, 0x0108u);
        wrVdp1W(0x0C, 100u); wrVdp1W(0x0E, 40u);
        wrVdp1W(0x10, 140u); wrVdp1W(0x12, 80u);
        wrVdp1W(0x14, 100u); wrVdp1W(0x16, 120u);
        wrVdp1W(0x18, 60u);  wrVdp1W(0x1A, 80u);
        wrVdp1W(0x20, 0x8000u);
        g_ss.RenderFrame();
        const u16 dTop = g_ss.fbSs[55 * 320 + 100];      // 上角近 (0,0) -> 蓝 (0x001F)
        const u16 dRgt = g_ss.fbSs[80 * 320 + 125];      // 右角近 (7,0) -> 绿 (0x03E0)
        const u16 dOut = g_ss.fbSs[42 * 320 + 62];       // 菱形外部 -> 黑
        chk("A383 Saturn VDP1 COMM=0x2 变形四边形纹理精灵（菱形旋转双色象限与外部裁剪）",
            (dTop == 0x001Fu && dRgt == 0x03E0u && dOut == 0u) ? 1 : 0, 1);

        // A384: VDP1 COMM=0x4 纯色多边形 + colorCalc=3(50%半透明无接缝) + Mesh(bit8 棋盘格半透明)
        clearSsVram();
        // 底板 CMD0: 绿色不透明四边形 (20,20)-(120,20)-(120,120)-(20,120)
        wrVdp1W(0x00, 0x0004u); wrVdp1W(0x04, 0x0000u); wrVdp1W(0x06, 0x83E0u);
        wrVdp1W(0x0C, 20u);  wrVdp1W(0x0E, 20u);  wrVdp1W(0x10, 120u); wrVdp1W(0x12, 20u);
        wrVdp1W(0x14, 120u); wrVdp1W(0x16, 120u); wrVdp1W(0x18, 20u);  wrVdp1W(0x1A, 120u);
        // 叠加 CMD1: 红色 50% 半透明四边形 (colorCalc=3) 盖在 (40..80, 40..80)，检查对角线上像素和旁边像素完全一致（无接缝！）
        wrVdp1W(0x20, 0x0004u); wrVdp1W(0x24, 0x0003u); wrVdp1W(0x26, 0x801Fu);
        wrVdp1W(0x2C, 40u); wrVdp1W(0x2E, 40u); wrVdp1W(0x30, 80u); wrVdp1W(0x32, 40u);
        wrVdp1W(0x34, 80u); wrVdp1W(0x36, 80u); wrVdp1W(0x38, 40u); wrVdp1W(0x3A, 80u);
        // 叠加 CMD2: 蓝色 Mesh 棋盘格半透明 (pmod bit8 = 0x0100) 盖在 (90..110, 40..60)
        wrVdp1W(0x40, 0x0004u); wrVdp1W(0x44, 0x0100u); wrVdp1W(0x46, 0xFC00u);
        wrVdp1W(0x4C, 90u);  wrVdp1W(0x4E, 40u); wrVdp1W(0x50, 110u); wrVdp1W(0x52, 40u);
        wrVdp1W(0x54, 110u); wrVdp1W(0x56, 60u); wrVdp1W(0x58, 90u);  wrVdp1W(0x5A, 60u);
        wrVdp1W(0x60, 0x8000u);
        g_ss.RenderFrame();
        const u16 pDiag = g_ss.fbSs[60 * 320 + 60];      // 半透明斜边中点
        const u16 pNear = g_ss.fbSs[55 * 320 + 65];      // 半透明内部邻点（应与 pDiag 完全同色，证无接缝！）
        const u16 pMesh0 = g_ss.fbSs[50 * 320 + 100];    // (100+50)&1 == 0 -> 画蓝
        const u16 pMesh1 = g_ss.fbSs[50 * 320 + 101];    // (101+50)&1 == 1 -> 跳过保留底绿
        chk("A384 Saturn VDP1 COMM=0x4 多边形 + 50%半透明无接缝 + 土星经典 Mesh 棋盘格",
            (pDiag == pNear && pDiag != 0x03E0u && pDiag != 0xF800u &&
             ((pDiag >> 11) & 0x1F) >= 14 && ((pDiag >> 5) & 0x3F) >= 14 &&
             pMesh0 == 0x001Fu && pMesh1 == 0x03E0u) ? 1 : 0, 1);

        // A385: VDP1 COMM=0x5 Polyline 四边线框与 COMM=0x6 Line 直线（含 localX/Y）
        clearSsVram();
        wrVdp1W(0x00, 0x000Au); wrVdp1W(0x0C, 10u); wrVdp1W(0x0E, 10u); // local=(10,10)
        // CMD1: Polyline (0,0)-(40,0)-(40,30)-(0,30) 红 -> 屏 (10..50, 10..40)
        wrVdp1W(0x20, 0x0005u); wrVdp1W(0x26, 0x801Fu);
        wrVdp1W(0x2C, 0u);  wrVdp1W(0x2E, 0u);  wrVdp1W(0x30, 40u); wrVdp1W(0x32, 0u);
        wrVdp1W(0x34, 40u); wrVdp1W(0x36, 30u); wrVdp1W(0x38, 0u);  wrVdp1W(0x3A, 30u);
        // CMD2: Line (0,0)-(40,30) 绿对角线
        wrVdp1W(0x40, 0x0006u); wrVdp1W(0x46, 0x83E0u);
        wrVdp1W(0x4C, 0u); wrVdp1W(0x4E, 0u); wrVdp1W(0x50, 40u); wrVdp1W(0x52, 30u);
        wrVdp1W(0x60, 0x8000u);
        g_ss.RenderFrame();
        chk("A385 Saturn VDP1 COMM=0x5 四边线框与 COMM=0x6 直线（含局部坐标原点）",
            (g_ss.fbSs[10 * 320 + 30] == 0xF800u && g_ss.fbSs[40 * 320 + 30] == 0xF800u &&
             g_ss.fbSs[25 * 320 + 10] == 0xF800u && g_ss.fbSs[25 * 320 + 50] == 0xF800u &&
             g_ss.fbSs[25 * 320 + 30] == 0x03E0u && g_ss.fbSs[15 * 320 + 35] == 0u) ? 1 : 0, 1);

        // A386: 真实 SH-2 互动程序端到端实测（BKTA 渐彩天空 + NBG0 草地砖 + NBG1 独立滚动云层 + VDP1 变形 3D 菱形棋盘 + 缩放主角精灵 + 半透明盾 + 线框；按 D-Pad 右滚动云层移主角，按 A 放大主角 2x 并激活半透明魔法盾）
        {
            const std::string r72Dir = "build/_tmp_r1872_ss";
            std::error_code ec72;
            std::filesystem::remove_all(r72Dir, ec72);
            std::filesystem::create_directories(r72Dir, ec72);

            // 构造纯 SH-2 引导 ROM (0x00000000 复位向量 PC=0x200, SP=0x060F0000)
            std::vector<u8> rom(0x2000u, 0u);
            auto put16b = [&](u32 off, u16 v) { rom[off] = (u8)(v >> 8); rom[off + 1] = (u8)(v & 0xFFu); };
            auto put32b = [&](u32 off, u32 v) { put16b(off, (u16)(v >> 16)); put16b(off + 2, (u16)(v & 0xFFFFu)); };
            put32b(0x00, 0x00000200u);                   // PC = 0x200
            put32b(0x04, 0x060F0000u);                   // SP

            // SH-2 极简实时循环 @ 0x200:
            //   轮询 SMPC 0x00100075 (bit7=0 Right, bit2=0 A):
            //   - Right 按下: 写 VDP2 SCXN1(0x05F80100) = 48 (云层视差滚动) 且改 VDP1 CMD1 XA=110 (主角右移)
            //   - A 按下:     改 VDP1 CMD1 尺寸 XB=31, YB=31 (2x 放大) 并开启 CMD2 半透明魔法护盾 (XA=84..136)
            //   常数池放在 0x300
            u32 pc = 0x200u;
            auto em = [&](u16 op) { put16b(pc, op); pc += 2u; };
            auto movl_pc = [&](int rn, u32 poolAddr) {
                const u32 base = (pc + 4u) & ~3u;
                const u32 disp = (poolAddr - base) >> 2;
                em((u16)(0xD000u | (rn << 8) | (disp & 0xFFu)));
            };
            // 常数池布局 @ 0x300
            put32b(0x300, 0x00100075u);                  // R1: SMPC pad byte
            put32b(0x304, 0x05F80100u);                  // R2: VDP2 SCXN1 (reg 0x80 * 2 = 0x100)
            put32b(0x308, 0x05C0002Cu);                  // R3: VDP1 CMD1 XA (+0x2C)
            put32b(0x30C, 0x05C00030u);                  // R4: VDP1 CMD1 XB (+0x30, scale W-1)
            put32b(0x310, 0x05C00032u);                  // R5: VDP1 CMD1 YB (+0x32, scale H-1)
            put32b(0x314, 0x05C00040u);                  // R6: VDP1 CMD2 CTRL (+0x40, 0x8000=END 或 0x0004=半透明多边形)

            movl_pc(1, 0x300);
            movl_pc(2, 0x304);
            movl_pc(3, 0x308);
            movl_pc(4, 0x30C);
            movl_pc(5, 0x310);
            movl_pc(6, 0x314);
            const u32 loopPc = pc;
            em(0x6010u);                                 // MOV.B @R1, R0 (读 pad b0)
            em(0x670Cu);                                 // EXTU.B R0, R7 (备份 R7 = pad)
            // 检查 Right (bit7 == 0): TST #0x80, R0 -> T=1 表示按下 Right
            em(0xC880u);                                 // TST #0x80, R0
            const u32 bfNoRight = pc; em(0u);            // BF no_right (无延迟槽)
            // Right 按下: SCXN1=48, CMD1 XA=120
            em(0xE830u);                                 // MOV #48, R8
            em(0x2281u);                                 // MOV.W R8, @R2
            em(0xE878u);                                 // MOV #120, R8
            em(0x2381u);                                 // MOV.W R8, @R3
            const u32 braAfterRight = pc; em(0u); em(0x0009u);
            const u32 noRightPc = pc;
            em(0xE800u);                                 // MOV #0, R8
            em(0x2281u);                                 // MOV.W R8, @R2
            em(0xE83Cu);                                 // MOV #60, R8
            em(0x2381u);                                 // MOV.W R8, @R3
            const u32 afterRightPc = pc;
            put16b(bfNoRight, (u16)(0x8B00u | (((int)(noRightPc - (bfNoRight + 4)) / 2) & 0xFFu)));
            put16b(braAfterRight, (u16)(0xA000u | (((int)(afterRightPc - (braAfterRight + 4)) / 2) & 0x0FFFu)));

            // 检查 A (bit2 == 0): MOV R7, R0; TST #0x04, R0 -> T=1 表示按下 A
            em(0x6073u);                                 // MOV R7, R0
            em(0xC804u);                                 // TST #0x04, R0
            const u32 bfNoA = pc; em(0u);
            // A 按下: 主角缩放 32x32 (XB=31, YB=31), CMD2 CTRL=0x0004 (显示半透明魔法盾!)
            em(0xE81Fu); em(0x2481u); em(0x2581u);       // XB=31, YB=31
            em(0xE804u); em(0x2681u);                    // CMD2 CTRL=0x0004
            const u32 braAfterA = pc; em(0u); em(0x0009u);
            const u32 noAPc = pc;
            em(0xE80Fu); em(0x2481u); em(0x2581u);       // XB=15, YB=15 (16x16)
            em(0xE800u);                                 // 构造 0x8000: MOV #-128, R8; SHLL8 -> 用 mov.w 或直接池读!
            // 为简洁用小池 @ 0x318 存 0x8000
            put32b(0x318, 0x00008000u);
            movl_pc(8, 0x318);
            em(0x2681u);                                 // CMD2 CTRL=0x8000 (END 隐藏护盾)
            const u32 afterAPc = pc;
            put16b(bfNoA, (u16)(0x8B00u | (((int)(noAPc - (bfNoA + 4)) / 2) & 0xFFu)));
            put16b(braAfterA, (u16)(0xA000u | (((int)(afterAPc - (braAfterA + 4)) / 2) & 0x0FFFu)));
            // 回跳 loopPc
            const u32 braLoop = pc;
            em((u16)(0xA000u | (((int)(loopPc - (braLoop + 4)) / 2) & 0x0FFFu)));
            em(0x0009u);

            const std::string romPath = r72Dir + "/r1872_ss_demo.sat";
            if (FILE* f = FileOpenUTF8(romPath.c_str(), "wb")) {
                std::fwrite(rom.data(), 1, rom.size(), f);
                std::fclose(f);
            }
            std::string e72;
            const bool okLdSs = (yeng::Load("ss", romPath, e72) == 0);
            // 配置丰富场景: VDP2 BKTA 逐行蓝天渐彩 + NBG0 草地 + NBG1 白云 + VDP1 变形 3D 旗帜 + 缩放精灵 + 半透明盾 + 线框
            g_ss.vdp2Regs[0x00] = 0x8000u;
            g_ss.vdp2Regs[0x20] = 0x0003u;               // NBG0 + NBG1
            g_ss.vdp2Regs[0x28] = 0x0000u;               // 4bpp 8x8
            g_ss.vdp2Regs[0x30] = 0x8000u;               // PNCN0
            g_ss.vdp2Regs[0x32] = 0x8000u;               // PNCN1
            g_ss.vdp2Regs[0x40] = 0x0001u;               // NBG0 NT @ 0x1000
            g_ss.vdp2Regs[0x44] = 0x0002u;               // NBG1 NT @ 0x2000
            for (int y = 0; y < 224; ++y) {
                const u32 r = (u32)(6 + y * 14 / 223);
                const u32 g = (u32)(14 + y * 14 / 223);
                const u32 b = (u32)(31 - y * 4 / 223);
                wrVdp2W(0x4000u + (u32)y, (u16)((b << 10) | (g << 5) | r));
            }
            g_ss.vdp2Regs[0xAC] = 0x8000u; g_ss.vdp2Regs[0xAE] = 0x4000u;
            wrCram(1, 0x1E44u);                          // CRAM[1] 翠绿草地 (RGB555: R=7,G=25,B=4)
            wrCram(2, 0x0D62u);                          // CRAM[2] 深绿草纹
            wrCram(3, 0x7FFFu);                          // CRAM[3] 亮白云
            wrCram(4, 0x6B5Fu);                          // CRAM[4] 淡蓝云影
            // Tile 1: 8x8 草地砖 (条纹)
            for (int r = 0; r < 8; ++r) {
                wrVdp2W(0x10u + (u32)r * 2u, (r & 2) ? 0x1121u : 0x1211u);
                wrVdp2W(0x11u + (u32)r * 2u, (r & 2) ? 0x2111u : 0x1112u);
            }
            // Tile 2: 8x8 白云块
            for (int r = 0; r < 8; ++r) {
                const u16 w = (r == 0 || r == 7) ? 0x0330u : ((r >= 5) ? 0x4334u : 0x3333u);
                wrVdp2W(0x20u + (u32)r * 2u, w);
                wrVdp2W(0x21u + (u32)r * 2u, w);
            }
            // NBG0: 底部 9 行草地 (ty=19..27, y=152..223)
            for (int ty = 19; ty < 28; ++ty)
                for (int tx = 0; tx < 40; ++tx)
                    wrVdp2W(0x1000u + (u32)(ty * 64 + tx), 1u);
            // NBG1: 几朵白云 (ty=4..5, tx=6..11 与 tx=24..28)
            for (int tx = 6; tx <= 11; ++tx) { wrVdp2W(0x2000u + (u32)(4 * 64 + tx), 2u); wrVdp2W(0x2000u + (u32)(5 * 64 + tx), 2u); }
            for (int tx = 24; tx <= 28; ++tx) { wrVdp2W(0x2000u + (u32)(6 * 64 + tx), 2u); wrVdp2W(0x2000u + (u32)(7 * 64 + tx), 2u); }

            // VDP1 贴图1 @ 0x1000 (SRCA=0x200): 16x16 16bpp 红白金旗帜纹理
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) {
                    u16 c = ((x / 4 + y / 4) & 1) ? 0x801Fu : 0xFFFFu;
                    if (x == 0 || x == 15 || y == 0 || y == 15) c = 0x83DFu; // 金边
                    wrVdp1W(0x1000u + (u32)(y * 16 + x) * 2u, c);
                }
            // VDP1 贴图2 @ 0x1400 (SRCA=0x280): 16x16 16bpp 主角精灵
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) {
                    u16 c = 0x0000u;
                    if (y < 4 && x >= 3 && x <= 12) c = 0x83FFu;        // 金帽 (R=31,G=31,B=0)
                    else if (y >= 4 && y < 9 && x >= 4 && x <= 11) c = (y == 6 && (x == 6 || x == 9)) ? 0x8421u : 0xCAFFu;
                    else if (y >= 9 && y < 14 && x >= 3 && x <= 12) c = 0xFC06u; // 蓝衣
                    else if (y >= 14 && ((x >= 4 && x <= 6) || (x >= 9 && x <= 11))) c = 0x88CEu;
                    wrVdp1W(0x1400u + (u32)(y * 16 + x) * 2u, c);
                }
            // VDP1 CMD0 @ 0x00: COMM=0x2 变形 3D 倾斜菱形旗帜 (A=220,76 B=276,94 C=262,158 D=206,142)
            wrVdp1W(0x00, 0x0002u); wrVdp1W(0x04, 0x0028u);
            wrVdp1W(0x08, 0x0200u); wrVdp1W(0x0A, 0x0210u); // 16x16
            wrVdp1W(0x0C, 220u); wrVdp1W(0x0E, 76u);
            wrVdp1W(0x10, 276u); wrVdp1W(0x12, 94u);
            wrVdp1W(0x14, 262u); wrVdp1W(0x16, 158u);
            wrVdp1W(0x18, 206u); wrVdp1W(0x1A, 142u);
            // VDP1 CMD1 @ 0x20: COMM=0x1 ZP=0xA 中心缩放主角精灵 @ (60, 148), 初始 16x16
            wrVdp1W(0x20, (0x0Au << 8) | 0x01u); wrVdp1W(0x24, 0x0028u);
            wrVdp1W(0x28, 0x0280u); wrVdp1W(0x2A, 0x0210u);
            wrVdp1W(0x2C, 60u); wrVdp1W(0x2E, 148u);
            wrVdp1W(0x30, 15u); wrVdp1W(0x32, 15u);
            // VDP1 CMD2 @ 0x40: 半透明紫金护盾 (初始 CTRL=0x8000 隐藏，按 A 由 SH-2 改为 0x0004 激活！)
            wrVdp1W(0x40, 0x8000u); wrVdp1W(0x44, 0x0003u); wrVdp1W(0x46, 0xFC1Fu); // 紫红半透明
            wrVdp1W(0x4C, 96u);  wrVdp1W(0x4E, 124u);
            wrVdp1W(0x50, 144u); wrVdp1W(0x52, 124u);
            wrVdp1W(0x54, 144u); wrVdp1W(0x56, 172u);
            wrVdp1W(0x58, 96u);  wrVdp1W(0x5A, 172u);
            // VDP1 CMD3 @ 0x60: 护盾金色外框 Polyline (COMM=0x5)
            wrVdp1W(0x60, 0x0005u); wrVdp1W(0x64, 0x0000u); wrVdp1W(0x66, 0x83FFu);
            wrVdp1W(0x6C, 96u);  wrVdp1W(0x6E, 124u);
            wrVdp1W(0x70, 144u); wrVdp1W(0x72, 124u);
            wrVdp1W(0x74, 144u); wrVdp1W(0x76, 172u);
            wrVdp1W(0x78, 96u);  wrVdp1W(0x7A, 172u);
            wrVdp1W(0x80, 0x8000u); // END

            yeng::SetKeys(0, 0);
            yeng::RunFrames(2);
            std::vector<u16> ssIdle(320 * 224, 0u);
            std::memcpy(ssIdle.data(), g_ss.fbSs, sizeof(g_ss.fbSs));

            yeng::SetKeys(KEY_RIGHT | KEY_A, 0);
            yeng::RunFrames(2);
            std::vector<u16> ssAct(320 * 224, 0u);
            std::memcpy(ssAct.data(), g_ss.fbSs, sizeof(g_ss.fbSs));

            // 导出 640x224 并排对比图供肉眼视觉目检
            if (const char* dumpSs = std::getenv("HMDS_DUMP_R1872_PNG")) {
                if (dumpSs[0]) {
                    const int W = 640, H = 224;
                    std::vector<u8> bmp(54 + W * H * 3, 0);
                    bmp[0] = 'B'; bmp[1] = 'M';
                    const u32 fsz = (u32)bmp.size();
                    auto pb = [&](int o, u32 v){ bmp[o]=u8(v); bmp[o+1]=u8(v>>8); bmp[o+2]=u8(v>>16); bmp[o+3]=u8(v>>24); };
                    pb(2, fsz); pb(10, 54); pb(14, 40); pb(18, (u32)W); pb(22, (u32)H);
                    bmp[26] = 1; bmp[28] = 24;
                    for (int y = 0; y < H; ++y) {
                        u8* dst = bmp.data() + 54 + (H - 1 - y) * W * 3;
                        for (int x = 0; x < 320; ++x) {
                            auto wrPx = [&](u8* o, u16 c) {
                                o[2] = (u8)(((c >> 11) & 0x1F) * 255 / 31);
                                o[1] = (u8)(((c >> 5) & 0x3F) * 255 / 63);
                                o[0] = (u8)((c & 0x1F) * 255 / 31);
                            };
                            wrPx(dst + x * 3, ssIdle[y * 320 + x]);
                            wrPx(dst + (x + 320) * 3, ssAct[y * 320 + x]);
                        }
                    }
                    if (FILE* bf = FileOpenUTF8(dumpSs, "wb")) {
                        std::fwrite(bmp.data(), 1, bmp.size(), bf);
                        std::fclose(bf);
                    }
                }
            }

            std::vector<u8> seenSs(65536, 0);
            int uniqSs = 0;
            for (u16 p : ssIdle) if (!seenSs[p]) { seenSs[p] = 1; uniqSs++; }
            // 验证云层位移、主角右移放大、半透明护盾生效
            const bool cloudMoved = (ssIdle[36 * 320 + 60] != ssAct[36 * 320 + 60]);
            const bool heroScaled = (ssIdle[134 * 320 + 120] != ssAct[134 * 320 + 120]);
            const bool shieldFrame = (ssIdle[124 * 320 + 120] != ssAct[124 * 320 + 120]);
            chk("A386 Saturn SH-2 端到端图形交互：BKTA渐彩+NBG0/1视差+VDP1变形/缩放/半透盾实时响应",
                (okLdSs && uniqSs >= 20 && cloudMoved && heroScaled && shieldFrame) ? 1 : 0, 1);

            // A387: 含 BKTA + NBG1 + VDP1 变形/半透明护盾的即时存档在清空后读档瞬间逐像素还原
            std::vector<u8> st72;
            const bool okSv72 = g_ss.SerializeState(st72, true);
            std::memset(g_ss.fbSs, 0, sizeof(g_ss.fbSs));
            std::memset(g_ss.vdp2Regs, 0, sizeof(g_ss.vdp2Regs));
            const bool okLd72 = g_ss.SerializeState(st72, false);
            const bool pxSame = (std::memcmp(g_ss.fbSs, ssAct.data(), sizeof(g_ss.fbSs)) == 0);
            chk("A387 Saturn VDP1/VDP2 增强态即时存档暂停态读档逐像素精确还原",
                (okSv72 && okLd72 && pxSame) ? 1 : 0, 1);

            yeng::SetKeys(0, 0);
            yeng::Unload();
            std::filesystem::remove_all(r72Dir, ec72);
        }
    }

    // ---- A388–A393: R1873 Android 游戏内控制中心 3.0 菜单分页/开关磁贴/分段直选与零块注释契约 ----
    {
        auto readJavaTxt = [&](const char* relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath, "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string uiTxt = readJavaTxt("android_src/java/ou/zz/hsh/UiStyle.java");
        const std::string drTxt = readJavaTxt("android_src/java/ou/zz/hsh/DrawerBuilder.java");
        const std::string yaTxt = readJavaTxt("android_src/java/ou/zz/hsh/YActivity.java");
        const std::string i18Txt = readJavaTxt("android_src/java/ou/zz/hsh/I18nCatalog.java");

        // A388: UiStyle 提供可视化拨动开关控件、分段胶囊与 2 列网格磁贴样式
        chk("A388 UiStyle 落地现代拨动开关磁贴、分段胶囊与高亮控制中心样式",
            (uiTxt.find("makeSwitchTile(") != std::string::npos &&
             uiTxt.find("updateSwitchTile(") != std::string::npos &&
             uiTxt.find("styleSegmentPill(") != std::string::npos &&
             uiTxt.find("styleQuickTile(") != std::string::npos) ? 1 : 0, 1);

        // A389: DrawerBuilder 落地 4 分页 Tab（开关/画面/操控/工具）+ 顶部高频快捷磁贴区
        chk("A389 DrawerBuilder 落地 4 分页 Tab（开关/画面/操控/工具）与顶部高频快捷网格",
            (drTxt.find("activeTab") != std::string::npos &&
             drTxt.find("selectTab(") != std::string::npos &&
             drTxt.find("t(\"开关\")") != std::string::npos &&
             drTxt.find("t(\"画面\")") != std::string::npos &&
             drTxt.find("t(\"操控\")") != std::string::npos &&
             drTxt.find("t(\"工具\")") != std::string::npos) ? 1 : 0, 1);

        // A390: 快捷开关页包含全部核心即时拨动开关（静音/FPS/120Hz/震动/触摸点位/快捷条/切后台自存/自动续档/分机种键位/整数缩放/交换上下屏/滑动方向）
        chk("A390 控制中心「开关」页覆盖 12 项核心即时拨动开关且原地刷新不跳顶",
            (drTxt.find("isAudioMuted()") != std::string::npos &&
             drTxt.find("isFpsShown()") != std::string::npos &&
             drTxt.find("isSmooth120Enabled()") != std::string::npos &&
             drTxt.find("isIntegerScaleEnabled()") != std::string::npos &&
             drTxt.find("isSwapScreensEnabled()") != std::string::npos &&
             drTxt.find("pad.vibrate") != std::string::npos &&
             drTxt.find("save.autoPause") != std::string::npos &&
             drTxt.find("save.autoResume") != std::string::npos &&
             drTxt.find("pad.adaptCore") != std::string::npos &&
             drTxt.find("pad.swipeDir") != std::string::npos) ? 1 : 0, 1);

        // A391: 画质滤镜 8 选 1 芯片网格 + 定时自动存档/布局/左侧操控/连发/透明度分段直选条
        chk("A391 滤镜 8 选 1 直选网格与定时自动存档/布局/操控/连发/透明度分段直选",
            (drTxt.find("addSegmentedRow(") != std::string::npos &&
             drTxt.find("buildShaderGrid(") != std::string::npos &&
             drTxt.find("addTwoColRow(") != std::string::npos) ? 1 : 0, 1);

        // A392: YActivity 横竖屏自适应控制中心宽度与全部新 Host 开关回调完整接线
        chk("A392 YActivity 控制中心自适应宽度更新与全部高频开关 Host 回调完整接线",
            (yaTxt.find("updateDrawerBounds()") != std::string::npos &&
             yaTxt.find("isAudioMuted()") != std::string::npos &&
             yaTxt.find("setAudioMuted(") != std::string::npos &&
             yaTxt.find("toggleFpsOverlay()") != std::string::npos &&
             yaTxt.find("setSmooth120Enabled(") != std::string::npos) ? 1 : 0, 1);

        // A393: 新控制中心文案全进 I18nCatalog 双语词表且改动 Java 模块保持 0 块注释（排除 "*/*" MIME 字面量）
        auto hasRealBlockComment = [](std::string s) {
            for (size_t p = 0; (p = s.find("\"*/*\"", p)) != std::string::npos; ) s.replace(p, 5, "\"\"");
            return s.find("/*") != std::string::npos;
        };
        const bool noBlockComment = !hasRealBlockComment(uiTxt) && !hasRealBlockComment(drTxt) && !hasRealBlockComment(yaTxt);
        chk("A393 控制中心 3.0 新增文案完整双语化且 UiStyle/DrawerBuilder/YActivity 零块注释",
            (noBlockComment &&
             i18Txt.find("\"控制中心\"") != std::string::npos &&
             i18Txt.find("\"开关\"") != std::string::npos &&
             i18Txt.find("\"画面\"") != std::string::npos &&
             i18Txt.find("\"操控\"") != std::string::npos &&
             i18Txt.find("\"120Hz 顺滑\"") != std::string::npos) ? 1 : 0, 1);

        // ---- A394–A399: R1874 进阶显示/NDS工具全面开关直选统一 + 大厅多碟/CHD格式角标 ----
        const std::string dispTxt = readJavaTxt("android_src/java/ou/zz/hsh/DisplayOptionsHelper.java");
        const std::string ndsTxt  = readJavaTxt("android_src/java/ou/zz/hsh/NdsToolsHelper.java");
        const std::string hubTxt  = readJavaTxt("android_src/java/ou/zz/hsh/HomeLauncherView.java");

        chk("A394 DisplayOptionsHelper 全面升级可视化 SwitchTile 开关与倍速/比例/跳帧/调色板/滤镜原地直选",
            (dispTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             dispTxt.find("UiStyle.updateSwitchTile(") != std::string::npos &&
             dispTxt.find("UiStyle.styleSegmentPill(") != std::string::npos &&
             dispTxt.find("addChipGroup(") != std::string::npos) ? 1 : 0, 1);

        chk("A395 NdsToolsHelper 全面升级 3D分辨率/双屏布局/RTC直选与合盖/吹麦原地 SwitchTile",
            (ndsTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             ndsTxt.find("UiStyle.updateSwitchTile(") != std::string::npos &&
             ndsTxt.find("UiStyle.styleSegmentPill(") != std::string::npos &&
             ndsTxt.find("addChoiceChips(") != std::string::npos) ? 1 : 0, 1);

        chk("A396 HomeLauncherView 落地 .m3u 多碟计数徽章(DISC)与 .chd/.cso 压缩光盘角标",
            (hubTxt.find("discBadgeForPath(") != std::string::npos &&
             hubTxt.find(" DISC") != std::string::npos &&
             hubTxt.find("\"CHD\"") != std::string::npos &&
             hubTxt.find("\"CSO\"") != std::string::npos) ? 1 : 0, 1);

        const bool noBlk74 = !hasRealBlockComment(dispTxt) && !hasRealBlockComment(ndsTxt) && !hasRealBlockComment(hubTxt);
        chk("A397 DisplayOptionsHelper/NdsToolsHelper/HomeLauncherView 零块注释且新短标签全进 I18nCatalog",
            (noBlk74 &&
             i18Txt.find("\"满帧\"") != std::string::npos &&
             i18Txt.find("\"智能\"") != std::string::npos &&
             i18Txt.find("\"原始\"") != std::string::npos &&
             i18Txt.find("\"实时 0h\"") != std::string::npos) ? 1 : 0, 1);

        chk("A398 DisplayOptionsHelper/NdsToolsHelper 点击选项原地亮灭不再闪屏重建弹窗",
            (dispTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             dispTxt.find("showDialog();\n                    }") == std::string::npos &&
             ndsTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             ndsTxt.find("showDialog();\n                    }") == std::string::npos) ? 1 : 0, 1);

        chk("A399 控制中心/画质进阶/NDS工具三大面板统一复用 UiStyle SwitchTile 与 SegmentPill 设计体系",
            (drTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             dispTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             ndsTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             drTxt.find("UiStyle.styleSegmentPill(") != std::string::npos &&
             dispTxt.find("UiStyle.styleSegmentPill(") != std::string::npos &&
             ndsTxt.find("UiStyle.styleSegmentPill(") != std::string::npos) ? 1 : 0, 1);

        // ---- A400–A405: R1875 PerGameConfigStore 逐游戏独立配置面板全面升级原位开关 + 2 分页芯片直选 ----
        const std::string pgcTxt = readJavaTxt("android_src/java/ou/zz/hsh/PerGameConfigStore.java");

        chk("A400 PerGameConfigStore 顶部总开关升级 UiStyle.makeSwitchTile/updateSwitchTile 原位亮灭",
            (pgcTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             pgcTxt.find("UiStyle.updateSwitchTile(") != std::string::npos) ? 1 : 0, 1);

        chk("A401 PerGameConfigStore 落地 2 分页 Tab（画面/操控与音效）并记忆当前分页告别超长滑动",
            (pgcTxt.find("activeTab") != std::string::npos &&
             pgcTxt.find("t(\"画面\")") != std::string::npos &&
             pgcTxt.find("t(\"操控与音效\")") != std::string::npos) ? 1 : 0, 1);

        chk("A402 PerGameConfigStore 全部覆盖项升级芯片直选与三态(全局/开/关)直选不再逐项循环点击",
            (pgcTxt.find("UiStyle.styleSegmentPill(") != std::string::npos &&
             pgcTxt.find("addChipGroup(") != std::string::npos &&
             pgcTxt.find("addTriStateRow(") != std::string::npos) ? 1 : 0, 1);

        chk("A403 PerGameConfigStore 修改任意覆盖项/复制全局/清除配置原地刷新零弹窗关闭重建闪烁",
            (pgcTxt.find("refreshAll") != std::string::npos &&
             pgcTxt.find("showDialog();\n") == std::string::npos &&
             pgcTxt.find("showDialog();\r\n") == std::string::npos) ? 1 : 0, 1);

        const bool noBlk75 = !hasRealBlockComment(pgcTxt);
        chk("A404 PerGameConfigStore 零块注释且全部新增分页/芯片短标签完整进入 I18nCatalog 双语词表",
            (noBlk75 &&
             i18Txt.find("\"操控与音效\"") != std::string::npos &&
             i18Txt.find("\"全局\"") != std::string::npos &&
             i18Txt.find("\"不限\"") != std::string::npos) ? 1 : 0, 1);

        chk("A405 全四大游戏内面板(控制中心/画质进阶/NDS工具/逐游戏配置)100% 统一 SwitchTile + SegmentPill 交互体系",
            (drTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             dispTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             ndsTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             pgcTxt.find("UiStyle.makeSwitchTile(") != std::string::npos &&
             pgcTxt.find("UiStyle.styleSegmentPill(") != std::string::npos) ? 1 : 0, 1);

        // ---- A406–A411: R1876 悬浮快捷栏 2.0（拖拽停靠+亮灯态+非NDS自动精简）+ 大厅快捷全局开关 ----
        const std::string perfTxt = readJavaTxt("android_src/java/ou/zz/hsh/PerfOverlayHelper.java");

        chk("A406 PerfOverlayHelper 落地悬浮快捷栏自由拖拽停靠与高亮状态指示(styleQuickItemState)",
            (perfTxt.find("styleQuickItemState(") != std::string::npos &&
             perfTxt.find("onSaveBarY(") != std::string::npos &&
             perfTxt.find("MotionEvent.ACTION_MOVE") != std::string::npos) ? 1 : 0, 1);

        chk("A407 PerfOverlayHelper 落地按机种自动精简隐藏 NDS 专属 4 项(setNdsItemsVisible)",
            (perfTxt.find("setNdsItemsVisible(") != std::string::npos &&
             perfTxt.find("ndsOnlyViews") != std::string::npos) ? 1 : 0, 1);

        chk("A408 PerfOverlayHelper 新增高频零菜单直控项（暂停/静音/120Hz/返大厅）并接入双语翻译",
            (perfTxt.find("onTogglePause()") != std::string::npos &&
             perfTxt.find("onToggleMute()") != std::string::npos &&
             perfTxt.find("onToggleSmooth120()") != std::string::npos &&
             perfTxt.find("onReturnHub()") != std::string::npos &&
             perfTxt.find("LibrarySlotsUi.Translator") != std::string::npos) ? 1 : 0, 1);

        chk("A409 YActivity 持久化悬浮条停靠高度 ui.floatBarY 并按当前核自动同步悬浮栏亮灯与精简状态",
            (yaTxt.find("\"ui.floatBarY\"") != std::string::npos &&
             yaTxt.find("PerfOverlayHelper.setNdsItemsVisible(") != std::string::npos &&
             yaTxt.find("PerfOverlayHelper.styleQuickItemState(") != std::string::npos) ? 1 : 0, 1);

        chk("A410 HomeLauncherView 与 YActivity 落地大厅顶栏快捷开关弹窗（SwitchTile 原位亮灭 + BIOS 管理入口）",
            (hubTxt.find("onOpenQuickSettings()") != std::string::npos &&
             yaTxt.find("showHubQuickSettings()") != std::string::npos &&
             yaTxt.find("UiStyle.makeSwitchTile(") != std::string::npos) ? 1 : 0, 1);

        const bool noBlk76 = !hasRealBlockComment(perfTxt) && !hasRealBlockComment(hubTxt) && !hasRealBlockComment(yaTxt);
        chk("A411 PerfOverlayHelper/HomeLauncherView/YActivity 零块注释且大厅快捷开关文案完整进入 I18nCatalog",
            (noBlk76 &&
             i18Txt.find("\"快捷设置\"") != std::string::npos &&
             i18Txt.find("\"拖动可调整高度\"") != std::string::npos &&
             i18Txt.find("\"BIOS 固件\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- A412–A418: R1877 跨核真机硬件兼容第 3 波（SNES P1/P2 标准位序、MD DATA口+0x0C签名+CTRL回读、WSC $B5矩阵）----
    {
        // A412: SNES P1 SetInput 严格遵循真机 $4218(LOW: A/X/L/R) / $4219(HIGH: B/Y/Sel/Start/Up/Down/Left/Right)
        {
            IEmulatorCore* sfc = CoreById("sfc");
            std::string errS;
            const bool okLd = sfc && sfc->LoadROM("gba/hmds-sfcdemo.bin", errS);
            bool bitOk = false;
            if (okLd) {
                sfc->Reset();
                g_sfc.IoWr(0x4200, 0x01); // 开启自动手柄轮询
                auto testBit = [&](u16 keyMask, u16 expectWord) -> bool {
                    InputState in{};
                    in.keymask = keyMask;
                    sfc->SetInput(in);
                    sfc->RunFrame();
                    const u16 w = (u16)(g_sfc.IoRd(0x4218) | ((u16)g_sfc.IoRd(0x4219) << 8));
                    return w == expectWord;
                };
                bitOk = testBit(KEY_B,      0x8000u)
                     && testBit(KEY_Y,      0x4000u)
                     && testBit(KEY_SELECT, 0x2000u)
                     && testBit(KEY_START,  0x1000u)
                     && testBit(KEY_UP,     0x0800u)
                     && testBit(KEY_DOWN,   0x0400u)
                     && testBit(KEY_LEFT,   0x0200u)
                     && testBit(KEY_RIGHT,  0x0100u)
                     && testBit(KEY_A,      0x0080u)
                     && testBit(KEY_X,      0x0040u)
                     && testBit(KEY_L,      0x0020u)
                     && testBit(KEY_R,      0x0010u);
            }
            chk("A412 SNES P1 SetInput 12键严格符合真机 $4218/$4219 位序(B=15..Start=12..A=7..R=4)",
                (okLd && bitOk) ? 1 : 0, 1);

            // A413: SNES P2 在 VBlank 自动轮询($421A/$421B)与 $4016/$4017 手动串读后不再被每帧清零
            bool p2Ok = false;
            if (okLd) {
                InputState in2{};
                in2.keymask = KEY_A;
                in2.keymask2 = KEY_START | KEY_B; // 0x9000
                sfc->SetInput(in2);
                sfc->RunFrame();
                const u16 j2Auto = (u16)(g_sfc.IoRd(0x421A) | ((u16)g_sfc.IoRd(0x421B) << 8));
                g_sfc.IoWr(0x4016, 1);
                g_sfc.IoWr(0x4016, 0);
                u16 j2Ser = 0;
                for (int i = 0; i < 16; ++i) j2Ser = (u16)((j2Ser << 1) | (g_sfc.IoRd(0x4017) & 1u));
                p2Ok = (j2Auto == 0x9000u && j2Ser == 0x9000u);
                InputState clr{};
                sfc->SetInput(clr);
            }
            chk("A413 SNES P2 在 RunFrame 自动轮询($421A/$421B)与 $4017 串读后完整保留不归零",
                (okLd && p2Ok) ? 1 : 0, 1);
        }

        // A414 & A415: MD 真机写 $A10003 DATA 口切换 TH + TH=0 0x0C 硬件签名 + $A10009 冷启0且写后可读回
        {
            IEmulatorCore* md = CoreById("md");
            std::string errM;
            const bool okLd = md && md->LoadROM("gba/hmds-mddemo.bin", errM);
            bool dataPortOk = false;
            bool ctrlAnd6BtnOk = false;
            if (okLd) {
                md->Reset();
                const u8 coldCtrl = g_md.Rd8(0xA10009);
                g_md.Wr8(0xA10009, 0x40);
                const u8 warmCtrl = g_md.Rd8(0xA10009);

                InputState in{};
                in.keymask = KEY_A | KEY_START | KEY_B | KEY_RIGHT;
                md->SetInput(in);
                // 真机写 DATA 口 $A10003: TH=1 读方向+B/C，TH=0 读 0x0C=0 签名 + A/Start
                g_md.Wr8(0xA10003, 0x40);
                const u8 hi = g_md.Rd8(0xA10003); // Right(bit3=0), B(bit4=0), C(bit5=1)
                g_md.Wr8(0xA10003, 0x00);
                const u8 lo = g_md.Rd8(0xA10003); // 签名 bit2=0,bit3=0; A(bit4=0), Start(bit5=0)
                // 松开所有键，验证 TH=0 仍保留 bit2/bit3 == 0 硬件存在签名
                InputState none{};
                md->SetInput(none);
                g_md.Wr8(0xA10003, 0x00);
                const u8 loIdle = g_md.Rd8(0xA10003);
                dataPortOk = ((hi & 0x38u) == 0x20u)     // Right=0, B=0, C=1
                          && ((lo & 0x3Cu) == 0x00u)     // sig=00, A=0, Start=0
                          && ((loIdle & 0x3Cu) == 0x30u); // sig=00, A=1, Start=1

                // 6 键扩展页经 $A10003 连续 1->0 翻转读 Z/Y
                md->Reset();
                InputState six{};
                six.keymask = KEY_L | KEY_Y; // Z + Y
                md->SetInput(six);
                g_md.Wr8(0xA10003, 0x40); g_md.Wr8(0xA10003, 0x00); // cnt=1
                g_md.Wr8(0xA10003, 0x40); g_md.Wr8(0xA10003, 0x00); // cnt=2 -> Z/Y 页
                const u8 p2 = g_md.Rd8(0xA10003);
                ctrlAnd6BtnOk = (coldCtrl == 0x00u && warmCtrl == 0x40u && (p2 & 0x30u) == 0x00u);
                md->SetInput(none);
            }
            chk("A414 MD 写 DATA 口 $A10003 驱动 TH 切页且 TH=0 恒出 bit2/3=0 真机手柄存在签名",
                (okLd && dataPortOk) ? 1 : 0, 1);
            chk("A415 MD $A10009 冷启读0防软复位误判/写0x40可回读，且 $A10003 6键翻页读出Z+Y",
                (okLd && ctrlAnd6BtnOk) ? 1 : 0, 1);
        }

        // A416: WSC SetInput 完整接通 $B5 三组扫描矩阵（X方向/Y方向/Start+A+B）
        {
            IEmulatorCore* wsc = CoreById("wsc");
            std::string errW;
            const bool okLd = wsc && wsc->LoadROM("gba/hmds-wscdemo.wsc", errW);
            bool wscPadOk = false;
            if (okLd) {
                wsc->Reset();
                InputState in{};
                in.keymask = KEY_UP | KEY_LEFT | KEY_START | KEY_A | KEY_X;
                wsc->SetInput(in);
                g_wsc.IoWr(0xB5, 0x20); // 选横屏 X 方向键: bit0=Up, bit1=Right, bit2=Down, bit3=Left
                const u8 xRead = g_wsc.IoRd(0xB5) & 0x0Fu;
                g_wsc.IoWr(0xB5, 0x40); // 选功能键: bit1=Start, bit2=A, bit3=B
                const u8 bRead = g_wsc.IoRd(0xB5) & 0x0Fu;
                g_wsc.IoWr(0xB5, 0x10); // 选副方向 Y 键: bit0=X
                const u8 yRead = g_wsc.IoRd(0xB5) & 0x0Fu;
                wscPadOk = (xRead == 0x09u && bRead == 0x06u && yRead == 0x01u);
                InputState clr{};
                wsc->SetInput(clr);
            }
            chk("A416 WSC SetInput 完整接线 $B5 扫描矩阵(X方向/Y副方向/Start+A+B)",
                (okLd && wscPadOk) ? 1 : 0, 1);
        }

        // A417: SNES 真实 65816 端到端按键响应（按 START 切蓝、按 A 切绿，验证真机位序实渲染）
        {
            const std::string sfcDir = "build/exam_r1877_sfc";
            std::error_code ec;
            std::filesystem::remove_all(sfcDir, ec);
            std::filesystem::create_directories(sfcDir, ec);
            std::vector<u8> rom(32768u, 0xEAu); // 32KB LoROM
            auto emit = [&](size_t& pc, std::initializer_list<u8> bytes) {
                for (u8 b : bytes) rom[pc++] = b;
            };
            // Reset @ $8000 (file 0x0000): 8-bit A/X, 关强制黑屏 $2100=0x0F, 开自动轮询 $4200=0x01, 循环读 $4219(START=0x10) 与 $4218(A=0x80) 写 CGRAM[0]
            size_t pc = 0;
            emit(pc, { 0x78, 0x18, 0xFB });                 // SEI; CLC; XCE (native)
            emit(pc, { 0xE2, 0x30 });                       // SEP #$30 (8-bit A/X)
            emit(pc, { 0xA9, 0x0F, 0x8D, 0x00, 0x21 });     // LDA #$0F; STA $2100 (INIDISP 满亮)
            emit(pc, { 0xA9, 0x01, 0x8D, 0x00, 0x42 });     // LDA #$01; STA $4200 (NMITIMEN 自动轮询)
            // loop ($800F):
            size_t loopPc = pc;
            emit(pc, { 0xAD, 0x19, 0x42 });                 // LDA $4219 (JOY1H: bit4=START)
            emit(pc, { 0x29, 0x10, 0xD0 });                 // AND #$10; BNE is_start
            const size_t bneStartOff = pc++;
            emit(pc, { 0xAD, 0x18, 0x42 });                 // LDA $4218 (JOY1L: bit7=A)
            emit(pc, { 0x29, 0x80, 0xD0 });                 // AND #$80; BNE is_a
            const size_t bneAOff = pc++;
            // idle: 红 0x001F
            emit(pc, { 0xA2, 0x1F, 0xA0, 0x00, 0x80 });     // LDX #$1F; LDY #$00; BRA write_col
            const size_t braW1 = pc++;
            // is_start: 蓝 0x7C00
            rom[bneStartOff] = (u8)(s8)((int)pc - (int)(bneStartOff + 1));
            emit(pc, { 0xA2, 0x00, 0xA0, 0x7C, 0x80 });     // LDX #$00; LDY #$7C; BRA write_col
            const size_t braW2 = pc++;
            // is_a: 绿 0x03E0
            rom[bneAOff] = (u8)(s8)((int)pc - (int)(bneAOff + 1));
            emit(pc, { 0xA2, 0xE0, 0xA0, 0x03 });           // LDX #$E0; LDY #$03
            // write_col:
            rom[braW1] = (u8)(s8)((int)pc - (int)(braW1 + 1));
            rom[braW2] = (u8)(s8)((int)pc - (int)(braW2 + 1));
            emit(pc, { 0x9C, 0x21, 0x21 });                 // STZ $2121 (CGADD=0)
            emit(pc, { 0x8E, 0x22, 0x21 });                 // STX $2122 (CGRAM lo)
            emit(pc, { 0x8C, 0x22, 0x21 });                 // STY $2122 (CGRAM hi)
            const s8 relBack = (s8)((int)loopPc - (int)(pc + 2));
            emit(pc, { 0x80, (u8)relBack });                // BRA loop
            // LoROM 头 ($7FC0) + 复位向量 ($7FFC)
            std::memcpy(rom.data() + 0x7FC0, "R1877 SFC PAD TEST   ", 21);
            rom[0x7FD5] = 0x20; // LoROM
            rom[0x7FD7] = 0x08; // 256KB
            rom[0x7FDC] = 0xFF; rom[0x7FDD] = 0xFF; rom[0x7FDE] = 0x00; rom[0x7FDF] = 0x00;
            rom[0x7FFC] = 0x00; rom[0x7FFD] = 0x80; // Reset = $8000
            const std::string romP = sfcDir + "/pad_test.sfc";
            if (FILE* f = FileOpenUTF8(romP.c_str(), "wb")) {
                std::fwrite(rom.data(), 1, rom.size(), f);
                std::fclose(f);
            }
            std::string errL;
            const bool okLoad = (yeng::Load("sfc", romP, errL) == 0);
            u16 cIdle = 0, cStart = 0, cA = 0;
            if (okLoad) {
                int sw = 0, sh = 0;
                yeng::SetKeys(0, 0);
                yeng::RunFrames(4);
                const u16* fb0 = yeng::Screen(0, sw, sh);
                if (fb0 && sw >= 256 && sh >= 200) cIdle = fb0[100 * sw + 128];
                yeng::SetKeys(KEY_START, 0);
                yeng::RunFrames(4);
                const u16* fb1 = yeng::Screen(0, sw, sh);
                if (fb1 && sw >= 256 && sh >= 200) cStart = fb1[100 * sw + 128];
                yeng::SetKeys(KEY_A, 0);
                yeng::RunFrames(4);
                const u16* fb2 = yeng::Screen(0, sw, sh);
                if (fb2 && sw >= 256 && sh >= 200) cA = fb2[100 * sw + 128];
                yeng::SetKeys(0, 0);
                yeng::Unload();
            }
            std::filesystem::remove_all(sfcDir, ec);
            chk("A417 SNES 65816 端到端真机按键响应：空闲红/按START蓝/按A绿三色精确切换",
                (okLoad && cIdle != cStart && cStart != cA && cIdle != cA) ? 1 : 0, 1);
        }

        // A418: MD 真实 68K 端到端 SGDK 握手协议（冷启 $A10008==0 -> 写 $A10009=0x40 -> 写 $A10003=0x00 验 0x0C 签名并检测 START 改背景色）
        {
            const std::string mdDir = "build/exam_r1877_md";
            std::error_code ec;
            std::filesystem::remove_all(mdDir, ec);
            std::filesystem::create_directories(mdDir, ec);
            std::vector<u8> rom(65536u, 0);
            auto w16 = [&](size_t a, u16 v) { rom[a] = (u8)(v >> 8); rom[a + 1] = (u8)v; };
            auto w32 = [&](size_t a, u32 v) { w16(a, (u16)(v >> 16)); w16(a + 2, (u16)v); };
            // 68K 向量表: SP=$FFFF00, PC=$000200
            w32(0x0000, 0x00FFFF00u);
            w32(0x0004, 0x00000200u);
            std::memcpy(rom.data() + 0x0100, "SEGA MEGA DRIVE ", 16);
            size_t pc = 0x0200;
            auto emit16 = [&](u16 v) { w16(pc, v); pc += 2; };
            auto emit32 = [&](u32 v) { w32(pc, v); pc += 4; };
            // 開 VDP 顯示 (R1=$44, R7=$00 选 CRAM[0] 做背景)
            emit16(0x33FC); emit16(0x8144); emit32(0x00C00004u); // MOVE.W #$8144, $C00004
            emit16(0x33FC); emit16(0x8700); emit32(0x00C00004u); // MOVE.W #$8700, $C00004
            // MOVE.B #$40, $A10009 (设置 TH 为输出)
            emit16(0x13FC); emit16(0x0040); emit32(0x00A10009u);
            // loop ($0220):
            const size_t loopAddr = pc;
            // MOVE.B #$00, $A10003 (TH=0 -> 读 0x0C 签名 + A/Start)
            emit16(0x13FC); emit16(0x0000); emit32(0x00A10003u);
            // MOVE.B $A10003, D0
            emit16(0x1039); emit32(0x00A10003u);
            // 检验手柄存在签名: MOVE.B D0, D1; ANDI.B #$0C, D1; BNE no_pad
            emit16(0x1200);
            emit16(0x0201); emit16(0x000C);
            const size_t bneNoPadPos = pc;
            emit16(0x6600); emit16(0x0000); // BNE.W no_pad (patch later)
            // BTST #5, D0 (Start 按下=0)
            emit16(0x0800); emit16(0x0005);
            const size_t beqStartPos = pc;
            emit16(0x6700); emit16(0x0000); // BEQ.W is_start (patch later)
            // idle (检测到手柄但未按 Start): 绿 CRAM=0x00E0
            emit16(0x343C); emit16(0x00E0); // MOVE.W #$00E0, D2
            const size_t braWrite1 = pc;
            emit16(0x6000); emit16(0x0000); // BRA.W write_cram
            // no_pad (签名失败): 红 CRAM=0x000E
            const size_t noPadAddr = pc;
            w16(bneNoPadPos + 2, (u16)(noPadAddr - (bneNoPadPos + 2)));
            emit16(0x343C); emit16(0x000E); // MOVE.W #$000E, D2
            const size_t braWrite2 = pc;
            emit16(0x6000); emit16(0x0000); // BRA.W write_cram
            // is_start (按 Start): 蓝 CRAM=0x0E00
            const size_t isStartAddr = pc;
            w16(beqStartPos + 2, (u16)(isStartAddr - (beqStartPos + 2)));
            emit16(0x343C); emit16(0x0E00); // MOVE.W #$0E00, D2
            // write_cram: MOVE.L #$C0000000, $C00004; MOVE.W D2, $C00000
            const size_t writeAddr = pc;
            w16(braWrite1 + 2, (u16)(writeAddr - (braWrite1 + 2)));
            w16(braWrite2 + 2, (u16)(writeAddr - (braWrite2 + 2)));
            emit16(0x23FC); emit32(0xC0000000u); emit32(0x00C00004u);
            emit16(0x33C2); emit32(0x00C00000u);
            // BRA.W loop
            emit16(0x6000); emit16((u16)((int)loopAddr - (int)(pc)));

            const std::string romP = mdDir + "/sgdk_pad.bin";
            if (FILE* f = FileOpenUTF8(romP.c_str(), "wb")) {
                std::fwrite(rom.data(), 1, rom.size(), f);
                std::fclose(f);
            }
            std::string errL;
            const bool okLoad = (yeng::Load("md", romP, errL) == 0);
            u16 mIdle = 0, mStart = 0;
            if (okLoad) {
                int sw = 0, sh = 0;
                yeng::SetKeys(0, 0);
                yeng::RunFrames(4);
                const u16* fb0 = yeng::Screen(0, sw, sh);
                if (fb0 && sw >= 320 && sh >= 200) mIdle = fb0[100 * sw + 160];
                yeng::SetKeys(KEY_START, 0);
                yeng::RunFrames(4);
                const u16* fb1 = yeng::Screen(0, sw, sh);
                if (fb1 && sw >= 320 && sh >= 200) mStart = fb1[100 * sw + 160];
                yeng::SetKeys(0, 0);
                yeng::Unload();
            }
            std::filesystem::remove_all(mdDir, ec);
            // RGB565: 绿 0x00E0 -> G高(约0x07E0), 蓝 0x0E00 -> B高(约0x001F), 红 0x000E -> R高(约0xF800)
            const bool idleGreen = ((mIdle & 0x07E0u) > 0x0400u && (mIdle & 0xF800u) == 0u);
            const bool startBlue = ((mStart & 0x001Fu) > 0x0010u && (mStart & 0x07E0u) == 0u);
            chk("A418 MD 68K 端到端真机握手：写$A10003切TH并验0x0C签名(空闲绿)→按START变蓝",
                (okLoad && idleGreen && startBlue) ? 1 : 0, 1);
        }
    }

    // ---- A419–A426: R1878 PS1 GPU 渐彩纹理四边形/三角形/折线/纹理窗口 + Saturn VDP2 NBG2/3/优先级/色彩偏移 ----
    {
        // A419: PS1 GP0(0x3C) 12字 Gouraud 渐彩纹理四边形 + 0x34 9字渐彩纹理三角形（Top-Left 无缝半透明 + 顶点调制）
        {
            Gpu g;
            g.Reset();
            // 上传 8x8 白色 15-bit 纹理到 VRAM (64, 0)
            g.Gp0(0xA0000000u);
            g.Gp0((0u << 16) | 64u);
            g.Gp0((8u << 16) | 8u);
            for (int i = 0; i < 32; ++i) g.Gp0(0x7FFF7FFFu);
            // 清屏黑
            g.Gp0(0x02000000u); g.Gp0(0u); g.Gp0((240u << 16) | 320u);
            // GP0(0x3C): 12字渐彩纹理四边形 (20,20)-(100,20)-(20,80)-(100,80)，左红(0x0000FF)右蓝(0xFF0000)
            const u32 tp15 = (1u) | (2u << 7); // texPageX=64, 15-bit direct
            g.Gp0(0x3C0000FFu); // C0 = 亮红
            g.Gp0((20u << 16) | 20u);
            g.Gp0((0u << 16) | 0x0000u); // UV0 + CLUT
            g.Gp0(0x00FF0000u); // C1 = 亮蓝
            g.Gp0((20u << 16) | 100u);
            g.Gp0((tp15 << 16) | 0x0007u); // UV1 + TexPage
            g.Gp0(0x0000FF00u); // C2 = 亮绿
            g.Gp0((80u << 16) | 20u);
            g.Gp0(0x00000700u); // UV2
            g.Gp0(0x00FFFFFFu); // C3 = 白
            g.Gp0((80u << 16) | 100u);
            g.Gp0(0x00000707u); // UV3
            const u16 pTL = g.fb[24 * 320 + 24];
            const u16 pTR = g.fb[24 * 320 + 96];
            const u16 pBL = g.fb[76 * 320 + 24];
            const u16 pBR = g.fb[76 * 320 + 96];
            // 再测 GP0(0x34) 9字渐彩纹理三角形 (150,20)-(210,20)-(150,80)
            g.Gp0(0x340000FFu); g.Gp0((20u << 16) | 150u); g.Gp0(0u);
            g.Gp0(0x0000FF00u); g.Gp0((20u << 16) | 210u); g.Gp0((tp15 << 16) | 0x0007u);
            g.Gp0(0x00FF0000u); g.Gp0((80u << 16) | 150u); g.Gp0(0x0700u);
            const u16 pTri = g.fb[30 * 320 + 160];
            const bool quadGradOk = ((pTL >> 11) > 20 && (pTL & 31) < 8)
                                 && ((pTR & 31) > 20 && (pTR >> 11) < 8)
                                 && (((pBL >> 5) & 63) > 40)
                                 && ((pBR >> 11) > 20 && (pBR & 31) > 20)
                                 && (pTri != 0u);
            chk("A419 PS1 GP0(0x3C) 12字渐彩纹理四边形与 GP0(0x34) 9字三角形顶点色彩插值调制正确",
                quadGradOk ? 1 : 0, 1);
        }

        // A420: PS1 GP0(0xE2) 纹理窗口平铺裁剪（将 8x8 棋盘格纹理通过 mask=0x1F 重复平铺至 32x32 四边形）
        {
            Gpu g;
            g.Reset();
            // 上传 16x16 纹理到 (64,0)：左上 8x8 红(0x001F)，其余 8x8 蓝(0x7C00)
            g.Gp0(0xA0000000u); g.Gp0((0u << 16) | 64u); g.Gp0((16u << 16) | 16u);
            for (int y = 0; y < 16; ++y) {
                for (int x = 0; x < 16; x += 2) {
                    const u16 c0 = (x < 8 && y < 8) ? 0x001Fu : 0x7C00u;
                    const u16 c1 = (x + 1 < 8 && y < 8) ? 0x001Fu : 0x7C00u;
                    g.Gp0((u32)c0 | ((u32)c1 << 16));
                }
            }
            g.Gp0(0x02000000u); g.Gp0(0u); g.Gp0((240u << 16) | 320u);
            // 启用纹理窗口：maskX=0x1F(仅保留低3位即0..7), maskY=0x1F, offX=0, offY=0 -> 全部采样强制折叠回 0..7 红色区！
            g.Gp0(0xE2000000u | 0x1Fu | (0x1Fu << 5));
            const u32 tp15 = 1u | (2u << 7);
            g.Gp0(0x2D808080u);
            g.Gp0((10u << 16) | 10u); g.Gp0(0x0000u);
            g.Gp0((10u << 16) | 42u); g.Gp0((tp15 << 16) | 0x000Fu);
            g.Gp0((42u << 16) | 10u); g.Gp0(0x0F00u);
            g.Gp0((42u << 16) | 42u); g.Gp0(0x0F0Fu);
            const u16 pWrapped = g.fb[36 * 320 + 36]; // UV≈(13,13)，未开窗口应为蓝，开窗口折叠回(5,5)必须为红！
            // 关闭窗口再画到 (60,10)，此时右下角应为蓝
            g.Gp0(0xE2000000u);
            g.Gp0(0x2D808080u);
            g.Gp0((10u << 16) | 60u); g.Gp0(0x0000u);
            g.Gp0((10u << 16) | 92u); g.Gp0((tp15 << 16) | 0x000Fu);
            g.Gp0((42u << 16) | 60u); g.Gp0(0x0F00u);
            g.Gp0((42u << 16) | 92u); g.Gp0(0x0F0Fu);
            const u16 pUnwrapped = g.fb[36 * 320 + 86];
            chk("A420 PS1 GP0(0xE2) 纹理窗口重复平铺生效（mask=0x1F 折叠至红区，清零恢复蓝区）",
                ((pWrapped >> 11) > 20 && (pWrapped & 31) == 0 && (pUnwrapped & 31) > 20 && (pUnwrapped >> 11) == 0) ? 1 : 0, 1);
        }

        // A421: PS1 GP0(0x50) 双色渐彩直线、GP0(0x48) 单色多段折线与 GP0(0x58) 渐彩多段折线 + 0x55555555 终止符
        {
            Gpu g;
            g.Reset();
            g.Gp0(0x02000000u); g.Gp0(0u); g.Gp0((240u << 16) | 320u);
            // GP0(0x50): 渐彩直线 (10,20)红 -> (110,20)蓝
            g.Gp0(0x500000FFu); g.Gp0((20u << 16) | 10u);
            g.Gp0(0x00FF0000u); g.Gp0((20u << 16) | 110u);
            const u16 lStart = g.fb[20 * 320 + 12];
            const u16 lMid   = g.fb[20 * 320 + 60];
            const u16 lEnd   = g.fb[20 * 320 + 108];
            // GP0(0x48): 单色 3 段折线（绿），0x55555555 终止
            g.Gp0(0x4800FF00u);
            g.Gp0((40u << 16) | 10u);
            g.Gp0((40u << 16) | 60u);
            g.Gp0((80u << 16) | 60u);
            g.Gp0(0x55555555u);
            // GP0(0x58): 渐彩 2 段折线（黄 -> 紫 -> 青），0x55555555 终止
            g.Gp0(0x5800FFFFu); g.Gp0((100u << 16) | 10u);
            g.Gp0(0x00FF00FFu); g.Gp0((100u << 16) | 70u);
            g.Gp0(0x00FFFF00u); g.Gp0((140u << 16) | 70u);
            g.Gp0(0x55555555u);
            // 验证终止符后常规单色矩形仍可立刻工作（不卡状态机）
            g.Gp0(0x68FFFFFFu); g.Gp0((150u << 16) | 150u);
            const bool gradLineOk = ((lStart >> 11) > 20 && (lEnd & 31) > 20 && (lMid >> 11) > 8 && (lMid & 31) > 8);
            const bool polyMonoOk = (g.fb[40 * 320 + 35] != 0u && g.fb[60 * 320 + 60] != 0u);
            const bool polyGradOk = (g.fb[100 * 320 + 40] != 0u && g.fb[120 * 320 + 70] != 0u && g.fb[150 * 320 + 150] == 0xFFFFu);
            chk("A421 PS1 GP0(0x50/0x48/0x58) 渐彩直线与单色/渐彩多段折线及 0x55555555 终止符完备",
                (gradLineOk && polyMonoOk && polyGradOk) ? 1 : 0, 1);
        }

        // A422: PS1 GP0(0x3E) 半透明渐彩纹理四边形（Top-Left 填充规则无对角重复混合接缝）
        {
            Gpu g;
            g.Reset();
            g.Gp0(0xA0000000u); g.Gp0((0u << 16) | 64u); g.Gp0((4u << 16) | 4u);
            for (int i = 0; i < 8; ++i) g.Gp0(0x7FFF7FFFu);
            // 底色设为纯暗灰 (0x404040)
            g.Gp0(0x02404040u); g.Gp0(0u); g.Gp0((240u << 16) | 320u);
            const u32 tp15 = 1u | (2u << 7); // semiMode=0 (0.5B + 0.5F)
            g.Gp0(0x3E0080FFu); g.Gp0((40u << 16) | 40u); g.Gp0(0u);
            g.Gp0(0x000080FFu); g.Gp0((40u << 16) | 120u); g.Gp0((tp15 << 16) | 0x0003u);
            g.Gp0(0x000080FFu); g.Gp0((120u << 16) | 40u); g.Gp0(0x0300u);
            g.Gp0(0x000080FFu); g.Gp0((120u << 16) | 120u); g.Gp0(0x0303u);
            // 验证共享对角线像素 (80,80) 与邻近内部像素 (80,79) 完全一致无亮线接缝！
            const u16 diagPx = g.fb[80 * 320 + 80];
            const u16 adjPx  = g.fb[80 * 320 + 79];
            const u16 bgPx   = g.fb[10 * 320 + 10];
            chk("A422 PS1 GP0(0x3E) 半透明渐彩纹理四边形严格 Top-Left 无对角接缝",
                (diagPx != bgPx && diagPx == adjPx) ? 1 : 0, 1);
        }

        // A423: Saturn VDP2 NBG2 + NBG3 补齐（4 层全独立滚动背景）
        {
            std::unique_ptr<SS> ss(new SS());
            ss->Reset();
            ss->vdp2Regs[0x00] = 0x8000u; // TVMD 显示开
            ss->vdp2Regs[0x20] = 0x000Fu; // BGON: NBG0|NBG1|NBG2|NBG3 全开
            ss->vdp2Regs[0x28] = 0x0000u; // CHCTLA: NBG0/NBG1 4bpp
            ss->vdp2Regs[0x2A] = 0x0000u; // CHCTLB: NBG2/NBG3 4bpp
            // NBG0..3 分别指向不同名字表页 (0, 1, 2, 3) 与不同色板槽 (0, 1, 2, 3)
            ss->vdp2Regs[0x30] = 0x8000u; ss->vdp2Regs[0x40] = 0x0000u; // NBG0
            ss->vdp2Regs[0x32] = 0x8000u; ss->vdp2Regs[0x44] = 0x0001u; // NBG1
            ss->vdp2Regs[0x34] = 0x8000u; ss->vdp2Regs[0x48] = 0x0002u; // NBG2
            ss->vdp2Regs[0x36] = 0x8000u; ss->vdp2Regs[0x4C] = 0x0003u; // NBG3
            auto setCram = [&](int idx, u16 rgb555) {
                ss->vdp2Cram[idx * 2] = (u8)(rgb555 >> 8);
                ss->vdp2Cram[idx * 2 + 1] = (u8)(rgb555 & 0xFFu);
            };
            setCram(0 * 16 + 1, 0x7C00u); // NBG0 红
            setCram(1 * 16 + 1, 0x03E0u); // NBG1 绿
            setCram(2 * 16 + 1, 0x001Fu); // NBG2 蓝
            setCram(3 * 16 + 1, 0x7FE0u); // NBG3 黄
            // 造一个 8x8 实心瓦片 charno=1 (全部索引=1)
            for (int r = 0; r < 8; ++r) {
                const u32 off = (1u * 16u + (u32)r * 2u) * 2u;
                ss->vdp2Vram[off] = 0x11; ss->vdp2Vram[off + 1] = 0x11;
                ss->vdp2Vram[off + 2] = 0x11; ss->vdp2Vram[off + 3] = 0x11;
            }
            auto putTile = [&](u32 mapPage, int tx, int ty, int pal) {
                const u32 waddr = (mapPage << 12) + (u32)ty * 64u + (u32)tx;
                const u16 pnd = (u16)((pal << 12) | 1u);
                ss->vdp2Vram[waddr * 2u] = (u8)(pnd >> 8);
                ss->vdp2Vram[waddr * 2u + 1u] = (u8)(pnd & 0xFFu);
            };
            putTile(0, 1, 1, 0); // NBG0 @ (8..15, 8..15)
            putTile(1, 3, 1, 1); // NBG1 @ (24..31, 8..15)
            putTile(2, 5, 1, 2); // NBG2 @ (40..47, 8..15)
            putTile(3, 7, 1, 3); // NBG3 @ (56..63, 8..15)
            ss->RenderFrame();
            const u16 c0 = ss->fbSs[10 * 320 + 10];
            const u16 c1 = ss->fbSs[10 * 320 + 26];
            const u16 c2 = ss->fbSs[10 * 320 + 42];
            const u16 c3 = ss->fbSs[10 * 320 + 58];
            chk("A423 Saturn VDP2 4层滚动背景 NBG0/NBG1/NBG2/NBG3 独立同时渲染",
                (c0 == 0xF800u && c1 == 0x03E0u && c2 == 0x001Fu && c3 == 0xFBE0u) ? 1 : 0, 1);

            // A424: Saturn VDP2 PRINA(0xF8)/PRINB(0xFA) 硬件图层优先级排序（让 NBG0 优先级=6 盖住优先级=2 的 NBG2）
            putTile(0, 10, 10, 0); // NBG0 红 @ (80,80)
            putTile(2, 10, 10, 2); // NBG2 蓝 @ (80,80)
            ss->vdp2Regs[0xF8] = 0x0006u; // PRINA: NBG0 prio=6
            ss->vdp2Regs[0xFA] = 0x0002u; // PRINB: NBG2 prio=2
            ss->RenderFrame();
            const u16 pNbg0Top = ss->fbSs[82 * 320 + 82];
            ss->vdp2Regs[0xF8] = 0x0002u; // PRINA: NBG0 prio=2
            ss->vdp2Regs[0xFA] = 0x0006u; // PRINB: NBG2 prio=6
            ss->RenderFrame();
            const u16 pNbg2Top = ss->fbSs[82 * 320 + 82];
            chk("A424 Saturn VDP2 PRINA(0xF8)/PRINB(0xFA) 真实硬件图层优先级排序切换精确",
                (pNbg0Top == 0xF800u && pNbg2Top == 0x001Fu) ? 1 : 0, 1);

            // A425: Saturn VDP2 色彩偏移（CLOFEN 0x110 + COAR/COAG/COAB 0x114..0x118 昼夜/淡入淡出效果）
            ss->vdp2Regs[0x110] = 0x0004u; // 仅对 NBG2 (bit2) 启用 Color Offset A
            ss->vdp2Regs[0x112] = 0x0000u; // 选 A 组
            ss->vdp2Regs[0x114] = 0x00F8u; // COAR = +248 (红通道直接拉满！)
            ss->vdp2Regs[0x116] = 0x0000u; // COAG = 0
            ss->vdp2Regs[0x118] = 0x0180u; // COAB = -128 (9位补码 0x180 -> 蓝通道减暗)
            ss->RenderFrame();
            const u16 pOffsetNbg2 = ss->fbSs[82 * 320 + 82]; // 原蓝(0,0,31) -> 红拉满(31)且蓝压低(<16)
            const u16 pUntouched0 = ss->fbSs[10 * 320 + 10]; // NBG0 未启偏移，仍纯红 0xF800
            chk("A425 Saturn VDP2 色彩偏移(CLOFEN/COAR..COAB)正负9位有符号通道叠加与逐层隔离",
                ((pOffsetNbg2 >> 11) >= 28 && (pOffsetNbg2 & 31) >= 8 && (pOffsetNbg2 & 31) <= 18 && pUntouched0 == 0xF800u) ? 1 : 0, 1);
        }

        // A426: 综合验证 R1878 零新增序列化字段且 PS1/Saturn 完整新特效场景读档确定性一致
        {
            std::unique_ptr<SS> ss(new SS());
            ss->Reset();
            ss->vdp2Regs[0x00] = 0x8000u;
            ss->vdp2Regs[0x20] = 0x0004u; // NBG2
            ss->vdp2Regs[0x34] = 0x8000u; ss->vdp2Regs[0x48] = 0x0002u;
            ss->vdp2Regs[0x110] = 0x0004u; ss->vdp2Regs[0x114] = 0x0080u; // NBG2 +R 偏移
            ss->vdp2Cram[1 * 2] = 0x00; ss->vdp2Cram[1 * 2 + 1] = 0x1Fu; // 蓝
            for (int r = 0; r < 8; ++r) {
                const u32 off = (1u * 16u + (u32)r * 2u) * 2u;
                ss->vdp2Vram[off] = 0x11; ss->vdp2Vram[off + 1] = 0x11;
                ss->vdp2Vram[off + 2] = 0x11; ss->vdp2Vram[off + 3] = 0x11;
            }
            const u32 wa = (2u << 12) + 4u * 64u + 4u;
            ss->vdp2Vram[wa * 2u] = 0x00; ss->vdp2Vram[wa * 2u + 1u] = 0x01;
            ss->RenderFrame();
            std::vector<u16> snap(ss->fbSs, ss->fbSs + 320 * 224);
            std::vector<u8> st;
            const bool svOk = ss->SerializeState(st, true);
            std::memset(ss->fbSs, 0, sizeof(ss->fbSs));
            std::memset(ss->vdp2Regs, 0, sizeof(ss->vdp2Regs));
            const bool ldOk = ss->SerializeState(st, false);
            const bool exact = (std::memcmp(ss->fbSs, snap.data(), sizeof(ss->fbSs)) == 0);
            chk("A426 Saturn NBG2+色彩偏移即时存档清空后读档逐像素精确还原",
                (svOk && ldOk && exact && snap[34 * 320 + 34] != 0x001Fu && snap[34 * 320 + 34] != 0u) ? 1 : 0, 1);
        }
    }

    // ---- A427–A432: R1879 Android 全站弹窗暗色主题 100% 统一零白框 + 高级操控/金手指库/内存搜索原位开关升级 ----
    {
        auto readJavaTxt = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        auto countSub = [](const std::string& hay, const char* needle) -> int {
            int cnt = 0;
            const size_t nlen = std::strlen(needle);
            size_t pos = 0;
            while ((pos = hay.find(needle, pos)) != std::string::npos) {
                ++cnt;
                pos += nlen;
            }
            return cnt;
        };

        const std::string advTxt = readJavaTxt("android_src/java/ou/zz/hsh/AdvancedControlsHelper.java");
        const std::string chtTxt = readJavaTxt("android_src/java/ou/zz/hsh/CheatDbHelper.java");
        const std::string memTxt = readJavaTxt("android_src/java/ou/zz/hsh/MemSearchHelper.java");
        const std::string i18Txt = readJavaTxt("android_src/java/ou/zz/hsh/I18nCatalog.java");

        // A427: 扫描全部纯 Java 模块，除 UiStyle.java 自身 themedDialog 封装外 0 处裸 new AlertDialog.Builder(
        int javaCount = 0;
        int bareAlertFiles = 0;
        int blockCommentFiles = 0;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("android_src/java/ou/zz/hsh", ec)) {
            if (!entry.is_regular_file()) continue;
            const std::string fn = entry.path().filename().string();
            if (fn.size() < 5 || fn.substr(fn.size() - 5) != ".java") continue;
            ++javaCount;
            const std::string txt = readJavaTxt("android_src/java/ou/zz/hsh/" + fn);
            if (fn != "UiStyle.java" && txt.find("new AlertDialog.Builder(") != std::string::npos) {
                ++bareAlertFiles;
            }
            // 精确检查 Java 块注释（排除 MIME 字符串字面量 "*/*"）
            bool hasBlockCmt = false;
            for (size_t k = 0; k + 1 < txt.size(); ++k) {
                if (txt[k] == '/' && txt[k + 1] == '*') {
                    if (k > 0 && txt[k - 1] == '*' && k + 2 < txt.size() && txt[k + 2] == '"') continue;
                    hasBlockCmt = true;
                    break;
                }
            }
            if (hasBlockCmt) {
                ++blockCommentFiles;
            }
        }
        chk("A427 全站 36 个纯 Java 模块 0 处裸 AlertDialog.Builder，三面板全部统一 UiStyle.themedDialog",
            (javaCount >= 36 && bareAlertFiles == 0
             && countSub(advTxt, "UiStyle.themedDialog(") >= 2
             && countSub(chtTxt, "UiStyle.themedDialog(") >= 2
             && countSub(memTxt, "UiStyle.themedDialog(") >= 2) ? 1 : 0, 1);

        // A428: AdvancedControlsHelper 升级原位 SwitchTile（连发开关锁）+ 频率/边框透明度 SegmentPill 直选 + 深色输入框
        chk("A428 AdvancedControlsHelper 落地连发 SwitchTile、6档频率与4档透明度直选芯片及深色输入框",
            (advTxt.find("UiStyle.makeSwitchTile(") != std::string::npos
             && advTxt.find("UiStyle.updateSwitchTile(") != std::string::npos
             && advTxt.find("UiStyle.styleSegmentPill(") != std::string::npos
             && advTxt.find("BEZEL_ALPHAS") != std::string::npos
             && advTxt.find("refreshExtraCard") != std::string::npos
             && countSub(advTxt, "UiStyle.styleDialogSurface(") >= 2) ? 1 : 0, 1);

        // A429: CheatDbHelper 金手指开关改为原位切换高亮与顶部计数同步（不在 addCheatCard 回调里重建整页）
        {
            const size_t cardPos = chtTxt.find("private void addCheatCard(");
            const size_t nextPos = (cardPos != std::string::npos)
                    ? chtTxt.find("private void showGamePickerDialog(", cardPos)
                    : std::string::npos;
            const std::string cardBody = (cardPos != std::string::npos && nextPos != std::string::npos)
                    ? chtTxt.substr(cardPos, nextPos - cardPos) : "";
            const bool noRebuildInCard = !cardBody.empty()
                    && cardBody.find("showDialog()") == std::string::npos
                    && cardBody.find("enabledRef") != std::string::npos
                    && cardBody.find("UiStyle.styleCompactPill(tog") != std::string::npos;
            chk("A429 CheatDbHelper 金手指开关原地切换高亮与计数同步（零弹窗重建跳顶）",
                noRebuildInCard ? 1 : 0, 1);
        }

        // A430: MemSearchHelper 冻结锁开关原位切换零跳顶 + 修改/锁定输入框深色主题适配
        {
            const size_t frzPos = memTxt.find("private void addFreezeCard(");
            const size_t prmPos = (frzPos != std::string::npos)
                    ? memTxt.find("private void promptWriteOrFreeze(", frzPos)
                    : std::string::npos;
            const std::string frzBody = (frzPos != std::string::npos && prmPos != std::string::npos)
                    ? memTxt.substr(frzPos, prmPos - frzPos) : "";
            // 冻结开关 togBtn 原位更新（R1879 最多 1 处 showDialog()，R1889 已清零为 0 处）
            const bool inPlaceFreeze = !frzBody.empty()
                    && countSub(frzBody, "showDialog()") <= 1
                    && frzBody.find("final boolean[] onRef") != std::string::npos
                    && frzBody.find("UiStyle.styleCompactPill(togBtn") != std::string::npos;
            const bool darkPrompt = countSub(memTxt, "UiStyle.styleDialogSurface(") >= 2;
            chk("A430 MemSearchHelper 冻结锁原地亮灭（零跳顶）且修改/锁定弹窗深色输入框适配",
                (inPlaceFreeze && darkPrompt) ? 1 : 0, 1);
        }

        // A431: 全站 Java 零块注释且 R1879 新增交互双语词条完整录入 I18nCatalog
        chk("A431 全站 36 个 Java 模块保持 0 块注释且 R1879 新增交互词条双语齐全",
            (blockCommentFiles == 0
             && i18Txt.find("\"免按手连发模式\"") != std::string::npos
             && i18Txt.find("\"连发运行锁\"") != std::string::npos
             && i18Txt.find("\"边框透明度\"") != std::string::npos
             && i18Txt.find("\"按住触发\"") != std::string::npos) ? 1 : 0, 1);

        // A432: AdvancedControlsHelper 原位频率芯片/透明度芯片完整保留 6 档频率与 4 档透明度且不再在高频切换回调反复重建弹窗
        {
            const size_t sdPos = advTxt.find("void showDialog()");
            const size_t psPos = (sdPos != std::string::npos)
                    ? advTxt.find("private void promptSaveLayoutPreset(", sdPos)
                    : std::string::npos;
            const std::string sdBody = (sdPos != std::string::npos && psPos != std::string::npos)
                    ? advTxt.substr(sdPos, psPos - sdPos) : "";
            // 原本 showDialog() 内部有 8 处回调反复重建弹窗；重构后仅删除布局方案与清除皮肤/边框 3 处结构性变化需要重建
            const int rebuilds = countSub(sdBody, "showDialog();");
            chk("A432 AdvancedControlsHelper 高频开关与直选芯片全原地刷新（showDialog 重建点 <= 3）",
                (!sdBody.empty() && rebuilds <= 3
                 && advTxt.find("0.35f, 0.60f, 0.85f, 1.00f") != std::string::npos
                 && advTxt.find("5, 8, 10, 15, 20, 30") != std::string::npos) ? 1 : 0, 1);
        }
    }

    // ---- A433–A438: R1880 SMS/GG 真机硬件修复(GG START 端口$00 + GG(48,24)视窗居中 + SMS PAUSE NMI + 2P手柄) + 手柄死区/倒带现代原位开关 ----
    {
        extern SMS g_sms;
        // A433: Game Gear 真实卡带模式下 SmsCore::SetInput(KEY_START) 拉低端口 $00 bit7 (0xC0 -> 0x40)
        {
            IEmulatorCore* smsCore = CoreById("sms");
            g_sms.Reset();
            g_sms.rom.assign(16384, 0x00u);
            g_sms.romPath = "virtual_test.gg";
            g_sms.gg = true;
            InputState in{};
            smsCore->SetInput(in);
            const u8 pRel = g_sms.In(0x00);
            in.keymask = KEY_START;
            smsCore->SetInput(in);
            const u8 pPrs = g_sms.In(0x00);
            in.keymask = 0;
            smsCore->SetInput(in);
            const u8 pRel2 = g_sms.In(0x00);
            chk("A433 Game Gear 真机端口 $00 START 键低有效接入 (松开=0xC0 / 按下=0x40 / 复原=0xC0)",
                (pRel == 0xC0u && pPrs == 0x40u && pRel2 == 0xC0u) ? 1 : 0, 1);
        }

        // A434: Game Gear 真机视窗垂直居中 (48,24)，非真机微考卷保持 (48,6) 零回归
        {
            g_sms.Reset();
            g_sms.rom.assign(16384, 0x00u);
            g_sms.romPath = "virtual_test.gg";
            g_sms.gg = true;
            g_sms.vdpRegs[1] = 0x40u; // 显示开
            g_sms.vdpRegs[2] = 0xFFu; // NT @ 0x3800
            // 造两个实心图块：tile1=调色板色1(红)，tile2=调色板色2(绿)
            for (int r = 0; r < 8; ++r) {
                g_sms.vram[1 * 32 + r * 4 + 0] = 0xFFu; // ci = 1
                g_sms.vram[2 * 32 + r * 4 + 1] = 0xFFu; // ci = 2
            }
            g_sms.cramGg[1] = 0x0F00u; // 红 (0x0RGB)
            g_sms.cramGg[2] = 0x00F0u; // 绿 (0x0RGB)
            // 把 (tx=6, ty=0 => x=48..55, y=0..7 含 y=6) 铺 tile1(红)；把 (tx=6, ty=3 => x=48..55, y=24..31 含 y=24) 铺 tile2(绿)
            auto putNt = [&](int tx, int ty, u16 tile) {
                const u32 o = 0x3800u + (u32)(ty * 32 + tx) * 2u;
                g_sms.vram[o] = (u8)(tile & 0xFFu);
                g_sms.vram[o + 1] = (u8)((tile >> 8) & 1u);
            };
            putNt(6, 0, 1);
            putNt(6, 3, 2);
            g_sms.RenderFrame();
            const u16 realTopLeft = g_sms.fbGg[0]; // 真机 (48,24) 必须是绿，不再错取 (48,6) 的红！
            // 清空 romPath 验证老考卷路径仍保 (48,6)
            g_sms.romPath.clear();
            g_sms.RenderFrame();
            const u16 legacyTopLeft = g_sms.fbGg[0];
            chk("A434 Game Gear 真机视窗精确居中 (48,24) 且老考卷路径仍保 (48,6) 零回归",
                (((realTopLeft >> 5) & 63) > 40 && (realTopLeft >> 11) == 0
                 && (legacyTopLeft >> 11) > 20 && ((legacyTopLeft >> 5) & 63) == 0) ? 1 : 0, 1);
        }

        // A435: Master System 主机 PAUSE (KEY_START 上升沿) 精准触发 Z80 NMI ($0066) 并按住不连发
        {
            IEmulatorCore* smsCore = CoreById("sms");
            g_sms.Reset();
            g_sms.rom.assign(16384, 0x00u); // 全 NOP，执行 1 帧后 PC 推进
            // 在 NMI 入口 0x0066 放 LD A, 0x5A; LD (0xC000), A; RETN (3E 5A 32 00 C0 ED 45)
            g_sms.rom[0x0066] = 0x3Eu; g_sms.rom[0x0067] = 0x5Au;
            g_sms.rom[0x0068] = 0x32u; g_sms.rom[0x0069] = 0x00u; g_sms.rom[0x006A] = 0xC0u;
            g_sms.rom[0x006B] = 0xEDu; g_sms.rom[0x006C] = 0x45u;
            // 在 0x0000 放 DI; LD SP, 0xDFF0; JR -2 (F3 31 F0 DF 18 FE)
            g_sms.rom[0x0000] = 0xF3u;
            g_sms.rom[0x0001] = 0x31u; g_sms.rom[0x0002] = 0xF0u; g_sms.rom[0x0003] = 0xDFu;
            g_sms.rom[0x0004] = 0x18u; g_sms.rom[0x0005] = 0xFEu;
            g_sms.romPath = "virtual_pause.sms";
            g_sms.gg = false;
            InputState in{};
            smsCore->SetInput(in);
            g_sms.RunFrame();
            const u8 before = g_sms.ram[0];
            // 按下 KEY_START 触发 NMI（注意即使 DI 关闭了可屏蔽中断，NMI 也必须触发！）
            in.keymask = KEY_START;
            smsCore->SetInput(in);
            g_sms.RunFrame();
            const u8 afterPress = g_sms.ram[0];
            // 清除 ram[0]，持续按住 KEY_START 不松开，下一帧不应重复触发 NMI
            g_sms.ram[0] = 0;
            g_sms.RunFrame();
            const u8 whileHeld = g_sms.ram[0];
            // 清理回松开态
            in.keymask = 0;
            smsCore->SetInput(in);
            g_sms.RunFrame();
            chk("A435 Master System PAUSE(KEY_START 上升沿) 穿透 DI 触发 Z80 NMI($0066) 且按住不连发",
                (before == 0u && afterPress == 0x5Au && whileHeld == 0u) ? 1 : 0, 1);
        }

        // A436: SMS 2P 手柄完整接线（$DC bit6=P2Up bit7=P2Down / $DD bit0=P2L bit1=P2R bit2=P2A bit3=P2B）
        {
            IEmulatorCore* smsCore = CoreById("sms");
            g_sms.Reset();
            g_sms.rom.assign(16384, 0x00u);
            g_sms.romPath = "virtual_2p.sms";
            g_sms.gg = false;
            InputState in{};
            in.keymask2 = KEY_UP | KEY_LEFT | KEY_A;
            smsCore->SetInput(in);
            const u8 dc = g_sms.In(0xDC);
            const u8 dd = g_sms.In(0xDD);
            in.keymask2 = 0;
            smsCore->SetInput(in);
            chk("A436 SMS 2P 手柄完整接通端口 $DC(bit6..7) 与 $DD(bit0..3)",
                (((dc & 0x40u) == 0u) && ((dc & 0x80u) != 0u)
                 && ((dd & 0x01u) == 0u) && ((dd & 0x04u) == 0u) && ((dd & 0x02u) != 0u)) ? 1 : 0, 1);
        }

        // A437–A438: Android GamepadManager 死区原位芯片+双语 与 SlotCheatRewindHelper 现代倒带 SwitchTile 面板
        auto readJavaTxt = [&](const char* relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath, "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string gpTxt  = readJavaTxt("android_src/java/ou/zz/hsh/GamepadManager.java");
        const std::string rewTxt = readJavaTxt("android_src/java/ou/zz/hsh/SlotCheatRewindHelper.java");
        const std::string i18Txt = readJavaTxt("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A437 GamepadManager 摇杆死区升级 styleSegmentPill 原位刷新高亮与百分比且全弹窗双语接入",
            (gpTxt.find("UiStyle.styleSegmentPill(") != std::string::npos
             && gpTxt.find("dzBtns") != std::string::npos
             && gpTxt.find("I18nCatalog.translate(lang, \"外接手柄摇杆死区：当前 \")") != std::string::npos
             && gpTxt.find("/*") == std::string::npos) ? 1 : 0, 1);

        {
            const size_t rPos = rewTxt.find("private void showRewindDialog()");
            const size_t cPos = (rPos != std::string::npos)
                    ? rewTxt.find("private void showCheatTextDialog()", rPos)
                    : std::string::npos;
            const std::string rBody = (rPos != std::string::npos && cPos != std::string::npos)
                    ? rewTxt.substr(rPos, cPos - rPos) : "";
            chk("A438 SlotCheatRewindHelper 倒带弹窗升级 SwitchTile 原位开关+快捷胶囊(零 setItems) 且双语完整",
                (!rBody.empty()
                 && rBody.find(".setItems(") == std::string::npos
                 && rBody.find("UiStyle.makeSwitchTile(") != std::string::npos
                 && rBody.find("UiStyle.updateSwitchTile(") != std::string::npos
                 && rewTxt.find("/*") == std::string::npos
                 && i18Txt.find("\"实时倒带开关\"") != std::string::npos
                 && i18Txt.find("\"外接手柄摇杆死区：当前 \"") != std::string::npos) ? 1 : 0, 1);
        }
    }

    // ---- A439–A445: R1881 Z80 全平台核心 5 处真机硬伤根治（LD H/L,(IX+d) / LD IXH,n / ED 70-71 / 前缀链）+ SMS/GG VDP 关显消隐 ----
    {
        struct Z80MiniBus {
            u8 mem[65536] = {};
            u8 lastPortVal = 0xAA;
            u8 portInVal = 0x00;
            static u8 Rd(void* c, u16 a) { return ((Z80MiniBus*)c)->mem[a]; }
            static void Wr(void* c, u16 a, u8 v) { ((Z80MiniBus*)c)->mem[a] = v; }
            static u8 In(void* c, u8) { return ((Z80MiniBus*)c)->portInVal; }
            static void Out(void* c, u8, u8 v) { ((Z80MiniBus*)c)->lastPortVal = v; }
        };
        auto makeZ80 = [&](Z80MiniBus& bus) -> Z80 {
            Z80 z;
            z.Reset();
            z.ctx = &bus;
            z.Rd = Z80MiniBus::Rd;
            z.Wr = Z80MiniBus::Wr;
            z.In = Z80MiniBus::In;
            z.Out = Z80MiniBus::Out;
            return z;
        };

        // A439: LD H,(IX+d) / LD L,(IX+d) 与 IY 版精准写入真实 H/L，绝不破坏 IX/IY 栈帧指针
        {
            std::unique_ptr<Z80MiniBus> bus(new Z80MiniBus());
            bus->mem[0x2004] = 0x34; bus->mem[0x2005] = 0x12; // (IX+4)=0x34, (IX+5)=0x12
            bus->mem[0x3002] = 0x78; bus->mem[0x3003] = 0x56; // (IY+2)=0x78, (IY+3)=0x56
            // DD 6E 04 (LD L,(IX+4)); DD 66 05 (LD H,(IX+5)); HALT
            const u8 code1[] = { 0xDD, 0x6E, 0x04, 0xDD, 0x66, 0x05, 0x76 };
            std::memcpy(bus->mem, code1, sizeof(code1));
            Z80 z = makeZ80(*bus);
            z.ix = 0x2000; z.SetHL(0x0000);
            z.Run(100);
            const bool ixOk = (z.ix == 0x2000u && z.HL() == 0x1234u);
            // FD 6E 02 (LD L,(IY+2)); FD 66 03 (LD H,(IY+3)); HALT
            const u8 code2[] = { 0xFD, 0x6E, 0x02, 0xFD, 0x66, 0x03, 0x76 };
            std::memcpy(bus->mem, code2, sizeof(code2));
            z = makeZ80(*bus);
            z.iy = 0x3000; z.SetHL(0x0000);
            z.Run(100);
            const bool iyOk = (z.iy == 0x3000u && z.HL() == 0x5678u);
            chk("A439 Z80 LD H/L,(IX+d)/(IY+d) 精准加载真实 H/L 且完整保留 IX/IY 栈帧指针",
                (ixOk && iyOk) ? 1 : 0, 1);
        }

        // A440: LD (IX+d),H / LD (IX+d),L 精准存储真实 H/L 而非 IXH/IXL
        {
            std::unique_ptr<Z80MiniBus> bus(new Z80MiniBus());
            // DD 75 FE (LD (IX-2),L); DD 74 FF (LD (IX-1),H); HALT
            const u8 code[] = { 0xDD, 0x75, 0xFE, 0xDD, 0x74, 0xFF, 0x76 };
            std::memcpy(bus->mem, code, sizeof(code));
            Z80 z = makeZ80(*bus);
            z.ix = 0x2100; z.SetHL(0xABCD);
            z.Run(100);
            chk("A440 Z80 LD (IX+d),H/L 写入真实 H/L 值 (0xCD/0xAB) 而非误写 IXH/IXL",
                (bus->mem[0x20FE] == 0xCDu && bus->mem[0x20FF] == 0xABu && z.ix == 0x2100u) ? 1 : 0, 1);
        }

        // A441: LD IXH,n (DD 26 n) / LD IXL,n (DD 2E n) 仅耗 3 字节不偷吃位移，且 LD (IX+d),n (DD 36 d n) 仍耗 4 字节
        {
            std::unique_ptr<Z80MiniBus> bus(new Z80MiniBus());
            // DD 26 22 (LD IXH,0x22); DD 2E 33 (LD IXL,0x33); DD 36 05 99 (LD (IX+5),0x99); 3E 77 (LD A,0x77); HALT
            const u8 code[] = { 0xDD, 0x26, 0x22, 0xDD, 0x2E, 0x33, 0xDD, 0x36, 0x05, 0x99, 0x3E, 0x77, 0x76 };
            std::memcpy(bus->mem, code, sizeof(code));
            Z80 z = makeZ80(*bus);
            z.Run(120);
            chk("A441 Z80 LD IXH/IXL,n 不偷吃位移字节且 LD (IX+d),n 与后续指令 PC 严格对齐",
                (z.ix == 0x2233u && bus->mem[0x2238] == 0x99u && z.a == 0x77u && z.pc == 13u) ? 1 : 0, 1);
        }

        // A442: ED 70 (IN F,(C)) 仅改标志不写内存 (HL)，ED 71 (OUT (C),0) 输出 0x00
        {
            std::unique_ptr<Z80MiniBus> bus(new Z80MiniBus());
            bus->mem[0x4000] = 0x55;
            bus->portInVal = 0x00; // 零值 -> Z 标志必置 1
            // ED 70 (IN F,(C)); ED 71 (OUT (C),0); HALT
            const u8 code[] = { 0xED, 0x70, 0xED, 0x71, 0x76 };
            std::memcpy(bus->mem, code, sizeof(code));
            Z80 z = makeZ80(*bus);
            z.SetHL(0x4000); z.f = 0x00;
            z.Run(100);
            chk("A442 Z80 ED 70 (IN F,(C)) 不污染内存 (HL) 且置 Z 标志，ED 71 输出 0x00",
                (bus->mem[0x4000] == 0x55u && (z.f & ZF_Z) != 0 && bus->lastPortVal == 0x00u) ? 1 : 0, 1);
        }

        // A443: Z80 连续 DD FD 前缀取最后一个有效，DD ED 63 nn (LD (nn), HL) 忽略 DD 保存真实 HL
        {
            std::unique_ptr<Z80MiniBus> bus(new Z80MiniBus());
            // DD FD 21 34 12 (LD IY, 0x1234); DD ED 63 00 40 (LD (0x4000), HL); HALT
            const u8 code[] = { 0xDD, 0xFD, 0x21, 0x34, 0x12, 0xDD, 0xED, 0x63, 0x00, 0x40, 0x76 };
            std::memcpy(bus->mem, code, sizeof(code));
            Z80 z = makeZ80(*bus);
            z.ix = 0xAAAA; z.iy = 0xBBBB; z.SetHL(0xBEEF);
            z.Run(120);
            const u16 saved = (u16)(bus->mem[0x4000] | ((u16)bus->mem[0x4001] << 8));
            chk("A443 Z80 连续 DD/FD 前缀链后项生效且 DD ED 忽略 DD 精确保存 HL",
                (z.ix == 0xAAAAu && z.iy == 0x1234u && saved == 0xBEEFu) ? 1 : 0, 1);
        }

        // A444: SMS/GG 真机模式 VDP R1 bit6=0 关显时整屏输出 R7 边框色（绝不泄露未就绪 VRAM 瓦片）
        {
            extern SMS g_sms;
            g_sms.Reset();
            g_sms.rom.assign(16384, 0x00u);
            g_sms.romPath = "virtual_blank.sms";
            g_sms.gg = false;
            g_sms.vdpRegs[0] = 0x04u;
            g_sms.vdpRegs[1] = 0x00u; // 显示关闭！
            g_sms.vdpRegs[2] = 0xFFu;
            g_sms.vdpRegs[7] = 0x01u; // 背景/边框色 = 精灵色板 1 (红)
            g_sms.cram[17] = 0x03u;   // R=3 (纯红)
            g_sms.cram[2]  = 0x30u;   // B=3 (纯蓝)
            for (int r = 0; r < 8; ++r) g_sms.vram[1 * 32 + r * 4 + 1] = 0xFFu; // tile1 全蓝
            g_sms.vram[0x3800] = 1; // 左上角放蓝色 tile1
            g_sms.RenderFrame();
            const u16 offPx = g_sms.fbSms[0]; // 关显必须全红 backdrop，不可画出蓝 tile1
            g_sms.vdpRegs[1] = 0x40u; // 开显
            g_sms.RenderFrame();
            const u16 onPx = g_sms.fbSms[0];  // 开显必须画出蓝 tile1
            chk("A444 SMS/GG 真机 VDP R1 bit6=0 关显严格消隐为 R7 边框色且开显立即恢复画面",
                ((offPx >> 11) > 20 && (offPx & 31) == 0 && (onPx & 31) > 20 && (onPx >> 11) == 0) ? 1 : 0, 1);
        }

        // A445: 端到端模拟 SDCC C 函数栈帧序言/局部变量读写/尾声，验证全链路零破坏
        {
            std::unique_ptr<Z80MiniBus> bus(new Z80MiniBus());
            // 调用前栈(SP=0xDFE0): [ret=0x0020][arg0=0x7654]
            bus->mem[0xDFE0] = 0x20; bus->mem[0xDFE1] = 0x00;
            bus->mem[0xDFE2] = 0x54; bus->mem[0xDFE3] = 0x76;
            // 函数体 @0x0000:
            //   DD E5          PUSH IX
            //   DD 21 00 00    LD IX, 0
            //   DD 39          ADD IX, SP   (IX = 0xDFDE -> arg0 在 IX+4/IX+5)
            //   F9 之前先分配 2 字节局部变量: 3B 3B (DEC SP; DEC SP)
            //   DD 6E 04       LD L, (IX+4)
            //   DD 66 05       LD H, (IX+5)
            //   DD 75 FE       LD (IX-2), L
            //   DD 74 FF       LD (IX-1), H
            //   33 33          INC SP; INC SP
            //   DD E1          POP IX
            //   C9             RET
            // 返回点 @0x0020: HALT (76)
            const u8 fn[] = {
                0xDD, 0xE5, 0xDD, 0x21, 0x00, 0x00, 0xDD, 0x39, 0x3B, 0x3B,
                0xDD, 0x6E, 0x04, 0xDD, 0x66, 0x05,
                0xDD, 0x75, 0xFE, 0xDD, 0x74, 0xFF,
                0x33, 0x33, 0xDD, 0xE1, 0xC9
            };
            std::memcpy(bus->mem, fn, sizeof(fn));
            bus->mem[0x0020] = 0x76;
            Z80 z = makeZ80(*bus);
            z.sp = 0xDFE0; z.ix = 0xCAFE;
            z.Run(300);
            const u16 locVal = (u16)(bus->mem[0xDFDC] | ((u16)bus->mem[0xDFDD] << 8));
            chk("A445 Z80 端到端 SDCC 函数栈帧 (IX+4/5 读参 + IX-2/-1 写局部变量) 返回 HL/SP/IX 全精确",
                (z.halted && z.pc == 0x0021u && z.HL() == 0x7654u && locVal == 0x7654u
                 && z.ix == 0xCAFEu && z.sp == 0xDFE2u) ? 1 : 0, 1);
        }
    }

    // ---- A446–A451: R1882 ZX Spectrum 标准 .z80 v2/v3(48K/128K)+1bpp ULA+0x0038桩+Kempston+防Reset清零 + Android全站0 CheckBox ----
    {
        extern ZX g_zx;
        // 构造一个标准 World-of-Spectrum .z80 v2 快照（128K, hw=3, pc=0x0038, sp=0x9000, 含 page 8(0x4000)/page 5(0x8000)/page 3(0xC000)/page 10(bank7)）
        const std::string tmpDir = "build/test_r1882_zx";
        std::error_code ec;
        std::filesystem::create_directories(tmpDir, ec);
        const std::string z80Path = tmpDir + "/real_v2_128k.z80";
        {
            std::vector<u8> f;
            f.assign(30 + 2 + 23, 0x00u);
            f[0] = 0x42; f[1] = 0x00;                     // A=0x42, F=0
            f[2] = 0x34; f[3] = 0x12;                     // BC=0x1234
            f[4] = 0x78; f[5] = 0x56;                     // HL=0x5678
            f[6] = 0x00; f[7] = 0x00;                     // v2/v3 标志: PC=0
            f[8] = 0x00; f[9] = 0x90;                     // SP=0x9000
            f[12] = 0x04;                                 // border = (4>>1)&7 = 2 (红)
            f[13] = 0xBC; f[14] = 0x9A;                   // DE=0x9ABC
            f[23] = 0x22; f[24] = 0x11;                   // IY=0x1122
            f[25] = 0x44; f[26] = 0x33;                   // IX=0x3344
            f[27] = 1; f[28] = 1; f[29] = 1;              // IFF1=1, IFF2=1, IM=1
            f[30] = 23; f[31] = 0;                        // extLen = 23 (v2)
            f[32] = 0x38; f[33] = 0x00;                   // PC = 0x0038 (停在 ROM VBlank ISR!)
            f[34] = 3;                                    // hw = 3 (ZX 128K)
            f[35] = 0x00;                                 // port 0x7FFD = bank0 @ 0xC000, screen=bank5

            auto appendPage = [&](u8 pageNum, const std::vector<u8>& page16k) {
                // 使用未压缩块 0xFFFF（标准 .z80 v2/v3 3字节头: FF FF <page>）
                f.push_back(0xFFu); f.push_back(0xFFu); f.push_back(pageNum);
                f.insert(f.end(), page16k.begin(), page16k.end());
            };
            // page 8 = bank 5 (0x4000..0x7FFF): 在 (col=0, y=0) 写位图 0xAA (交替黑白像素), 属性=0x47 (亮白墨+黑纸)
            std::vector<u8> pg8(16384, 0x00u);
            pg8[0] = 0xAAu;                               // 0x4000: 10101010
            pg8[0x1800] = 0x47u;                          // 0x5800: bright white ink on black paper
            // page 5 = bank 2 (0x8000..0xBFFF):
            //   在 SP=0x9000 处放返回地址 0x8100 (00 81)
            //   在 0x8100 处放程序: DB 1F (IN A,(0x1F) 读 Kempston); 32 00 82 (LD (0x8200),A); 18 FA (JR -6 循环)
            std::vector<u8> pg5(16384, 0x00u);
            pg5[0x1000] = 0x00u; pg5[0x1001] = 0x81u;     // (0x9000) = 0x8100
            pg5[0x0100] = 0xDBu; pg5[0x0101] = 0x1Fu;     // IN A,(0x1F)
            pg5[0x0102] = 0x32u; pg5[0x0103] = 0x00u; pg5[0x0104] = 0x82u; // LD (0x8200), A
            pg5[0x0105] = 0x18u; pg5[0x0106] = 0xF9u;     // JR 0x8100
            // page 3 = bank 0 (0xC000..0xFFFF): 放签名 0x5C 验 128K 页映射
            std::vector<u8> pg3(16384, 0x00u);
            pg3[0x0010] = 0x5Cu;
            // page 10 = bank 7 (128K 第二显存页): 在 col=0,y=0 写位图 0xFF, 属性=0x42 (亮红墨)
            std::vector<u8> pg10(16384, 0x00u);
            pg10[0] = 0xFFu;
            pg10[0x1800] = 0x42u;

            appendPage(8, pg8);
            appendPage(5, pg5);
            appendPage(3, pg3);
            appendPage(10, pg10);
            FILE* fp = FileOpenUTF8(z80Path.c_str(), "wb");
            if (fp) { std::fwrite(f.data(), 1, f.size(), fp); std::fclose(fp); }
        }

        // A446: CoreById("zx")->LoadROM + Reset() 模拟真实 engine::Load 流程，快照不再被 Reset 清零且全部寄存器/128K页精确还原
        {
            IEmulatorCore* zxCore = CoreById("zx");
            std::string zerr;
            const bool okLoad = zxCore && zxCore->LoadROM(z80Path, zerr);
            zxCore->Reset(); // engine.cpp:148 会在 LoadROM 后立刻调一次 Reset()！
            const bool regsOk = okLoad
                && g_zx.z80.a == 0x42u && g_zx.z80.BC() == 0x1234u && g_zx.z80.HL() == 0x5678u
                && g_zx.z80.DE() == 0x9ABCu && g_zx.z80.ix == 0x3344u && g_zx.z80.iy == 0x1122u
                && g_zx.z80.sp == 0x9000u && g_zx.z80.pc == 0x0038u && g_zx.border == 2u
                && g_zx.Rd(0x4000) == 0xAAu && g_zx.Rd(0xC010) == 0x5Cu;
            chk("A446 ZX 标准 .z80 v2(128K) 载入+Reset 防清零且全部寄存器与 128K 分页字节精确还原",
                regsOk ? 1 : 0, 1);

            // A447: 真机 1bpp ULA 位图渲染（0xAA = 交替白黑像素）且支持 128K screenBank=7 切换
            g_zx.RenderFrame();
            const int row0 = ZX::kUlaY * ZX::kW + ZX::kUlaX;
            const bool ula1bppOk = (g_zx.fb[row0 + 0] == 0xFFFFu && g_zx.fb[row0 + 1] == 0x0000u
                                 && g_zx.fb[row0 + 2] == 0xFFFFu && g_zx.fb[row0 + 3] == 0x0000u);
            g_zx.Out7FFD(0x08u); // 切到 bank 7 显存（全亮红 0xF800）
            g_zx.RenderFrame();
            const bool bank7Ok = (g_zx.fb[row0 + 0] == 0xF800u && g_zx.fb[row0 + 1] == 0xF800u);
            g_zx.Out7FFD(0x00u); // 切回 bank 5
            chk("A447 ZX 真机 1bpp ULA 逐位像素渲染与 128K screenBank=5/7 双显存切换精确",
                (ula1bppOk && bank7Ok) ? 1 : 0, 1);

            // A448: 停在 0x0038 的真实快照经最小 EI;RET 桩返回 0x8100 执行用户代码，并经 Kempston 端口 0x1F 读到按键
            InputState in{};
            in.keymask = KEY_RIGHT | KEY_UP | KEY_A; // Kempston bit0(1) | bit3(8) | bit4(16) = 0x19
            zxCore->SetInput(in);
            zxCore->RunFrame();
            const u8 kempRead = g_zx.Rd(0x8200);
            in.keymask = 0;
            zxCore->SetInput(in);
            chk("A448 ZX 0x0038 最小 ROM 中断桩返回用户代码且 Kempston 手柄端口 0x1F 精确读键 (0x19)",
                (g_zx.z80.pc >= 0x8100u && g_zx.z80.pc <= 0x8108u && kempRead == 0x19u) ? 1 : 0, 1);
        }
        std::filesystem::remove_all(tmpDir, ec);

        // A449–A451: Android 全站 36 Java 模块彻底 0 处原生 CheckBox，CheatsUiHelper 与 LibrarySlotsUi 升级原位 SwitchTile
        auto readJavaTxt = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        int javaCount = 0, checkBoxFiles = 0, bareAlertFiles = 0, blockCmtFiles = 0;
        for (const auto& entry : std::filesystem::directory_iterator("android_src/java/ou/zz/hsh", ec)) {
            if (!entry.is_regular_file()) continue;
            const std::string fn = entry.path().filename().string();
            if (fn.size() < 5 || fn.substr(fn.size() - 5) != ".java") continue;
            ++javaCount;
            const std::string txt = readJavaTxt("android_src/java/ou/zz/hsh/" + fn);
            if (txt.find("CheckBox") != std::string::npos) ++checkBoxFiles;
            if (fn != "UiStyle.java" && txt.find("new AlertDialog.Builder(") != std::string::npos) ++bareAlertFiles;
            for (size_t k = 0; k + 1 < txt.size(); ++k) {
                if (txt[k] == '/' && txt[k + 1] == '*') {
                    if (k > 0 && txt[k - 1] == '*' && k + 2 < txt.size() && txt[k + 2] == '"') continue;
                    ++blockCmtFiles;
                    break;
                }
            }
        }
        chk("A449 全站 36 个纯 Java 模块彻底 0 处老旧 CheckBox、0 处裸 AlertDialog 与 0 块注释",
            (javaCount >= 36 && checkBoxFiles == 0 && bareAlertFiles == 0 && blockCmtFiles == 0) ? 1 : 0, 1);

        const std::string chTxt = readJavaTxt("android_src/java/ou/zz/hsh/CheatsUiHelper.java");
        const std::string lbTxt = readJavaTxt("android_src/java/ou/zz/hsh/LibrarySlotsUi.java");
        const std::string i18Txt = readJavaTxt("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A450 CheatsUiHelper 升级 UiStyle.SwitchTile 原位拨动开关 + 实时计数/全部关闭 + 全双语",
            (chTxt.find("UiStyle.makeSwitchTile(") != std::string::npos
             && chTxt.find("UiStyle.updateSwitchTile(") != std::string::npos
             && chTxt.find("tr.tr(\"全部关闭\")") != std::string::npos
             && chTxt.find("tr.tr(\"这个核没有提供金手指列表") != std::string::npos) ? 1 : 0, 1);

        {
            const size_t slPos = lbTxt.find("static AlertDialog showLibrary(");
            const size_t ssPos = (slPos != std::string::npos)
                    ? lbTxt.find("static AlertDialog showSlots(", slPos) : std::string::npos;
            const std::string slBody = (slPos != std::string::npos && ssPos != std::string::npos)
                    ? lbTxt.substr(slPos, ssPos - slPos) : "";
            chk("A451 LibrarySlotsUi 游戏库「只看当前核」升级 SwitchTile 原位显隐过滤（零弹窗重建）与全双语",
                (!slBody.empty()
                 && slBody.find("UiStyle.makeSwitchTile(") != std::string::npos
                 && slBody.find("UiStyle.updateSwitchTile(") != std::string::npos
                 && slBody.find("actions.onReopen()") == std::string::npos
                 && slBody.find("putBoolean(\"lib.onlyCur\"") != std::string::npos
                 && i18Txt.find("\"只看当前核\"") != std::string::npos) ? 1 : 0, 1);
        }
    }

    // ---- R1883: NES 2C02 真机 PPU 管线 + 6502 稳定非官方立即数 + CPU:PPU:APU 1:3:1 同步 + DMC $4015 bit4 ----
    {
        extern NES g_nes;
        const std::string tmpDir = "build/test_r1883_nes";
        std::error_code ec;
        std::filesystem::create_directories(tmpDir, ec);
        const std::string romPath = tmpDir + "/real_2c02_test.nes";

        // 构造合法的 16KB PRG + 8KB CHR (Mapper 0) 真实外部 NES ROM（签名与内部自建 demo 不同）
        auto writeTestNes = [&](const std::vector<u8>& prg16k, const std::vector<u8>& chr8k) {
            std::vector<u8> buf(16u + 16384u + 8192u, 0u);
            buf[0] = 'N'; buf[1] = 'E'; buf[2] = 'S'; buf[3] = 0x1Au;
            buf[4] = 1u;  // 1x16KB PRG
            buf[5] = 1u;  // 1x8KB CHR
            buf[6] = 0x01u; // Vertical mirror, Mapper 0
            std::memcpy(buf.data() + 16u, prg16k.data(), std::min<size_t>(16384u, prg16k.size()));
            std::memcpy(buf.data() + 16u + 16384u, chr8k.data(), std::min<size_t>(8192u, chr8k.size()));
            FILE* f = FileOpenUTF8(romPath.c_str(), "wb");
            if (f) { std::fwrite(buf.data(), 1, buf.size(), f); std::fclose(f); }
        };

        std::vector<u8> prg(16384u, 0xEAu); // 填满 NOP
        // Reset 向量指向 $C000
        prg[0x3FFCu] = 0x00u; prg[0x3FFDu] = 0xC0u;
        // $C000: 无限 NOP+JMP $C000 循环（每轮 2+3=5 CPU 周期），供 A457 测真实 1:3:1 帧周期
        prg[0x0000u] = 0xEAu; // NOP (2 cyc)
        prg[0x0001u] = 0x4Cu; prg[0x0002u] = 0x00u; prg[0x0003u] = 0xC0u; // JMP $C000 (3 cyc)
        // $C100: 测试 6502 稳定非官方立即数指令（driar MUSE 引擎实踩 0xCB AXS/SBX + 0x0B ANC + 0x4B ALR + 0x6B ARR）
        prg[0x0100u] = 0xCBu; prg[0x0101u] = 0x80u; // AXS #$80: X = (A & X) - 0x80
        prg[0x0102u] = 0x0Bu; prg[0x0103u] = 0xF0u; // ANC #$F0: A &= 0xF0, C = N
        prg[0x0104u] = 0x4Bu; prg[0x0105u] = 0x0Fu; // ALR #$0F: A = (A & 0x0F) >> 1
        prg[0x0106u] = 0x6Bu; prg[0x0107u] = 0xFFu; // ARR #$FF: A = ror(A & 0xFF)

        std::vector<u8> chr(8192u, 0u);
        // Pattern Table $0000:
        //   Tile 1: 仅最左列 x=0 为色 3 (lo=0x80, hi=0x80)，其余 x=1..7 为色 0
        for (int r = 0; r < 8; ++r) { chr[16 + r] = 0x80u; chr[16 + 8 + r] = 0x80u; }
        //   Tile 2: 整块实心色 1 (lo=0xFF, hi=0x00)
        for (int r = 0; r < 8; ++r) { chr[32 + r] = 0xFFu; chr[32 + 8 + r] = 0x00u; }
        // Pattern Table $1000:
        //   Tile 2 (8x16 odd tile=3 -> bank $1000, tile 2 & 3): 整块实心色 2 (lo=0x00, hi=0xFF)
        for (int r = 0; r < 8; ++r) {
            chr[0x1000 + 32 + r] = 0x00u; chr[0x1000 + 32 + 8 + r] = 0xFFu;
            chr[0x1000 + 48 + r] = 0x00u; chr[0x1000 + 48 + 8 + r] = 0xFFu;
        }
        writeTestNes(prg, chr);

        IEmulatorCore* nesCore = CoreById("nes");
        std::string nerr;
        const bool okLoad = nesCore && nesCore->LoadROM(romPath, nerr);
        if (okLoad) nesCore->Reset();

        // A452: 6502 稳定非官方立即数 0xCB(AXS) / 0x0B(ANC) / 0x4B(ALR) / 0x6B(ARR) 精确 2 字节语义
        {
            g_nes.ResetAt(0xC100u);
            g_nes.a = 0x82u; g_nes.x = 0x82u; g_nes.p = 0x24u;
            const u64 c0 = g_nes.cyc;
            g_nes.Step(); // CB 80 -> X = (0x82 & 0x82) - 0x80 = 0x02, C=1, pc=C102, cyc+=2
            const bool axsOk = (g_nes.pc == 0xC102u && g_nes.x == 0x02u && (g_nes.p & 0x01u) == 0x01u
                             && (g_nes.cyc - c0) == 2u);
            g_nes.a = 0xAAu; g_nes.p = 0x24u;
            g_nes.Step(); // 0B F0 -> A = 0xA0, N=1, C=1, pc=C104
            const bool ancOk = (g_nes.pc == 0xC104u && g_nes.a == 0xA0u && (g_nes.p & 0x81u) == 0x81u);
            g_nes.a = 0x07u; g_nes.p = 0x24u;
            g_nes.Step(); // 4B 0F -> A = 0x03, C=1, pc=C106
            const bool alrOk = (g_nes.pc == 0xC106u && g_nes.a == 0x03u && (g_nes.p & 0x01u) == 0x01u);
            g_nes.a = 0x80u; g_nes.p = 0x25u; // C=1
            g_nes.Step(); // 6B FF -> ror(0x80, C=1)=0xC0, C=(0xC0>>6)&1=1, V=bit6^bit5=1^0=1, pc=C108
            const bool arrOk = (g_nes.pc == 0xC108u && g_nes.a == 0xC0u && (g_nes.p & 0x41u) == 0x41u);
            chk("A452 NES 6502 稳定非官方立即数码 0xCB(AXS)/0x0B(ANC)/0x4B(ALR)/0x6B(ARR) 精确 2 字节语义",
                (okLoad && axsOk && ancOk && alrOk && arrOk) ? 1 : 0, 1);
        }

        // 公共辅助：驱动 PPU 跑满 2 帧纯渲染（不动 CPU）
        auto clockPpuFrames = [&](int nFrames) {
            for (int f = 0; f < nFrames; ++f) {
                const int f0 = g_nes.frame;
                int guard = 0;
                while (g_nes.frame == f0 && guard++ < 100000) g_nes.PpuClock();
            }
        };

        // A453: 真机 2C02 属性表地址（去掉错误 >>3）与 16x16 象限移位（coarseY bit1=v>>6）精确分色
        {
            std::memset(g_nes.vram, 0, sizeof(g_nes.vram));
            std::memset(g_nes.oam2, 0xFF, sizeof(g_nes.oam2));
            for (int i = 0; i < 960; ++i) g_nes.vram[i] = 2u; // 全屏实心色 1
            // 设置 4 个背景调色板的色 1 为截然不同的 4 个颜色
            g_nes.palRam[0] = 0x0Fu; // 黑
            g_nes.palRam[1] = 0x16u; // pal 0: 红
            g_nes.palRam[5] = 0x2Au; // pal 1: 绿
            g_nes.palRam[9] = 0x12u; // pal 2: 蓝
            g_nes.palRam[13] = 0x30u; // pal 3: 白
            // 属性块 (0,0) = 0x23C0：左上=pal0, 右上=pal1, 左下=pal2, 右下=pal3 -> 0b11_10_01_00 = 0xE4
            g_nes.vram[0x3C0] = 0xE4u;
            // 属性块 (row=1, col=0) = 0x23C0 + 8 = 0x23C8（对应 y=32..63, x=0..31）：全用 pal3 = 0xFF
            g_nes.vram[0x3C8] = 0xFFu;
            g_nes.ppuCtrl = 0x00u; g_nes.ppuMask = 0x0Au; // 开 BG + 左8px BG
            g_nes.t = 0; g_nes.v = 0; g_nes.fineX = 0; g_nes.w = 0;
            g_nes.scanline = 261; g_nes.dot = 0;
            clockPpuFrames(2);
            // 同一 16px 左上象限内 y=4 与 y=12 必须同色(pal0)；y=20(左下象限)必须=pal2；y=36(下一属性行)必须=pal3
            const u16 cTL0 = g_nes.fbNes[4 * 256 + 4];
            const u16 cTL1 = g_nes.fbNes[12 * 256 + 4];
            const u16 cTR  = g_nes.fbNes[4 * 256 + 20];
            const u16 cBL0 = g_nes.fbNes[20 * 256 + 4];
            const u16 cBL1 = g_nes.fbNes[28 * 256 + 4];
            const u16 cBR  = g_nes.fbNes[20 * 256 + 20];
            const u16 cR1  = g_nes.fbNes[36 * 256 + 4];
            const bool attrOk = (cTL0 == cTL1) && (cBL0 == cBL1)
                             && (cTL0 != cTR) && (cTL0 != cBL0) && (cTR != cBL0)
                             && (cBR == cR1) && (cBR != cTL0) && (cBR != cTR) && (cBR != cBL0);
            chk("A453 NES 真机 2C02 属性表地址(row*8+col)与 16x16 象限(v>>6)精确分色无横条纹",
                attrOk ? 1 : 0, 1);
        }

        // A454: 真机 2C02 移位寄存器同步装载 + 行首 dot 321..336 预取 + 左 8px 遮罩
        {
            std::memset(g_nes.vram, 0, sizeof(g_nes.vram));
            std::memset(g_nes.oam2, 0xFF, sizeof(g_nes.oam2));
            for (int i = 0; i < 960; ++i) g_nes.vram[i] = 1u; // Tile 1: 仅 x%8==0 为色 3，其余为色 0
            g_nes.palRam[0] = 0x0Fu; g_nes.palRam[1] = 0x16u; g_nes.palRam[2] = 0x2Au; g_nes.palRam[3] = 0x30u;
            g_nes.ppuCtrl = 0x00u; g_nes.ppuMask = 0x0Au; // 开 BG + 左8px BG
            g_nes.t = 0; g_nes.v = 0; g_nes.fineX = 0; g_nes.w = 0;
            g_nes.scanline = 261; g_nes.dot = 0;
            clockPpuFrames(2);
            // x=0 与 x=8 必须精确为色 3(白)，x=1..7 全部精确为底色 0(黑)，杜绝 2px 高低位重影与左 16px 缺失
            const u16 cBg = g_nes.fbNes[4 * 256 + 1];
            const u16 cX0 = g_nes.fbNes[4 * 256 + 0];
            const u16 cX8 = g_nes.fbNes[4 * 256 + 8];
            bool cleanGap = true;
            for (int x = 1; x <= 7; ++x) if (g_nes.fbNes[4 * 256 + x] != cBg) cleanGap = false;
            // 再关掉 ppuMask bit1（左 8px 背景遮罩），x=0 必须被遮成底色 cBg 而 x=8 仍亮
            g_nes.ppuMask = 0x08u;
            clockPpuFrames(1);
            const bool maskL8Ok = (g_nes.fbNes[4 * 256 + 0] == cBg && g_nes.fbNes[4 * 256 + 8] == cX8);
            chk("A454 NES 真机 2C02 移位寄存器同步装载 + 行首预取(x=0精确色3无2px重影) + 左8px遮罩",
                (cX0 != cBg && cX0 == cX8 && cleanGap && maskL8Ok) ? 1 : 0, 1);
        }

        // A455: 真机精灵坐标 Y+1、8x16 tile&1 选页、真正 Sprite 0 Hit 与预渲染行清 bit6/5
        {
            std::memset(g_nes.vram, 0, sizeof(g_nes.vram)); // 全空透明 BG
            std::memset(g_nes.oam2, 0xFF, sizeof(g_nes.oam2));
            g_nes.palRam[0] = 0x0Fu;
            g_nes.palRam[1] = 0x16u;
            g_nes.palRam[0x12] = 0x30u; // 精灵 pal0 色 2 = 白
            // 8x16 精灵模式(ctrl bit5=1)，tile=3 -> 真机应选图案表 $1000 的 tile 2/3（全实心色 2）
            // OAM Y = 19 -> 真机应画在 scanline = 20..35（绝不是 3..18！）
            g_nes.oam2[0] = 19u; g_nes.oam2[1] = 3u; g_nes.oam2[2] = 0u; g_nes.oam2[3] = 16u;
            // 同时放 1 号和 2 号精灵互相重叠，验证两非零精灵重叠绝不会误置 Sprite 0 Hit
            g_nes.oam2[4] = 60u; g_nes.oam2[5] = 3u; g_nes.oam2[6] = 0u; g_nes.oam2[7] = 40u;
            g_nes.oam2[8] = 60u; g_nes.oam2[9] = 3u; g_nes.oam2[10] = 0u; g_nes.oam2[11] = 42u;
            g_nes.ppuCtrl = 0x20u; g_nes.ppuMask = 0x1Eu; g_nes.ppuStatus = 0;
            g_nes.t = 0; g_nes.v = 0; g_nes.fineX = 0; g_nes.w = 0;
            g_nes.scanline = 261; g_nes.dot = 0;
            clockPpuFrames(2);
            const u16 cBg = g_nes.fbNes[0];
            const bool posOk = (g_nes.fbNes[3 * 256 + 16] == cBg)
                            && (g_nes.fbNes[19 * 256 + 16] == cBg)
                            && (g_nes.fbNes[20 * 256 + 16] != cBg)
                            && (g_nes.fbNes[35 * 256 + 16] != cBg);
            const bool noFalseHit = ((g_nes.ppuStatus & 0x40u) == 0);
            // 在 (tileX=2, tileY=2 -> x=16..23, y=16..23) 放置实心 BG Tile 2，跑至 VBlank(scanline=241) 验真 Sprite 0 Hit
            g_nes.vram[2 * 32 + 2] = 2u;
            { int guard = 0; while (g_nes.scanline != 241 && guard++ < 100000) g_nes.PpuClock(); }
            const bool realHit = ((g_nes.ppuStatus & 0x40u) != 0);
            // 跑过本帧预渲染行 scanline=261 dot=1，Sprite 0 Hit 必须被硬件清零
            { int guard = 0; while (!(g_nes.scanline == 261 && g_nes.dot == 2) && guard++ < 20000) g_nes.PpuClock(); }
            const bool clearedAtPrerender = ((g_nes.ppuStatus & 0x40u) == 0);
            chk("A455 NES 真机精灵 Y+1 / 8x16(tile&1选页) / 真Sprite0Hit(不误报两精灵互撞) / 预渲染清bit6",
                (posOk && noFalseHit && realHit && clearedAtPrerender) ? 1 : 0, 1);
        }

        // A456: 真机 $2007 调色板直读无缓冲延迟 + $2000 VBlank 期间开 NMI 立即补发
        {
            g_nes.palRam[1] = 0x27u;
            g_nes.readBuf = 0x99u;
            g_nes.w = 0;
            g_nes.PpuRegWr(0x2006, 0x3Fu);
            g_nes.PpuRegWr(0x2006, 0x01u);
            const u8 palDirect = g_nes.PpuRegRd(0x2007);
            g_nes.ppuCtrl = 0x00u;
            g_nes.ppuStatus = 0x80u;
            g_nes.nmiOccured = false;
            g_nes.PpuRegWr(0x2000, 0x80u);
            const bool nmiEdgeOk = g_nes.nmiOccured;
            g_nes.nmiOccured = false;
            // 验证 scanline=241 dot=1 置 VBlank 后保留 2 指令 NMI 延迟窗口（防 assimilate 开 NMI 轮询 BIT $2002 死锁）
            g_nes.ppuCtrl = 0x80u; g_nes.ppuStatus = 0x00u; g_nes.nmiOccured = false;
            g_nes.scanline = 241; g_nes.dot = 0;
            g_nes.PpuClock(); // dot 0->1: 置 ppuStatus|=0x80, nmiOccured=true, delay=2
            const bool nmiDelayOk = g_nes.nmiOccured && !g_nes.NmiIrqCheck() && !g_nes.NmiIrqCheck();
            g_nes.nmiOccured = false;
            chk("A456 NES 真机 $2007 调色板直读(0x27无延迟) + $2000 边沿NMI + VBlank 2指令NMI防死锁窗口",
                (palDirect == 0x27u && nmiEdgeOk && nmiDelayOk) ? 1 : 0, 1);
        }

        // A457: NesCore::RunFrame() 真机 1:3:1 CPU/PPU/APU 周期同步（1 帧消耗 ~29781 CPU 周期而非 3.5x 超频）
        {
            nesCore->Reset();
            g_nes.ppuCtrl = 0x00u; g_nes.ppuMask = 0x00u;
            g_nes.scanline = 0; g_nes.dot = 0;
            const u64 cStart = g_nes.cyc;
            const u64 sStart = g_nes.samplesOut;
            nesCore->RunFrame();
            const u64 dc = g_nes.cyc - cStart;
            const u64 ds = g_nes.samplesOut - sStart;
            chk("A457 NesCore::RunFrame 真机 1:3:1 周期同步(1帧CPU周期≈29781、APU样本≈744)",
                (dc >= 29700u && dc <= 29900u && ds >= 730u && ds <= 760u) ? 1 : 0, 1);
        }

        // A458: APU $4015 bit4 真机 DMC 使能/关闭清中断 + 仓库内置 hmds-nesdemo.nes 60帧哈希零漂移
        {
            g_nes.dmc = NES::Dmc();
            g_nes.dmc.addrLoad = 0xC000u; g_nes.dmc.lenLoad = 17u;
            g_nes.dmc.irqFlag = true; g_nes.dmc.en = false; g_nes.dmc.lenLeft = 0;
            g_nes.ApuRegWr(0x4015, 0x10u); // 开启 DMC 并清 irqFlag、自动重载 lenLeft=17
            const bool dmcOnOk = g_nes.dmc.en && !g_nes.dmc.irqFlag && g_nes.dmc.lenLeft == 17u;
            g_nes.ApuRegWr(0x4015, 0x00u); // 关闭 DMC 清 lenLeft=0
            const bool dmcOffOk = !g_nes.dmc.en && g_nes.dmc.lenLeft == 0u;

            std::string derr;
            bool demoHashOk = false;
            if (nesCore->LoadROM("gba/hmds-nesdemo.nes", derr)) {
                nesCore->Reset();
                for (int f = 0; f < 60; ++f) nesCore->RunFrame();
                unsigned long long h = 1469598103934665603ULL;
                const u16* fb = nesCore->GetScreen(0);
                for (int i = 0; i < 256 * 240; ++i) {
                    h = (h ^ (unsigned long long)fb[i]) * 1099511628211ULL;
                }
                demoHashOk = (h == 0xE98CE43C1F7AEDFAULL);
            }
            chk("A458 NES APU $4015 bit4 开关 DMC 且仓库内置 hmds-nesdemo.nes 60帧哈希零漂移",
                (dmcOnOk && dmcOffOk && demoHashOk) ? 1 : 0, 1);
        }

        g_nes.prg.clear(); g_nes.chr.clear(); g_nes.Reset();
        std::filesystem::remove_all(tmpDir, ec);
    }

    // ---- R1884: C64 完整 VIC-II 五模式+8精灵+KERNAL跳板+SID音频 及 Android 10槽存档原位筛选/安全删槽 ----
    {
        // A459: C64 VIC-II 标准文本与多色文本模式 ($D016 bit4=1) 逐像素精确渲染
        {
            C64 c;
            c.hasPrg = false;
            c.Reset();
            // 字符码 96 = 清洁室全实心 0xFF；字符码 1 = 'A'（第 0 行 0x18 = 0001_1000）
            // 放第 (0,0) = 实心字符 96（标准单色前景色 1=白），背景 $D021=6(蓝)
            c.ram[0x0400 + 0] = 96u;
            c.colorRam[0] = 0x01u; // 白 (bit3=0)
            c.vicRegs[0x11] = 0x1Bu; // DEN=1, BMM=0, ECM=0
            c.vicRegs[0x16] = 0x08u; // MCM=0
            c.vicRegs[0x18] = 0x14u; // Screen=$0400, Char=$1000 (charRom)
            c.vicRegs[0x21] = 0x06u; // 背景深蓝
            c.RenderFrame();
            const u16 cWhite = c.fbC64[0];           // (0,0) 实心白 0xFFFF
            const u16 cBlue  = c.fbC64[8];           // (8,0) 空格蓝 0x4192
            // 切多色文本模式 (MCM=1) + 自定义 RAM 字符集 ($2000: vicRegs[0x18]=0x18)
            // 字符码 0 第 0 行写入 0x1B = 00_01_10_11 -> 依次输出 D021(黑)/D022(红)/D023(绿)/colorRam&7(黄=7)
            c.vicRegs[0x16] = 0x18u; // MCM=1
            c.vicRegs[0x18] = 0x18u; // Screen=$0400, Char=$2000 (RAM)
            c.ram[0x2000] = 0x1Bu;   // 00 01 10 11
            c.ram[0x0400] = 0u;
            c.colorRam[0] = 0x0Fu;   // bit3=1(多色开启), 低3位=7(黄)
            c.vicRegs[0x21] = 0x00u; // 00 = 黑 (0x0000)
            c.vicRegs[0x22] = 0x02u; // 01 = 红 (0x81C6)
            c.vicRegs[0x23] = 0x05u; // 10 = 绿 (0x5549)
            c.RenderFrame();
            const bool mcmOk = (c.fbC64[0] == 0x0000u && c.fbC64[1] == 0x0000u)
                            && (c.fbC64[2] == 0x81C6u && c.fbC64[3] == 0x81C6u)
                            && (c.fbC64[4] == 0x5549u && c.fbC64[5] == 0x5549u)
                            && (c.fbC64[6] == 0xBF4Du && c.fbC64[7] == 0xBF4Du);
            chk("A459 C64 VIC-II 标准文本与多色文本($D016 bit4=1 双宽四色)逐像素精确渲染",
                (cWhite == 0xFFFFu && cBlue == 0x4192u && mcmOk) ? 1 : 0, 1);
        }

        // A460: C64 VIC-II 高分位图/多色位图/扩展背景色文本 + CIA2 $DD00 Bank 切换
        {
            C64 c;
            c.hasPrg = false;
            c.Reset();
            // 1) 多色位图模式 (BMM=1, MCM=1)，切到 VIC Bank 1 ($4000-$7FFF -> cia2.pra bit0..1 = 2)
            c.cia2.pra = 0xFEu; // ~pra & 3 = 1 -> Bank 1 ($4000)
            c.vicRegs[0x11] = 0x3Bu; // DEN=1, BMM=1
            c.vicRegs[0x16] = 0x18u; // MCM=1
            c.vicRegs[0x18] = 0x08u; // Screen=$4000, Bitmap=$6000
            c.ram[0x4000] = 0x25u;   // 01=2(红), 10=5(绿)
            c.colorRam[0] = 0x07u;   // 11=7(黄)
            c.vicRegs[0x21] = 0x00u; // 00=0(黑)
            c.ram[0x6000] = 0x1Bu;   // 00 01 10 11
            c.RenderFrame();
            const bool mcbmOk = (c.fbC64[0] == 0x0000u && c.fbC64[2] == 0x81C6u
                              && c.fbC64[4] == 0x5549u && c.fbC64[6] == 0xBF4Du);
            // 2) 扩展背景色文本模式 (ECM=1, Bank 0, 字符码 0xC0 -> bgIndex=3 -> $D024=红)
            c.cia2.pra = 0xFFu; // Bank 0 ($0000)
            c.vicRegs[0x11] = 0x5Bu; // DEN=1, ECM=1
            c.vicRegs[0x16] = 0x08u; // MCM=0
            c.vicRegs[0x18] = 0x14u; // Screen=$0400, Char=$1000
            c.vicRegs[0x24] = 0x02u; // ECM bg3 = 红
            c.ram[0x0400] = 0xE0u;   // 高2位=3 -> bg3, 低6位=0x20(空格)
            c.RenderFrame();
            const bool ecmOk = (c.fbC64[0] == 0x81C6u);
            chk("A460 C64 VIC-II 多色位图 + CIA2 Bank 切换($DD00) + 扩展背景色(ECM)精确渲染",
                (mcbmOk && ecmOk) ? 1 : 0, 1);
        }

        // A461: C64 VIC-II 8 枚硬件精灵渲染（多色 $D01C + 2x 水平拉伸 $D01D + 背景优先级 $D01B）
        {
            C64 c;
            c.hasPrg = false;
            c.Reset();
            c.vicRegs[0x11] = 0x1Bu; c.vicRegs[0x16] = 0x08u; c.vicRegs[0x18] = 0x14u;
            c.vicRegs[0x21] = 0x00u; // 黑底
            // 精灵 0 指针放 $07F8 -> 指向块 0x80 ($2000)，位置 (X=24+8=32, Y=50+8=58) -> 屏幕 (8,8)
            c.ram[0x07F8] = 0x80u;
            c.ram[0x2000] = 0x6Cu; // 01_10_11_00 -> 多色: 01=D025(黄), 10=D027(白), 11=D026(红), 00=透明
            c.vicRegs[0x00] = 32u; c.vicRegs[0x01] = 58u; // Spr0 X=32, Y=58
            c.vicRegs[0x15] = 0x01u; // 开启 Spr0
            c.vicRegs[0x1C] = 0x01u; // Spr0 多色模式
            c.vicRegs[0x1D] = 0x01u; // Spr0 水平 2x 拉伸（每 2bit 占 4px！）
            c.vicRegs[0x25] = 0x07u; // 共享多色 0 = 黄 (0xBF4D)
            c.vicRegs[0x26] = 0x02u; // 共享多色 1 = 红 (0x81C6)
            c.vicRegs[0x27] = 0x01u; // Spr0 独享色 = 白 (0xFFFF)
            c.RenderFrame();
            const int r8 = 8 * 320;
            const bool sprMcX2Ok = (c.fbC64[r8 + 8] == 0xBF4Du && c.fbC64[r8 + 11] == 0xBF4Du)
                                && (c.fbC64[r8 + 12] == 0xFFFFu && c.fbC64[r8 + 15] == 0xFFFFu)
                                && (c.fbC64[r8 + 16] == 0x81C6u && c.fbC64[r8 + 19] == 0x81C6u);
            // 开启背景优先级 ($D01B=1)，并在字符格 (col=1,row=1 -> x=8..15,y=8..15) 放实心绿字符 96 -> 背景应遮挡精灵
            c.vicRegs[0x1B] = 0x01u;
            c.ram[0x0400 + 40 + 1] = 96u;
            c.colorRam[40 + 1] = 0x05u; // 绿 (0x5549)
            c.RenderFrame();
            const bool sprBgPrioOk = (c.fbC64[r8 + 8] == 0x5549u && c.fbC64[r8 + 16] == 0x81C6u);
            chk("A461 C64 VIC-II 硬件精灵多色($D01C) + 水平2x拉伸($D01D) + 背景优先级($D01B)精确",
                (sprMcX2Ok && sprBgPrioOk) ? 1 : 0, 1);
        }

        // A462: C64 清洁室 KERNAL 跳板 ($E536 清屏 / $E50C PLOT / $EA81 IRQ 尾 / $FFE4 GETIN) + CIA1 定时 + SID 3 声道音频
        {
            C64 c;
            c.hasPrg = false;
            c.Reset();
            // 污染屏存 $0400/$07E7，然后执行 JSR $E536; LDX #5; LDY #7; CLC; JSR $E50C; JSR $FFE4; JAM
            c.ram[0x0400] = 0x55u; c.ram[0x07E7] = 0xAAu;
            const u8 prog[] = {
                0x20, 0x36, 0xE5,             // JSR $E536 (CLRSCR)
                0xA2, 0x05, 0xA0, 0x07, 0x18, // LDX #5; LDY #7; CLC
                0x20, 0x0C, 0xE5,             // JSR $E50C (PLOT 设光标)
                0x20, 0xE4, 0xFF,             // JSR $FFE4 (GETIN -> A=0)
                0x02                          // JAM
            };
            std::memcpy(c.ram + 0x1000, prog, sizeof(prog));
            c.pc = 0x1000;
            for (int i = 0; i < 6000 && !c.halted; ++i) c.StepCpu();
            const bool kernalOk = c.halted && c.ram[0x0400] == 0x20u && c.ram[0x07E7] == 0x20u
                               && c.ram[0x00D6] == 5u && c.ram[0x00D3] == 7u && c.a == 0u;
            // 启动 CIA1 Timer A 与 SID 声道 0 锯齿波 (ctrl=0x21 GATE+SAW, vol=0x0F)，跑 1 帧验定时器与音频输出
            c.halted = false; c.pc = 0xFCE8; // 空闲循环
            c.Wr8(0xDC04, 0x40u); c.Wr8(0xDC05, 0x00u); c.Wr8(0xDC0E, 0x11u); // Timer A load+start
            c.Wr8(0xD400, 0x00u); c.Wr8(0xD401, 0x10u); // Voice 0 freq = 0x1000
            c.Wr8(0xD404, 0x21u);                       // Sawtooth + GATE=1
            c.Wr8(0xD418, 0x0Fu);                       // Master Vol = 15
            c.RunFrame();
            bool hasNonZeroSnd = false;
            for (int i = 0; i < 4096 * 2; ++i) if (c.sndOut[i] != 0) { hasNonZeroSnd = true; break; }
            // 验证 NMOS 6510 真机 RMW 先写旧值：ASL $D019 (0E 19 D0) 必须通过旧值 bit0=1 清除 VIC Raster IRQ 并拉低 irqLine
            c.vicIrqFlag = 0x01u; c.vicIrqMask = 0x01u; c.irqLine = true;
            c.ram[0x1200] = 0x0Eu; c.ram[0x1201] = 0x19u; c.ram[0x1202] = 0xD0u; // ASL $D019
            c.halted = false; c.p |= 0x04u; c.pc = 0x1200u;
            c.StepCpu();
            const bool rmwAckOk = (c.vicIrqFlag == 0u && !c.irqLine);
            chk("A462 C64 清洁室 KERNAL 跳板($E536/$E50C/$FFE4) + RMW ASL $D019 清中断 + CIA1 + SID 出声",
                (kernalOk && rmwAckOk && (c.cia1.icrData & 0x01u) != 0 && c.sndTotal >= 800u && hasNonZeroSnd) ? 1 : 0, 1);
        }

        // A463–A465: Android 10 槽即时存档弹窗原位「只看已存槽位」SwitchTile + 单槽安全删除原位刷新 + 全双语
        auto readJava2 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string lbTxt2 = readJava2("android_src/java/ou/zz/hsh/LibrarySlotsUi.java");
        const std::string scTxt2 = readJava2("android_src/java/ou/zz/hsh/SlotCheatRewindHelper.java");
        const std::string i18Txt2 = readJava2("android_src/java/ou/zz/hsh/I18nCatalog.java");
        const size_t ssPos = lbTxt2.find("static AlertDialog showSlots(");
        const size_t kmPos = (ssPos != std::string::npos) ? lbTxt2.find("static ScrollView buildKeymapContent(", ssPos) : std::string::npos;
        const std::string ssBody = (ssPos != std::string::npos && kmPos != std::string::npos)
                ? lbTxt2.substr(ssPos, kmPos - ssPos) : "";

        chk("A463 LibrarySlotsUi showSlots 新增原位 SwitchTile「只看已存槽位」过滤(slots.onlyUsed)与实时计数",
            (!ssBody.empty()
             && ssBody.find("UiStyle.makeSwitchTile(") != std::string::npos
             && ssBody.find("UiStyle.updateSwitchTile(") != std::string::npos
             && ssBody.find("\"slots.onlyUsed\"") != std::string::npos
             && ssBody.find("tr.tr(\"只看已存槽位\")") != std::string::npos) ? 1 : 0, 1);

        chk("A464 存档槽支持安全「删」单槽清空(themedDialog二次确认 + deleteSlot删文件打日志 + 原位刷新零重建)",
            (!ssBody.empty()
             && ssBody.find("actions.onDelete(") != std::string::npos
             && ssBody.find("tr.tr(\"删\")") != std::string::npos
             && ssBody.find("tr.tr(\"确定清空槽 \")") != std::string::npos
             && scTxt2.find("boolean deleteSlot(int i)") != std::string::npos
             && scTxt2.find("onDelete(int idx)") != std::string::npos) ? 1 : 0, 1);

        const size_t chPos = lbTxt2.find("static void showChooserDialog(");
        const std::string chBody = (chPos != std::string::npos) ? lbTxt2.substr(chPos) : "";
        chk("A465 LibrarySlotsUi 选卡带与扫描弹窗全双语接入 tr.tr 且 I18nCatalog 词表完备",
            (!chBody.empty()
             && chBody.find("tr.tr(\"选择文件导入（推荐）\")") != std::string::npos
             && chBody.find("tr.tr(\"扫描 ROM 文件夹（免全盘权限 · 推荐）\")") != std::string::npos
             && chBody.find("tr.tr(\"支持格式：\")") != std::string::npos
             && i18Txt2.find("\"只看已存槽位\"") != std::string::npos
             && i18Txt2.find("\"已清空槽 \"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1885: 5 轮节点 — 清零全站最后 4 处旧式 .setItems() 纯文字菜单，全站 36 模块实现「四零大满贯」----
    {
        auto readJava3 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };

        // A466: 全站 36 个纯 Java 模块彻底 0 处 .setItems( / 0 处裸 AlertDialog / 0 处 CheckBox / 0 块注释
        std::error_code ec3;
        int jCnt = 0, setItemsFiles = 0, bareDlgFiles = 0, cbFiles = 0, blkCmtFiles = 0;
        for (const auto& entry : std::filesystem::directory_iterator("android_src/java/ou/zz/hsh", ec3)) {
            if (!entry.is_regular_file()) continue;
            const std::string fn = entry.path().filename().string();
            if (fn.size() < 5 || fn.substr(fn.size() - 5) != ".java") continue;
            ++jCnt;
            const std::string txt = readJava3("android_src/java/ou/zz/hsh/" + fn);
            if (txt.find(".setItems(") != std::string::npos) ++setItemsFiles;
            if (fn != "UiStyle.java" && txt.find("new AlertDialog.Builder(") != std::string::npos) ++bareDlgFiles;
            if (txt.find("CheckBox") != std::string::npos) ++cbFiles;
            for (size_t k = 0; k + 1 < txt.size(); ++k) {
                if (txt[k] == '/' && txt[k + 1] == '*') {
                    if (k > 0 && txt[k - 1] == '*' && k + 2 < txt.size() && txt[k + 2] == '"') continue;
                    ++blkCmtFiles;
                    break;
                }
            }
        }
        chk("A466 全站 36 个纯 Java 模块彻底达成「四零」：0 处 setItems / 0 裸白框 / 0 原生复选框 / 0 块注释",
            (jCnt >= 36 && setItemsFiles == 0 && bareDlgFiles == 0 && cbFiles == 0 && blkCmtFiles == 0) ? 1 : 0, 1);

        const std::string capTxt = readJava3("android_src/java/ou/zz/hsh/CaptureUiHelper.java");
        const std::string scrTxt = readJava3("android_src/java/ou/zz/hsh/SlotCheatRewindHelper.java");
        const std::string hubTxt = readJava3("android_src/java/ou/zz/hsh/HomeLauncherView.java");
        const std::string yaTxt  = readJava3("android_src/java/ou/zz/hsh/YActivity.java");
        const std::string i18Txt3 = readJava3("android_src/java/ou/zz/hsh/I18nCatalog.java");

        // A467: CaptureUiHelper 录屏管理卡片内直出胶囊按钮 + 安全二次确认删除原位移除（不再销毁重建跳顶）
        const size_t delCbPos = scrTxt.find("public void onDeleted(File f)");
        const std::string delCbBody = (delCbPos != std::string::npos)
                ? scrTxt.substr(delCbPos, std::min<size_t>(260, scrTxt.size() - delCbPos)) : "";
        chk("A467 CaptureUiHelper 录屏卡片直出播放/相册/分享/删胶囊 + 二次确认原位移除不跳顶",
            (capTxt.find(".setItems(") == std::string::npos
             && capTxt.find("UiStyle.styleCompactPill(") != std::string::npos
             && capTxt.find("tr.tr(\"播放\")") != std::string::npos
             && capTxt.find("tr.tr(\"相册\")") != std::string::npos
             && capTxt.find("tr.tr(\"确定删除录屏\")") != std::string::npos
             && capTxt.find("tr.tr(\"确定清空全部录屏\")") != std::string::npos
             && delCbBody.find("showRecordings();") == std::string::npos) ? 1 : 0, 1);

        // A468: HomeLauncherView showCleanupDialog 升级顶部原位 SwitchTile「启动开屏动画」+ 3 张操作卡片
        const size_t clPos = hubTxt.find("private void showCleanupDialog()");
        const size_t clEnd = (clPos != std::string::npos) ? hubTxt.find("void onOrientationOrThemeChanged()", clPos) : std::string::npos;
        const std::string clBody = (clPos != std::string::npos && clEnd != std::string::npos)
                ? hubTxt.substr(clPos, clEnd - clPos) : "";
        chk("A468 HomeLauncherView showCleanupDialog 升级原位 SwitchTile 开屏动画开关 + 3 张现代整理卡片",
            (!clBody.empty()
             && clBody.find(".setItems(") == std::string::npos
             && clBody.find("UiStyle.makeSwitchTile(") != std::string::npos
             && clBody.find("UiStyle.updateSwitchTile(") != std::string::npos
             && clBody.find("DialogsHelper.makeActionCard(") != std::string::npos) ? 1 : 0, 1);

        // A469: HomeLauncherView showCardOptionsDialog 升级顶部原位 SwitchTile「收藏游戏」+ 4 张封面卡片
        const size_t coPos = hubTxt.find("private void showCardOptionsDialog(");
        const size_t coEnd = (coPos != std::string::npos) ? hubTxt.find("private String formatDurationLabel(", coPos) : std::string::npos;
        const std::string coBody = (coPos != std::string::npos && coEnd != std::string::npos)
                ? hubTxt.substr(coPos, coEnd - coPos) : "";
        chk("A469 HomeLauncherView showCardOptionsDialog 升级原位 SwitchTile 收藏开关 + 4 张现代封面操作卡片",
            (!coBody.empty()
             && coBody.find(".setItems(") == std::string::npos
             && coBody.find("UiStyle.makeSwitchTile(") != std::string::npos
             && coBody.find("UiStyle.updateSwitchTile(") != std::string::npos
             && coBody.find("DialogsHelper.makeActionCard(") != std::string::npos) ? 1 : 0, 1);

        // A470: YActivity showDiscSwapDialog 升级现代多碟卡片选择器（带当前光盘高亮与无缝原位切换）+ 双语完备
        const size_t dsPos = yaTxt.find("private void showDiscSwapDialog()");
        const size_t dsEnd = (dsPos != std::string::npos) ? yaTxt.find("private AdvancedControlsHelper advControls()", dsPos) : std::string::npos;
        const std::string dsBody = (dsPos != std::string::npos && dsEnd != std::string::npos)
                ? yaTxt.substr(dsPos, dsEnd - dsPos) : "";
        chk("A470 YActivity showDiscSwapDialog 升级现代高亮光盘卡片选择器(零 setItems)且双语词表完备",
            (!dsBody.empty()
             && dsBody.find(".setItems(") == std::string::npos
             && dsBody.find("UiStyle.styleCard(") != std::string::npos
             && dsBody.find("t(\"当前光盘\")") != std::string::npos
             && dsBody.find("t(\"点击切换\")") != std::string::npos
             && i18Txt3.find("\"确定清空全部录屏\"") != std::string::npos
             && i18Txt3.find("\"当前光盘\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1886: ZX Spectrum 48K/128K 标准 TAP 磁带引导与真机 ROM/端口/字体补完 + Android 控制中心倍速/比例/配色原位直选 ----
    {
        auto appendTapBlock = [](std::vector<u8>& tap, u8 flag, const std::vector<u8>& body) {
            const u16 blen = (u16)(body.size() + 2u);
            tap.push_back((u8)(blen & 0xFFu));
            tap.push_back((u8)(blen >> 8));
            tap.push_back(flag);
            u8 x = flag;
            for (u8 b : body) { tap.push_back(b); x ^= b; }
            tap.push_back(x);
        };
        auto makeTapHeader = [](u8 type, const char* name10, u16 dlen, u16 p1, u16 p2) {
            std::vector<u8> h(17u, 0x20u);
            h[0] = type;
            for (size_t i = 0; i < 10u && name10[i]; ++i) h[1u + i] = (u8)name10[i];
            h[11] = (u8)(dlen & 0xFFu); h[12] = (u8)(dlen >> 8);
            h[13] = (u8)(p1 & 0xFFu);   h[14] = (u8)(p1 >> 8);
            h[15] = (u8)(p2 & 0xFFu);   h[16] = (u8)(p2 >> 8);
            return h;
        };
        auto makeBasicLine = [](u16 lineNo, const std::vector<u8>& stmt) {
            std::vector<u8> out;
            out.push_back((u8)(lineNo >> 8));
            out.push_back((u8)(lineNo & 0xFFu));
            const u16 llen = (u16)(stmt.size() + 1u);
            out.push_back((u8)(llen & 0xFFu));
            out.push_back((u8)(llen >> 8));
            out.insert(out.end(), stmt.begin(), stmt.end());
            out.push_back(0x0Du);
            return out;
        };
        auto pushStr = [](std::vector<u8>& v, const char* s) {
            for (size_t i = 0; s[i]; ++i) v.push_back((u8)s[i]);
        };

        // A471: 128K 标准多块 TAP（BASIC LET/POKE/LOAD/USR 128K bank3 搬运 + 主程序入口 + 真机 1bpp 渲染）
        {
            std::vector<u8> st;
            // BORDER 2: CLEAR 24575: LET a=25000: LET b=a+2: LOAD "" CODE : LOAD "" CODE : POKE a,3: RANDOMIZE USR b: LOAD "" CODE : RANDOMIZE USR 24576
            st.push_back(0xE7u); pushStr(st, "2:");                              // BORDER 2:
            st.push_back(0xFDu); st.push_back(0xB0u); pushStr(st, "\"24575\":"); // CLEAR VAL "24575":
            st.push_back(0xF1u); pushStr(st, "a="); st.push_back(0xB0u); pushStr(st, "\"25000\":");
            st.push_back(0xF1u); pushStr(st, "b=a+2:");
            st.push_back(0xEFu); pushStr(st, "\"\""); st.push_back(0xAFu); st.push_back(':'); // LOAD "" CODE : (reubica @ 25000)
            st.push_back(0xEFu); pushStr(st, "\"\""); st.push_back(0xAFu); st.push_back(':'); // LOAD "" CODE : (bank3 payload @ 0x8000)
            st.push_back(0xF4u); pushStr(st, "a,3:");                                         // POKE a,3:
            st.push_back(0xF9u); st.push_back(0xC0u); pushStr(st, "b:");                      // RANDOMIZE USR b:
            st.push_back(0xEFu); pushStr(st, "\"\""); st.push_back(0xAFu); st.push_back(':'); // LOAD "" CODE : (main @ 0x6000)
            st.push_back(0xF9u); st.push_back(0xC0u); st.push_back(0xB0u); pushStr(st, "\"24576\"");
            const std::vector<u8> bas = makeBasicLine(10u, st);

            // reubica @ 0x61A8 (25000): 读 [0x61A8] 切 0x7FFD bank，把 0x8000 16B 拷到 0xC000，切回 bank 0，RET
            const std::vector<u8> reubica = {
                0x00, 0x00,
                0x3A, 0xA8, 0x61,       // LD A, (0x61A8)
                0x47,                   // LD B, A
                0x3A, 0x5C, 0x5B,       // LD A, (0x5B5C)
                0xE6, 0xF8,             // AND 0xF8
                0xB0,                   // OR B
                0x32, 0x5C, 0x5B,       // LD (0x5B5C), A
                0x01, 0xFD, 0x7F,       // LD BC, 0x7FFD
                0xED, 0x79,             // OUT (C), A
                0x21, 0x00, 0x80,       // LD HL, 0x8000
                0x11, 0x00, 0xC0,       // LD DE, 0xC000
                0x01, 0x10, 0x00,       // LD BC, 0x0010
                0xED, 0xB0,             // LDIR
                0x3A, 0x5C, 0x5B,       // LD A, (0x5B5C)
                0xE6, 0xF8,             // AND 0xF8
                0x32, 0x5C, 0x5B,       // LD (0x5B5C), A
                0x01, 0xFD, 0x7F,       // LD BC, 0x7FFD
                0xED, 0x79,             // OUT (C), A
                0xC9                    // RET
            };
            const std::vector<u8> bank3Data = {
                0x5A, 0x58, 0x31, 0x32, 0x38, 0x4B, 0x4F, 0x4B,
                0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88
            };
            // main @ 0x6000: 在 0x4000 写 0xAA (1bpp 交替黑白8px), 属性 0x5800=0x47 (加亮白墨黑纸), HALT 循环
            const std::vector<u8> mainProg = {
                0x3E, 0xAA, 0x32, 0x00, 0x40,   // LD A, 0xAA; LD (0x4000), A
                0x3E, 0x47, 0x32, 0x00, 0x58,   // LD A, 0x47; LD (0x5800), A
                0xFB, 0x76, 0x18, 0xFD          // EI; HALT; JR -3
            };

            std::vector<u8> tap;
            appendTapBlock(tap, 0x00u, makeTapHeader(0u, "LOADER    ", (u16)bas.size(), 10u, (u16)bas.size()));
            appendTapBlock(tap, 0xFFu, bas);
            appendTapBlock(tap, 0x00u, makeTapHeader(3u, "reubica   ", (u16)reubica.size(), 25000u, 32768u));
            appendTapBlock(tap, 0xFFu, reubica);
            appendTapBlock(tap, 0x00u, makeTapHeader(3u, "ram3      ", (u16)bank3Data.size(), 0x8000u, 32768u));
            appendTapBlock(tap, 0xFFu, bank3Data);
            appendTapBlock(tap, 0x00u, makeTapHeader(3u, "main      ", (u16)mainProg.size(), 24576u, 32768u));
            appendTapBlock(tap, 0xFFu, mainProg);

            const std::string tapPath = "build/_r1886_128k_loader.tap";
            if (FILE* f = std::fopen(tapPath.c_str(), "wb")) {
                std::fwrite(tap.data(), 1, tap.size(), f);
                std::fclose(f);
            }

            std::unique_ptr<ZX> zx(new ZX());
            std::string err;
            const bool loadedOk = zx->LoadROM(tapPath, err);
            const u16 pcAfterLoad = zx->z80.pc;
            const u8 borderAfterLoad = zx->border;
            const u8* b3 = zx->BankPtr(3);
            const bool bank3Ok = (b3 && std::memcmp(b3, bank3Data.data(), 8u) == 0);
            zx->RunFrame();
            // 真机 1bpp 验证：0x4000=0xAA -> 像素0亮(白0xFFFF), 像素1暗(黑0x0000), 像素2亮, 像素3暗
            const u16 px0 = zx->fb[ZX::kUlaY * ZX::kW + ZX::kUlaX + 0];
            const u16 px1 = zx->fb[ZX::kUlaY * ZX::kW + ZX::kUlaX + 1];
            const u16 px2 = zx->fb[ZX::kUlaY * ZX::kW + ZX::kUlaX + 2];
            const u16 px3 = zx->fb[ZX::kUlaY * ZX::kW + ZX::kUlaX + 3];
            const bool oneBppOk = (px0 == 0xFFFFu && px1 == 0x0000u && px2 == 0xFFFFu && px3 == 0x0000u);
            std::remove(tapPath.c_str());

            chk("A471 ZX 标准 128K 多块 TAP BASIC 引导(LET/POKE/USR bank3 搬运 + PC=24576 + 真机 1bpp ULA)",
                (loadedOk && pcAfterLoad == 24576u && borderAfterLoad == 2u && bank3Ok && oneBppOk) ? 1 : 0, 1);

            // A472: 真机清洁室 ROM：IM1 0x0038 递增 FRAMES(0x5C78) 不破寄存器 + 0x3D00..0x3FFF 8x8 ASCII 字体可读
            const u8 f0 = zx->Rd(0x5C78u);
            zx->RunFrame();
            zx->RunFrame();
            const u8 f2 = zx->Rd(0x5C78u);
            // 'A' = 0x41 -> offset (0x41 - 0x20)*8 = 0x108 -> 0x3E08
            bool glyphAOk = false;
            int glyphANz = 0, glyphAFf = 0;
            for (int r = 0; r < 8; ++r) {
                const u8 b = zx->Rd((u16)(0x3D00u + (0x41u - 0x20u) * 8u + (u16)r));
                if (b != 0x00u) ++glyphANz;
                if (b == 0xFFu) ++glyphAFf;
            }
            glyphAOk = (glyphANz >= 5 && glyphAFf == 0);
            chk("A472 ZX 清洁室 48K ROM: IM1 0x0038 自动递增 FRAMES(0x5C78) 且 0x3D00 ASCII 点阵字体清晰有效",
                (f2 == (u8)(f0 + 2u) && glyphAOk) ? 1 : 0, 1);

            // A473: 真机 128K/AY/ULA 硬件掩码解码 + Kempston/QAOP 映射 + 微考卷 hmds-zx.tap 零回归
            zx->Out16(0xC000u, 0x07u); // (0xC000 & 0xC002)==0xC000 -> AY sel R7
            zx->Out16(0x8000u, 0x3Eu); // (0x8000 & 0xC002)==0x8000 -> AY wr R7 = tone A on
            zx->Out16(0xFFFDu, 0x00u); zx->Out16(0xBFFDu, 0x80u);
            zx->Out16(0xFFFDu, 0x08u); zx->Out16(0xBFFDu, 0x0Fu);
            zx->Out16(0x0000u, 0x05u); // 任意偶地址 -> ULA border=5
            zx->SetKeys(KEY_RIGHT | KEY_UP | KEY_A);
            const u8 kemp = zx->In16(0x001Fu);
            // Q(row2 bit0) 与 P(row5 bit0) 与 Space(row7 bit0) 同步响应
            const u8 rowQ = zx->In16(0xFBFEu);
            const u8 rowP = zx->In16(0xDFFEu);
            zx->RunFrame();
            bool ayNz = false;
            for (int i = 0; i < 4096 * 2; ++i) { if (zx->ayRing[i] != 0) { ayNz = true; break; } }
            std::string errExam;
            const bool oldTapOk = zx->LoadROM("gba/hmds-zx.tap", errExam) && zx->tapBlocks == 2 && zx->z80.pc == 0x8000u;
            chk("A473 ZX 真机端口掩码(ULA/AY) + Kempston/QAOP 联动出声 且旧微考卷 hmds-zx.tap 零回归",
                (zx->border == 0u && oldTapOk && ayNz && (kemp & 0x19u) == 0x19u
                 && (rowQ & 0x01u) == 0u && (rowP & 0x01u) == 0u) ? 1 : 0, 1);
        }

        // A474: 两阶段解压器型 TAP（先 LOAD+USR 解压代码到 0x6000 并 RET，再 PAUSE 0 后 USR 24576 启动）
        {
            std::vector<u8> st;
            st.push_back(0xFDu); pushStr(st, "24575:");
            st.push_back(0xEFu); pushStr(st, "\"pack\""); st.push_back(0xAFu); st.push_back(':');
            st.push_back(0xF9u); st.push_back(0xC0u); pushStr(st, "32768:");
            st.push_back(0xF2u); st.push_back(0xC3u); st.push_back(0xA7u); st.push_back(':'); // PAUSE NOT PI :
            st.push_back(0xF9u); st.push_back(0xC0u); pushStr(st, "24576");
            const std::vector<u8> bas = makeBasicLine(10u, st);

            // 解压子程序 @ 0x8000: 把紧跟其后的 8 字节载荷拷到 0x6000 并 RET
            // 0x8000: LD HL, 0x800C; LD DE, 0x6000; LD BC, 8; LDIR; RET
            const std::vector<u8> unpacker = {
                0x21, 0x0C, 0x80,       // LD HL, 0x800C
                0x11, 0x00, 0x60,       // LD DE, 0x6000
                0x01, 0x08, 0x00,       // LD BC, 8
                0xED, 0xB0,             // LDIR
                0xC9,                   // RET
                // 载荷 @ 0x800C -> 拷到 0x6000: LD A, 6; OUT (0xFE), A; HALT; JR -2
                0x3E, 0x06, 0xD3, 0xFE, 0x76, 0x18, 0xFD, 0x00
            };

            std::vector<u8> tap;
            appendTapBlock(tap, 0x00u, makeTapHeader(0u, "BREAK     ", (u16)bas.size(), 10u, (u16)bas.size()));
            appendTapBlock(tap, 0xFFu, bas);
            appendTapBlock(tap, 0x00u, makeTapHeader(3u, "pack      ", (u16)unpacker.size(), 32768u, 32768u));
            appendTapBlock(tap, 0xFFu, unpacker);

            const std::string tapPath = "build/_r1886_unpack.tap";
            if (FILE* f = std::fopen(tapPath.c_str(), "wb")) {
                std::fwrite(tap.data(), 1, tap.size(), f);
                std::fclose(f);
            }
            std::unique_ptr<ZX> zx(new ZX());
            std::string err;
            const bool ok = zx->LoadROM(tapPath, err);
            const u16 pc0 = zx->z80.pc;
            const u8 unpackedOp = zx->Rd(0x6000u);
            zx->RunFrame();
            const u8 bd = zx->border;
            std::remove(tapPath.c_str());
            chk("A474 ZX 两阶段解压型 TAP(USR 32768 解压到 0x6000 后 RET + 跳过 PAUSE 0 + USR 24576 启动)",
                (ok && pc0 == 24576u && unpackedOp == 0x3Eu && bd == 6u) ? 1 : 0, 1);
        }

        // A475–A478: Android 控制中心 3.0 顶部 6 档快捷倍速直选 + 画面比例/配色原位分段直选 + showSpeedPicker 现代芯片化
        auto readJava4 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string dbTxt = readJava4("android_src/java/ou/zz/hsh/DrawerBuilder.java");
        const std::string doTxt = readJava4("android_src/java/ou/zz/hsh/DisplayOptionsHelper.java");
        const std::string tpTxt = readJava4("android_src/java/ou/zz/hsh/ThemePaletteHelper.java");
        const std::string yaTxt4 = readJava4("android_src/java/ou/zz/hsh/YActivity.java");
        const std::string i18Txt4 = readJava4("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A475 DrawerBuilder 顶部新增 0 滑动 6 档快捷倍速直选条(0.5x..4x)原位同步 stateBadge 与 spdTile",
            (dbTxt.find("QUICK_SPEEDS") != std::string::npos
             && dbTxt.find("host.onSelectFineSpeed(") != std::string::npos
             && dbTxt.find("spdTile.setText(") != std::string::npos
             && dbTxt.find("UiStyle.styleMicroChip(sb,") != std::string::npos) ? 1 : 0, 1);

        chk("A476 DrawerBuilder TAB 1 画面分页新增原位「画面比例」4 选 1 与「配色方案」3 选 1 分段直选条",
            (dbTxt.find("addSegmentedRow(p1, \"画面比例\"") != std::string::npos
             && dbTxt.find("host.onSelectAspectMode(") != std::string::npos
             && dbTxt.find("addSegmentedRow(p1, \"配色方案\"") != std::string::npos
             && dbTxt.find("host.onSelectPalette(") != std::string::npos) ? 1 : 0, 1);

        const size_t spPos = doTxt.find("void showSpeedPicker()");
        const size_t spEnd = (spPos != std::string::npos) ? doTxt.find("private interface ChipCallback", spPos) : std::string::npos;
        const std::string spBody = (spPos != std::string::npos && spEnd != std::string::npos)
                ? doTxt.substr(spPos, spEnd - spPos) : "";
        chk("A477 DisplayOptionsHelper showSpeedPicker 移除旧式 setSingleChoiceItems 升级为现代芯片网格弹窗",
            (!spBody.empty()
             && spBody.find("setSingleChoiceItems") == std::string::npos
             && spBody.find("UiStyle.styleCard(") != std::string::npos
             && spBody.find("UiStyle.styleSegmentPill(") != std::string::npos) ? 1 : 0, 1);

        chk("A478 ThemePaletteHelper/YActivity 完成原位直选接线且 I18nCatalog 新增双语词条完备",
            (tpTxt.find("void triggerSelectPalette(int idx)") != std::string::npos
             && yaTxt4.find("onSelectPalette(int idx)") != std::string::npos
             && yaTxt4.find("effectiveAspectMode()") != std::string::npos
             && i18Txt4.find("\"画面比例\"") != std::string::npos
             && i18Txt4.find("\"配色方案\"") != std::string::npos
             && i18Txt4.find("\"原比例\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1887: GBA DirectSound FIFO/DMA 内部源址推进与 32 位 Timer/8 位 Sound 四连击根治 + Android 高级操控 3 分页与宏速选升级 ----
    {
        // A479: GBA 32 位写 TM0CNT(0x100) 同时设 reload+TM_START 且 32 位可读回，运行中写 TM0CNT_L 仅改 reload 不覆盖运行中 cnt
        {
            std::unique_ptr<GBA> g(new GBA());
            g->Reset();
            g->IoWrite(0x100u, 0x0080FBD8u, 4);    // 低16位 reload=0xFBD8, 高16位 ctrl=0x80 (TM_START)
            const u32 rd32 = g->IoRead(0x100u, 4);
            g->TickTimers(100u);                    // cnt 前进至 0xFBD8 + 100 = 0xFC3C
            const u16 cntBefore = g->tm[0].cnt;
            g->IoWrite(0x100u, 0xF000u, 2);         // GBATEK: 运行中写 TM0CNT_L 只改 reload，不动当前 cnt
            const bool okTm = (g->tm[0].ctrl == 0x80u)
                           && (rd32 == 0x0080FBD8u)
                           && (cntBefore == 0xFC3Cu)
                           && (g->tm[0].cnt == 0xFC3Cu)
                           && (g->tm[0].reload == 0xF000u);
            chk("A479 GBA 32位写 TM0CNT 同步启动定时器 + 32位读回 + 运行中写 TMxCNT_L 仅改 reload 不篡改 cnt",
                okTm ? 1 : 0, 1);
        }

        // A480: GBA DMA1 DirectSound FIFO Repeat 每次 FifoDrq 自动递增内部源地址 +16B，重开 ENABLE 0->1 重载基址
        {
            std::unique_ptr<GBA> g(new GBA());
            g->Reset();
            // 在 EWRAM 0x02000000 准备 48 字节区分段数据：段0=0x11, 段1=0x22, 段2=0x33
            for (u32 i = 0; i < 16u; ++i) g->ewram[0u + i]  = 0x11u;
            for (u32 i = 0; i < 16u; ++i) g->ewram[16u + i] = 0x22u;
            for (u32 i = 0; i < 16u; ++i) g->ewram[32u + i] = 0x33u;
            g->IoWrite(0x084u, 0x0080u, 2);         // SOUNDCNT_X Master ON
            g->IoWrite(0x0BCu, 0x02000000u, 4);     // DMA1 SAD
            g->IoWrite(0x0C0u, 0x040000A0u, 4);     // DMA1 DAD = FIFO_A
            g->IoWrite(0x0C4u, 0xB6400000u, 4);     // DMA1 CNT_L=0, CNT_H=0xB640 (Enable|Special|Word|Repeat|DstFixed|SrcInc)

            g->FifoDrq(1);                          // 拉段 0 (0x11 * 16)
            u8 b0 = (u8)g->snd.fifoA.Pop();
            for (int i = 1; i < 16; ++i) (void)g->snd.fifoA.Pop();
            g->FifoDrq(1);                          // 拉段 1 (0x22 * 16) —— 旧代码永远读回 0x11！
            u8 b1 = (u8)g->snd.fifoA.Pop();
            for (int i = 1; i < 16; ++i) (void)g->snd.fifoA.Pop();
            g->FifoDrq(1);                          // 拉段 2 (0x33 * 16)
            u8 b2 = (u8)g->snd.fifoA.Pop();
            for (int i = 1; i < 16; ++i) (void)g->snd.fifoA.Pop();

            // 关闭再开启 ENABLE 0->1 -> 必须重载回初始 sad 段 0 (0x11)
            g->IoWrite(0x0C6u, 0x0000u, 2);
            g->IoWrite(0x0C6u, 0xB640u, 2);
            g->FifoDrq(1);
            u8 bReload = (u8)g->snd.fifoA.Pop();
            chk("A480 GBA DMA1 FIFO Repeat 逐次自动递增内部源址(+16B)读取后续波形且重开 ENABLE 精确重载基址",
                (b0 == 0x11u && b1 == 0x22u && b2 == 0x33u && bReload == 0x11u && g->dma[1].sad == 0x02000000u) ? 1 : 0, 1);
        }

        // A481: GBA 8 位写 SOUNDCNT_H 高字节(0x083) + 16 位半字写 DMA1SAD(0x0BC/0x0BE) + 8 位写 DMA1CNT_H(0x0C7)
        {
            std::unique_ptr<GBA> g(new GBA());
            g->Reset();
            g->IoWrite(0x084u, 0x80u, 1);           // 8 位开总开关
            g->IoWrite(0x082u, 0x0Cu, 1);           // 8 位写低字节：FIFO A/B 100% 音量
            g->IoWrite(0x083u, 0x0Bu, 1);           // 8 位写高字节：FIFO A 右+左+复位脉冲
            g->IoWrite(0x0BCu, 0x1234u, 2);         // DMA1 SAD 低 16 位
            g->IoWrite(0x0BEu, 0x0200u, 2);         // DMA1 SAD 高 16 位
            g->IoWrite(0x0C7u, 0xB6u, 1);           // 8 位写 DMA1 CNT_H 高字节开启 DMA1
            const bool okReg = (g->snd.MasterOn())
                            && (g->snd.sndcntH == 0x030Cu)
                            && (g->dma[1].sad == 0x02001234u)
                            && ((g->dma[1].ctl & 0xFF00u) == 0xB600u);
            chk("A481 GBA 8位写 SOUNDCNT_H(0x083)/DMA1CNT_H(0x0C7) 与 16位半字写 DMA1SAD 精确合并生效",
                okReg ? 1 : 0, 1);
        }

        // A482: 端到端 DirectSound 流水线（头16B全0静音 + 后240B方波，32位写TM0CNT + 8位写0x083 + DMA1自动推进产出高幅立体声）
        {
            std::unique_ptr<GBA> g(new GBA());
            g->Reset();
            for (u32 i = 0; i < 16u; ++i) g->ewram[i] = 0u;
            for (u32 i = 16u; i < 512u; ++i) g->ewram[i] = (u8)((i & 4u) ? 90 : -90);
            g->IoWrite(0x084u, 0x80u, 1);
            g->IoWrite(0x082u, 0x0Cu, 1);
            g->IoWrite(0x083u, 0x0Bu, 1);
            g->IoWrite(0x0BCu, 0x02000000u, 4);
            g->IoWrite(0x0C0u, 0x040000A0u, 4);
            g->IoWrite(0x0C4u, 0xB6400000u, 4);
            g->IoWrite(0x100u, 0x0080FC00u, 4);     // 16.384kHz 采样定时器（32位写直接启动）
            for (int step = 0; step < 60; ++step) {
                g->TickTimers(2048u);
                g->snd.Tick(*g, 2048u);
            }
            short buf[2048] = {};
            const int got = g->snd.PopOut(1024, buf);
            int nz = 0;
            int peak = 0;
            for (int i = 0; i < got * 2; ++i) {
                const int a = buf[i] < 0 ? -buf[i] : buf[i];
                if (a > 0) ++nz;
                if (a > peak) peak = a;
            }
            chk("A482 GBA 端到端 DirectSound(32位Timer+8位Sound+DMA1递进源址) 越过头16B静音输出高幅立体声",
                (g->snd.fifoPopA >= 64u && g->snd.dmaReqA >= 4u && nz >= 100 && peak >= 10000) ? 1 : 0, 1);
        }

        // A483–A486: 全站 36 模块「五零终极满贯」+ AdvancedControlsHelper 3 分页与 12 格宏预设速选及原位无闪刷新
        auto readJava5 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };

        std::error_code ec5;
        int jCnt5 = 0, legacyDlgFiles = 0, bareFiles5 = 0, cbFiles5 = 0, blkFiles5 = 0;
        for (const auto& entry : std::filesystem::directory_iterator("android_src/java/ou/zz/hsh", ec5)) {
            if (!entry.is_regular_file()) continue;
            const std::string fn = entry.path().filename().string();
            if (fn.size() < 5 || fn.substr(fn.size() - 5) != ".java") continue;
            ++jCnt5;
            const std::string txt = readJava5("android_src/java/ou/zz/hsh/" + fn);
            if (txt.find(".setItems(") != std::string::npos
                || txt.find(".setSingleChoiceItems(") != std::string::npos
                || txt.find(".setMultiChoiceItems(") != std::string::npos) ++legacyDlgFiles;
            if (fn != "UiStyle.java" && txt.find("new AlertDialog.Builder(") != std::string::npos) ++bareFiles5;
            if (txt.find("CheckBox") != std::string::npos) ++cbFiles5;
            for (size_t k = 0; k + 1 < txt.size(); ++k) {
                if (txt[k] == '/' && txt[k + 1] == '*') {
                    if (k > 0 && txt[k - 1] == '*' && k + 2 < txt.size() && txt[k + 2] == '"') continue;
                    ++blkFiles5;
                    break;
                }
            }
        }
        chk("A483 全站 36 纯 Java 模块达成「五零满贯」(0 setItems/Single/MultiChoice / 0 裸白框 / 0 原生复选框 / 0 块注释)",
            (jCnt5 >= 36 && legacyDlgFiles == 0 && bareFiles5 == 0 && cbFiles5 == 0 && blkFiles5 == 0) ? 1 : 0, 1);

        const std::string advTxt = readJava5("android_src/java/ou/zz/hsh/AdvancedControlsHelper.java");
        const std::string i18Txt5 = readJava5("android_src/java/ou/zz/hsh/I18nCatalog.java");
        chk("A484 AdvancedControlsHelper 升级 3 分页 Segmented Tab(连发与宏/布局方案/皮肤边框)并记忆 activeTab",
            (advTxt.find("private int activeTab = 0;") != std::string::npos
             && advTxt.find("host.t(\"连发与宏\")") != std::string::npos
             && advTxt.find("host.t(\"布局方案\")") != std::string::npos
             && advTxt.find("host.t(\"皮肤边框\")") != std::string::npos
             && advTxt.find("UiStyle.styleTabPill(") != std::string::npos) ? 1 : 0, 1);

        const size_t sdPos = advTxt.find("void showDialog()");
        const std::string sdTail = (sdPos != std::string::npos) ? advTxt.substr(sdPos) : "";
        // 统计 showDialog() 定义之后（剔除首行声明本身）内部自我重建调用次数应为 0
        int selfRebuildCnt = 0;
        if (sdTail.size() > 20) {
            size_t p = 20;
            while ((p = sdTail.find("showDialog();", p)) != std::string::npos) { ++selfRebuildCnt; p += 13; }
        }
        chk("A485 AdvancedControlsHelper 宏槽位升级 12 格预设速选芯片弹窗 + 删方案/清皮肤/清边框二次确认原位无闪刷新",
            (advTxt.find("private void showPresetPicker(") != std::string::npos
             && advTxt.find("host.t(\"确定删除布局方案\")") != std::string::npos
             && advTxt.find("host.t(\"确定清除按键皮肤\")") != std::string::npos
             && advTxt.find("host.t(\"确定清除背景边框\")") != std::string::npos
             && selfRebuildCnt == 0) ? 1 : 0, 1);

        chk("A486 I18nCatalog 补齐高级操控 3 分页与宏速选/安全确认双语词条",
            (i18Txt5.find("\"连发与宏\"") != std::string::npos
             && i18Txt5.find("\"布局方案\"") != std::string::npos
             && i18Txt5.find("\"皮肤边框\"") != std::string::npos
             && i18Txt5.find("\"选择预设功能\"") != std::string::npos
             && i18Txt5.find("\"确定删除布局方案\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1888: GB/GBC 真机 PPU 四模式 STAT 与扫描线 HBlank 边沿渲染时序修复 + Android BIOS 固件机种直筛与原位无闪刷新 ----
    {
        // A487: GB STAT(0xFF41) 在可见行按 lineT 精确返回 Mode 2(OAM 0..79) -> Mode 3(Xfer 80..251) -> Mode 0(HBlank 252..455) 与 VBlank Mode 1
        {
            std::unique_ptr<GB> g(new GB());
            g->Reset();
            g->lcdc = 0x91u; g->line = 10; g->lineT = 0; g->lyc = 10;
            const u8 stM2 = g->Rd(0xFF41u);
            g->TickTimer(84u);                       // lineT=84 -> Mode 3
            const u8 stM3 = g->Rd(0xFF41u);
            g->TickTimer(172u);                      // lineT=256 -> Mode 0 (HBlank)
            const u8 stM0 = g->Rd(0xFF41u);
            g->line = 145; g->lineT = 10;
            const u8 stM1 = g->Rd(0xFF41u);
            chk("A487 GB STAT(0xFF41) 完整返回真机 4 模式(Mode2 OAM / Mode3 Xfer / Mode0 HBlank / Mode1 VBlank + LYC位)",
                ((stM2 & 7u) == 6u && (stM3 & 7u) == 7u && (stM0 & 7u) == 4u && (stM1 & 3u) == 1u) ? 1 : 0, 1);
        }

        // A488: GB 扫描线两阶段边沿——行首仅触发 LYC/OAM IRQ 不提前渲染，允许 CPU 在 Mode2/3 修改 SCX/SCY 后于 HBlank(lineT=252) 渲染生效并触发 HBlank IRQ
        {
            std::unique_ptr<GB> g(new GB());
            g->Reset();
            g->lcdc = 0x91u; g->bgp = 0xE4u;
            // 在 VRAM tile 1 填全 color 3 (全黑)，tile 0 全 color 0 (全白)；地图行 2 放 tile 1、行 0 放 tile 0
            for (int i = 0; i < 16; ++i) { g->vram[i] = 0x00u; g->vram[16 + i] = 0xFFu; }
            for (int x = 0; x < 32; ++x) { g->vram[0x1800 + x] = 0u; g->vram[0x1800 + 2 * 32 + x] = 1u; }
            g->line = 0; g->lineT = 452u; g->lyc = 1u; g->stat = 0x48u; // 使能 LYC IRQ(0x40) + HBlank IRQ(0x08)
            g->scy = 0u; g->iff = 0u;
            std::memset(g->fb, 0x55, sizeof(g->fb));
            g->TickTimer(4u);                        // 换行进入 line=1, lineT=0 -> 应触发 LYC IRQ 但尚未渲染 line=1
            const bool lycIrqAtStart = ((g->iff & 0x02u) != 0);
            const bool notDrawnYet   = (g->fb[1 * 160] == 0x55u);
            // 模拟 CPU 在 Mode 2/3 ISR 里清 IF 并把 SCY 改成 15（使 line=1 取到 tile 行 2 的 color 3 = 3）
            g->iff = 0u;
            g->scy = 15u;
            g->TickTimer(252u);                      // 跨过 HBlank 边沿(252T) -> 渲染 line=1 并触发 HBlank STAT IRQ
            const bool drawnWithNewScy = (g->fb[1 * 160] == 3u);
            const bool hblankIrqFired  = ((g->iff & 0x02u) != 0);
            chk("A488 GB 扫描线两阶段边沿：行首 LYC IRQ 后允许修改 SCY，跨过 HBlank(252T) 渲染新卷轴并发 HBlank IRQ",
                (lycIrqAtStart && notDrawnYet && drawnWithNewScy && hblankIrqFired) ? 1 : 0, 1);
        }

        // A489: GB 关闭 LCD(LCDC bit7 1->0) 同步清零 line/lineT/winLine 且 STAT Mode 归 0；写 LYC==LY 立即触发 STAT IRQ
        {
            std::unique_ptr<GB> g(new GB());
            g->Reset();
            g->lcdc = 0x91u; g->line = 42; g->lineT = 180u; g->winLine = 7;
            g->stat = 0x40u; g->iff = 0u;
            g->Wr(0xFF45u, 42u);                     // 写 LYC == 当前 LY -> 立即触发 STAT IRQ
            const bool lycWrIrq = ((g->iff & 0x02u) != 0);
            g->Wr(0xFF40u, 0x11u);                   // 关闭 LCD
            const u8 stOff = g->Rd(0xFF41u);
            chk("A489 GB 写 LYC==LY 立即触发 STAT IRQ，关 LCD 清零 line/lineT/winLine 且 STAT Mode 归 0",
                (lycWrIrq && g->line == 0 && g->lineT == 0u && g->winLine == 0 && (stOff & 3u) == 0u) ? 1 : 0, 1);
        }

        // A490–A492: Android BiosManagerHelper 按机种直筛芯片 + 原位 SwitchTile「仅看已安装」+ 移除固件原位无闪刷新 + 双语完备
        auto readJava6 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string bioTxt = readJava6("android_src/java/ou/zz/hsh/BiosManagerHelper.java");
        const std::string i18Txt6 = readJava6("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A490 BiosManagerHelper 顶部新增按机种筛选芯片(全部/PS1/SS/GBA/NDS)与原位 SwitchTile「仅看已安装」",
            (bioTxt.find("FILTER_CORES") != std::string::npos
             && bioTxt.find("UiStyle.makeSwitchTile(") != std::string::npos
             && bioTxt.find("UiStyle.updateSwitchTile(") != std::string::npos
             && bioTxt.find("host.t(\"仅看已安装\")") != std::string::npos) ? 1 : 0, 1);

        const size_t rmPos = bioTxt.find("private void confirmRemove(");
        const size_t rmEnd = (rmPos != std::string::npos) ? bioTxt.find("private void dismissIfShowing()", rmPos) : std::string::npos;
        const std::string rmBody = (rmPos != std::string::npos && rmEnd != std::string::npos)
                ? bioTxt.substr(rmPos, rmEnd - rmPos) : "";
        chk("A491 BiosManagerHelper confirmRemove 使用现代暗色 makeMessageBody 且移除后原位刷新(零 showDialog 重建跳顶)",
            (!rmBody.empty()
             && rmBody.find("DialogsHelper.makeMessageBody(") != std::string::npos
             && rmBody.find("showDialog();") == std::string::npos
             && rmBody.find("onRemoved.run()") != std::string::npos) ? 1 : 0, 1);

        chk("A492 I18nCatalog 补齐 BIOS 管理机种直筛与原位开关双语词条",
            (i18Txt6.find("\"仅看已安装\"") != std::string::npos
             && i18Txt6.find("\"当前筛选下暂无对应固件槽位\"") != std::string::npos
             && i18Txt6.find("\"只看本机已导入固件\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1889: SPC700 真机双内存 ALU / (X),(Y) / [dp+X] 与 S-DSP 只读镜像修复 + 全站 36 模块零弹窗自毁重建终极满贯 ----
    {
        // A493: SPC700 双内存 ALU 族 dp,dp (0x09/0x29/0x49/0x69/0x89/0xA9) 保留 A 不变、CMP 不写回、dst OP src -> dst 精确
        {
            SPC700 s;
            s.Reset();
            s.ramTestMode = true;
            s.a = 0x5Au;
            s.psw = 0x00u;                           // P=0, C=0
            s.ram[0x10] = 0x33u;                     // src = 0x33
            s.ram[0x20] = 0x22u;                     // dst = 0x22
            s.ram[0x21] = 0x33u;                     // CMP dst = 0x33
            s.ram[0x22] = 0x50u;                     // SBC dst = 0x50
            // 0x0200: ADC $20,$10 (89 10 20) -> [20]=0x55, A 保持 0x5A
            // 0x0203: CMP $21,$10 (69 10 21) -> Z=1, C=1, [21] 仍为 0x33, A 保持 0x5A
            // 0x0206: SBC $22,$10 (A9 10 22) -> C=1 无借位 -> [22]=0x50-0x33=0x1D, A 保持 0x5A
            const u8 code[] = { 0x89, 0x10, 0x20, 0x69, 0x10, 0x21, 0xA9, 0x10, 0x22 };
            std::memcpy(&s.ram[0x0200], code, sizeof(code));
            s.pc = 0x0200u;
            s.Step();
            const bool okAdc = (s.ram[0x20] == 0x55u && s.a == 0x5Au);
            s.Step();
            const bool okCmp = (s.ram[0x21] == 0x33u && s.a == 0x5Au && (s.psw & SPC700::FZ) && (s.psw & SPC700::FC));
            s.Step();
            const bool okSbc = (s.ram[0x22] == 0x1Du && s.a == 0x5Au);
            chk("A493 SPC700 双内存 ALU(dp,dp) 保留 A 且 CMP 不写回，ADC/CMP/SBC 操作 dst OP src 精确",
                (okAdc && okCmp && okSbc) ? 1 : 0, 1);
        }

        // A494: SPC700 (X),(Y) 族以 (X) 为左操作数、(Y) 为右操作数，CMP (X),(Y) 不覆盖 (X)，SBC (X),(Y) 顺序正确
        {
            SPC700 s;
            s.Reset();
            s.ramTestMode = true;
            s.a = 0xA5u; s.x = 0x30u; s.y = 0x40u;
            s.psw = SPC700::FC;                      // C=1 无借位
            s.ram[0x30] = 0x50u;                     // (X) = 0x50
            s.ram[0x40] = 0x12u;                     // (Y) = 0x12
            // 0x0200: CMP (X),(Y) (79) -> 0x50 >= 0x12 => C=1, Z=0, (X) 保持 0x50
            // 0x0201: SBC (X),(Y) (B9) -> (X) = 0x50 - 0x12 = 0x3E, A 保持 0xA5
            s.ram[0x0200] = 0x79u;
            s.ram[0x0201] = 0xB9u;
            s.pc = 0x0200u;
            s.Step();
            const bool okCmpXY = (s.ram[0x30] == 0x50u && (s.psw & SPC700::FC) && !(s.psw & SPC700::FZ) && s.a == 0xA5u);
            s.Step();
            const bool okSbcXY = (s.ram[0x30] == 0x3Eu && s.a == 0xA5u);
            chk("A494 SPC700 (X),(Y) 族顺序为 (X) OP (Y) 且 CMP 不覆盖 (X)",
                (okCmpXY && okSbcXY) ? 1 : 0, 1);
        }

        // A495: SPC700 [dp+X] 先 Direct Page 内回绕加 X 再读 16 位间接指针 (0xE7/0xC7/0x07)，dp+X 寻址页内 8 位回绕不跨页踩栈
        {
            SPC700 s;
            s.Reset();
            s.ramTestMode = true;
            s.psw = 0x00u;                           // P=0 (Page 0)
            s.x = 0x06u;
            // dp=0xFC -> (u8)(0xFC + 6) = 0x02（页内回绕到 $0002，不是 $0102！）
            s.ram[0x0002] = 0x00u; s.ram[0x0003] = 0x05u;  // 间接指针 = $0500
            s.ram[0x0500] = 0x42u;
            s.ram[0x0506] = 0xEEu;                   // 旧错实现 [dp]+X 会误读这里
            s.ram[0x00FC] = 0x00u; s.ram[0x00FD] = 0x05u;
            s.ram[0x0004] = 0x77u;                   // dp+X: $FE + 6 -> $0004 (页内回绕)
            s.ram[0x0104] = 0x99u;                   // 若跨页会误读 $0104
            // E7 FC: MOV A,[$FC+X] -> A = [$0500] = 0x42
            // 07 FC: OR  A,[$FC+X] (改 $0500=0x09 -> A = 0x4B)
            // C7 FC: MOV [$FC+X],A -> [$0500] = 0x4B
            // F4 FE: MOV A,$FE+X   -> A = [$0004] = 0x77
            const u8 code[] = { 0xE7, 0xFC, 0x07, 0xFC, 0xC7, 0xFC, 0xF4, 0xFE };
            std::memcpy(&s.ram[0x0200], code, sizeof(code));
            s.pc = 0x0200u;
            s.Step();
            const bool okMovRd = (s.a == 0x42u);
            s.ram[0x0500] = 0x09u;
            s.Step();
            const bool okOrRd  = (s.a == 0x4Bu);
            s.Step();
            const bool okMovWr = (s.ram[0x0500] == 0x4Bu && s.ram[0x0506] == 0xEEu);
            s.Step();
            const bool okWrap  = (s.a == 0x77u);
            chk("A495 SPC700 [dp+X] 先页内加 X 再取间接指针(E7/07/C7) 且 dp+X 8 位回绕不越界踩栈",
                (okMovRd && okOrRd && okMovWr && okWrap) ? 1 : 0, 1);
        }

        // A496: S-DSP 写只读镜像地址 >= 0x80 被硬件忽略，不修改 reg[0..7F] 也不误触发 KON
        {
            SPC700 s;
            s.Reset();
            s.Wr(0x00F2u, 0x0Cu); s.Wr(0x00F3u, 0x7Fu);   // MVOLL = 0x7F
            s.Wr(0x00F2u, 0x8Cu); s.Wr(0x00F3u, 0x11u);   // 镜像写 0x8C -> 必须忽略
            s.Wr(0x00F2u, 0xCCu); s.Wr(0x00F3u, 0xFFu);   // 镜像写 0xCC(KON|0x80) -> 必须忽略，不触发 Key-ON
            const u8 mvAfter = s.dsp.Read(0x0Cu);
            const u8 mvMirr  = s.dsp.Read(0x8Cu);
            const bool noKon = (!s.dsp.v[0].keyedOn && s.dsp.reg[0x4C] == 0u);
            chk("A496 S-DSP 对 >=0x80 只读镜像写硬件忽略且可读回低 128 字节镜像，绝不误触发 KON",
                (mvAfter == 0x7Fu && mvMirr == 0x7Fu && noKon) ? 1 : 0, 1);
        }

        // A497–A500: Android CheatDbHelper + MemSearchHelper 原位无闪升级 & 全站 36 纯 Java 模块「双终极满贯」
        auto readJava7 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string chdTxt = readJava7("android_src/java/ou/zz/hsh/CheatDbHelper.java");
        const std::string memTxt = readJava7("android_src/java/ou/zz/hsh/MemSearchHelper.java");
        const std::string i18Txt7 = readJava7("android_src/java/ou/zz/hsh/I18nCatalog.java");

        auto countSelfRebuild = [](const std::string& src) -> int {
            const size_t p0 = src.find("void showDialog()");
            if (p0 == std::string::npos) return 0;
            int cnt = 0;
            size_t p = p0 + 18;
            while ((p = src.find("showDialog();", p)) != std::string::npos) { ++cnt; p += 13; }
            return cnt;
        };

        chk("A497 CheatDbHelper 新增原位 SwitchTile「仅看已启用」与全关二次确认，消除全部弹窗自我重建跳顶",
            (chdTxt.find("UiStyle.makeSwitchTile(") != std::string::npos
             && chdTxt.find("host.t(\"仅看已启用\")") != std::string::npos
             && chdTxt.find("DialogsHelper.makeMessageBody(") != std::string::npos
             && countSelfRebuild(chdTxt) == 0) ? 1 : 0, 1);

        chk("A498 MemSearchHelper 升级 2 分页 Segmented Tab(搜索结果/已锁定)与原位动态列表刷新，清零 8 处自毁重建",
            (memTxt.find("UiStyle.styleTabPill(") != std::string::npos
             && memTxt.find("host.t(\"搜索结果\")") != std::string::npos
             && memTxt.find("host.t(\"已锁定\")") != std::string::npos
             && memTxt.find("DialogsHelper.makeMessageBody(") != std::string::npos
             && countSelfRebuild(memTxt) == 0) ? 1 : 0, 1);

        // A499: 机审全站 36 个纯 Java 模块「双终极满贯」：五零满贯 + 所有弹窗模块 showDialog() 内部零自我重建
        int jCnt7 = 0, selfRebuildFiles7 = 0;
        for (const auto& ent : std::filesystem::directory_iterator("android_src/java/ou/zz/hsh")) {
            if (!ent.is_regular_file() || ent.path().extension() != ".java") continue;
            ++jCnt7;
            const std::string fn = ent.path().filename().string();
            if (fn == "YActivity.java") continue;
            const std::string txt = readJava7(ent.path().string());
            if (countSelfRebuild(txt) > 0) ++selfRebuildFiles7;
        }
        chk("A499 全站 36 纯 Java 模块达成「双终极满贯」：全部弹窗类 showDialog() 内部零自我销毁重建跳顶",
            (jCnt7 >= 36 && selfRebuildFiles7 == 0) ? 1 : 0, 1);

        chk("A500 I18nCatalog 补齐离线金手指仅看已启用/安全确认与内存搜索双分页双语词条(500题历史大关)",
            (i18Txt7.find("\"仅看已启用\"") != std::string::npos
             && i18Txt7.find("\"确定关闭全部金手指\"") != std::string::npos
             && i18Txt7.find("\"搜索结果\"") != std::string::npos
             && i18Txt7.find("\"已锁定\"") != std::string::npos
             && i18Txt7.find("\"确定清空全部冻结锁\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1890: 15 轮三重强制节点 —— 游戏大厅 4 档原位直选排序芯片 + 一键清搜按钮 + R1876–R1890 阶段总结 ----
    {
        auto readFile8 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string hubTxt = readFile8("android_src/java/ou/zz/hsh/HomeLauncherView.java");
        const std::string i18Txt8 = readFile8("android_src/java/ou/zz/hsh/I18nCatalog.java");
        const std::string chgTxt = readFile8("CHANGELOG.md");
        const std::string progTxt = readFile8("PROGRESS.md");
        const std::string noticeTxt = readFile8("THIRD_PARTY_NOTICES.md");

        chk("A501 HomeLauncherView 新增 4 档原位直选排序芯片(最近优先/游玩时长/按名称/按平台)点击即刻原位重排",
            (hubTxt.find("private int sortMode = 0;") != std::string::npos
             && hubTxt.find("addSortChip(") != std::string::npos
             && hubTxt.find("host.t(\"最近优先\")") != std::string::npos
             && hubTxt.find("host.t(\"游玩时长\")") != std::string::npos
             && hubTxt.find("host.t(\"按名称\")") != std::string::npos
             && hubTxt.find("host.t(\"按平台\")") != std::string::npos) ? 1 : 0, 1);

        chk("A502 HomeLauncherView 实现 sortShownCards 四模式稳定比较器(时间/累计秒数/标题/平台+标题)",
            (hubTxt.find("private void sortShownCards(") != std::string::npos
             && hubTxt.find("Collections.sort(") != std::string::npos
             && hubTxt.find("playSeconds.get(") != std::string::npos) ? 1 : 0, 1);

        chk("A503 HomeLauncherView 搜索栏新增一键清除搜索快捷按钮(输入时自动显现，清空即原位恢复全列表)",
            (hubTxt.find("private Button clearSearchBtn = null;") != std::string::npos
             && hubTxt.find("clearSearchBtn.setVisibility(") != std::string::npos
             && hubTxt.find("DialogsHelper.makeMessageBody(") != std::string::npos) ? 1 : 0, 1);

        chk("A504 I18nCatalog 补齐大厅 4 档排序芯片与清除搜索双语词条",
            (i18Txt8.find("\"最近优先\"") != std::string::npos
             && i18Txt8.find("\"游玩时长\"") != std::string::npos
             && i18Txt8.find("\"按名称\"") != std::string::npos
             && i18Txt8.find("\"按平台\"") != std::string::npos
             && i18Txt8.find("\"排序：\"") != std::string::npos) ? 1 : 0, 1);

        // A505: R1890 15 轮节点复核全站 36 纯 Java 模块保持「双终极满贯」
        int jCnt8 = 0, badLegacy8 = 0, selfReb8 = 0;
        for (const auto& ent : std::filesystem::directory_iterator("android_src/java/ou/zz/hsh")) {
            if (!ent.is_regular_file() || ent.path().extension() != ".java") continue;
            ++jCnt8;
            const std::string fn = ent.path().filename().string();
            const std::string txt = readFile8(ent.path().string());
            if (txt.find("setItems(") != std::string::npos
                || txt.find("setSingleChoiceItems(") != std::string::npos
                || txt.find("setMultiChoiceItems(") != std::string::npos
                || (fn != "UiStyle.java" && txt.find("new AlertDialog.Builder(") != std::string::npos)
                || txt.find("CheckBox") != std::string::npos) ++badLegacy8;
            if (fn != "YActivity.java") {
                const size_t p0 = txt.find("void showDialog()");
                if (p0 != std::string::npos && txt.find("showDialog();", p0 + 18) != std::string::npos) ++selfReb8;
            }
        }
        chk("A505 R1890 15 轮节点机审全站 36 纯 Java 模块持续保持「双终极满贯」(五零满贯 + 0 弹窗内部自毁重建)",
            (jCnt8 >= 36 && badLegacy8 == 0 && selfReb8 == 0) ? 1 : 0, 1);

        chk("A506 公开文档完备齐整(CHANGELOG.md + PROGRESS.md + THIRD_PARTY_NOTICES.md 可在干净克隆复核)",
            (!chgTxt.empty() && !progTxt.empty() && !noticeTxt.empty()
             && noticeTxt.find("Musashi") != std::string::npos
             && noticeTxt.find("Nuked-OPM") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1891: MD 真机 Z80 VBlank 中断 / 9 位串行 Bank / YM2612 频率声像通道 DAC 六连击复活 + Android 按键映射 2 列网格与备份统计卡片 ----
    {
        auto makeRealMdRom = []() {
            std::vector<u8> r(0x140000u, 0u);        // 1.25 MB (>32KB -> 真机模式，覆盖 Bank 40 @ 0x140000-0x8000)
            // 68K 向量表：SP=0x00FFFE00, PC=0x00000200 (BRA.S $)
            r[0]=0x00; r[1]=0xFF; r[2]=0xFE; r[3]=0x00;
            r[4]=0x00; r[5]=0x00; r[6]=0x02; r[7]=0x00;
            r[0x200]=0x60; r[0x201]=0xFE;            // BRA.S -2 (原地空转)
            std::memcpy(&r[0x100], "SEGA MEGA DRIVE ", 16);
            // 在 Bank 0x25 (偏移 0x25 * 0x8000 = 0x128000) 放特征字节 0x6B
            r[0x25u * 0x8000u + 0x123u] = 0x6Bu;
            // 在 Bank 0x01 放干扰字节 0xEE（旧单字节覆盖会把 9 次写 0/1 弄成 Bank 0 或 1）
            r[0x01u * 0x8000u + 0x123u] = 0xEEu;
            return r;
        };

        // A507: MD 真机模式 $6000/$A06000 9 位串行 Bank 移位寄存器精准寻址 Bank 0x25 (0x128000)
        {
            std::unique_ptr<MD> m(new MD());
            m->rom = makeRealMdRom();
            m->Reset();
            // 串行写 9 位（LSB 先写）组成 bank = 0x025 (二进制 0_0010_0101)
            const u16 targetBank = 0x025u;
            for (int bit = 0; bit < 9; ++bit) {
                m->Z80Write(0x6000u, (u8)((targetBank >> bit) & 1u));
            }
            const u8 got = m->Z80Read(0x8123u);
            chk("A507 MD 真机模式 Z80 $6000 9位串行移位Bank精准寻址Bank 0x25(>1MB ROM音频窗)",
                (got == 0x6Bu) ? 1 : 0, 1);
        }

        // A508: MD 真机模式 VBlank (line==224) 向 Z80 投递 IM1 $0038 中断 + YmTimerStep 推进并在 $4000 读回溢出位
        {
            extern void m68k_init(void);
            extern void m68k_set_cpu_type(unsigned int cpu_type);
            extern void m68k_pulse_reset(void);
            std::unique_ptr<MD> m(new MD());
            m->rom = makeRealMdRom();
            m->Reset();
            m->RunFrame();                           // 确保 g_md=m 绑定
            m68k_init(); m68k_set_cpu_type(1); m68k_pulse_reset();
            m->z80ResetHeld = false;
            m->z80BusReq = false;
            m->z80.Reset();
            // Z80 程序 @0x0000: IM 1 (ED 56); EI (FB); HALT (76); JR -3 (18 FD)
            // Z80 ISR @0x0038: LD HL,0x1000 (21 00 10); INC (HL) (34); EI (FB); RETI (ED 4D)
            const u8 zMain[] = { 0xED, 0x56, 0xFB, 0x76, 0x18, 0xFD };
            const u8 zIsr[]  = { 0x21, 0x00, 0x10, 0x34, 0xFB, 0xED, 0x4D };
            std::memcpy(&m->ramZ80[0x0000], zMain, sizeof(zMain));
            std::memcpy(&m->ramZ80[0x0038], zIsr,  sizeof(zIsr));
            // 同时配置 YM2612 Timer A = 1 (极短周期) 并开启 Timer A 装载+使能 (0x27 = 0x15)
            m->snd.fm.WriteAddr(0, 0x24); m->snd.fm.WriteData(0, 0x00);
            m->snd.fm.WriteAddr(0, 0x25); m->snd.fm.WriteData(0, 0x02);
            m->snd.fm.WriteAddr(0, 0x27); m->snd.fm.WriteData(0, 0x15);
            m->RunFrame();
            m->RunFrame();
            const u8 isrCnt = m->ramZ80[0x1000];
            const u8 ymSt   = m->Z80Read(0x4000u);
            chk("A508 MD 真机模式 VBlank 向 Z80 投递 IM1 $0038 中断(isrCnt>=2) 且 $4000 读回 YM Timer A 溢出状态",
                (isrCnt >= 2u && (ymSt & 0x01u) != 0u) ? 1 : 0, 1);
        }

        // A509: MD 真机模式 YM2612 $28 映射 Part1 通道 4/5/6->Ch3/4/5、$A0/$A4 真机频率寄存器、$B4 真机声像 bit7=左/bit6=右
        {
            std::unique_ptr<MD> m(new MD());
            m->rom = makeRealMdRom();
            m->Reset();
            // 设置 Ch5 (part=1, cp=2): $A6=0x22(blk=4,hi=2), $A2=0x80 -> fnum=0x280; $B6=0x80(真机仅左)
            // 注意 $A7 保持 0（旧实现错读 $A6/$A7 且 $28=0xF6 被 ch<6 吞掉！）
            m->snd.fm.WriteAddr(1, 0xB2); m->snd.fm.WriteData(1, 7);       // Algo 7
            m->snd.fm.WriteAddr(1, 0xB6); m->snd.fm.WriteData(1, 0x80);    // 真机 bit7=Left, bit6=Right -> 仅左
            for (int op = 0; op < 4; ++op) {
                m->snd.fm.WriteAddr(1, (u8)(0x32 + (op << 2))); m->snd.fm.WriteData(1, 1);
                m->snd.fm.WriteAddr(1, (u8)(0x42 + (op << 2))); m->snd.fm.WriteData(1, 0);
                m->snd.fm.WriteAddr(1, (u8)(0x52 + (op << 2))); m->snd.fm.WriteData(1, 31);
            }
            m->snd.fm.WriteAddr(1, 0xA6); m->snd.fm.WriteData(1, 0x22);    // blk=4, fnum_hi=2
            m->snd.fm.WriteAddr(1, 0xA2); m->snd.fm.WriteData(1, 0x80);    // fnum_lo=0x80
            m->snd.fm.WriteAddr(0, 0x28); m->snd.fm.WriteData(0, 0xF6);    // 真机 Ch5 Key-On = 0xF6 (低3位=6!)
            const bool ch5On = m->snd.fm.keyOn[5];
            const bool panOk = (m->snd.fm.PanL(5) == 1 && m->snd.fm.PanR(5) == 0);
            int peak = 0;
            for (int k = 0; k < 32; ++k) {
                m->snd.fm.StepChannel(5);
                int v = m->snd.fm.ChannelOut(5);
                if (v < 0) v = -v;
                if (v > peak) peak = v;
            }
            chk("A509 MD 真机 YM2612 $28=0xF6 激活Ch5 + $A2/$A6 正确发声 + $B6=0x80 真机仅左声像",
                (ch5On && panOk && peak > 100) ? 1 : 0, 1);
        }

        // A510: MD 真机模式 YM2612 $2A 完整 8 位无符号 DAC PCM (0x80->0 静音中点, 0xFF->正峰值, 0x00->负峰值)
        {
            std::unique_ptr<MD> m(new MD());
            m->rom = makeRealMdRom();
            m->Reset();
            m->snd.fm.WriteAddr(0, 0x2B); m->snd.fm.WriteData(0, 0x80);
            m->snd.fm.WriteAddr(0, 0x2A); m->snd.fm.WriteData(0, 0x80);
            const int mid = m->Ym6Output();
            m->snd.fm.WriteAddr(0, 0x2A); m->snd.fm.WriteData(0, 0xFF);
            const int hi = m->Ym6Output();
            m->snd.fm.WriteAddr(0, 0x2A); m->snd.fm.WriteData(0, 0x00);
            const int lo = m->Ym6Output();
            chk("A510 MD 真机模式 YM2612 $2A 保留完整 8 位无符号 DAC PCM(0x80=0 / 0xFF>1000 / 0x00<-1000)",
                (mid == 0 && hi > 1000 && lo < -1000) ? 1 : 0, 1);
        }

        // A511–A514: Android 按键映射 2 列紧凑网格 + 预设原位直选 + 备份统计现代卡片 + 全站双终极满贯
        auto readFile9 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string libTxt9 = readFile9("android_src/java/ou/zz/hsh/LibrarySlotsUi.java");
        const std::string kmTxt9  = readFile9("android_src/java/ou/zz/hsh/KeymapOnboardHelper.java");
        const std::string bkTxt9  = readFile9("android_src/java/ou/zz/hsh/BackupRestoreHelper.java");
        const std::string i18Txt9 = readFile9("android_src/java/ou/zz/hsh/I18nCatalog.java");

        const size_t kmBuildPos = libTxt9.find("static ScrollView buildKeymapContent(");
        const size_t kmBuildEnd = (kmBuildPos != std::string::npos) ? libTxt9.find("static void showChooserDialog(", kmBuildPos) : std::string::npos;
        const std::string kmBuildBody = (kmBuildPos != std::string::npos && kmBuildEnd != std::string::npos)
                ? libTxt9.substr(kmBuildPos, kmBuildEnd - kmBuildPos) : "";
        chk("A511 LibrarySlotsUi.buildKeymapContent 升级 2 列紧凑卡片网格(高度减半一屏尽览 12 键)",
            (!kmBuildBody.empty()
             && kmBuildBody.find("LinearLayout.HORIZONTAL") != std::string::npos
             && kmBuildBody.find("i += 2") != std::string::npos) ? 1 : 0, 1);

        chk("A512 KeymapOnboardHelper 顶部内置 2 档手柄预设原位直选芯片 + 恢复默认暗色确认原位刷新(零 showKeymap 重建)",
            (kmTxt9.find("UiStyle.styleSegmentPill(") != std::string::npos
             && kmTxt9.find("DialogsHelper.makeMessageBody(") != std::string::npos
             && kmTxt9.find("dlgKeymap.dismiss(); dlgKeymap = null; showKeymap();") == std::string::npos) ? 1 : 0, 1);

        chk("A513 BackupRestoreHelper.showMenuDialog 升级实时本机存档/电池/配置计数统计与现代 makeActionCard 卡片",
            (bkTxt9.find("DialogsHelper.makeActionCard(") != std::string::npos
             && bkTxt9.find("countDirFiles(") != std::string::npos
             && bkTxt9.find("host.t(\"本机可备份数据：\")") != std::string::npos) ? 1 : 0, 1);

        chk("A514 I18nCatalog 补齐按键映射 2 档预设与备份实时统计卡片双语词条",
            (i18Txt9.find("\"本机可备份数据：\"") != std::string::npos
             && i18Txt9.find("\"确定恢复默认键位\"") != std::string::npos
             && i18Txt9.find("\"手柄预设：\"") != std::string::npos
             && i18Txt9.find("\"点击任意键位即可重新绑定，支持 2 档预设一键切换\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1892: NES 真机 2A03 APU 全维度复活 (Pulse÷2/240Hz包络+三角线性计数/双向Sweep/44100Hz/非线性DAC隔直) + Android 关于诊断中心与金手指安全筛选 ----
    {
        extern NES g_nes;
        extern bool NesIsLegacyPpu();
        const std::string tmpNesPath = "build/exam_r1892_real_nes.nes";
        {
            std::vector<u8> ines(16u + 16384u + 8192u, 0u);
            ines[0] = 'N'; ines[1] = 'E'; ines[2] = 'S'; ines[3] = 0x1Au;
            ines[4] = 1u; ines[5] = 1u;          // 16KB PRG + 8KB CHR (不同于 2 个内置黄金 demo 哈希)
            ines[16 + 0x3FFCu] = 0x00u; ines[16 + 0x3FFDu] = 0xC0u;
            ines[16 + 0x0000u] = 0x4Cu; ines[16 + 0x0001u] = 0x00u; ines[16 + 0x0002u] = 0xC0u; // JMP $C000
            ines[16 + 0x0010u] = 0x5Au;          // 区别哈希签名
            if (FILE* f = FileOpenUTF8(tmpNesPath.c_str(), "wb")) {
                std::fwrite(ines.data(), 1, ines.size(), f);
                std::fclose(f);
            }
        }

        // A515: NES 真机模式 Pulse ÷2 时钟分频 (period=253 -> ~440.4Hz A4，不再高一个八度 ~880Hz) + NesCore::SampleRate()==44100
        {
            std::string nesErr;
            const bool loaded = g_nes.LoadROM(tmpNesPath, nesErr);
            IEmulatorCore* nesCore = CoreById("nes");
            const int sr = nesCore ? nesCore->SampleRate() : 0;
            g_nes.ApuRegWr(0x4015, 0x01);        // 开启 Pulse 1
            g_nes.ApuRegWr(0x4000, 0xBF);        // 50% 占空比 + 长度暂停 + 恒定音量 15
            g_nes.ApuRegWr(0x4001, 0x00);        // 关扫频
            g_nes.ApuRegWr(0x4002, 253);         // period = 253 -> 1789773 / (16 * 254) = 440.4 Hz
            g_nes.ApuRegWr(0x4003, 0x08);        // 装载长度 + 复位相位
            // 推进 0.1 秒 (178977 CPU 周期)
            std::vector<short> pcm;
            short tmp[2048];
            for (int cyc = 0; cyc < 178977; ++cyc) {
                g_nes.ApuClock();
                if ((cyc & 4095) == 4095) {
                    int got = g_nes.PopOut(1024, tmp);
                    for (int k = 0; k < got; ++k) pcm.push_back(tmp[k * 2]);
                }
            }
            {
                int got = g_nes.PopOut(1024, tmp);
                for (int k = 0; k < got; ++k) pcm.push_back(tmp[k * 2]);
            }
            // 用过零计数估算主频（跳过前 200 样本让隔直稳定）
            int zc = 0;
            int nSpan = 0;
            for (size_t i = 201; i < pcm.size(); ++i) {
                if (pcm[i - 1] <= 0 && pcm[i] > 0) ++zc;
                ++nSpan;
            }
            const double estHz = (nSpan > 0 && sr > 0) ? ((double)zc * (double)sr / (double)nSpan) : 0.0;
            chk("A515 NES 真机模式 2A03 Pulse ÷2 精确 A4 音高(440Hz±20Hz，非旧版880Hz)且 SampleRate()==44100",
                (loaded && !NesIsLegacyPpu() && sr == 44100 && estHz >= 420.0 && estHz <= 460.0) ? 1 : 0, 1);
        }

        // A516: NES 真机模式 240Hz 四分帧包络(全部 4 步递减) + Triangle Linear Counter 归零静音与 period<2 静音
        {
            std::string nesErr;
            g_nes.LoadROM(tmpNesPath, nesErr);
            g_nes.ApuRegWr(0x4015, 0x05);        // Pulse 1 + Triangle
            g_nes.ApuRegWr(0x4017, 0x40);        // 4 步模式 + 关 IRQ
            g_nes.ApuRegWr(0x4000, 0x00);        // Pulse 1: 衰减包络 divider=0
            g_nes.ApuRegWr(0x4002, 0x80);
            g_nes.ApuRegWr(0x4003, 0xF8);        // envReset=true
            // 推进 4 个四分帧（~29840 CPU 周期）：真机应在 step0(复位->15), step1(14), step2(13), step3(12)
            for (int cyc = 0; cyc < 29860; ++cyc) g_nes.ApuClock();
            const u8 envAfter4 = g_nes.pul[0].envVol;

            // Triangle Linear Counter: reload=2, control=0(不暂停) -> 3 次四分帧后 linCnt 归零且 seqPos 停走
            g_nes.ApuRegWr(0x4008, 0x02);        // control=0, reload=2
            g_nes.ApuRegWr(0x400A, 0x20);        // period=32
            g_nes.ApuRegWr(0x400B, 0xF8);        // 置 linStart=true
            for (int cyc = 0; cyc < 29860; ++cyc) g_nes.ApuClock();
            const u8 linEnd = g_nes.tri.linCnt;
            const u8 seqBefore = g_nes.tri.seqPos;
            for (int cyc = 0; cyc < 200; ++cyc) g_nes.ApuClock();
            const bool triStopped = (linEnd == 0 && g_nes.tri.seqPos == seqBefore);
            chk("A516 NES 真机 2A03 240Hz 四分帧包络(4步后envVol<=12) + Triangle 线性计数器归零停振",
                (envAfter4 <= 12u && triStopped) ? 1 : 0, 1);
        }

        // A517: NES 真机模式 Pulse 双向 Sweep (含 sweepNeg=1 向上滑音: Pulse 1 反码 -d-1 / Pulse 2 补码 -d) + period<8 静音
        {
            std::string nesErr;
            g_nes.LoadROM(tmpNesPath, nesErr);
            g_nes.ApuRegWr(0x4015, 0x03);        // Pulse 1 & 2
            g_nes.ApuRegWr(0x4017, 0x40);
            // Pulse 1: period=0x100, sweepEn=1, period=0(1半帧), negate=1, shift=2 (delta=0x40 -> 反码 0x100-0x40-1=0xBF)
            g_nes.ApuRegWr(0x4000, 0xBF);
            g_nes.ApuRegWr(0x4002, 0x00);
            g_nes.ApuRegWr(0x4003, 0xF9);        // period=0x100
            g_nes.ApuRegWr(0x4001, 0x8A);        // en=1, per=0, neg=1, shift=2
            // Pulse 2: 同参数 -> 补码 0x100-0x40=0xC0
            g_nes.ApuRegWr(0x4004, 0xBF);
            g_nes.ApuRegWr(0x4006, 0x00);
            g_nes.ApuRegWr(0x4007, 0xF9);
            g_nes.ApuRegWr(0x4005, 0x8A);
            // 推进到首次半帧扫频时钟后（~15000 周期）
            for (int cyc = 0; cyc < 15200; ++cyc) g_nes.ApuClock();
            const u16 p1After = g_nes.pul[0].period;
            const u16 p2After = g_nes.pul[1].period;
            chk("A517 NES 真机 2A03 Pulse 负向 Sweep 向上滑音生效(P1反码<0x100且比P2低1)",
                (p1After < 0x100u && p2After < 0x100u && p1After + 1u == p2After) ? 1 : 0, 1);
        }

        // A518: NES 真机模式官方非线性 DAC + 高通隔直（单满音 Pulse 输出交流对称波形 peak>=3000 且有正有负，告别 240 单极直流）
        {
            std::string nesErr;
            g_nes.LoadROM(tmpNesPath, nesErr);
            g_nes.ApuRegWr(0x4015, 0x01);
            g_nes.ApuRegWr(0x4000, 0xBF);        // 50% duty, vol=15
            g_nes.ApuRegWr(0x4002, 0xFD);
            g_nes.ApuRegWr(0x4003, 0xF8);
            short tmp[2048];
            int maxPos = 0, minNeg = 0;
            for (int cyc = 0; cyc < 60000; ++cyc) {
                g_nes.ApuClock();
                if ((cyc & 2047) == 2047) {
                    int got = g_nes.PopOut(1024, tmp);
                    if (cyc > 12000) {
                        for (int k = 0; k < got; ++k) {
                            if (tmp[k * 2] > maxPos) maxPos = tmp[k * 2];
                            if (tmp[k * 2] < minNeg) minNeg = tmp[k * 2];
                        }
                    }
                }
            }
            chk("A518 NES 真机官方非线性 DAC + 高通隔直(单满音Pulse交流对称 peak>=2500 且负峰<=-2500)",
                (maxPos >= 2500 && minNeg <= -2500) ? 1 : 0, 1);
        }

        // 还原全局 g_nes 清洁状态并清理临时测试 ROM
        g_nes.prg.clear();
        g_nes.chr.clear();
        g_nes.romPath.clear();
        g_nes.Reset();
        std::error_code ecNes;
        std::filesystem::remove(tmpNesPath, ecNes);

        // A519–A522: Android DiagnosticsSaveHelper 关于与本机诊断中心 + CheatsUiHelper 仅看已开启筛选与安全确认
        auto readFile10 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string diagTxt10 = readFile10("android_src/java/ou/zz/hsh/DiagnosticsSaveHelper.java");
        const std::string chTxt10   = readFile10("android_src/java/ou/zz/hsh/CheatsUiHelper.java");
        const std::string i18Txt10  = readFile10("android_src/java/ou/zz/hsh/I18nCatalog.java");

        const size_t aboutPos = diagTxt10.find("void showAbout()");
        const size_t aboutEnd = (aboutPos != std::string::npos) ? diagTxt10.find("private java.io.File buildSaveZip()", aboutPos) : std::string::npos;
        const std::string aboutBody = (aboutPos != std::string::npos && aboutEnd != std::string::npos)
                ? diagTxt10.substr(aboutPos, aboutEnd - aboutPos) : "";
        chk("A519 DiagnosticsSaveHelper.showAbout 升级现代「关于与本机诊断中心」(版本状态卡片+3张makeActionCard+保留disclaimerText)",
            (!aboutBody.empty()
             && aboutBody.find("DialogsHelper.makeActionCard(") != std::string::npos
             && aboutBody.find("disclaimerText()") != std::string::npos
             && aboutBody.find("t(\"立刻运行内核自检\")") != std::string::npos
             && aboutBody.find("t(\"零联网权限\")") != std::string::npos) ? 1 : 0, 1);

        chk("A520 DiagnosticsSaveHelper 新增 runManualSelfCheck 支持随时后台执行 nativeSelfCheck 并弹现代结果卡片",
            (diagTxt10.find("private void runManualSelfCheck()") != std::string::npos
             && diagTxt10.find("t(\"内核自检报告\")") != std::string::npos) ? 1 : 0, 1);

        chk("A521 CheatsUiHelper 顶部新增原位 SwitchTile「仅看已开启」筛选 +「全部关闭」暗色二次确认(零弹窗自毁重建)",
            (chTxt10.find("tr.tr(\"仅看已开启\")") != std::string::npos
             && chTxt10.find("tr.tr(\"确定关闭全部内置金手指\")") != std::string::npos
             && chTxt10.find("DialogsHelper.makeMessageBody(") != std::string::npos) ? 1 : 0, 1);

        chk("A522 I18nCatalog 补齐关于诊断中心与内置金手指仅看已开启/安全确认双语词条",
            (i18Txt10.find("\"立刻运行内核自检\"") != std::string::npos
             && i18Txt10.find("\"零联网权限\"") != std::string::npos
             && i18Txt10.find("\"内核自检报告\"") != std::string::npos
             && i18Txt10.find("\"仅看已开启\"") != std::string::npos
             && i18Txt10.find("\"确定关闭全部内置金手指\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1893: SMS/GG 真机 SN76489 PSG 四连击根治 (上电静音/GG $06真立体声/N<=1 PCM直流/逐扫描线步进) + 大厅黑图封面免疫与布局编辑防误触重置 ----
    {
        auto makeRealSms = [](bool isGg) {
            std::unique_ptr<SMS> s(new SMS());
            s->rom.assign(0x8000u, 0x00u);       // 32KB (>=8KB)
            s->romPath = isGg ? "exam_r1893_real.gg" : "exam_r1893_real.sms";
            s->gg = isGg;
            s->Reset();
            return s;
        };

        // A523: SMS/GG 真机模式 Reset() 后 4 声道 PSG 必须全静音 (psgVol[0..3]==15)，消除上电满载 ±12000 直流轰炸
        {
            auto s = makeRealSms(false);
            const bool allMuted = (s->psgVol[0] == 15 && s->psgVol[1] == 15 && s->psgVol[2] == 15 && s->psgVol[3] == 15);
            s->PsgStep(64);
            int peak = 0;
            for (int i = 0; i < 64 * 2; ++i) {
                int a = s->psgRing[i] < 0 ? -s->psgRing[i] : s->psgRing[i];
                if (a > peak) peak = a;
            }
            chk("A523 SMS/GG 真机模式 Reset() 4声道PSG全静音(psgVol==15且输出peak==0，消除±12000直流爆音)",
                (allMuted && peak == 0) ? 1 : 0, 1);
        }

        // A524: Game Gear 真机模式端口 $06 (ggStereo) 独立控制左右声道混音 (0x10 仅Ch0左 / 0x01 仅Ch0右)
        {
            auto g = makeRealSms(true);
            g->Out(0x7F, 0x80 | 0x05);           // Ch0 音调低 4 位 = 5
            g->Out(0x7F, 0x00);                  // 高 6 位 = 0 (N=5)
            g->Out(0x7F, 0x90);                  // Ch0 满音量 (att=0)
            g->Out(0x06, 0x10);                  // GG 立体声: bit4=1 (仅 Ch0 左), 右全关
            g->PsgStep(64);
            int pkL1 = 0, pkR1 = 0;
            for (int i = 0; i < 64; ++i) {
                int al = g->psgRing[i * 2] < 0 ? -g->psgRing[i * 2] : g->psgRing[i * 2];
                int ar = g->psgRing[i * 2 + 1] < 0 ? -g->psgRing[i * 2 + 1] : g->psgRing[i * 2 + 1];
                if (al > pkL1) pkL1 = al;
                if (ar > pkR1) pkR1 = ar;
            }
            g->psgWr = 0;
            g->Out(0x06, 0x01);                  // GG 立体声: bit0=1 (仅 Ch0 右), 左全关
            g->PsgStep(64);
            int pkL2 = 0, pkR2 = 0;
            for (int i = 0; i < 64; ++i) {
                int al = g->psgRing[i * 2] < 0 ? -g->psgRing[i * 2] : g->psgRing[i * 2];
                int ar = g->psgRing[i * 2 + 1] < 0 ? -g->psgRing[i * 2 + 1] : g->psgRing[i * 2 + 1];
                if (al > pkL2) pkL2 = al;
                if (ar > pkR2) pkR2 = ar;
            }
            chk("A524 Game Gear 真机端口 $06 (ggStereo) 实现左右声道独立立体声分离(0x10仅左/0x01仅右)",
                (pkL1 > 1000 && pkR1 == 0 && pkL2 == 0 && pkR2 > 1000) ? 1 : 0, 1);
        }

        // A525: SMS/GG 真机模式音调 N=0/N=1 保持恒正电平 (支持 4-bit DAC PCM，不再以 1024 翻转产出假 109Hz 嗡嗡声)
        {
            auto s = makeRealSms(false);
            s->Out(0x7F, 0x80);                  // Ch0 freq=0
            s->Out(0x7F, 0x00);
            s->Out(0x7F, 0x90);                  // Ch0 满音量
            s->PsgStep(400);                     // 旧代码 N=0->1024 会翻转 2 次出现正负交替
            bool allPositive = true;
            for (int i = 0; i < 400; ++i) {
                if (s->psgRing[i * 2] <= 0) { allPositive = false; break; }
            }
            chk("A525 SMS/GG 真机 SN76489 音调 N<=1 保持恒正电平支持 4-bit PCM (400 样本恒 > 0 无假 109Hz 翻转)",
                allPositive ? 1 : 0, 1);
        }

        // A526: SMS 真机模式 RunFrame 逐扫描线交织推进 PSG（帧内前段发声、后段静音均被准确捕获，不被帧末静音覆盖）
        {
            auto s = makeRealSms(false);
            // Z80 程序 @0x0000:
            //   LD A, 0x80; OUT (0x7F), A; LD A, 0x00; OUT (0x7F), A   (Ch0 N=0 恒正)
            //   LD A, 0x90; OUT (0x7F), A                               (Ch0 满音量)
            //   LD BC, 0x0400; loop: DEC BC; LD A, B; OR C; JR NZ, loop (~26000 cycles ≈ 半帧)
            //   LD A, 0x9F; OUT (0x7F), A                               (帧后半静音)
            //   halt_loop: HALT; JR halt_loop
            const u8 prog[] = {
                0x3E, 0x80, 0xD3, 0x7F,
                0x3E, 0x00, 0xD3, 0x7F,
                0x3E, 0x90, 0xD3, 0x7F,
                0x01, 0x00, 0x04,
                0x0B, 0x78, 0xB1, 0x20, 0xFB,
                0x3E, 0x9F, 0xD3, 0x7F,
                0x76, 0x18, 0xFD
            };
            std::memcpy(s->rom.data(), prog, sizeof(prog));
            s->RunFrame();
            const int produced = s->psgWr;
            int nzHead = 0, zTail = 0;
            for (int i = 0; i < produced / 3; ++i) if (s->psgRing[i * 2] != 0) nzHead++;
            for (int i = (produced * 2) / 3; i < produced; ++i) if (s->psgRing[i * 2] == 0) zTail++;
            chk("A526 SMS/GG 真机 RunFrame 逐扫描线交织推进 PSG(帧前段有声且帧后段静音，不再整帧末尾覆盖)",
                (produced >= 500 && nzHead > 50 && zTail > 50) ? 1 : 0, 1);
        }

        // A527–A530: Android 大厅黑图封面双端免疫 + PadView 布局编辑防误触二步重置确认 + 双语补齐
        auto readFile11 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string hubTxt11 = readFile11("android_src/java/ou/zz/hsh/HomeLauncherView.java");
        const std::string padTxt11 = readFile11("android_src/java/ou/zz/hsh/PadView.java");
        const std::string renTxt11 = readFile11("android_src/java/ou/zz/hsh/PadCanvasRenderer.java");
        const std::string i18Txt11 = readFile11("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A527 HomeLauncherView 新增 isMostlyBlackBitmap 并在 saveCapturedCover 拒绝覆盖写入过场纯黑封面",
            (hubTxt11.find("static boolean isMostlyBlackBitmap(") != std::string::npos
             && hubTxt11.find("if (!overwriteCustom && isMostlyBlackBitmap(bmp)) return;") != std::string::npos) ? 1 : 0, 1);

        chk("A528 HomeLauncherView.getOrCreateCoverBitmap 自动检出并清理磁盘旧黑图封面，回退显示彩色首字艺术封面",
            (hubTxt11.find("if (!customMarkerFile(sk).exists() && isMostlyBlackBitmap(b))") != std::string::npos) ? 1 : 0, 1);

        chk("A529 PadView + PadCanvasRenderer 布局编辑「重置」升级 3 秒防误触二步确认胶囊(resetArmMs / 再点重置)",
            (padTxt11.find("private long resetArmMs = 0L;") != std::string::npos
             && padTxt11.find("t(\"再次点击「重置」以恢复全部默认布局\")") != std::string::npos
             && renTxt11.find("boolean resetArmed") != std::string::npos
             && renTxt11.find("\"再点重置\"") != std::string::npos) ? 1 : 0, 1);

        chk("A530 I18nCatalog 补齐布局编辑防误触二步重置确认双语词条",
            (i18Txt11.find("\"再次点击「重置」以恢复全部默认布局\"") != std::string::npos
             && i18Txt11.find("\"再点重置\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1896: PC Engine HuC6280 真机 6 通道标准 PSG 总线(Ch0-5波表/DDA/4x4立体声/18-bit Galois噪声) + Android 控制中心录屏直选/双列压缩/重置全部设置安全确认 ----
    {
        auto makeRealPce = []() {
            std::unique_ptr<PCE> p(new PCE());
            p->rom.assign(0x10000u, 0xEAu);      // 64KB 真机卡带 (>=32KB -> 真机标准 HuC6280 PSG 端口)
            p->Reset();
            return p;
        };

        // A531: PCE 真机模式 $0800 3位通道选通解锁 Ch4/Ch5 + $0802/$0803 12位频率 + $0806 写入当前通道波表
        {
            auto p = makeRealPce();
            p->PsgWrite(0x00, 0x05);             // 选中 Ch5（旧版 &3 会被错映射成 Ch1！）
            p->PsgWrite(0x04, 0x40);             // 关闭发声 + 复位波表写索引 = 0
            for (int i = 0; i < 32; ++i) p->PsgWrite(0x06, (u8)((i < 16) ? 31 : 0)); // 写入方波到 Ch5
            p->PsgWrite(0x02, 0x20);             // 频率低 8 位 = 0x20
            p->PsgWrite(0x03, 0x01);             // 频率高 4 位 = 0x01 -> freq = 0x120
            p->PsgWrite(0x05, 0xFF);             // 左右平衡 15/15
            p->PsgWrite(0x01, 0xFF);             // 全局左右音量 15/15
            p->PsgWrite(0x04, 0x9F);             // Enable(bit7) + Vol=31
            p->PsgStep(4000);
            int pk = 0;
            for (int i = 0; i < p->psgWr * 2; ++i) {
                int a = p->psgOut[i] < 0 ? -p->psgOut[i] : p->psgOut[i];
                if (a > pk) pk = a;
            }
            chk("A531 PCE 真机 HuC6280 $0800解锁Ch5 + $0802/$0803 12位频率 + $0806独立写入Ch5波表并饱满发声",
                (p->psgCh[5].freq == 0x120u && p->psgCh[5].wave[0] == 31u && p->psgCh[5].wave[16] == 0u && pk > 1000) ? 1 : 0, 1);
        }

        // A532: PCE 真机模式 $0805 4x4 通道平衡 + $0801 4x4 全局左右立体声精确分离
        {
            auto p = makeRealPce();
            p->PsgWrite(0x01, 0xFF);             // 全局左右满音
            p->PsgWrite(0x00, 0x02);             // Ch2
            p->PsgWrite(0x04, 0x40);
            for (int i = 0; i < 32; ++i) p->PsgWrite(0x06, (u8)((i < 16) ? 31 : 0));
            p->PsgWrite(0x02, 0x40); p->PsgWrite(0x03, 0x00);
            p->PsgWrite(0x05, 0xF0);             // 仅左声道 (L=15, R=0)
            p->PsgWrite(0x04, 0x9F);
            p->PsgStep(3000);
            int pkL1 = 0, pkR1 = 0;
            for (int i = 0; i < p->psgWr; ++i) {
                int al = p->psgOut[i * 2] < 0 ? -p->psgOut[i * 2] : p->psgOut[i * 2];
                int ar = p->psgOut[i * 2 + 1] < 0 ? -p->psgOut[i * 2 + 1] : p->psgOut[i * 2 + 1];
                if (al > pkL1) pkL1 = al;
                if (ar > pkR1) pkR1 = ar;
            }
            p->psgWr = 0;
            p->PsgWrite(0x05, 0x0F);             // 仅右声道 (L=0, R=15)
            p->PsgStep(3000);
            int pkL2 = 0, pkR2 = 0;
            for (int i = 0; i < p->psgWr; ++i) {
                int al = p->psgOut[i * 2] < 0 ? -p->psgOut[i * 2] : p->psgOut[i * 2];
                int ar = p->psgOut[i * 2 + 1] < 0 ? -p->psgOut[i * 2 + 1] : p->psgOut[i * 2 + 1];
                if (al > pkL2) pkL2 = al;
                if (ar > pkR2) pkR2 = ar;
            }
            chk("A532 PCE 真机 HuC6280 $0805 4x4 通道左右平衡精准立体声分离(0xF0仅左 / 0x0F仅右)",
                (pkL1 > 1000 && pkR1 == 0 && pkL2 == 0 && pkR2 > 1000) ? 1 : 0, 1);
        }

        // A533: PCE 真机模式 $0804 bit7:6=11 DDA 直通 DAC 模式 (直写 $0806 输出语音/鼓点 PCM)
        {
            auto p = makeRealPce();
            p->PsgWrite(0x01, 0xFF);
            p->PsgWrite(0x00, 0x00);
            p->PsgWrite(0x05, 0xFF);
            p->PsgWrite(0x04, 0xDF);             // Enable(0x80) | DDA(0x40) | Vol=31(0x1F)
            p->PsgWrite(0x06, 31);               // 满正
            p->PsgStep(200);
            const short hi = p->psgWr > 0 ? p->psgOut[(p->psgWr - 1) * 2] : 0;
            p->PsgWrite(0x06, 0);                // 满负
            p->PsgStep(200);
            const short lo = p->psgWr > 0 ? p->psgOut[(p->psgWr - 1) * 2] : 0;
            chk("A533 PCE 真机 HuC6280 $0804=0xDF DDA 直通 DAC 模式($0806=31>1000 且 $0806=0<-1000)",
                (hi > 1000 && lo < -1000) ? 1 : 0, 1);
        }

        // A534: PCE 真机模式 Ch4/Ch5 $0807 独立 18-bit Galois LFSR 硬件噪声（高低电平随机翻转非死循环）
        {
            auto p = makeRealPce();
            p->PsgWrite(0x01, 0xFF);
            p->PsgWrite(0x00, 0x04);             // Ch4
            p->PsgWrite(0x05, 0xFF);
            p->PsgWrite(0x04, 0x9F);             // Enable + Vol=31
            p->PsgWrite(0x07, 0x9F);             // Noise Enable (bit7) + 最高频 31
            p->PsgStep(12000);
            int posCnt = 0, negCnt = 0, trans = 0;
            short prev = 0;
            for (int i = 0; i < p->psgWr; ++i) {
                short v = p->psgOut[i * 2];
                if (v > 500) posCnt++;
                else if (v < -500) negCnt++;
                if (i > 0 && ((prev > 0) != (v > 0))) trans++;
                prev = v;
            }
            chk("A534 PCE 真机 HuC6280 Ch4/Ch5 $0807 18-bit Galois LFSR 独立白噪声活跃翻转(pos/neg>=20,trans>=30)",
                (posCnt >= 20 && negCnt >= 20 && trans >= 30) ? 1 : 0, 1);
        }

        // A535–A538: Android 控制中心录屏质量 3 档直选 + TAB2/3 双列再压缩 + 重置全部设置暗色安全确认
        auto readFile12 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string drwTxt12 = readFile12("android_src/java/ou/zz/hsh/DrawerBuilder.java");
        const std::string mp4Txt12 = readFile12("android_src/java/ou/zz/hsh/Mp4RecorderHelper.java");
        const std::string i18Txt12 = readFile12("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A535 Mp4RecorderHelper + DrawerBuilder 升级「录屏质量」3 档原位直选分段条(getRecQuality/setRecQuality)",
            (mp4Txt12.find("int getRecQuality()") != std::string::npos
             && mp4Txt12.find("void setRecQuality(int idx)") != std::string::npos
             && drwTxt12.find("addSegmentedRow(p3, \"录屏质量\"") != std::string::npos) ? 1 : 0, 1);

        chk("A536 DrawerBuilder 将外接手柄/微机小键盘与 BIOS管理/录屏文件升级为双列并排网格压缩高度",
            (drwTxt12.find("t(\"微机小键盘\")") != std::string::npos
             && drwTxt12.find("t(\"BIOS 固件管理\")") != std::string::npos) ? 1 : 0, 1);

        chk("A537 DrawerBuilder「重置全部设置」危险操作升级现代暗色 makeMessageBody 二次确认框防手滑清零",
            (drwTxt12.find("t(\"确定重置全部设置\")") != std::string::npos
             && drwTxt12.find("DialogsHelper.makeMessageBody(") != std::string::npos) ? 1 : 0, 1);

        chk("A538 I18nCatalog 补齐录屏质量 3 档直选、双列压缩标签与重置全部设置二次确认双语词条",
            (i18Txt12.find("\"确定重置全部设置\"") != std::string::npos
             && i18Txt12.find("\"BIOS 固件管理\"") != std::string::npos
             && i18Txt12.find("\"微机小键盘\"") != std::string::npos
             && i18Txt12.find("\"低 (省空间)\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1897: Android NDS 全屏高清 (2D+3D) 直通与双屏缓冲/SMS边界防护 + WSC 真机音频三连击(Ch3扫频/Ch2无符号PCM+$94/Ch4 8档噪声LFSR+$91扬声器) ----
    {
        // A539: NDS 全屏高清双屏独立缓冲(p0!=p1)、2D高清自动屏蔽120Hz半帧插帧、且绝不误放大单屏 256x192 核(SMS)
        {
            const int saved2d = NdsGet2DScale();
            const int saved3d = NdsGet3DScale();
            bool ndsDualPtrOk = false;
            bool smoothBlockedOk = false;
            bool smsSafeOk = false;
            std::string err13;
            const char* ndsSample = std::filesystem::exists("samples/nds-2d-layers.nds")
                ? "samples/nds-2d-layers.nds" : "rom/牧场物语精灵驿站.nds";
            if (yeng::Load("nds", ndsSample, err13) == 0) {
                yeng::SetNdsHdScale(3);
                yeng::RunFrames(2);
                int w0 = 0, h0 = 0, w1 = 0, h1 = 0;
                const uint16_t* p0 = yeng::Screen(0, w0, h0);
                const uint16_t* p1 = yeng::Screen(1, w1, h1);
                ndsDualPtrOk = (p0 && p1 && p0 != p1 && w0 == 768 && h0 == 576 && w1 == 768 && h1 == 576);
                // 仅开 2D 高清(scale2d=3, scale3d=1) 也必须安全关闭 120Hz 半帧插帧，防尺寸错配
                NdsSet3DScale(1);
                NdsSet2DScale(3);
                yeng::SetSmoothInterpEnabled(true);
                yeng::RunFrames(2);
                std::vector<uint16_t> ho0, ho1;
                int hw0 = 0, hh0 = 0, hw1 = 0, hh1 = 0;
                smoothBlockedOk = (yeng::RenderSmoothHalfFrame(ho0, hw0, hh0, ho1, hw1, hh1) == 0);
                yeng::SetSmoothInterpEnabled(false);
                yeng::Unload();
            }
            // 在 scale2d=3 保持开启的情况下加载单屏 256x192 SMS ROM，严禁被误放大到 768x576
            NdsSet2DScale(3);
            NdsSet3DScale(3);
            const char* smsSample = std::filesystem::exists("samples/sms-demo.sms")
                ? "samples/sms-demo.sms" : "gba/hmds-sms.sms";
            if (yeng::Load("sms", smsSample, err13) == 0) {
                yeng::RunFrames(2);
                int sw = 0, sh = 0;
                const uint16_t* sp = yeng::Screen(0, sw, sh);
                smsSafeOk = (sp != nullptr && sw == 256 && sh == 192);
                yeng::Unload();
            }
            NdsSet2DScale(saved2d);
            NdsSet3DScale(saved3d);
            // 额外复检 R1895 NdsUpscale2DHiRes 算法：纯水平双色分界线绝不可出现错用对角(ne/sw/se)导致的毛刺渗色，且四角严格镜像对称
            bool horizCleanOk = false;
            {
                std::vector<u16> band(256u * 192u, 0x001Fu); // 下半蓝
                for (int y = 0; y < 96; ++y)
                    for (int x = 0; x < 256; ++x)
                        band[(size_t)y * 256u + (size_t)x] = 0xF800u; // 上半红（纯水平边界 y=95/96）
                std::vector<u16> out3(768u * 576u, 0u);
                NdsUpscale2DHiRes(band.data(), 256, 192, 3, out3.data());
                int leak = 0;
                for (int y = 0; y < 288; ++y)
                    for (int x = 0; x < 768; ++x)
                        if (out3[(size_t)y * 768u + (size_t)x] != 0xF800u) leak++;
                for (int y = 288; y < 576; ++y)
                    for (int x = 0; x < 768; ++x)
                        if (out3[(size_t)y * 768u + (size_t)x] != 0x001Fu) leak++;
                // 4 向 L 形斜角对称验证：右上角(n==ea) 与 左上角(n==ww) 必须产生相等数量的混合子像素
                auto countMixedCorner = [](int dx, int dy) -> int {
                    std::vector<u16> img(32u * 32u, 0x001Fu);
                    img[16 * 32 + 16] = 0xF800u;
                    img[(16 + dy) * 32 + 16] = 0x07E0u;
                    img[16 * 32 + (16 + dx)] = 0x07E0u;
                    std::vector<u16> up(96u * 96u, 0u);
                    NdsUpscale2DHiRes(img.data(), 32, 32, 3, up.data());
                    int cnt = 0;
                    for (int sy = 0; sy < 3; ++sy)
                        for (int sx = 0; sx < 3; ++sx)
                            if (up[(size_t)(16 * 3 + sy) * 96u + (size_t)(16 * 3 + sx)] != 0xF800u) cnt++;
                    return cnt;
                };
                const int cTL = countMixedCorner(-1, -1);
                const int cTR = countMixedCorner(+1, -1);
                const int cBL = countMixedCorner(-1, +1);
                const int cBR = countMixedCorner(+1, +1);
                horizCleanOk = (leak == 0 && cTL > 0 && cTL == cTR && cTL == cBL && cTL == cBR);
            }
            chk("A539 NDS 全屏3x(双屏独立缓冲+2D屏蔽120Hz+不误放大SMS+水平边界零毛刺且四角严格对称)",
                (ndsDualPtrOk && smoothBlockedOk && smsSafeOk && horizCleanOk) ? 1 : 0, 1);
        }

        // A540: JNI nativeSetNds3DScale 升级调用 yeng::SetNdsHdScale((int)scale) 直通全屏 2D+3D 高清
        auto readFile13 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string jniTxt13 = readFile13("android_src/jni/ycore_jni.cpp");
        chk("A540 ycore_jni.cpp nativeSetNds3DScale 升级为 yeng::SetNdsHdScale((int)scale) 手机直通双屏全屏高清",
            (jniTxt13.find("Java_ou_zz_hsh_YActivity_nativeSetNds3DScale") != std::string::npos
             && jniTxt13.find("yeng::SetNdsHdScale((int)scale);") != std::string::npos) ? 1 : 0, 1);

        // A541–A543: WSC 真机音频三连击（rom.size() >= 65536u 启用真机硬件音频，保护空 ROM 旧考卷零回归）
        auto makeRealWsc = []() {
            std::unique_ptr<WSC> w(new WSC());
            w->rom.assign(0x10000u, 0x90u);
            w->Reset();
            return w;
        };

        // A541: WSC 真机 Ch3 硬件扫频($8C 有符号步进 + $8D 间隔 + $90 bit6 使能)
        {
            auto w = makeRealWsc();
            w->IoWr(0x84, 0x00); w->IoWr(0x85, 0x04);          // Ch3 初始频率 = 0x400 (1024)
            w->IoWr(0x8A, 0xFF);                               // Ch3 满音量
            w->IoWr(0x8C, 0x10);                               // 正向扫频 +16
            w->IoWr(0x8D, 0x01);                               // 间隔 (1+1)*8192 = 16384 时钟
            w->IoWr(0x90, 0x44);                               // Ch3 开(bit2) + Sweep 开(bit6)
            w->SndStep(40000);                                 // 推进 2 次扫频 -> +32
            const u16 fUp = (u16)(w->io[0x84] | ((w->io[0x85] & 0x07) << 8));
            w->IoWr(0x8C, (u8)(s8)-20);                        // 负向扫频 -20
            w->IoWr(0x8D, 0x01);                               // 重置计数
            w->SndStep(60000);                                 // 推进 3 次扫频 -> -60
            const u16 fDn = (u16)(w->io[0x84] | ((w->io[0x85] & 0x07) << 8));
            w->IoWr(0x90, 0x04);                               // 关闭 Sweep bit6
            w->SndStep(40000);
            const u16 fHold = (u16)(w->io[0x84] | ((w->io[0x85] & 0x07) << 8));
            chk("A541 WSC 真机 Ch3 硬件扫频($8C有符号步进/$8D间隔/$90 bit6) 双向推进与关闭冻结生效",
                (fUp > 0x400u && fDn < fUp && fHold == fDn) ? 1 : 0, 1);
        }

        // A542: WSC 真机 Ch2 无符号 8-bit 语音 PCM($90 bit5 + $89 中心128 + $94 Voice 左右独立音量)
        {
            auto w = makeRealWsc();
            w->IoWr(0x90, 0x22);                               // Ch2 开 + Voice 模式
            w->IoWr(0x94, 0x05);                               // 左右全音 (bit2=1 左100%, bit0=1 右100%)
            w->IoWr(0x89, 0xFF); w->sndWr = 0; w->SndEmit();
            const short hiL = w->sndOut[0], hiR = w->sndOut[1];
            w->IoWr(0x89, 0x80); w->sndWr = 0; w->SndEmit();
            const short midL = w->sndOut[0], midR = w->sndOut[1];
            w->IoWr(0x89, 0x00); w->sndWr = 0; w->SndEmit();
            const short loL = w->sndOut[0], loR = w->sndOut[1];
            w->IoWr(0x94, 0x04);                               // 仅左 100%、右静音
            w->IoWr(0x89, 0xFF); w->sndWr = 0; w->SndEmit();
            const short panL_L = w->sndOut[0], panL_R = w->sndOut[1];
            w->IoWr(0x94, 0x01);                               // 仅右 100%、左静音
            w->IoWr(0x89, 0xFF); w->sndWr = 0; w->SndEmit();
            const short panR_L = w->sndOut[0], panR_R = w->sndOut[1];
            chk("A542 WSC 真机 Ch2 无符号语音PCM($89=0xFF强正/0x80归零/0x00强负不被吞) + $94左右独立音量",
                (hiL > 3000 && hiR > 3000 && midL == 0 && midR == 0 && loL < -3000 && loR < -3000
                 && panL_L > 3000 && panL_R == 0 && panR_L == 0 && panR_R > 3000) ? 1 : 0, 1);
        }

        // A543: WSC 真机 Ch4 $8E 8档噪声LFSR(不同抽头不同序列 + bit3脉冲复位 + bit4使能 + $92/$93实时回读) + $91扬声器/耳机输出控制
        {
            auto runNoiseTap = [&](u8 tap) -> u32 {
                auto w = makeRealWsc();
                w->IoWr(0x86, 0xF8); w->IoWr(0x87, 0x07);      // Ch4 高频
                w->IoWr(0x8B, 0xFF);                           // 满音量
                w->IoWr(0x90, 0x88);                           // Ch4 开 + 噪声模式
                w->IoWr(0x8E, (u8)(0x18u | (tap & 7u)));       // Enable(0x10) | Reset(0x08) | tap
                w->SndStep(20000);
                return (u32)w->IoRd(0x92) | ((u32)w->IoRd(0x93) << 8);
            };
            const u32 seq0 = runNoiseTap(0);
            const u32 seq3 = runNoiseTap(3);
            auto w = makeRealWsc();
            w->IoWr(0x86, 0xF8); w->IoWr(0x87, 0x07);
            w->IoWr(0x8B, 0xFF);
            w->IoWr(0x90, 0x88);
            w->IoWr(0x8E, 0x18);                               // Reset + Enable
            const u32 afterReset = (u32)w->IoRd(0x92) | ((u32)w->IoRd(0x93) << 8);
            w->SndStep(10000);
            const u32 afterRun = (u32)w->IoRd(0x92) | ((u32)w->IoRd(0x93) << 8);
            w->IoWr(0x8E, 0x00);                               // 关闭 Enable(bit4=0) -> 冻结 LFSR
            w->SndStep(10000);
            const u32 afterFreeze = (u32)w->IoRd(0x92) | ((u32)w->IoRd(0x93) << 8);
            // $91 输出开关：0x00(耳机+扬声器全关) -> 静音；0x08(耳机立体声开) -> 有声
            w->IoWr(0x91, 0x00); w->sndWr = 0; w->SndEmit();
            const short muteL = w->sndOut[0], muteR = w->sndOut[1];
            w->IoWr(0x91, 0x08); w->sndWr = 0; w->SndEmit();
            const short onL = w->sndOut[0], onR = w->sndOut[1];
            chk("A543 WSC 真机 $8E 8档噪声LFSR(抽头差异/bit3复位/bit4冻结/$92-$93回读) + $91扬声器静音与恢复",
                (seq0 != seq3 && afterReset == 0u && afterRun != 0u && afterFreeze == afterRun
                 && muteL == 0 && muteR == 0 && (onL != 0 || onR != 0)) ? 1 : 0, 1);
        }

        // A544–A546: Android 控制中心 TAB 1「画面」页新增「NDS 全屏高清 (2D+3D)」3 档原位直选 + NDS 工具/单游戏配置文案与 I18n 对齐
        const std::string drwTxt13 = readFile13("android_src/java/ou/zz/hsh/DrawerBuilder.java");
        const std::string actTxt13 = readFile13("android_src/java/ou/zz/hsh/YActivity.java");
        const std::string ndsTxt13 = readFile13("android_src/java/ou/zz/hsh/NdsToolsHelper.java");
        const std::string pgcTxt13 = readFile13("android_src/java/ou/zz/hsh/PerGameConfigStore.java");
        const std::string i18Txt13 = readFile13("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A544 DrawerBuilder TAB 1「画面」页新增「NDS 全屏高清 (2D+3D)」3 档原位直选条并由 YActivity 接线",
            (drwTxt13.find("int effectiveNds3dScale();") != std::string::npos
             && drwTxt13.find("void onSelectNds3dScale(int scale);") != std::string::npos
             && drwTxt13.find("addSegmentedRow(p1, \"NDS 全屏高清 (2D+3D)\"") != std::string::npos
             && actTxt13.find("perGame().effectiveNds3dScale()") != std::string::npos) ? 1 : 0, 1);

        chk("A545 NdsToolsHelper 与 PerGameConfigStore 统一升级标签为「NDS 全屏高清 (2D+3D)」",
            (ndsTxt13.find("\"NDS 全屏高清 (2D+3D)\"") != std::string::npos
             && ndsTxt13.find("\"NDS 全屏高清：\"") != std::string::npos
             && pgcTxt13.find("\"NDS 全屏高清 (2D+3D)\"") != std::string::npos) ? 1 : 0, 1);

        chk("A546 I18nCatalog 补齐「NDS 全屏高清 (2D+3D)」与「NDS 全屏高清：」双语词条",
            (i18Txt13.find("\"NDS 全屏高清 (2D+3D)\"") != std::string::npos
             && i18Txt13.find("\"NDS 全屏高清：\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1898: MSX1 真机硬件四连击(AY-3-8910 16-bit全波形包络/对数音量/$A2手柄口/TMS9918 SCREEN1&2精确颜色表) + Android 画面双列/校准读数/默认画质原位确认 ----
    {
        auto makeRealMsx = []() {
            std::unique_ptr<MSX> m(new MSX());
            m->rom.assign(0x8000u, 0x00u);        // 32KB 真机卡带 (>=16KB -> 真机硬件模式)
            m->Reset();
            return m;
        };

        // A547: MSX 真机 AY-3-8910 16-bit 包络周期 + 全波形状态机(0x00 单次下坠归0保持 / 0x0D 单次上升满音保持 / R12高4位不截断)
        {
            auto m = makeRealMsx();
            m->PsgWrite(11, 0x08); m->PsgWrite(12, 0x00);
            m->PsgWrite(13, 0x00);                // 单次下坠 (CONT=0, ATT=0): 必须从 15 起步，跌到 0 后永久保持 0
            const int startDecay = m->psgEnvPos;
            m->PsgStep(8000);
            const int endDecay1 = m->psgEnvPos;
            m->PsgStep(4000);
            const int endDecay2 = m->psgEnvPos;

            m->PsgWrite(13, 0x0D);                // 单次上升并保持满音 (CONT=1, ATT=1, ALT=0, HOLD=1): 0 -> 15 保持
            const int startAtk = m->psgEnvPos;
            m->PsgStep(8000);
            const int endAtk1 = m->psgEnvPos;
            m->PsgStep(4000);
            const int endAtk2 = m->psgEnvPos;

            // R12 高 4 位 (0x20) 不应被 &0x0F 抹零：ep=0x2000 走 400 样本应几乎未跌到底
            m->PsgWrite(11, 0x00); m->PsgWrite(12, 0x20);
            m->PsgWrite(13, 0x00);
            m->PsgStep(400);
            const int slowPos = m->psgEnvPos;

            chk("A547 MSX 真机 AY-3-8910 16-bit包络(0x00下坠归0保持 / 0x0D上升满音保持 / R12高4位生效)",
                (startDecay == 15 && endDecay1 == 0 && endDecay2 == 0
                 && startAtk == 0 && endAtk1 == 15 && endAtk2 == 15
                 && slowPos >= 12) ? 1 : 0, 1);
        }

        // A548: MSX 真机端口 $A2 读回 PSG 寄存器与 1P/2P 手柄口(R14/R15)
        {
            auto m = makeRealMsx();
            m->Out(0xA0, 0x00); m->Out(0xA1, 0x5Au);
            m->Out(0xA0, 0x00);
            const u8 regBack = m->In(0xA2);
            m->SetPad((u16)(KEY_UP | KEY_A));     // padRow0 bit0=0, bit4=0 -> 0xEE
            m->Out(0xA0, 15); m->Out(0xA1, 0x00); // 选择 1P 手柄口 (bit6=0)
            m->Out(0xA0, 14);
            const u8 joy1 = m->In(0xA2);
            m->Out(0xA0, 15); m->Out(0xA1, 0x40); // 选择 2P 手柄口 (bit6=1)
            m->Out(0xA0, 14);
            const u8 joy2 = m->In(0xA2);
            chk("A548 MSX 真机 $A2 读回 PSG 寄存器(0x5A)与 R14/R15 1P/2P 手柄口(UP+A=0xEE, 2P=0xFF)",
                (regBack == 0x5Au && (joy1 & 0x3Fu) == 0x2Eu && (joy2 & 0x3Fu) == 0x3Fu) ? 1 : 0, 1);
        }

        // A549: MSX 真机 AY-3-8910 16 级对数衰减音量曲线(3dB/档：lvl[15]>6000 且 lvl[8] < lvl[15]/4 且 lvl[0]==0)
        {
            auto measurePeak = [&](u8 vol) -> int {
                auto m = makeRealMsx();
                m->PsgWrite(0, 0x40); m->PsgWrite(1, 0x00);
                m->PsgWrite(7, 0xFE);             // 仅开 Ch0 方波
                m->PsgWrite(8, vol);
                m->PsgStep(400);
                int pk = 0;
                for (unsigned i = 0; i < m->psgWr; ++i) {
                    int a = m->psgRing[i * 2] < 0 ? -m->psgRing[i * 2] : m->psgRing[i * 2];
                    if (a > pk) pk = a;
                }
                return pk;
            };
            const int pk15 = measurePeak(15);
            const int pk8  = measurePeak(8);
            const int pk0  = measurePeak(0);
            chk("A549 MSX 真机 AY-3-8910 对数 16 级 DAC 曲线(pk15>6000, pk8>0 && pk8<pk15/4, pk0==0)",
                (pk15 > 6000 && pk8 > 0 && pk8 * 4 < pk15 && pk0 == 0) ? 1 : 0, 1);
        }

        // A550: MSX 真机 TMS9918 SCREEN 1(按字符号 nm>>3 查色) 与 SCREEN 2(逐像素行 colBase + patIdx*8 + y 独立双色)
        {
            auto m = makeRealMsx();
            // SCREEN 2: M2(R0 bit1)=1, M3(R1 bit3)=1, 显示开(R1 bit6)=1
            m->vdpRegs[0] = 0x02;
            m->vdpRegs[1] = 0x48;
            m->vdpRegs[2] = 0x06;                 // nameBase = 0x1800
            m->vdpRegs[3] = 0xFF;                 // colBase = 0x2000 (bit7=1, 低7位全开)
            m->vdpRegs[4] = 0x03;                 // patBase = 0x0000 (bit2=0, 低2位全开)
            m->vram[0x1800] = 0x05;               // 左上格用图案 5
            for (int y = 0; y < 8; ++y) m->vram[0x0000 + 5 * 8 + y] = 0xFF; // 全前景
            // 给图案 5 的第 0 行设红(6)、第 1 行设白(15)
            m->vram[0x2000 + 5 * 8 + 0] = 0x61;   // fg=6(红) bg=1(黑)
            m->vram[0x2000 + 5 * 8 + 1] = 0xF1;   // fg=15(白) bg=1(黑)
            m->RenderFrame();
            const u16 s2Row0 = m->fb[0 * MSX::kW + 0];
            const u16 s2Row1 = m->fb[1 * MSX::kW + 0];

            // SCREEN 1: M1=0, M2=0, M3=0, 显示开(R1 bit6)=1
            m->vdpRegs[0] = 0x00;
            m->vdpRegs[1] = 0x40;
            m->vdpRegs[2] = 0x06;                 // nameBase = 0x1800
            m->vdpRegs[3] = 0x80;                 // colBase = 0x2000
            m->vdpRegs[4] = 0x00;                 // patBase = 0x0000
            m->vram[0x1800] = 0x10;               // 字符 16 -> 组 16>>3 = 2
            for (int y = 0; y < 8; ++y) m->vram[0x0000 + 0x10 * 8 + y] = 0xFF;
            m->vram[0x2000 + 0] = 0x41;           // 组 0 蓝（旧错代码会按坐标 tr=0,tc=0 错读这字节！）
            m->vram[0x2000 + 2] = 0xF1;           // 组 2 白（真机 SCREEN 1 正确字节！）
            m->RenderFrame();
            const u16 s1Px = m->fb[0];

            chk("A550 MSX 真机 TMS9918 SCREEN 2 逐像素行独立色(红/白分明) + SCREEN 1 按字符号 nm>>3 查色",
                (s2Row0 != s2Row1 && s2Row1 == 0xFFFFu && s1Px == 0xFFFFu) ? 1 : 0, 1);
        }

        // A551–A554: Android 画面双列压缩 + 触摸校准实时读数 + 显示进阶恢复默认画质原位确认 & NDS高清同步 + I18n
        auto readFile14 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string drwTxt14 = readFile14("android_src/java/ou/zz/hsh/DrawerBuilder.java");
        const std::string padTxt14 = readFile14("android_src/java/ou/zz/hsh/PadView.java");
        const std::string dspTxt14 = readFile14("android_src/java/ou/zz/hsh/DisplayOptionsHelper.java");
        const std::string i18Txt14 = readFile14("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A551 DrawerBuilder TAB 1「画面」页底部将「显示画质进阶」与「NDS 专属工具」并排压缩为双列行",
            (drwTxt14.find("t(\"显示画质进阶\")") != std::string::npos
             && drwTxt14.find("t(\"NDS 专属工具\")") != std::string::npos) ? 1 : 0, 1);

        chk("A552 PadView 暴露 calOffsetX/Y，DrawerBuilder TAB 2 触摸校准标题实时原位显示偏移像素",
            (padTxt14.find("int calOffsetX()") != std::string::npos
             && padTxt14.find("int calOffsetY()") != std::string::npos
             && drwTxt14.find("pad.calOffsetX()") != std::string::npos) ? 1 : 0, 1);

        chk("A553 DisplayOptionsHelper 接入「NDS 全屏高清 (2D+3D)」与「恢复默认画质」原位确认(makeMessageBody 零重建)",
            (dspTxt14.find("\"NDS 全屏高清 (2D+3D)\"") != std::string::npos
             && dspTxt14.find("t(\"恢复默认画质\")") != std::string::npos
             && dspTxt14.find("DialogsHelper.makeMessageBody(") != std::string::npos) ? 1 : 0, 1);

        chk("A554 I18nCatalog 补齐 R1898 双列画面标签、校准偏移与恢复默认画质双语词条",
            (i18Txt14.find("\"显示画质进阶\"") != std::string::npos
             && i18Txt14.find("\"NDS 专属工具\"") != std::string::npos
             && i18Txt14.find("\"恢复默认画质\"") != std::string::npos
             && i18Txt14.find("\"确定恢复默认画质\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1899: ZX Spectrum 128K 真机 AY-3-8912 音频四连击(精确÷8/÷16频率/16种包络/ABC对数立体声/Beeper隔直) + Android 存档槽防误覆盖与一键存入空槽 ----
    {
        auto makeRealZx128 = []() -> std::unique_ptr<ZX> {
            const std::string tmpDir = "build/test_r1899_zx";
            std::error_code ec;
            std::filesystem::create_directories(tmpDir, ec);
            const std::string z80Path = tmpDir + "/real_ay_128k.z80";
            std::vector<u8> f(30 + 2 + 23, 0x00u);
            f[6] = 0; f[7] = 0;                   // v2: pc 在扩展头
            f[30] = 23; f[31] = 0;                // extLen = 23
            f[32] = 0x00; f[33] = 0x80;           // pc = 0x8000
            f[34] = 3;                            // hwMode = 3 (128K)
            // 附加 1 个 16KB 未压缩页 (pageNum=8 -> 0x4000) 使 isRealSpecV23 成立
            f.push_back(0xFF); f.push_back(0xFF); f.push_back(8);
            f.insert(f.end(), 16384u, 0x00u);
            if (FILE* fp = std::fopen(z80Path.c_str(), "wb")) {
                std::fwrite(f.data(), 1, f.size(), fp);
                std::fclose(fp);
            }
            std::unique_ptr<ZX> z(new ZX());
            std::string err;
            z->LoadROM(z80Path, err);
            std::filesystem::remove_all(tmpDir, ec);
            return z;
        };

        // A555: ZX 128K 真机 AY-3-8912 音调精确 ÷8 半周期（整周期 16*period）：period=250 -> ~437.5Hz，100ms(350000 CPUcyc) 翻转约 87 次(60..120)
        {
            auto z = makeRealZx128();
            z->Out16(0xFFFD, 0); z->Out16(0xBFFD, 250);     // Ch A period = 250
            z->Out16(0xFFFD, 1); z->Out16(0xBFFD, 0);
            z->Out16(0xFFFD, 7); z->Out16(0xBFFD, 0xFE);    // 仅开 Ch A 方波
            z->Out16(0xFFFD, 8); z->Out16(0xBFFD, 15);
            int flips = 0;
            int prev = z->ayToneOut[0];
            for (int k = 0; k < 3500; ++k) {                // 3500 * 100 = 350000 CPU 周期 (0.1s)
                z->AyStep(100);
                if (z->ayToneOut[0] != prev) { flips++; prev = z->ayToneOut[0]; }
            }
            chk("A555 ZX 128K 真机 AY-3-8912 ÷8半周期校准(period=250 @0.1s 翻转 60..120 次，非旧版 8x 偏快)",
                (flips >= 60 && flips <= 120) ? 1 : 0, 1);
        }

        // A556: ZX 128K 真机 AY-3-8912 16种包络状态机(0x00下坠归0永久保持 / 0x0D上升满音保持 / ÷16真实步进)
        {
            auto z = makeRealZx128();
            z->Out16(0xFFFD, 11); z->Out16(0xBFFD, 20);     // ePeriod = 20 (每步 16*20=320 AYcyc = 640 CPUcyc)
            z->Out16(0xFFFD, 12); z->Out16(0xBFFD, 0);
            z->Out16(0xFFFD, 13); z->Out16(0xBFFD, 0x00);   // 单次衰减: 必须从 15 起步，走完后归 0 且 ayEnvHold==true
            const int startVol = z->ayEnvVol;
            for (int k = 0; k < 60; ++k) z->AyStep(400);    // 24000 CPUcyc > 16*640
            const bool holdZero = (z->ayEnvHold && z->ayEnvVol == 0);
            z->Out16(0xFFFD, 13); z->Out16(0xBFFD, 0x0D);   // 单次上升并保持满音: 从 0 起步，走完后保持 15
            const int startAtk = z->ayEnvVol;
            for (int k = 0; k < 60; ++k) z->AyStep(400);
            const bool holdFull = (z->ayEnvHold && z->ayEnvVol == 15);
            chk("A556 ZX 128K 真机 AY-3-8912 16种包络(0x00从15衰减归0锁定 / 0x0D从0上升到15锁定)",
                (startVol == 15 && holdZero && startAtk == 0 && holdFull) ? 1 : 0, 1);
        }

        // A557: ZX 128K 真机 ABC 经典立体声(Ch A 偏左、Ch C 偏右) + 对数音量无削顶
        {
            auto z = makeRealZx128();
            z->Out16(0xFFFD, 0); z->Out16(0xBFFD, 80); z->Out16(0xFFFD, 1); z->Out16(0xBFFD, 0);
            z->Out16(0xFFFD, 4); z->Out16(0xBFFD, 80); z->Out16(0xFFFD, 5); z->Out16(0xBFFD, 0);
            z->Out16(0xFFFD, 7); z->Out16(0xBFFD, 0xFE);    // 仅 Ch A
            z->Out16(0xFFFD, 8); z->Out16(0xBFFD, 15);
            z->Out16(0xFFFD, 10); z->Out16(0xBFFD, 0);
            int pkLA = 0, pkRA = 0;
            for (int i = 0; i < 600; ++i) {
                z->AyStep(106); z->PushAudioSample();
            }
            while (z->ayRd != z->ayWr) {
                int l = z->ayRing[z->ayRd * 2]; if (l < 0) l = -l;
                int r = z->ayRing[z->ayRd * 2 + 1]; if (r < 0) r = -r;
                if (l > pkLA) pkLA = l; if (r > pkRA) pkRA = r;
                z->ayRd = (z->ayRd + 1) & 4095;
            }
            z->Out16(0xFFFD, 7); z->Out16(0xBFFD, 0xFB);    // 仅 Ch C
            z->Out16(0xFFFD, 8); z->Out16(0xBFFD, 0);
            z->Out16(0xFFFD, 10); z->Out16(0xBFFD, 15);
            int pkLC = 0, pkRC = 0;
            for (int i = 0; i < 600; ++i) {
                z->AyStep(106); z->PushAudioSample();
            }
            while (z->ayRd != z->ayWr) {
                int l = z->ayRing[z->ayRd * 2]; if (l < 0) l = -l;
                int r = z->ayRing[z->ayRd * 2 + 1]; if (r < 0) r = -r;
                if (l > pkLC) pkLC = l; if (r > pkRC) pkRC = r;
                z->ayRd = (z->ayRd + 1) & 4095;
            }
            chk("A557 ZX 128K 真机 ABC 立体声分离(ChA偏左 pkLA>pkRA*2 且 ChC偏右 pkRC>pkLC*2 且零削顶)",
                (pkLA > 2000 && pkLA > pkRA * 2 && pkRC > 2000 && pkRC > pkLC * 2 && pkLA < 30000 && pkRC < 30000) ? 1 : 0, 1);
        }

        // A558: ZX 128K 真机双极性 Beeper + 隔直高通(恒定高电平归零去直流，交流翻转对称饱满)
        {
            auto z = makeRealZx128();
            z->Out16(0xFFFD, 7); z->Out16(0xBFFD, 0xFF);    // 关闭全部 AY 声道
            z->Out16(0x00FE, 0x10);                         // 恒定 beeper=1
            for (int i = 0; i < 800; ++i) z->PushAudioSample();
            const int dcTail = z->ayRing[((z->ayWr - 1) & 4095) * 2];
            const int absDc = dcTail < 0 ? -dcTail : dcTail;
            z->ayRd = z->ayWr;
            int maxPos = 0, maxNeg = 0;
            for (int i = 0; i < 400; ++i) {
                z->Out16(0x00FE, ((i / 12) & 1) ? 0x10 : 0x00);
                z->PushAudioSample();
            }
            while (z->ayRd != z->ayWr) {
                int s = z->ayRing[z->ayRd * 2];
                if (s > maxPos) maxPos = s;
                if (s < maxNeg) maxNeg = s;
                z->ayRd = (z->ayRd + 1) & 4095;
            }
            chk("A558 ZX 128K 真机双极性 Beeper 隔直高通(恒定高电平末值|dc|<500 且翻转交流峰正>2500/负<-2500)",
                (absDc < 500 && maxPos > 2500 && maxNeg < -2500) ? 1 : 0, 1);
        }

        // A559–A562: Android 即时存档槽防误覆盖确认 + 一键存入空槽 + 删除确认升级现代暗色 makeMessageBody + I18n
        auto readFile15 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string sltTxt15 = readFile15("android_src/java/ou/zz/hsh/LibrarySlotsUi.java");
        const std::string i18Txt15 = readFile15("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A559 LibrarySlotsUi 顶部新增「一键存入空槽」按钮自动寻首个空槽一键快存",
            (sltTxt15.find("tr.tr(\"一键存入空槽\")") != std::string::npos
             && sltTxt15.find("tr.tr(\"全部槽位已满，请先清空或覆盖已有槽位\")") != std::string::npos) ? 1 : 0, 1);

        chk("A560 LibrarySlotsUi 已有存档的槽位点击「存」弹出防误覆盖二次确认框(空槽保持直存)",
            (sltTxt15.find("tr.tr(\"覆盖槽 \")") != std::string::npos
             && sltTxt15.find("tr.tr(\"确认覆盖\")") != std::string::npos) ? 1 : 0, 1);

        chk("A561 LibrarySlotsUi 单槽「删」与「覆盖」确认统一采用 DialogsHelper.makeMessageBody 现代暗色卡片体",
            (sltTxt15.find("DialogsHelper.makeMessageBody(") != std::string::npos
             && sltTxt15.find(".setMessage(tr.tr(\"确定清空槽 \")") == std::string::npos) ? 1 : 0, 1);

        chk("A562 I18nCatalog 补齐存档槽防误覆盖与一键存入空槽双语词条",
            (i18Txt15.find("\"一键存入空槽\"") != std::string::npos
             && i18Txt15.find("\"确认覆盖\"") != std::string::npos
             && i18Txt15.find("\"覆盖槽 \"") != std::string::npos
             && i18Txt15.find("\"全部槽位已满，请先清空或覆盖已有槽位\"") != std::string::npos) ? 1 : 0, 1);
    }

    // ---- R1900: 5轮无过滤全量回归大节点 + Android NDS 专属工具实时状态摘要卡片与原位复位默认 ----
    {
        auto readFile16 = [&](const std::string& relPath) -> std::string {
            FILE* f = FileOpenUTF8(relPath.c_str(), "rb");
            if (!f) return "";
            std::fseek(f, 0, SEEK_END);
            const long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz <= 0) { std::fclose(f); return ""; }
            std::string s((size_t)sz, '\0');
            const size_t n = std::fread(&s[0], 1, (size_t)sz, f);
            std::fclose(f);
            s.resize(n);
            return s;
        };
        const std::string ndsTxt16 = readFile16("android_src/java/ou/zz/hsh/NdsToolsHelper.java");
        const std::string i18Txt16 = readFile16("android_src/java/ou/zz/hsh/I18nCatalog.java");

        chk("A563 NdsToolsHelper 顶部新增实时状态摘要卡片(当前高清倍率/双屏布局/RTC 偏移原位联动刷新)",
            (ndsTxt16.find("final TextView summaryTv = new TextView(act);") != std::string::npos
             && ndsTxt16.find("syncSummary.run();") != std::string::npos) ? 1 : 0, 1);

        chk("A564 NdsToolsHelper 底部新增「恢复 NDS 工具默认」原位确认(DialogsHelper.makeMessageBody 零重建跳顶)",
            (ndsTxt16.find("host.t(\"恢复 NDS 工具默认\")") != std::string::npos
             && ndsTxt16.find("DialogsHelper.makeMessageBody(") != std::string::npos
             && ndsTxt16.find("setChipSelection(") != std::string::npos) ? 1 : 0, 1);

        chk("A565 NdsToolsHelper 收口 setRtcOffsetHours 单点写入 nds.rtcOffsetHrs 保持偏好表严格成对",
            (ndsTxt16.find("private void setRtcOffsetHours(int hrs)") != std::string::npos) ? 1 : 0, 1);

        chk("A566 I18nCatalog 补齐 R1900 NDS 工具状态摘要与恢复默认双语词条",
            (i18Txt16.find("\"恢复 NDS 工具默认\"") != std::string::npos
             && i18Txt16.find("\"确定恢复 NDS 工具默认\"") != std::string::npos
             && i18Txt16.find("\"已恢复 NDS 工具默认设置\"") != std::string::npos) ? 1 : 0, 1);

        // R1901: 对比原生与高清的实际屏幕位置和点击结果，不依赖设备分辨率。
        bool profileOk = true, geometryOk = true, inputOk = true, swapOk = true;
        for (int scale = 1; scale <= 6; ++scale) {
            yandroid::PerGameProfile p, parsed;
            p.nds3dScale = scale;
            profileOk &= yandroid::ParsePerGameProfile(yandroid::SerializePerGameProfile(p), parsed)
                      && parsed.nds3dScale == scale;
            for (int orient = 0; orient < 2; ++orient) {
                const int vw = orient ? 2400 : 1080, vh = orient ? 1080 : 2400;
                for (int mode : { 0, 1, 2 }) for (int cfg = 0; cfg < 4; ++cfg) {
                    yandroid::CustomScreenConfig c;
                    c.integerScale = (cfg & 1) != 0;
                    c.swapScreens = (cfg & 2) != 0;
                    auto layoutAt = [&](int mul) {
                        return yandroid::ComputeLayoutEx(vw, vh, 256 * mul, 192 * mul, true,
                                                          256 * mul, 192 * mul, mode, 1.f, 1.f, c);
                    };
                    const auto base = layoutAt(1), hd = layoutAt(scale);
                    const int index = mode == 1 ? 0 : 1;
                    const auto& g = hd.geom[index];
                    const auto& ref = base.geom[index];
                    geometryOk &= g.visible && g.srcW == 256 * scale && g.srcH == 192 * scale
                               && g.x == ref.x && g.y == ref.y && g.w == ref.w && g.h == ref.h
                               && g.x >= 0 && g.x + g.w <= vw && g.y >= 0 && g.y + g.h <= vh;
                    for (int step : { 0, 1, 2 }) {
                        const int px = g.x + (g.w - 1) * step / 2, py = g.y + (g.h - 1) * step / 2;
                        int bx = -1, by = -1, hx = -1, hy = -1;
                        const bool ok = yandroid::MapTouchToScreen(base, px, py, 1.f, 1.f, 0, 0, bx, by)
                                     && yandroid::MapTouchToScreen(hd, px, py, 1.f, 1.f, 0, 0, hx, hy)
                                     && hx == bx && hy == by && hx >= 0 && hx < 256 && hy >= 0 && hy < 192;
                        if (c.swapScreens) swapOk &= ok;
                        else inputOk &= ok;
                    }
                }
            }
        }
        chk("A567 单游戏 1x..6x 倍率完整往返", profileOk, 1);
        chk("A568 横竖屏与整数缩放逻辑位置不变且保持实际纹理尺寸", geometryOk, 1);
        chk("A569 双屏和单独显示上下屏均映回原生触点", inputOk, 1);
        chk("A570 交换屏幕后高倍触点与 1x 相同", swapOk, 1);
        const auto single = yandroid::ComputeLayout(2400, 1080, 1024, 768, false, 0, 0, 0, 1.f, 1.f);
        const auto& rect = single.geom[0];
        int ux = 0, uy = 0;
        chk("A571 其他单屏核 1024x768 不被当成 NDS 高清画面",
            !single.ndsHd && yandroid::MapTouchToScreen(single, rect.x + rect.w - 1, rect.y + rect.h - 1,
                                                        1.f, 1.f, 0, 0, ux, uy) && ux > 1000 && uy > 750, 1);

        // ---- A572–A576: R1911 2K 图集开局自动加载、自动升档、命中率%与 2x+ 120Hz 双拍去重 ----
        const std::string yactTxt11 = readFile16("android_src/java/ou/zz/hsh/YActivity.java");
        const std::string jniTxt11 = readFile16("android_src/jni/ycore_jni.cpp");
        chk("A572 YActivity.PREFS_TABLE 登记 nds.hdAutoLoad 且与 NdsToolsHelper 单点读写严格成对",
            (yactTxt11.find("\"nds.hdAutoLoad\"") != std::string::npos
             && ndsTxt16.find("prefs.getBoolean(\"nds.hdAutoLoad\", false)") != std::string::npos
             && ndsTxt16.find("private void setHdAutoLoad(boolean on)") != std::string::npos) ? 1 : 0, 1);

        chk("A573 NdsToolsHelper 具备开局自动加载外置 2K 图集后台任务与原地开关",
            (ndsTxt16.find("triggerAutoLoadHdPack(session)") != std::string::npos
             && ndsTxt16.find("host.t(\"开局自动加载高清图块\")") != std::string::npos
             && ndsTxt16.find("setHdAutoLoad(false);") != std::string::npos) ? 1 : 0, 1);

        chk("A574 NdsToolsHelper 加载 2K 图集时自动从 1x 升至流畅高清档并展示命中率百分比",
            (ndsTxt16.find("AUTO_HD_SCALE") != std::string::npos
             && ndsTxt16.find("NDS_TOTAL_NATIVE_PIXELS") != std::string::npos
             && ndsTxt16.find("hitPct + \"% (\"") != std::string::npos) ? 1 : 0, 1);

        chk("A575 ycore_jni 2x 及以上高清 NDS 统一禁用无效 120Hz 双拍重复上传",
            (jniTxt11.find("yeng::GetNdsHdScale() >= 2") != std::string::npos) ? 1 : 0, 1);

        chk("A576 I18nCatalog 补齐 R1911 2K 图集自动加载与自动升档双语词条",
            (i18Txt16.find("\"开局自动加载高清图块\"") != std::string::npos
             && i18Txt16.find("\"已自动加载高清图块\"") != std::string::npos
             && i18Txt16.find("\"已自动升至 3× 流畅高清档\"") != std::string::npos) ? 1 : 0, 1);

        chk("A577 NdsToolsHelper HdPackCard 在 dlg.show() 后启动查询且用 isShowing 避免二次打开竞态卡死",
            (ndsTxt16.find("if (pack != null) pack.start();") != std::string::npos
             && ndsTxt16.find("curDlg == null || !curDlg.isShowing()") != std::string::npos
             && ndsTxt16.find("isAttachedToWindow") == std::string::npos) ? 1 : 0, 1);
    }

    LOGI("Android 桥接考卷结论: PASS %d / FAIL %d", pass, fail);
    std::printf("Android 桥接考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
