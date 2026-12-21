// classfile.cpp —— Java class 解析实现（★ 第 146 轮）
//   所有读操作都走 Bounds 检查的读取器：截断/伪造的 class 必须被拒绝而不是越界读。
#include "classfile.h"

#include <cstdio>
#include <cstring>

namespace {

struct Reader {
    const uint8_t* p;
    size_t n, i = 0;
    bool bad = false;
    Reader(const uint8_t* d, size_t sz) : p(d), n(sz) {}
    bool need(size_t k) { if (bad || i + k > n) { bad = true; return false; } return true; }
    uint8_t  u1() { if (!need(1)) return 0; return p[i++]; }
    uint16_t u2() { if (!need(2)) return 0; uint16_t v = (uint16_t)((p[i] << 8) | p[i + 1]); i += 2; return v; }
    uint32_t u4() { if (!need(4)) return 0; uint32_t v = ((uint32_t)p[i] << 24) | ((uint32_t)p[i+1] << 16) | ((uint32_t)p[i+2] << 8) | p[i+3]; i += 4; return v; }
    void skip(size_t k) { if (need(k)) i += k; }
};

}  // namespace

const std::string& ClassFile::Utf8(uint16_t idx) const
{
    static const std::string kEmpty;
    if (idx == 0 || idx >= cp.size()) return kEmpty;
    if (cp[idx].tag != CP_Utf8) return kEmpty;
    return cp[idx].utf8;
}

std::string ClassFile::ClassName(uint16_t classIdx) const
{
    if (classIdx == 0 || classIdx >= cp.size()) return std::string();
    if (cp[classIdx].tag != CP_Class) return std::string();
    return Utf8((uint16_t)cp[classIdx].a);
}

// 读一个 attribute：Code 属性连字节码一起留下（执行器要用），其它跳过
static void ReadAttributes(Reader& r, const ClassFile& cf, ClassMember* member, uint32_t* codeOut)
{
    const uint16_t count = r.u2();
    for (uint16_t k = 0; k < count && !r.bad; k++) {
        const uint16_t nameIdx = r.u2();
        const uint32_t len = r.u4();
        const std::string aname = cf.Utf8(nameIdx);
        if (codeOut && aname == "Code" && len >= 8 && r.need(len)) {
            const uint8_t* base = r.p + r.i;
            const uint16_t maxStack = (uint16_t)((base[0] << 8) | base[1]);
            const uint16_t maxLocals = (uint16_t)((base[2] << 8) | base[3]);
            const uint32_t codeLen = ((uint32_t)base[4] << 24) | ((uint32_t)base[5] << 16) |
                                     ((uint32_t)base[6] << 8) | base[7];
            *codeOut += codeLen;
            if (member && 8u + codeLen <= len) {
                member->maxStack = maxStack;
                member->maxLocals = maxLocals;
                member->code.assign(base + 8, base + 8 + codeLen);
            }
        }
        r.skip(len);
    }
}

static void ReadMembers(Reader& r, ClassFile& cf, std::vector<ClassMember>& out, bool isMethod)
{
    const uint16_t count = r.u2();
    for (uint16_t k = 0; k < count && !r.bad; k++) {
        ClassMember m;
        m.access = r.u2();
        m.nameIndex = r.u2();
        m.descIndex = r.u2();
        m.name = cf.Utf8(m.nameIndex);
        m.desc = cf.Utf8(m.descIndex);
        ReadAttributes(r, cf, &m, isMethod ? &cf.bytecodeBytes : nullptr);
        out.push_back(m);
    }
}

bool ClassParse(const uint8_t* data, size_t n, ClassFile& out)
{
    out = ClassFile();
    if (!data || n < 10) { out.err = "太短（不足 10 字节）"; return false; }

    Reader r(data, n);
    const uint32_t magic = r.u4();
    if (magic != 0xCAFEBABEu) {
        char b[64];
        snprintf(b, sizeof(b), "魔数不符（0x%08X，应为 0xCAFEBABE）", magic);
        out.err = b;
        return false;
    }
    out.minor = r.u2();
    out.major = r.u2();

    // ---- 常量池 ----
    const uint16_t cpCount = r.u2();
    if (r.bad || cpCount == 0) { out.err = "常量池计数非法"; return false; }
    out.cp.assign((size_t)cpCount, CpEntry());
    for (uint16_t i = 1; i < cpCount && !r.bad; i++) {
        CpEntry e;
        e.tag = r.u1();
        switch (e.tag) {
        case CP_Utf8: {
            const uint16_t len = r.u2();
            if (!r.need(len)) { out.err = "Utf8 长度越界"; return false; }
            e.utf8.assign((const char*)(r.p + r.i), len);
            e.a = len;
            r.skip(len);
            break; }
        case CP_Int: case CP_Float:
            e.a = r.u4();
            break;
        case CP_Long: case CP_Double:
            e.a = r.u4(); e.b = r.u4();
            e.wide = true;
            if (i + 1 < cpCount) { out.cp[(size_t)i + 1].tag = 0; i++; }   // 占位槽
            break;
        case CP_Class: case CP_String: case CP_MethodType:
            e.a = r.u2();
            break;
        case CP_Fieldref: case CP_Methodref: case CP_InterfaceMethodref:
        case CP_NameAndType: case CP_InvokeDynamic:
            e.a = r.u2(); e.b = r.u2();
            break;
        case CP_MethodHandle:
            e.a = r.u1(); e.b = r.u2();
            break;
        default: {
            char b[64];
            snprintf(b, sizeof(b), "未知常量池 tag %u（槽 %u）", (unsigned)e.tag, (unsigned)i);
            out.err = b;
            return false;
        }
        }
        out.cp[i] = e;
    }
    if (r.bad) { out.err = "常量池被截断"; return false; }

    // ---- 头部 ----
    out.access = r.u2();
    out.thisClass = r.u2();
    out.superClass = r.u2();
    out.thisName = out.ClassName(out.thisClass);
    out.superName = out.ClassName(out.superClass);

    const uint16_t ifCount = r.u2();
    for (uint16_t k = 0; k < ifCount && !r.bad; k++) out.interfaces.push_back(r.u2());

    ReadMembers(r, out, out.fields, false);
    ReadMembers(r, out, out.methods, true);
    if (r.bad) { out.err = "成员/属性被截断"; return false; }

    out.ok = true;
    return true;
}

std::string ClassFile::Describe() const
{
    std::string s;
    char b[256];
    snprintf(b, sizeof(b), "class %s extends %s  (major %u.%u, 常量池 %zu 项)\n",
             thisName.empty() ? "(无名)" : thisName.c_str(),
             superName.empty() ? "(无父类)" : superName.c_str(),
             (unsigned)major, (unsigned)minor, cp.size());
    s += b;
    snprintf(b, sizeof(b), "  字段 %zu 个 / 方法 %zu 个 / 字节码合计 %u 字节 / 接口 %zu 个\n",
             fields.size(), methods.size(), bytecodeBytes, interfaces.size());
    s += b;
    for (size_t i = 0; i < methods.size(); i++) {
        snprintf(b, sizeof(b), "  方法[%zu] %s%s%s\n", i,
                 methods[i].name.c_str(), methods[i].desc.c_str(),
                 methods[i].desc.empty() ? "" : "");
        s += b;
    }
    return s;
}
