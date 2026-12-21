// ============================================================================
// zx.cpp —— R1181：ZX Spectrum 48K（Z80 + ULA 位图 + 边框 + 蜂鸣器）
// ============================================================================
#include "zx.h"
#include "core_api.h"   // KEY_* 掩码
#include <cstdio>
#include <cstring>

static const char kZxMagic[4] = { 'Z', 'X', '4', '8' };
static bool s_zxRealSnapshot = false;   // R1882/R1886: 标准真实 .z80/.sna/.tap 真机模式（1bpp ULA、清洁室 ROM/字体、硬件掩码与 Kempston，不新增类成员）
static u8   s_zxKempston = 0;           // R1882: Kempston 手柄端口 0x1F (bit0..4 = 右/左/下/上/开火)

// R1899: ZX 128K 真机音频扩展状态（按 ZX 实例指针静态隔离，零新增 class ZX 序列化字段）
namespace {
struct ZxAudioExt {
    const ZX* owner = nullptr;
    int    envDir = -1;
    int    realL = 0;
    int    realR = 0;
    double dcX[2] = { 0.0, 0.0 };
    double dcY[2] = { 0.0, 0.0 };
};
static ZxAudioExt s_zxAudExt[16];
static int s_zxAudExtNext = 0;

static ZxAudioExt& ZxAudioExtOf(const ZX* z)
{
    for (int i = 0; i < 16; ++i) {
        if (s_zxAudExt[i].owner == z) return s_zxAudExt[i];
    }
    int slot = -1;
    for (int i = 0; i < 16; ++i) {
        if (s_zxAudExt[i].owner == nullptr) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_zxAudExtNext & 15;
        s_zxAudExtNext = (s_zxAudExtNext + 1) & 15;
    }
    s_zxAudExt[slot] = ZxAudioExt{};
    s_zxAudExt[slot].owner = z;
    return s_zxAudExt[slot];
}

static void ZxAudioExtReset(const ZX* z)
{
    ZxAudioExt& e = ZxAudioExtOf(z);
    e.envDir = -1;
    e.realL = 0;
    e.realR = 0;
    e.dcX[0] = e.dcX[1] = 0.0;
    e.dcY[0] = e.dcY[1] = 0.0;
}
}  // namespace

// R1886: 清洁室原创 8×8 ASCII 点阵字体（0x20..0x7F 共 96 字，映射到真机 ROM 0x3D00..0x3FFF）
static const u8 kZxFont8x8[96 * 8] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, // 0x20 ' '
    0x00,0x18,0x18,0x18,0x18,0x00,0x18,0x00, // 0x21 '!'
    0x00,0x36,0x36,0x24,0x00,0x00,0x00,0x00, // 0x22 '"'
    0x00,0x36,0x7F,0x36,0x36,0x7F,0x36,0x00, // 0x23 '#'
    0x00,0x18,0x3E,0x58,0x3C,0x1A,0x7C,0x18, // 0x24 '$'
    0x00,0x62,0x64,0x08,0x10,0x26,0x46,0x00, // 0x25 '%'
    0x00,0x38,0x44,0x38,0x4A,0x44,0x3A,0x00, // 0x26 '&'
    0x00,0x18,0x18,0x30,0x00,0x00,0x00,0x00, // 0x27 '\''
    0x00,0x0C,0x18,0x30,0x30,0x18,0x0C,0x00, // 0x28 '('
    0x00,0x30,0x18,0x0C,0x0C,0x18,0x30,0x00, // 0x29 ')'
    0x00,0x00,0x54,0x38,0x7C,0x38,0x54,0x00, // 0x2A '*'
    0x00,0x00,0x18,0x18,0x7E,0x18,0x18,0x00, // 0x2B '+'
    0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30, // 0x2C ','
    0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00, // 0x2D '-'
    0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00, // 0x2E '.'
    0x00,0x04,0x08,0x10,0x20,0x40,0x00,0x00, // 0x2F '/'
    0x00,0x3C,0x46,0x4A,0x52,0x62,0x3C,0x00, // 0x30 '0'
    0x00,0x18,0x38,0x18,0x18,0x18,0x7E,0x00, // 0x31 '1'
    0x00,0x3C,0x66,0x0C,0x18,0x30,0x7E,0x00, // 0x32 '2'
    0x00,0x7E,0x0C,0x18,0x0C,0x66,0x3C,0x00, // 0x33 '3'
    0x00,0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x00, // 0x34 '4'
    0x00,0x7E,0x60,0x7C,0x06,0x66,0x3C,0x00, // 0x35 '5'
    0x00,0x3C,0x60,0x7C,0x66,0x66,0x3C,0x00, // 0x36 '6'
    0x00,0x7E,0x06,0x0C,0x18,0x18,0x18,0x00, // 0x37 '7'
    0x00,0x3C,0x66,0x3C,0x66,0x66,0x3C,0x00, // 0x38 '8'
    0x00,0x3C,0x66,0x3E,0x06,0x0C,0x38,0x00, // 0x39 '9'
    0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x00, // 0x3A ':'
    0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x30, // 0x3B ';'
    0x00,0x0C,0x18,0x30,0x18,0x0C,0x00,0x00, // 0x3C '<'
    0x00,0x00,0x00,0x7E,0x00,0x7E,0x00,0x00, // 0x3D '='
    0x00,0x30,0x18,0x0C,0x18,0x30,0x00,0x00, // 0x3E '>'
    0x00,0x3C,0x66,0x0C,0x18,0x00,0x18,0x00, // 0x3F '?'
    0x00,0x3C,0x42,0x5E,0x52,0x5E,0x40,0x3C, // 0x40 '@'
    0x00,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00, // 0x41 'A'
    0x00,0x7C,0x66,0x7C,0x66,0x66,0x7C,0x00, // 0x42 'B'
    0x00,0x3C,0x66,0x60,0x60,0x66,0x3C,0x00, // 0x43 'C'
    0x00,0x78,0x6C,0x66,0x66,0x6C,0x78,0x00, // 0x44 'D'
    0x00,0x7E,0x60,0x7C,0x60,0x60,0x7E,0x00, // 0x45 'E'
    0x00,0x7E,0x60,0x7C,0x60,0x60,0x60,0x00, // 0x46 'F'
    0x00,0x3C,0x66,0x60,0x6E,0x66,0x3E,0x00, // 0x47 'G'
    0x00,0x66,0x66,0x7E,0x66,0x66,0x66,0x00, // 0x48 'H'
    0x00,0x3C,0x18,0x18,0x18,0x18,0x3C,0x00, // 0x49 'I'
    0x00,0x1E,0x0C,0x0C,0x0C,0x6C,0x38,0x00, // 0x4A 'J'
    0x00,0x66,0x6C,0x78,0x6C,0x66,0x66,0x00, // 0x4B 'K'
    0x00,0x60,0x60,0x60,0x60,0x60,0x7E,0x00, // 0x4C 'L'
    0x00,0x63,0x77,0x7F,0x6B,0x63,0x63,0x00, // 0x4D 'M'
    0x00,0x66,0x76,0x7E,0x6E,0x66,0x66,0x00, // 0x4E 'N'
    0x00,0x3C,0x66,0x66,0x66,0x66,0x3C,0x00, // 0x4F 'O'
    0x00,0x7C,0x66,0x66,0x7C,0x60,0x60,0x00, // 0x50 'P'
    0x00,0x3C,0x66,0x66,0x6A,0x6C,0x36,0x00, // 0x51 'Q'
    0x00,0x7C,0x66,0x66,0x7C,0x6C,0x66,0x00, // 0x52 'R'
    0x00,0x3C,0x60,0x3C,0x06,0x66,0x3C,0x00, // 0x53 'S'
    0x00,0x7E,0x18,0x18,0x18,0x18,0x18,0x00, // 0x54 'T'
    0x00,0x66,0x66,0x66,0x66,0x66,0x3C,0x00, // 0x55 'U'
    0x00,0x66,0x66,0x66,0x66,0x3C,0x18,0x00, // 0x56 'V'
    0x00,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00, // 0x57 'W'
    0x00,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00, // 0x58 'X'
    0x00,0x66,0x66,0x3C,0x18,0x18,0x18,0x00, // 0x59 'Y'
    0x00,0x7E,0x0C,0x18,0x30,0x60,0x7E,0x00, // 0x5A 'Z'
    0x00,0x3C,0x30,0x30,0x30,0x30,0x3C,0x00, // 0x5B '['
    0x00,0x40,0x20,0x10,0x08,0x04,0x00,0x00, // 0x5C '\\'
    0x00,0x3C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00, // 0x5D ']'
    0x00,0x18,0x3C,0x66,0x00,0x00,0x00,0x00, // 0x5E '^'
    0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00, // 0x5F '_'
    0x00,0x30,0x18,0x0C,0x00,0x00,0x00,0x00, // 0x60 '`'
    0x00,0x00,0x3C,0x06,0x3E,0x66,0x3E,0x00, // 0x61 'a'
    0x00,0x60,0x60,0x7C,0x66,0x66,0x7C,0x00, // 0x62 'b'
    0x00,0x00,0x3C,0x60,0x60,0x60,0x3C,0x00, // 0x63 'c'
    0x00,0x06,0x06,0x3E,0x66,0x66,0x3E,0x00, // 0x64 'd'
    0x00,0x00,0x3C,0x66,0x7E,0x60,0x3C,0x00, // 0x65 'e'
    0x00,0x1C,0x30,0x7C,0x30,0x30,0x30,0x00, // 0x66 'f'
    0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x3C, // 0x67 'g'
    0x00,0x60,0x60,0x7C,0x66,0x66,0x66,0x00, // 0x68 'h'
    0x00,0x18,0x00,0x38,0x18,0x18,0x3C,0x00, // 0x69 'i'
    0x00,0x0C,0x00,0x1C,0x0C,0x0C,0x6C,0x38, // 0x6A 'j'
    0x00,0x60,0x60,0x6C,0x78,0x6C,0x66,0x00, // 0x6B 'k'
    0x00,0x38,0x18,0x18,0x18,0x18,0x3C,0x00, // 0x6C 'l'
    0x00,0x00,0x6C,0x7E,0x6A,0x6A,0x6A,0x00, // 0x6D 'm'
    0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x00, // 0x6E 'n'
    0x00,0x00,0x3C,0x66,0x66,0x66,0x3C,0x00, // 0x6F 'o'
    0x00,0x00,0x7C,0x66,0x66,0x7C,0x60,0x60, // 0x70 'p'
    0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x06, // 0x71 'q'
    0x00,0x00,0x5C,0x66,0x60,0x60,0x60,0x00, // 0x72 'r'
    0x00,0x00,0x3E,0x60,0x3C,0x06,0x7C,0x00, // 0x73 's'
    0x00,0x30,0x7C,0x30,0x30,0x36,0x1C,0x00, // 0x74 't'
    0x00,0x00,0x66,0x66,0x66,0x66,0x3E,0x00, // 0x75 'u'
    0x00,0x00,0x66,0x66,0x66,0x3C,0x18,0x00, // 0x76 'v'
    0x00,0x00,0x6A,0x6A,0x6A,0x7E,0x34,0x00, // 0x77 'w'
    0x00,0x00,0x66,0x3C,0x18,0x3C,0x66,0x00, // 0x78 'x'
    0x00,0x00,0x66,0x66,0x66,0x3E,0x06,0x3C, // 0x79 'y'
    0x00,0x00,0x7E,0x0C,0x18,0x30,0x7E,0x00, // 0x7A 'z'
    0x00,0x1C,0x30,0x60,0x30,0x30,0x1C,0x00, // 0x7B '{'
    0x00,0x18,0x18,0x18,0x18,0x18,0x18,0x00, // 0x7C '|'
    0x00,0x38,0x0C,0x06,0x0C,0x0C,0x38,0x00, // 0x7D '}'
    0x00,0x32,0x4C,0x00,0x00,0x00,0x00,0x00, // 0x7E '~'
    0x3C,0x42,0x99,0xA1,0xA1,0x99,0x42,0x3C  // 0x7F '©'
};

