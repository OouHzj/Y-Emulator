// jvm.cpp —— 字节码解释器（★ 第 150 轮：类加载器 + 跨类）
//   范围：int/引用型 + 最常用指令 + 跨类的 new / 字段 / 静态调用 / 虚拟调用。
//   **不支持的指令明确报错**（不静默跳过）——解释器"悄悄少做一件事"比崩溃更难查。
//
//   引用模型：句柄是 int（0 = null，>0 是堆数组下标+1）。堆对象两种：
//     kind=1 普通对象（data 是各实例字段的槽，按**它自己那个类**的字段顺序）
//     kind=2 int 数组（data 是元素）
//   所有字段都占一个槽（int 与引用同宽），这样 `Ljava/lang/String;` 字段也能先跑起来。
//
//   类加载：内存表 → 目录 → JAR，三条来源；加载过的类缓存在 pool 里（map 保证指针稳定）。
#include "jvm.h"
#include "classfile.h"
#include "zipfile.h"
#include "../common.h"          // FileOpenUTF8（中文路径必须走宽字符 API）

#include <cstdio>
#include <cstring>
#include <map>
#include <set>

// ★ 注意：JvmLoader 定义在全局命名空间（见 jvm.h），它的成员函数**不能写在匿名 namespace 里**，
//   否则报 "definition is not in namespace enclosing 'JvmLoader'"。
bool JvmLoader::Resolve(const std::string& name, std::vector<uint8_t>& out) const
{
    for (const auto& kv : memory) {
        if (kv.first == name) { out = kv.second; return true; }
    }
    if (!jar.empty()) {
        ZipArchive za;
        if (!ZipOpen(jar.data(), jar.size(), za)) return false;
        const std::string want = name + ".class";
        for (const auto& e : za.entries) {
            if (e.name != want) continue;
            return ZipExtract(jar.data(), jar.size(), e, out, nullptr);
        }
    }
    if (!dir.empty()) {
        const std::string path = dir + "\\" + name + ".class";
        FILE* f = FileOpenUTF8(path.c_str(), "rb");
        if (!f) return false;
        uint8_t tmp[65536];
        size_t got = 0;
        while ((got = fread(tmp, 1, sizeof(tmp), f)) > 0) out.insert(out.end(), tmp, tmp + got);
        fclose(f);
        return !out.empty();
    }
    return false;
}

namespace {

constexpr int kMaxDepth = 200;       // 调用层数上限（递归/坏字节码的兜底）
constexpr int kMaxClasses = 2048;    // 一次运行最多加载多少个类

struct HeapCell {
    int kind = 0;                    // 1 = 对象，2 = int 数组，3 = 字符串，4 = 字符串构造器
    std::string cls;                 // 对象的类（kind=1）
    std::vector<int32_t> data;
    std::string str;                 // kind=3/4：字符串内容（StringBuilder 用作缓冲）
};

// 描述符里的参数个数（int/对象/数组各算一个槽；long/double 不支持）
int ParamCount(const std::string& d)
{
    int n = 0;
    size_t i = 1;
    while (i < d.size() && d[i] != ')') {
        if (d[i] == '[') { i++; continue; }                 // 数组前缀，类型部分仍在后面
        if (d[i] == 'L') {
            const size_t e = d.find(';', i);
            i = (e == std::string::npos) ? d.size() : e + 1;
            n++;
            continue;
        }
        i++;
        n++;
    }
    return n;
}

char ReturnType(const std::string& d)
{
    const size_t rp = d.find(')');
    if (rp == std::string::npos || rp + 1 >= d.size()) return 'V';
    return d[rp + 1];
}

struct DepthGuard {
    int& d;
    explicit DepthGuard(int& x) : d(x) { d++; }
    ~DepthGuard() { d--; }
};

struct JvmImpl : JvmHostCtx {
    const JvmLoader& ld;
    std::map<std::string, ClassFile> pool;
    int64_t maxSteps = 50000000;
    int64_t steps = 0;
    int depth = 0;
    std::vector<HeapCell> heap;                                // 句柄 = 下标 + 1
    std::map<std::string, std::vector<int32_t>> statics;        // 每个类一份静态字段
    std::string printed;                                       // System.out 的累积输出
    int32_t printStreamRef = 0;                                 // System.out 那个哨兵对象
    std::set<std::string> inited;                              // 已跑过 <clinit> 的类
    JvmHost* host = nullptr;                                   // MIDP 壳等"上层"接管点
    std::string err;

    explicit JvmImpl(const JvmLoader& l) : ld(l) {}

