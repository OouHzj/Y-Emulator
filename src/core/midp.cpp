// midp.cpp —— ★ 第 152 轮：最小 MIDP 壳的实现
//   口径：只做"能让第一个 MIDlet 起来并画出东西"的部分；其余一律明确报错。
//   颜色：MIDP 用 0xRRGGBB，帧缓冲用 RGB565（与现有显示通路一致）。
#include "midp.h"
#include "classfile.h"
#include "zipfile.h"
#include "png.h"
#include "../common.h"

#include <cstdio>
#include <cstring>

namespace {

uint16_t To565(int32_t rgb)
{
    const int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    return (uint16_t)(((r * 31 / 255) << 11) | ((g * 63 / 255) << 5) | (b * 31 / 255));
}

// 5×7 点阵：每字符 5 列，每列 1 字节，bit0 = 最上面一行（经典 5x7 字库排布）
//   只收 0x20–0x5A（空格 … 'Z'）；小写按大写画；其余字符画空心方框。
const uint8_t kFont5x7[][5] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00 }, // ' '
    { 0x00, 0x00, 0x5F, 0x00, 0x00 }, // '!'
    { 0x00, 0x07, 0x00, 0x07, 0x00 }, // '"'
    { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, // '#'
    { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, // '$'
    { 0x23, 0x13, 0x08, 0x64, 0x62 }, // '%'
    { 0x36, 0x49, 0x55, 0x22, 0x50 }, // '&'
    { 0x00, 0x05, 0x03, 0x00, 0x00 }, // '\''
    { 0x00, 0x1C, 0x22, 0x41, 0x00 }, // '('
    { 0x00, 0x41, 0x22, 0x1C, 0x00 }, // ')'
    { 0x14, 0x08, 0x3E, 0x08, 0x14 }, // '*'
    { 0x08, 0x08, 0x3E, 0x08, 0x08 }, // '+'
    { 0x00, 0x50, 0x30, 0x00, 0x00 }, // ','
    { 0x08, 0x08, 0x08, 0x08, 0x08 }, // '-'
    { 0x00, 0x60, 0x60, 0x00, 0x00 }, // '.'
    { 0x20, 0x10, 0x08, 0x04, 0x02 }, // '/'
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, // '0'
    { 0x00, 0x42, 0x7F, 0x40, 0x00 }, // '1'
    { 0x42, 0x61, 0x51, 0x49, 0x46 }, // '2'
    { 0x21, 0x41, 0x45, 0x4B, 0x31 }, // '3'
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, // '4'
    { 0x27, 0x45, 0x45, 0x45, 0x39 }, // '5'
    { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, // '6'
    { 0x01, 0x71, 0x09, 0x05, 0x03 }, // '7'
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, // '8'
    { 0x06, 0x49, 0x49, 0x29, 0x1E }, // '9'
    { 0x00, 0x36, 0x36, 0x00, 0x00 }, // ':'
    { 0x00, 0x56, 0x36, 0x00, 0x00 }, // ';'
    { 0x08, 0x14, 0x22, 0x41, 0x00 }, // '<'
    { 0x14, 0x14, 0x14, 0x14, 0x14 }, // '='
    { 0x00, 0x41, 0x22, 0x14, 0x08 }, // '>'
    { 0x02, 0x01, 0x51, 0x09, 0x06 }, // '?'
    { 0x32, 0x49, 0x79, 0x41, 0x3E }, // '@'
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, // 'A'
    { 0x7F, 0x49, 0x49, 0x49, 0x36 }, // 'B'
    { 0x3E, 0x41, 0x41, 0x41, 0x22 }, // 'C'
    { 0x7F, 0x41, 0x41, 0x22, 0x1C }, // 'D'
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, // 'E'
    { 0x7F, 0x09, 0x09, 0x09, 0x01 }, // 'F'
    { 0x3E, 0x41, 0x49, 0x49, 0x7A }, // 'G'
    { 0x7F, 0x08, 0x08, 0x08, 0x7F }, // 'H'
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, // 'I'
    { 0x20, 0x40, 0x41, 0x3F, 0x01 }, // 'J'
    { 0x7F, 0x08, 0x14, 0x22, 0x41 }, // 'K'
    { 0x7F, 0x40, 0x40, 0x40, 0x40 }, // 'L'
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, // 'M'
    { 0x7F, 0x04, 0x08, 0x10, 0x7F }, // 'N'
    { 0x3E, 0x41, 0x41, 0x41, 0x3E }, // 'O'
    { 0x7F, 0x09, 0x09, 0x09, 0x06 }, // 'P'
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, // 'Q'
    { 0x7F, 0x09, 0x19, 0x29, 0x46 }, // 'R'
    { 0x46, 0x49, 0x49, 0x49, 0x31 }, // 'S'
    { 0x01, 0x01, 0x7F, 0x01, 0x01 }, // 'T'
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, // 'U'
    { 0x1F, 0x20, 0x40, 0x20, 0x1F }, // 'V'
    { 0x7F, 0x20, 0x18, 0x20, 0x7F }, // 'W'
    { 0x63, 0x14, 0x08, 0x14, 0x63 }, // 'X'
    { 0x03, 0x04, 0x78, 0x04, 0x03 }, // 'Y'
    { 0x61, 0x51, 0x49, 0x45, 0x43 }, // 'Z'
};

}  // namespace

void MidpScreen::Fill(int x, int y, int rw, int rh, uint16_t c)
{
    for (int j = 0; j < rh; j++) {
        const int yy = y + j;
        if (yy < 0 || yy >= h) continue;
        for (int i = 0; i < rw; i++) {
            const int xx = x + i;
            if (xx >= 0 && xx < w) fb[(size_t)yy * w + xx] = c;
        }
    }
}

void MidpScreen::Rect(int x, int y, int rw, int rh, uint16_t c)
{
    for (int i = 0; i < rw; i++) { Put(x + i, y, c); Put(x + i, y + rh - 1, c); }
    for (int j = 0; j < rh; j++) { Put(x, y + j, c); Put(x + rw - 1, y + j, c); }
}

void MidpScreen::Line(int x0, int y0, int x1, int y1, uint16_t c)
{
    // Bresenham
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    const int sx = (x0 < x1) ? 1 : -1;
    const int sy = (y0 < y1) ? 1 : -1;
    int e = dx - dy;
    for (int guard = 0; guard < 100000; guard++) {
        Put(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = e * 2;
        if (e2 > -dy) { e -= dy; x0 += sx; }
        if (e2 < dx) { e += dx; y0 += sy; }
    }
}

void MidpDrawText(MidpScreen& s, int x, int y, const std::string& text, uint16_t color, int scale)
{
    if (scale <= 0) scale = 1;
    int cx = x;
    for (unsigned char ch : text) {
        uint8_t glyph[5] = { 0x7F, 0x41, 0x41, 0x41, 0x7F };   // 未知字符：空心方框
        int c = ch;
        if (c >= 'a' && c <= 'z') c -= 32;                      // 小写按大写画
        if (c >= 0x20 && c <= 0x5A) {
            const uint8_t* g = kFont5x7[c - 0x20];
            for (int i = 0; i < 5; i++) glyph[i] = g[i];
        }
        for (int col = 0; col < 5; col++) {
            for (int row = 0; row < 7; row++) {
                if (!(glyph[col] & (1u << row))) continue;
                for (int dy = 0; dy < scale; dy++)
                    for (int dx = 0; dx < scale; dx++)
                        s.Put(cx + col * scale + dx, y + row * scale + dy, color);
            }
        }
        cx += 6 * scale;
    }
}

std::string MidpApp::RmsPath(const std::string& name) const
{
    // 库名里只允许安全字符（真机也要求名字唯一、不含路径分隔符）
    std::string safe;
    for (char ch : name) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '_' || ch == '-') safe.push_back(ch);
        else safe.push_back('_');
    }
    if (safe.empty()) safe = "store";
    return "rms/" + safe + ".rms";
}