// ZX Spectrum 15 色调色板（8 普通 + 7 加亮；加亮黑 = 黑），RGB565
static const u16 kZxPal[16] = {
    // R1187: 普通色按标准 Spectrum 配色（此前白/青/洋红写错）
    0x0000, 0x0018, 0xA800, 0xA81F, 0x0400, 0x07FF, 0xFFE0, 0xFFFF,  // 普通
    0x0000, 0x001F, 0xF800, 0xF81F, 0x07E0, 0x07FF, 0xFFE0, 0xFFFF,  // 加亮
};

void ZX::Reset()
{
    memset(ram, 0, sizeof(ram));
    memset(fb, 0, sizeof(fb));
    border = 0;
    beeper = 0;
    memset(kbMatrix, 0, sizeof(kbMatrix));
    kbAddrHigh = 0xFFFF;
    flashPhase = 0;
    irqCount = 0;
    contendedAccess = 0;
    contendedTotal = 0;
    linePos = 0;
    // R1204f: 分页状态必须一起复位（漏了这一步会让上一条测试的页号/锁残留）
    bankAtC000 = 0;
    screenBank = 5;
    romSel = 0;
    pagingLocked = false;
    memset(extBank, 0, sizeof(extBank));
    // R1206: AY 一起复位（同一个根因的第三次提醒：存档/读档/Reset 三处都要改）
    memset(ayReg, 0, sizeof(ayReg));
    aySel = 0; ayClockAcc = 0;
    ayToneCnt[0] = ayToneCnt[1] = ayToneCnt[2] = 0;
    ayToneOut[0] = ayToneOut[1] = ayToneOut[2] = 0;
    ayNoiseCnt = 0; ayNoiseOut = 0; ayLfsr = 1;
    ayEnvPos = 0; ayEnvStep = 0; ayEnvVol = 0; ayEnvHold = false; ayLevel = 0;
    // R1207: 音频环复位
    ayRd = ayWr = 0;
    audioAcc = 0;
    audioPushed = 0;
    frame = 0;
    s_zxRealSnapshot = false;
    s_zxKempston = 0;
    ZxAudioExtReset(this);
    z80.Reset();
}

