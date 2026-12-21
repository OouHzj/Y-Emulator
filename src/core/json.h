// ============================================================================
// json.h —— 极简 JSON 读写（第 74 轮，为「金手指长期记忆库」提供落盘原语）
//   设计口径：
//     · **保序对象**（obj 是 vector<pair>）⇒ 写盘结果稳定，跨轮 diff 友好；
//     · 读侧宽容：容忍 `//` 行注释、容忍数字/字符串互换（`asI64` 两种都吃）；
//     · 中文一律 **UTF-8 原样输出**（不转 \uXXXX），记忆库要给人手工编辑；
//     · 不支持的字段读时忽略 ⇒ 格式可向后兼容地加字段。
//   不做的事：不校验 RFC、不支持制表符外的控制字符转义输入、不做 schema。够用即可。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ };
    Type type = NUL;
    bool bl = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    // ---- 构造 ----
    static Json S(const std::string& v)  { Json j; j.type = STR; j.str = v; return j; }
    static Json N(double v)              { Json j; j.type = NUM; j.num = v; return j; }
    static Json U(uint64_t v)            { Json j; j.type = NUM; j.num = (double)v; return j; }
    static Json B(bool v)                { Json j; j.type = BOOL; j.bl = v; return j; }
    static Json A()                      { Json j; j.type = ARR; return j; }
    static Json O()                      { Json j; j.type = OBJ; return j; }

    bool isObj() const { return type == OBJ; }
    bool isArr() const { return type == ARR; }
    bool isStr() const { return type == STR; }
    bool isNum() const { return type == NUM; }

    // ---- 写侧 ----
    Json& operator[](const char* k);                       // obj：取（无则建）
    void push(const Json& v) { type = ARR; arr.push_back(v); }
    void set(const char* k, const std::string& v) { (*this)[k] = S(v); }
    void set(const char* k, uint64_t v)           { (*this)[k] = U(v); }
    void set(const char* k, int v)                { (*this)[k] = N((double)v); }

    // ---- 读侧（缺失/类型不符 ⇒ 返回默认值，绝不抛）----
    const Json* at(const char* k) const;
    std::string asStr(const char* dflt = "") const;
    long long   asI64(long long dflt = 0) const;           // NUM 取整；STR 按 base 0 解析（支持 0x）
    uint32_t    asU32(uint32_t dflt = 0) const;
    bool        asBool(bool dflt = false) const;

    std::string dump(int indent = 2) const;

  private:
    void dumpTo(std::string& out, int indent, int depth) const;
};

// 解析整份文本；失败时 err 带行列线索
bool JsonParse(const std::string& text, Json& out, std::string& err);

// 便捷：字符串转义/去转义（给 note 之类单行字段用）
std::string JsonEscape(const std::string& s);