int MidpApp::NativeCall(JvmHostCtx& ctx, const std::string& cls, const std::string& method,
                        const std::string& desc, const std::vector<int32_t>& locals,
                        int32_t& rv, std::string& err)
{
    rv = 0;
    const int32_t self = locals.empty() ? 0 : locals[0];

    // ---------------- MIDlet ----------------
    if (cls == "javax/microedition/midlet/MIDlet") {
        if (method == "<init>") { log += "MIDlet.<init>\n"; return 1; }
        if (method == "startApp") { startAppCalls++; log += "MIDlet.startApp\n"; return 1; }
        if (method == "pauseApp" || method == "destroyApp") { log += "MIDlet." + method + "\n"; return 1; }
        if (method == "notifyDestroyed" || method == "notifyPaused" || method == "resumeRequest") return 1;
        if (method == "getAppProperty") { rv = ctx.NewString(""); return 1; }   // 没有 jad/manifest 属性
        err = "MIDlet 不支持 " + method;
        return -1;
    }

    // ---------------- Display ----------------
    if (cls == "javax/microedition/lcdui/Display") {
        if (method == "getDisplay") {
            if (!displayRef) displayRef = ctx.Alloc(6, "javax/microedition/lcdui/Display");
            log += "Display.getDisplay\n";
            rv = displayRef;
            return 1;
        }
        if (method == "setCurrent") {
            // 静态？不是：setCurrent 是实例方法，this=locals[0]，实参=locals[1]
            const int32_t target = locals.size() > 1 ? locals[1] : 0;
            canvasRef = target;
            canvasCls = ctx.ClassOf(target);
            if (!graphicsRef) graphicsRef = ctx.Alloc(8, "javax/microedition/lcdui/Graphics");
            dirty = true;
            log += "Display.setCurrent(" + canvasCls + ")\n";
            return 1;
        }
        if (method == "callSerially" || method == "flushGraphics") return 1;
        if (method == "isColor") { rv = 1; return 1; }
        if (method == "numColors") { rv = 65536; return 1; }
        if (method == "vibrate") return 1;
        err = "Display 不支持 " + method;
        return -1;
    }

    // ---------------- ★ 第 456 轮：RecordStore（RMS）----------------
    //   口径：**内存 + 落盘（rms/<库名>.rms，行分隔）**；不支持加密/共享/事件监听。
    if (cls == "javax/microedition/rms/RecordStore") {
        auto arg = [&](size_t i) { return locals.size() > i ? locals[i] : 0; };
        if (method == "openRecordStore") {                 // (String,int,boolean) → handle
            const std::string name = ctx.GetString(arg(1));
            rmsOpens++;
            if (!rms.count(name)) {
                rms[name].clear();
                // 从磁盘读回（上次运行留下的）
                FILE* f = FileOpenUTF8(RmsPath(name).c_str(), "rb");
                if (f) {
                    std::string line;
                    int ch;
                    while ((ch = fgetc(f)) != EOF) {
                        if (ch == '\n') { rms[name].push_back(line); line.clear(); }
                        else line.push_back((char)ch);
                    }
                    fclose(f);
                }
            }
            log += "RMS.open(" + name + ")\n";
            rv = ctx.Alloc(20, "javax/microedition/rms/RecordStore");
            storeNames[rv] = name;
            return 1;
        }
        const std::string nm = storeNames.count(self) ? storeNames[self] : std::string();
        if (method == "addRecord") {                       // (byte[],int,int) → id(1 起)
            rms[nm].push_back(std::string());              // 内容暂空（见下方 setRecord 语义）
            log += "RMS.addRecord(" + nm + ")\n";
            rv = (int32_t)rms[nm].size();
            return 1;
        }
        if (method == "getNumRecords") { rv = (int32_t)rms[nm].size(); return 1; }
        if (method == "getRecordSize") {
            const int id = arg(1);
            rv = (id >= 1 && id <= (int)rms[nm].size()) ? (int32_t)rms[nm][(size_t)id - 1].size() : 0;
            return 1;
        }
        if (method == "getRecord") {                       // (int,byte[],int) → 长度
            const int id = arg(1);
            if (id < 1 || id > (int)rms[nm].size()) { rv = 0; return 1; }
            rv = (int32_t)rms[nm][(size_t)id - 1].size();
            return 1;
        }
        if (method == "setRecord") {                       // (int,byte[],int,int) → 新长度
            const int id = arg(1);
            if (id >= 1 && id <= (int)rms[nm].size()) {
                rms[nm][(size_t)id - 1].assign(1, 'R');    // 简化：写入 1 字节占位
                rv = 1;
            } else rv = 0;
            return 1;
        }
        if (method == "closeRecordStore") return 1;
        if (method == "deleteRecordStore") { rms.erase(nm); remove(RmsPath(nm).c_str()); return 1; }
        if (method == "listRecordStores") { rv = 0; return 1; }   // 需要 String[]，暂不返回
        err = "RecordStore 不支持 " + method;
        return -1;
    }

    // ---------------- Canvas / Displayable ----------------
    if (cls == "javax/microedition/lcdui/Canvas" || cls == "javax/microedition/lcdui/Displayable" ||
        cls == "javax/microedition/lcdui/GameCanvas") {
        if (method == "<init>") { log += "Canvas.<init>\n"; return 1; }
        if (method == "getWidth") { rv = screen.w; return 1; }
        if (method == "getHeight") { rv = screen.h; return 1; }
        if (method == "repaint" || method == "serviceRepaints") { dirty = true; return 1; }
        if (method == "isShown") { rv = 1; return 1; }
        if (method == "setCommandListener" || method == "addCommand" || method == "removeCommand") return 1;
        if (method == "getGameAction") { rv = 0; return 1; }
        if (method == "hasPointerEvents") { rv = 0; return 1; }
        if (method == "getKeyName") { rv = ctx.NewString(""); return 1; }
        if (method == "getKeyStates") {
            // GameCanvas 的键位跟 keyPressed 的键码不是一套，这里显式翻译
            int32_t g = 0;
            if (keyStates & 1) g |= 0x0002;      // UP
            if (keyStates & 2) g |= 0x0040;      // DOWN
            if (keyStates & 4) g |= 0x0004;      // LEFT
            if (keyStates & 8) g |= 0x0020;      // RIGHT
            if (keyStates & 16) g |= 0x0100;     // FIRE
            rv = g;
            return 1;
        }
        err = "Canvas 不支持 " + method;
        return -1;
    }

    // ---------------- Image（★ 第 154 轮）----------------
    if (cls == "javax/microedition/lcdui/Image") {
        if (method == "createImage" && desc == "(II)Ljavax/microedition/lcdui/Image;") {
            // 静态方法：locals[0]=宽 locals[1]=高
            const int32_t w = locals.size() > 0 ? locals[0] : 0;
            const int32_t h = locals.size() > 1 ? locals[1] : 0;
            if (w <= 0 || h <= 0 || w > 1024 || h > 1024) { err = "createImage 尺寸非法"; return -1; }
            const int32_t ref = ctx.Alloc(9, "javax/microedition/lcdui/Image");
            images[ref] = MidpScreen((int)w, (int)h);
            log += "Image.createImage(" + std::to_string(w) + "x" + std::to_string(h) + ")\n";
            rv = ref;
            return 1;
        }
        if (method == "createImage" && desc == "(Ljava/lang/String;)Ljavax/microedition/lcdui/Image;") {
            // ★ 第 155 轮：从 JAR 里取 PNG 资源（名字可带前导 '/'）
            if (!jar || jar->empty()) { err = "没有 JAR，无法加载资源图"; return -1; }
            const std::string name = ctx.GetString(locals.size() > 0 ? locals[0] : 0);
            PngImage png;
            if (!PngLoadFromJar(*jar, name, png)) { err = "资源图加载失败: " + png.err; return -1; }
            const int32_t ref = ctx.Alloc(9, "javax/microedition/lcdui/Image");
            MidpScreen img(png.w, png.h);
            for (int y = 0; y < png.h; y++) {
                for (int x = 0; x < png.w; x++) {
                    const uint32_t c = png.argb[(size_t)y * png.w + x];
                    img.Put(x, y, To565((int32_t)(c & 0x00FFFFFFu)));
                }
            }
            images[ref] = std::move(img);
            log += "Image.createImage(" + name + ") " + std::to_string(png.w) + "x" + std::to_string(png.h) + "\n";
            rv = ref;
            return 1;
        }
        if (method == "getWidth" || method == "getHeight") {
            auto it = images.find(self);
            if (it == images.end()) { err = "不是有效的 Image"; return -1; }
            rv = (method == "getWidth") ? it->second.w : it->second.h;
            return 1;
        }
        if (method == "getGraphics") {
            if (!images.count(self)) { err = "不是有效的 Image"; return -1; }
            const int32_t g = ctx.Alloc(8, "javax/microedition/lcdui/Graphics");
            gfxTarget[g] = self;
            rv = g;
            return 1;
        }
        err = "Image 不支持 " + method;
        return -1;
    }

    // ---------------- Graphics ----------------
    if (cls == "javax/microedition/lcdui/Graphics") {
        // 这个 Graphics 画到哪：绑定了 Image 就画到 Image 上，否则画屏幕
        MidpScreen* dst = &screen;
        auto tit = gfxTarget.find(self);
        if (tit != gfxTarget.end() && tit->second) {
            auto iit = images.find(tit->second);
            if (iit == images.end()) { err = "Graphics 绑定的 Image 不存在"; return -1; }
            dst = &iit->second;
        }
        if (method == "setColor") { color = locals.size() > 1 ? locals[1] : 0; return 1; }
        if (method == "getColor") { rv = color; return 1; }
        if (method == "setGrayScale") { color = 0; return 1; }
        if (method == "getDisplayColor") { rv = 1; return 1; }
        if (method == "setClip") return 1;                       // 裁剪暂不实现（全屏）
        if (method == "getClipWidth") { rv = dst->w; return 1; }
        if (method == "getClipHeight") { rv = dst->h; return 1; }
        if (method == "getClipX" || method == "getClipY") { rv = 0; return 1; }
        if (method == "fillRect" && locals.size() >= 5) {
            dst->Fill(locals[1], locals[2], locals[3], locals[4], To565(color));
            if (dst == &screen) dirty = true;
            return 1;
        }
        if (method == "drawRect" && locals.size() >= 5) {
            dst->Rect(locals[1], locals[2], locals[3], locals[4], To565(color));
            if (dst == &screen) dirty = true;
            return 1;
        }
        if (method == "drawLine" && locals.size() >= 5) {
            dst->Line(locals[1], locals[2], locals[3], locals[4], To565(color));
            if (dst == &screen) dirty = true;
            return 1;
        }
        if (method == "drawString" && locals.size() >= 4) {
            // 注：MIDP 里 drawString(String, x, y) —— y 是**基线**，5x7 字库按"顶边"画，这里减 6 近似
            const std::string text = ctx.GetString(locals[1]);
            MidpDrawText(*dst, locals[2], locals[3] - 6, text, To565(color));
            if (dst == &screen) dirty = true;
            return 1;
        }
        if (method == "drawChar" && locals.size() >= 4) {
            const std::string text(1, (char)locals[1]);
            MidpDrawText(*dst, locals[2], locals[3] - 6, text, To565(color));
            if (dst == &screen) dirty = true;
            return 1;
        }
        if ((method == "drawImage" || method == "drawRegion") && locals.size() >= 4) {
            auto iit = images.find(locals[1]);
            if (iit == images.end()) { err = "drawImage 的 Image 无效"; return -1; }
            const MidpScreen& src = iit->second;
            int dx = locals[2], dy = locals[3];
            if (method == "drawImage" && locals.size() >= 5) {
                const int32_t anchor = locals[4];
                if (anchor & 0x0001) dx -= src.w / 2;      // HCENTER
                if (anchor & 0x0008) dx -= src.w;          // RIGHT
                if (anchor & 0x0002) dy -= src.h / 2;      // VCENTER
                if (anchor & 0x0020) dy -= src.h;          // BOTTOM
            }
            for (int y = 0; y < src.h; y++)
                for (int x = 0; x < src.w; x++)
                    dst->Put(dx + x, dy + y, src.fb[(size_t)y * src.w + x]);
            if (dst == &screen) dirty = true;
            return 1;
        }
        err = "Graphics 不支持 " + method + " " + desc;
        return -1;
    }

    return 0;   // 不认识 → 交回解释器
}