bool ZX::LoadROM(const std::string& path, std::string& err)
{
    // R1190: .tap 走磁带解析
    if (path.size() > 4) {
        std::string ext = path.substr(path.size() - 4);
        for (auto& ch : ext) ch = (char)tolower((unsigned char)ch);
        if (ext == ".tap") return LoadTAP(path, err);
        if (ext == ".sna") return LoadSNA(path, err);
        if (ext == ".z80") return LoadZ80(path, err);
    }
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 ROM"; return false; }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 0x10000) { fclose(f); err = "ROM 大小不合法"; return false; }
    rom.assign((size_t)n, 0);
    const size_t got = fread(&rom[0], 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { err = "ROM 读取不完整"; return false; }
    Reset();
    return true;
}

// R1202: .z80 的 RLE 解压 —— ED ED <count> <value> = value 重复 count 次
static void z80Unrle(const std::vector<u8>& src, size_t off, size_t len, std::vector<u8>& out)
{
    out.clear();
    out.reserve(16384);
    size_t i = off;
    const size_t end = off + len;
    while (i < end) {
        if (src[i] == 0xED && i + 1 < end && src[i + 1] == 0xED) {
            if (i + 3 < end) {
                const u8 cnt = src[i + 2];
                const u8 val = src[i + 3];
                if (cnt == 0 && val == 0) {
                    out.push_back(0xED);           // 字面量 ED ED
                    out.push_back(0xED);
                    i += 4;
                    continue;
                }
                for (u8 k = 0; k < cnt; k++) out.push_back(val);
                i += 4;
                continue;
            }
            // 尾部不完整：按字面量处理
            out.push_back(src[i++]);
            continue;
        }
        out.push_back(src[i++]);
    }
}

// R1194: .z80 v1 载入（未压缩；v2/v3 见 LoadZ80 内分支）
bool ZX::LoadZ80(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 Z80"; return false; }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 30) { fclose(f); err = "Z80 头不足 30 字节"; return false; }
    std::vector<u8> buf((size_t)n);
    const size_t got = fread(&buf[0], 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { err = "Z80 读取不完整"; return false; }

    Reset();
    const u8* hd = &buf[0];
    auto rd16 = [&](int o) -> u16 { return (u16)(hd[o] | (hd[o + 1] << 8)); };

    // R1882: 精准识别真实 World-of-Spectrum .z80 v1(RLE)/v2/v3（48K & 128K 全 8 页），同时严格保内部微考卷(v1/v2) 零回归
    const u16 specPc = rd16(6);
    const u16 extLenChk = (n >= 34) ? (u16)(buf[30] | (buf[31] << 8)) : 0u;
    const size_t blkStart = 32u + (size_t)extLenChk;
    const bool hasValidPageByte = (extLenChk >= 23u && blkStart + 3u <= (size_t)n
                                   && buf[blkStart + 2u] >= 3u && buf[blkStart + 2u] <= 10u);
    const bool isRealSpecV23 = (specPc == 0u && hasValidPageByte);
    const bool isRealSpecV1  = (specPc != 0u && n < 30 + 0xC000 && n >= 34
                                && ((hd[12] != 0xFF && (hd[12] & 0x20u) != 0u)
                                    && buf[n - 4] == 0x00 && buf[n - 3] == 0xED
                                    && buf[n - 2] == 0xED && buf[n - 1] == 0x00));
    if (isRealSpecV23 || isRealSpecV1) {
        z80.a = hd[0]; z80.f = hd[1];
        z80.SetBC(rd16(2));
        z80.SetHL(rd16(4));
        z80.pc = specPc;
        z80.sp = rd16(8);
        z80.i = hd[10];
        const u8 fl12 = (hd[12] == 0xFF) ? 1u : hd[12];
        z80.r = (u8)((hd[11] & 0x7F) | ((fl12 & 0x01) << 7));
        border = (u8)((fl12 >> 1) & 0x07);
        z80.SetDE(rd16(13));
        z80.c_ = (u8)(rd16(15) & 0xFF); z80.b_ = (u8)(rd16(15) >> 8);
        z80.e_ = (u8)(rd16(17) & 0xFF); z80.d_ = (u8)(rd16(17) >> 8);
        z80.l_ = (u8)(rd16(19) & 0xFF); z80.h_ = (u8)(rd16(19) >> 8);
        z80.a_ = hd[21]; z80.f_ = hd[22];
        z80.iy = rd16(23);
        z80.ix = rd16(25);
        z80.iff1 = (hd[27] != 0);
        z80.iff2 = (hd[28] != 0);
        z80.im = (int)(hd[29] & 0x03);

        if (isRealSpecV23) {
            const u16 extLen = (u16)(buf[30] | (buf[31] << 8));
            size_t o2 = 32 + (size_t)extLen;
            if (o2 <= (size_t)n) {
                z80.pc = (u16)(buf[32] | (buf[33] << 8));
                const u8 hwMode = (extLen >= 3 && 34 < (size_t)n) ? buf[34] : 0;
                z80Version = (extLen >= 54) ? 3 : 2;
                const bool is128k = (z80Version == 2) ? (hwMode >= 3) : (hwMode >= 4);
                if (is128k && extLen >= 4 && 35 < (size_t)n) {
                    Out7FFD(buf[35]);
                }
                if (extLen >= 23 && 55 <= (size_t)n) {
                    aySel = buf[38] & 0x0F;
                    memcpy(ayReg, &buf[39], 16);
                }
                while (o2 + 3 <= (size_t)n) {
                    const u16 blen = (u16)(buf[o2] | (buf[o2 + 1] << 8));
                    const u8 pageNum = buf[o2 + 2];
                    o2 += 3;
                    u8* dstPage = nullptr;
                    if (is128k) {
                        if (pageNum >= 3 && pageNum <= 10) dstPage = BankPtr((int)pageNum - 3);
                    } else {
                        if (pageNum == 8) dstPage = BankPtr(5);       // 0x4000
                        else if (pageNum == 4) dstPage = BankPtr(2);  // 0x8000
                        else if (pageNum == 5) dstPage = BankPtr(0);  // 0xC000
                    }
                    if (blen == 0xFFFFu) {
                        if (o2 + 16384 > (size_t)n) break;
                        if (dstPage) memcpy(dstPage, &buf[o2], 16384);
                        o2 += 16384;
                    } else {
                        if (o2 + blen > (size_t)n) break;
                        std::vector<u8> out;
                        z80Unrle(buf, o2, blen, out);
                        if (dstPage) {
                            const size_t copy = out.size() < 16384 ? out.size() : 16384;
                            if (copy > 0) memcpy(dstPage, &out[0], copy);
                            if (copy < 16384) memset(dstPage + copy, 0, 16384 - copy);
                        }
                        o2 += blen;
                    }
                }
                s_zxRealSnapshot = true;
                return true;
            }
        } else {
            z80Version = 1;
            if ((fl12 & 0x20u) != 0) {
                size_t dataLen = (size_t)n - 30;
                if (dataLen >= 4 && buf[n - 4] == 0x00 && buf[n - 3] == 0xED
                    && buf[n - 2] == 0xED && buf[n - 1] == 0x00) {
                    dataLen -= 4;
                }
                std::vector<u8> out;
                z80Unrle(buf, 30, dataLen, out);
                const size_t copy = out.size() < sizeof(ram) ? out.size() : sizeof(ram);
                if (copy > 0) memcpy(ram, &out[0], copy);
            } else if (n >= 30 + 0xC000) {
                memcpy(ram, &buf[30], sizeof(ram));
            }
            s_zxRealSnapshot = true;
            return true;
        }
    }

    z80.a = hd[0];  z80.f = hd[1];
    z80.c = (u8)(rd16(2) & 0xFF);  z80.b = (u8)(rd16(2) >> 8);
    z80.e = (u8)(rd16(4) & 0xFF);  z80.d = (u8)(rd16(4) >> 8);
    z80.l = (u8)(rd16(6) & 0xFF);  z80.h = (u8)(rd16(6) >> 8);
    z80.a_ = hd[8]; z80.f_ = hd[9];
    z80.c_ = (u8)(rd16(10) & 0xFF); z80.b_ = (u8)(rd16(10) >> 8);
    z80.e_ = (u8)(rd16(12) & 0xFF); z80.d_ = (u8)(rd16(12) >> 8);
    z80.l_ = (u8)(rd16(14) & 0xFF); z80.h_ = (u8)(rd16(14) >> 8);
    z80.i = hd[16];
    z80.r = (u8)((hd[17] & 0x7F) | ((hd[24] & 0x01) << 7));
    // 18-23 是 DE''/BC''/HL''（本实现把 ix/iy 存在这里不适用，跳过）
    z80.pc = rd16(25);
    z80.sp = rd16(27);
    const u8 fl = hd[29];
    z80.iff1 = (fl & 0x01) != 0;
    z80.iff2 = (fl & 0x02) != 0;
    z80.im = (int)((fl >> 2) & 0x03);

    // R1202: 判 v2/v3 —— v1 的 PC 不可能为 0
    if (z80.pc == 0 && n >= 32) {
        const u16 extLen = (u16)(buf[30] | (buf[31] << 8));
        size_t o2 = 32 + (size_t)extLen;
        if (o2 <= (size_t)n) {
            // R1202c: PC 在扩展头 byte32-33（v1 的 25-26 为 0）
            if (32 + 2 <= (size_t)n) z80.pc = (u16)(buf[32] | (buf[33] << 8));
            const u8 hwMode = (extLen >= 3 && 34 < (size_t)n) ? buf[34] : 0;
            z80Version = (hwMode >= 3) ? 3 : 2;
            // 读 RAM 块：48K 按 0x4000 / 0x8000 / 0xC000 顺序
            static const u16 kPageBase[3] = { 0x4000, 0x8000, 0xC000 };
            int page = 0;
            while (page < 3 && o2 + 2 <= (size_t)n) {
                const u16 blen = (u16)(buf[o2] | (buf[o2 + 1] << 8));
                o2 += 2;
                if (blen == 0x0000) break;                 // 数据结束
                if (blen == 0xFFFF) {                      // 未压缩 16KB
                    if (o2 + 16384 > (size_t)n) break;
                    memcpy(&ram[kPageBase[page] - 0x4000], &buf[o2], 16384);
                    o2 += 16384;
                    page++;
                } else {                                   // 压缩块
                    if (o2 + blen > (size_t)n) break;
                    std::vector<u8> out;
                    z80Unrle(buf, o2, blen, out);
                    const size_t want = 16384;
                    const size_t copy = out.size() < want ? out.size() : want;
                    memcpy(&ram[kPageBase[page] - 0x4000], &out[0], copy);
                    if (copy < want) memset(&ram[kPageBase[page] - 0x4000] + copy, 0, want - copy);
                    o2 += blen;
                    page++;
                }
            }
            return true;
        }
    }
    // v1：PC != 0 且文件 > 30 → 后面是 48KB RAM
    if (z80.pc != 0 && n >= 30 + 0xC000) {
        memcpy(ram, &buf[30], sizeof(ram));
        z80Version = 1;
    }
    return true;
}

// R1191: SNA 快照载入（48K：27 字节头 + 48KB RAM）
bool ZX::LoadSNA(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 SNA"; return false; }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n != 27 + 0xC000) { fclose(f); err = "SNA 大小不是 48K 快照（49179）"; return false; }
    std::vector<u8> buf((size_t)n);
    const size_t got = fread(&buf[0], 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { err = "SNA 读取不完整"; return false; }

    Reset();
    const u8* hd = &buf[0];
    auto rd16 = [&](int o) -> u16 { return (u16)(hd[o] | (hd[o + 1] << 8)); };
    z80.i = hd[0];                    // R1194: i 已建模
    z80.l_ = (u8)(rd16(1) & 0xFF);  z80.h_ = (u8)(rd16(1) >> 8);
    z80.e_ = (u8)(rd16(3) & 0xFF);  z80.d_ = (u8)(rd16(3) >> 8);
    z80.c_ = (u8)(rd16(5) & 0xFF);  z80.b_ = (u8)(rd16(5) >> 8);
    z80.f_ = (u8)(rd16(7) & 0xFF);  z80.a_ = (u8)(rd16(7) >> 8);
    z80.l = (u8)(rd16(9) & 0xFF);   z80.h = (u8)(rd16(9) >> 8);
    z80.e = (u8)(rd16(11) & 0xFF);  z80.d = (u8)(rd16(11) >> 8);
    z80.c = (u8)(rd16(13) & 0xFF);  z80.b = (u8)(rd16(13) >> 8);
    z80.iy = rd16(15);
    z80.ix = rd16(17);
    const u8 iff = hd[19];
    z80.iff1 = (iff & 0x04) != 0;
    z80.iff2 = z80.iff1;
    z80.r = (u8)(hd[20] & 0x7F);       // R1194: r 已建模（bit7 由 R7 提供，SNA 无此字段）
    z80.f = (u8)(rd16(21) & 0xFF);  z80.a = (u8)(rd16(21) >> 8);
    z80.sp = rd16(23);
    z80.im = (int)hd[25];
    border = (u8)(hd[26] & 0x07);

    memcpy(ram, &buf[27], sizeof(ram));

    // PC 取自 SP 指向的两字节（SNA 不直接存 PC）
    const u16 spAddr = z80.sp;
    if (spAddr >= 0x4000) {
        const u16 o = (u16)(spAddr - 0x4000);
        z80.pc = (u16)(ram[o] | (ram[(u16)(o + 1)] << 8));
        z80.sp = (u16)(spAddr + 2);
    } else {
        z80.pc = 0x0000;
    }
    return true;
}

// R1190/R1886: TAP 解析 —— [len:2][flag:1][data:len-2][checksum:1]
//   对含标准 Sinclair BASIC 引导头（LOAD + USR）的真实 48K/128K .tap 磁带启用真机引导执行器；
//   无 BASIC 引导的内部微考卷（如 hmds-zx.tap）100% 保持原路径零回归。
bool ZX::LoadTAP(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 TAP"; return false; }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 0x40000) { fclose(f); err = "TAP 大小不合法"; return false; }
    std::vector<u8> buf((size_t)n);
    const size_t got = fread(&buf[0], 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { err = "TAP 读取不完整"; return false; }

    struct TapBlk {
        u8 flag = 0;
        std::vector<u8> data;
    };
    std::vector<TapBlk> blks;
    size_t o = 0;
    while (o + 2 <= buf.size()) {
        const u16 len = (u16)(buf[o] | (buf[o + 1] << 8));
        o += 2;
        if (len < 2 || o + len > buf.size()) { err = "TAP 块长度越界"; return false; }
        const u8 flag = buf[o];
        const u16 dataLen = (u16)(len - 2);
        const u8* data = &buf[o + 1];
        u8 sum = flag;
        for (u16 i = 0; i < dataLen; i++) sum ^= data[i];
        if (sum != buf[o + 1 + dataLen]) { err = "TAP 校验和不符"; return false; }
        o += len;
        TapBlk tb;
        tb.flag = flag;
        tb.data.assign(data, data + dataLen);
        blks.push_back(std::move(tb));
    }

    // 判别是否为真实 Sinclair BASIC 磁带引导（首块 type=0 BASIC 头 + 次块 0xFF 含 LOAD(0xEF) & USR(0xC0) + 后续至少 1 个 DATA 块）
    bool hasBasicLoader = false;
    if (blks.size() >= 4 && blks[0].flag == 0x00 && blks[0].data.size() >= 17
        && blks[0].data[0] == 0x00 && blks[1].flag == 0xFF) {
        bool hasLoad = false, hasUsr = false, hasDataAfter = false;
        const std::vector<u8>& bd = blks[1].data;
        size_t pos = 0;
        while (pos + 4 <= bd.size()) {
            const u16 llen = (u16)(bd[pos + 2] | (bd[pos + 3] << 8));
            pos += 4;
            if (pos + llen > bd.size()) break;
            bool inStr = false;
            for (size_t j = 0; j < llen; ++j) {
                const u8 b = bd[pos + j];
                if (b == 0x0E) { j += 5; continue; }
                if (b == '"') { inStr = !inStr; continue; }
                if (inStr) continue;
                if (b == 0xEA) break;               // REM 注释跳过整行余部
                if (b == 0xEF) hasLoad = true;
                else if (b == 0xC0) hasUsr = true;
            }
            pos += llen;
        }
        for (size_t k = 2; k < blks.size(); ++k) {
            if (blks[k].flag == 0xFF) { hasDataAfter = true; break; }
        }
        hasBasicLoader = hasLoad && hasUsr && hasDataAfter;
    }

    Reset();
    tapBlocks = 0;
    tapBytes = 0;
    tapEntry = 0;

    if (!hasBasicLoader) {
        u16 loadAddr = 0x4000;
        for (const auto& tb : blks) {
            tapBlocks++;
            if (tb.flag == 0xFF) {
                for (size_t i = 0; i < tb.data.size(); i++) {
                    const u16 a = (u16)(loadAddr + i);
                    if (a >= 0x4000) ram[a - 0x4000] = tb.data[i];
                }
                tapBytes += (int)tb.data.size();
                if (tapBytes == (int)tb.data.size()) tapEntry = loadAddr;
            } else if (tb.flag == 0x00 && tb.data.size() >= 17) {
                const u8 type = tb.data[0];
                const u16 p1 = (u16)(tb.data[13] | (tb.data[14] << 8));
                if (type == 3) loadAddr = p1;
                else loadAddr = 0x4000;
            }
        }
        if (tapEntry != 0) z80.pc = tapEntry;
        return true;
    }

    // ---- 真实 48K/128K Sinclair BASIC 磁带引导模式 ----
    s_zxRealSnapshot = true;
    tapBlocks = (int)blks.size();
    for (const auto& tb : blks) {
        if (tb.flag == 0xFF) tapBytes += (int)tb.data.size();
    }

    // 初始化 Spectrum 48K/128K 标准系统变量与寄存器
    Wr(0x5B5C, 0x10);                   // BANKM: 128K 默认 ROM1 + RAM bank 0
    Wr(0x5C3A, 0xFF);
    z80.iy = 0x5C3A;
    z80.sp = 0xFF40;
    z80.im = 1;
    z80.iff1 = true;
    z80.iff2 = true;

    // 拆解所有 BASIC 行为有序单句（严格跳过 0x0E 内嵌 5B 浮点与引号内字符，避免误拆 ':'）
    std::vector<std::vector<u8>> stmts;
    {
        const std::vector<u8>& bd = blks[1].data;
        size_t pos = 0;
        while (pos + 4 <= bd.size()) {
            const u16 llen = (u16)(bd[pos + 2] | (bd[pos + 3] << 8));
            pos += 4;
            if (pos + llen > bd.size()) break;
            std::vector<u8> cur;
            bool inStr = false;
            for (size_t j = 0; j < llen; ++j) {
                const u8 b = bd[pos + j];
                if (b == 0x0E) { j += 5; continue; }
                if (b == 0x0D) break;
                if (b == '"') { inStr = !inStr; cur.push_back(b); continue; }
                if (!inStr && b == 0xEA) break;     // REM
                if (!inStr && b == ':') {
                    if (!cur.empty()) { stmts.push_back(std::move(cur)); cur.clear(); }
                    continue;
                }
                cur.push_back(b);
            }
            if (!cur.empty()) stmts.push_back(std::move(cur));
            pos += llen;
        }
    }

    // 定位最后一条含 USR(0xC0) 的语句（之前的是中间解压器/128K 搬运器，最后一条为游戏主入口）
    int lastUsrIdx = -1;
    for (int si = 0; si < (int)stmts.size(); ++si) {
        bool inStr = false;
        for (u8 b : stmts[si]) {
            if (b == '"') { inStr = !inStr; continue; }
            if (!inStr && b == 0xC0) { lastUsrIdx = si; break; }
        }
    }

    int vars[26] = {};
    size_t blkCur = 2;

    auto skipWs = [](const std::vector<u8>& s, size_t& i) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    };
    auto parseStr = [&](const std::vector<u8>& s, size_t& i) -> std::string {
        skipWs(s, i);
        std::string r;
        if (i < s.size() && s[i] == '"') {
            ++i;
            while (i < s.size() && s[i] != '"') r.push_back((char)s[i++]);
            if (i < s.size() && s[i] == '"') ++i;
        }
        return r;
    };

    struct ExprEval {
        ZX* self;
        int* vars;
        int parseAdd(const std::vector<u8>& s, size_t& i) {
            int lhs = parseMul(s, i);
            while (i < s.size()) {
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
                    const u8 op = s[i++];
                    const int rhs = parseMul(s, i);
                    lhs = (op == '+') ? (lhs + rhs) : (lhs - rhs);
                } else break;
            }
            return lhs;
        }
        int parseMul(const std::vector<u8>& s, size_t& i) {
            int lhs = parseUnary(s, i);
            while (i < s.size()) {
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && (s[i] == '*' || s[i] == '/')) {
                    const u8 op = s[i++];
                    const int rhs = parseUnary(s, i);
                    if (op == '*') lhs *= rhs;
                    else if (rhs != 0) lhs /= rhs;
                } else break;
            }
            return lhs;
        }
        int parseUnary(const std::vector<u8>& s, size_t& i) {
            while (i < s.size() && s[i] == ' ') ++i;
            if (i >= s.size()) return 0;
            const u8 b = s[i];
            if (b == '+') { ++i; return parseUnary(s, i); }
            if (b == '-') { ++i; return -parseUnary(s, i); }
            if (b == 0xC3) { ++i; return parseUnary(s, i) == 0 ? 1 : 0; }      // NOT
            if (b == 0xBC) { ++i; int v = parseUnary(s, i); return v > 0 ? 1 : (v < 0 ? -1 : 0); } // SGN
            if (b == 0xBA) { ++i; return parseUnary(s, i); }                  // INT
            if (b == 0xBE) { ++i; return (int)self->Rd((u16)parseUnary(s, i)); } // PEEK
            if (b == 0xA7) { ++i; return 3; }                                 // PI
            if (b == 0xB0) {                                                  // VAL "..."
                ++i;
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && s[i] == '"') {
                    ++i;
                    std::vector<u8> sub;
                    while (i < s.size() && s[i] != '"') sub.push_back(s[i++]);
                    if (i < s.size() && s[i] == '"') ++i;
                    size_t si = 0;
                    return parseAdd(sub, si);
                }
                return parseUnary(s, i);
            }
            if (b == 0xAF) {                                                  // CODE "x"
                ++i;
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && s[i] == '"') {
                    ++i;
                    int ch = (i < s.size() && s[i] != '"') ? (int)s[i] : 0;
                    while (i < s.size() && s[i] != '"') ++i;
                    if (i < s.size() && s[i] == '"') ++i;
                    return ch;
                }
                return 0;
            }
            if (b == '(') {
                ++i;
                int v = parseAdd(s, i);
                while (i < s.size() && s[i] == ' ') ++i;
                if (i < s.size() && s[i] == ')') ++i;
                return v;
            }
            if (b >= '0' && b <= '9') {
                int v = 0;
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                    v = v * 10 + (int)(s[i++] - '0');
                }
                if (i < s.size() && s[i] == '.') {
                    ++i;
                    while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
                }
                return v;
            }
            if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z')) {
                const int idx = (b >= 'a') ? (int)(b - 'a') : (int)(b - 'A');
                ++i;
                while (i < s.size() && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z')
                                     || (s[i] >= '0' && s[i] <= '9'))) ++i;
                return vars[idx];
            }
            ++i;
            return 0;
        }
    } eval{ this, vars };

    auto runSubUsr = [&](u16 entry) {
        u16 sp0 = (z80.sp >= 0x4010) ? z80.sp : (u16)0xFF40;
        sp0 = (u16)(sp0 - 2u);
        Wr(sp0, 0x52u);
        Wr((u16)(sp0 + 1u), 0x00u);
        z80.sp = sp0;
        z80.pc = entry;
        z80.halted = false;
        const u64 cycLim = z80.cyc + 8000000ull;
        for (int step = 0; step < 2500000 && z80.cyc < cycLim; ++step) {
            if (z80.pc == 0x0052u || z80.halted) break;
            z80.Run(z80.cyc + 1ull);
        }
        z80.halted = false;
    };

    for (int si = 0; si < (int)stmts.size(); ++si) {
        const std::vector<u8>& s = stmts[si];
        size_t i = 0;
        skipWs(s, i);
        if (i >= s.size()) continue;
        const u8 kw = s[i++];
        if (kw == 0xE7) {                                       // BORDER expr
            border = (u8)(eval.parseAdd(s, i) & 7);
        } else if (kw == 0xFD) {                                // CLEAR expr
            const int ramtop = eval.parseAdd(s, i);
            if (ramtop >= 0x4010 && ramtop <= 0xFFFF) z80.sp = (u16)ramtop;
        } else if (kw == 0xF1) {                                // LET var = expr
            skipWs(s, i);
            int varIdx = -1;
            if (i < s.size() && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z'))) {
                varIdx = (s[i] >= 'a') ? (int)(s[i] - 'a') : (int)(s[i] - 'A');
                while (i < s.size() && s[i] != '=') ++i;
            }
            if (i < s.size() && s[i] == '=') ++i;
            skipWs(s, i);
            if (i < s.size() && s[i] == 0xC0) {                 // LET x = USR expr
                ++i;
                const u16 entry = (u16)eval.parseAdd(s, i);
                if (si < lastUsrIdx) runSubUsr(entry);
                else { tapEntry = entry; z80.pc = entry; }
            } else if (varIdx >= 0) {
                vars[varIdx] = eval.parseAdd(s, i);
            }
        } else if (kw == 0xF4) {                                // POKE addr, val
            const int addr = eval.parseAdd(s, i);
            skipWs(s, i);
            if (i < s.size() && s[i] == ',') ++i;
            const int val = eval.parseAdd(s, i);
            Wr((u16)addr, (u8)(val & 0xFF));
        } else if (kw == 0xDF) {                                // OUT port, val
            const int port = eval.parseAdd(s, i);
            skipWs(s, i);
            if (i < s.size() && s[i] == ',') ++i;
            const int val = eval.parseAdd(s, i);
            Out16((u16)port, (u8)(val & 0xFF));
        } else if (kw == 0xEF) {                                // LOAD "..." SCREEN$ / CODE [addr]
            (void)parseStr(s, i);
            skipWs(s, i);
            bool isScreen = false;
            bool hasOverride = false;
            u16 overrideAddr = 0x4000;
            if (i < s.size() && s[i] == 0xAA) {                 // SCREEN$
                isScreen = true; ++i;
            } else if (i < s.size() && s[i] == 0xAF) {          // CODE [addr]
                ++i;
                skipWs(s, i);
                if (i < s.size()) {
                    overrideAddr = (u16)eval.parseAdd(s, i);
                    hasOverride = true;
                }
            }
            u16 hdrAddr = 0x4000;
            u8 hdrType = 3;
            while (blkCur < blks.size() && blks[blkCur].flag == 0x00) {
                if (blks[blkCur].data.size() >= 17) {
                    hdrType = blks[blkCur].data[0];
                    hdrAddr = (u16)(blks[blkCur].data[13] | (blks[blkCur].data[14] << 8));
                }
                ++blkCur;
            }
            if (blkCur < blks.size() && blks[blkCur].flag == 0xFF) {
                const u16 dst = hasOverride ? overrideAddr : (isScreen ? (u16)0x4000 : (hdrType == 3 ? hdrAddr : (u16)0x4000));
                const std::vector<u8>& d = blks[blkCur].data;
                for (size_t k = 0; k < d.size(); ++k) Wr((u16)(dst + k), d[k]);
                ++blkCur;
            }
        } else if (kw == 0xF9 || kw == 0xC0) {                  // RANDOMIZE USR expr / USR expr
            if (kw == 0xF9) {
                skipWs(s, i);
                if (i < s.size() && s[i] == 0xC0) ++i;
                else continue;
            }
            const u16 entry = (u16)eval.parseAdd(s, i);
            if (si < lastUsrIdx) {
                runSubUsr(entry);
            } else {
                tapEntry = entry;
                z80.pc = entry;
                z80.halted = false;
                if (z80.sp < 0x4010) z80.sp = 0xFF40;
            }
        }
    }

    if (tapEntry == 0) {
        // 兜底：若 USR 在异常语句中未捕获，落最后一个有效地址
        z80.pc = 0x8000;
    }
    return true;
}

