// ============================================================================
// json.cpp —— 见 json.h（第 74 轮）
// ============================================================================
#include "json.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

// ---------------------------------------------------------------- 读侧
const Json* Json::at(const char* k) const
{
    if (type != OBJ) return nullptr;
    for (const auto& kv : obj) if (kv.first == k) return &kv.second;
    return nullptr;
}

Json& Json::operator[](const char* k)
{
    if (type != OBJ) { type = OBJ; }
    for (auto& kv : obj) if (kv.first == k) return kv.second;
    obj.emplace_back(std::string(k), Json{});
    return obj.back().second;
}

std::string Json::asStr(const char* dflt) const
{
    if (type == STR) return str;
    if (type == NUM) {                      // 数字读成字符串（整数不留 .0）
        char b[32];
        if (num == std::floor(num) && std::fabs(num) < 1e15) snprintf(b, sizeof(b), "%lld", (long long)num);
        else snprintf(b, sizeof(b), "%g", num);
        return b;
    }
    return dflt;
}

long long Json::asI64(long long dflt) const
{
    if (type == NUM) return (long long)llround(num);
    if (type == BOOL) return bl ? 1 : 0;
    if (type == STR && !str.empty()) {
        char* e = nullptr;
        long long v = strtoll(str.c_str(), &e, 0);      // base 0 ⇒ 认 0x
        if (e && e != str.c_str()) return v;
    }
    return dflt;
}

uint32_t Json::asU32(uint32_t dflt) const { return (uint32_t)(uint64_t)asI64((long long)dflt); }

bool Json::asBool(bool dflt) const
{
    if (type == BOOL) return bl;
    if (type == NUM) return num != 0;
    if (type == STR) return str == "true" || str == "1" || str == "yes";
    return dflt;
}

namespace {
struct Reader {
    const char* s; size_t n, i = 0;
    std::string& err;
    bool fail(const char* m) { err = std::string(m) + "（位置 " + std::to_string(line()) + ":" + std::to_string(col()) + "）"; return false; }
    int  line() const { int l = 1; for (size_t k = 0; k < i && k < n; k++) if (s[k] == '\n') l++; return l; }
    int  col() const { int c = 0; for (size_t k = i; k-- > 0;) { if (s[k] == '\n') break; c++; } return c; }
    void ws() {
        for (;;) {
            while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
            if (i + 1 < n && s[i] == '/' && s[i + 1] == '/') {            // 行注释
                while (i < n && s[i] != '\n') i++;
                continue;
            }
            if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') {            // 块注释
                i += 2;
                while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++;
                if (i + 1 < n) i += 2;
                continue;
            }
            return;
        }
    }
    bool value(Json& out, int depth) {
        if (depth > 64) return fail("嵌套过深");
        ws();
        if (i >= n) return fail("意外的结尾");
        char c = s[i];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') { out.type = Json::STR; return stringLit(out.str); }
        if (!strncmp(s + i, "true", 4)  && i + 4 <= n) { out.type = Json::BOOL; out.bl = true;  i += 4; return true; }
        if (!strncmp(s + i, "false", 5) && i + 5 <= n) { out.type = Json::BOOL; out.bl = false; i += 5; return true; }
        if (!strncmp(s + i, "null", 4)  && i + 4 <= n) { out.type = Json::NUL; i += 4; return true; }
        return number(out);
    }
    bool stringLit(std::string& dst) {
        if (s[i] != '"') return fail("期望字符串");
        i++;
        dst.clear();
        while (i < n) {
            char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') { if (c == '\n') return fail("字符串里有裸换行"); dst.push_back(c); continue; }
            if (i >= n) return fail("转义未完");
            char e = s[i++];
            switch (e) {
                case '"': dst.push_back('"');  break;
                case '\\': dst.push_back('\\'); break;
                case '/': dst.push_back('/');  break;
                case 'b': dst.push_back('\b'); break;
                case 'f': dst.push_back('\f'); break;
                case 'n': dst.push_back('\n'); break;
                case 'r': dst.push_back('\r'); break;
                case 't': dst.push_back('\t'); break;
                case 'u': {
                    if (i + 4 > n) return fail("\\u 位数不足");
                    unsigned cp = 0;
                    for (int k = 0; k < 4; k++) {
                        char h = s[i + k];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                        else return fail("\\u 十六进制非法");
                    }
                    i += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= n && s[i] == '\\' && s[i + 1] == 'u') {
                        unsigned lo = 0;
                        if (sscanf(s + i + 2, "%4x", &lo) == 1 && lo >= 0xDC00 && lo < 0xE000) {
                            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                            i += 6;
                        }
                    }
                    if (cp < 0x80) dst.push_back((char)cp);
                    else if (cp < 0x800) { dst.push_back((char)(0xC0 | (cp >> 6))); dst.push_back((char)(0x80 | (cp & 0x3F))); }
                    else if (cp < 0x10000) { dst.push_back((char)(0xE0 | (cp >> 12))); dst.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); dst.push_back((char)(0x80 | (cp & 0x3F))); }
                    else { dst.push_back((char)(0xF0 | (cp >> 18))); dst.push_back((char)(0x80 | ((cp >> 12) & 0x3F))); dst.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); dst.push_back((char)(0x80 | (cp & 0x3F))); }
                    break;
                }
                default: return fail("未知转义");
            }
        }
        return fail("字符串未闭合");
    }
    bool number(Json& out) {
        const char* b = s + i;
        char* e = nullptr;
        double v = strtod(b, &e);
        if (e == b) return fail("不是合法值");
        out.type = Json::NUM; out.num = v; i += (size_t)(e - b);
        return true;
    }
    bool object(Json& out, int depth) {
        out.type = Json::OBJ; i++;                        // '{'
        ws();
        if (i < n && s[i] == '}') { i++; return true; }
        for (;;) {
            ws();
            std::string k;
            if (!stringLit(k)) return false;
            ws();
            if (i >= n || s[i] != ':') return fail("键后缺冒号");
            i++;
            Json v;
            if (!value(v, depth + 1)) return false;
            out.obj.emplace_back(std::move(k), std::move(v));
            ws();
            if (i < n && s[i] == ',') { i++; continue; }
            if (i < n && s[i] == '}') { i++; return true; }
            return fail("对象未闭合");
        }
    }
    bool array(Json& out, int depth) {
        out.type = Json::ARR; i++;                        // '['
        ws();
        if (i < n && s[i] == ']') { i++; return true; }
        for (;;) {
            Json v;
            if (!value(v, depth + 1)) return false;
            out.arr.push_back(std::move(v));
            ws();
            if (i < n && s[i] == ',') { i++; continue; }
            if (i < n && s[i] == ']') { i++; return true; }
            return fail("数组未闭合");
        }
    }
};
}