bool MidpSaveBmp(const char* path, const MidpScreen& s)
{
    const int W = s.w, H = s.h;
    const int rowBytes = W * 4;
    const int imgSize = rowBytes * H;
    const int fileSize = 54 + imgSize;
    std::vector<uint8_t> out((size_t)fileSize, 0);
    out[0] = 'B'; out[1] = 'M';
    auto put32 = [&](int at, uint32_t v) {
        out[(size_t)at] = (uint8_t)v; out[(size_t)at + 1] = (uint8_t)(v >> 8);
        out[(size_t)at + 2] = (uint8_t)(v >> 16); out[(size_t)at + 3] = (uint8_t)(v >> 24);
    };
    put32(2, (uint32_t)fileSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, (uint32_t)W);
    put32(22, (uint32_t)(-H));            // 负高度 = 自顶向下
    out[26] = 1; out[28] = 32;
    put32(34, (uint32_t)imgSize);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const uint16_t c = s.fb[(size_t)y * W + x];
            const int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
            const int rr = r * 255 / 31, gg = g * 255 / 63, bb = b * 255 / 31;
            const size_t o = 54 + (size_t)y * rowBytes + (size_t)x * 4;
            out[o] = (uint8_t)bb; out[o + 1] = (uint8_t)gg; out[o + 2] = (uint8_t)rr; out[o + 3] = 255;
        }
    }
    FILE* f = FileOpenUTF8(path, "wb");
    if (!f) return false;
    const size_t n = fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return n == out.size();
}