// R1204: 页号 → 16KB 指针
u8* ZX::BankPtr(int bank)
{
    switch (bank) {
    case 5: return &ram[0x0000];
    case 2: return &ram[0x4000];
    case 0: return &ram[0x8000];
    default: {
        const int s = BankSlot(bank);
        return (s >= 0) ? &extBank[s][0] : &ram[0x8000];
    }
    }
}

u8 ZX::Rd(u16 a)
{
    if (a < 0x4000) {
        if (a < rom.size()) return rom[a];
        // R1882/R1886: 真机清洁室 48K ROM 支撑（IM1 0x0038 递增 FRAMES、0x028E KEY-SCAN、0x229B BORDER、0x1601 CHAN-OPEN、0x3D00 ASCII 点阵字体）
        if (s_zxRealSnapshot) {
            if (a >= 0x3D00 && a <= 0x3FFF) return kZxFont8x8[a - 0x3D00];
            if (a >= 0x0038 && a <= 0x0049) {
                static const u8 kIm1Stub[18] = {
                    0xF5,                   // PUSH AF
                    0xE5,                   // PUSH HL
                    0x21, 0x78, 0x5C,       // LD HL, 0x5C78 (FRAMES)
                    0x34,                   // INC (HL)
                    0x20, 0x06,             // JR NZ, +6 -> 0x0046
                    0x23,                   // INC HL
                    0x34,                   // INC (HL)
                    0x20, 0x02,             // JR NZ, +2 -> 0x0046
                    0x23,                   // INC HL
                    0x34,                   // INC (HL)
                    0xE1,                   // POP HL
                    0xF1,                   // POP AF
                    0xFB,                   // EI
                    0xC9                    // RET
                };
                return kIm1Stub[a - 0x0038];
            }
            if (a >= 0x028E && a <= 0x02B0) {
                // 清洁室 KEY-SCAN：扫描 8 半行 ULA 键盘，返回 DE（无键 0xFFFF，有键 E=0x00..0x27）且置 Z=1
                static const u8 kKeyScan[35] = {
                    0x2E, 0x2F, 0x11, 0xFF, 0xFF, 0x01, 0xFE, 0xFE,
                    0xED, 0x78, 0x2F, 0xE6, 0x1F, 0x28, 0x0C, 0x67,
                    0x7D, 0xD6, 0x08, 0xCB, 0x3C, 0x30, 0xFA, 0x53,
                    0x5F, 0x20, 0xF6, 0x2D, 0x37, 0xCB, 0x10, 0x38,
                    0xE7, 0xAF, 0xC9
                };
                return kKeyScan[a - 0x028E];
            }
            if (a >= 0x031E && a <= 0x0324) {
                // 清洁室 KEY-TEST：检验 E != 0xFF，有效返回 A=E, Carry=1，无键返回 Carry=0
                static const u8 kKeyTest[7] = { 0x7B, 0xFE, 0xFF, 0x37, 0xC0, 0xB7, 0xC9 };
                return kKeyTest[a - 0x031E];
            }
            if (a >= 0x0333 && a <= 0x033A) {
                // 清洁室 KEY-CODE：查 0x0340 表将键码 E(0..39) 转为 ASCII 返回 A
                static const u8 kKeyCode[8] = { 0x21, 0x40, 0x03, 0x16, 0x00, 0x19, 0x7E, 0xC9 };
                return kKeyCode[a - 0x0333];
            }
            if (a >= 0x0340 && a <= 0x0367) {
                // 标准 40 键 ASCII 映射表（对应 KEY-SCAN 键码 0x00..0x27）
                static const u8 kKeyTable[40] = {
                    'b','h','y','6','5','t','g','v',
                    'n','j','u','7','4','r','f','c',
                    'm','k','i','8','3','e','d','x',
                    0x00,'l','o','9','2','w','s','z',
                    ' ',0x0D,'p','0','1','q','a',0x00
                };
                return kKeyTable[a - 0x0340];
            }
            if (a >= 0x229B && a <= 0x22A5) {
                // 清洁室 BORDER：A&7 输出 0xFE 并写入 BORDCR(0x5C48)
                static const u8 kBorder[11] = {
                    0xE6, 0x07, 0xD3, 0xFE, 0x07, 0x07, 0x07, 0x32, 0x48, 0x5C, 0xC9
                };
                return kBorder[a - 0x229B];
            }
            if (a == 0x1601 || a == 0x0010 || a == 0x03B5 || a == 0x0D6B || a == 0x0DAF || a == 0x02BF) {
                return 0xC9;                // RET: CHAN-OPEN / PRINT-A / BEEPER / CLS / KEYBOARD
            }
            if (a == 0x0000) return 0xF3;
            if (a == 0x0001) return 0x76;
            if (a == 0x0052) return 0x00;
        }
        return 0xFF;
    }
    if (a <= 0x7FFF) {                          // R1189: 0x4000–0x7FFF 争用（含 0x7FFF）
        contendedAccess++;
        // R1196: 只在**可见期**插等待；空白期不插
        if (linePos < kVisibleCycles) contendedTotal += kWaitPerAccess;
    }
    if (a < 0x8000) return ram[a - 0x4000];     // 固定页 5
    if (a < 0xC000) return ram[a - 0x4000];     // 固定页 2
    return BankPtr(bankAtC000)[a - 0xC000];     // R1204: 0xC000 按端口 0x7FFD 分页
}

