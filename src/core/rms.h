#pragma once
// ============================================================================
// rms.h —— ★ 第 456 轮：J2ME RecordStore（RMS）最小实现的**核心逻辑**
//
//   为什么单独拆出来：RMS 的"记录库"语义（自增 id、等长/变长读回、落盘再读回）
//   与 JVM/MIDP 的调用约定无关。拆成独立类后可以**直接考卷断言**，
//   不用为了测"存了能不能读回"去编一个 MIDlet 的 class 文件。
//
//   存储格式（rms/<库名>.rms，小端）：
//     [u32 magic 'RMS1'][u32 记录数][u32 长度][字节…] …
//   刻意不做：加密、共享库（shared=true）、事件监听、listRecordStores。
// ============================================================================
#include <cstdint>
#include <string>
#include <vector>

// ★ 第 503 轮：坏库修复的扫描结果（与 RmsStore 分开：修的是**文件**，不是内存里的库）
struct RmsRepairInfo {
    int claimed = 0;      // 文件头自称多少条
    int kept = 0;         // 实际能读出来的完好条数
    int badRec = 0;       // 坏在第几条（0 = 没坏）
    bool magicOk = false; // 文件头是不是本项目的 RSM1
    bool wrote = false;   // 是否真的落盘了
    std::string backup;   // 落盘时的备份文件名（空 = 没备份）
    std::string err;
};

class RmsStore {
public:
    bool Open(const std::string& name, const std::string& dir, std::string& err);
    int  AddRecord(const std::vector<uint8_t>& data);            // 返回 1 起的 id
    bool GetRecord(int id, std::vector<uint8_t>* out) const;
    bool SetRecord(int id, const std::vector<uint8_t>& data);
    int  NumRecords() const { return (int)recs_.size(); }
    bool Save() const;
    void Delete();

    // ★ 第 499 轮：坏在哪一条（1 起；0 = 没坏）。报错文案与这个字段同源。
    int  LastBadRecord() const { return lastBadRec_; }

    // ★ 第 503 轮：把坏库截到**最后一个完好记录**。write=false 时只扫描不落盘（dry-run）。
    //   返回 false 表示"连文件头都不是 RSM1"或读写失败（这种救不回来）。
    static bool Repair(const std::string& dir, const std::string& name, bool write,
                       RmsRepairInfo* info);

    const std::string& Name() const { return name_; }
    const std::string& Path() const { return path_; }
    bool Opened() const { return opened_; }

private:
    std::string name_, dir_, path_;
    std::vector<std::vector<uint8_t>> recs_;
    bool opened_ = false;
    int  lastBadRec_ = 0;
};
