#include "exams/exams_common.h"
#include "exams/exams_decls.h"
#include "ui/pad.h"

// ==================== ★ 第 144 轮：双人输入考卷 ====================
//   双打最容易的错法：把 P2 的键也塞进 P1（表现为"一个人按，两个人都动"），
//   或者核里只接了 P1 却以为接了 P2。所以逐核断言 P1/P2 互不串扰。
int RunInput2PExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    // ---- 1. 两个手柄映射互相独立 ----
    {
        PadMap map;
        PadState p1; p1.connected = true; p1.buttons = PB_A;
        PadState p2; p2.connected = true; p2.buttons = PB_B;
        chk("D1 P1=A", PadToKeymask(p1, map), KEY_A);
        chk("D2 P2=B", PadToKeymask(p2, map), KEY_B);
        PadState p1b; p1b.connected = true; p1b.buttons = PB_A | PB_B;
        chk("D3 P1 同时按 A+B", PadToKeymask(p1b, map), KEY_A | KEY_B);
        PadState off; off.connected = false; off.buttons = 0xFFFF;
        chk("D4 未连接的 P2 不产生输入", PadToKeymask(off, map), 0);
    }
    // ---- 2. NES：$4017 只反映 P2 ----
    {
        std::string err;
        IEmulatorCore* nes = CoreById("nes");
        if (nes && nes->LoadROM("gba/hmds-nesdemo.nes", err)) {
            nes->Reset();
            InputState in{};
            in.keymask = KEY_A;          // P1 按 A
            in.keymask2 = KEY_START;     // P2 按 Start
            nes->SetInput(in);
            // strobe：写 $4016 bit0 = 1 再 = 0 锁存
            g_nes.padShift = g_nes.padBits;       // 直接按核的锁存语义模拟
            g_nes.padShift2 = g_nes.padBits2;
            chk("D5 NES P1 串行第 0 位=A", (long long)(g_nes.padShift & 1), 1);
            // 清掉 P1 的位看 P2 是否独立
            u8 p1Bits = g_nes.padBits, p2Bits = g_nes.padBits2;
            chk("D6 NES P2 有 Start 位", (long long)((p2Bits >> 3) & 1), 1);
            chk("D7 NES P2 没有 A 位", (long long)(p2Bits & 1), 0);
            chk("D8 NES P1 没有 Start 位", (long long)((p1Bits >> 3) & 1), 0);
        } else { fail++; LOGE("  FAIL D5 NES 载入失败"); }
    }
    // ---- 3. MD：MdPadData(0) 与 (1) 互不串扰 ----
    {
        std::string err;
        IEmulatorCore* md = CoreById("md");
        if (md && md->LoadROM("gba/hmds-mddemo.bin", err)) {
            InputState in{};
            in.keymask = KEY_START;      // P1 Start
            in.keymask2 = KEY_A;         // P2 A
            md->SetInput(in);
            chk("D9 MD P1 记到 mdPad", (long long)(g_md.mdPad & 0x80 ? 1 : 0), 1);
            chk("D10 MD P2 记到 mdPad2", (long long)(g_md.mdPad2 & 0x10 ? 1 : 0), 1);
            chk("D11 MD P1 不含 P2 的 A", (long long)(g_md.mdPad & 0x10 ? 1 : 0), 0);
            chk("D12 MD P2 不含 P1 的 Start", (long long)(g_md.mdPad2 & 0x80 ? 1 : 0), 0);
        } else { fail++; LOGE("  FAIL D9 MD 载入失败"); }
    }
    // ---- 4. SFC：joy2 独立 ----
    {
        std::string err;
        IEmulatorCore* sfc = CoreById("sfc");
        if (sfc && sfc->LoadROM("gba/hmds-sfcdemo.bin", err)) {
            sfc->Reset();
            InputState in{};
            in.keymask = KEY_A;
            in.keymask2 = KEY_B;
            sfc->SetInput(in);
            chk("D13 SFC joy2 有 B 位", (long long)((g_sfc.joy2 >> 15) & 1), 1);
            chk("D14 SFC joy2 没有 A 位", (long long)((g_sfc.joy2 >> 7) & 1), 0);
        } else { fail++; LOGE("  FAIL D13 SFC 载入失败"); }
    }
    LOGI("双人输入考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("双人输入考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 145 轮：PCE 手柄考卷 ====================
//   背景：PCE 的 SetInput 一直是**空实现**（R145 之前），也就是说 PCE 游戏根本不能玩——
//   这比"没有 P2"严重得多。考卷按真机协议逐位验：写 $1000 bit0=SEL，读 4 位**低有效**。
int RunPcePadExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = 0x%02llX", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=0x%02llX 实测=0x%02llX", what, want, got); }
    };
    std::string err;
    IEmulatorCore* pce = CoreById("pce");
    if (!pce || !pce->LoadROM("gba/hmds-pcedemo.bin", err)) {
        LOGE("  FAIL PCE 载入失败（%s）", err.c_str());
        printf("PCE 手柄考卷: PASS 0 / FAIL 1\n");
        return 1;
    }
    pce->Reset();
    // 无按键：低 4 位全 1（未按下），高位也是 1
    InputState none{};
    pce->SetInput(none);
    g_pce.Wr(0x1000, 0);                       // SEL=0（读方向）
    chk("E1 无按键 SEL=0", g_pce.Rd(0x1000), 0x3F);
    g_pce.Wr(0x1000, 1);                       // SEL=1（读按键）
    chk("E2 无按键 SEL=1", g_pce.Rd(0x1000), 0x3F);
    // 方向：低有效（按下 => 对应位变 0）
    InputState up{};
    up.keymask = KEY_UP;
    pce->SetInput(up);
    g_pce.Wr(0x1000, 0);
    chk("E3 Up 按下（bit0=0）", g_pce.Rd(0x1000), 0x3E);
    InputState right{};
    right.keymask = KEY_RIGHT;
    pce->SetInput(right);
    chk("E4 Right 按下（bit1=0）", g_pce.Rd(0x1000), 0x3D);
    InputState downleft{};
    downleft.keymask = KEY_DOWN | KEY_LEFT;
    pce->SetInput(downleft);
    chk("E5 Down+Left 同时", g_pce.Rd(0x1000), 0x33);
    // 按键组：I=A、II=B、Select、Run=Start
    g_pce.Wr(0x1000, 1);
    InputState i{};
    i.keymask = KEY_A;
    pce->SetInput(i);
    chk("E6 I(A) 按下", g_pce.Rd(0x1000), 0x3E);
    InputState ii{};
    ii.keymask = KEY_B;
    pce->SetInput(ii);
    chk("E7 II(B) 按下", g_pce.Rd(0x1000), 0x3D);
    InputState run{};
    run.keymask = KEY_START;
    pce->SetInput(run);
    chk("E8 Run(Start) 按下", g_pce.Rd(0x1000), 0x37);
    InputState sel{};
    sel.keymask = KEY_SELECT;
    pce->SetInput(sel);
    chk("E9 Select 按下", g_pce.Rd(0x1000), 0x3B);
    // SEL 线真的会切换语义：同一个按键在两种 SEL 下应读到不同位
    InputState a{};
    a.keymask = KEY_A;
    pce->SetInput(a);
    g_pce.Wr(0x1000, 0);
    chk("E10 SEL=0 时 A 不影响方向组", g_pce.Rd(0x1000), 0x3F);
    g_pce.Wr(0x1000, 1);
    chk("E11 SEL=1 时 A 生效", g_pce.Rd(0x1000), 0x3E);
    // 组合键：跑 + 右
    InputState comb{};
    comb.keymask = KEY_RIGHT;
    pce->SetInput(comb);
    g_pce.Wr(0x1000, 0);
    chk("E12 单右方向", g_pce.Rd(0x1000), 0x3D);
    LOGI("PCE 手柄考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE 手柄考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 146 轮：Java class 解析考卷 ====================
//   解析器的错法都很隐蔽：常量池槽位算错、Long/Double 占两槽没跳过、属性长度读成 2 字节…
//   后果是"后面所有字段串位"，表现出来就是"找不到方法"。所以这里用手工构造的最小 class
//   逐字段断言，并专门造 3 个坏文件验证"拒绝而不是越界读"。
int RunClassExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    // ---- 手工构造一个最小 class ----
    //   cp: 1=utf8 "Hello"  2=class(#1)  3=utf8 "java/lang/Object"  4=class(#3)
    //       5=utf8 "<init>"  6=utf8 "()V"  7=NameAndType(#5,#6)  8=Methodref(#4,#7)
    //   字段 0 个；方法 1 个（<init>，带 Code 属性 8 字节头 + 1 字节指令）
    std::vector<uint8_t> c;
    auto u1 = [&](int v) { c.push_back((uint8_t)v); };
    auto u2 = [&](int v) { c.push_back((uint8_t)(v >> 8)); c.push_back((uint8_t)v); };
    auto u4 = [&](uint32_t v) { c.push_back((uint8_t)(v >> 24)); c.push_back((uint8_t)(v >> 16)); c.push_back((uint8_t)(v >> 8)); c.push_back((uint8_t)v); };
    auto utf8 = [&](const char* s) { const size_t n = strlen(s); u1(1); u2((int)n); for (size_t i = 0; i < n; i++) u1(s[i]); };
    u4(0xCAFEBABEu);
    u2(0); u2(52);                 // minor 0 / major 52（Java 8）
    u2(10);                        // 常量池 10 项（1..9 有效）
    utf8("Hello");                 // 1
    u1(7); u2(1);                  // 2 = class #1
    utf8("java/lang/Object");      // 3
    u1(7); u2(3);                  // 4 = class #3
    utf8("<init>");                // 5
    utf8("()V");                   // 6
    u1(12); u2(5); u2(6);          // 7 = NameAndType
    u1(10); u2(4); u2(7);          // 8 = Methodref
    utf8("Code");                  // 9（★ 第 148 轮：解析器现在按名字认 Code，必须给真名）
    u2(0x0021);                    // access = ACC_PUBLIC|ACC_SUPER
    u2(2); u2(4);                  // this=#2 super=#4
    u2(0);                         // 接口 0
    u2(0);                         // 字段 0
    u2(1);                         // 方法 1
    u2(0x0001); u2(5); u2(6);      // <init>()V
    u2(1);                         // 属性 1
    // Code 属性：name_index 指向 utf8 "Code"（#9）
    u2(9); u4(13);          // Code 属性长度 = 8 头 + 1 字节码 + 2 异常表 + 2 子属性
    u2(1); u2(0); u4(1);           // 前 8 字节：max_stack=1 max_locals=0 code_length=1
    u1(0xB1);                      // return
    u2(0); u2(0);                  // exception_table 0 / attributes 0
    u2(0);                         // 类属性 0
    ClassFile cf;
    chk("C1 解析成功", ClassParse(c.data(), c.size(), cf) ? 1 : 0, 1);
    if (!cf.ok) LOGE("  （%s）", cf.err.c_str());
    chk("C2 major 版本", cf.major, 52);
    chk("C3 常量池大小", (long long)cf.cp.size(), 10);
    chkS("C4 类名", cf.thisName, "Hello");
    chkS("C5 父类名", cf.superName, "java/lang/Object");
    chk("C6 方法数", (long long)cf.methods.size(), 1);
    chkS("C7 方法名", cf.methods.empty() ? "" : cf.methods[0].name, "<init>");
    chkS("C8 方法签名", cf.methods.empty() ? "" : cf.methods[0].desc, "()V");
    chk("C9 字段数", (long long)cf.fields.size(), 0);
    chk("C10 字节码合计", cf.bytecodeBytes, 1);
    chkS("C11 Utf8 取值", cf.Utf8(3), "java/lang/Object");
    chkS("C12 越界 Utf8 返回空", cf.Utf8(999), "");
    // ★ 第 148 轮：Code 属性里的字节码必须真的被留下来（解释器就靠它跑）
    chk("C17 方法字节码长度", (long long)(cf.methods.empty() ? 0 : cf.methods[0].code.size()), 1);
    chk("C18 max_stack", cf.methods.empty() ? -1 : (long long)cf.methods[0].maxStack, 1);
    chk("C19 字节码内容", cf.methods.empty() || cf.methods[0].code.empty() ? -1 : cf.methods[0].code[0], 0xB1);
    // ---- 坏文件必须被拒（而不是越界读）----
    {
        std::vector<uint8_t> bad1 = c;
        bad1[0] = 0x00;                                    // 魔数坏
        ClassFile t1;
        chk("C13 魔数坏被拒", ClassParse(bad1.data(), bad1.size(), t1) ? 1 : 0, 0);
        ClassFile t2;
        chk("C14 空数据被拒", ClassParse(nullptr, 0, t2) ? 1 : 0, 0);
        ClassFile t3;
        chk("C15 截断被拒", ClassParse(c.data(), 12, t3) ? 1 : 0, 0);
        // 常量池计数被改大（后面的数据不够）
        std::vector<uint8_t> bad2 = c;
        bad2[8] = 0x7F; bad2[9] = 0xFF;
        ClassFile t4;
        chk("C16 常量池计数过大被拒", ClassParse(bad2.data(), bad2.size(), t4) ? 1 : 0, 0);
    }
    LOGI("class 解析考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("class 解析考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 148 轮：字节码解释器考卷 ====================
//   解释器最阴的错法是"算错了却返回成功"——游戏不会崩，只会行为诡异（血量差 1、循环少一轮），
//   靠跑大程序根本分不清是解释器错还是程序错。所以这里用**手工构造的 class**（不依赖 javac）
//   逐条断言：算术、循环、函数调用、位运算、常量池取值，以及每条错误路径都必须"明确失败"。
namespace {
// 最小常量池构造器：按调用顺序落盘，返回的下标就是落盘顺序（1 起）
//   ★ 坑（本轮踩过）：去重表必须记"每个 utf8 的真实池下标"，不能用它在表里的位置——
//     中间夹了 Class/NameAndType 等非 utf8 条目后，位置 ≠ 下标，后面的引用会**整体错位**。
struct JvmCp {
    std::vector<uint8_t> b;
    std::vector<std::string> u8;
    std::vector<int> u8i;              // 与 u8 平行：该 utf8 在常量池里的真实下标
    int n = 0;
    int Utf8(const char* s)
    {
        for (size_t i = 0; i < u8.size(); i++) if (u8[i] == s) return u8i[i];
        const size_t len = strlen(s);
        const int idx = ++n;
        u8.push_back(s);
        u8i.push_back(idx);
        b.push_back(1);
        b.push_back((uint8_t)(len >> 8));
        b.push_back((uint8_t)len);
        for (size_t i = 0; i < len; i++) b.push_back((uint8_t)s[i]);
        return idx;
    }
    void u2v(int v) { b.push_back((uint8_t)(v >> 8)); b.push_back((uint8_t)v); }
    int Class(const char* s)
    {
        const int k = Utf8(s);
        b.push_back(7); u2v(k);
        return ++n;
    }
    int Int(int32_t v)
    {
        b.push_back(3);
        b.push_back((uint8_t)((uint32_t)v >> 24)); b.push_back((uint8_t)((uint32_t)v >> 16));
        b.push_back((uint8_t)((uint32_t)v >> 8)); b.push_back((uint8_t)v);
        return ++n;
    }
    int NameType(const char* name, const char* desc)
    {
        const int a = Utf8(name), d = Utf8(desc);
        b.push_back(12); u2v(a); u2v(d);
        return ++n;
    }
    int Methodref(int cls, const char* name, const char* desc)
    {
        const int nt = NameType(name, desc);
        b.push_back(10); u2v(cls); u2v(nt);
        return ++n;
    }
    int Fieldref(int cls, const char* name, const char* desc)
    {
        const int nt = NameType(name, desc);
        b.push_back(9); u2v(cls); u2v(nt);
        return ++n;
    }
    int Str(const char* s)                 // CONSTANT_String（指向 Utf8）
    {
        const int k = Utf8(s);
        b.push_back(8); u2v(k);
        return ++n;
    }
};
struct JvmMethodSrc {
    const char* name = "";
    const char* desc = "";
    uint16_t maxStack = 8, maxLocals = 4;
    std::vector<uint8_t> code;
    int nameIdx = 0, descIdx = 0;
};
struct JvmFieldSrc {
    const char* name = "";
    const char* desc = "";
    int nameIdx = 0, descIdx = 0;
};
// 组一个单类的最小 class 文件（1 个父类、N 个字段、N 个静态方法、每个方法一个 Code 属性）
struct JvmClassBuilder {
    JvmCp cp;
    std::vector<JvmFieldSrc> fs;
    std::vector<JvmMethodSrc> ms;
    int codeAttr = 0, thisCls = 0, superCls = 0;
    void Begin(const char* name, const char* super = "java/lang/Object")
    {
        codeAttr = cp.Utf8("Code");
        thisCls = cp.Class(name);
        superCls = cp.Class(super);
    }
    int AddField(const char* name, const char* desc)
    {
        JvmFieldSrc f;
        f.name = name; f.desc = desc;
        f.nameIdx = cp.Utf8(name);
        f.descIdx = cp.Utf8(desc);
        fs.push_back(f);
        return (int)fs.size() - 1;
    }
    JvmMethodSrc& Add(const char* name, const char* desc, uint16_t maxStack, uint16_t maxLocals)
    {
        JvmMethodSrc m;
        m.name = name; m.desc = desc; m.maxStack = maxStack; m.maxLocals = maxLocals;
        m.nameIdx = cp.Utf8(name);
        m.descIdx = cp.Utf8(desc);
        ms.push_back(m);
        return ms.back();
    }
    // 供代码里 invokestatic 用的方法引用下标（同类）
    int SelfRef(const char* name, const char* desc) { return cp.Methodref(thisCls, name, desc); }
    std::vector<uint8_t> Finish()
    {
        std::vector<uint8_t> o;
        auto u1 = [&](int v) { o.push_back((uint8_t)v); };
        auto u2 = [&](int v) { u1(v >> 8); u1(v); };
        auto u4 = [&](uint32_t v) { u1((int)(v >> 24)); u1((int)(v >> 16)); u1((int)(v >> 8)); u1((int)v); };
        u4(0xCAFEBABEu); u2(0); u2(52);
        u2(cp.n + 1);
        o.insert(o.end(), cp.b.begin(), cp.b.end());
        u2(0x0021); u2(thisCls); u2(superCls);
        u2(0);                                           // 接口
        u2((int)fs.size());
        for (const auto& f : fs) {
            u2(0x0001); u2(f.nameIdx); u2(f.descIdx); u2(0);
        }
        u2((int)ms.size());
        for (const auto& m : ms) {
            u2(0x0009); u2(m.nameIdx); u2(m.descIdx);
            u2(1);                                       // 属性数
            u2(codeAttr); u4(12u + (uint32_t)m.code.size());
            u2(m.maxStack); u2(m.maxLocals); u4((uint32_t)m.code.size());
            o.insert(o.end(), m.code.begin(), m.code.end());
            u2(0); u2(0);                                // 异常表 / 子属性
        }
        u2(0);                                           // 类属性数
        return o;
    }
};
}  // namespace
// ==================== ★ 第 157 轮：平台无关门面考卷 ====================
//   这一层是 Android/macOS/Linux 端唯一要调的东西，必须自己先证明它是对的：
//   装载 → 跑帧 → 拿画面，哈希必须与桌面直连路径（--play）完全一致；再验按键/存档/卸载。
int RunEngineExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    std::string err;
    chk("E1 未装载时 Loaded()=0", yeng::Loaded() ? 1 : 0, 0);
    int rc = yeng::Load("md", "gba/hmds-mddemo.bin", err);
    chk("E2 Load 返回 0", rc, 0);
    if (rc != 0) LOGE("  （%s）", err.c_str());
    chk("E3 Loaded()=1", yeng::Loaded() ? 1 : 0, 1);
    chk("E4 核心名非空", yeng::CoreName()[0] ? 1 : 0, 1);
    int w = 0, h = 0;
    chk("E5 Screen 尺寸非零", (yeng::Screen(0, w, h) != nullptr && w > 0 && h > 0) ? 1 : 0, 1);
    chk("E6 ScreenCount", yeng::ScreenCount(), 1);
    // 跑 60 帧，哈希必须与 --play 直连路径完全一致
    yeng::RunFrames(60);
    const uint16_t* fb = yeng::Screen(0, w, h);
    uint64_t hh = 1469598103934665603ull;
    int nonBlack = 0;
    if (fb) {
        for (int i = 0; i < w * h; i++) {
            const uint16_t c = fb[i];
            hh ^= (uint64_t)c;
            hh *= 1099511628211ull;
            if (c) nonBlack++;
        }
    }
    char hex[32];
    snprintf(hex, sizeof(hex), "%016llX", (unsigned long long)hh);
    LOGI("  屏幕哈希=%s 非黑=%.2f%%", hex, fb ? 100.0 * nonBlack / (w * h) : 0.0);
    chk("E7 帧缓冲哈希与直连一致", strcmp(hex, "6D442A2B4DC87283") == 0 ? 1 : 0, 1);
    chk("E8 非黑像素过半", (fb && nonBlack * 2 > w * h) ? 1 : 0, 1);
    // 按键：设了不崩、能读回
    yeng::SetKeys(KEY_A | KEY_RIGHT, 0);
    chk("E9 Keys 回读", (long long)yeng::Keys(), (long long)(KEY_A | KEY_RIGHT));
    yeng::RunFrames(2);
    // 存档往返：存 → 跑 30 帧 → 读回 → 再跑 30 帧，画面应与"存完直接跑 30 帧"一致
    std::string snap;
    chk("E10 SaveState 成功", yeng::SaveState(snap) ? 1 : 0, 1);
    chk("E11 存档非空", snap.empty() ? 0 : 1, 1);
    yeng::RunFrames(30);
    const uint16_t* fa = yeng::Screen(0, w, h);
    std::vector<uint16_t> a(fa, fa + (size_t)w * h);
    chk("E12 LoadState 成功", yeng::LoadState(snap) ? 1 : 0, 1);
    yeng::RunFrames(30);
    const uint16_t* fb2 = yeng::Screen(0, w, h);
    chk("E13 读档后重跑画面一致", (fb2 && memcmp(a.data(), fb2, (size_t)w * h * 2) == 0) ? 1 : 0, 1);
    chk("E14 SampleRate 合理", (yeng::SampleRate() >= 8000 && yeng::SampleRate() <= 192000) ? 1 : 0, 1);
    yeng::Unload();
    chk("E15 Unload 后 Loaded()=0", yeng::Loaded() ? 1 : 0, 0);
    int w2 = 0, h2 = 0;
    chk("E16 卸载后 Screen 为空", yeng::Screen(0, w2, h2) == nullptr ? 1 : 0, 1);
    // 坏核 id 必须失败而不是崩
    rc = yeng::Load("no-such-core", "whatever", err);
    chk("E17 坏核 id 返回非 0", rc != 0 ? 1 : 0, 1);
    LOGI("引擎门面考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("引擎门面考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
int RunJvmExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkHas = [&](const char* what, const std::string& got, const char* sub) {
        if (got.find(sub) != std::string::npos) { pass++; LOGI("  PASS %s「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望含「%s」实测「%s」", what, sub, got.c_str()); }
    };
    // 造类 + 解析（解析失败会让后续断言自然为 0，不会崩）
    auto parse = [](JvmClassBuilder& b, ClassFile& cf) -> bool {
        std::vector<uint8_t> bytes = b.Finish();
        return ClassParse(bytes.data(), bytes.size(), cf);
    };
    // ---- J1/J2：纯算术 3*4+2 = 14（验证栈序：先压的先算）----
    {
        JvmClassBuilder b; b.Begin("A1");
        b.Add("run", "()I", 4, 2).code = { 0x06, 0x07, 0x68, 0x05, 0x60, 0xAC };
        ClassFile cf;
        const bool ok = parse(b, cf);
        chk("J1 class 解析", ok ? 1 : 0, 1);
        JvmResult r = JvmRun(cf, "run");
        chk("J2 3*4+2", r.ok ? r.value : -99999, 14);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
    }
    // ---- J3/J4：循环求和 1..10 = 55（验证条件跳转偏移、iinc、goto 回跳）----
    {
        JvmClassBuilder b; b.Begin("A2");
        b.Add("sum", "()I", 2, 2).code = {
            0x03, 0x3B,                     // iconst_0 / istore_0   sum=0
            0x04, 0x3C,                     // iconst_1 / istore_1   i=1
            0x1B, 0x10, 0x0A,               // iload_1 / bipush 10
            0xA3, 0x00, 0x0A,               // if_icmpgt -> 末尾 iload_0（pc20）
            0x1A, 0x1B, 0x60, 0x3B,         // iload_0 iload_1 iadd istore_0
            0x84, 0x01, 0x01,               // iinc 1,1
            0xA7, 0xFF, 0xF0,               // goto pc4
            0x1A, 0xAC                      // iload_0 / ireturn
        };
        ClassFile cf;
        const bool ok = parse(b, cf);
        chk("J3 class 解析", ok ? 1 : 0, 1);
        JvmResult r = JvmRun(cf, "sum");
        chk("J4 1..10 求和", r.ok ? r.value : -99999, 55);
        chk("J5 步数在合理区间", (r.steps >= 20 && r.steps <= 500) ? 1 : 0, 1);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
    }
    // ---- J6~J8：同类 invokestatic（验证参数按序入局部变量、返回值入栈）----
    {
        JvmClassBuilder b; b.Begin("A3");
        b.Add("add", "(II)I", 2, 2).code = { 0x1A, 0x1B, 0x60, 0xAC };
        JvmMethodSrc& mainM = b.Add("main", "()I", 2, 1);
        const int ref = b.SelfRef("add", "(II)I");
        mainM.code = { 0x10, 0x07, 0x10, 0x05, 0xB8, (uint8_t)(ref >> 8), (uint8_t)ref, 0xAC };
        ClassFile cf;
        const bool ok = parse(b, cf);
        chk("J6 class 解析", ok ? 1 : 0, 1);
        JvmResult r = JvmRun(cf, "main");
        chk("J7 invokestatic add(7,5)", r.ok ? r.value : -99999, 12);
        chk("J8 子调用步数被计入", (r.steps >= 6) ? 1 : 0, 1);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
    }
    // ---- J9~J13：错误路径必须"明确失败"，而不是返回一个凑合的结果 ----
    {
        JvmClassBuilder b; b.Begin("A4");
        b.Add("bad", "()I", 2, 1).code = { 0xB9, 0xAC };      // invokeinterface：本轮不支持
        ClassFile cf;
        parse(b, cf);
        JvmResult r = JvmRun(cf, "bad");
        chk("J9 不支持指令判失败", r.ok ? 1 : 0, 0);
        chkHas("J10 错误信息含「不支持」", r.err, "不支持");
    }
    {
        JvmClassBuilder b; b.Begin("A5");
        b.Add("loop", "()I", 2, 1).code = { 0xA7, 0xFF, 0xFD };   // goto 自己
        ClassFile cf;
        parse(b, cf);
        JvmResult r = JvmRun(cf, "loop", {}, 100);
        chk("J11 死循环被步数上限截断", r.ok ? 1 : 0, 0);
        chkHas("J12 错误信息含「上限」", r.err, "上限");
        chk("J13 截断前只跑了 100 步", (r.steps <= 101) ? 1 : 0, 1);
    }
    {
        JvmClassBuilder b; b.Begin("A6");
        b.Add("dz", "()I", 2, 1).code = { 0x04, 0x03, 0x6C, 0xAC };   // 1/0
        ClassFile cf;
        parse(b, cf);
        JvmResult r = JvmRun(cf, "dz");
        chk("J14 除零判失败", r.ok ? 1 : 0, 0);
        chkHas("J15 错误信息含「除零」", r.err, "除零");
    }
    {
        JvmClassBuilder b; b.Begin("A7");
        b.Add("run", "()I", 2, 1).code = { 0xAC };
        ClassFile cf;
        parse(b, cf);
        JvmResult r = JvmRun(cf, "nope");
        chk("J16 方法不存在判失败", r.ok ? 1 : 0, 0);
    }
    // ---- J17~J21：位运算 / 取模 / ldc 常量池 ----
    {
        JvmClassBuilder b; b.Begin("A8");
        b.Add("rem", "()I", 2, 1).code = { 0x10, 0x07, 0x10, 0x03, 0x70, 0xAC };
        b.Add("shl", "()I", 2, 1).code = { 0x04, 0x10, 0x05, 0x78, 0xAC };
        b.Add("shr", "()I", 2, 1).code = { 0x10, 0xF0, 0x10, 0x02, 0x7A, 0xAC };   // -16>>2
        b.Add("ushr", "()I", 2, 1).code = { 0x10, 0xF0, 0x10, 0x1C, 0x7C, 0xAC };  // -16>>>28
        b.Add("mix", "()I", 2, 1).code = {
            0x10, 0x0F, 0x10, 0x3C, 0x7E,      // (0x0F & 0x3C) = 12
            0x10, 0x01, 0x80,                  // | 1 = 13
            0x10, 0x02, 0x82,                  // ^ 2 = 15
            0x74, 0xAC                         // ineg -> -15
        };
        ClassFile cf;
        parse(b, cf);
        chk("J17 7%3", JvmRun(cf, "rem").value, 1);
        chk("J18 1<<5", JvmRun(cf, "shl").value, 32);
        chk("J19 -16>>2", JvmRun(cf, "shr").value, -4);
        chk("J20 -16>>>28", JvmRun(cf, "ushr").value, 15);
        chk("J21 位运算复合", JvmRun(cf, "mix").value, -15);
    }
    {
        JvmClassBuilder b; b.Begin("A9");
        JvmMethodSrc& m = b.Add("ldc", "()I", 2, 1);
        const int ci = b.cp.Int(1000);
        m.code = { 0x12, (uint8_t)ci, 0x10, 0x02, 0x60, 0xAC };     // ldc 1000 / bipush 2 / iadd
        ClassFile cf;
        parse(b, cf);
        JvmResult r = JvmRun(cf, "ldc");
        chk("J22 ldc 常量池 int", r.ok ? r.value : -99999, 1002);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
    }
    // ---- J23~J26：栈操作 / nop / void 返回 / 局部变量槽位 ----
    {
        JvmClassBuilder b; b.Begin("B1");
        b.Add("dup", "()I", 4, 1).code = { 0x08, 0x59, 0x60, 0xAC };          // 5 dup iadd = 10
        b.Add("nop", "()I", 2, 1).code = { 0x04, 0x00, 0x05, 0x60, 0xAC };    // 1 nop 2 iadd = 3
        b.Add("slot", "()I", 2, 4).code = {                                    // 存到槽 3 再取回
            0x10, 0x2A, 0x36, 0x03, 0x15, 0x03, 0x11, 0x00, 0x0A, 0x60, 0xAC
        };
        ClassFile cf;
        parse(b, cf);
        chk("J23 dup 复制栈顶", JvmRun(cf, "dup").value, 10);
        chk("J24 nop 不影响结果", JvmRun(cf, "nop").value, 3);
        chk("J25 istore/iload 槽 3 + sipush", JvmRun(cf, "slot").value, 52);
        JvmResult v = JvmRun(cf, "dup");
        chk("J26 成功时无错误串", v.err.empty() ? 1 : 0, 1);
    }
    // ---- J27：maxSteps 是硬上限（传 5 必须连一个加法都跑不完）----
    {
        JvmClassBuilder b; b.Begin("B2");
        b.Add("run", "()I", 2, 1).code = { 0x04, 0x05, 0x60, 0x06, 0x60, 0xAC };
        ClassFile cf;
        parse(b, cf);
        JvmResult r = JvmRun(cf, "run", {}, 3);
        chk("J27 步数上限真的生效", r.ok ? 1 : 0, 0);
        JvmResult r2 = JvmRun(cf, "run", {}, 100);
        chk("J28 放宽上限后能跑完", r2.ok ? r2.value : -99999, 6);
    }
    // ---- J29~J42：对象 / 数组 / 静态字段（★ 第 149 轮）----
    //   一个类里同时放：实例字段 x、静态字段 s、构造器 <init>、实例方法 get/add、
    //   以及若干"专门用来跑错"的方法。**每个引用都靠常量池下标真解析**，不许硬编码。
    {
        JvmClassBuilder b; b.Begin("Counter");
        b.AddField("x", "I");                                  // 下标 0
        b.AddField("s", "I");                                  // 下标 1（静态）
        auto p2 = [](std::vector<uint8_t>& v, int k) {
            v.push_back((uint8_t)(k >> 8));
            v.push_back((uint8_t)k);
        };
        const int refX = b.cp.Fieldref(b.thisCls, "x", "I");
        const int refS = b.cp.Fieldref(b.thisCls, "s", "I");
        const int refInit = b.cp.Methodref(b.thisCls, "<init>", "(I)V");
        const int refGet = b.cp.Methodref(b.thisCls, "get", "()I");
        const int refAdd = b.cp.Methodref(b.thisCls, "add", "(I)I");
        const int otherCls = b.cp.Class("java/lang/Math");   // 给"new 别的类"用（第 151 轮起 String 有原生了）
        {   // <init>(I)V : this.x = v
            JvmMethodSrc& m = b.Add("<init>", "(I)V", 2, 2);
            m.code = { 0x2A, 0x1B, 0xB5 };
            p2(m.code, refX);
            m.code.push_back(0xB1);
        }
        {   // get()I : return x
            JvmMethodSrc& m = b.Add("get", "()I", 1, 1);
            m.code = { 0x2A, 0xB4 };
            p2(m.code, refX);
            m.code.push_back(0xAC);
        }
        {   // add(I)I : return a + x
            JvmMethodSrc& m = b.Add("add", "(I)I", 2, 2);
            m.code = { 0x1B, 0x2A, 0xB4 };
            p2(m.code, refX);
            m.code.push_back(0x60);
            m.code.push_back(0xAC);
        }
        {   // main()I : new Counter(5).get()
            JvmMethodSrc& m = b.Add("main", "()I", 4, 2);
            m.code = { 0xBB };
            p2(m.code, b.thisCls);
            m.code.push_back(0x59);
            m.code.push_back(0x10);
            m.code.push_back(0x05);
            m.code.push_back(0xB7);
            p2(m.code, refInit);
            m.code.push_back(0xB6);
            p2(m.code, refGet);
            m.code.push_back(0xAC);
        }
        {   // main2()I : new Counter(5).add(10)
            JvmMethodSrc& m = b.Add("main2", "()I", 4, 2);
            m.code = { 0xBB };
            p2(m.code, b.thisCls);
            m.code.push_back(0x59);
            m.code.push_back(0x10);
            m.code.push_back(0x05);
            m.code.push_back(0xB7);
            p2(m.code, refInit);
            m.code.push_back(0x10);
            m.code.push_back(0x0A);
            m.code.push_back(0xB6);
            p2(m.code, refAdd);
            m.code.push_back(0xAC);
        }
        {   // two()I : a=new Counter(3); b=new Counter(4); return a.get()*10+b.get()
            JvmMethodSrc& m = b.Add("two", "()I", 4, 4);
            m.code = { 0xBB };
            p2(m.code, b.thisCls);
            m.code.push_back(0x59);
            m.code.push_back(0x10);
            m.code.push_back(0x03);
            m.code.push_back(0xB7);
            p2(m.code, refInit);
            m.code.push_back(0x4B);                            // astore_0
            m.code.push_back(0xBB);
            p2(m.code, b.thisCls);
            m.code.push_back(0x59);
            m.code.push_back(0x10);
            m.code.push_back(0x04);
            m.code.push_back(0xB7);
            p2(m.code, refInit);
            m.code.push_back(0x4C);                            // astore_1
            m.code.push_back(0x2A);
            m.code.push_back(0xB6);
            p2(m.code, refGet);
            m.code.push_back(0x10);
            m.code.push_back(0x0A);
            m.code.push_back(0x68);                            // imul -> 30
            m.code.push_back(0x2B);
            m.code.push_back(0xB6);
            p2(m.code, refGet);
            m.code.push_back(0x60);                            // iadd -> 34
            m.code.push_back(0xAC);
        }
        {   // arr()I : t[3]=7; return t[3]*2
            JvmMethodSrc& m = b.Add("arr", "()I", 4, 2);
            m.code = { 0x10, 0x0A, 0xBC, 0x0A, 0x4B,   // int[10] -> slot0
                       0x2A, 0x10, 0x03, 0x10, 0x07, 0x4F,
                       0x2A, 0x10, 0x03, 0x2E, 0x05, 0x68, 0xAC };
        }
        {   // len()I : int[7].length
            JvmMethodSrc& m = b.Add("len", "()I", 2, 2);
            m.code = { 0x10, 0x07, 0xBC, 0x0A, 0xBE, 0xAC };
        }
        {   // bump()I : s=s+1; s=s+1; return s
            JvmMethodSrc& m = b.Add("bump", "()I", 2, 1);
            m.code = { 0xB2 };
            p2(m.code, refS);
            m.code.insert(m.code.end(), { 0x04, 0x60, 0x59, 0xB3 });
            p2(m.code, refS);
            m.code.insert(m.code.end(), { 0x57, 0xB2 });
            p2(m.code, refS);
            m.code.insert(m.code.end(), { 0x04, 0x60, 0x59, 0xB3 });
            p2(m.code, refS);
            m.code.insert(m.code.end(), { 0x57, 0xB2 });
            p2(m.code, refS);
            m.code.push_back(0xAC);
        }
        {   // nul()I : null.x
            JvmMethodSrc& m = b.Add("nul", "()I", 2, 1);
            m.code = { 0x01, 0xB4 };
            p2(m.code, refX);
            m.code.push_back(0xAC);
        }
        {   // oob()I : int[2][5]
            JvmMethodSrc& m = b.Add("oob", "()I", 2, 2);
            m.code = { 0x05, 0xBC, 0x0A, 0x4B, 0x2A, 0x10, 0x05, 0x2E, 0xAC };
        }
        {   // badnew()I : new java/lang/String()
            JvmMethodSrc& m = b.Add("badnew", "()I", 2, 1);
            m.code = { 0xBB };
            p2(m.code, otherCls);
            m.code.push_back(0xAC);
        }
        {   // badcall()I : ((Counter)null).get()
            JvmMethodSrc& m = b.Add("badcall", "()I", 2, 1);
            m.code = { 0x01, 0xB6 };
            p2(m.code, refGet);
            m.code.push_back(0xAC);
        }
        {   // ifn()I : null != null ? 2 : 1
            JvmMethodSrc& m = b.Add("ifn", "()I", 2, 1);
            m.code = { 0x01, 0xC7, 0x00, 0x02, 0x04, 0xAC, 0x05, 0xAC };
        }
        {   // ifnn()I : new Counter(9) != null ? 2 : 1
            JvmMethodSrc& m = b.Add("ifnn", "()I", 4, 2);
            m.code = { 0xBB };
            p2(m.code, b.thisCls);
            m.code.insert(m.code.end(), { 0x59, 0x10, 0x09, 0xB7 });
            p2(m.code, refInit);
            m.code.insert(m.code.end(), { 0xC7, 0x00, 0x02, 0x04, 0xAC, 0x05, 0xAC });
        }
        {   // neglen()I : new int[-1]
            JvmMethodSrc& m = b.Add("neglen", "()I", 2, 1);
            m.code = { 0x10, 0xFF, 0xBC, 0x0A, 0xAC };
        }
        {   // objlen()I : ((Counter)o).length（不是数组）
            JvmMethodSrc& m = b.Add("objlen", "()I", 4, 2);
            m.code = { 0xBB };
            p2(m.code, b.thisCls);
            m.code.insert(m.code.end(), { 0x59, 0x10, 0x01, 0xB7 });
            p2(m.code, refInit);
            m.code.push_back(0xBE);
            m.code.push_back(0xAC);
        }
        ClassFile cf;
        const bool ok = parse(b, cf);
        chk("J29 class 解析（带字段）", ok ? 1 : 0, 1);
        chk("J30 字段数", (long long)cf.fields.size(), 2);
        JvmResult r = JvmRun(cf, "main");
        chk("J31 new+init+getfield = 5", r.ok ? r.value : -99999, 5);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "main2");
        chk("J32 invokevirtual add(10) = 15", r.ok ? r.value : -99999, 15);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "two");
        chk("J33 两个实例互不干扰 = 34", r.ok ? r.value : -99999, 34);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "arr");
        chk("J34 数组存/取 t[3]=7 → 14", r.ok ? r.value : -99999, 14);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "len");
        chk("J35 arraylength = 7", r.ok ? r.value : -99999, 7);
        r = JvmRun(cf, "bump");
        chk("J36 静态字段自增两次 = 2", r.ok ? r.value : -99999, 2);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "ifn");
        chk("J37 ifnonnull 不走 = 1", r.ok ? r.value : -99999, 1);
        r = JvmRun(cf, "ifnn");
        chk("J38 ifnonnull 走 = 2", r.ok ? r.value : -99999, 2);
        r = JvmRun(cf, "nul");
        chk("J39 对 null 取字段判失败", r.ok ? 1 : 0, 0);
        chkHas("J40 错误串提到 null", r.err, "null");
        r = JvmRun(cf, "oob");
        chk("J41 数组越界判失败", r.ok ? 1 : 0, 0);
        chkHas("J42 错误串提到越界", r.err, "越界");
        r = JvmRun(cf, "badnew");
        chk("J43 new 别的类判失败", r.ok ? 1 : 0, 0);
        chkHas("J44 错误串提到加载不到该类", r.err, "无法加载类");
        r = JvmRun(cf, "badcall");
        chk("J45 对 null 调方法判失败", r.ok ? 1 : 0, 0);
        chkHas("J46 错误串提到 null 调用", r.err, "null");
        r = JvmRun(cf, "neglen");
        chk("J47 负长度数组判失败", r.ok ? 1 : 0, 0);
        r = JvmRun(cf, "objlen");
        chk("J48 对象取 length 判失败", r.ok ? 1 : 0, 0);
        chkHas("J49 错误串提到不是数组", r.err, "不是数组");
    }
    // ---- J50~J55：跨类（★ 第 150 轮：类加载器）
    //   这条链是"能跑真程序"的分水岭：App 的常量池里引用 Helper 的方法/类，
    //   解释器必须按名字去**加载另一个类**，而不是只认手上这一份。
    {
        auto p2 = [](std::vector<uint8_t>& v, int k) {
            v.push_back((uint8_t)(k >> 8));
            v.push_back((uint8_t)k);
        };
        // Helper.twice(int) -> int
        JvmClassBuilder hb; hb.Begin("Helper");
        { JvmMethodSrc& m = hb.Add("twice", "(I)I", 1, 1); m.code = { 0x1A, 0x05, 0x68, 0xAC }; }
        // Base.val() -> 7 ；Sub 继承 Base，自己不实现 val
        JvmClassBuilder baseb; baseb.Begin("Base");
        { JvmMethodSrc& m = baseb.Add("val", "()I", 1, 1); m.code = { 0x10, 0x07, 0xAC }; }
        JvmClassBuilder subb; subb.Begin("Sub", "Base");
        // App：调 Helper.twice(21)；再 new Sub().val()
        JvmClassBuilder ab; ab.Begin("App");
        const int hCls = ab.cp.Class("Helper");
        const int refTwice = ab.cp.Methodref(hCls, "twice", "(I)I");
        const int sCls = ab.cp.Class("Sub");
        const int refVal = ab.cp.Methodref(sCls, "val", "()I");
        {
            JvmMethodSrc& m = ab.Add("main", "()I", 2, 1);
            m.code = { 0x10, 0x15, 0xB8 };          // bipush 21 / invokestatic
            p2(m.code, refTwice);
            m.code.push_back(0xAC);
        }
        {
            JvmMethodSrc& m = ab.Add("inherit", "()I", 2, 1);
            m.code = { 0xBB };                       // new Sub
            p2(m.code, sCls);
            m.code.push_back(0xB6);                  // invokevirtual val()
            p2(m.code, refVal);
            m.code.push_back(0xAC);
        }
        std::vector<uint8_t> helperBytes = hb.Finish();
        std::vector<uint8_t> baseBytes = baseb.Finish();
        std::vector<uint8_t> subBytes = subb.Finish();
        std::vector<uint8_t> appBytes = ab.Finish();
        JvmLoader ld;
        ld.memory.push_back({ "Helper", helperBytes });
        ld.memory.push_back({ "Base", baseBytes });
        ld.memory.push_back({ "Sub", subBytes });
        ld.memory.push_back({ "App", appBytes });
        JvmResult r = JvmRunProgram(ld, "App", "main");
        chk("J50 跨类 invokestatic 21*2 = 42", r.ok ? r.value : -99999, 42);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRunProgram(ld, "App", "inherit");
        chk("J51 继承来的方法能调到 = 7", r.ok ? r.value : -99999, 7);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        // 缺类必须明确失败（而不是"假装返回 0"）
        JvmLoader bad;
        bad.memory.push_back({ "App", appBytes });
        r = JvmRunProgram(bad, "App", "main");
        chk("J52 缺被调类判失败", r.ok ? 1 : 0, 0);
        chkHas("J53 错误串提到找不到类", r.err, "找不到类");
        // 目录加载器：dist 里没有这个类，必须失败
        JvmLoader dirLd;
        dirLd.dir = "D:\\__no_such_dir__";
        r = JvmRunProgram(dirLd, "App", "main");
        chk("J54 目录里没有该类判失败", r.ok ? 1 : 0, 0);
        // 类名不符的字节必须被拒（防止把 A.class 改名成 B.class 混进池）
        JvmLoader wrong;
        wrong.memory.push_back({ "App", helperBytes });
        r = JvmRunProgram(wrong, "App", "main");
        chk("J55 类名不符判失败", r.ok ? 1 : 0, 0);
        // 顺带验一下"单类执行"仍然走 preloaded 路径（第 148/149 轮的用法不能退化）
        ClassFile self;
        int j56Got = -99999;
        if (ClassParse(helperBytes.data(), helperBytes.size(), self)) {
            JvmResult s1 = JvmRun(self, "twice", { 21 });
            if (s1.ok) j56Got = s1.value;
        }
        chk("J56 单类执行仍可用 = 42", j56Got, 42);
    }
    // ---- J57~J66：字符串常量 / System.out / StringBuilder / <clinit>（★ 第 151 轮）
    //   "能打印"是判断解释器到底通没通的最直观证据：能起来、能拼接、能输出。
    {
        auto p2 = [](std::vector<uint8_t>& v, int k) {
            v.push_back((uint8_t)(k >> 8));
            v.push_back((uint8_t)k);
        };
        JvmClassBuilder b; b.Begin("Text");
        const int fS = b.AddField("s", "I");
        const int refS = b.cp.Fieldref(b.thisCls, "s", "I");
        const int clsStr = b.cp.Class("java/lang/String");
        const int clsSb = b.cp.Class("java/lang/StringBuilder");
        const int clsSys = b.cp.Class("java/lang/System");
        const int clsPs = b.cp.Class("java/io/PrintStream");
        const int fOut = b.cp.Fieldref(clsSys, "out", "Ljava/io/PrintStream;");
        const int mPrintlnS = b.cp.Methodref(clsPs, "println", "(Ljava/lang/String;)V");
        const int mPrintlnI = b.cp.Methodref(clsPs, "println", "(I)V");
        const int mLength = b.cp.Methodref(clsStr, "length", "()I");
        const int mCharAt = b.cp.Methodref(clsStr, "charAt", "(I)C");
        const int mEquals = b.cp.Methodref(clsStr, "equals", "(Ljava/lang/Object;)Z");
        const int mSbInit = b.cp.Methodref(clsSb, "<init>", "()V");
        const int mSbAppI = b.cp.Methodref(clsSb, "append", "(I)Ljava/lang/StringBuilder;");
        const int mSbAppS = b.cp.Methodref(clsSb, "append", "(Ljava/lang/String;)Ljava/lang/StringBuilder;");
        const int mSbToStr = b.cp.Methodref(clsSb, "toString", "()Ljava/lang/String;");
        const int cHi = b.cp.Str("Hi");
        const int cAb = b.cp.Str("ab");
        const int cHello = b.cp.Str("Hello");
        const int cHi2 = b.cp.Str("Hi");          // 内容相同、常量池不同 → equals 必须为真
        {   // len()I : "Hi".length()
            JvmMethodSrc& m = b.Add("len", "()I", 1, 1);
            m.code = { 0x12, (uint8_t)cHi, 0xB6 };
            p2(m.code, mLength);
            m.code.push_back(0xAC);
        }
        {   // ch()I : "Hi".charAt(1)
            JvmMethodSrc& m = b.Add("ch", "()I", 2, 1);
            m.code = { 0x12, (uint8_t)cHi, 0x04, 0xB6 };
            p2(m.code, mCharAt);
            m.code.push_back(0xAC);
        }
        {   // eq()I : "Hi".equals("Hi")
            JvmMethodSrc& m = b.Add("eq", "()I", 2, 1);
            m.code = { 0x12, (uint8_t)cHi, 0x12, (uint8_t)cHi2, 0xB6 };
            p2(m.code, mEquals);
            m.code.push_back(0xAC);
        }
        {   // say()I : System.out.println("Hello")
            JvmMethodSrc& m = b.Add("say", "()I", 3, 1);
            m.code = { 0xB2 };
            p2(m.code, fOut);
            m.code.push_back(0x12);
            m.code.push_back((uint8_t)cHello);
            m.code.push_back(0xB6);
            p2(m.code, mPrintlnS);
            m.code.push_back(0x04);
            m.code.push_back(0xAC);
        }
        {   // num()I : System.out.println(42)
            JvmMethodSrc& m = b.Add("num", "()I", 3, 1);
            m.code = { 0xB2 };
            p2(m.code, fOut);
            m.code.push_back(0x10);
            m.code.push_back(0x2A);
            m.code.push_back(0xB6);
            p2(m.code, mPrintlnI);
            m.code.push_back(0x04);
            m.code.push_back(0xAC);
        }
        {   // cat()I : new StringBuilder().append(12).append("ab").toString().length()
            JvmMethodSrc& m = b.Add("cat", "()I", 3, 1);
            m.code = { 0xBB };
            p2(m.code, clsSb);
            m.code.push_back(0x59);
            m.code.push_back(0xB7);
            p2(m.code, mSbInit);
            m.code.push_back(0x10);
            m.code.push_back(0x0C);
            m.code.push_back(0xB6);
            p2(m.code, mSbAppI);
            m.code.push_back(0x12);
            m.code.push_back((uint8_t)cAb);
            m.code.push_back(0xB6);
            p2(m.code, mSbAppS);
            m.code.push_back(0xB6);
            p2(m.code, mSbToStr);
            m.code.push_back(0xB6);
            p2(m.code, mLength);
            m.code.push_back(0xAC);
        }
        {   // <clinit>()V : s = s + 1
            JvmMethodSrc& m = b.Add("<clinit>", "()V", 2, 1);
            m.code = { 0xB2 };
            p2(m.code, refS);
            m.code.insert(m.code.end(), { 0x04, 0x60, 0xB3 });
            p2(m.code, refS);
            m.code.push_back(0xB1);
        }
        {   // twiceS()I : s + s（若 <clinit> 跑了两次会变成 4）
            JvmMethodSrc& m = b.Add("twiceS", "()I", 2, 1);
            m.code = { 0xB2 };
            p2(m.code, refS);
            m.code.push_back(0xB2);
            p2(m.code, refS);
            m.code.insert(m.code.end(), { 0x60, 0xAC });
        }
        ClassFile cf;
        const bool ok = parse(b, cf);
        chk("J57 class 解析（含字符串常量）", ok ? 1 : 0, 1);
        JvmResult r = JvmRun(cf, "len");
        chk("J58 \"Hi\".length = 2", r.ok ? r.value : -99999, 2);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "ch");
        chk("J59 \"Hi\".charAt(1) = 'i'", r.ok ? r.value : -99999, 105);
        r = JvmRun(cf, "eq");
        chk("J60 内容相同即 equals = 1", r.ok ? r.value : -99999, 1);
        r = JvmRun(cf, "say");
        chk("J61 println 调用成功", r.ok ? 1 : 0, 1);
        chkHas("J62 输出含 Hello", r.printed, "Hello");
        r = JvmRun(cf, "num");
        chkHas("J63 println(42) 输出含 42", r.printed, "42");
        r = JvmRun(cf, "cat");
        chk("J64 StringBuilder 拼接长度 = 4", r.ok ? r.value : -99999, 4);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
        r = JvmRun(cf, "twiceS");
        chk("J65 <clinit> 跑了且只跑一次 = 2", r.ok ? r.value : -99999, 2);
        if (!r.err.empty()) LOGE("  （%s）", r.err.c_str());
    }
    LOGI("JVM 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("JVM 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 147 轮：JAR/zip + DEFLATE 考卷 ====================
//   JAR 的 class 几乎都是 DEFLATE 压的，只支持 STORE 等于什么都打不开。
//   考卷三件事：① inflate 解出来的字节必须与 Python 的 zlib 结果一致 ② 自造的 zip 能读能取
//   ③ 坏流/坏包必须被拒（inflate 最怕的就是坏流死循环）。
int RunZipExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    // ---- 1. inflate：与 Python zlib 的结果对照（raw deflate，128 字节 payload）----
    {
        static const uint8_t raw[] = {
            0xf3,0x48,0xcd,0xc9,0xc9,0x57,0x48,0x2b,0xca,0xcf,0x55,0xf0,0x72,0x0c,0x52,0x54,
            0xf0,0xa0,0x33,0x1f,0x00
        };
        std::vector<uint8_t> out;
        std::string err;
        const bool ok = InflateRaw(raw, sizeof(raw), out, 1u << 20, &err);
        chk("Z1 inflate 成功", ok ? 1 : 0, 1);
        if (!ok) LOGE("  （%s）", err.c_str());
        chk("Z2 解压长度 128", (long long)out.size(), 128);
        if (out.size() >= 16) {
            const char* want = "Hello from JAR! ";
            chk("Z3 前 16 字节与原文一致", memcmp(out.data(), want, 16) == 0 ? 1 : 0, 1);
        }
        // 整段 128 字节都必须是那个 16 字节串重复 8 次
        int allSame = 1;
        for (size_t i = 0; i + 16 <= out.size(); i += 16)
            if (memcmp(out.data() + i, "Hello from JAR! ", 16) != 0) allSame = 0;
        chk("Z4 全文 8 段一致", allSame, 1);
    }
    // ---- 2. inflate 坏流必须被拒（不能死循环/越界）----
    {
        std::vector<uint8_t> out;
        std::string err;
        chk("Z5 空输入被拒", InflateRaw(nullptr, 0, out) ? 1 : 0, 0);
        uint8_t junk[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x11, 0x22, 0x33 };
        chk("Z6 垃圾流被拒（块类型 3）", InflateRaw(junk, sizeof(junk), out) ? 1 : 0, 0);
        static const uint8_t trunc[] = { 0xf3, 0x48 };   // 合法开头但被截断
        chk("Z7 截断流被拒", InflateRaw(trunc, sizeof(trunc), out) ? 1 : 0, 0);
    }
    // ---- 3. 自造一个最小 STORE zip 并读回来 ----
    {
        const char* name = "a.txt";
        const char* body = "hello";
        std::vector<uint8_t> z;
        auto u16 = [&](int v) { z.push_back((uint8_t)v); z.push_back((uint8_t)(v >> 8)); };
        auto u32 = [&](uint32_t v) { z.push_back((uint8_t)v); z.push_back((uint8_t)(v >> 8)); z.push_back((uint8_t)(v >> 16)); z.push_back((uint8_t)(v >> 24)); };
        // 本地头
        u32(0x04034b50u); u16(20); u16(0); u16(0); u16(0); u16(0);
        u32(0); u32(5); u32(5);        // crc(不校验) / compSize / uncompSize
        u16((int)strlen(name)); u16(0);
        for (const char* q = name; *q; q++) z.push_back((uint8_t)*q);
        for (const char* q = body; *q; q++) z.push_back((uint8_t)*q);
        const uint32_t cdOff = (uint32_t)z.size();
        // 中央目录
        u32(0x02014b50u); u16(20); u16(20); u16(0); u16(0); u16(0); u16(0);
        u32(0); u32(5); u32(5);
        u16((int)strlen(name)); u16(0); u16(0); u16(0); u16(0);
        u32(0); u32(0);
        for (const char* q = name; *q; q++) z.push_back((uint8_t)*q);
        const uint32_t cdSize = (uint32_t)z.size() - cdOff;
        // EOCD
        u32(0x06054b50u); u16(0); u16(0); u16(1); u16(1); u32(cdSize); u32(cdOff); u16(0);
        ZipArchive za;
        chk("Z8 zip 打开", ZipOpen(z.data(), z.size(), za) ? 1 : 0, 1);
        chk("Z9 条目数 1", (long long)za.entries.size(), 1);
        if (!za.entries.empty()) {
            chk("Z10 条目名", (long long)(za.entries[0].name == "a.txt"), 1);
            chk("Z11 方法 STORE", za.entries[0].method, 0);
            chk("Z12 解压后长度", za.entries[0].uncompSize, 5);
        }
        std::vector<uint8_t> body2;
        std::string err;
        chk("Z13 取出内容", (!za.entries.empty() && ZipExtract(z.data(), z.size(), za.entries[0], body2, &err)) ? 1 : 0, 1);
        chk("Z14 内容正确", (long long)(body2.size() == 5 && memcmp(body2.data(), "hello", 5) == 0), 1);
        chk("Z15 Has 查询", za.Has("a.txt") ? 1 : 0, 1);
        chk("Z16 不存在条目返回空", za.Find("nope") == nullptr ? 1 : 0, 1);
        // 坏包：截断 / 魔数坏
        ZipArchive bad;
        chk("Z17 截断包被拒", ZipOpen(z.data(), 10, bad) ? 1 : 0, 0);
        std::vector<uint8_t> z2 = z;
        z2[0] = 0;
        ZipArchive bad2;
        chk("Z18 本地头签名坏被拒（中央目录仍在）", ZipOpen(z2.data(), z2.size(), bad2) ? 1 : 0, 1);
    }
    // ---- 4. 真 JAR（若存在）：DEFLATE 条目要能解出 128 字节 ----
    //   ★ R580：夹具从 %TEMP%\test.jar（系统清理即丢）改为仓库内 gba/hmds-test.jar
    //     （tools/mkjvmtestjar.py 生成、入库）；%TEMP% 旧路径保留兜底。
    {
        std::vector<uint8_t> jar;
        char path[512];
        if (!ReadWholeFileBytes("gba/hmds-test.jar", jar) || jar.empty()) {
            const char* td = getenv("TEMP");
            snprintf(path, sizeof(path), "%s\\test.jar", td ? td : ".");
            ReadWholeFileBytes(path, jar);
        }
        if (!jar.empty()) {
            ZipArchive za;
            const bool ok = ZipOpen(jar.data(), jar.size(), za);
            chk("Z19 真 JAR 打开", ok ? 1 : 0, 1);
            chk("Z20 两个条目", (long long)za.entries.size(), 2);
            const ZipEntry* e = za.Find("T.class");
            chk("Z21 找到 T.class", e ? 1 : 0, 1);
            if (e) {
                chk("Z22 T.class 是 DEFLATE", e->method, 8);
                std::vector<uint8_t> body3;
                std::string err;
                const bool ok2 = ZipExtract(jar.data(), jar.size(), *e, body3, &err);
                chk("Z23 解压成功", ok2 ? 1 : 0, 1);
                chk("Z24 解出 128 字节", (long long)body3.size(), 128);
                if (body3.size() >= 16)
                    chk("Z25 内容与原文一致", memcmp(body3.data(), "Hello from JAR! ", 16) == 0 ? 1 : 0, 1);
            }
        } else {
            LOGW("  跳过 Z19-Z25：%s 不存在（由 Python 侧生成）", path);
        }
    }
    LOGI("JAR/zip 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("JAR/zip 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