void ZX::Wr(u16 a, u8 v)
{
    if (a < 0x4000) return;                  // ROM 写入忽略
    if (a <= 0x7FFF) {                       // R1189: 0x4000–0x7FFF 争用（含 0x7FFF）
        contendedAccess++;
        if (linePos < kVisibleCycles) contendedTotal += kWaitPerAccess;   // R1196
    }
    if (a < 0xC000) { ram[a - 0x4000] = v; return; }
    BankPtr(bankAtC000)[a - 0xC000] = v;     // R1204
}

u8 ZX::In(u8 port)
{
    if (s_zxRealSnapshot && (port & 0xE0u) == 0u && (port & 0x1Fu) == 0x1Fu) return s_zxKempston;
    if ((port & 0x01) == 0) return ReadPortFE((u16)(((u16)kbAddrHigh << 8) | port));
    return 0xFF;
}

// R1181: 0xFE 读 —— A8–A15 选半行（低有效），位 0–4 = 键（低有效），位 5–7 = 1
u8 ZX::ReadPortFE(u16 addr)
{
    const int row = (addr >> 8) & 0xFF;
    u8 v = 0x1F;
    for (int r = 0; r < 8; r++) {
        if ((row & (1u << r)) == 0) v &= (u8)~kbMatrix[r];
    }
    return (u8)(v | 0xE0);
}

// R1207 / R1899: 采一次样并推入环形缓冲（真机模式启用 ABC 立体声 + 双极性 Beeper + 90Hz 隔直高通；微考卷保旧路径零回归）
void ZX::PushAudioSample()
{
    const int nxt = (ayWr + 1) & 4095;
    if (nxt == ayRd) return;                 // 满 → 丢（不覆盖未播）
    if (s_zxRealSnapshot) {
        ZxAudioExt& ext = ZxAudioExtOf(this);
        // R1899: 静默态 0.0 对齐高通初值消除开机「噗」声爆音；翻转 0<->10400 经隔直后自然居中为对称 ±5200 方波
        const double bp = beeper ? 10400.0 : 0.0;
        const double inL = (double)ext.realL + bp;
        const double inR = (double)ext.realR + bp;
        // 一阶 90Hz 隔直高通滤波器（32768Hz 下 coeff=0.983），彻底消除 Beeper 与单极 AY 直流偏移
        const double yL = inL - ext.dcX[0] + 0.983 * ext.dcY[0];
        const double yR = inR - ext.dcX[1] + 0.983 * ext.dcY[1];
        ext.dcX[0] = inL; ext.dcY[0] = yL;
        ext.dcX[1] = inR; ext.dcY[1] = yR;
        int sL = (int)yL;
        int sR = (int)yR;
        if (sL > 32000) sL = 32000; if (sL < -32000) sL = -32000;
        if (sR > 32000) sR = 32000; if (sR < -32000) sR = -32000;
        ayRing[ayWr * 2] = (short)sL;
        ayRing[ayWr * 2 + 1] = (short)sR;
        ayWr = nxt;
        audioPushed++;
        return;
    }
    int v = ayLevel * 1400 + (beeper ? 8000 : 0);
    if (v > 32000) v = 32000;
    if (v < -32000) v = -32000;
    ayRing[ayWr * 2] = (short)v;
    ayRing[ayWr * 2 + 1] = (short)v;
    ayWr = nxt;
    audioPushed++;
}

