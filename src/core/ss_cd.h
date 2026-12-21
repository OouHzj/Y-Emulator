// ★ R593：SS CD 镜像最小读取（.iso 2048 / .cue+.bin 2352）
// 设计：不直接 fopen —— 打开函数由调用方注入（main.cpp 传 FileOpenUTF8），
//       与项目「所有文件走 UTF-8 路径」的规矩一致。
#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct SsCdImage {
    std::string  binPath;       // 实际数据文件（.iso 或 cue 里的 FILE）
    long long    sectorSize = 0;// 2048 或 2352
    long long    sectors = 0;   // 扇区数
    int          trackCount = 0;
    bool         mode1 = true;  // 2352 时为 true（MODE1/2352）
    std::string  err;
};

typedef FILE* (*SsCdOpenFn)(const char* path, const char* mode);

static inline std::string SsCdDirOf(const std::string& p)
{
    const size_t sl = p.find_last_of("\\/");
    return (sl == std::string::npos) ? std::string(".") : p.substr(0, sl);
}

static inline bool SsCdReadAll(SsCdOpenFn fn, const std::string& path, std::string* out)
{
    FILE* f = fn(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    char buf[4096];
    size_t got;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, got);
    fclose(f);
    return true;
}

// 去掉行尾 CR/LF
static inline std::string SsCdTrim(const std::string& s)
{
    size_t b = 0, e = s.size();
    while (b < e && (unsigned char)s[b] <= ' ') b++;
    while (e > b && (unsigned char)s[e - 1] <= ' ') e--;
    return s.substr(b, e - b);
}

// 打开 .iso / .cue；返回 false 时 img->err 有原因
static inline bool SsCdOpen(const std::string& path, SsCdOpenFn fn, SsCdImage* img)
{
    img->binPath.clear();
    img->sectorSize = 0;
    img->sectors = 0;
    img->trackCount = 0;
    img->err.clear();

    std::string low = path;
    for (auto& c : low) c = (char)tolower((unsigned char)c);

    if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".cue") == 0) {
        std::string txt;
        if (!SsCdReadAll(fn, path, &txt)) { img->err = "读不到 cue"; return false; }
        std::string fileRef, modeStr;
        int tracks = 0;
        size_t pos = 0;
        while (pos < txt.size()) {
            size_t nl = txt.find('\n', pos);
            std::string ln = SsCdTrim(nl == std::string::npos ? txt.substr(pos) : txt.substr(pos, nl - pos));
            pos = (nl == std::string::npos) ? txt.size() : nl + 1;
            if (ln.empty()) continue;
            if (ln.size() > 4 && (ln.compare(0, 4, "FILE") == 0 || ln.compare(0, 4, "file") == 0)) {
                const size_t q1 = ln.find('"');
                const size_t q2 = (q1 == std::string::npos) ? std::string::npos : ln.find('"', q1 + 1);
                if (q1 != std::string::npos && q2 != std::string::npos)
                    fileRef = ln.substr(q1 + 1, q2 - q1 - 1);
            } else if (ln.size() > 5 && (ln.compare(0, 5, "TRACK") == 0 || ln.compare(0, 5, "track") == 0)) {
                tracks++;
                if (ln.find("MODE1/2352") != std::string::npos) { img->sectorSize = 2352; img->mode1 = true; }
                else if (ln.find("MODE2/2352") != std::string::npos) { img->sectorSize = 2352; img->mode1 = false; }
                else if (ln.find("MODE1/2048") != std::string::npos) { img->sectorSize = 2048; img->mode1 = true; }
            }
        }
        if (fileRef.empty()) { img->err = "cue 没有 FILE"; return false; }
        if (img->sectorSize == 0) { img->err = "cue 没有可识别的 TRACK 模式"; return false; }
        img->trackCount = tracks;
        img->binPath = (fileRef.size() && (fileRef[0] == '/' || fileRef[0] == '\\'))
                       ? fileRef : (SsCdDirOf(path) + "/" + fileRef);
    } else {
        img->binPath = path;
        img->sectorSize = 2048;
        img->mode1 = true;
        img->trackCount = 1;
    }

    FILE* f = fn(img->binPath.c_str(), "rb");
    if (!f) { img->err = "读不到数据文件: " + img->binPath; return false; }
    fseek(f, 0, SEEK_END);
    const long long sz = (long long)ftell(f);
    fclose(f);
    if (sz <= 0) { img->err = "数据文件为空"; return false; }
    img->sectors = sz / img->sectorSize;
    if (img->sectors <= 0) { img->err = "数据文件不足一个扇区"; return false; }
    return true;
}

// 原始扇区（2048 或 2352 字节）；越界返回 false
static inline bool SsCdReadSector(const SsCdImage& img, SsCdOpenFn fn, long long lba,
                                  std::vector<unsigned char>* out)
{
    out->clear();
    if (lba < 0 || lba >= img.sectors) return false;
    FILE* f = fn(img.binPath.c_str(), "rb");
    if (!f) return false;
    if (fseek(f, lba * img.sectorSize, SEEK_SET) != 0) { fclose(f); return false; }
    out->resize((size_t)img.sectorSize);
    const size_t got = fread(out->data(), 1, (size_t)img.sectorSize, f);
    fclose(f);
    if (got != (size_t)img.sectorSize) { out->clear(); return false; }
    return true;
}

// 用户数据 2048（MODE1/2352 跳 16 字节头，MODE2/2352 跳 24 字节头）；越界/短读返回 false
static inline bool SsCdRead2048(const SsCdImage& img, SsCdOpenFn fn, long long lba,
                                unsigned char* out2048)
{
    std::vector<unsigned char> sec;
    if (!SsCdReadSector(img, fn, lba, &sec)) return false;
    const size_t off = (img.sectorSize == 2352) ? (img.mode1 ? 16u : 24u) : 0u;
    if (sec.size() < off + 2048u) return false;
    memcpy(out2048, sec.data() + off, 2048u);
    return true;
}
