// R1350: 句柄复制用的底层描述符函数 —— MSVC/MinGW 用下划线版本，bionic 用 POSIX 名。
//   Android NDK 的 bionic 里没有 _dup/_fdopen/_close，直接用会导致 release 构建失败。
#if defined(_WIN32)
#  include <io.h>
#  define DOS_DUP     _dup
#  define DOS_FDOPEN  _fdopen
#  define DOS_CLOSE   _close
#  define DOS_FILENO  _fileno
#else
#  include <unistd.h>
#  define DOS_DUP     dup
#  define DOS_FDOPEN  fdopen
#  define DOS_CLOSE   close
#  define DOS_FILENO  fileno
#endif

// dos.cpp —— ★ 第 161 轮：DOS 核心（8086 解释器 + 文本模式画面）
//
//   坑位记录（写之前就明确，避免踩）：
//     · 8086 是**小端**
//     · ModRM 的 mod=00 且 rm=110 是"直接寻址 disp16"，不是 [BP]
//     · 段寄存器参与地址计算：物理地址 = seg<<4 + off（20 位回绕）
//     · INT 21h AH=09 的字符串以 '$' 结尾，**不是** 0 结尾
//     · 文本模式换行要处理滚屏，否则第 26 行之后全部看不见
#include "dos.h"
#include "textfont.h"
#include "../common.h"      // FileOpenUTF8

#include <cstdio>
#include <cstring>
#include <filesystem>   // ★ 第 387 轮：写文件时自动建 dos_out/
#include <algorithm>    // ★ 第 481 轮：目录遍历要排序
#include <system_error>

namespace {
constexpr int kCols = 80;
constexpr int kRows = 25;
constexpr int kCellW = 8;
constexpr int kCellH = 16;      // 640×400 = 80×8 × 25×16；字模 5×7 放大 2 倍
inline uint16_t Rgb565(int r, int g, int b)
{
    return (uint16_t)(((r * 31 / 255) << 11) | ((g * 63 / 255) << 5) | (b * 31 / 255));
}
}  // namespace

DosCore::DosCore()
{
    fb_.assign((size_t)ScreenWidth() * ScreenHeight(), 0);
    Reset();
}

void DosCore::Reset()
{
    for (int i = 0; i < 8; i++) r_[i] = 0;
    cs_ = ds_ = es_ = ss_ = 0x1000;
    ip_ = 0x100;
    flags_ = 0x0202;
    sf_ = zf_ = cf_ = of_ = false;
    halted_ = false;
    output_.clear();
    memset(text_, ' ', sizeof(text_));
    attr_ = 0x07;
    curX_ = curY_ = 0;
    badOps_ = 0;
    lastBad_.clear();
    steps_ = 0;
    kbdHead_ = kbdN_ = 0;        // ★ 第 454 轮：复位清键盘缓冲（真机重启也清 BIOS 缓冲）
    keys_ = 0;                   // ★ 第 454 轮：复位也清「上一帧按键」，否则边沿检测失效
    // ★ R1798：复位清理 PIT/扬声器、视频模式与标志（保留 exitCode_/rootIn_/findNames_/findIdx_ 供多段 .COM 复用）
    videoMode = 0x03;
    pitDiv2 = 0; pitLatch = 0; pitCtl = 0; port61 = 0;
    spkPhase = 0.0; spkR = 0; spkW = 0;
    memset(spkOut, 0, sizeof(spkOut));
    dtaSeg_ = 0x1000; dtaOff_ = 0x80;
    verifyFlag_ = 0; breakFlag_ = 0;
    fb_.assign((size_t)ScreenWidth() * ScreenHeight(), 0);
    // ★ 第 496 轮：复位要**关掉宿主文件句柄**。以前这里只清寄存器，
    //   files_[] 里开着的 FILE* 一律泄漏：句柄越跑越少，而且这些文件被占着删不掉
    //   （考卷清理 dos_out/ 时 Windows 直接回"另一个程序正在使用此文件"）。
    CloseAllFiles();
}

void DosCore::CloseAllFiles()
{
    for (int i = 0; i < 16; i++) {
        if (files_[i].fp) {
            fclose(files_[i].fp);
            files_[i].fp = nullptr;
        }
        files_[i].name.clear();
    }
    fileCount_ = 0;
}

uint8_t DosCore::Rb(int idx) const
{
    const uint16_t v = r_[idx & 3];
    return (idx & 4) ? (uint8_t)(v >> 8) : (uint8_t)v;
}

void DosCore::Wb(int idx, uint8_t v)
{
    const int i = idx & 3;
    if (idx & 4) r_[i] = (uint16_t)((r_[i] & 0x00FF) | ((uint16_t)v << 8));
    else r_[i] = (uint16_t)((r_[i] & 0xFF00) | v);
}

uint8_t DosCore::Fetch8()
{
    const uint8_t v = mem_[(SegBase(cs_) + ip_) & 0xFFFFF];
    ip_++;
    return v;
}

uint16_t DosCore::Fetch16()
{
    const uint16_t lo = Fetch8();
    const uint16_t hi = Fetch8();
    return (uint16_t)(lo | (hi << 8));
}

void DosCore::Bad(const char* what, uint8_t op)
{
    badOps_++;
    if (lastBad_.empty()) {
        char b[96];
        snprintf(b, sizeof(b), "%s op=0x%02X ip=0x%04X", what, op, ip_);
        lastBad_ = b;
    }
    halted_ = true;      // 未知指令：停下（不猜长度，否则整段代码错位）
}

// mod/reg/rm 解码：把有效地址算出来（只支持 16 位寻址的 8 种组合）
void DosCore::DecodeModRM(uint8_t modrm, int& regField, bool& isReg, uint16_t& addr)
{
    const uint8_t mod = (uint8_t)(modrm >> 6);
    regField = (modrm >> 3) & 7;
    const uint8_t rm = modrm & 7;
    isReg = (mod == 3);
    if (isReg) { addr = rm; return; }

    uint16_t base = 0;
    uint16_t disp = 0;
    switch (rm) {
    case 0: base = (uint16_t)(r_[3] + r_[6]); break;              // BX+SI
    case 1: base = (uint16_t)(r_[3] + r_[7]); break;              // BX+DI
    case 2: base = (uint16_t)(r_[5] + r_[6]); break;              // BP+SI
    case 3: base = (uint16_t)(r_[5] + r_[7]); break;              // BP+DI
    case 4: base = r_[6]; break;                                  // SI
    case 5: base = r_[7]; break;                                  // DI
    case 6:
        if (mod == 0) base = 0;                                   // ★ 直接寻址 disp16
        else base = r_[5];                                        // BP
        break;
    default: base = r_[3]; break;                                 // BX
    }
    if (mod == 0 && rm == 6) { addr = Fetch16(); return; }
    if (mod == 1) disp = (uint16_t)(int16_t)(int8_t)Fetch8();
    else if (mod == 2) disp = Fetch16();
    addr = (uint16_t)(base + disp);
}

void DosCore::Newline()
{
    curX_ = 0;
    curY_++;
    if (curY_ >= kRows) {                 // 滚屏
        memmove(text_, text_ + kCols, sizeof(text_) - kCols);
        memset(text_ + sizeof(text_) - kCols, ' ', kCols);
        curY_ = kRows - 1;
    }
}

void DosCore::Teletype(uint8_t ch)
{
    if (ch == 0x0D) { curX_ = 0; return; }
    if (ch == 0x0A) { Newline(); return; }
    if (ch == 0x08) { if (curX_ > 0) curX_--; return; }
    if (curX_ >= kCols) Newline();
    text_[curY_ * kCols + curX_] = (char)ch;
    curX_++;
}

// ★ 第 383 轮：DOS 路径 → 宿主路径（只读沙箱）
//   规则：必须相对路径；拒绝盘符、".."、前导斜杠与反斜杠；允许 '\\' 或 '/' 作分隔符；
//   统一拼到 "dos/" 前缀下。返回空串表示"不允许/非法"。
std::string DosCore::DosPathToHost(const std::string& dosPath, bool* ok, const char* root)
{
    if (ok) *ok = false;
    if (dosPath.empty()) return "";
    std::string p = dosPath;
    for (char& ch : p) if (ch == '\\') ch = '/';
    if (p.find(':') != std::string::npos) return "";      // 盘符一律拒绝
    if (p[0] == '/') return "";                           // 绝对路径拒绝
    size_t pos = 0;
    while ((pos = p.find("..", pos)) != std::string::npos) return "";   // 不许上跳
    for (char& ch : p) {
        const unsigned char u = (unsigned char)ch;
        if (u < 0x20 || ch == '|' || ch == '*' || ch == '?') return "";  // 控制符/通配符
    }
    if (ok) *ok = true;
    return std::string(root ? root : "dos/") + p;
}