// R1206/R1829/R1899: AY-3-8912 —— 推进 cpuCycles 个 CPU 周期（真机模式精确 ÷8 半周期音调 / ÷16 噪声与包络 / 全 16 波形 / ABC 对数立体声）
void ZX::AyStep(int cpuCycles)
{
    ayClockAcc += cpuCycles;
    const int ticks = ayClockAcc >> 1;
    ayClockAcc &= 1;
    if (ticks <= 0) return;

    if (s_zxRealSnapshot) {
        ZxAudioExt& ext = ZxAudioExtOf(this);
        // 1. 三路音调：AY 1.75MHz 经 ÷8 半周期翻转（整周期 = 16 * period）
        for (int ch = 0; ch < 3; ch++) {
            int pRaw = ayReg[ch * 2] | ((ayReg[ch * 2 + 1] & 0x0F) << 8);
            if (pRaw <= 0) pRaw = 1;
            const int period = pRaw * 8;
            int cnt = ayToneCnt[ch];
            if (cnt > ticks) {
                ayToneCnt[ch] = cnt - ticks;
            } else {
                const int c = (cnt <= 0) ? 1 : cnt;
                const int rem = ticks - c;
                const int flips = 1 + rem / period;
                ayToneOut[ch] ^= (flips & 1);
                ayToneCnt[ch] = period - (rem % period);
            }
        }
        // 2. 噪声：17-bit LFSR 经 ÷16 分频
        int nRaw = ayReg[6] & 0x1F;
        if (nRaw <= 0) nRaw = 1;
        const int nPeriod = nRaw * 16;
        if (ayNoiseCnt > ticks) {
            ayNoiseCnt -= ticks;
        } else {
            const int c = (ayNoiseCnt <= 0) ? 1 : ayNoiseCnt;
            const int rem = ticks - c;
            const int steps = 1 + rem / nPeriod;
            ayNoiseCnt = nPeriod - (rem % nPeriod);
            u32 lfsr = ayLfsr;
            for (int s = 0; s < steps; s++) {
                const u32 bit = ((lfsr ^ (lfsr >> 3)) & 1u);
                lfsr = (lfsr >> 1) | (bit << 16);
            }
            ayLfsr = lfsr;
            ayNoiseOut = (int)(lfsr & 1u) ^ 1;
        }
        // 3. 完整 16 种硬件包络状态机（每步 16 * ePeriod AY 时钟）
        if (!ayEnvHold) {
            int eRaw = ayReg[11] | (ayReg[12] << 8);
            if (eRaw <= 0) eRaw = 1;
            const int ePeriod = eRaw * 16;
            if (ayEnvStep + ticks < ePeriod) {
                ayEnvStep += ticks;
            } else {
                const int shape = ayReg[13] & 0x0F;
                const bool cont = (shape & 0x08) != 0;
                const bool att  = (shape & 0x04) != 0;
                const bool alt  = (shape & 0x02) != 0;
                const bool hold = (shape & 0x01) != 0;
                const int total = ayEnvStep + ticks;
                const int evSteps = total / ePeriod;
                ayEnvStep = total % ePeriod;
                for (int s = 0; s < evSteps && !ayEnvHold; s++) {
                    int nextVol = ayEnvVol + ext.envDir;
                    if (nextVol > 15 || nextVol < 0) {
                        if (!cont) {
                            ayEnvVol = 0;
                            ayEnvHold = true;
                        } else if (hold) {
                            ayEnvVol = (att ^ alt) ? 15 : 0;
                            ayEnvHold = true;
                        } else if (alt) {
                            ext.envDir = -ext.envDir;
                            ayEnvVol = (ext.envDir > 0) ? 0 : 15;
                        } else {
                            ayEnvVol = att ? 0 : 15;
                        }
                    } else {
                        ayEnvVol = nextVol;
                    }
                    ayEnvPos = (ayEnvPos + 1) & 15;
                }
            }
        }
        // 4. ABC 经典立体声 + 3dB/档 16 级硬件对数 DAC 表
        static const int kZxAyLog[16] = { 0, 1, 2, 3, 4, 6, 8, 12, 16, 23, 32, 45, 64, 90, 128, 180 };
        const u8 mix = ayReg[7];
        int sum = 0;
        int outL = 0, outR = 0;
        const int panL[3] = { 48, 32, 12 };   // A 左 / B 中 / C 右
        const int panR[3] = { 12, 32, 48 };
        for (int ch = 0; ch < 3; ch++) {
            const int toneOff = (mix >> ch) & 1;
            const int noiseOff = (mix >> (ch + 3)) & 1;
            const int o = (toneOff ? 1 : ayToneOut[ch]) & (noiseOff ? 1 : ayNoiseOut);
            const int v4 = AyChannelVol(ch) & 0x0F;
            if (o) sum += v4;
            if (v4 == 0) continue;
            const int amp = kZxAyLog[v4];
            // R1899: 音调/噪声开启时围绕 0 对称双极性输出，根除切音符/切声道直流「咔哒」爆音；纯 DC/DAC 模式保留单极
            const int signedAmp = (!toneOff || !noiseOff) ? (o ? (amp / 2) : -(amp / 2)) : (o ? amp : 0);
            outL += signedAmp * panL[ch];
            outR += signedAmp * panR[ch];
        }
        ayLevel = sum;
        ext.realL = outL;
        ext.realR = outR;
        return;
    }

    // 三个声道的音调方波（O(1) 解析推进）
    for (int ch = 0; ch < 3; ch++) {
        int period = ayReg[ch * 2] | ((ayReg[ch * 2 + 1] & 0x0F) << 8);
        if (period <= 0) period = 1;
        int cnt = ayToneCnt[ch];
        if (cnt > ticks) {
            ayToneCnt[ch] = cnt - ticks;
        } else {
            const int c = (cnt <= 0) ? 1 : cnt;
            const int rem = ticks - c;
            const int flips = 1 + rem / period;
            ayToneOut[ch] ^= (flips & 1);
            ayToneCnt[ch] = period - (rem % period);
        }
    }

    // 噪声（17 位 LFSR，快跳空闲段）
    int nPeriod = ayReg[6] & 0x1F;
    if (nPeriod <= 0) nPeriod = 1;
    if (ayNoiseCnt > ticks) {
        ayNoiseCnt -= ticks;
    } else {
        const int c = (ayNoiseCnt <= 0) ? 1 : ayNoiseCnt;
        const int rem = ticks - c;
        const int steps = 1 + rem / nPeriod;
        ayNoiseCnt = nPeriod - (rem % nPeriod);
        u32 lfsr = ayLfsr;
        for (int s = 0; s < steps; s++) {
            const u32 bit = ((lfsr ^ (lfsr >> 3)) & 1u);
            lfsr = (lfsr >> 1) | (bit << 16);
        }
        ayLfsr = lfsr;
        ayNoiseOut = (int)(lfsr & 1u) ^ 1;
    }

    // 包络（快跳空闲段）
    if (!ayEnvHold) {
        int ePeriod = ayReg[11] | (ayReg[12] << 8);
        if (ePeriod <= 0) ePeriod = 1;
        if (ayEnvStep + ticks < ePeriod) {
            ayEnvStep += ticks;
        } else {
            const int shape = ayReg[13] & 0x0F;
            const bool attack = (shape & 0x04) != 0;
            const bool alt = (shape & 0x02) != 0;
            const bool hold = (shape & 0x01) != 0;
            int total = ayEnvStep + ticks;
            const int evSteps = total / ePeriod;
            ayEnvStep = total % ePeriod;
            for (int s = 0; s < evSteps && !ayEnvHold; s++) {
                const int seq = ayEnvPos;
                if (attack) {
                    ayEnvVol = (alt && (seq & 1)) ? seq / 2 : seq;
                } else {
                    ayEnvVol = (alt && (seq & 1)) ? seq / 2 : (15 - seq);
                }
                if (++ayEnvPos > 15) {
                    ayEnvPos = 0;
                    if (hold) { ayEnvHold = true; ayEnvVol = attack ? 15 : 0; }
                }
            }
        }
    }

    // 混音：tone 关 → 输出 1；noise 关 → 输出 1；两者相与
    const u8 mix = ayReg[7];
    int sum = 0;
    for (int ch = 0; ch < 3; ch++) {
        const int toneOff = (mix >> ch) & 1;
        const int noiseOff = (mix >> (ch + 3)) & 1;
        const int o = (toneOff ? 1 : ayToneOut[ch]) & (noiseOff ? 1 : ayNoiseOut);
        if (o) sum += AyChannelVol(ch);
    }
    ayLevel = sum;
}

// R1206: 某声道的有效音量（0-15）
int ZX::AyChannelVol(int ch)
{
    const u8 r = ayReg[8 + ch];
    if (r & 0x10) return ayEnvVol & 0x0F;     // bit4 置位 → 用包络
    return r & 0x0F;
}

// R1205/R1886: 16 位端口访问 —— 真机模式下按 Spectrum 128K 硬件掩码解码（ULA/Kempston/AY/分页）
u8 ZX::In16(u16 addr)
{
    lastPortAddr = (int)addr;
    const u8 lo = (u8)(addr & 0xFF);
    if (s_zxRealSnapshot) {
        if ((lo & 0xE0u) == 0u && (lo & 0x1Fu) == 0x1Fu) return s_zxKempston;
        if ((addr & 0x0001u) == 0u) return ReadPortFE(addr);
        if ((addr & 0xC002u) == 0xC000u) return ayReg[aySel & 0x0F];
        return 0xFF;
    }
    if (lo == 0xFD) {
        if (addr == 0xFFFD) return ayReg[aySel & 0x0F];   // R1206: AY 寄存器读
        return 0xFF;
    }
    if (lo == 0xFE) return ReadPortFE(addr);  // 键盘半行：用完整地址选行
    return 0xFF;
}

void ZX::Out16(u16 addr, u8 v)
{
    lastPortAddr = (int)addr;
    const u8 lo = (u8)(addr & 0xFF);
    if (s_zxRealSnapshot) {
        if ((addr & 0x0001u) == 0u) {
            border = (u8)(v & 0x07);
            beeper = (u8)((v >> 4) & 0x01);
            return;
        }
        if ((addr & 0x8002u) == 0u) { Out7FFD(v); return; }
        if ((addr & 0xC002u) == 0xC000u) { aySel = v & 0x0F; return; }
        if ((addr & 0xC002u) == 0x8000u) {
            ayReg[aySel & 0x0F] = v;
            if ((aySel & 0x0F) == 13) {
                const bool att = (v & 0x04u) != 0u;
                ayEnvHold = false;
                ayEnvPos = 0;
                ayEnvStep = 0;
                ayEnvVol = att ? 0 : 15;
                ZxAudioExtOf(this).envDir = att ? 1 : -1;
            }
            return;
        }
        return;
    }
    if (lo == 0xFD) {
        if (addr == 0x7FFD) { Out7FFD(v); return; }   // 128K 分页
        if (addr == 0xFFFD) { aySel = v & 0x0F; return; }  // R1206: 选寄存器
        if (addr == 0xBFFD) {                              // R1206: 写寄存器
            ayReg[aySel & 0x0F] = v;
            if ((aySel & 0x0F) == 13) { ayEnvHold = false; ayEnvPos = 0; ayEnvStep = 0; }
            return;
        }
        return;
    }
    if (lo == 0xFE) {
        border = (u8)(v & 0x07);
        beeper = (u8)((v >> 4) & 0x01);
    }
}

