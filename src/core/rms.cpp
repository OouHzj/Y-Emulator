#include "core/rms.h"
#include "common.h"

#include <cstdio>
#include <cstring>
#include <filesystem>   // ★ 第 503 轮：修复时做备份拷贝

namespace {
std::string SanitizeName(const std::string& n)
{
    std::string s;
    for (char ch : n) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '_' || ch == '-') s.push_back(ch);
        else s.push_back('_');
    }
    if (s.empty()) s = "store";
    return s;
}

void PutU32(std::vector<uint8_t>& b, uint32_t v)
{
    b.push_back((uint8_t)(v & 0xFF));
    b.push_back((uint8_t)((v >> 8) & 0xFF));
    b.push_back((uint8_t)((v >> 16) & 0xFF));
    b.push_back((uint8_t)((v >> 24) & 0xFF));
}

bool GetU32(const std::vector<uint8_t>& b, size_t& p, uint32_t& v)
{
    if (p + 4 > b.size()) return false;
    v = (uint32_t)b[p] | ((uint32_t)b[p + 1] << 8) | ((uint32_t)b[p + 2] << 16) | ((uint32_t)b[p + 3] << 24);
    p += 4;
    return true;
}
}  // namespace

bool RmsStore::Repair(const std::string& dir, const std::string& name, bool write,
                      RmsRepairInfo* info)
{
    if (!info) return false;
    RmsRepairInfo& out = *info;
    out = RmsRepairInfo();
    const std::string path = dir + "/" + SanitizeName(name) + ".rms";
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { out.err = "打不开文件: " + path; return false; }
    std::vector<uint8_t> all;
    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.insert(all.end(), buf, buf + n);
    fclose(f);

    size_t p = 0;
    uint32_t magic = 0, cnt = 0;
    if (!GetU32(all, p, magic) || magic != 0x314D5352u) {
        out.err = "文件头不是 RSM1（不是本项目格式，救不回来）";
        return false;
    }
    out.magicOk = true;
    if (!GetU32(all, p, cnt)) { out.err = "文件头缺记录数"; return false; }
    out.claimed = (int)cnt;

    // 逐条扫，遇到第一条坏的立刻停：后面的字节不可信，不能拿来做拼接
    std::vector<std::vector<uint8_t>> good;
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t len = 0;
        const int idx = (int)i + 1;
        if (!GetU32(all, p, len)) { out.badRec = idx; break; }
        if (p + (size_t)len > all.size()) { out.badRec = idx; break; }
        good.emplace_back(all.begin() + (long)p, all.begin() + (long)(p + len));
        p += len;
    }
    out.kept = (int)good.size();
    if (out.badRec == 0 && out.kept == out.claimed) {
        out.err = "没有坏记录，不需要修复";
        return true;                       // 不是失败：只是没活干
    }
    if (!write) return true;               // dry-run 到此为止

    const std::string bak = path + ".bak";
    if (!std::filesystem::exists(bak)) {
        std::error_code ec;
        std::filesystem::copy_file(path, bak, ec);   // 已有备份就不覆盖（第一次的原始件更值钱）
    }
    out.backup = bak;

    std::vector<uint8_t> outb;
    PutU32(outb, 0x314D5352u);
    PutU32(outb, (uint32_t)good.size());
    for (const auto& r : good) {
        PutU32(outb, (uint32_t)r.size());
        outb.insert(outb.end(), r.begin(), r.end());
    }
    FILE* w = FileOpenUTF8(path.c_str(), "wb");
    if (!w) { out.err = "写不进去: " + path; return false; }
    const size_t wrote = outb.empty() ? 0 : fwrite(outb.data(), 1, outb.size(), w);
    fclose(w);
    out.wrote = (wrote == outb.size());
    if (!out.wrote) { out.err = "写入不完整"; return false; }
    return true;
}

bool RmsStore::Open(const std::string& name, const std::string& dir, std::string& err)
{
    name_ = name;
    dir_ = dir;
    path_ = dir_ + "/" + SanitizeName(name) + ".rms";
    recs_.clear();
    opened_ = true;
    lastBadRec_ = 0;
    err.clear();

    FILE* f = FileOpenUTF8(path_.c_str(), "rb");
    if (!f) return true;                     // 首次打开：空库（不是错误）
    std::vector<uint8_t> all;
    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.insert(all.end(), buf, buf + n);
    fclose(f);

    size_t p = 0;
    uint32_t magic = 0, cnt = 0;
    if (!GetU32(all, p, magic) || magic != 0x314D5352u /* 'RSM1' 小端 */) {
        err = "rms 文件头不对（不是本项目格式）";
        return false;
    }
    if (!GetU32(all, p, cnt)) { err = "rms 文件截断"; return false; }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t len = 0;
        // ★ 第 499 轮：报错要说清"第几条、缺多少字节"。
        //   以前两种情况都只回一句「rms 记录截断」——用户拿着这句话没法判断是文件被拷坏、
        //   还是版本不匹配，也没法定位到底坏在哪一条。
        const int idx = (int)i + 1;
        if (!GetU32(all, p, len)) {
            lastBadRec_ = idx;
            err = "rms 记录截断（第 " + std::to_string(idx) + " 条：长度字段就读不到，文件到 " +
                  std::to_string((unsigned long long)all.size()) + " 字节就结束了）";
            recs_.clear();
            return false;
        }
        if (p + (size_t)len > all.size()) {
            const size_t have = all.size() > p ? all.size() - p : 0;
            lastBadRec_ = idx;
            err = "rms 记录截断（第 " + std::to_string(idx) + " 条：声明 " + std::to_string(len) +
                  " 字节，实际只剩 " + std::to_string((unsigned long long)have) + " 字节）";
            recs_.clear();
            return false;
        }
        recs_.emplace_back(all.begin() + (long)p, all.begin() + (long)(p + len));
        p += len;
    }
    return true;
}

int RmsStore::AddRecord(const std::vector<uint8_t>& data)
{
    if (!opened_) return 0;
    recs_.push_back(data);
    return (int)recs_.size();
}

bool RmsStore::GetRecord(int id, std::vector<uint8_t>* out) const
{
    if (!out || id < 1 || id > (int)recs_.size()) return false;
    *out = recs_[(size_t)id - 1];
    return true;
}

bool RmsStore::SetRecord(int id, const std::vector<uint8_t>& data)
{
    if (id < 1 || id > (int)recs_.size()) return false;
    recs_[(size_t)id - 1] = data;
    return true;
}

bool RmsStore::Save() const
{
    if (!opened_) return false;
    std::vector<uint8_t> out;
    PutU32(out, 0x314D5352u);
    PutU32(out, (uint32_t)recs_.size());
    for (const auto& r : recs_) {
        PutU32(out, (uint32_t)r.size());
        out.insert(out.end(), r.begin(), r.end());
    }
    FILE* f = FileOpenUTF8(path_.c_str(), "wb");
    if (!f) return false;
    const size_t w = out.empty() ? 0 : fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return w == out.size();
}

void RmsStore::Delete()
{
    remove(path_.c_str());
    recs_.clear();
    opened_ = false;
}