// ★ 第 481 轮：DOS 通配符匹配（大小写不敏感；支持 * 与 ?）。
//   写成纯函数是为了**先单独验证匹配规则**，再谈目录遍历。
bool DosCore::WildMatch(const char* pat, const char* name)
{
    if (!pat || !name) return false;
    const char* p = pat;
    const char* n = name;
    const char* star = nullptr;
    const char* np = nullptr;
    while (*n) {
        if (*p == '?') { p++; n++; continue; }
        if (*p == '*') { star = p++; np = n; continue; }
        char a = *p, b = *n;
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (*p && a == b) { p++; n++; continue; }
        if (star) { p = star + 1; n = ++np; continue; }
        return false;
    }
    while (*p == '*') p++;
    return *p == 0;
}

void DosCore::DoInt(uint8_t n)
{
    switch (n) {
    case 0x21: {
        const uint8_t ah = Rb(4);
        if (ah == 0x09) {                       // 打印 DS:DX 的 '$' 串
            uint16_t off = r_[2];
            for (int guard = 0; guard < 4096; guard++) {
                const uint8_t c = RdMem(ds_, off);
                if (c == '$') break;
                output_.push_back((char)c);
                Teletype(c);
                off++;
            }
            return;
        }
        if (ah == 0x02) {                       // 打一个字符（DL）
            const uint8_t c = Rb(2);
            output_.push_back((char)c);
            Teletype(c);
            return;
        }
        if (ah == 0x0E) {                       // 选择驱动器：无操作
            return;
        }
        if (ah == 0x4C) {                       // 退出（AL=返回码，AH=4Dh 可读回）
            exitCode_ = Rb(0);
            halted_ = true;
            return;
        }
        // ★ 第 412 轮：AH=4Dh 取返回码 → AL=退出码 AH=0（正常退出）
        if (ah == 0x4D) {
            Wb(0, (uint8_t)(exitCode_ & 0xFF));
            Wb(4, 0);
            return;
        }
        // ★ 第 412 轮：AH=31h（TSR 常驻）——本项目不支持常驻，**明确拒绝并退出**
        //   以前这条走 Bad()，程序会继续往下跑（行为未定义）；现在按"拒绝 + 退出"处理，
        //   并在 --dos-status 缺口里写明「不支持 TSR」。
        if (ah == 0x31) {
            tsrRefused_++;
            exitCode_ = Rb(2);                  // DL=返回码
            halted_ = true;
            return;
        }
        if (ah == 0x01 || ah == 0x08 || ah == 0x07) {   // 无键盘：返回 0
            Wb(0, 0);
            return;
        }
        // ★ 第 379 轮：补几条"程序启动就会调"的常用功能。
        //   以前这些一律走 Bad()，于是任何正经 .COM/.EXE 在开头几行就"未实现指令"刷屏，
        //   用户看到的就是"跑不了真程序"——其实缺的只是这几条最便宜的。
        //   取舍：**日期/时间给固定值**（2026-01-01 12:00:00.00）。真 DOS 读的是墙上时钟，
        //   但模拟器要可复现（同一存档同一帧的哈希、闸门的期望值都不该随开机时间变）。
        if (ah == 0x30) {                       // 取 DOS 版本 → AL=5, AH=0（DOS 5.00）
            Wb(0, 5);
            Wb(4, 0);
            return;
        }
        if (ah == 0x2A) {                       // 取日期 → CX=年 DH=月 DL=日 AL=星期(0=周日)
            W16(1, 2026);                                  // CX=年（注意 Wb/W16 的索引不是 x86 编码：0=AL/1=CL/2=DL/3=BL）
            Wb(6, 1);
            Wb(2, 1);
            Wb(0, 4);                           // 2026-01-01 是星期四
            return;
        }
        if (ah == 0x2C) {                       // 取时间 → CH=时 CL=分 DH=秒 DL=百分秒
            Wb(5, 12);
            Wb(1, 0);
            Wb(6, 0);
            Wb(2, 0);
            return;
        }
        if (ah == 0x0A) {                       // 缓冲输入：直接把长度写 0（无键盘输入）
            const uint16_t off = r_[2];
            WrMem(ds_, off, 0);                 // 缓冲第 0 字节 = 实际读到的字符数
            output_.push_back('\n');
            Teletype(0x0D); Teletype(0x0A);
            return;
        }
        if (ah == 0x25) {                       // 设中断向量（DS:DX → 向量 AL）
            const uint8_t v = Rb(0);
            vec_[v] = r_[2];
            vecSeg_[v] = ds_;
            return;
        }
        if (ah == 0x35) {                       // 取中断向量 → ES:BX（ES 是段寄存器，r_[3] 只是 BX）
            const uint8_t v = Rb(0);
            es_ = vecSeg_[v];
            W16(3, vec_[v]);
            return;
        }
        if (ah == 0x3B) {                       // 改当前目录：无宿主文件系统 ⇒ 报失败（CF=1）
            cf_ = true;
            W16(0, 3);                          // AX=3 路径不存在
            return;
        }
        // ---- ★ 第 383 轮：最小文件 I/O（只读） ----
        //   为什么只做只读：写宿主文件需要"输出目录/权限/清理"一整套约定，
        //   而现在真正卡住 DOS 程序的是"连打开都失败"。只读也能覆盖大量自检型程序。
        //   句柄从 5 开始（0..4 是标准设备），最多 16 个；路径规则见 DosPathToHost()。
        auto openDosFile = [&](const std::string& dosPath) -> int {
            for (int i = 0; i < 16; i++) {
                if (files_[i].fp) continue;
                bool okPath = false;
                // R1350: 用 rootIn_（默认 "dos/"）—— 原来用默认参数的字面量 "dos/"，
                //   导致 SetReadRootForTest 对"打开文件"无效（只对 4Eh 目录列举有效）
                const std::string host = DosPathToHost(dosPath, &okPath, rootIn_.c_str());
                if (!okPath) return -1;
                FILE* fp = FileOpenUTF8(host.c_str(), "rb");
                if (!fp) return -1;
                files_[i].fp = fp;
                files_[i].name = host;
                return 5 + i;
            }
            return -1;
        };
        auto readDosString = [&]() {
            std::string s;
            uint16_t off = r_[2];                      // DS:DX
            for (int guard = 0; guard < 260; guard++) {
                const uint8_t ch = RdMem(ds_, off);
                if (!ch) break;
                s.push_back((char)ch);
                off++;
            }
            return s;
        };
        // R1338: 任意 段:偏移 取 ASCIIZ（56h 的 ES:DI 要用）
        auto readStringAt = [&](uint16_t seg, uint16_t off) {
            std::string s;
            for (int guard = 0; guard < 260; guard++) {
                const uint8_t ch = RdMem(seg, off);
                if (!ch) break;
                s.push_back((char)ch);
                off++;
            }
            return s;
        };
        // ★ 第 481 轮：AH=1Ah 设 DTA / AH=4Eh 找第一个 / AH=4Fh 找下一个
        if (ah == 0x1A) {
            dtaSeg_ = r_[2];                       // DX
            dtaOff_ = r_[2 + 0];                   // 占位（下面用 r_ 直接取）
            dtaSeg_ = ds_;
            dtaOff_ = r_[2];
            cf_ = false;
            return;
        }
        if (ah == 0x4E || ah == 0x4F) {
            auto writeDta = [&](const std::string& nm) {
                WrMem(dtaSeg_, (uint16_t)(dtaOff_ + 0x15), 0x20);        // 属性=归档
                for (int k2 = 0x16; k2 < 0x1E; k2++) WrMem(dtaSeg_, (uint16_t)(dtaOff_ + k2), 0);
                const size_t maxN = 13;
                for (size_t k2 = 0; k2 < maxN; k2++)
                    WrMem(dtaSeg_, (uint16_t)(dtaOff_ + 0x1E + k2),
                          k2 < nm.size() ? (uint8_t)nm[k2] : (uint8_t)0);
            };
            if (ah == 0x4E) {
                // 读 DS:DX 的模式串；拆成"目录部分 + 通配部分"
                std::string pat;
                for (int guard = 0; guard < 260; guard++) {
                    const uint8_t ch2 = RdMem(ds_, (uint16_t)(r_[2] + guard));
                    if (!ch2) break;
                    pat.push_back((char)ch2);
                }
                // ★ 第 482 轮：以分隔符开头 = 绝对路径，按「没有匹配文件」处理（真机 DOS 也不区分）
                if (!pat.empty() && (pat[0] == '/' || pat[0] == '\\')) { cf_ = true; W16(0, 18); return; }
                std::string dirPart;
                std::string mask = pat;
                const size_t sl = pat.find_last_of("\\/");
                if (sl != std::string::npos) { dirPart = pat.substr(0, sl); mask = pat.substr(sl + 1); }
                if (mask.empty()) mask = "*.*";
                bool okPath = false;
                // "*.txt" 这种没有目录部分的模式，目录部分按 "." 处理（否则 DosPathToHost 直接拒绝空串）
                const std::string host = DosPathToHost(dirPart.empty() ? "." : dirPart, &okPath, rootIn_.c_str());
                findNames_.clear();
                findIdx_ = 0;
                if (okPath) {
                    std::error_code ec2;
                    if (std::filesystem::is_directory(host, ec2)) {
                        for (const auto& e3 : std::filesystem::directory_iterator(host, ec2)) {
                            if (!e3.is_regular_file()) continue;
                            const std::string nm = e3.path().filename().string();
                            if (!WildMatch(mask.c_str(), nm.c_str())) continue;
                            if (nm == "." || nm == "..") continue;
                            if (nm.size() > 12) continue;         // 8.3 之外的名字直接跳过
                            findNames_.push_back(nm);
                        }
                        std::sort(findNames_.begin(), findNames_.end());
                    }
                }
                if (findNames_.empty()) { cf_ = true; W16(0, 18); return; }   // 无文件
                writeDta(findNames_[0]);
                findIdx_ = 1;
                cf_ = false;
                W16(0, 0);
                return;
            }
            // 4Fh：继续
            if (findIdx_ >= findNames_.size()) { cf_ = true; W16(0, 18); return; }
            writeDta(findNames_[findIdx_++]);
            cf_ = false;
            W16(0, 0);
            return;
        }
        if (ah == 0x3D) {                       // 打开文件（只读）→ AX=句柄，失败 CF=1
            const std::string path8 = readDosString();
            const int h = openDosFile(path8);
            if (h < 0) { cf_ = true; W16(0, 2); }  // AX=2 文件不存在
            else { cf_ = false; W16(0, (uint16_t)h); }
            return;
        }
        if (ah == 0x3E) {                       // 关闭文件
            const uint16_t h = r_[3];              // BX
            if (h >= 5 && h < 21 && files_[h - 5].fp) {
                fclose(files_[h - 5].fp);          // 45h/46h 用 _dup 生成独立 FILE*，各关各的
                files_[h - 5].fp = nullptr;
                files_[h - 5].name.clear();
                files_[h - 5].refs = 1;
                cf_ = false;
            } else {
                cf_ = true;
                W16(0, 6);                          // AX=6 无效句柄
            }
            return;
        }
        if (ah == 0x3F) {                       // 读文件 → AX=实际字节数
            const uint16_t h = r_[3];              // BX
            const uint16_t want = r_[1];           // CX
            const uint16_t off = r_[2];            // DS:DX
            if (h < 5 || h >= 21 || !files_[h - 5].fp) { cf_ = true; W16(0, 6); return; }
            uint8_t tmp[512];
            size_t got = 0;
            while (got < want) {
                const size_t chunk = (want - got > sizeof(tmp)) ? sizeof(tmp) : (size_t)(want - got);
                const size_t n2 = fread(tmp, 1, chunk, files_[h - 5].fp);
                for (size_t i = 0; i < n2; i++) WrMem(ds_, (uint16_t)(off + got + i), tmp[i]);
                got += n2;
                if (n2 < chunk) break;
            }
            cf_ = false;
            W16(0, (uint16_t)got);
            return;
        }
        // ★ 第 387 轮：创建/写（落到 dos_out/，与只读的 dos/ 分开，互不影响）
        if (ah == 0x3C) {                       // 创建/截断文件 → AX=句柄
            const std::string path8 = readDosString();
            bool okPath = false;
            const std::string host = DosPathToHost(path8, &okPath, "dos_out/");
            if (!okPath) { cf_ = true; W16(0, 5); return; }        // AX=5 拒绝访问
            std::error_code ec;
            std::filesystem::create_directories("dos_out", ec);
            int slot = -1;
            for (int i = 0; i < 16; i++) if (!files_[i].fp) { slot = i; break; }
            if (slot < 0) { cf_ = true; W16(0, 4); return; }        // AX=4 句柄用尽
            FILE* fp = FileOpenUTF8(host.c_str(), "wb+");
            if (!fp) { cf_ = true; W16(0, 5); return; }
            files_[slot].fp = fp;
            files_[slot].name = host;
            cf_ = false;
            W16(0, (uint16_t)(5 + slot));
            return;
        }
        if (ah == 0x40) {                       // 写文件 → AX=实际写入字节数
            const uint16_t h = r_[3];              // BX
            const uint16_t want = r_[1];           // CX
            const uint16_t off = r_[2];            // DS:DX
            if (h < 5 || h >= 21 || !files_[h - 5].fp) { cf_ = true; W16(0, 6); return; }
            uint8_t tmp[512];
            size_t done = 0;
            while (done < want) {
                const size_t chunk = (want - done > sizeof(tmp)) ? sizeof(tmp) : (size_t)(want - done);
                for (size_t i = 0; i < chunk; i++) tmp[i] = RdMem(ds_, (uint16_t)(off + done + i));
                const size_t n2 = fwrite(tmp, 1, chunk, files_[h - 5].fp);
                done += n2;
                if (n2 < chunk) break;
            }
            fflush(files_[h - 5].fp);
            cf_ = (done != want);
            W16(0, (uint16_t)done);
            return;
        }
        if (ah == 0x42) {                       // 定位文件指针 → DX:AX=新位置
            const uint16_t h = r_[3];              // BX
            const uint8_t origin = Rb(0);          // AL: 0=起 1=当前 2=尾
            if (h < 5 || h >= 21 || !files_[h - 5].fp) { cf_ = true; W16(0, 6); return; }
            const long offv = (long)(((uint32_t)r_[1] << 16) | r_[2]);   // CX:DX
            const int wh = (origin == 0) ? SEEK_SET : (origin == 1 ? SEEK_CUR : SEEK_END);
            if (fseek(files_[h - 5].fp, offv, wh) != 0) { cf_ = true; W16(0, 25); return; }
            const long pos = ftell(files_[h - 5].fp);
            cf_ = false;
            // 返回 DX:AX —— AX 是低 16 位、DX 是高 16 位（r_[0]=AX, r_[2]=DX）
            W16(0, (uint16_t)((uint32_t)pos & 0xFFFF));
            W16(2, (uint16_t)(((uint32_t)pos >> 16) & 0xFFFF));
            return;
        }
        // ===== R1338: 41h 删除 / 43h 属性 / 56h 改名 =====
        if (ah == 0x41) {                       // 删除文件（只允许 dos_out/）
            const std::string path8 = readDosString();
            bool okPath = false;
            const std::string host = DosPathToHost(path8, &okPath, "dos_out/");
            if (!okPath) { cf_ = true; W16(0, 5); return; }       // AX=5 拒绝访问
            std::error_code ec;
            const bool existed = std::filesystem::exists(host, ec);
            if (!existed) { cf_ = true; W16(0, 2); return; }      // AX=2 找不到
            const bool del = std::filesystem::remove(host, ec);
            if (!del || ec) { cf_ = true; W16(0, 5); return; }
            cf_ = false;
            W16(0, 0);
            return;
        }
        if (ah == 0x43) {                       // 取/设文件属性
            const std::string path8 = readDosString();
            bool okPath = false;
            const std::string host = DosPathToHost(path8, &okPath, "dos_out/");
            if (!okPath) { cf_ = true; W16(0, 5); return; }
            std::error_code ec;
            if (!std::filesystem::exists(host, ec)) { cf_ = true; W16(0, 2); return; }
            if (Rb(0) == 0) {                   // AL=0 取属性 → CX
                const bool dir = std::filesystem::is_directory(host, ec);
                W16(1, dir ? 0x0010 : 0x0020);  // 目录=10h / 文件=20h（归档）
            }
            // AL=1 设属性：**宿主不存 DOS 属性位，如实不做**；
            //   路径与存在性都已校验 ⇒ 回成功（调用方按 DOS 惯例只关心 CF）
            cf_ = false;
            W16(0, 0);
            return;
        }
        if (ah == 0x56) {                       // 改名：DS:DX 旧、ES:DI 新
            const std::string old8 = readStringAt(ds_, r_[2]);
            const std::string new8 = readStringAt(es_, r_[7]);     // DI = r_[7]
            bool okOld = false, okNew = false;
            const std::string hostOld = DosPathToHost(old8, &okOld, "dos_out/");
            const std::string hostNew = DosPathToHost(new8, &okNew, "dos_out/");
            if (!okOld || !okNew) { cf_ = true; W16(0, 5); return; }
            std::error_code ec;
            if (!std::filesystem::exists(hostOld, ec)) { cf_ = true; W16(0, 2); return; }
            std::filesystem::rename(hostOld, hostNew, ec);
            if (ec) { cf_ = true; W16(0, 5); return; }
            cf_ = false;
            W16(0, 0);
            return;
        }

        if (ah == 0x36) {                       // R1348: 取磁盘空闲空间
            // 沙箱固定几何：512 字节/扇区、4 扇区/簇、共 65535 簇、空闲 32767 簇
            const uint8_t drv = (uint8_t)(r_[2] & 0xFF);     // DL
            if (drv > 1) {                                   // 只认 0=默认 / 1=A:
                W16(0, 0xFFFF);
                cf_ = true;
                return;
            }
            W16(0, 4);          // AX = 每簇扇区数
            W16(3, 32767);      // BX = 空闲簇
            W16(1, 512);        // CX = 每扇区字节
            W16(2, 65535);      // DX = 总簇
            cf_ = false;
            return;
        }
        if (ah == 0x2E) {                       // R1348: 置校验标志
            SetVerifyFlag(Rb(0));                // AL
            cf_ = false;
            W16(0, 0);
            return;
        }
        if (ah == 0x54) {                       // R1348: 取校验标志
            cf_ = false;
            W16(0, (uint16_t)(VerifyFlag() & 0xFF));
            return;
        }
        if (ah == 0x33) {                       // R1348: Ctrl-Break / 启动盘
            const uint8_t al = Rb(0);
            if (al == 0) {                       // 取
                cf_ = false;
                W16(2, (uint16_t)(BreakFlag() & 0xFF));   // DL
                return;
            }
            if (al == 1) {                       // 置
                SetBreakFlag((uint8_t)(r_[2] & 0xFF));
                cf_ = false;
                return;
            }
            if (al == 5) {                       // 取启动盘：C: = 3
                cf_ = false;
                W16(2, 3);
                return;
            }
            cf_ = true;
            return;
        }

        if (ah == 0x39) {                       // R1349: 建目录
            const std::string path8 = readDosString();
            bool okPath = false;
            const std::string host = DosPathToHost(path8, &okPath, "dos_out/");
            if (!okPath) { cf_ = true; W16(0, 5); return; }
            std::error_code ec;
            if (std::filesystem::exists(host, ec)) { cf_ = true; W16(0, 5); return; }  // 已存在
            // 父目录（dos_out/）可能还没建过 —— 先补上，否则 create_directory 会失败
            if (!host.empty()) std::filesystem::create_directories(std::filesystem::path(host).parent_path(), ec);
            ec.clear();
            const bool made = std::filesystem::create_directory(host, ec);
            if (!made || ec) { cf_ = true; W16(0, 5); return; }
            cf_ = false;
            W16(0, 0);
            return;
        }
        if (ah == 0x3A) {                       // R1349: 删目录
            const std::string path8 = readDosString();
            bool okPath = false;
            const std::string host = DosPathToHost(path8, &okPath, "dos_out/");
            if (!okPath) { cf_ = true; W16(0, 5); return; }
            std::error_code ec;
            if (!std::filesystem::exists(host, ec)) { cf_ = true; W16(0, 2); return; }   // 找不到
            if (!std::filesystem::is_directory(host, ec)) { cf_ = true; W16(0, 3); return; }  // 不是目录
            if (!std::filesystem::is_empty(host, ec)) { cf_ = true; W16(0, 5); return; }  // 非空
            const bool del = std::filesystem::remove(host, ec);
            if (!del || ec) { cf_ = true; W16(0, 5); return; }
            cf_ = false;
            W16(0, 0);
            return;
        }
        if (ah == 0x44) {                       // R1349: IOCTL（只做设备信息）
            const uint8_t al = Rb(0);
            const uint16_t h = r_[3];           // BX
            if (al == 0) {                      // 取设备信息 → DX
                uint16_t dev = 0;
                if (h <= 4) dev = 0x00D3;       // CON/AUX/PRN：字符设备 + 控制台位
                else if (h >= 5 && h < 21 && files_[h - 5].fp) dev = 0x0000;  // 普通文件（驱动器 A）
                else { cf_ = true; W16(0, 6); return; }   // 无效句柄
                cf_ = false;
                W16(2, dev);                    // DX
                return;
            }
            if (al == 1) {                      // 置设备信息：接受但不改变任何东西
                if (h <= 4 || (h >= 5 && h < 21 && files_[h - 5].fp)) { cf_ = false; return; }
                cf_ = true; W16(0, 6); return;
            }
            cf_ = true;
            W16(0, 1);                          // AX=1 功能号无效
            return;
        }

        if (ah == 0x45) {                       // R1350: 复制句柄 → AX=新句柄
            const uint16_t h = r_[3];           // BX
            if (!(h >= 5 && h < 21 && files_[h - 5].fp)) { cf_ = true; W16(0, 6); return; }
            int slot = -1;
            for (int i = 0; i < 16; i++) {
                if (!files_[i].fp) { slot = i; break; }
            }
            if (slot < 0) { cf_ = true; W16(0, 4); return; }   // AX=4 句柄用尽
            // _dup 复制底层描述符，_fdopen 包成独立 FILE* ⇒ 两个句柄各关各的
            const int fd = DOS_DUP(DOS_FILENO(files_[h - 5].fp));
            if (fd < 0) { cf_ = true; W16(0, 4); return; }
            FILE* nf = DOS_FDOPEN(fd, "rb");
            if (!nf) { DOS_CLOSE(fd); cf_ = true; W16(0, 4); return; }
            files_[slot].fp = nf;
            files_[slot].name = files_[h - 5].name;
            cf_ = false;
            W16(0, (uint16_t)(slot + 5));
            return;
        }
        if (ah == 0x46) {                       // R1350: 强制复制 → CX 指定目标
            const uint16_t src = r_[3];         // BX
            const uint16_t dst = r_[1];         // CX
            if (!(src >= 5 && src < 21 && files_[src - 5].fp)) { cf_ = true; W16(0, 6); return; }
            if (!(dst >= 5 && dst < 21)) { cf_ = true; W16(0, 6); return; }
            // 目标若已打开：先关掉
            if (files_[dst - 5].fp) {
                fclose(files_[dst - 5].fp);
                files_[dst - 5].fp = nullptr;
                files_[dst - 5].name.clear();
            }
            const int fd = DOS_DUP(DOS_FILENO(files_[src - 5].fp));
            if (fd < 0) { cf_ = true; W16(0, 4); return; }
            FILE* nf = DOS_FDOPEN(fd, "rb");
            if (!nf) { DOS_CLOSE(fd); cf_ = true; W16(0, 4); return; }
            files_[dst - 5].fp = nf;
            files_[dst - 5].name = files_[src - 5].name;
            cf_ = false;
            return;
        }

        Bad("INT21 AH", ah);
        return;
    }
    case 0x10: {
        const uint8_t ah = Rb(4);
        // ★ 第 404 轮：AH=00 设显示模式（只认 03h 文本 / 13h 图形）
        if (ah == 0x00) {
            const uint8_t mode = Rb(0);
            if (mode == 0x13) {
                videoMode = 0x13;
                if (!vgaPalInit) InitVgaPalette();
                memset(mem_ + 0xA0000, 0, 320 * 200);
            } else if (mode == 0x03) {
                videoMode = 0x03;
            }
            return;
        }
        // ★ 第 479/R1798 轮：AH=06h 上滚 / AH=07h 下滚（CH=上行 CL=左列 DH=下行 DL=右列；原 Rb(5)>>8 恒 0！）
        if (ah == 0x06 || ah == 0x07) {
            const int lines = Rb(0);
            const int top = Rb(5);                        // CH
            const int left = Rb(1);                       // CL
            const int bottom = Rb(6);                     // DH
            const int right = Rb(2);                      // DL
            ScrollWindow(top, left, bottom, right, lines, ah == 0x07);
            return;
        }
        // ★ 第 407 轮：AH=0Ch 写像素 / AH=0Dh 读像素（Mode 13h；越界直接忽略）
        if (ah == 0x0C && videoMode == 0x13) {
            const uint16_t x = r_[1];                // CX
            const uint16_t y = r_[2];                // DX
            if (x < 320 && y < 200) mem_[0xA0000 + (size_t)y * 320 + x] = Rb(0);   // AL
            return;
        }
        if (ah == 0x0D && videoMode == 0x13) {
            const uint16_t x = r_[1];
            const uint16_t y = r_[2];
            Wb(0, (x < 320 && y < 200) ? mem_[0xA0000 + (size_t)y * 320 + x] : 0);
            return;
        }

        // ★ 第 404 轮：AH=10h AL=10h 设 DAC 调色板（BX=个数 CX=起始，ES:DX=6 位分量表）
        if (ah == 0x10) {
            const uint16_t cnt = r_[3];              // BX
            const uint16_t start = r_[1];            // CX
            uint16_t off = r_[2];                    // DX
            for (uint16_t k = 0; k < cnt && (start + k) < 256; k++) {
                for (int ch2 = 0; ch2 < 3; ch2++)
                    vgaPal[start + k][ch2] = (u8)(RdMem(es_, (uint16_t)(off + k * 3 + ch2)) & 0x3F);
            }
            vgaPalInit = true;
            return;
        }
        if (ah == 0x0E) { Teletype(Rb(0)); return; }              // 电传输出
        if (ah == 0x02) {                                         // 设光标（R1798: DH=行→curY_、DL=列→curX_ 并夹紧防越界）
            int y = Rb(6), x = Rb(2);
            if (y >= kRows) y = kRows - 1;
            if (x >= kCols) x = kCols - 1;
            curY_ = y; curX_ = x;
            return;
        }
        Bad("INT10 AH", ah);
        return;
    }
    // ★ 第 411 轮：INT 33h 鼠标最小桩。
    //   为什么做"桩"而不是"不做"：很多 DOS 程序启动就 `int 33h AX=0` 探测鼠标，
    //   以前直接走 Bad() 刷"未实现指令"，用户看到一屏红字以为模拟器坏了。
    //   这里如实回答"没有鼠标"（AX=0 表示未安装），程序会自己走键盘分支。
    case 0x33: {
        const uint8_t ah33 = Rb(4);
        if (ah33 == 0x00) {                     // 复位/探测 → AX=0（未安装）、BX=按钮数 0
            W16(0, 0);
            W16(3, 0);
            return;
        }
        if (ah33 == 0x01 || ah33 == 0x02) {      // 显示/隐藏光标：无鼠标，直接成功
            return;
        }
        if (ah33 == 0x03) {                     // 取位置/按键 → BX=0（无按键），CX/DX 保持
            W16(3, 0);
            return;
        }
        if (ah33 >= 0x04 && ah33 <= 0x0A) {      // 设位置/设范围/设速度等：无操作
            return;
        }
        Bad("INT33 AX", (uint8_t)(ah33));
        return;
    }
    // ★ 第 453 轮：INT 16h —— 真键盘缓冲。以前恒回"无按键"，交互式程序会一直空转。
    //   AH=00 取键（空则 AX=0）；AH=01 探询（ZF=1 表示空、AH=扫描码 AL=ASCII）；AH=02 取 Shift 状态。
    case 0x16: {
        const uint8_t ah = Rb(4);
        if (ah == 0x00) {
            if (kbdN_ > 0) {
                const uint16_t code = kbdBuf_[kbdHead_ & 15];
                kbdHead_ = (kbdHead_ + 1) & 15;
                kbdN_--;
                W16(0, code);
            } else {
                W16(0, 0);
            }
            return;
        }
        if (ah == 0x01) {
            if (kbdN_ > 0) {
                zf_ = false;
                W16(0, kbdBuf_[kbdHead_ & 15]);
            } else {
                zf_ = true;
                W16(0, 0);
            }
            return;
        }
        if (ah == 0x02) {                             // Shift 状态：本项目不跟踪修饰键
            Wb(0, 0);
            return;
        }
        if (ah == 0x10 || ah == 0x11) {               // 扩展键盘探测：回"有"
            W16(0, 0x0000);
            return;
        }
        return;
    }
    case 0x20:                                        // 老式退出
        halted_ = true;
        return;
    default:
        Bad("INT", n);
        return;
    }
}