    ClassFile* Load(const std::string& name);
    int Alloc(int kind, const std::string& cls) override;
    int NewString(const std::string& s) override;
    std::string ClassOf(int32_t ref) override;
    std::string GetString(int32_t ref) override;
    // Java 标准库的少数方法用"原生"实现顶掉（本机没有 rt.jar，也不打算要）
    bool TryNative(const std::string& cls, const std::string& declCls, const std::string& method,
                   const std::string& desc, const std::vector<int32_t>& locals,
                   bool& handled, int32_t* ret);
    HeapCell* Get(int32_t ref)
    {
        if (ref <= 0 || (size_t)ref > heap.size()) return nullptr;
        return &heap[(size_t)ref - 1];
    }
    // 顺着父类链找字段下标；找不到返回 -1
    int FieldIndex(const std::string& cls, const std::string& name, const std::string& desc);
    // declCls：**调用点声明的** owner 类（与实际接收者类型可能不同，供宿主识别库类）
    bool Call(const std::string& cls, const std::string& method, const std::string& desc,
              const std::vector<int32_t>& inLocals, int32_t* ret,
              const std::string& declCls = std::string());
};



ClassFile* JvmImpl::Load(const std::string& name)
{
    auto it = pool.find(name);
    if (it != pool.end()) return &it->second;

    if ((int)pool.size() >= kMaxClasses) { err = "加载的类太多（" + name + "）"; return nullptr; }

    ClassFile cf;
    bool ok = false;
    for (const ClassFile* p : ld.preloaded) {
        if (p && p->thisName == name) { cf = *p; ok = cf.ok; break; }
    }
    if (!ok) {
        std::vector<uint8_t> bytes;
        if (!ld.Resolve(name, bytes)) { err = "找不到类 " + name; return nullptr; }
        ok = ClassParse(bytes.data(), bytes.size(), cf);
        if (!ok) { err = "类 " + name + " 解析失败: " + cf.err; return nullptr; }
    }
    if (cf.thisName != name) { err = "类名不符：" + name + " vs " + cf.thisName; return nullptr; }
    auto res = pool.emplace(name, std::move(cf));
    ClassFile* c = &res.first->second;

    // ★ 第 151 轮：静态初始化。<clinit> 必须在"类第一次被使用"时跑一次。
    //   顺序很关键：先把类放进 pool 再跑 <clinit>，否则 <clinit> 里再引用本类会无限递归；
    //   inited 也要先插入，保证"正在初始化"的类不会被重复初始化。
    if (inited.insert(name).second) {
        for (const auto& m : c->methods) {
            if (m.name != "<clinit>") continue;
            if (m.code.empty()) continue;
            int32_t dummy = 0;
            if (!Call(name, "<clinit>", "()V", {}, &dummy)) {
                err = "静态初始化 " + name + " 失败: " + err;
                return nullptr;
            }
            break;
        }
    }
    return c;
}

int JvmImpl::NewString(const std::string& s)
{
    const int ref = Alloc(3, "java/lang/String");
    heap[(size_t)ref - 1].str = s;
    return ref;
}

// 原生实现：只覆盖"没有这些就什么都打印不出来"的那几个。
//   口径：**认识的才顶掉**，不认识一律返回 handled=false 走正常查找（找不到就报错，不糊弄）。
bool JvmImpl::TryNative(const std::string& cls, const std::string& declCls,
                    const std::string& method, const std::string& desc,
                    const std::vector<int32_t>& locals, bool& handled, int32_t* ret)
{
    handled = false;

    // ★ 第 152 轮：先让宿主（MIDP 壳）有机会接管 —— 它认的库类方法比这里多得多
    if (host) {
        int32_t hv = 0;
        const int r = host->NativeCall(*this, declCls.empty() ? cls : declCls, method, desc, locals, hv, err);
        if (r > 0) { handled = true; if (ret) *ret = hv; return true; }
        if (r < 0) { handled = true; return false; }
    }

    const int32_t self = locals.empty() ? 0 : locals[0];
    HeapCell* h = Get(self);

    auto argText = [&](size_t k, std::string& out) -> bool {
        if (k >= locals.size()) return false;
        HeapCell* a = Get(locals[k]);
        if (!a) return false;
        if (a->kind == 3) { out = a->str; return true; }
        return false;
    };

    if (cls == "java/lang/String" && h && h->kind == 3) {
        if (method == "length" && desc == "()I") {
            handled = true; if (ret) *ret = (int32_t)h->str.size(); return true;
        }
        if (method == "charAt" && desc == "(I)C") {
            handled = true;
            const int32_t i = locals.size() > 1 ? locals[1] : -1;
            if (i < 0 || (size_t)i >= h->str.size()) { err = "String.charAt 下标越界"; return false; }
            if (ret) *ret = (int32_t)(unsigned char)h->str[(size_t)i];
            return true;
        }
        if (method == "equals" && desc == "(Ljava/lang/Object;)Z") {
            handled = true;
            std::string other;
            const bool okOther = argText(1, other);
            if (ret) *ret = (okOther && other == h->str) ? 1 : 0;
            return true;
        }
        if (method == "hashCode" && desc == "()I") {
            handled = true;
            int32_t v = 0;
            for (unsigned char ch : h->str) v = v * 31 + ch;
            if (ret) *ret = v;
            return true;
        }
        if (method == "toString" && desc == "()Ljava/lang/String;") {
            handled = true; if (ret) *ret = self; return true;
        }
    }

    // System.out.print* —— 这是"能看见输出"的唯一途径
    if (cls == "java/io/PrintStream" && h && h->cls == "java/io/PrintStream") {
        if (method == "print" || method == "println") {
            const bool nl = (method == "println");
            if (desc == "()V") {
                if (nl) printed += "\n";
                handled = true;
                return true;
            }
            if (desc == "(Ljava/lang/String;)V") {
                std::string s;
                if (!argText(1, s)) { err = "println 的实参不是字符串（字符串支持尚未覆盖）"; handled = true; return false; }
                printed += s;
                if (nl) printed += "\n";
                handled = true;
                return true;
            }
            if (desc == "(I)V" || desc == "(C)V") {
                const int32_t v = locals.size() > 1 ? locals[1] : 0;
                if (desc == "(C)V") printed += (char)v;
                else printed += std::to_string((long long)v);
                if (nl) printed += "\n";
                handled = true;
                return true;
            }
            err = "不支持的 print 重载 " + desc;
            return false;
        }
    }

    // StringBuilder：J2ME 里字符串拼接全靠它
    if ((cls == "java/lang/StringBuilder" || cls == "java/lang/StringBuffer") && h && h->kind == 4) {
        if (method == "<init>" && desc == "()V") { handled = true; return true; }
        if (method == "append" && (desc == "(I)Ljava/lang/StringBuilder;" || desc == "(I)Ljava/lang/StringBuffer;")) {
            h->str += std::to_string((long long)(locals.size() > 1 ? locals[1] : 0));
            handled = true; if (ret) *ret = self; return true;
        }
        if (method == "append" && (desc == "(Ljava/lang/String;)Ljava/lang/StringBuilder;" ||
                                   desc == "(Ljava/lang/String;)Ljava/lang/StringBuffer;")) {
            std::string s;
            if (!argText(1, s)) { err = "StringBuilder.append 的实参不是字符串"; handled = true; return false; }
            h->str += s;
            handled = true; if (ret) *ret = self; return true;
        }
        if (method == "toString" && desc == "()Ljava/lang/String;") {
            handled = true; if (ret) *ret = NewString(h->str); return true;
        }
        if (method == "length" && desc == "()I") {
            handled = true; if (ret) *ret = (int32_t)h->str.size(); return true;
        }
    }
    return false;
}

int JvmImpl::Alloc(int kind, const std::string& cls)
{
    HeapCell h;
    h.kind = kind;
    h.cls = cls;
    heap.push_back(std::move(h));
    return (int)heap.size();
}

int JvmImpl::FieldIndex(const std::string& cls, const std::string& name, const std::string& desc)
{
    std::string cur = cls;
    for (int guard = 0; guard < 32 && !cur.empty(); guard++) {
        ClassFile* cf = Load(cur);
        if (!cf) return -1;
        for (size_t i = 0; i < cf->fields.size(); i++) {
            if (cf->fields[i].name == name && (desc.empty() || cf->fields[i].desc == desc)) return (int)i;
        }
        cur = cf->superName;
    }
    return -1;
}

bool JvmImpl::Call(const std::string& cls, const std::string& method, const std::string& desc,
               const std::vector<int32_t>& inLocals, int32_t* ret, const std::string& declCls)
{
    // ★ 第 151 轮：先看是不是"原生方法"（String/StringBuilder/PrintStream）。
    //   库类根本没有 class 文件可加载，必须先给原生实现一次机会。
    {
        bool handled = false;
        int32_t nv = 0;
        if (TryNative(cls, declCls, method, desc, inLocals, handled, &nv)) {
            if (ret) *ret = nv;
            return true;
        }
        if (handled) return false;      // 原生认了但出错（err 已写明原因）
    }

    ClassFile* owner = Load(cls);
    if (!owner) return false;

    // 沿父类链找方法（父类可能是"库类"、没有 class 文件 → 到此为止，不算错）
    const ClassMember* m = nullptr;
    std::string cur = cls;
    for (int guard = 0; guard < 32 && !cur.empty() && !m; guard++) {
        ClassFile* cf = Load(cur);
        if (!cf) {
            if (cur == cls) return false;
            err.clear();
            break;
        }
        for (const auto& x : cf->methods) {
            if (x.name == method && (desc.empty() || x.desc == desc)) { m = &x; break; }
        }
        if (m) break;
        cur = cf->superName;
    }
    if (!m) { err = "找不到方法 " + cls + "." + method; return false; }
    if (m->code.empty()) { err = "方法 " + method + " 没有字节码（abstract/native？）"; return false; }

    // 常量池/字段表都来自**方法真正所属的那个类**（父类方法里引用的常量属于父类）
    ClassFile* cf = owner;
    if (!cur.empty() && cur != cls) cf = Load(cur);
    if (!cf) return false;

    DepthGuard guard(depth);
    if (depth > kMaxDepth) { err = "调用层数过深（" + method + "，疑似无限递归）"; return false; }

    std::vector<int32_t> locals;
    const size_t nLocals = (m->maxLocals > 0) ? m->maxLocals : 16;
    locals.assign(nLocals + 8, 0);
    for (size_t i = 0; i < inLocals.size() && i < locals.size(); i++) locals[i] = inLocals[i];

    std::vector<int32_t> st;
    st.reserve((m->maxStack > 0) ? (size_t)m->maxStack + 16 : 48);

    auto push = [&](int32_t v) -> bool {
        if (st.size() > 8192) { err = "操作数栈溢出"; return false; }
        st.push_back(v);
        return true;
    };
    auto pop = [&](int32_t& v) -> bool {
        if (st.empty()) { err = "操作数栈下溢"; return false; }
        v = st.back(); st.pop_back();
        return true;
    };

    const std::vector<uint8_t>& c = m->code;
    size_t pc = 0;
    while (pc < c.size()) {
        if (++steps > maxSteps) { err = "指令数超上限（疑似死循环）"; return false; }
        const uint8_t op = c[pc++];
        int32_t a = 0, b = 0;
        switch (op) {
        case 0x00:                                                    // nop
            break;
        case 0x01:                                                    // aconst_null
            if (!push(0)) return false;
            break;
        // ---- 常量 ----
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08:
            if (!push((int32_t)(op - 0x03))) return false;             // iconst_m1..5
            break;
        case 0x10:                                                    // bipush
            if (pc >= c.size()) { err = "bipush 越界"; return false; }
            if (!push((int8_t)c[pc++])) return false;
            break;
        case 0x11: {                                                   // sipush
            if (pc + 1 >= c.size()) { err = "sipush 越界"; return false; }
            const int16_t v = (int16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (!push(v)) return false;
            break; }
        case 0x12: case 0x13: {                                        // ldc / ldc_w
            if (pc >= c.size()) { err = "ldc 越界"; return false; }
            uint16_t idx = c[pc];
            if (op == 0x12) { pc += 1; }
            else {
                if (pc + 1 >= c.size()) { err = "ldc_w 越界"; return false; }
                idx = (uint16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            }
            if (idx == 0 || idx >= cf->cp.size()) { err = "ldc 下标越界"; return false; }
            if (cf->cp[idx].tag == CP_String) {
                // ★ 第 151 轮：字符串常量 → 堆里一个字符串对象（内容取自 CONSTANT_Utf8）
                const std::string s = cf->Utf8((uint16_t)cf->cp[idx].a);
                if (!push(NewString(s))) return false;
                break;
            }
            if (cf->cp[idx].tag != CP_Int) { err = "ldc 只支持 int 与字符串常量（long/float 尚未支持）"; return false; }
            if (!push((int32_t)cf->cp[idx].a)) return false;
            break; }
        // ---- 局部变量 ----
        case 0x1A: case 0x1B: case 0x1C: case 0x1D:                    // iload_0..3
            if (!push(locals[op - 0x1A])) return false;
            break;
        case 0x2A: case 0x2B: case 0x2C: case 0x2D:                    // aload_0..3
            if (!push(locals[op - 0x2A])) return false;
            break;
        case 0x15: case 0x19: {                                        // iload / aload
            if (pc >= c.size()) { err = "iload/aload 越界"; return false; }
            const uint8_t i = c[pc++];
            if (i >= locals.size()) { err = "局部变量下标越界"; return false; }
            if (!push(locals[i])) return false;
            break; }
        case 0x3B: case 0x3C: case 0x3D: case 0x3E:                    // istore_0..3
            if (!pop(b)) return false;
            locals[op - 0x3B] = b;
            break;
        case 0x4B: case 0x4C: case 0x4D: case 0x4E:                    // astore_0..3
            if (!pop(b)) return false;
            locals[op - 0x4B] = b;
            break;
        case 0x36: case 0x3A: {                                        // istore / astore
            if (pc >= c.size()) { err = "istore/astore 越界"; return false; }
            const uint8_t i = c[pc++];
            if (!pop(b)) return false;
            if (i >= locals.size()) { err = "局部变量下标越界"; return false; }
            locals[i] = b;
            break; }
        case 0x84: {                                                   // iinc
            if (pc + 1 >= c.size()) { err = "iinc 越界"; return false; }
            const uint8_t i = c[pc++];
            const int8_t d = (int8_t)c[pc++];
            if (i >= locals.size()) { err = "iinc 局部变量越界"; return false; }
            locals[i] += d;
            break; }
        // ---- 算术/逻辑 ----
        case 0x60: if (!pop(b) || !pop(a) || !push(a + b)) return false; break;   // iadd
        case 0x64: if (!pop(b) || !pop(a) || !push(a - b)) return false; break;   // isub
        case 0x68: if (!pop(b) || !pop(a) || !push(a * b)) return false; break;   // imul
        case 0x6C:                                                                // idiv
            if (!pop(b) || !pop(a)) return false;
            if (b == 0) { err = "整数除零"; return false; }
            if (!push(a / b)) return false;
            break;
        case 0x70:                                                                // irem
            if (!pop(b) || !pop(a)) return false;
            if (b == 0) { err = "整数取模除零"; return false; }
            if (!push(a % b)) return false;
            break;
        case 0x74: if (!pop(a) || !push(-a)) return false; break;                 // ineg
        // 移位：Java 规定只取低 5 位（& 31），负数右移是**算术**右移
        case 0x78: if (!pop(b) || !pop(a) || !push(a << (b & 31))) return false; break;   // ishl
        case 0x7A: if (!pop(b) || !pop(a)) return false;
                   if (!push(a >> (b & 31))) return false; break;                     // ishr
        case 0x7C: if (!pop(b) || !pop(a)) return false;
                   if (!push((int32_t)((uint32_t)a >> (b & 31)))) return false; break; // iushr
        case 0x7E: if (!pop(b) || !pop(a) || !push(a & b)) return false; break;   // iand
        case 0x80: if (!pop(b) || !pop(a) || !push(a | b)) return false; break;   // ior
        case 0x82: if (!pop(b) || !pop(a) || !push(a ^ b)) return false; break;   // ixor
        // ---- 栈 ----
        case 0x57: if (!pop(a)) return false; break;                              // pop
        case 0x59: if (st.empty() || !push(st.back())) return false; break;       // dup
        // ---- 堆：对象 / 数组 ----
        case 0xBB: {                                                              // new
            if (pc + 1 >= c.size()) { err = "new 越界"; return false; }
            const uint16_t idx = (uint16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            const std::string name = cf->ClassName(idx);
            if (name.empty()) { err = "new 的类常量无效"; return false; }
            // 库类没有 class 文件，直接给"原生对象"
            if (name == "java/lang/StringBuilder" || name == "java/lang/StringBuffer") {
                if (!push(Alloc(4, name))) return false;
                break;
            }
            if (name == "java/lang/String") {
                if (!push(NewString(""))) return false;
                break;
            }
            ClassFile* target = Load(name);
            if (!target) { err = "new 无法加载类 " + name; return false; }
            const int ref = Alloc(1, name);
            heap[(size_t)ref - 1].data.assign(target->fields.size(), 0);
            if (!push(ref)) return false;
            break; }
        case 0xBC: {                                                              // newarray
            if (pc >= c.size()) { err = "newarray 越界"; return false; }
            const uint8_t atype = c[pc++];
            if (!pop(a)) return false;
            if (a < 0) { err = "newarray 长度为负"; return false; }
            if (a > 16 * 1024 * 1024) { err = "newarray 长度过大"; return false; }
            if (atype != 10) { err = "只支持 int 数组（newarray atype=10）"; return false; }
            const int ref = Alloc(2, std::string());
            heap[(size_t)ref - 1].data.assign((size_t)a, 0);
            if (!push(ref)) return false;
            break; }
        case 0xBE: {                                                              // arraylength
            if (!pop(a)) return false;
            HeapCell* h = Get(a);
            if (!h) { err = "arraylength 对 null 调用"; return false; }
            if (h->kind != 2) { err = "arraylength 的对象不是数组"; return false; }
            if (!push((int32_t)h->data.size())) return false;
            break; }
        case 0x2E: {                                                              // iaload
            if (!pop(b) || !pop(a)) return false;
            HeapCell* h = Get(a);
            if (!h) { err = "iaload 对 null 取元素"; return false; }
            if (h->kind != 2) { err = "iaload 的对象不是数组"; return false; }
            if (b < 0 || (size_t)b >= h->data.size()) { err = "数组下标越界（iaload）"; return false; }
            if (!push(h->data[(size_t)b])) return false;
            break; }
        case 0x4F: {                                                              // iastore
            int32_t ref = 0, idx2 = 0, val = 0;
            if (!pop(val) || !pop(idx2) || !pop(ref)) return false;
            HeapCell* h = Get(ref);
            if (!h) { err = "iastore 对 null 存元素"; return false; }
            if (h->kind != 2) { err = "iastore 的对象不是数组"; return false; }
            if (idx2 < 0 || (size_t)idx2 >= h->data.size()) { err = "数组下标越界（iastore）"; return false; }
            h->data[(size_t)idx2] = val;
            break; }
        // ---- 字段 ----
        case 0xB4: case 0xB5: {                                                   // getfield / putfield
            if (pc + 1 >= c.size()) { err = "字段访问越界"; return false; }
            const uint16_t idx = (uint16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (idx == 0 || idx >= cf->cp.size() || cf->cp[idx].tag != CP_Fieldref) {
                err = "字段引用常量无效"; return false;
            }
            const uint16_t ntIdx = (uint16_t)cf->cp[idx].b;
            if (ntIdx == 0 || ntIdx >= cf->cp.size() || cf->cp[ntIdx].tag != CP_NameAndType) {
                err = "NameAndType 坏"; return false;
            }
            const std::string ownerName = cf->ClassName((uint16_t)cf->cp[idx].a);
            const std::string fname = cf->Utf8((uint16_t)cf->cp[ntIdx].a);
            const std::string fdesc = cf->Utf8((uint16_t)cf->cp[ntIdx].b);
            if (op == 0xB5) { if (!pop(b)) return false; }                        // 值
            if (!pop(a)) return false;                                            // 对象引用
            HeapCell* h = Get(a);
            if (!h) { err = std::string("对 null 访问字段 ") + fname; return false; }
            if (h->kind != 1) { err = std::string("字段访问的对象不是实例：") + fname; return false; }
            const int fi = FieldIndex(h->cls.empty() ? ownerName : h->cls, fname, fdesc);
            if (fi < 0) { err = "找不到字段 " + ownerName + "." + fname; return false; }
            if ((size_t)fi >= h->data.size()) { err = "实例字段槽不足（" + fname + "）"; return false; }
            if (op == 0xB4) { if (!push(h->data[(size_t)fi])) return false; }
            else h->data[(size_t)fi] = b;
            break; }
        case 0xB2: case 0xB3: {                                                   // getstatic / putstatic
            if (pc + 1 >= c.size()) { err = "静态字段访问越界"; return false; }
            const uint16_t idx = (uint16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (idx == 0 || idx >= cf->cp.size() || cf->cp[idx].tag != CP_Fieldref) {
                err = "静态字段引用常量无效"; return false;
            }
            const uint16_t ntIdx = (uint16_t)cf->cp[idx].b;
            if (ntIdx == 0 || ntIdx >= cf->cp.size() || cf->cp[ntIdx].tag != CP_NameAndType) {
                err = "NameAndType 坏"; return false;
            }
            const std::string ownerName = cf->ClassName((uint16_t)cf->cp[idx].a);
            const std::string fname = cf->Utf8((uint16_t)cf->cp[ntIdx].a);
            const std::string fdesc = cf->Utf8((uint16_t)cf->cp[ntIdx].b);
            // ★ 第 151 轮：System.out 是个"原生哨兵"，没有 class 文件也能取
            if (op == 0xB2 && ownerName == "java/lang/System" && fname == "out") {
                if (!printStreamRef) printStreamRef = Alloc(1, "java/io/PrintStream");
                if (!push(printStreamRef)) return false;
                break;
            }
            ClassFile* ownerCf = Load(ownerName);
            if (!ownerCf) { err = "静态字段的类加载失败 " + ownerName; return false; }            int fi = -1;
            for (size_t i = 0; i < ownerCf->fields.size(); i++) {
                if (ownerCf->fields[i].name == fname && (fdesc.empty() || ownerCf->fields[i].desc == fdesc)) {
                    fi = (int)i; break;
                }
            }
            if (fi < 0) { err = "找不到静态字段 " + ownerName + "." + fname; return false; }
            std::vector<int32_t>& stv = statics[ownerName];
            if (stv.size() < ownerCf->fields.size()) stv.resize(ownerCf->fields.size(), 0);
            if (op == 0xB2) { if (!push(stv[(size_t)fi])) return false; }
            else {
                if (!pop(b)) return false;
                stv[(size_t)fi] = b;
            }
            break; }
        // ---- 跳转 ----
        case 0x99: case 0x9A: case 0x9B: case 0x9C: case 0x9D: case 0x9E: {   // ifeq..ifle
            if (pc + 1 >= c.size()) { err = "条件跳转越界"; return false; }
            const int16_t off = (int16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (!pop(a)) return false;
            bool take = false;
            switch (op) {
            case 0x99: take = (a == 0); break;
            case 0x9A: take = (a != 0); break;
            case 0x9B: take = (a < 0); break;
            case 0x9C: take = (a >= 0); break;
            case 0x9D: take = (a > 0); break;
            case 0x9E: take = (a <= 0); break;
            }
            if (take) pc = (size_t)((int64_t)pc + off);
            break; }
        case 0x9F: case 0xA0: case 0xA1: case 0xA2: case 0xA3: case 0xA4: {   // if_icmp*
            if (pc + 1 >= c.size()) { err = "比较跳转越界"; return false; }
            const int16_t off = (int16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (!pop(b) || !pop(a)) return false;
            bool take = false;
            switch (op) {
            case 0x9F: take = (a == b); break;
            case 0xA0: take = (a != b); break;
            case 0xA1: take = (a < b); break;
            case 0xA2: take = (a >= b); break;
            case 0xA3: take = (a > b); break;
            case 0xA4: take = (a <= b); break;
            }
            if (take) pc = (size_t)((int64_t)pc + off);
            break; }
        case 0xC6: case 0xC7: {                                               // ifnull / ifnonnull
            if (pc + 1 >= c.size()) { err = "空判断跳转越界"; return false; }
            const int16_t off = (int16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (!pop(a)) return false;
            const bool take = (op == 0xC6) ? (a == 0) : (a != 0);
            if (take) pc = (size_t)((int64_t)pc + off);
            break; }
        case 0xA7: {                                                          // goto
            if (pc + 1 >= c.size()) { err = "goto 越界"; return false; }
            const int16_t off = (int16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            pc = (size_t)((int64_t)pc + off);
            break; }
        // ---- 返回 ----
        case 0xAC:                                                            // ireturn
            if (!pop(a)) return false;
            if (ret) *ret = a;
            return true;
        case 0xB0:                                                            // areturn
            if (!pop(a)) return false;
            if (ret) *ret = a;
            return true;
        case 0xB1:                                                            // return
            return true;
        // ---- 调用 ----
        case 0xB8: case 0xB6: case 0xB7: {                                    // invokestatic / virtual / special
            if (pc + 1 >= c.size()) { err = "调用指令越界"; return false; }
            const uint16_t idx = (uint16_t)((c[pc] << 8) | c[pc + 1]); pc += 2;
            if (idx == 0 || idx >= cf->cp.size()) { err = "方法引用常量越界"; return false; }
            const CpEntry& me = cf->cp[idx];
            if (me.tag != CP_Methodref && me.tag != CP_InterfaceMethodref) {
                err = "方法引用常量类型不符"; return false;
            }
            const uint16_t ntIdx = (uint16_t)me.b;
            if (ntIdx == 0 || ntIdx >= cf->cp.size() || cf->cp[ntIdx].tag != CP_NameAndType) {
                err = "NameAndType 坏"; return false;
            }
            std::string ownerName = cf->ClassName((uint16_t)me.a);
            const std::string cpOwner = ownerName;          // 调用点声明的 owner（给宿主识别库类用）
            const std::string mname = cf->Utf8((uint16_t)cf->cp[ntIdx].a);
            const std::string mdesc = cf->Utf8((uint16_t)cf->cp[ntIdx].b);
            const int nargs = ParamCount(mdesc);
            std::vector<int32_t> callLocals((size_t)nargs + (op == 0xB8 ? 0 : 1), 0);
            for (int k = nargs - 1; k >= 0; k--) {
                if (!pop(callLocals[(size_t)k + (op == 0xB8 ? 0 : 1)])) return false;
            }
            if (op != 0xB8) {
                if (!pop(callLocals[0])) return false;                        // this
                HeapCell* h = Get(callLocals[0]);
                if (!h) { err = "对 null 调用方法 " + mname; return false; }
                if (!h->cls.empty()) ownerName = h->cls;                      // 按真实类型派发
            }
            int32_t sub = 0;
            if (!Call(ownerName, mname, mdesc, callLocals, &sub, cpOwner)) {
                err = "调用 " + mname + " 失败: " + err;
                return false;
            }
            const char rt = ReturnType(mdesc);
            if (rt != 'V' && !push(sub)) return false;
            break; }
        case 0xBF:
            err = "不支持 athrow（无异常机制）";
            return false;
        default: {
            char buf[96];
            snprintf(buf, sizeof(buf), "不支持的指令 0x%02X（pc=%zu）", (unsigned)op, pc - 1);
            err = buf;
            return false;
        }
        }
    }
    err = "代码跑完却没有 return（字节码可能不完整）";
    return false;
}

JvmResult Finish(JvmImpl& vm, bool ok, int32_t ret)
{
    JvmResult r;
    r.ok = ok;
    r.value = ret;
    r.steps = vm.steps;
    r.printed = vm.printed;
    r.err = ok ? std::string() : vm.err;
    return r;
}

}  // namespace

JvmResult JvmRun(const ClassFile& cf, const std::string& method,
                 const std::vector<int32_t>& args, int64_t maxSteps)
{
    if (!cf.ok) { JvmResult r; r.err = "class 无效"; return r; }
    JvmLoader ld;
    ld.preloaded.push_back(&cf);
    JvmImpl vm(ld);
    vm.maxSteps = (maxSteps > 0) ? maxSteps : 50000000;
    int32_t ret = 0;
    const bool ok = vm.Call(cf.thisName, method, "", args, &ret);
    return Finish(vm, ok, ret);
}

JvmResult JvmRunProgram(const JvmLoader& loader, const std::string& mainClass,
                        const std::string& method, const std::vector<int32_t>& args,
                        int64_t maxSteps)
{
    JvmImpl vm(loader);
    vm.maxSteps = (maxSteps > 0) ? maxSteps : 50000000;
    int32_t ret = 0;
    const bool ok = vm.Call(mainClass, method, "", args, &ret);
    return Finish(vm, ok, ret);
}

// ==================== ★ 第 152 轮：会话（跨多次调用保持堆与类池）====================

std::string JvmImpl::ClassOf(int32_t ref)
{
    HeapCell* h = Get(ref);
    return h ? h->cls : std::string();
}

std::string JvmImpl::GetString(int32_t ref)
{
    HeapCell* h = Get(ref);
    return (h && h->kind == 3) ? h->str : std::string();
}

JvmSession::JvmSession(const JvmLoader& loader, JvmHost* host)
{
    JvmImpl* impl = new JvmImpl(loader);
    impl->host = host;
    p = impl;
}

JvmSession::~JvmSession()
{
    delete static_cast<JvmImpl*>(p);
    p = nullptr;
}

JvmResult JvmSession::Call(const std::string& cls, const std::string& method,
                           const std::string& desc, const std::vector<int32_t>& locals)
{
    JvmImpl* impl = static_cast<JvmImpl*>(p);
    int32_t ret = 0;
    const bool ok = impl->Call(cls, method, desc, locals, &ret);
    return Finish(*impl, ok, ret);
}

int JvmSession::NewObject(const std::string& cls)
{
    JvmImpl* impl = static_cast<JvmImpl*>(p);
    // 库类（String/StringBuilder…）走原生分配；其余必须能加载
    if (cls == "java/lang/StringBuilder" || cls == "java/lang/StringBuffer") return impl->Alloc(4, cls);
    if (cls == "java/lang/String") return impl->NewString("");
    ClassFile* cf = impl->Load(cls);
    if (!cf) return 0;
    const int ref = impl->Alloc(1, cls);
    impl->heap[(size_t)ref - 1].data.assign(cf->fields.size(), 0);
    return ref;
}

const std::string& JvmSession::Printed() const
{
    return static_cast<JvmImpl*>(p)->printed;
}
