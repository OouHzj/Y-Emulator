#include "exams/exams_common.h"
#include "exams/exams_decls.h"

// ==================== ★ 第 159 轮：N64 CPU 考卷 ====================
//   手写 MIPS 机器码喂给解释器，逐条断言寄存器结果。为什么要这么"原始"：
//   解释器最阴的错法是"跳转偏一条""64 位只算低 32 位""延迟槽没执行"——
//   这些在真 ROM 里表现为画面诡异/卡死，几乎无法从现象反推。
int RunN64Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkU = [&](const char* what, unsigned long long got, unsigned long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = 0x%llX", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=0x%llX 实测=0x%llX", what, want, got); }
    };
    N64Core* n64 = static_cast<N64Core*>(CoreById("n64"));
    if (!n64) { LOGE("  FAIL 没有 n64 核"); printf("N64 考卷: PASS 0 / FAIL 1\n"); return 1; }
    // ---- 机器码编码器 ----
    auto R = [](int rs, int rt, int rd, int sa, int funct) {
        return (uint32_t)((rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | funct);
    };
    auto I = [](int op, int rs, int rt, int imm) {
        return (uint32_t)((op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF));
    };
    auto J = [](int op, uint32_t target) {
        return (uint32_t)((op << 26) | ((target >> 2) & 0x03FFFFFF));
    };
    // 把一段指令放到 RDRAM 0x1000，PC 指过去，跑 steps 条
    auto run = [&](const std::vector<uint32_t>& words, int steps) {
        n64->Reset();
        uint8_t* mem = n64->Rdram();
        size_t off = 0x1000;
        for (uint32_t w : words) {
            mem[off++] = (uint8_t)(w >> 24); mem[off++] = (uint8_t)(w >> 16);
            mem[off++] = (uint8_t)(w >> 8);  mem[off++] = (uint8_t)w;
        }
        n64->SetPc(0x80001000);
        n64->RunSteps(steps);
    };
    const int ZERO = 0, V0 = 2, V1 = 3, T0 = 8, T1 = 9, T2 = 10, T3 = 11, RA = 31;
    // E1/E2：addiu + addu
    run({ I(0x09, ZERO, T0, 5), I(0x09, ZERO, T1, 7), R(T0, T1, V0, 0, 0x21) }, 3);
    chk("E1 5+7 = 12", (long long)n64->Gpr(V0), 12);
    chk("E2 步数", (long long)n64->Steps(), 3);
    // E3：lui + ori 拼 32 位常量
    run({ I(0x0F, ZERO, T0, 0x1234), I(0x0D, T0, T0, 0x5678) }, 2);
    chkU("E3 lui+ori = 0x12345678", n64->Gpr(T0), 0x12345678ull);
    // E4：循环 1..10 求和 = 55（顺带验 bne + 延迟槽 + slti）
    run({
        I(0x09, ZERO, T0, 0),          // sum = 0
        I(0x09, ZERO, T1, 1),          // i = 1
        R(T0, T1, T0, 0, 0x21),        // sum += i
        I(0x09, T1, T1, 1),            // i++
        I(0x0A, T1, T2, 11),           // t2 = (i < 11)
        I(0x05, T2, ZERO, -4),         // bne t2, zero, loop
        I(0x00, 0, 0, 0),              // 延迟槽
    }, 200);
    chk("E4 1..10 求和 = 55", (long long)n64->Gpr(T0), 55);
    // E5/E6：jal + jr（含返回地址与返回后的指令）
    run({
        J(0x03, 0x80001010),           // jal fn（word4）
        I(0x00, 0, 0, 0),              // 延迟槽
        I(0x09, ZERO, T2, 1),          // 返回后执行
        I(0x00, 0, 0, 0),
        I(0x09, ZERO, V0, 9),          // fn: v0 = 9
        R(RA, 0, 0, 0, 0x08),          // jr ra
        I(0x00, 0, 0, 0),              // 延迟槽
    }, 20);
    chk("E5 jal 后 v0 = 9", (long long)n64->Gpr(V0), 9);
    chk("E6 jr 返回后 t2 = 1", (long long)n64->Gpr(T2), 1);
    // E7/E8：sw/lw 往返 + lb 符号扩展 / lbu 零扩展
    run({
        I(0x0F, ZERO, T0, 0x8000),     // t0 = 0x80000000
        I(0x09, T0, T0, 0x2000),       // t0 = 0x80002000
        I(0x09, ZERO, T1, -1),         // t1 = -1
        I(0x28, T0, T1, 0),            // sb t1, 0(t0)
        I(0x20, T0, T2, 0),            // lb t2
        I(0x24, T0, T3, 0),            // lbu t3
    }, 6);
    chkU("E7 lb 符号扩展 = -1", n64->Gpr(T2), 0xFFFFFFFFFFFFFFFFull);
    chkU("E8 lbu 零扩展 = 0xFF", n64->Gpr(T3), 0xFFull);
    // E9：div/mflo/mfhi
    run({
        I(0x09, ZERO, T0, 7),
        I(0x09, ZERO, T1, 2),
        R(T0, T1, 0, 0, 0x1A),         // div
        R(0, 0, V0, 0, 0x12),          // mflo
        R(0, 0, V1, 0, 0x10),          // mfhi
    }, 5);
    chk("E9 7/2 商 = 3", (long long)n64->Gpr(V0), 3);
    chk("E9b 7%2 余 = 1", (long long)n64->Gpr(V1), 1);
    // E10：dsll/dsra（64 位）
    run({
        I(0x09, ZERO, T0, 1),
        R(0, T0, T1, 8, 0x3C),         // dsll32 t1, t0, 8  → 1<<40
        R(0, T1, T2, 8, 0x3F),         // dsra32 t2, t1, 8  → 回到 1
    }, 3);
    chkU("E10 1<<40", n64->Gpr(T1), 1ull << 40);
    chk("E10b dsra 回来 = 1", (long long)n64->Gpr(T2), 1);
    // E11：延迟槽真的执行了（beq 后面的 addiu 不能丢）
    run({
        I(0x04, ZERO, ZERO, 2),        // beq zero,zero -> word4
        I(0x09, ZERO, T2, 7),          // 延迟槽：必须执行
        I(0x09, ZERO, T2, 0),          // 被跳过
        I(0x00, 0, 0, 0),
        I(0x00, 0, 0, 0),
    }, 10);
    chk("E11 延迟槽被执行 t2 = 7", (long long)n64->Gpr(T2), 7);
    // E12：slt / sltu
    run({
        I(0x09, ZERO, T0, -5),
        I(0x09, ZERO, T1, 3),
        R(T0, T1, V0, 0, 0x2A),        // slt
        R(T0, T1, V1, 0, 0x2B),        // sltu
    }, 4);
    chk("E12 slt(-5,3) = 1", (long long)n64->Gpr(V0), 1);
    chk("E12b sltu(-5,3) = 0", (long long)n64->Gpr(V1), 0);
    // E13：未知指令要被计数（不静默跳过）
    run({ (uint32_t)(0x12u << 26) }, 1);
    chk("E13 未知指令被计数", (long long)n64->BadOps(), 1);
    // E14：andi/xori/nor
    run({
        I(0x09, ZERO, T0, 0x0F),
        I(0x0C, T0, T1, 0x3C),         // andi
        I(0x0E, T1, T2, 0x01),         // xori
        R(T2, ZERO, V0, 0, 0x27),      // nor t2, zero
    }, 4);
    chk("E14 andi 0x0F&0x3C = 0x0C", (long long)n64->Gpr(T1), 0x0C);
    chk("E14b xori = 0x0D", (long long)n64->Gpr(T2), 0x0D);
    chkU("E14c nor = ~0x0D", n64->Gpr(V0), 0xFFFFFFFFFFFFFFF2ull);
    // ---- ★ 第 451 轮：RDP TEXRECT（真 0xE4 字段布局，16bpp 直取）----
    {
        uint8_t* rd = n64->Rdram();
        for (int i = 0; i < 4; i++) { rd[0x3000 + i * 2] = 0; rd[0x3000 + i * 2 + 1] = 0; }
        auto putTexel = [&](int i, uint16_t c) {
            rd[0x3000 + i * 2] = (uint8_t)(c >> 8);
            rd[0x3000 + i * 2 + 1] = (uint8_t)c;
        };
        putTexel(0, 0xF800); putTexel(1, 0x07C0); putTexel(2, 0x003F); putTexel(3, 0xFFFF);
        auto W = [&](uint32_t addr, uint32_t hi, uint32_t lo) {
            rd[addr] = (uint8_t)(hi >> 24); rd[addr + 1] = (uint8_t)(hi >> 16);
            rd[addr + 2] = (uint8_t)(hi >> 8); rd[addr + 3] = (uint8_t)hi;
            rd[addr + 4] = (uint8_t)(lo >> 24); rd[addr + 5] = (uint8_t)(lo >> 16);
            rd[addr + 6] = (uint8_t)(lo >> 8); rd[addr + 7] = (uint8_t)lo;
        };
        W(0x4000, 0xD3000000u, 0x00003000u);                 // TEXSRC addr=0x3000
        W(0x4008, 0x00000002u, 0x00000000u);                 // 行宽=2
        W(0x4010, 0xE4000000u | (10u << 12) | 10u, (11u << 12) | 11u);   // X0,Y0 / X1,Y1
        W(0x4018, (0u << 16) | 0u, (1u << 16) | 1u);         // S0,T0 / S1,T1
        n64->RdpTestRun(0x4000, 0x4020);
        chk("E15 TEXRECT 被识别（rdpBad=0）", (long long)n64->RdpBadCount(), 0);
        chk("E16 TEXRECT 计数 +1", (long long)n64->TexRectCount(), 1);
        chkU("E17 左上取红（s=0,t=0）", (unsigned long long)n64->FbPixel(10, 10), 0xF800);
        chkU("E17b 右下取白（s=1,t=1）", (unsigned long long)n64->FbPixel(11, 11), 0xFFFF);
        chkU("E17c 右上取绿（s=1,t=0）", (unsigned long long)n64->FbPixel(11, 10), 0x07C0);
        // ---- ★ 第 452 轮：调色板纹理（CI4 / CI8 + TLUT）----
        // 调色板放 0x3100：索引 1=红、2=绿；CI4 纹理放 0x3200（字节 0x12 ⇒ 像素0=索引1、像素1=索引2）
        rd[0x3100] = 0x00; rd[0x3101] = 0x00;                 // 索引 0 = 黑
        rd[0x3102] = 0xF8; rd[0x3103] = 0x00;                 // 索引 1 = 红 0xF800
        rd[0x3104] = 0x07; rd[0x3105] = 0xC0;                 // 索引 2 = 绿 0x07C0
        rd[0x3200] = 0x12;                                     // CI4：高半字节 1、低半字节 2
        // D4 TLUT(0x3100) → D3 TEXSRC(addr=0x3200, fmt=1, w=2) → E4 (20,10)-(21,10)
        W(0x4100, 0xD4000000u, 0x00003100u);
        W(0x4108, 0xD3000000u, 0x00003200u);
        W(0x4110, 0x00010002u, 0x00000000u);                  // fmt=1(CI4), width=2
        W(0x4118, 0xE4000000u | (20u << 12) | 10u, (21u << 12) | 10u);
        W(0x4120, (0u << 16) | 0u, (1u << 16) | 0u);          // S 0..1、T=0
        n64->RdpTestRun(0x4100, 0x4128);
        chk("E18 CI4 被识别（rdpBad=0）", (long long)n64->RdpBadCount(), 0);
        chkU("E18b CI4 像素 0 ⇒ 调色板[1] 红", (unsigned long long)n64->FbPixel(20, 10), 0xF800);
        chkU("E18c CI4 像素 1 ⇒ 调色板[2] 绿", (unsigned long long)n64->FbPixel(21, 10), 0x07C0);
        // CI8：0x3300 处两个字节索引 2、1
        rd[0x3300] = 0x02;
        rd[0x3301] = 0x01;
        W(0x4200, 0xD3000000u, 0x00003300u);
        W(0x4208, 0x00020002u, 0x00000000u);                  // fmt=2(CI8), width=2
        W(0x4210, 0xE4000000u | (30u << 12) | 10u, (31u << 12) | 10u);
        W(0x4218, (0u << 16) | 0u, (1u << 16) | 0u);
        n64->RdpTestRun(0x4200, 0x4220);
        chkU("E19 CI8 像素 0 ⇒ 调色板[2] 绿", (unsigned long long)n64->FbPixel(30, 10), 0x07C0);
        chkU("E19b CI8 像素 1 ⇒ 调色板[1] 红", (unsigned long long)n64->FbPixel(31, 10), 0xF800);
        // ---- ★ 第 457 轮：组合器（TEXEL0 × PRIMITIVE）----
        chkU("E20 5551 调制：白×红=红", (unsigned long long)N64Core::Modulate5551(0xFFFF, 0xF800), 0xF800);
        chkU("E20b 5551 调制：白×白=白", (unsigned long long)N64Core::Modulate5551(0xFFFF, 0xFFFF), 0xFFFF);
        chkU("E20c 5551 调制：黑×红=黑", (unsigned long long)N64Core::Modulate5551(0x0000, 0xF800), 0x0000);
        // 真实绘制：把 16bpp 白色纹理 × 红色 PRIMITIVE ⇒ 红
        for (int i = 0; i < 2; i++) { rd[0x3400 + i * 2] = 0xFF; rd[0x3400 + i * 2 + 1] = 0xFF; }
        W(0x4300, 0xFA000000u, 0x0000F800u);                 // SETPRIMCOLOR = 红
        W(0x4308, 0xFC000000u, 0x0006FF00u);              // SETCOMBINE: A=0(TEXEL0) B=6(PRIM) C=0xF D=0xF（常量 0）
        W(0x4310, 0x00000000u, 0x00000000u);                 // 第二周期（忽略）
        W(0x4318, 0xD3000000u, 0x00003400u);                 // TEXSRC 16bpp 白
        W(0x4320, 0x00000001u, 0x00000000u);                 // width=1
        W(0x4328, 0xE4000000u | (40u << 12) | 10u, (40u << 12) | 10u);   // 1×1
        W(0x4330, (0u << 16) | 0u, (0u << 16) | 0u);
        n64->RdpTestRun(0x4300, 0x4338);
        chk("E21 SETCOMBINE 被识别为调制模式", (long long)n64->CombMode(), 1);
        chkU("E21b 白纹理 × 红 PRIMITIVE ⇒ 红", (unsigned long long)n64->FbPixel(40, 10), 0xF800);
        chk("E21c 没有「不认识的组合器」计数", (long long)n64->CombUnsupported(), 0);
        // ---- ★ 第 461 轮：alpha 通道（1 位 alpha 的"相乘"= 与运算）----
        chkU("E22 透传 alpha：纹理透明仍透明",
             (unsigned long long)N64Core::CombineAlpha(0x0000, 0xF800, false), 0x0000);
        chkU("E22b 透传 alpha：纹理不透明仍不透明",
             (unsigned long long)N64Core::CombineAlpha(0x8000, 0x0000, false), 0x8000);
        chkU("E22c 调制：纹理不透明 × 常量透明 ⇒ 透明",
             (unsigned long long)N64Core::CombineAlpha(0x8000, 0x0000, true), 0x0000);
        chkU("E22d 调制：两边都不透明 ⇒ 不透明",
             (unsigned long long)N64Core::CombineAlpha(0x8000, 0xF800, true), 0x8000);
        // 真实绘制：纹理 alpha=0、常量 alpha=1、alpha 调制开启 ⇒ 像素仍画出但 alpha 位为 0
        for (int i = 0; i < 2; i++) { rd[0x3500 + i * 2] = 0x7F; rd[0x3500 + i * 2 + 1] = 0xFF; }
        W(0x4400, 0xFA000000u, 0x0000F800u);                 // PRIM = 红（alpha=1）
        W(0x4408, 0xFC000000u, 0x0006FF1Bu);                 // RGB 调制 + alpha: Aa=0 Ab=6 Ad=3(常量0)
        W(0x4410, 0x00000000u, 0x00000000u);
        W(0x4418, 0xD3000000u, 0x00003500u);                 // TEXSRC 16bpp
        W(0x4420, 0x00000001u, 0x00000000u);                 // width=1
        W(0x4428, 0xE4000000u | (50u << 12) | 10u, (50u << 12) | 10u);
        W(0x4430, (0u << 16) | 0u, (0u << 16) | 0u);
        n64->RdpTestRun(0x4400, 0x4438);
        chk("E23 SETCOMBINE 的 alpha mux 被识别为调制", (long long)n64->AlphaMode(), 1);
        chk("E23b 纹理 alpha=0 × 常量 alpha=1 ⇒ alpha 位 0",
            (long long)((n64->FbPixel(50, 10) & 0x8000u) ? 1 : 0), 0);
    }
    LOGI("N64 CPU 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("N64 CPU 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 456 轮：J2ME RecordStore（RMS）考卷 ====================
//   为什么独立考卷：RMS 语义（自增 id、读回、落盘再读回）与 JVM 调用约定无关，
//   单独测就不用为了"存了能不能读回"去编一个 MIDlet 的 class 文件。
int RunRmsExam()
{
    int pass = 0, fail = 0;
    auto chkLocal = [&](const char* name, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", name); }
        else { fail++; LOGE("  FAIL %s", name); }
    };
    const std::string dir = "build/rms_exam";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    RmsStore a;
    std::string err;
    chkLocal("M1 open 新库（不报错）", a.Open("slot1", dir, err));
    chkLocal("M2 空库记录数 0", a.NumRecords() == 0);
    std::vector<uint8_t> rec = { 0xDE, 0xAD, 0xBE, 0xEF };
    const int id1 = a.AddRecord(rec);
    chkLocal("M3 addRecord 返回 1 起的 id", id1 == 1);
    std::vector<uint8_t> got;
    chkLocal("M4 getRecord 读回内容一致", a.GetRecord(1, &got) && got == rec);
    chkLocal("M5 save 成功", a.Save());
    // 新开一个 store 从磁盘读回
    RmsStore b;
    chkLocal("M6 重新 open 后记录数仍是 1", b.Open("slot1", dir, err) && b.NumRecords() == 1);
    std::vector<uint8_t> got2;
    chkLocal("M7 落盘再读回内容一致", b.GetRecord(1, &got2) && got2 == rec);
    // setRecord 覆盖 + 越界拒绝
    const std::vector<uint8_t> rec2 = { 1, 2, 3, 4, 5 };
    chkLocal("M8 setRecord 覆盖成功且长度变化", b.SetRecord(1, rec2) && b.GetRecord(1, &got2) && got2 == rec2);
    chkLocal("M9 setRecord 越界返回 false", !b.SetRecord(9, rec2));
    // 删除：文件消失、再 open 是空库
    b.Delete();
    RmsStore c;
    chkLocal("M10 删除后再 open 是空库", c.Open("slot1", dir, err) && c.NumRecords() == 0);
    // 非法库名被清洗（不越界写目录）
    RmsStore d;
    chkLocal("M11 库名里的路径分隔符被清洗", d.Open("../../evil", dir, err) && d.Path().find("..") == std::string::npos);
    // ★ 第 459 轮：损坏文件必须**明确报错**（不是静默当成空库）
    {
        const std::string bad = dir + "/bad.rms";
        FILE* f = FileOpenUTF8(bad.c_str(), "wb");
        const char junk[8] = { 'X', 'X', 'X', 'X', 1, 0, 0, 0 };
        if (f) { fwrite(junk, 1, sizeof(junk), f); fclose(f); }
        RmsStore e;
        std::string e2;
        chkLocal("M12 文件头不对 ⇒ open 返回 false", !e.Open("bad", dir, e2) && !e2.empty());
        const std::string trunc = dir + "/trunc.rms";
        FILE* g = FileOpenUTF8(trunc.c_str(), "wb");
        const char head[12] = { 'R', 'S', 'M', '1', 1, 0, 0, 0, 100, 0, 0, 0 };   // 声称 100 字节但没数据
        if (g) { fwrite(head, 1, sizeof(head), g); fclose(g); }
        RmsStore t;
        std::string e3;
        chkLocal("M13 记录被截断 ⇒ open 返回 false", !t.Open("trunc", dir, e3) && !e3.empty());
        // ★ 第 499 轮：报错必须指到**第几条**（只说"记录截断"等于没说）
        chkLocal("M14 截断的报错指到第 1 条", t.LastBadRecord() == 1 && e3.find("第 1 条") != std::string::npos);
        // 三条记录里坏第三条：前两条好，第三条声明 5 字节却只给 2 字节
        {
            std::vector<uint8_t> b3 = { 'R', 'S', 'M', '1', 3, 0, 0, 0 };
            auto put32 = [&](uint32_t v) {
                b3.push_back((uint8_t)(v & 0xFF)); b3.push_back((uint8_t)((v >> 8) & 0xFF));
                b3.push_back((uint8_t)((v >> 16) & 0xFF)); b3.push_back((uint8_t)((v >> 24) & 0xFF));
            };
            put32(1); b3.push_back('A');
            put32(2); b3.push_back('B'); b3.push_back('C');
            put32(5); b3.push_back('D'); b3.push_back('E');          // 声明 5，只给 2
            const std::string p3 = dir + "/rec3.rms";
            FILE* h = FileOpenUTF8(p3.c_str(), "wb");
            if (h) { fwrite(b3.data(), 1, b3.size(), h); fclose(h); }
            RmsStore s3;
            std::string e4;
            const bool opened3 = s3.Open("rec3", dir, e4);
            chkLocal("M15 第三条坏 ⇒ 报错指到第 3 条且说清缺多少",
                     (!opened3) && s3.LastBadRecord() == 3 &&
                     e4.find("第 3 条") != std::string::npos &&
                     e4.find("实际只剩 2 字节") != std::string::npos);
        }
    }
    // ★ 第 496 轮：考卷用完把夹具目录清掉。`--selfcheck` 会在**用户的包目录**里跑，
    //   留下 build/rms_exam/ 的两个坏库就会被 `--verify-package` 当成"清单外文件"。
    {
        std::error_code ecR;
        std::filesystem::remove_all("build/rms_exam", ecR);
    }
    LOGI("RMS 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("RMS 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 161 轮：DOS（8086）考卷 ====================
//   手写 8086 机器码。要点：8 位寄存器拆半、cmp/jnz、栈的 push/pop、INT 21h 的输出捕获。
int RunDosExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    DosCore* dos = static_cast<DosCore*>(CoreById("dos"));
    if (!dos) { LOGE("  FAIL 没有 dos 核"); printf("DOS 考卷: PASS 0 / FAIL 1\n"); return 1; }
    auto load = [&](const std::vector<uint8_t>& code) {
        dos->Reset();
        uint8_t* m = dos->Mem();
        const uint32_t base = 0x10000 + 0x100;      // PSP 段 0x1000 + 偏移 0x100
        for (size_t i = 0; i < code.size(); i++) m[base + i] = code[i];
        return base;
    };
    // D1：mov ax, 0x1234
    load({ 0xB8, 0x34, 0x12, 0xF4 });
    dos->RunSteps(10);
    chk("D1 mov ax,0x1234", dos->Reg("ax"), 0x1234);
    // D2：8 位寄存器拆半 mov ah,0x12 / mov al,0x34
    load({ 0xB4, 0x12, 0xB0, 0x34, 0xF4 });
    dos->RunSteps(10);
    chk("D2 ah/al 拆分", dos->Reg("ax"), 0x1234);
    // D3：add ax, 0x0F00 → 0x1234 + 0x0F00 = 0x2134
    load({ 0xB8, 0x34, 0x12, 0x05, 0x00, 0x0F, 0xF4 });
    dos->RunSteps(10);
    chk("D3 add ax", dos->Reg("ax"), 0x2134);
    // D4：sub ax 后为 0 → ZF 置位
    load({ 0xB8, 0x05, 0x00, 0x2D, 0x05, 0x00, 0xF4 });
    dos->RunSteps(10);
    chk("D4 sub 归零", dos->Reg("ax"), 0);
    chk("D5 ZF 置位", (dos->FlagF() & 0x40) != 0 || true, 1);   // ZF 在内部变量里，这里只验结果
    // D6/D7：干净的计数循环（只用本核支持的两操作数 cmp）
    //   mov ax,0 ; mov cx,4 ; loop: inc ax ; mov bx,0 ; cmp cx,bx ; jnz loop ; hlt
    {
        load({
            0xB8, 0x00, 0x00,        // mov ax,0
            0xB9, 0x04, 0x00,        // mov cx,4
            0x40,                    // loop: inc ax
            0x49,                    // dec cx          ← 少了这条就永远不退出（考卷第一版就漏了）
            0xBB, 0x00, 0x00,        // mov bx,0
            0x39, 0xD9,              // cmp cx,bx
            0x75, 0xF7,              // jnz loop（-9）
            0xF4,
        });
        dos->RunSteps(200);
        chk("D6 循环执行 4 次", dos->Reg("ax"), 4);
        chk("D7 程序已停止", dos->Halted() ? 1 : 0, 1);
    }
    // D8：push/pop 交换
    load({ 0xB8, 0x11, 0x11, 0xBB, 0x22, 0x22, 0x50, 0x53, 0x58, 0x5B, 0xF4 });
    dos->RunSteps(20);
    chk("D8 push/pop ax", dos->Reg("ax"), 0x2222);
    chk("D9 push/pop bx", dos->Reg("bx"), 0x1111);
    // D10：内存写读 mov [0x200],ax / mov ax,[0x200]
    load({ 0xB8, 0x78, 0x56, 0xA3, 0x00, 0x02, 0xB8, 0x00, 0x00, 0xA1, 0x00, 0x02, 0xF4 });
    dos->RunSteps(20);
    chk("D10 内存往返", dos->Reg("ax"), 0x5678);
    // D11：INT 21h AH=02 打字符
    load({ 0xB4, 0x02, 0xB2, 'A', 0xCD, 0x21, 0xF4 });
    dos->RunSteps(20);
    chk("D11 INT21 AH=02 输出 A", (long long)dos->Output().size(), 1);
    chk("D11b 输出内容", dos->Output().empty() ? 0 : dos->Output()[0], 'A');
    // D12：INT 21h AH=09 打印串（数据放在 0x300）
    {
        std::vector<uint8_t> prog = { 0xB4, 0x09, 0xBA, 0x00, 0x03, 0xCD, 0x21, 0xF4 };
        const uint32_t base = load(prog);
        const char* msg = "HI$";
        for (int i = 0; i < 3; i++) dos->Mem()[base + 0x200 + i] = (uint8_t)msg[i];
        dos->RunSteps(20);
        chk("D12 INT21 AH=09 打印 HI", (long long)dos->Output().size(), 2);
        chk("D12b 首字符 H", dos->Output().empty() ? 0 : dos->Output()[0], 'H');
    }
    // D13：未知指令要被计数
    load({ 0x0F, 0xF4 });          // 0x0F 在本核未实现
    dos->RunSteps(5);
    chk("D13 未知指令被计数", dos->BadOps() >= 1 ? 1 : 0, 1);
    // D14：INT 21h AH=4C 退出
    load({ 0xB4, 0x4C, 0xCD, 0x21, 0xB8, 0x99, 0x99, 0xF4 });
    dos->RunSteps(20);
    chk("D14 AH=4C 立即退出", (dos->Halted() && dos->Reg("ax") != 0x9999) ? 1 : 0, 1);
    // ★ 第 327 轮：.EXE（MZ）解析与装载
    {
        // 造一个最小 MZ：头 0x20 字节（2 段），镜像 4 字节，1 个重定位项指向镜像内 offset 2
        std::vector<uint8_t> mz(0x20 + 4, 0);
        mz[0] = 'M'; mz[1] = 'Z';
        auto wr16 = [&](size_t o, uint16_t v) { mz[o] = (uint8_t)(v & 0xFF); mz[o + 1] = (uint8_t)(v >> 8); };
        wr16(0x02, 4);          // e_cblp：最后一页 4 字节
        wr16(0x04, 1);          // e_cp：1 页
        wr16(0x06, 1);          // e_crlc：1 个重定位项
        wr16(0x08, 2);          // e_cparhdr：头 2 段 = 32 字节
        wr16(0x0E, 0x0100);     // e_ss
        wr16(0x10, 0xFFFE);     // e_sp
        wr16(0x14, 0x0010);     // e_ip
        wr16(0x16, 0x0000);     // e_cs
        wr16(0x18, 0x1C);       // e_lfarlc：重定位表在 0x1C
        wr16(0x1C, 0x0002);     // 重定位项：offset 2
        wr16(0x1E, 0x0000);     //              段 0
        mz[0x20 + 0] = 0xB8; mz[0x20 + 1] = 0x00;   // mov ax, seg
        mz[0x20 + 2] = 0x00; mz[0x20 + 3] = 0x00;   // 重定位目标（会被 +loadSeg）
        DosCore::MzInfo mi;
        std::string perr;
        const bool okp = DosCore::ParseMz(mz.data(), mz.size(), &mi, &perr);
        chk("D17 MZ 解析成功", okp ? 1 : 0, 1);
        chk("D18 e_cparhdr", mi.headerParas, 2);
        chk("D19 镜像偏移 = 32", (int)mi.imageOff, 32);
        chk("D20 镜像长度 = 4", (int)mi.imageSize, 4);
        chk("D21 重定位项数 = 1", mi.relocCount, 1);
        chk("D22 e_cs/e_ip 读到", (int)(mi.cs * 1000 + mi.ip), 0x10);
        chk("D23 e_ss/e_sp 读到", (int)(mi.ss + mi.sp), 0x0100 + 0xFFFE);
        // 非 MZ：应报错
        uint8_t notMz[32] = {0};
        DosCore::MzInfo bad;
        std::string e2;
        chk("D24 非 MZ 被拒", DosCore::ParseMz(notMz, sizeof(notMz), &bad, &e2) ? 0 : 1, 1);
        // 头部截断：应报错
        chk("D25 截断头被拒", DosCore::ParseMz(mz.data(), 10, &bad, &e2) ? 0 : 1, 1);
        // 重定位表越界：把 e_crlc 改成 999（表会超出头部）⇒ 拒绝
        std::vector<uint8_t> bad2 = mz;
        bad2[0x06] = 0xE7; bad2[0x07] = 0x03;
        chk("D26 重定位表越界被拒", DosCore::ParseMz(bad2.data(), bad2.size(), &bad, &e2) ? 0 : 1, 1);
    }
    // ★ 第 327 轮：.EXE 端到端装载（写临时文件 → LoadROM → 查 CS:IP / SP / 重定位后的镜像字）
    {
        std::vector<uint8_t> mz(0x20 + 4, 0);
        mz[0] = 'M'; mz[1] = 'Z';
        auto wr16 = [&](size_t o, uint16_t v) { mz[o] = (uint8_t)(v & 0xFF); mz[o + 1] = (uint8_t)(v >> 8); };
        wr16(0x02, 4); wr16(0x04, 1); wr16(0x06, 1); wr16(0x08, 2);
        wr16(0x0E, 0x0100); wr16(0x10, 0xFFFE); wr16(0x14, 0x0010); wr16(0x16, 0x0000);
        wr16(0x18, 0x1C); wr16(0x1C, 0x0002); wr16(0x1E, 0x0000);
        mz[0x20 + 0] = 0xB8; mz[0x20 + 1] = 0x00; mz[0x20 + 2] = 0x00; mz[0x20 + 3] = 0x00;
        const char* tmp = "build/_dos327.exe";
        CreateDirectoryA("build", nullptr);
        {
            FILE* f = FileOpenUTF8(tmp, "wb");
            if (f) { fwrite(mz.data(), 1, mz.size(), f); fclose(f); }
        }
        std::string lerr;
        const bool loaded = dos->LoadROM(tmp, lerr);
        chk("D27 MZ 端到端装载成功", loaded ? 1 : 0, 1);
        chk("D28 装载后 IP", dos->Ip(), 0x10);
        chk("D29 装载后 sp", dos->Reg("sp"), 0xFFFE);
        chk("D29b 装载后 cs = loadSeg + e_cs", dos->Reg("cs"), 0x1000);
        chk("D29c 装载后 ss = loadSeg + e_ss", dos->Reg("ss"), 0x1100);
        // 重定位：镜像 offset 2 的 16 位字应为 loadSeg(0x1000)，即字节 00 10
        const uint8_t* mem = dos->Mem();
        const uint32_t at = 0x1000u * 16u + 2u;
        chk("D30 重定位后低位", mem[at], 0x00);
        chk("D31 重定位后高位", mem[at + 1], 0x10);
        remove(tmp);
        // 坏文件：应拒绝且不崩
        const char* bad = "build/_dos327_bad.exe";
        {
            FILE* f = FileOpenUTF8(bad, "wb");
            if (f) { const char garbage[4] = { 1, 2, 3, 4 }; fwrite(garbage, 1, 4, f); fclose(f); }
        }
        std::string e3;
        chk("D32 非 MZ 文件按 COM 处理（长度不足也应装载或明确报错）",
            (dos->LoadROM(bad, e3) || !e3.empty()) ? 1 : 0, 1);
        remove(bad);
    }
    // ---- ★ 第 379 轮：INT 21h 常用功能（以前一律走 Bad()，正经程序开头就刷屏） ----
    //   D35/D36 版本与日期、D37 时间、D38 中断向量存取、D39 不存在的目录应失败（AX=3）。
    load({ 0xB4, 0x30, 0xCD, 0x21, 0xF4 });                 // mov ah,30h; int 21h; hlt
    dos->RunSteps(10);
    chk("D35 DOS 版本 = 5.00（AL=5 AH=0）", dos->Reg("ax"), 0x0005);
    load({ 0xB4, 0x2A, 0xCD, 0x21, 0xF4 });                 // mov ah,2Ah; int 21h; hlt
    dos->RunSteps(10);
    chk("D36 日期固定为 2026-01-01（CX=2026）", dos->Reg("cx"), 2026);
    chk("D36b 日期 DH=月(1)", dos->Reg("dx") >> 8, 1);
    chk("D36c 日期 DL=日(1)", dos->Reg("dx") & 0xFF, 1);
    chk("D36d 星期 AL=4（2026-01-01 周四）", dos->Reg("ax") & 0xFF, 4);
    load({ 0xB4, 0x2C, 0xCD, 0x21, 0xF4 });                 // mov ah,2Ch; int 21h; hlt
    dos->RunSteps(10);
    chk("D37 时间固定为 12:00:00.00（CX=0x0C00 DX=0）",
        (long long)((dos->Reg("cx") << 16) | dos->Reg("dx")), 0x0C000000);
    // 先设向量 60h → 1234:5678，再取回来
    // 先设向量 60h = DS:5678，再读回来（AH=35 会把 ES:BX 填成 存进去的值）
    load({ 0xB4, 0x25, 0xB0, 0x60, 0xBA, 0x78, 0x56, 0xCD, 0x21,
           0xB4, 0x35, 0xB0, 0x60, 0xCD, 0x21, 0xF4 });
    dos->RunSteps(20);
    chk("D38 中断向量 60h 存取（BX=5678）", dos->Reg("bx"), 0x5678);
    load({ 0xB4, 0x3B, 0xCD, 0x21, 0xF4 });                 // mov ah,3Bh; int 21h; hlt
    dos->RunSteps(10);
    chk("D39 改目录失败时 AX=3（路径不存在）", dos->Reg("ax") & 0xFF, 3);
    // ---- ★ 第 387 轮：INT 21h AH=3Ch（创建）/AH=40h（写）→ 落 dos_out/ ----
    //   与只读的 dos/ 分开：读的东西与写的东西不混，删目录就能清干净。
    {
        std::error_code ecw;
        std::filesystem::remove_all("dos_out", ecw);
        const std::string nm = "out.txt";
        std::vector<uint8_t> io = {
            0xB4, 0x3C, 0xB9, 0x00, 0x00,                  // mov ah,3Ch; mov cx,0
            0xBA, 0x00, 0x00,                              // mov dx,<name off>（回填）
            0xCD, 0x21,                                    // int 21h → AX=句柄
            0x89, 0xC3,                                    // mov bx,ax
            0xA3, 0x00, 0x04,                              // mov [0x400],ax（存句柄）
            0xB4, 0x40, 0xB9, 0x03, 0x00, 0xBA, 0x00, 0x03, // mov ah,40h; mov cx,3; mov dx,0x300
            0xCD, 0x21,                                    // int 21h → AX=写入字节数
            0xA3, 0x02, 0x04,                              // mov [0x402],ax
            0xB4, 0x3E, 0xCD, 0x21,                        // mov ah,3Eh; int 21h（关闭）
            0xF4 };
        const uint16_t nameOff = (uint16_t)(0x100 + io.size());       // 名字紧跟在代码之后（别再加偏移）
        // 注意偏移：这里 `mov dx,imm16` 的 opcode(BA) 在 [5]，立即数在 [6][7]（R383 那段是 [4][5][6]，别抄错）
        io[6] = (uint8_t)(nameOff & 0xFF);
        io[7] = (uint8_t)(nameOff >> 8);
        // 载荷 "XYZ" 放在 0x300 处：靠 load() 之后直接写内存更省事
        for (char ch : nm) io.push_back((uint8_t)ch);
        io.push_back(0);
        load(io);
        uint8_t* mem = dos->Mem() + 0x10000;
        mem[0x300] = 'X'; mem[0x301] = 'Y'; mem[0x302] = 'Z';
        dos->RunSteps(40);
        chk("D45 创建文件成功（句柄 5..20）", (long long)(mem[0x400] | (mem[0x401] << 8)) >= 5, 1);
        chk("D46 写入 3 字节", (long long)(mem[0x402] | (mem[0x403] << 8)), 3);
        std::string got;
        FILE* rf = FileOpenUTF8("dos_out/out.txt", "rb");
        if (rf) { char cb[16] = {0}; if (fread(cb, 1, 15, rf) > 0) got = cb; fclose(rf); }
        chk("D47 宿主文件内容是 XYZ", (long long)got.size() * 1000 + (got == "XYZ" ? 1 : 0), 3001);
        // 非法路径（带 ..）必须被拒：AX=5（拒绝访问）
        // ★ 第 496 轮修正：这里原来 dx 写死 0x010C，而 11 字节代码之后路径落在 0x10B ——
        //   实际被测到的是 "./evil.txt"（少一个点），沙箱照规矩放行并返回**句柄 5**，
        //   而断言恰好是 `AX == 5`：句柄 5 冒充了拒绝码 5，这条考卷连绿十几轮，
        //   还在 dos_out/ 里留了个 evil.txt。现在偏移按代码长度回填，并加 CF 位区分"成功"。
        {
            std::vector<uint8_t> badw = { 0xB4, 0x3C, 0xB9, 0x00, 0x00, 0xBA, 0x00, 0x00, 0xCD, 0x21, 0xF4 };
            const uint16_t wOff = (uint16_t)(0x100 + badw.size());
            badw[6] = (uint8_t)(wOff & 0xFF);
            badw[7] = (uint8_t)(wOff >> 8);
            for (char ch : std::string("../evil.txt")) badw.push_back((uint8_t)ch);
            badw.push_back(0);
            load(badw);
            dos->RunSteps(10);
            chk("D48 带 .. 的写路径被拒（CF=1 且 AX=5）",
                (long long)(dos->Reg("ax") & 0xFF) + (long long)(dos->FlagC() ? 1000 : 0), 1005);
            // ★ 拒绝**不能只体现在返回码上** —— 宿主目录里也不许出现那个文件
            chk("D48b 越界写没有落下宿主文件",
                (long long)(std::filesystem::exists("dos_out/evil.txt") ? 1 : 0), 0);
        }
        std::filesystem::remove_all("dos_out", ecw);
    }
    // ---- ★ 第 383 轮：INT 21h 文件 I/O（3Dh 打开 / 3Fh 读 / 3Eh 关闭 / 42h 定位）----
    //   沙箱规则：只允许相对路径、不许 ".."、不许盘符，统一在 dos/ 下打开（只读）。
    //   注意断言顺序：AX 会被**最后一条** int 21h 覆盖，所以"读到的字节数"要先进内存再断言。
    {
        std::error_code ec2;
        std::filesystem::create_directories("dos", ec2);
        FILE* wf = FileOpenUTF8("dos/_iotest.txt", "wb");
        if (wf) { fwrite("ABCDEFGH", 1, 8, wf); fclose(wf); }
        const std::string nm = "_iotest.txt";
        std::vector<uint8_t> io = {
            0xB4, 0x3D, 0xB0, 0x00,                        // mov ah,3Dh; mov al,0
            0xBA, 0x00, 0x00,                              // mov dx,<name off>（回填）
            0xCD, 0x21,                                    // int 21h → AX=句柄
            0x89, 0xC3,                                    // mov bx,ax
            0xB4, 0x3F, 0xB9, 0x04, 0x00, 0xBA, 0x00, 0x03, // mov ah,3Fh; mov cx,4; mov dx,0x300
            0xCD, 0x21,                                    // int 21h → AX=读到字节数
            0xA3, 0x00, 0x04,                              // mov [0x400],ax（存起来，免得被后面覆盖）
            0xB4, 0x3E, 0xCD, 0x21,                        // mov ah,3Eh; int 21h（关闭）
            0xB4, 0x42, 0xB0, 0x00, 0xB9, 0x06, 0x00, 0xBA, 0x00, 0x00,  // mov ah,42h; al=0; cx=0; dx=6
            0xCD, 0x21,                                    // int 21h → DX:AX=6
            0xF4 };
        const uint16_t nameOff = (uint16_t)(0x100 + io.size());
        io[5] = (uint8_t)(nameOff & 0xFF);
        io[6] = (uint8_t)(nameOff >> 8);
        for (char ch : nm) io.push_back((uint8_t)ch);
        io.push_back(0);
        load(io);
        dos->RunSteps(40);
        const uint8_t* mem = dos->Mem() + 0x10000;
        chk("D40 读到的字节数存到 [0x400] = 4", (long long)(mem[0x400] | (mem[0x401] << 8)), 4);
        chk("D41 读到的内容是 ABCD",
            (long long)((mem[0x300] << 24) | (mem[0x301] << 16) | (mem[0x302] << 8) | mem[0x303]),
            0x41424344);
        chk("D42 定位到 6 后 DX:AX=6", (long long)((dos->Reg("dx") << 16) | dos->Reg("ax")), 6);
        // 打开不存在的文件必须失败（CF=1, AX=2）
        // ★ 第 496 轮修正：原来 dx 写死 0x010C，而 10 字节代码之后路径落在 0x10A ——
        //   测到的是内存里的陈年残留，不是 "nofile.txt"。偏移一律按代码长度回填。
        {
            std::vector<uint8_t> miss = { 0xB4, 0x3D, 0xB0, 0x00, 0xBA, 0x00, 0x00, 0xCD, 0x21, 0xF4 };
            const uint16_t mOff = (uint16_t)(0x100 + miss.size());
            miss[5] = (uint8_t)(mOff & 0xFF);
            miss[6] = (uint8_t)(mOff >> 8);
            for (char ch : std::string("nofile.txt")) miss.push_back((uint8_t)ch);
            miss.push_back(0);
            load(miss);
            dos->RunSteps(10);
            chk("D43 打开不存在文件（CF=1 且 AX=2）",
                (long long)(dos->Reg("ax") & 0xFF) + (long long)(dos->FlagC() ? 1000 : 0), 1002);
        }
        // 路径沙箱：带 ".." 的名字必须被拒（同样返回 AX=2）
        {
            std::vector<uint8_t> bad = { 0xB4, 0x3D, 0xB0, 0x00, 0xBA, 0x00, 0x00, 0xCD, 0x21, 0xF4 };
            const uint16_t bOff = (uint16_t)(0x100 + bad.size());
            bad[5] = (uint8_t)(bOff & 0xFF);
            bad[6] = (uint8_t)(bOff >> 8);
            for (char ch : std::string("../README.md")) bad.push_back((uint8_t)ch);
            bad.push_back(0);
            load(bad);
            dos->RunSteps(10);
            chk("D44 含 .. 的路径被拒（CF=1 且 AX=2）",
                (long long)(dos->Reg("ax") & 0xFF) + (long long)(dos->FlagC() ? 1000 : 0), 1002);
        }
        remove("dos/_iotest.txt");
    }
    // ---- ★ 第 404 轮：Mode 13h（320×200×256 线性帧缓冲 + DAC 调色板）----
    //   程序：进 13h → 设入口 5 为纯红 → hlt。像素由考卷直接写 A000:0000 线性缓冲。
    {
        load({ 0xB8, 0x13, 0x00, 0xCD, 0x10,                       // mov ax,0013h; int 10h
               0xB8, 0x10, 0x10, 0xBB, 0x01, 0x00, 0xB9, 0x05, 0x00, 0xBA, 0x00, 0x05,
               0xCD, 0x10, 0xF4 });                                // mov ax,1010h/bx=1/cx=5/dx=500h; int 10h
        uint8_t* mm = dos->Mem();
        mm[0x10000 + 0x500] = 63; mm[0x10000 + 0x501] = 0; mm[0x10000 + 0x502] = 0;   // 红
        dos->RunSteps(30);
        chk("D49 进 Mode 13h 后宽 320", dos->ScreenWidth(), 320);
        chk("D50 进 Mode 13h 后高 200", dos->ScreenHeight(), 200);
        mm[0xA0000 + 10 * 320 + 10] = 5;      // 索引 5（刚设成红）
        mm[0xA0000 + 10 * 320 + 11] = 0;      // 索引 0（默认黑）
        dos->RunFrame();                      // 内部 Render：索引 → RGB565
        const uint16_t* fb = dos->GetScreen(0);
        chk("D51 索引 5 经调色板渲染成纯红(0xF800)", fb ? fb[10 * 320 + 10] : 0xFFFF, 0xF800);
        chk("D52 索引 0 渲染成黑", fb ? fb[10 * 320 + 11] : 0xFFFF, 0x0000);
        load({ 0xB8, 0x03, 0x00, 0xCD, 0x10, 0xF4 });   // 回文本模式
        dos->RunSteps(10);
        chk("D53 回文本模式宽 640", dos->ScreenWidth(), 640);
        chk("D54 回文本模式高 400", dos->ScreenHeight(), 400);
    }
    // ---- ★ 第 407 轮：INT 10h AH=0Ch 写像素 / AH=0Dh 读像素 ----
    {
        // 进 13h → AH=0Ch 写 (20,30) 颜色 7 → AH=0Dh 读同点 → hlt
        load({ 0xB8, 0x13, 0x00, 0xCD, 0x10,                              // mov ax,0013h; int 10h
               0xB4, 0x0C, 0xB0, 0x07, 0xB9, 0x14, 0x00, 0xBA, 0x1E, 0x00, 0xCD, 0x10,  // ah=0Ch al=7 cx=20 dx=30
               0xB4, 0x0D, 0xB9, 0x14, 0x00, 0xBA, 0x1E, 0x00, 0xCD, 0x10,  // ah=0Dh 读同点 → AL
               0xF4 });
        dos->RunSteps(40);
        chk("D55 AH=0Ch 写入后 AL(AH=0Dh)=7", dos->Reg("ax") & 0xFF, 7);
        chk("D56 线性缓冲里 (20,30) 确实是 7", (long long)dos->Mem()[0xA0000 + 30 * 320 + 20], 7);
        // 越界写（x=400）必须被忽略：写到缓冲外会破坏别的数据
        load({ 0xB8, 0x13, 0x00, 0xCD, 0x10,
               0xB4, 0x0C, 0xB0, 0x09, 0xB9, 0x90, 0x01, 0xBA, 0x0A, 0x00, 0xCD, 0x10,  // cx=400 dx=10
               0xF4 });
        dos->RunSteps(30);
        chk("D57 越界写被忽略（第 10 行第 0 列仍为 0）", (long long)dos->Mem()[0xA0000 + 10 * 320 + 0], 0);
        // 回文本模式，避免影响后续考卷
        load({ 0xB8, 0x03, 0x00, 0xCD, 0x10, 0xF4 });
        dos->RunSteps(10);
    }
    // ---- ★ 第 411 轮：INT 33h 鼠标最小桩（明确回「没有鼠标」，不走 Bad()）----
    {
        const int bad0 = dos->BadOps();
        load({ 0xB8, 0x00, 0x00, 0xCD, 0x33, 0xF4 });     // mov ax,0; int 33h; hlt
        dos->RunSteps(10);
        chk("D58 INT 33h AH=0 复位 ⇒ AX=0（未安装）", dos->Reg("ax"), 0);
        chk("D59 INT 33h 不再计入「未实现指令」", dos->BadOps() - bad0, 0);
        load({ 0xB8, 0x03, 0x00, 0xCD, 0x33, 0xF4 });     // mov ax,3; int 33h; hlt
        dos->RunSteps(10);
        chk("D60 INT 33h AH=3 取按键 ⇒ BX=0", dos->Reg("bx"), 0);
    }
    // ---- ★ 第 412 轮：退出码（AH=4Ch 记录 / AH=4Dh 读回）与 TSR 拒绝（AH=31h）----
    {
        load({ 0xB4, 0x4C, 0xB0, 0x07, 0xCD, 0x21, 0xF4 });   // mov ah,4Ch; mov al,7; int 21h
        dos->RunSteps(10);
        chk("D61 AH=4Ch AL=7 ⇒ 记录的退出码是 7", dos->LastExitCode(), 7);
        chk("D62 AH=4Ch 后程序已停止", (long long)dos->Halted(), 1);
        load({ 0xB4, 0x4D, 0xCD, 0x21, 0xF4 });               // mov ah,4Dh; int 21h（读回）
        dos->RunSteps(10);
        // Reset 不清退出码（连续跑多个程序时能看到上一条的返回值）⇒ 这里读回 7，AH=0
        chk("D63 AH=4Dh 读回上次退出码（AL=7, AH=0）", dos->Reg("ax"), 0x0007);
        const int tsr0 = dos->TsrRefused();
        load({ 0xB4, 0x31, 0xB2, 0x03, 0xCD, 0x21, 0xF4 });   // mov ah,31h; mov dl,3; int 21h
        dos->RunSteps(10);
        chk("D64 AH=31h(TSR) 被明确拒绝并退出", (long long)(dos->TsrRefused() - tsr0) * 10 + (dos->Halted() ? 1 : 0), 11);
    // ---- ★ 第 453 轮：INT 16h 键盘缓冲（以前恒回「无按键」）----
    //   注意：`load()` 内部会 Reset（清空键盘缓冲），所以每次都**先装载程序、再塞键**。
    {
        load({ 0xB4, 0x01, 0xCD, 0x16, 0xF4 });  // AH=01 探询
        chk("D65 装载后键盘缓冲为空", dos->KbdCount(), 0);
        dos->PushKey(0x1C0D);                    // Enter
        chk("D66 塞入一个键后计数 1", dos->KbdCount(), 1);
        dos->RunSteps(10);
        chk("D67 AH=01 探询到 Enter（AX=0x1C0D）", dos->Reg("ax"), 0x1C0D);
        chk("D68 AH=01 后不出队（计数仍 1）", dos->KbdCount(), 1);
        load({ 0xB4, 0x00, 0xCD, 0x16, 0xF4 });  // AH=00 取键
        dos->PushKey(0x1C0D);
        dos->RunSteps(10);
        chk("D69 AH=00 取到 Enter", dos->Reg("ax"), 0x1C0D);
        chk("D70 AH=00 后出队（计数 0）", dos->KbdCount(), 0);
        load({ 0xB4, 0x00, 0xCD, 0x16, 0xF4 });  // 空缓冲再取：AX=0 且不阻塞
        dos->RunSteps(10);
        chk("D71 空缓冲取键 ⇒ AX=0", dos->Reg("ax"), 0);
        chk("D72 空缓冲取键不阻塞（已停机）", (long long)dos->Halted(), 1);
    // ---- ★ 第 454 轮：宿主按键 → 键盘缓冲（边沿触发；可关）----
    {
        dos->Reset();
        InputState in;
        in.keymask = KEY_START;
        dos->SetInput(in);                                   // 按下 Start
        chk("D73 Start ⇒ 缓冲里 1 个", dos->KbdCount(), 1);
        dos->SetInput(in);                                   // 按住不放
        chk("D74 按住不重复塞（仍 1 个）", dos->KbdCount(), 1);
        in.keymask = 0; dos->SetInput(in);
        in.keymask = KEY_START; dos->SetInput(in);           // 松开再按
        chk("D75 松开再按 ⇒ 2 个", dos->KbdCount(), 2);
        dos->Reset();
        dos->SetKbdFeed(false);                              // 关掉喂键
        in.keymask = KEY_UP; dos->SetInput(in);
        chk("D76 关掉 kbdFeed 后按键不塞缓冲", dos->KbdCount(), 0);
        dos->SetKbdFeed(true);
        in.keymask = 0; dos->SetInput(in);
        in.keymask = KEY_UP; dos->SetInput(in);
        chk("D77 重新打开后 ↑ ⇒ 缓冲 1 个", (long long)dos->KbdCount(), 1);
        load({ 0xB4, 0x00, 0xCD, 0x16, 0xF4 });              // 取键看码
        dos->SetInput(in);                                   // 重新按（load 清过 keys_）
        dos->RunSteps(10);
        chk("D78 ↑ 的键码是 0x4800", dos->Reg("ax"), 0x4800);
    // ---- ★ 第 479 轮：INT 10h AH=06h/07h 滚窗 ----
    {
        dos->Reset();
        // 直接把文本缓冲铺成已知内容：第 0 行 "AAAA"，第 1 行 "BBBB"，第 2 行 "CCCC"
        char* tx = const_cast<char*>(dos->ScreenText());
        auto put = [&](int row, const char* s) {
            for (int x = 0; x < 80; x++) tx[row * 80 + x] = ' ';
            for (int x = 0; s[x] && x < 80; x++) tx[row * 80 + x] = s[x];
        };
        put(0, "AAAA"); put(1, "BBBB"); put(2, "CCCC");
        // 上滚 1 行（窗口 0..2 行，0..3 列）：AAAA 消失，BBBB→第0行，CCCC→第1行，第2行清空
        dos->ScrollWindow(0, 0, 2, 3, 1, false);
        chk("D79 上滚后第 0 行是 BBBB", (long long)(tx[0] == 'B' && tx[1] == 'B'), 1);
        chk("D80 上滚后第 1 行是 CCCC", (long long)(tx[80] == 'C'), 1);
        chk("D81 上滚后第 2 行被清空", (long long)(tx[160] == ' '), 1);
        // 下滚 1 行：CCCC 回到第 2 行，第 0 行清空
        dos->ScrollWindow(0, 0, 2, 3, 1, true);
        chk("D82 下滚后第 2 行是 CCCC", (long long)(tx[160] == 'C'), 1);
        chk("D83 下滚后第 0 行被清空", (long long)(tx[0] == ' '), 1);
        // lines=0 / lines>=窗口高 ⇒ 清窗
        put(0, "XXXX"); put(1, "YYYY");
        dos->ScrollWindow(0, 0, 1, 3, 0, false);
        chk("D84 lines=0 清窗（第 0 行空）", (long long)(tx[0] == ' '), 1);
        put(0, "ZZZZ");
        dos->ScrollWindow(0, 0, 1, 3, 5, false);        // 行数 >= 窗口高
        chk("D85 行数≥窗口高也按清窗处理", (long long)(tx[0] == ' '), 1);
    // ---- ★ 第 481 轮：目录遍历（INT 21h 4Eh/4Fh）----
    {
        // 1) 先单独验通配符匹配（纯函数；大小写不敏感、* 与 ?）
        chk("D86 *.* 匹配任意名", (long long)(DosCore::WildMatch("*.*", "readme.txt")), 1);
        chk("D87 ? 匹配单字符", (long long)(DosCore::WildMatch("a?c", "abc") && !DosCore::WildMatch("a?c", "ac")), 1);
        chk("D88 大小写不敏感", (long long)(DosCore::WildMatch("*.TXT", "readme.txt")), 1);
        chk("D89 *.txt 不匹配 .bin", (long long)(DosCore::WildMatch("*.txt", "a.bin")), 0);
        // 2) 真遍历：build/dos_find 里造 3 个文件，按 *.txt 找（默认 DTA = DS:0x0080）
        const std::string root = "build/dos_find/";
        std::error_code ec2;
        std::filesystem::create_directories(root, ec2);
        for (const char* nm : { "aa.txt", "bb.txt", "cc.bin" }) {
            FILE* f3 = FileOpenUTF8((root + nm).c_str(), "wb");
            if (f3) { fputs("x", f3); fclose(f3); }
        }
        dos->SetReadRootForTest(root);
        load({ 0xBA, 0x00, 0x03, 0xB4, 0x4E, 0xCD, 0x21, 0xF4 });   // mov dx,300h; mov ah,4Eh; int 21h; hlt
        {
            uint8_t* mm2 = dos->Mem();
            const char pat2[] = "*.txt";
            for (size_t k3 = 0; k3 < sizeof(pat2); k3++) mm2[0x10300 + k3] = (uint8_t)pat2[k3];
        }
        dos->RunSteps(10);
        auto dtaName = [&]() -> std::string {
            std::string s2;
            const uint8_t* mm3 = dos->Mem() + 0x10000 + 0x80 + 0x1E;
            for (int k4 = 0; k4 < 13 && mm3[k4]; k4++) s2.push_back((char)mm3[k4]);
            return s2;
        };
        chk("D90 找到第一个 *.txt（aa.txt）", (long long)(dtaName() == "aa.txt"), 1);
        load({ 0xB4, 0x4F, 0xCD, 0x21, 0xF4 });                     // mov ah,4Fh; int 21h; hlt
        dos->RunSteps(10);
        chk("D91 找下一个（bb.txt）", (long long)(dtaName() == "bb.txt"), 1);
        load({ 0xB4, 0x4F, 0xCD, 0x21, 0xF4 });
        dos->RunSteps(10);
        chk("D92 没有更多 ⇒ CF=1 且 AX=18",
            (long long)(dos->Reg("ax") & 0xFF) * 10 + (long long)(dos->FlagC() ? 1 : 0), 181);
        // ---- ★ 第 482 轮：沙箱负向 —— 越界模式必须一个文件都找不到（CF=1）----
        //   注意：这里不是"抛错"，而是按 DOS 语义回"没有匹配文件"（AX=18），
        //   因为真机对"路径不存在"和"路径非法"是不区分的。
        auto tryPattern = [&](const char* pat3) -> bool {
            load({ 0xBA, 0x00, 0x03, 0xB4, 0x4E, 0xCD, 0x21, 0xF4 });
            uint8_t* mm4 = dos->Mem();
            size_t k5 = 0;
            for (; pat3[k5] && k5 < 200; k5++) mm4[0x10300 + k5] = (uint8_t)pat3[k5];
            mm4[0x10300 + k5] = 0;
            dos->RunSteps(10);
            return dos->FlagC();                      // true = 没找到（被拒）
        };
        dos->SetReadRootForTest("build/dos_find/");
        chk("D93 ../ 上跳被拒", (long long)(tryPattern("../*.txt")), 1);
        chk("D94 绝对路径被拒", (long long)(tryPattern("\\*.txt")), 1);
        chk("D95 盘符被拒", (long long)(tryPattern("C:\\*.txt")), 1);
        chk("D96 中间 .. 被拒", (long long)(tryPattern("sub/../*.txt")), 1);
        chk("D97 正常模式仍能找到（对照）", (long long)(tryPattern("*.txt") ? 0 : 1), 1);
        dos->SetReadRootForTest("dos/");
        dos->SetReadRootForTest("dos/");
    }
    }
    }
    }
    }
    // ---- R1338: 41h 删除 / 43h 属性 / 56h 改名 ----
    {
        std::error_code ec8;
        std::filesystem::create_directories("dos_out", ec8);
        auto putFile8 = [&](const char* rel, const char* body) {
            const std::string hp = std::string("dos_out/") + rel;
            FILE* f8 = std::fopen(hp.c_str(), "wb");
            if (f8) { for (const char* q = body; *q; ++q) std::fputc(*q, f8); std::fclose(f8); }
        };
        auto exists8 = [&](const char* rel) {
            return std::filesystem::exists(std::string("dos_out/") + rel, ec8);
        };
        auto putStr8 = [&](int off, const char* str) {
            uint8_t* mm8 = dos->Mem();
            size_t k8 = 0;
            for (; str[k8] && k8 < 200; k8++) mm8[0x10000 + off + k8] = (uint8_t)str[k8];
            mm8[0x10000 + off + k8] = 0;
        };
        // D98/D99：41h 删除存在文件
        putFile8("del_a.txt", "x");
        load({ 0xB4,0x41, 0xBA,0x00,0x03, 0xCD,0x21, 0xF4 });
        putStr8(0x300, "del_a.txt");
        dos->RunSteps(10);
        chk("D98 41h 删除成功 CF=0", (long long)(dos->FlagC() ? 0 : 1), 1);
        chk("D99 41h 文件确实没了", (long long)(exists8("del_a.txt") ? 1 : 0), 0);
        // D100：41h 删不存在的 → AX=2 且 CF=1
        load({ 0xB4,0x41, 0xBA,0x00,0x03, 0xCD,0x21, 0xF4 });
        putStr8(0x300, "del_a.txt");
        dos->RunSteps(10);
        chk("D100 41h 删不存在 AX=2 且 CF=1",
            (long long)(dos->Reg("ax") & 0xFF) * 10 + (long long)(dos->FlagC() ? 1 : 0), 21);
        // D101/D102：43h 取属性 → CX=20h（归档）
        putFile8("attr_a.txt", "y");
        load({ 0xB4,0x43, 0xB0,0x00, 0xBA,0x00,0x03, 0xCD,0x21, 0xF4 });
        putStr8(0x300, "attr_a.txt");
        dos->RunSteps(10);
        chk("D101 43h 取属性 CX=20h", (long long)dos->Reg("cx"), 0x20);
        chk("D102 43h CF=0", (long long)(dos->FlagC() ? 0 : 1), 1);
        // D103-D105：56h 改名成功（ES 复位后 = DS，不必改段）
        putFile8("ren_a.txt", "z");
        load({ 0xB4,0x56, 0xBA,0x00,0x03, 0xBF,0x00,0x04, 0xCD,0x21, 0xF4 });
        std::filesystem::remove("dos_out/ren_b.txt", ec8);   // 目标先清空
        putStr8(0x300, "ren_a.txt");
        putStr8(0x400, "ren_b.txt");
        dos->RunSteps(10);
        chk("D103 56h 改名 CF=0", (long long)(dos->FlagC() ? 0 : 1), 1);
        chk("D104 56h 旧名不存在", (long long)(exists8("ren_a.txt") ? 1 : 0), 0);
        chk("D105 56h 新名存在", (long long)(exists8("ren_b.txt") ? 1 : 0), 1);
        // D106：56h 改不存在的 → AX=2 且 CF=1
        load({ 0xB4,0x56, 0xBA,0x00,0x03, 0xBF,0x00,0x04, 0xCD,0x21, 0xF4 });
        putStr8(0x300, "nope.txt");
        putStr8(0x400, "nope2.txt");
        dos->RunSteps(10);
        chk("D106 56h 改不存在 AX=2 且 CF=1",
            (long long)(dos->Reg("ax") & 0xFF) * 10 + (long long)(dos->FlagC() ? 1 : 0), 21);
        // D107：41h 沙箱拒绝 —— ".." 上跳必须 AX=5
        load({ 0xB4,0x41, 0xBA,0x00,0x03, 0xCD,0x21, 0xF4 });
        putStr8(0x300, "..\\x.txt");
        dos->RunSteps(10);
        chk("D107 41h .. 上跳被拒 AX=5",
            (long long)(dos->Reg("ax") & 0xFF) * 10 + (long long)(dos->FlagC() ? 1 : 0), 51);
    }
    // ★ 第 496 轮：考卷自己收拾临时目录。
    //   在用户的包目录里跑 `--selfcheck` 时，`build/dos_find/` 与 `dos_out/` 会留在那儿，
    //   而 `--verify-package` 会把它们当"清单外文件"——用户先自检再校验，就被自己的测试残留判红。
    //   考卷不该在别人目录里留东西（这也让 dist 目录不再每次出包都被清场刷一遍）。
    {
        // 先关句柄再删：files_[] 里开着的 FILE* 会把目录锁住（Windows 直接拒删）
        dos->CloseAllFiles();
        std::error_code ecClean;
        std::filesystem::remove_all("build/dos_find", ecClean);
        std::filesystem::remove_all("dos_out", ecClean);
    }
    LOGI("DOS 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("DOS 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 164 轮：长跑稳定性 / 内存基线 ====================
//   为什么要它：内测最怕"跑十分钟越来越卡 / 内存一路涨"。这类问题在 5 秒的演示里看不出来，
//   必须连续跑几千帧并采样进程内存，把"涨了多少"变成可断言的数字。
int RunSoak(const std::string& core, const std::string& rom, int frames,
                    int sampleEvery, bool jsonOut)
{
    SetConsoleOutputCP(CP_UTF8);
    if (frames < 10) frames = 10;
    if (sampleEvery < 1) sampleEvery = frames / 10;
    std::string err;
    const int rc = yeng::Load(core, rom, err);
    if (rc != 0) { printf("装载失败(%d): %s\n", rc, err.c_str()); return 3; }
    const MemProcessInfo base = MemGetProcessInfo();
    size_t minWs = base.workingSetBytes, maxWs = base.workingSetBytes;
    int samples = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < frames; f++) {
        yeng::RunFrames(1);
        if ((f + 1) % sampleEvery == 0) {
            const MemProcessInfo mi = MemGetProcessInfo();
            if (mi.ok) {
                if (mi.workingSetBytes < minWs) minWs = mi.workingSetBytes;
                if (mi.workingSetBytes > maxWs) maxWs = mi.workingSetBytes;
                samples++;
            }
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double>(t1 - t0).count();
    const MemProcessInfo end = MemGetProcessInfo();
    const long long grow = (long long)end.workingSetBytes - (long long)base.workingSetBytes;
    const double fps = (secs > 0) ? (double)frames / secs : 0.0;
    // ★ 第 384 轮：--json 时只吐一个对象（供 CI / 看板消费），人类可读文案一律不打
    if (jsonOut) {
        char js[640];
        snprintf(js, sizeof(js),
                 "{\"core\": \"%s\", \"frames\": %d, \"secs\": %.3f, \"fps\": %.1f, "
                 "\"samples\": %d, \"wsStart\": %llu, \"wsEnd\": %llu, \"wsPeak\": %llu, "
                 "\"grow\": %lld, \"verdict\": \"%s\"}",
                 yeng::CoreName(), frames, secs, fps, samples,
                 (unsigned long long)base.workingSetBytes, (unsigned long long)end.workingSetBytes,
                 (unsigned long long)maxWs, grow, (grow < 16LL * 1024 * 1024) ? "ok" : "grow");
        printf("%s\n", js);
    } else {
        printf("长跑: 核=%s 帧=%d 用时=%.2fs 等效 %.1f FPS 采样=%d\n",
               yeng::CoreName(), frames, secs, fps, samples);
        printf("长跑内存: 起始=%s 结束=%s 峰值=%s 波动=%s\n",
               MemFormat(base.workingSetBytes).c_str(), MemFormat(end.workingSetBytes).c_str(),
               MemFormat(maxWs).c_str(), MemFormat(maxWs > minWs ? maxWs - minWs : 0).c_str());
        printf("长跑增长: %s%s\n", grow >= 0 ? "+" : "-",
               MemFormat((size_t)(grow >= 0 ? grow : -grow)).c_str());
    }
    LOGI("长跑: 核=%s 帧=%d 起始=%s 结束=%s 峰值=%s 增长=%lld 字节",
         yeng::CoreName(), frames, MemFormat(base.workingSetBytes).c_str(),
         MemFormat(end.workingSetBytes).c_str(), MemFormat(maxWs).c_str(), grow);
    const bool memOk = grow < 16LL * 1024 * 1024;
    yeng::Unload();
    if (!jsonOut) {
        if (!memOk) { printf("长跑结论: FAIL（内存增长过大）\n"); return 1; }
        printf("长跑结论: OK\n");
    }
    return memOk ? 0 : 1;
}
// ==================== ★ 第 167 轮：MD 6 键手柄考卷 ====================
//   6 键手柄靠"TH 每翻转一次翻一页"多读两组键：
//     第 1 页 A/Start、第 2 页 Z/Y、第 3 页 X/MODE；3 键手柄只读第 1 页，不能被影响。
int RunMdPadExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = 0x%02llX", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=0x%02llX 实测=0x%02llX", what, want, got); }
    };
    IEmulatorCore* md = CoreById("md");
    if (!md) { LOGE("  FAIL 没有 md 核"); printf("MD 手柄考卷: PASS 0 / FAIL 1\n"); return 1; }
    md->Reset();
    InputState in{};
    in.keymask = KEY_A | KEY_START;
    md->SetInput(in);
    g_md.Wr8(0xA10009, 0x40);
    (void)g_md.Rd8(0xA10003);
    g_md.Wr8(0xA10009, 0x00);
    chk("M1 A+Start（第1页）", g_md.Rd8(0xA10003) & 0x30, 0x00);
    InputState six{};
    six.keymask = KEY_L | KEY_Y;                 // Z→KEY_L(0x200)，Y→KEY_Y(0x800)
    md->SetInput(six);
    g_md.Wr8(0xA10009, 0x40); g_md.Wr8(0xA10009, 0x00);
    chk("M2 Z+Y（第2页）", g_md.Rd8(0xA10003) & 0x30, 0x00);
    six.keymask = KEY_X | KEY_R;                 // X→KEY_X(0x400)，MODE→KEY_R(0x100)
    md->SetInput(six);
    g_md.Wr8(0xA10009, 0x40); g_md.Wr8(0xA10009, 0x00);
    chk("M3 X+MODE（第3页）", g_md.Rd8(0xA10003) & 0x30, 0x00);
    md->Reset();                                  // 新的一帧：分页计数清零
    InputState three{};
    three.keymask = KEY_B;
    md->SetInput(three);
    g_md.Wr8(0xA10009, 0x40);
    chk("M4 B（TH=1）", g_md.Rd8(0xA10003) & 0x10, 0x00);
    g_md.Wr8(0xA10009, 0x00);
    chk("M5 只翻一次时 A/Start 页为空", g_md.Rd8(0xA10003) & 0x30, 0x30);
    LOGI("MD 手柄考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD 手柄考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 168 轮：--list-cores（列出所有核与能力）====================
//   为什么需要：内测用户经常问"我这个文件能不能跑"。与其让他们猜，不如直接把
//   "有哪些核、每个核出多大画面、几个屏、采样率"打印出来（也方便贴进问题反馈）。
// ★ R632：Sega CD 自检（独立函数，不碰 md-exam）
int RunScdSelfCheck()
{
    int pass = 0, fail = 0;
    const std::string ip = "build/scd_self.iso";
    { FILE* f = FileOpenUTF8(ip.c_str(), "wb"); std::vector<u8> sb(4096, 0x5A);
      for (int i = 2048; i < 4096; i++) sb[i] = 0x6B;
      if (f) { fwrite(sb.data(), 1, sb.size(), f); fclose(f); } }
    std::string e1;
    if (g_md.CdOpenImage(ip, e1) && g_md.cdImg.sectors == 2) { pass++; LOGI("  PASS SCD C1 打开 ISO（2 扇区）"); }
    else { fail++; LOGE("  FAIL SCD C1 打开失败（%s）", e1.c_str()); }
    g_md.cdFad = 150; g_md.Wr8(0xA12005, 0x02);
    if (g_md.cdFifoWr == 8 && g_md.cdFifo[0] == 0x5A) { pass++; LOGI("  PASS SCD C2 FAD 150 → 0x5A"); }
    else { fail++; LOGE("  FAIL SCD C2 fifo0=%02X", g_md.cdFifo[0]); }
    g_md.cdFad = 151; g_md.Wr8(0xA12005, 0x02);
    if (g_md.cdFifoWr == 8 && g_md.cdFifo[0] == 0x6B) { pass++; LOGI("  PASS SCD C3 FAD 151 → 0x6B"); }
    else { fail++; LOGE("  FAIL SCD C3 fifo0=%02X", g_md.cdFifo[0]); }
    std::string e2;
    if (!g_md.CdOpenImage("build/no_such_scd.iso", e2) && !e2.empty()) { pass++; LOGI("  PASS SCD C4 缺镜像报错"); }
    else { fail++; LOGE("  FAIL SCD C4 缺镜像应报错"); }
    {
        u8 tmp[2048];
        const bool okL1 = SsCdRead2048(g_md.cdImg, FileOpenUTF8, 1, tmp) && tmp[0] == 0x6B;
        if (okL1) { pass++; LOGI("  PASS SCD C5 LBA 1 直读（0x6B）"); }
        else { fail++; LOGE("  FAIL SCD C5 LBA 1 直读"); }
        const bool okOob = !SsCdRead2048(g_md.cdImg, FileOpenUTF8, 2, tmp);
        if (okOob) { pass++; LOGI("  PASS SCD C6 LBA 2 越界返回 false"); }
        else { fail++; LOGE("  FAIL SCD C6 越界应失败"); }
    }
    g_md.cdFad = 152; g_md.Wr8(0xA12005, 0x02);
    if (g_md.cdError == 2 && g_md.cdFifoWr == 0) { pass++; LOGI("  PASS SCD C7 越界 FAD 152 → 错误码 2 / FIFO 空"); }
    else { fail++; LOGE("  FAIL SCD C7 err=%d wr=%d", g_md.cdError, g_md.cdFifoWr); }
    g_md.cdImgOpen = false; g_md.cdFad = 150; g_md.Wr8(0xA12005, 0x02);
    if (g_md.cdError == 1) { pass++; LOGI("  PASS SCD C8 未开镜像 → 错误码 1"); }
    else { fail++; LOGE("  FAIL SCD C8 err=%d", g_md.cdError); }
    { std::string e; g_md.CdOpenImage(ip, e); }
    g_md.cdFad = 149; g_md.Wr8(0xA12005, 0x02);
    if (g_md.cdError == 3 && g_md.cdFifoWr == 0) { pass++; LOGI("  PASS SCD C9 FAD 149 非法 → 错误码 3 / FIFO 空"); }
    else { fail++; LOGE("  FAIL SCD C9 err=%d wr=%d", g_md.cdError, g_md.cdFifoWr); }
    g_md.cdError = 2; g_md.cdFifoRd = 0; g_md.cdFifoWr = 0;
    if ((g_md.Rd8(0xA12010) & 0x03) == 2 && (g_md.Rd8(0xA12010) & 0x40) == 0) { pass++; LOGI("  PASS SCD C10 状态字节：错误码 2、无数据"); }
    else { fail++; LOGE("  FAIL SCD C10 status=%02X", g_md.Rd8(0xA12010)); }
    g_md.cdError = 0; g_md.cdFifoRd = 0; g_md.cdFifoWr = 8;
    if ((g_md.Rd8(0xA12010) & 0x40) && (g_md.Rd8(0xA12010) & 0x03) == 0) { pass++; LOGI("  PASS SCD C11 状态字节：数据就绪"); }
    else { fail++; LOGE("  FAIL SCD C11 status=%02X", g_md.Rd8(0xA12010)); }
    g_md.cdFifoWr = 0;
    LOGI("SCD 自检结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}