// ============================================================================
// R1247: PC 扬声器 —— PIT 通道 2（方波）+ 端口 0x61 门控
//   频率 = 1193182 / divisor；门控与数据使能都为 1 才发声（真实硬件语义）。
//   8086 主频按 4.77MHz 折算：每个 CPU 周期 = 1193182/4770000 个 PIT tick。
// ============================================================================
void DosCore::SpkAdvance(int cycles)
{
    const bool on = (port61 & 0x03) == 0x03;
    const int div = pitDiv2 == 0 ? 65536 : pitDiv2;
    const double freq = 1193182.0 / (double)div;
    const double step = freq / (double)kSpkRate;      // 每样本前进的相位

    // 本段周期折算成样本数
    const double samplesF = (double)cycles * (double)kSpkRate / 4770000.0;
    int n = (int)(samplesF + 0.5);
    if (n <= 0) return;
    if (n > 4096) n = 4096;                            // 单次上限，防跑飞

    for (int i = 0; i < n; i++) {
        spkPhase += step;
        if (spkPhase >= 1.0) spkPhase -= (double)(int)spkPhase;
        // 方波：相位前半为 +，后半为 -。静音时输出 0（不是"低电平"）。
        const short s = on ? ((spkPhase < 0.5) ? (short)6000 : (short)-6000) : (short)0;
        spkOut[spkW * 2] = s;
        spkOut[spkW * 2 + 1] = s;
        spkW = (spkW + 1) & 8191;
        if (spkW == spkR) spkR = (spkR + 1) & 8191;    // 满则丢旧
    }
}

