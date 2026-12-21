// ============================================================================
// classfile.h —— ★ 第 146 轮：Java class 文件解析（J2ME 预研第 1 步）
//
//   为什么要先做这一步：跑 MIDlet 的前提是"能把 class 读懂"——常量池、方法表、Code 属性。
//   这一步做错，后面解释器写得再对也是错的（症状是"莫名其妙找不到方法/字段"）。
//
//   本轮只做**只读解析**（不执行、不解 JAR）：解析结果供 `--class-info` 打印与考卷断言。
//   刻意不做的事：不校验字节码语义、不解析全部 attribute 内容（只记长度与少数关键项）。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum CpTag {
    CP_Utf8 = 1, CP_Int = 3, CP_Float = 4, CP_Long = 5, CP_Double = 6,
    CP_Class = 7, CP_String = 8, CP_Fieldref = 9, CP_Methodref = 10,
    CP_InterfaceMethodref = 11, CP_NameAndType = 12, CP_MethodHandle = 15,
    CP_MethodType = 16, CP_InvokeDynamic = 18
};

struct CpEntry {
    uint8_t tag = 0;
    uint32_t a = 0, b = 0;      // 按 tag 解释：Utf8 的 a = 字符串表下标；Class 的 a = name_index…
    std::string utf8;           // tag == CP_Utf8 时的内容
    bool wide = false;          // Long/Double 占两个槽（第二个槽是占位）
};

struct ClassMember {
    uint16_t access = 0;
    uint16_t nameIndex = 0, descIndex = 0;
    std::string name, desc;
    uint32_t codeLength = 0;    // Code 属性长度（有就记，无则 0）
    // ★ 第 148 轮：为了能真正执行，保留 Code 属性里的字节码本体
    std::vector<uint8_t> code;
    uint16_t maxStack = 0, maxLocals = 0;
};

struct ClassFile {
    uint16_t minor = 0, major = 0;
    uint16_t access = 0;
    uint16_t thisClass = 0, superClass = 0;
    std::string thisName, superName;
    std::vector<CpEntry> cp;              // cp[0] 恒空（Java 常量池从 1 开始）
    std::vector<uint16_t> interfaces;
    std::vector<ClassMember> fields;
    std::vector<ClassMember> methods;
    uint32_t bytecodeBytes = 0;           // 所有方法的 Code 长度和（"这个类有多大"的粗量）
    bool ok = false;
    std::string err;

    // 取常量池里的 UTF-8（越界/类型不符返回空串，不抛不崩）
    const std::string& Utf8(uint16_t idx) const;
    // 取 Class 条目指向的类名（内部名，如 "java/lang/Object"）
    std::string ClassName(uint16_t classIdx) const;
    std::string Describe() const;         // 供 --class-info 打印
};

// 解析一段 class 字节；失败时 ok=false 且 err 写明原因（不崩、不读越界）
bool ClassParse(const uint8_t* data, size_t n, ClassFile& out);