// R1204: 端口 0x7FFD —— 128K 分页（bit5 置位后锁定，之后所有写入被忽略）
void ZX::Out7FFD(u8 v)
{
    if (pagingLocked) return;
    bankAtC000 = v & 0x07;
    screenBank = (v & 0x08) ? 7 : 5;
    romSel = (v & 0x10) ? 1 : 0;
    if (v & 0x20) pagingLocked = true;
}

void ZX::Out(u8 port, u8 v)
{
    // R1204b: 0x7FFD 分页端口。接口只带低 8 位，按 port == 0xFD 判（近似，已注明）
    if (port == 0xFD) { Out7FFD(v); return; }
    if ((port & 0x01) == 0) {
        border = (u8)(v & 0x07);
        beeper = (u8)((v >> 4) & 0x01);
    }
}

// R1188/R1829/R1882: 光栅化单行（真实快照模式启用真机 1bpp 位图 + 128K screenBank=5/7 切换；微考卷保旧路径零回归）
void ZX::RenderScanline(int line)
{
    if (line < 64 || line >= 256) return;          // 边框行：帧开始已铺满
    const int y = line - 64;                       // ULA 行 0–191
    const int py = y + kUlaY;
    if (py < 0 || py >= kH) return;
    const u16 bmpRow = (u16)(BitmapAddr(0, y) - 0x4000);
    const u16 attrRow = (u16)(AttrAddr(0, y) - 0x4000);
    u16* dst = fb + py * kW + kUlaX;
    if (s_zxRealSnapshot) {
        const u8* scr = BankPtr(screenBank);
        for (int col = 0; col < 32; col++) {
            const u8 at = scr[attrRow + col];
            const int bright = (at & 0x40) ? 8 : 0;
            const bool flip = ((at & 0x80) != 0) && (flashPhase != 0);
            const u16 cInk = kZxPal[(bright + (at & 0x07)) & 0x0F];
            const u16 cPap = kZxPal[(bright + ((at >> 3) & 0x07)) & 0x0F];
            const u16 c1 = flip ? cPap : cInk;
            const u16 c0 = flip ? cInk : cPap;
            const u8 bt = scr[bmpRow + col];
            dst[0] = (bt & 0x80) ? c1 : c0;
            dst[1] = (bt & 0x40) ? c1 : c0;
            dst[2] = (bt & 0x20) ? c1 : c0;
            dst[3] = (bt & 0x10) ? c1 : c0;
            dst[4] = (bt & 0x08) ? c1 : c0;
            dst[5] = (bt & 0x04) ? c1 : c0;
            dst[6] = (bt & 0x02) ? c1 : c0;
            dst[7] = (bt & 0x01) ? c1 : c0;
            dst += 8;
        }
        return;
    }
    for (int col = 0; col < 32; col++) {
        const u8 at = ram[attrRow + col];
        const int bright = (at & 0x40) ? 8 : 0;
        const bool flip = ((at & 0x80) != 0) && (flashPhase != 0);
        const u16 cInk = kZxPal[(bright + (at & 0x07)) & 0x0F];
        const u16 cPap = kZxPal[(bright + ((at >> 3) & 0x07)) & 0x0F];
        const u16 c1 = flip ? cPap : cInk;
        const u16 c0 = flip ? cInk : cPap;
        const u8* bp = ram + bmpRow + (col << 3);
        dst[0] = (bp[0] & 0x80) ? c1 : c0;
        dst[1] = (bp[1] & 0x40) ? c1 : c0;
        dst[2] = (bp[2] & 0x20) ? c1 : c0;
        dst[3] = (bp[3] & 0x10) ? c1 : c0;
        dst[4] = (bp[4] & 0x08) ? c1 : c0;
        dst[5] = (bp[5] & 0x04) ? c1 : c0;
        dst[6] = (bp[6] & 0x02) ? c1 : c0;
        dst[7] = (bp[7] & 0x01) ? c1 : c0;
        dst += 8;
    }
}

// R1201/R1829/R1882: 渲染一行中的 8 像素
void ZX::RenderChunk(int line, int chunk)
{
    if (line < 64 || line >= 256) return;          // 边框行
    const int y = line - 64;
    const int py = y + kUlaY;
    if (py < 0 || py >= kH) return;
    const int x0 = chunk * 8;
    if (x0 >= 256) return;
    if (s_zxRealSnapshot) {
        const u8* scr = BankPtr(screenBank);
        const u8 at = scr[AttrAddr(x0, y) - 0x4000];
        const int bright = (at & 0x40) ? 8 : 0;
        const bool flip = ((at & 0x80) != 0) && (flashPhase != 0);
        const u16 cInk = kZxPal[(bright + (at & 0x07)) & 0x0F];
        const u16 cPap = kZxPal[(bright + ((at >> 3) & 0x07)) & 0x0F];
        const u16 c1 = flip ? cPap : cInk;
        const u16 c0 = flip ? cInk : cPap;
        const u8 bt = scr[(BitmapAddr(0, y) - 0x4000) + chunk];
        u16* dst = fb + py * kW + (x0 + kUlaX);
        dst[0] = (bt & 0x80) ? c1 : c0;
        dst[1] = (bt & 0x40) ? c1 : c0;
        dst[2] = (bt & 0x20) ? c1 : c0;
        dst[3] = (bt & 0x10) ? c1 : c0;
        dst[4] = (bt & 0x08) ? c1 : c0;
        dst[5] = (bt & 0x04) ? c1 : c0;
        dst[6] = (bt & 0x02) ? c1 : c0;
        dst[7] = (bt & 0x01) ? c1 : c0;
        return;
    }
    const u8 at = ram[AttrAddr(x0, y) - 0x4000];
    const int bright = (at & 0x40) ? 8 : 0;
    const bool flip = ((at & 0x80) != 0) && (flashPhase != 0);
    const u16 cInk = kZxPal[(bright + (at & 0x07)) & 0x0F];
    const u16 cPap = kZxPal[(bright + ((at >> 3) & 0x07)) & 0x0F];
    const u16 c1 = flip ? cPap : cInk;
    const u16 c0 = flip ? cInk : cPap;
    const u8* bp = ram + (BitmapAddr(x0, y) - 0x4000);
    u16* dst = fb + py * kW + (x0 + kUlaX);
    dst[0] = (bp[0] & 0x80) ? c1 : c0;
    dst[1] = (bp[1] & 0x40) ? c1 : c0;
    dst[2] = (bp[2] & 0x20) ? c1 : c0;
    dst[3] = (bp[3] & 0x10) ? c1 : c0;
    dst[4] = (bp[4] & 0x08) ? c1 : c0;
    dst[5] = (bp[5] & 0x04) ? c1 : c0;
    dst[6] = (bp[6] & 0x02) ? c1 : c0;
    dst[7] = (bp[7] & 0x01) ? c1 : c0;
}

void ZX::RunFrame()
{
    // R1188: CPU 与渲染按行交错 —— 这是多色的前提
    const u16 bd = kZxPal[border];
    for (int i = 0; i < kW * kH; i++) fb[i] = bd;
    for (int line = 0; line < kLines; line++) {
        contendedAccess = 0;
        linePos = 0;
        // R1829: 根治旧版 static long lastTotal 跨实例/复位泄漏，改用栈局部记录本行基线
        const long prevContended = contendedTotal;
        // R1201: 可见期按 32 段推进，每段 4 T-state 后渲染 8 像素 —— 多色生效
        for (int chunk = 0; chunk < kChunksPerLine; chunk++) {
            z80.Run(z80.cyc + (u64)kCyclesPerChunk);
            linePos = (chunk + 1) * kCyclesPerChunk;
            AyStep(kCyclesPerChunk);                  // R1206: AY 与 CPU 同步推进
            // R1207: 累加器决定采样时刻（32768/50 = 655.36 样本/帧，9984 步/帧）
            audioAcc += kAyRate;
            while (audioAcc >= (long)(50 * kLines * kChunksPerLine)) {
                audioAcc -= (long)(50 * kLines * kChunksPerLine);
                PushAudioSample();
            }
            RenderChunk(line, chunk);
        }
        linePos = kVisibleCycles;
        z80.Run(z80.cyc + (u64)(kLineCycles - kVisibleCycles));
        AyStep(kLineCycles - kVisibleCycles);      // R1206
        // 把本行累计的等待补上（R1196：按访问位置累加，不再是整行固定值）
        const long delta = contendedTotal - prevContended;
        if (delta > 0) z80.Run(z80.cyc + (u64)delta);
        if (line == kLines / 2 && z80.iff1) { z80.Interrupt(); irqCount++; }   // R1186
        RenderScanline(line);
    }
    frame++;
    if ((frame & 0x0F) == 0) flashPhase ^= 1;
}

void ZX::RenderFrame()
{
    const u16 bd = kZxPal[border];
    for (int i = 0; i < kW * kH; i++) fb[i] = bd;
    for (int line = 64; line < 256; line++) RenderScanline(line);
}