int DosCore::PopOut(int maxPairs, short* dst)
{
    if (!dst || maxPairs <= 0) return 0;
    int n = 0;
    while (spkR != spkW && n < maxPairs) {
        dst[n * 2] = spkOut[spkR * 2];
        dst[n * 2 + 1] = spkOut[spkR * 2 + 1];
        spkR = (spkR + 1) & 8191;
        n++;
    }
    return n;
}

// 端口写：0x42 = PIT 通道 2 分频，0x43 = 控制字，0x61 = 扬声器门控
void DosCore::PortOut(u16 port, u8 v)
{
    switch (port & 0xFF) {
    case 0x42:                                          // PIT 通道 2 数据（先低后高）
        if (pitLatch == 0) { pitDiv2 = (pitDiv2 & 0xFF00) | v; pitLatch = 1; }
        else { pitDiv2 = (pitDiv2 & 0x00FF) | ((int)v << 8); pitLatch = 0; }
        break;
    case 0x43:                                          // 控制字：只关心通道 2
        pitCtl = v;
        if (((v >> 6) & 3) == 2) pitLatch = 0;           // 选中通道 2 ⇒ 下次写 0x42 从低字节开始
        break;
    case 0x61:
        port61 = v;
        break;
    default:
        break;
    }
}

u8 DosCore::PortIn(u16 port)
{
    if ((port & 0xFF) == 0x61) return port61;
    if ((port & 0xFF) == 0x60) return 0;                 // 键盘数据口：无键盘
    return 0xFF;
}