bool JsonParse(const std::string& text, Json& out, std::string& err)
{
    err.clear();
    const char* s = text.c_str();
    Reader r{ s, text.size(), 0, err };
    if (!r.value(out, 0)) return false;
    r.ws();
    if (r.i < r.n) { err = "文档尾部有多余内容（位置 " + std::to_string(r.line()) + "）"; return false; }
    return true;
}

// ---------------------------------------------------------------- 写侧
std::string JsonEscape(const std::string& s)
{
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back((char)c); }
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04X", c); o += b; }
        else o.push_back((char)c);                        // UTF-8 原样（中文可读）
    }
    return o;
}

void Json::dumpTo(std::string& out, int indent, int depth) const
{
    auto pad = [&](int d) { if (indent > 0) { out.push_back('\n'); for (int k = 0; k < d * indent; k++) out.push_back(' '); } };
    char nb[40];
    switch (type) {
        case NUL:  out += "null"; break;
        case BOOL: out += bl ? "true" : "false"; break;
        case NUM:
            if (num == std::floor(num) && std::fabs(num) < 1e15) snprintf(nb, sizeof(nb), "%lld", (long long)num);
            else snprintf(nb, sizeof(nb), "%.12g", num);
            out += nb;
            break;
        case STR:  out.push_back('"'); out += JsonEscape(str); out.push_back('"'); break;
        case ARR:
            if (arr.empty()) { out += "[]"; break; }
            out.push_back('[');
            for (size_t k = 0; k < arr.size(); k++) {
                if (k) out.push_back(',');
                pad(depth + 1);
                arr[k].dumpTo(out, indent, depth + 1);
            }
            pad(depth);
            out.push_back(']');
            break;
        case OBJ:
            if (obj.empty()) { out += "{}"; break; }
            out.push_back('{');
            for (size_t k = 0; k < obj.size(); k++) {
                if (k) out.push_back(',');
                pad(depth + 1);
                out.push_back('"'); out += JsonEscape(obj[k].first); out += "\": ";
                obj[k].second.dumpTo(out, indent, depth + 1);
            }
            pad(depth);
            out.push_back('}');
            break;
    }
}

std::string Json::dump(int indent) const
{
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}