bool ZX::SaveState(std::vector<u8>& out) const
{
    out.clear();
    out.insert(out.end(), kZxMagic, kZxMagic + 4);
    out.push_back((u8)kSaveVersion);
    out.insert(out.end(), ram, ram + sizeof(ram));
    out.push_back(border);
    out.push_back(beeper);
    out.insert(out.end(), kbMatrix, kbMatrix + sizeof(kbMatrix));
    out.push_back((u8)(kbAddrHigh & 0xFF));
    out.push_back((u8)(kbAddrHigh >> 8));
    out.push_back(flashPhase);
    out.push_back((u8)(irqCount & 0xFF));                 // R1186
    out.push_back((u8)((irqCount >> 8) & 0xFF));
    out.push_back((u8)((irqCount >> 16) & 0xFF));
    out.push_back((u8)((irqCount >> 24) & 0xFF));
    for (int i = 0; i < 8; i++) out.push_back((u8)(((u64)contendedTotal >> (i * 8)) & 0xFF));   // R1189
    out.push_back((u8)(tapEntry & 0xFF));                                                  // R1190
    out.push_back((u8)(tapEntry >> 8));
    // R1204: 128K 分页状态
    out.push_back((u8)bankAtC000);
    out.push_back((u8)screenBank);
    out.push_back((u8)romSel);
    out.push_back((u8)(pagingLocked ? 1 : 0));
    out.insert(out.end(), &extBank[0][0], &extBank[0][0] + sizeof(extBank));
    // R1206: AY 状态
    out.insert(out.end(), ayReg, ayReg + sizeof(ayReg));
    out.push_back((u8)aySel);
    out.push_back((u8)ayToneOut[0]);
    out.push_back((u8)ayToneOut[1]);
    out.push_back((u8)ayToneOut[2]);
    out.push_back((u8)ayNoiseOut);
    out.push_back((u8)ayEnvPos);
    out.push_back((u8)ayEnvVol);
    out.push_back((u8)(ayEnvHold ? 1 : 0));
    for (int i = 0; i < 4; i++) out.push_back((u8)((ayLfsr >> (i * 8)) & 0xFF));
    // R1206f: 影响后续时序的计数器与累加器
    out.push_back((u8)ayClockAcc);
    for (int ch = 0; ch < 3; ch++) {
        out.push_back((u8)(ayToneCnt[ch] & 0xFF));
        out.push_back((u8)((ayToneCnt[ch] >> 8) & 0xFF));
    }
    out.push_back((u8)ayNoiseCnt);
    out.push_back((u8)(ayEnvStep & 0xFF));
    out.push_back((u8)((ayEnvStep >> 8) & 0xFF));
    out.push_back((u8)(frame & 0xFF));
    out.push_back((u8)((frame >> 8) & 0xFF));
    out.push_back((u8)((frame >> 16) & 0xFF));
    out.push_back((u8)((frame >> 24) & 0xFF));
    for (int i = 0; i < 4; i++) out.push_back((u8)((z80.cyc >> (i * 8)) & 0xFF));
    const u8 regs[24] = {
        z80.a, z80.f, z80.b, z80.c, z80.d, z80.e, z80.h, z80.l,
        z80.a_, z80.f_, z80.b_, z80.c_, z80.d_, z80.e_, z80.h_, z80.l_,
        (u8)(z80.ix & 0xFF), (u8)(z80.ix >> 8),
        (u8)(z80.iy & 0xFF), (u8)(z80.iy >> 8),
        (u8)(z80.sp & 0xFF), (u8)(z80.sp >> 8),
        (u8)(z80.pc & 0xFF), (u8)(z80.pc >> 8),
    };
    out.insert(out.end(), regs, regs + sizeof(regs));
    out.push_back((u8)(z80.iff1 ? 1 : 0));
    out.push_back((u8)(z80.iff2 ? 1 : 0));
    out.push_back((u8)(z80.halted ? 1 : 0));
    out.push_back((u8)z80.im);
    return true;
}

bool ZX::LoadState(const std::vector<u8>& in)
{
    const size_t need = 4 + 1 + sizeof(ram) + 1 + 1 + sizeof(kbMatrix) + 2 + 1 + 4 + 4 + 24 + 4 + 4 + 8 + 2
                        + 4 + sizeof(extBank) + 16 + 1 + 3 + 1 + 1 + 1 + 1 + 4 + 10;
    if (in.size() != need) return false;
    if (memcmp(in.data(), kZxMagic, 4) != 0) return false;
    size_t o = 4;
    if (in[o] != (u8)kSaveVersion) return false;
    o += 1;
    memcpy(ram, in.data() + o, sizeof(ram)); o += sizeof(ram);
    border = in[o]; o += 1;
    beeper = in[o]; o += 1;
    memcpy(kbMatrix, in.data() + o, sizeof(kbMatrix)); o += sizeof(kbMatrix);
    kbAddrHigh = (u16)(in[o] | (in[o + 1] << 8)); o += 2;
    flashPhase = in[o]; o += 1;
    irqCount = (int)((u32)in[o] | ((u32)in[o + 1] << 8) | ((u32)in[o + 2] << 16) | ((u32)in[o + 3] << 24));
    o += 4;
    {
        u64 ct = 0;
        for (int i = 0; i < 8; i++) ct |= ((u64)in[o + i]) << (i * 8);
        o += 8;
        contendedTotal = (long)ct;
    }
    tapEntry = (u16)(in[o] | (in[o + 1] << 8)); o += 2;   // R1190
    bankAtC000 = in[o++];                        // R1204
    screenBank = in[o++];
    romSel = in[o++];
    pagingLocked = (in[o++] != 0);
    memcpy(&extBank[0][0], &in[o], sizeof(extBank)); o += sizeof(extBank);
    memcpy(ayReg, &in[o], sizeof(ayReg)); o += sizeof(ayReg);        // R1206
    aySel = in[o++];
    ayToneOut[0] = in[o++]; ayToneOut[1] = in[o++]; ayToneOut[2] = in[o++];
    ayNoiseOut = in[o++];
    ayEnvPos = in[o++];
    ayEnvVol = in[o++];
    ayEnvHold = (in[o++] != 0);
    {
        u32 lf = 0;
        for (int i = 0; i < 4; i++) lf |= ((u32)in[o + i]) << (i * 8);
        o += 4;
        ayLfsr = lf ? lf : 1;
    }
    ayClockAcc = in[o++];                                   // R1206f
    for (int ch = 0; ch < 3; ch++) {
        ayToneCnt[ch] = (int)(in[o] | (in[o + 1] << 8));
        o += 2;
    }
    ayNoiseCnt = in[o++];
    ayEnvStep = (int)(in[o] | (in[o + 1] << 8));
    o += 2;
    frame = (int)((u32)in[o] | ((u32)in[o + 1] << 8) | ((u32)in[o + 2] << 16) | ((u32)in[o + 3] << 24));
    o += 4;
    z80.cyc = 0;
    for (int i = 0; i < 4; i++) z80.cyc |= ((u64)in[o + i]) << (i * 8);
    o += 4;
    z80.a = in[o + 0]; z80.f = in[o + 1]; z80.b = in[o + 2]; z80.c = in[o + 3];
    z80.d = in[o + 4]; z80.e = in[o + 5]; z80.h = in[o + 6]; z80.l = in[o + 7];
    z80.a_ = in[o + 8]; z80.f_ = in[o + 9]; z80.b_ = in[o + 10]; z80.c_ = in[o + 11];
    z80.d_ = in[o + 12]; z80.e_ = in[o + 13]; z80.h_ = in[o + 14]; z80.l_ = in[o + 15];
    z80.ix = (u16)(in[o + 16] | (in[o + 17] << 8));
    z80.iy = (u16)(in[o + 18] | (in[o + 19] << 8));
    z80.sp = (u16)(in[o + 20] | (in[o + 21] << 8));
    z80.pc = (u16)(in[o + 22] | (in[o + 23] << 8));
    o += 24;
    z80.iff1 = (in[o] != 0); o += 1;
    z80.iff2 = (in[o] != 0); o += 1;
    z80.halted = (in[o] != 0); o += 1;
    z80.im = in[o]; o += 1;
    return true;
}

// R1181/R1886: 把统一的按键掩码映射到 Spectrum 键盘矩阵与真机 Kempston/QAOP（1 = 按下）
void ZX::SetKeys(u16 keymask)
{
    memset(kbMatrix, 0, sizeof(kbMatrix));
    // 行 0：Caps Z X C V   行 1：A S D F G   行 2：Q W E R T   行 3：1 2 3 4 5
    // 行 4：0 9 8 7 6      行 5：P O I U Y   行 6：Enter L K J H  行 7：Space Sym M N B
    auto press = [&](int row, int bit) { kbMatrix[row] |= (u8)(1u << bit); };
    if (s_zxRealSnapshot) {
        if (keymask & KEY_UP)     { press(2, 0); press(4, 3); }         // Q + 7
        if (keymask & KEY_DOWN)   { press(1, 0); press(4, 4); }         // A + 6
        if (keymask & KEY_LEFT)   { press(5, 1); press(3, 4); }         // O + 5
        if (keymask & KEY_RIGHT)  { press(5, 0); press(4, 2); }         // P + 8
        if (keymask & KEY_A)      { press(7, 0); press(4, 0); press(7, 2); } // Space + 0 + M (Fire)
        if (keymask & KEY_B)      { press(7, 3); press(0, 1); press(0, 2); } // N (Jump) + Z + X
        if (keymask & KEY_START)  { press(6, 0); }                      // Enter (单键防双键冲突)
        if (keymask & KEY_SELECT) { press(3, 1); }                      // 2 (单键直选 Kempston 菜单)
        if (keymask & KEY_L)      { press(3, 0); }                      // 1 (单键选 Keyboard / English)
        if (keymask & KEY_R)      { press(3, 2); }                      // 3 (单键选 Sinclair)
    } else {
        if (keymask & KEY_LEFT)  press(3, 0);            // 保持旧考卷契约
        if (keymask & KEY_RIGHT) press(4, 2);            // 8
        if (keymask & KEY_UP)    press(4, 3);            // 7
        if (keymask & KEY_DOWN)  press(4, 4);            // 6
        if (keymask & KEY_A)     press(0, 1);            // X
        if (keymask & KEY_B)     press(0, 0);            // Z
        if (keymask & KEY_START) press(6, 0);            // Enter
        if (keymask & KEY_SELECT) press(7, 0);           // Space
    }
    // R1882: 同步映射真机 Kempston 手柄端口 0x1F (bit0=右 bit1=左 bit2=下 bit3=上 bit4=开火)
    u8 km = 0;
    if (keymask & KEY_RIGHT) km |= 0x01u;
    if (keymask & KEY_LEFT)  km |= 0x02u;
    if (keymask & KEY_DOWN)  km |= 0x04u;
    if (keymask & KEY_UP)    km |= 0x08u;
    if (keymask & KEY_A)     km |= 0x10u;
    s_zxKempston = km;
}