void DosCore::RunSteps(int n)
{
    for (int i = 0; i < n && !halted_; i++) {
        const uint16_t startIp = ip_;
        (void)startIp;
        const uint8_t op = Fetch8();
        steps_++;
        switch (op) {
        // R1247e/R1798: AL/AX 与立即数的逻辑运算（补齐 ZF/SF/CF=0/OF=0）
        case 0x0C: { const uint8_t v = (uint8_t)(Rb(0) | Fetch8()); Wb(0, v);
                     zf_ = v == 0; sf_ = (v & 0x80) != 0; cf_ = of_ = false; break; }       // or al, imm8
        case 0x0D: { const uint16_t v = (uint16_t)(R16(0) | Fetch16()); W16(0, v);
                     zf_ = v == 0; sf_ = (v & 0x8000) != 0; cf_ = of_ = false; break; }     // or ax, imm16
        case 0x24: { const uint8_t v = (uint8_t)(Rb(0) & Fetch8()); Wb(0, v);
                     zf_ = v == 0; sf_ = (v & 0x80) != 0; cf_ = of_ = false; break; }       // and al, imm8
        case 0x25: { const uint16_t v = (uint16_t)(R16(0) & Fetch16()); W16(0, v);
                     zf_ = v == 0; sf_ = (v & 0x8000) != 0; cf_ = of_ = false; break; }     // and ax, imm16
        case 0x34: { const uint8_t v = (uint8_t)(Rb(0) ^ Fetch8()); Wb(0, v);
                     zf_ = v == 0; sf_ = (v & 0x80) != 0; cf_ = of_ = false; break; }       // xor al, imm8
        case 0x35: { const uint16_t v = (uint16_t)(R16(0) ^ Fetch16()); W16(0, v);
                     zf_ = v == 0; sf_ = (v & 0x8000) != 0; cf_ = of_ = false; break; }     // xor ax, imm16
        // R1247/R1798: 端口 I/O（按标准 x86 修正 E4/E5=IN、E6/E7=OUT）
        case 0xE4: Wb(0, PortIn((u16)Fetch8())); break;                                      // in al, imm8
        case 0xE5: { const u16 p = Fetch8();
                     W16(0, (uint16_t)(PortIn(p) | ((uint16_t)PortIn((u16)(p + 1)) << 8))); break; } // in ax, imm8
        case 0xE6: PortOut((u16)Fetch8(), Rb(0)); break;                                     // out imm8, al
        case 0xE7: { const u16 p = Fetch8(); PortOut(p, Rb(0)); PortOut((u16)(p + 1), Rb(4)); break; } // out imm8, ax
        case 0xEE: PortOut((u16)r_[2], Rb(0)); break;                                        // out dx, al
        case 0xEF: { const u16 p = r_[2]; PortOut(p, Rb(0)); PortOut((u16)(p + 1), Rb(4)); break; } // out dx, ax
        case 0xEC: Wb(0, PortIn((u16)r_[2])); break;                                         // in al, dx
        case 0xED: { const u16 p = r_[2];
                     W16(0, (uint16_t)(PortIn(p) | ((uint16_t)PortIn((u16)(p + 1)) << 8))); break; } // in ax, dx
        case 0x90: break;                                             // nop
        case 0xF4: halted_ = true; break;                             // hlt
        case 0xB0: case 0xB1: case 0xB2: case 0xB3:
        case 0xB4: case 0xB5: case 0xB6: case 0xB7:                   // mov r8, imm8
            Wb(op & 7, Fetch8());
            break;
        case 0xB8: case 0xB9: case 0xBA: case 0xBB:
        case 0xBC: case 0xBD: case 0xBE: case 0xBF:                   // mov r16, imm16
            W16(op & 7, Fetch16());
            break;
        case 0x8A: {                                                   // mov r8, r/m8
            const int reg = 0; (void)reg;
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            const uint8_t v = isReg ? Rb(a) : RdMem(ds_, a);
            Wb(rf, v);
            break; }
        case 0x8B: {                                                   // mov r16, r/m16
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            const uint16_t v = isReg ? R16(a)
                                     : (uint16_t)(RdMem(ds_, a) | (RdMem(ds_, (uint16_t)(a + 1)) << 8));
            W16(rf, v);
            break; }
        case 0x88: {                                                   // mov r/m8, r8
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            if (isReg) Wb(a, Rb(rf)); else WrMem(ds_, a, Rb(rf));
            break; }
        case 0x89: {                                                   // mov r/m16, r16
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            if (isReg) W16(a, R16(rf));
            else {
                WrMem(ds_, a, (uint8_t)R16(rf));
                WrMem(ds_, (uint16_t)(a + 1), (uint8_t)(R16(rf) >> 8));
            }
            break; }
        case 0xC6: {                                                   // mov r/m8, imm8
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            const uint8_t v = Fetch8();
            if (isReg) Wb(a, v); else WrMem(ds_, a, v);
            break; }
        case 0xC7: {                                                   // mov r/m16, imm16
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            const uint16_t v = Fetch16();
            if (isReg) W16(a, v);
            else { WrMem(ds_, a, (uint8_t)v); WrMem(ds_, (uint16_t)(a + 1), (uint8_t)(v >> 8)); }
            break; }
        case 0x04: {                                                   // add al, imm8
            const uint8_t a = Rb(0), b = Fetch8();
            const uint16_t v = (uint16_t)(a + b);
            const uint8_t r = (uint8_t)v;
            Wb(0, r);
            zf_ = r == 0; sf_ = (r & 0x80) != 0; cf_ = v > 0xFF;
            of_ = (((a ^ r) & (b ^ r) & 0x80) != 0);
            break; }
        case 0x05: {                                                   // add ax, imm16
            const uint16_t a = R16(0), b = Fetch16();
            const uint32_t v = (uint32_t)a + b;
            const uint16_t r = (uint16_t)v;
            W16(0, r);
            zf_ = r == 0; sf_ = (r & 0x8000) != 0; cf_ = v > 0xFFFF;
            of_ = (((a ^ r) & (b ^ r) & 0x8000) != 0);
            break; }
        case 0x2C: {                                                   // sub al, imm8
            const uint8_t b = Fetch8();
            const uint8_t a = Rb(0);
            const uint8_t r = (uint8_t)(a - b);
            Wb(0, r);
            zf_ = r == 0; sf_ = (r & 0x80) != 0; cf_ = a < b;
            of_ = (((a ^ b) & (a ^ r) & 0x80) != 0);
            break; }
        case 0x2D: {                                                   // sub ax, imm16
            const uint16_t b = Fetch16();
            const uint16_t a = R16(0);
            const uint16_t r = (uint16_t)(a - b);
            W16(0, r);
            zf_ = r == 0; sf_ = (r & 0x8000) != 0; cf_ = a < b;
            of_ = (((a ^ b) & (a ^ r) & 0x8000) != 0);
            break; }
        case 0x3C: {                                                   // cmp al, imm8
            const uint8_t b = Fetch8();
            const uint8_t a = Rb(0);
            const uint8_t r = (uint8_t)(a - b);
            zf_ = r == 0; sf_ = (r & 0x80) != 0; cf_ = a < b;
            of_ = (((a ^ b) & (a ^ r) & 0x80) != 0);
            break; }
        case 0x3D: {                                                   // cmp ax, imm16
            const uint16_t b = Fetch16();
            const uint16_t a = R16(0);
            const uint16_t r = (uint16_t)(a - b);
            zf_ = r == 0; sf_ = (r & 0x8000) != 0; cf_ = a < b;
            of_ = (((a ^ b) & (a ^ r) & 0x8000) != 0);
            break; }
        case 0x01: {                                                   // add r/m16, r16
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            const uint16_t src = R16(rf);
            const uint16_t dst = isReg ? R16(a)
                                       : (uint16_t)(RdMem(ds_, a) | (RdMem(ds_, (uint16_t)(a + 1)) << 8));
            const uint32_t v = (uint32_t)dst + src;
            const uint16_t r = (uint16_t)v;
            if (isReg) W16(a, r);
            else { WrMem(ds_, a, (uint8_t)r); WrMem(ds_, (uint16_t)(a + 1), (uint8_t)(r >> 8)); }
            zf_ = r == 0; sf_ = (r & 0x8000) != 0; cf_ = v > 0xFFFF;
            of_ = (((dst ^ r) & (src ^ r) & 0x8000) != 0);
            break; }
        case 0x39: {                                                   // cmp r/m16, r16
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            const uint16_t src = R16(rf);
            const uint16_t dst = isReg ? R16(a)
                                       : (uint16_t)(RdMem(ds_, a) | (RdMem(ds_, (uint16_t)(a + 1)) << 8));
            const uint16_t r = (uint16_t)(dst - src);
            zf_ = r == 0; sf_ = (r & 0x8000) != 0; cf_ = dst < src;
            of_ = (((dst ^ src) & (dst ^ r) & 0x8000) != 0);
            break; }
        case 0x30: case 0x31: {                                        // xor r/m, r
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            if (op == 0x30) {
                const uint8_t v = (uint8_t)((isReg ? Rb(a) : RdMem(ds_, a)) ^ Rb(rf));
                if (isReg) Wb(a, v); else WrMem(ds_, a, v);
                zf_ = v == 0; sf_ = (v & 0x80) != 0; cf_ = of_ = false;
            } else {
                const uint16_t d = isReg ? R16(a)
                                         : (uint16_t)(RdMem(ds_, a) | (RdMem(ds_, (uint16_t)(a + 1)) << 8));
                const uint16_t v = (uint16_t)(d ^ R16(rf));
                if (isReg) W16(a, v);
                else { WrMem(ds_, a, (uint8_t)v); WrMem(ds_, (uint16_t)(a + 1), (uint8_t)(v >> 8)); }
                zf_ = v == 0; sf_ = (v & 0x8000) != 0; cf_ = of_ = false;
            }
            break; }
        case 0x40: case 0x41: case 0x42: case 0x43:
        case 0x44: case 0x45: case 0x46: case 0x47: {                  // inc r16（保留 CF，更新 ZF/SF/OF）
            const uint16_t old = R16(op & 7);
            const uint16_t nv = (uint16_t)(old + 1);
            W16(op & 7, nv);
            zf_ = nv == 0; sf_ = (nv & 0x8000) != 0; of_ = (old == 0x7FFF);
            break; }
        case 0x48: case 0x49: case 0x4A: case 0x4B:
        case 0x4C: case 0x4D: case 0x4E: case 0x4F: {                  // dec r16（保留 CF，更新 ZF/SF/OF）
            const uint16_t old = R16(op & 7);
            const uint16_t nv = (uint16_t)(old - 1);
            W16(op & 7, nv);
            zf_ = nv == 0; sf_ = (nv & 0x8000) != 0; of_ = (old == 0x8000);
            break; }
        case 0x50: case 0x51: case 0x52: case 0x53:
        case 0x54: case 0x55: case 0x56: case 0x57:                   // push r16
            r_[4] = (uint16_t)(r_[4] - 2);
            WrMem(ss_, r_[4], (uint8_t)R16(op & 7));
            WrMem(ss_, (uint16_t)(r_[4] + 1), (uint8_t)(R16(op & 7) >> 8));
            break;
        case 0x58: case 0x59: case 0x5A: case 0x5B:
        case 0x5C: case 0x5D: case 0x5E: case 0x5F: {                 // pop r16
            const uint16_t v = (uint16_t)(RdMem(ss_, r_[4]) | (RdMem(ss_, (uint16_t)(r_[4] + 1)) << 8));
            r_[4] = (uint16_t)(r_[4] + 2);
            W16(op & 7, v);
            break; }
        case 0x74: { const int8_t d = (int8_t)Fetch8(); if (zf_) ip_ = (uint16_t)(ip_ + d); break; }   // jz
        case 0x75: { const int8_t d = (int8_t)Fetch8(); if (!zf_) ip_ = (uint16_t)(ip_ + d); break; }  // jnz
        case 0x72: { const int8_t d = (int8_t)Fetch8(); if (cf_) ip_ = (uint16_t)(ip_ + d); break; }   // jb
        case 0x73: { const int8_t d = (int8_t)Fetch8(); if (!cf_) ip_ = (uint16_t)(ip_ + d); break; }  // jae
        case 0x7C: { const int8_t d = (int8_t)Fetch8(); if (sf_ != of_) ip_ = (uint16_t)(ip_ + d); break; }  // jl
        case 0x7E: { const int8_t d = (int8_t)Fetch8(); if (zf_ || sf_ != of_) ip_ = (uint16_t)(ip_ + d); break; } // jle
        case 0xEB: { const int8_t d = (int8_t)Fetch8(); ip_ = (uint16_t)(ip_ + d); break; }           // jmp rel8
        case 0xE9: { const int16_t d = (int16_t)Fetch16(); ip_ = (uint16_t)(ip_ + d); break; }         // jmp rel16
        case 0xE8: {                                                  // call rel16
            const int16_t d = (int16_t)Fetch16();
            r_[4] = (uint16_t)(r_[4] - 2);
            WrMem(ss_, r_[4], (uint8_t)ip_);
            WrMem(ss_, (uint16_t)(r_[4] + 1), (uint8_t)(ip_ >> 8));
            ip_ = (uint16_t)(ip_ + d);
            break; }
        case 0xC3: {                                                  // ret
            ip_ = (uint16_t)(RdMem(ss_, r_[4]) | (RdMem(ss_, (uint16_t)(r_[4] + 1)) << 8));
            r_[4] = (uint16_t)(r_[4] + 2);
            break; }
        case 0xCD: {                                                  // int imm8
            const uint8_t n = Fetch8();
            DoInt(n);
            break; }
        case 0xA0: { const uint16_t a = Fetch16(); Wb(0, RdMem(ds_, a)); break; }    // mov al, [disp16]
        case 0xA1: { const uint16_t a = Fetch16();
                     W16(0, (uint16_t)(RdMem(ds_, a) | (RdMem(ds_, (uint16_t)(a + 1)) << 8))); break; }
        case 0xA2: { const uint16_t a = Fetch16(); WrMem(ds_, a, Rb(0)); break; }    // mov [disp16], al
        case 0xA3: { const uint16_t a = Fetch16();
                     WrMem(ds_, a, (uint8_t)R16(0));
                     WrMem(ds_, (uint16_t)(a + 1), (uint8_t)(R16(0) >> 8)); break; }
        case 0x8D: {                                                  // lea r16, m
            const uint8_t m = Fetch8();
            int rf = 0; bool isReg = false; uint16_t a = 0;
            DecodeModRM(m, rf, isReg, a);
            W16(rf, a);
            break; }
        default:
            Bad("OPCODE", op);
            break;
        }
    }
}