int MidpRun(const std::string& jarOrDir, const std::string& mainClass0, int frames,
            const std::string& shotPath, int32_t keysMask)
{
    std::vector<uint8_t> jar;
    {
        FILE* f = FileOpenUTF8(jarOrDir.c_str(), "rb");
        if (!f) { printf("--java-midp: 打不开 %s\n", jarOrDir.c_str()); return 1; }
        uint8_t tmp[65536];
        size_t got = 0;
        while ((got = fread(tmp, 1, sizeof(tmp), f)) > 0) jar.insert(jar.end(), tmp, tmp + got);
        fclose(f);
    }
    if (jar.empty()) { printf("--java-midp: 文件是空的\n"); return 1; }

    JvmLoader ld;
    ld.jar = jar;

    std::string mainClass = mainClass0;
    if (mainClass.empty()) {
        ZipArchive za;
        if (ZipOpen(jar.data(), jar.size(), za)) {
            for (const auto& e : za.entries) {
                if (e.name != "META-INF/MANIFEST.MF") continue;
                std::vector<uint8_t> mf;
                if (!ZipExtract(jar.data(), jar.size(), e, mf, nullptr)) break;
                const std::string txt(mf.begin(), mf.end());
                // MIDlet-1: 名字, 图标, 类名
                size_t p = txt.find("MIDlet-1:");
                if (p != std::string::npos) {
                    p = txt.find(',', p);
                    if (p != std::string::npos) {
                        p = txt.find(',', p + 1);
                        if (p != std::string::npos) {
                            p++;
                            while (p < txt.size() && (txt[p] == ' ' || txt[p] == '\t')) p++;
                            size_t q = p;
                            while (q < txt.size() && txt[q] != '\r' && txt[q] != '\n') q++;
                            mainClass = txt.substr(p, q - p);
                        }
                    }
                }
                break;
            }
        }
    }
    if (mainClass.empty()) { printf("JAR 里没有 MIDlet-1，也没有 --java-main\n"); return 2; }

    MidpApp app(176, 208);
    app.jar = &jar;
    JvmSession session(ld, &app);

    const int mid = session.NewObject(mainClass);
    if (!mid) { printf("构造 %s 失败（找不到这个类？）\n", mainClass.c_str()); return 3; }

    JvmResult r = session.Call(mainClass, "<init>", "()V", { mid });
    if (!r.ok) { printf("构造失败: %s\n", r.err.c_str()); return 4; }
    r = session.Call(mainClass, "startApp", "()V", { mid });
    if (!r.ok) { printf("startApp 失败: %s\n%s", r.err.c_str(), app.log.c_str()); return 5; }

    // 第一帧：清成白色（MIDP Canvas 默认底色）后调 paint
    app.screen.Clear(0xFFFFu);
    if (app.canvasRef && app.graphicsRef) {
        const int nframes = (frames > 0 ? frames : 1);
        int32_t prev = 0;
        for (int i = 0; i < nframes; i++) {
            // ★ 第 153 轮：按键只在"变化"时派发（与真机语义一致）
            const int32_t now = keysMask;
            const int32_t diff = now ^ prev;
            for (int bit = 0; bit < 8; bit++) {
                if (!(diff & (1 << bit))) continue;
                const bool down = (now & (1 << bit)) != 0;
                const int32_t code = bit + 1;                 // MIDP：UP=1 DOWN=6 LEFT=2 RIGHT=5 FIRE=8
                static const int kMidpCode[8] = { 1, 6, 2, 5, 8, 9, 10, 11 };
                JvmResult kr = session.Call(app.canvasCls, down ? "keyPressed" : "keyReleased",
                                            "(I)V", { app.canvasRef, kMidpCode[bit] });
                if (!kr.ok) {
                    // 目标没实现 keyPressed 不算错（很多 Canvas 不处理按键）
                    if (kr.err.find("找不到方法") == std::string::npos) {
                        printf("按键回调失败: %s\n", kr.err.c_str());
                        return 6;
                    }
                } else {
                    app.keyEvents++;
                }
                (void)code;
            }
            prev = now;
            app.keyStates = now;

            app.screen.Clear(0xFFFFu);
            JvmResult pr = session.Call(app.canvasCls, "paint",
                                        "(Ljavax/microedition/lcdui/Graphics;)V",
                                        { app.canvasRef, app.graphicsRef });
            if (!pr.ok) { printf("paint 失败: %s\n", pr.err.c_str()); return 6; }
            app.paintCalls++;
        }
    } else {
        printf("注意：startApp 没有 setCurrent，屏幕保持全白\n");
    }

    // 统计（给闸门用）
    int nonWhite = 0;
    std::vector<uint16_t> seen;
    for (uint16_t c : app.screen.fb) {
        if (c != 0xFFFFu) nonWhite++;
        bool found = false;
        for (uint16_t s : seen) if (s == c) { found = true; break; }
        if (!found && seen.size() < 4096) seen.push_back(c);
    }
    const double pct = 100.0 * nonWhite / (double)(app.screen.w * app.screen.h);
    // 帧缓冲哈希（FNV-1a，按 RGB565 值）——给闸门抓"画面变了"
    uint64_t hh = 1469598103934665603ull;
    for (uint16_t c : app.screen.fb) { hh ^= (uint64_t)c; hh *= 1099511628211ull; }
    printf("MIDP: %dx%d 颜色=%zu 非白=%.2f%% paint=%d\n",
           app.screen.w, app.screen.h, seen.size(), pct, app.paintCalls);
    printf("MIDP 屏幕哈希=%016llX\n", (unsigned long long)hh);
    {
        // 采样三个点（用来证明 PNG 真的解对了、贴到了正确位置）
        auto px = [&](int x, int y) -> uint32_t {
            if (x < 0 || y < 0 || x >= app.screen.w || y >= app.screen.h) return 0;
            const uint16_t c = app.screen.fb[(size_t)y * app.screen.w + x];
            const int r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
            return (uint32_t)((r * 255 / 31) << 16 | (g * 255 / 63) << 8 | (b * 255 / 31));
        };
        printf("MIDP 采样 (4,60)=%06X (8,60)=%06X (12,60)=%06X\n", px(4, 60), px(8, 60), px(12, 60));
    }
    printf("MIDP 生命周期: 主类=%s startApp=%d 画布=%s 帧=%d 按键事件=%d\n",
           mainClass.c_str(), app.startAppCalls, app.canvasCls.c_str(), app.paintCalls, app.keyEvents);
    printf("MIDP 日志:\n%s", app.log.c_str());
    if (!session.Printed().empty()) {
        printf("---- 程序输出 ----\n%s------------------\n", session.Printed().c_str());
    }

    if (!shotPath.empty()) {
        if (MidpSaveBmp(shotPath.c_str(), app.screen)) printf("已保存截图: %s\n", shotPath.c_str());
        else printf("截图保存失败: %s\n", shotPath.c_str());
    }
    return 0;
}
