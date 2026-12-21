// ============================================================================
// jvm.h —— 字节码解释器（★ 第 148–150 轮）
//
//   口径：**先求"跑得对"，不求"跑得全"**。
//     · 值只有 int 宽（int + 引用）；long/float/double 尚不支持
//     · 数组只有 int 数组；没有异常机制、没有接口调用
//     · 任何不支持的指令/越界操作 ⇒ 明确报错并停止（**不静默跳过、不猜**）
//
//   ★ 第 150 轮新增 JvmLoader：名字 → class 字节（内存表 / 目录 / JAR 三种来源），
//   解释器按 owner 去加载，从而支持**跨类**的 new / 字段 / 静态调用 / 虚拟调用。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct ClassFile;

// 解释执行结果
struct JvmResult {
    bool ok = false;
    int32_t value = 0;          // 若方法返回 int，这里拿结果
    int64_t steps = 0;          // 执行了多少条指令（防死循环的证据/判据）
    std::string printed;        // System.out.print 的累积输出（预留）
    std::string err;
};

// 类加载器：把"内部类名"（如 `a/b/C`）变成 class 字节
struct JvmLoader {
    // 内存里的类（考卷/单类执行用）
    std::vector<std::pair<std::string, std::vector<uint8_t>>> memory;
    // 已解析好的类（单类执行路径直接塞这里，省一次序列化）
    std::vector<const ClassFile*> preloaded;
    // 目录：按 `<dir>/a/b/C.class` 找
    std::string dir;
    // JAR：按 `a/b/C.class` 条目找
    std::vector<uint8_t> jar;

    bool Resolve(const std::string& name, std::vector<uint8_t>& out) const;
};

// 单类执行：cf 里名为 method 的静态方法（兼容第 148/149 轮的用法）
JvmResult JvmRun(const ClassFile& cf, const std::string& method,
                 const std::vector<int32_t>& args = {},
                 int64_t maxSteps = 50000000);

// 多类执行：从 mainClass 的静态方法开始，其余类按 loader 加载
JvmResult JvmRunProgram(const JvmLoader& loader, const std::string& mainClass,
                        const std::string& method,
                        const std::vector<int32_t>& args = {},
                        int64_t maxSteps = 50000000);

// ============================================================================
// ★ 第 152 轮：宿主接口 —— 让"上层"（MIDP 壳、未来的 MIDlet 运行时）能接管
//   `javax/microedition/...` 这些**没有 class 文件**的库类调用。
// ============================================================================
struct JvmHostCtx {
    virtual ~JvmHostCtx() = default;
    virtual int Alloc(int kind, const std::string& cls) = 0;      // 在解释器堆上分配（返回句柄）
    virtual int NewString(const std::string& s) = 0;              // 造一个字符串对象
    virtual std::string ClassOf(int32_t ref) = 0;                 // 句柄 → 类名（0 返回空）
    virtual std::string GetString(int32_t ref) = 0;               // 句柄 → 字符串内容（非字符串返回空）
};

struct JvmHost {
    virtual ~JvmHost() = default;
    // 返回 0 = 不认识（走原逻辑）；1 = 已处理成功（rv 有效）；-1 = 已处理但失败（err 已写）
    virtual int NativeCall(JvmHostCtx& ctx, const std::string& cls, const std::string& method,
                           const std::string& desc, const std::vector<int32_t>& locals,
                           int32_t& rv, std::string& err) = 0;
};

// 会话：**堆与类池跨多次调用保持**（MIDlet 的生命周期需要这样）
//   p 是内部实现（JvmImpl）的指针，刻意用 void*：实现放在 .cpp 的匿名 namespace 里，
//   这样头文件不需要暴露解释器的内部结构。
struct JvmSession {
    explicit JvmSession(const JvmLoader& loader, JvmHost* host = nullptr);
    ~JvmSession();
    JvmSession(const JvmSession&) = delete;
    JvmSession& operator=(const JvmSession&) = delete;

    JvmResult Call(const std::string& cls, const std::string& method,
                   const std::string& desc = "", const std::vector<int32_t>& locals = {});
    int NewObject(const std::string& cls);          // 0 = 失败
    const std::string& Printed() const;

    void* p = nullptr;
};