// ★ 第 327 轮：MZ 头解析（纯函数，便于考卷逐字段断言）
bool DosCore::ParseMz(const uint8_t* data, size_t n, MzInfo* out, std::string* err)
{
    if (err) err->clear();
    if (!out) return false;
    *out = MzInfo();
    if (!data || n < 28) { if (err) *err = "文件太短（不足 MZ 头 28 字节）"; return false; }
    if (data[0] != 'M' || data[1] != 'Z') { if (err) *err = "不是 MZ 可执行文件"; return false; }

    auto rd16 = [&](size_t o) -> uint16_t { return (uint16_t)(data[o] | (data[o + 1] << 8)); };
    out->lastPageBytes = rd16(0x02);
    out->pages         = rd16(0x04);
    out->relocCount    = rd16(0x06);
    out->headerParas   = rd16(0x08);
    out->minAlloc      = rd16(0x0A);
    out->maxAlloc      = rd16(0x0C);
    out->ss            = rd16(0x0E);
    out->sp            = rd16(0x10);
    out->cs            = rd16(0x16);
    out->ip            = rd16(0x14);
    out->relocOff      = rd16(0x18);
    out->imageOff      = (uint32_t)out->headerParas * 16;
    out->imageSize     = MzImageSize(*out, n);

    if (out->headerParas == 0) { if (err) *err = "MZ 头非法：e_cparhdr=0"; return false; }
    if (out->imageOff > n) { if (err) *err = "MZ 头非法：镜像偏移超出文件"; return false; }
    if (out->imageSize == 0) { if (err) *err = "MZ 头非法：镜像长度为 0"; return false; }
    // 重定位表必须落在头部之内
    const uint32_t relocEnd = (uint32_t)out->relocOff + (uint32_t)out->relocCount * 4u;
    if (out->relocCount && (relocEnd > out->imageOff || relocEnd > n)) {
        if (err) *err = "MZ 头非法：重定位表越界";
        return false;
    }
    out->ok = true;
    return true;
}

uint32_t DosCore::MzImageSize(const MzInfo& mi, size_t fileSize)
{
    // 镜像字节数 = (页数-1)*512 + 最后一页字节（e_cblp=0 表示整页）
    if (mi.pages == 0) return 0;
    uint32_t sz = (uint32_t)(mi.pages - 1) * 512u + (mi.lastPageBytes ? mi.lastPageBytes : 512u);
    if (sz > (uint32_t)(fileSize > mi.imageOff ? fileSize - mi.imageOff : 0))
        sz = (uint32_t)(fileSize > mi.imageOff ? fileSize - mi.imageOff : 0);
    return sz;
}

bool DosCore::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 " + path; return false; }
    std::vector<uint8_t> bin;
    uint8_t buf[65536];
    size_t got = 0;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0) bin.insert(bin.end(), buf, buf + got);
    fclose(f);
    if (bin.empty()) { err = "空文件"; return false; }

    // ★ 第 327 轮：以 "MZ" 开头 ⇒ 走 .EXE 装载（否则按 .COM）
    if (bin.size() >= 2 && bin[0] == 'M' && bin[1] == 'Z') {
        MzInfo mi;
        std::string perr;
        if (!ParseMz(bin.data(), bin.size(), &mi, &perr)) { err = perr; return false; }
        Reset();
        const uint16_t loadSeg = 0x1000;
        const uint32_t loadBase = SegBase(loadSeg);
        if (loadBase + mi.imageSize > (1u << 20)) { err = "MZ 镜像过大（超出 1MB）"; return false; }
        memcpy(mem_ + loadBase, bin.data() + mi.imageOff, mi.imageSize);

        // 重定位：每个表项 = (偏移, 段)，把镜像里该处的 16 位字 += loadSeg
        for (uint16_t i = 0; i < mi.relocCount; i++) {
            const size_t o = (size_t)mi.relocOff + (size_t)i * 4;
            if (o + 4 > bin.size()) break;
            const uint16_t roff = (uint16_t)(bin[o] | (bin[o + 1] << 8));
            const uint16_t rseg = (uint16_t)(bin[o + 2] | (bin[o + 3] << 8));
            const uint32_t at = loadBase + (uint32_t)rseg * 16u + roff;
            if (at + 1 >= (1u << 20)) continue;
            const uint16_t v = (uint16_t)(mem_[at] | (mem_[at + 1] << 8));
            const uint16_t nv = (uint16_t)(v + loadSeg);
            mem_[at] = (uint8_t)(nv & 0xFF);
            mem_[at + 1] = (uint8_t)(nv >> 8);
        }

        cs_ = (uint16_t)(loadSeg + mi.cs);
        ip_ = mi.ip;
        ss_ = (uint16_t)(loadSeg + mi.ss);
        r_[4] = mi.sp;
        ds_ = es_ = (uint16_t)(loadSeg - 0x10);      // PSP 段
        mem_[SegBase(ds_) + 0x00] = 0xCD;            // PSP: int 20h
        mem_[SegBase(ds_) + 0x01] = 0x20;
        return true;
    }

    if (bin.size() > 0xFF00) { err = "COM 程序过大（>0xFF00）"; return false; }

    // .COM 约定：装载到 PSP 段 0x100，四个段寄存器都指向同一段；程序尾部放 '$' 便于调试
    Reset();
    const uint32_t base = SegBase(0x1000);
    memcpy(mem_ + base + 0x100, bin.data(), bin.size());
    mem_[base + 0x100 + bin.size()] = 0x00;
    cs_ = ds_ = es_ = ss_ = 0x1000;
    ip_ = 0x100;
    r_[4] = 0xFFFE;                       // SP
    mem_[base + 0x00] = 0xCD;             // PSP: int 20h（退出）
    mem_[base + 0x01] = 0x20;
    return true;
}

// ★ 第 404 轮：默认 VGA 调色板（0-15 标准 EGA 16 色，16-31 灰阶，32-255 蓝红绿渐变）。
//   真机的默认表来自 BIOS；这里给一张**近似但确定**的表，让 Mode 13h 至少能看出结构。
void DosCore::InitVgaPalette()
{
    static const u8 ega[16][3] = {
        {0,0,0},{0,0,42},{0,42,0},{0,42,42},{42,0,0},{42,0,42},{42,21,0},{42,42,42},
        {21,21,21},{21,21,63},{21,63,21},{21,63,63},{63,21,21},{63,21,63},{63,63,21},{63,63,63}};
    for (int i = 0; i < 256; i++) {
        if (i < 16) { vgaPal[i][0] = ega[i][0]; vgaPal[i][1] = ega[i][1]; vgaPal[i][2] = ega[i][2]; }
        else if (i < 32) { u8 v = (u8)((i - 16) * 63 / 15); vgaPal[i][0] = vgaPal[i][1] = vgaPal[i][2] = v; }
        else {
            const int k = i - 32;                 // 0..223
            vgaPal[i][0] = (u8)((k % 6) * 12);
            vgaPal[i][1] = (u8)(((k / 6) % 6) * 12);
            vgaPal[i][2] = (u8)(((k / 36) % 6) * 12);
        }
    }
    vgaPalInit = true;
}

// ★ 第 479 轮：INT 10h 滚窗。参数是**闭区间**（CH/CL 左上、DH/DL 右下），
//   lines=0 表示"清窗口"；down=true 是向下滚（AH=07h）。
//   注意：真机滚窗是**整行/整列搬移**，属性与字符一起走 —— 本项目只保存字符，属性统一 attr_。
void DosCore::ScrollWindow(int top, int left, int bottom, int right, int lines, bool down)
{
    if (top > bottom || left > right) return;
    if (top < 0) top = 0;
    if (left < 0) left = 0;
    if (bottom >= kRows) bottom = kRows - 1;
    if (right >= kCols) right = kCols - 1;
    const int hgt = bottom - top + 1;
    if (lines <= 0 || lines >= hgt) {                    // 清窗口
        for (int y = top; y <= bottom; y++)
            for (int x = left; x <= right; x++) text_[y * kCols + x] = ' ';
        return;
    }
    if (!down) {                                          // 向上滚：内容上移
        for (int y = top; y <= bottom - lines; y++)
            for (int x = left; x <= right; x++)
                text_[y * kCols + x] = text_[(y + lines) * kCols + x];
        for (int y = bottom - lines + 1; y <= bottom; y++)
            for (int x = left; x <= right; x++) text_[y * kCols + x] = ' ';
    } else {                                              // 向下滚：内容下移
        for (int y = bottom; y >= top + lines; y--)
            for (int x = left; x <= right; x++)
                text_[y * kCols + x] = text_[(y - lines) * kCols + x];
        for (int y = top; y < top + lines; y++)
            for (int x = left; x <= right; x++) text_[y * kCols + x] = ' ';
    }
}

void DosCore::Render()
{
    // ★ 第 404/1829 轮：Mode 13h —— 预建 256 色 RGB565 LUT，消除每帧 192,000 次 / 63 除法
    if (videoMode == 0x13) {
        if (!vgaPalInit) InitVgaPalette();
        u16 pal565[256];
        for (int i = 0; i < 256; i++) {
            const u8 r6 = vgaPal[i][0], g6 = vgaPal[i][1], b6 = vgaPal[i][2];
            pal565[i] = Rgb565((r6 * 255 + 31) / 63, (g6 * 255 + 31) / 63, (b6 * 255 + 31) / 63);
        }
        fb_.resize((size_t)320 * 200);
        const u8* const src = mem_ + 0xA0000;
        u16* const dst = fb_.data();
        for (size_t k = 0; k < 320u * 200u; k++) {
            dst[k] = pal565[src[k]];
        }
        return;
    }
    const uint16_t fg = Rgb565(220, 220, 220);
    const uint16_t bg = Rgb565(8, 12, 24);
    fb_.assign((size_t)ScreenWidth() * ScreenHeight(), bg);
    for (int row = 0; row < kRows; row++) {
        for (int col = 0; col < kCols; col++) {
            const uint8_t ch = (uint8_t)text_[row * kCols + col];
            if (ch == ' ' || ch == 0) continue;
            uint8_t g[5];
            int c = ch;
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c >= 0x20 && c <= 0x5A) {
                for (int i = 0; i < 5; i++) g[i] = kFont5x7[c - 0x20][i];
            } else {
                g[0] = 0x7F; g[1] = 0x41; g[2] = 0x41; g[3] = 0x41; g[4] = 0x7F;
            }
            const int px0 = col * kCellW + 1;
            const int py0 = row * kCellH + 2;
            for (int cx = 0; cx < 5; cx++) {
                for (int cy = 0; cy < 7; cy++) {
                    if (!(g[cx] & (1u << cy))) continue;
                    for (int sy = 0; sy < 2; sy++) {
                        for (int sx = 0; sx < 2; sx++) {
                            const int px = px0 + cx * 2 + sx;
                            const int py = py0 + cy * 2 + sy;
                            if (px >= 0 && px < ScreenWidth() && py >= 0 && py < ScreenHeight())
                                fb_[(size_t)py * ScreenWidth() + px] = fg;
                        }
                    }
                }
            }
        }
    }
}

void DosCore::RunFrame()
{
    RunSteps(2000000);        // 一帧最多 200 万条（8086 程序通常几条就 int 21h）
    Render();
    // R1247: 扬声器按本帧 CPU 周期推进（4.77MHz / 60fps ≈ 79500 周期/帧）
    SpkAdvance(79500);
}

bool DosCore::SaveState(std::vector<u8>& out)
{
    out.clear();
    auto put16 = [&](uint16_t v) { out.push_back((u8)v); out.push_back((u8)(v >> 8)); };
    out.push_back('D'); out.push_back('O'); out.push_back('S'); out.push_back('1');
    for (int i = 0; i < 8; i++) put16(r_[i]);
    put16(cs_); put16(ds_); put16(es_); put16(ss_); put16(ip_); put16(FlagF());
    out.push_back((u8)curX_); out.push_back((u8)curY_);
    out.insert(out.end(), text_, text_ + sizeof(text_));
    out.insert(out.end(), mem_, mem_ + sizeof(mem_));
    return true;
}

bool DosCore::LoadState(const std::vector<u8>& in)
{
    if (in.size() < 4 + 8 * 2 + 12 + 2 + sizeof(text_) + sizeof(mem_)) return false;
    if (!(in[0] == 'D' && in[1] == 'O' && in[2] == 'S' && in[3] == '1')) return false;
    size_t p = 4;
    auto get16 = [&]() -> uint16_t {
        const uint16_t v = (uint16_t)(in[p] | (in[p + 1] << 8));
        p += 2;
        return v;
    };
    for (int i = 0; i < 8; i++) r_[i] = get16();
    cs_ = get16(); ds_ = get16(); es_ = get16(); ss_ = get16(); ip_ = get16(); flags_ = get16();
    cf_ = (flags_ & 0x0001u) != 0;
    zf_ = (flags_ & 0x0040u) != 0;
    sf_ = (flags_ & 0x0080u) != 0;
    of_ = (flags_ & 0x0800u) != 0;
    curX_ = in[p++]; if (curX_ >= kCols) curX_ = kCols - 1;
    curY_ = in[p++]; if (curY_ >= kRows) curY_ = kRows - 1;
    memcpy(text_, in.data() + p, sizeof(text_));
    p += sizeof(text_);
    memcpy(mem_, in.data() + p, sizeof(mem_));
    output_.clear();
    return true;
}

void DosCore::SetReg(const char* name, uint16_t v)
{
    static const char* names[8] = { "ax", "cx", "dx", "bx", "sp", "bp", "si", "di" };
    for (int i = 0; i < 8; i++) if (!strcmp(name, names[i])) { r_[i] = v; return; }
    if (!strcmp(name, "cs")) cs_ = v;
    else if (!strcmp(name, "ds")) ds_ = v;
    else if (!strcmp(name, "es")) es_ = v;
    else if (!strcmp(name, "ss")) ss_ = v;
    else if (!strcmp(name, "ip")) ip_ = v;
}

uint16_t DosCore::Reg(const char* name) const
{
    static const char* names[8] = { "ax", "cx", "dx", "bx", "sp", "bp", "si", "di" };
    for (int i = 0; i < 8; i++) if (!strcmp(name, names[i])) return r_[i];
    if (!strcmp(name, "cs")) return cs_;
    if (!strcmp(name, "ds")) return ds_;
    if (!strcmp(name, "es")) return es_;
    if (!strcmp(name, "ss")) return ss_;
    if (!strcmp(name, "ip")) return ip_;
    return 0;
}
