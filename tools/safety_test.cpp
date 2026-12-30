// Cross-platform boundary & malformed-input safety test suite for Y-Emulator.
// Verifies safe handling of malformed/truncated ROMs, corrupt archives, path traversal,
// corrupt save states, malformed RMS stores, and DOS sandbox path restrictions
// (both read-only dos/ and writable dos_out/).

#include "common.h"
#include "core/android_bridge.h"
#include "core/archive7z.h"
#include "core/core_api.h"
#include "core/dos.h"
#include "core/engine.h"
#include "core/nds.h"
#include "core/rewind.h"
#include "core/rms.h"
#include "core/zipfile.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

void LogInit(const char* path) { (void)path; }
void LogWrite(LogLevel, const char*, ...) {}
int RunCoreAudio(const char* id, const char* rom, int frames);

namespace {

int g_pass = 0;
int g_fail = 0;

void Check(const char* name, bool ok)
{
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::printf("[FAIL] %s\n", name);
    }
}

void WriteBytes(const std::filesystem::path& p, const std::vector<uint8_t>& data)
{
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!data.empty()) f.write(reinterpret_cast<const char*>(data.data()), (std::streamsize)data.size());
}

std::vector<uint8_t> MakeStoredZip(const std::string& entryName, const std::vector<uint8_t>& payload)
{
    auto push16 = [](std::vector<uint8_t>& b, uint16_t v) {
        b.push_back((uint8_t)(v & 0xFF));
        b.push_back((uint8_t)((v >> 8) & 0xFF));
    };
    auto push32 = [](std::vector<uint8_t>& b, uint32_t v) {
        b.push_back((uint8_t)(v & 0xFF));
        b.push_back((uint8_t)((v >> 8) & 0xFF));
        b.push_back((uint8_t)((v >> 16) & 0xFF));
        b.push_back((uint8_t)((v >> 24) & 0xFF));
    };

    std::vector<uint8_t> out;
    // Local file header
    push32(out, 0x04034B50u);
    push16(out, 20);
    push16(out, 0);
    push16(out, 0);
    push16(out, 0);
    push16(out, 0);
    push32(out, 0);
    push32(out, (uint32_t)payload.size());
    push32(out, (uint32_t)payload.size());
    push16(out, (uint16_t)entryName.size());
    push16(out, 0);
    out.insert(out.end(), entryName.begin(), entryName.end());
    out.insert(out.end(), payload.begin(), payload.end());

    const uint32_t cdOff = (uint32_t)out.size();
    // Central directory header
    push32(out, 0x02014B50u);
    push16(out, 20);
    push16(out, 20);
    push16(out, 0);
    push16(out, 0);
    push16(out, 0);
    push16(out, 0);
    push32(out, 0);
    push32(out, (uint32_t)payload.size());
    push32(out, (uint32_t)payload.size());
    push16(out, (uint16_t)entryName.size());
    push16(out, 0);
    push16(out, 0);
    push16(out, 0);
    push16(out, 0);
    push32(out, 0);
    push32(out, 0);
    out.insert(out.end(), entryName.begin(), entryName.end());

    const uint32_t cdSize = (uint32_t)out.size() - cdOff;
    // End of central directory
    push32(out, 0x06054B50u);
    push16(out, 0);
    push16(out, 0);
    push16(out, 1);
    push16(out, 1);
    push32(out, cdSize);
    push32(out, cdOff);
    push16(out, 0);
    return out;
}

// Builds a minimal 16-bit DOS .COM program loaded at 0x0100:
// Calls INT 21h AH=3Ch (create file) with DS:DX pointing to `filename`,
// writes "OK" via AH=40h if CF==0, closes handle via AH=3Eh, and exits via AH=4Ch
// with exit code AL=0 on success or AL=1 if create failed.
std::vector<uint8_t> MakeDosCreateTestCom(const std::string& filename)
{
    std::vector<uint8_t> com;
    // 0100: B4 3C        MOV AH, 3Ch
    // 0102: 31 C9        XOR CX, CX
    // 0104: BA xx xx     MOV DX, pathOff
    // 0107: CD 21        INT 21h
    // 0109: 72 15        JC  fail (+21 -> 0120)
    // 010B: 89 C3        MOV BX, AX        (handle)
    // 010D: B4 40        MOV AH, 40h       (write)
    // 010F: B9 02 00     MOV CX, 2
    // 0112: BA yy yy     MOV DX, dataOff
    // 0115: CD 21        INT 21h
    // 0117: B4 3E        MOV AH, 3Eh       (close)
    // 0119: CD 21        INT 21h
    // 011B: B8 00 4C     MOV AX, 4C00h     (exit 0)
    // 011E: CD 21        INT 21h
    // 0120: B8 01 4C     MOV AX, 4C01h     (exit 1)
    // 0123: CD 21        INT 21h
    // 0125: data ("OK")
    // 0127: filename + '\0'
    const uint16_t dataOff = 0x0125;
    const uint16_t pathOff = 0x0127;
    com = {
        0xB4, 0x3C,
        0x31, 0xC9,
        0xBA, (uint8_t)(pathOff & 0xFF), (uint8_t)(pathOff >> 8),
        0xCD, 0x21,
        0x72, 0x15,
        0x89, 0xC3,
        0xB4, 0x40,
        0xB9, 0x02, 0x00,
        0xBA, (uint8_t)(dataOff & 0xFF), (uint8_t)(dataOff >> 8),
        0xCD, 0x21,
        0xB4, 0x3E,
        0xCD, 0x21,
        0xB8, 0x00, 0x4C,
        0xCD, 0x21,
        0xB8, 0x01, 0x4C,
        0xCD, 0x21,
        'O', 'K'
    };
    for (char c : filename) com.push_back((uint8_t)c);
    com.push_back(0);
    return com;
}

namespace fs = std::filesystem;
const auto fixtureRoot = fs::path(__FILE__).parent_path().parent_path();
const auto samples = fixtureRoot / "samples";

void CheckNdsStates(const fs::path& tmpDir)
{
    Check("LoadState rejects empty blob when unloaded", !yeng::LoadState(""));
    std::string err, state;
    Check("load bundled NDS fixture", yeng::Load("nds", (samples / "nds-2d.nds").string(), err) == 0);
    yeng::RunFrames(2);
    Check("save live NDS state", yeng::SaveState(state) && state.size() > 8);
    yeng::RunFrames(1);
    const auto frame = g_nds.frameCount;
    Check("LoadState rejects garbage magic", !yeng::LoadState("NOT_A_VALID_STATE_HEADER_1234567890"));
    Check("LoadState rejects truncated header", !yeng::LoadState("HMDSSAV"));
    Check("truncated live state rejected before frame changes",
          !yeng::LoadState(state.substr(0, state.size() / 2)) && g_nds.frameCount == frame);
    Check("complete snapshot restores earlier frame", yeng::LoadState(state) && g_nds.frameCount + 1 == frame);
    const auto slot = (tmpDir / "slot.state").string();
    std::vector<uint8_t> diskState, memoryState;
    Check("file and memory snapshots use identical bytes",
          g_nds.SaveStateMem(memoryState) && g_nds.SaveState(slot, err) &&
          yandroid::ReadBinaryFile(slot, diskState) && diskState == memoryState);
    yeng::RunFrames(1);
    Check("saved file loads at original frame", g_nds.LoadState(slot, err) && g_nds.frameCount + 1 == frame);
}

void CheckNdsBattery(const fs::path& tmpDir, const fs::path& emptyFile)
{
    std::error_code ec;
    std::string err;
    const auto sav = (tmpDir / "saves" / "game.sav").string();
    std::vector<uint8_t> first(512 * 1024, 0x5a);
    first.front() = 0x34;
    std::vector<uint8_t> large(1024 * 1024, 0xee);
    large.front() = 0x81;
    large.back() = 0x42;
    Check("create battery file", yandroid::AtomicWriteFile(sav, first.data(), first.size()));
    Check("replace existing battery file", yandroid::AtomicWriteFile(sav, large.data(), large.size()));
    Check("import entire battery including bytes above 512 KiB", yeng::LoadBatteryFile(sav) && g_nds.save == large);
    g_nds.saveDirty = true;
    g_nds.savePath = sav;
    Check("empty battery leaves current data and dirty flag intact",
          !g_nds.SaveLoadFile(emptyFile.string()) && g_nds.save == large && g_nds.saveDirty);
    Check("new ROM starts with independent blank battery",
          yeng::Load("nds", (samples / "nds-2d-layers.nds").string(), err) == 0 &&
          g_nds.save == std::vector<uint8_t>(512 * 1024, 0xff) && !g_nds.saveDirty && g_nds.savePath.empty());
    Check("new game does not flush previous game's battery", !yeng::FlushBatteryFile(sav, false));
    Check("load previous save from disk", g_nds.SaveLoadFile(sav) && g_nds.save == large);
    const fs::path blocked = tmpDir / "blocked.sav";
    fs::create_directory(blocked, ec);
    g_nds.saveDirty = true;
    Check("failed replace preserves destination directory",
          !yandroid::AtomicWriteFile(blocked.string(), first.data(), first.size()) && fs::is_directory(blocked));
    Check("failed battery write remains retryable", !g_nds.SaveWriteFile(blocked.string()) && g_nds.saveDirty);
    Check("failed save-state write preserves directory", !g_nds.SaveState(blocked.string(), err) && fs::is_directory(blocked));
    g_nds.save = first;
    Check("successful retry clears dirty flag", g_nds.SaveWriteFile(sav) && !g_nds.saveDirty);
    std::vector<uint8_t> readback;
    Check("retry replaced entire file", yandroid::ReadBinaryFile(sav, readback) && readback == first);
    Check("failed battery import cannot be overwritten by periodic flush",
          !yeng::LoadBatteryFile(emptyFile.string()) && !yeng::FlushBatteryFile(emptyFile.string(), false) &&
          fs::file_size(emptyFile) == 0);
    const auto fresh = (tmpDir / "fresh.sav").string();
    Check("missing battery can be created and unchanged data is skipped",
          !yeng::LoadBatteryFile(fresh) && yeng::FlushBatteryFile(fresh, false) &&
          !yeng::FlushBatteryFile(fresh, false) && yandroid::ReadBinaryFile(fresh, readback) && readback == first);
}

void CheckNdsRewindAndScreens()
{
    std::string err, state;
    yeng::RewindConfigure(true, 3, 16 << 20, 2);
    yeng::RunFramesPresent(5);
    Check("rewind samples individual emulated frames", yeng::RewindCount() == 2);
    const auto current = g_nds.frameCount;
    Check("rewind restores latest sampled frame", yeng::RewindPop() && g_nds.frameCount + 1 == current);
    yeng::RunFrames(1);
    Check("rewind restarts sampling interval", yeng::RewindCount() == 1);
    Check("refused load preserves rewind history", !yeng::LoadState("invalid") && yeng::RewindCount() == 1);
    Check("successful state load discards old timeline",
          yeng::SaveState(state) && yeng::LoadState(state) && !yeng::RewindAvailable());
    yeng::RunFrames(3);
    yeng::Reset();
    Check("reset clears history but keeps rewind enabled", yeng::RewindEnabled() && !yeng::RewindAvailable());
    yeng::RunFrames(3);
    Check("switching games clears snapshots", yeng::RewindCount() == 1 &&
          yeng::Load("nds", (samples / "nds-2d.nds").string(), err) == 0 && !yeng::RewindPop());
    yeng::RunFrames(1);
    Check("new session gets a full sampling interval", !yeng::RewindAvailable());
    yeng::RunFrames(1);
    bool screensOk = true;
    for (int scale : {2, 3, 4, 5, 6, 2, 1}) {
        yeng::SetNdsHdScale(scale);
        int w0, h0, w1, h1;
        const auto* top = yeng::Screen(0, w0, h0);
        const auto* bottom = yeng::Screen(1, w1, h1);
        if (!top || !bottom || top == bottom || w0 != 256 * scale || h0 != 192 * scale ||
            w0 != w1 || h0 != h1) {
            screensOk = false;
            break;
        }
        std::vector<uint16_t> expected(w0 * h0);
        NdsUpscale2DHiRes(g_nds.screenTop, 256, 192, scale, expected.data());
        screensOk &= std::equal(expected.begin(), expected.end(), top);
        NdsUpscale2DHiRes(g_nds.screenBot, 256, 192, scale, expected.data());
        screensOk &= std::equal(expected.begin(), expected.end(), bottom);
    }
    Check("2D fixture keeps independent screen pixels across HD scale changes", screensOk);
    yeng::Unload();
    Check("unload releases rewind history", !yeng::RewindAvailable());
    yeng::RewindConfigure(false, 1, 4096, 1);
}

void CheckRewindBuffer()
{
    RewindBuffer a, b;
    a.Configure(true, 2, 4096, 1);
    b.Configure(true, 2, 4096, 1);
    std::vector<uint8_t> snap(2048, 0x12);
    const auto* original = snap.data();
    a.Push(std::move(snap));
    b.Push(std::vector<uint8_t>(16, 0x34));
    const auto* one = a.Pop();
    Check("owned snapshot transfers without copying", one && one->data() == original);
    const auto* two = b.Pop();
    Check("pop buffers are independent", one && two && !one->empty() && !two->empty() &&
          one->front() == 0x12 && two->front() == 0x34);
    a.Push(std::vector<uint8_t>(2048, 1));
    a.Push(std::vector<uint8_t>(2048, 2));
    a.Push(std::vector<uint8_t>(3072, 3));
    Check("count and byte limits evict oldest first", a.Count() == 1 && a.Bytes() == 3072 &&
          a.DroppedByCount() == 1 && a.DroppedByBytes() == 1);
    Check("oversized snapshot preserves history",
          !a.Push(std::vector<uint8_t>(4097, 4)) && a.Count() == 1 && a.Bytes() == 3072);
}

void CheckFixedBackups(const fs::path& tmpDir)
{
    const auto rom = tmpDir / "first.sfc";
    const auto sav = tmpDir / "first.sav";
    const auto second = tmpDir / "second.sfc";
    WriteBytes(rom, std::vector<uint8_t>(0x8000));
    WriteBytes(second, std::vector<uint8_t>(0x8000));
    WriteBytes(sav, {0x51, 0x37});
    std::string err;
    Check("SFC keeps SRAM through load and reset",
          yeng::Load("sfc", rom.string(), err) == 0 && g_sfc.sram[0] == 0x51 && g_sfc.sram[1] == 0x37);
    g_sfc.sram[0] = 0x76;
    yeng::Reset();
    Check("SFC soft reset keeps unsaved progress", g_sfc.sram[0] == 0x76);
    Check("SFC new cartridge clears previous SRAM",
          yeng::Load("sfc", second.string(), err) == 0 && g_sfc.sram[0] == 0);
    yeng::Unload();

    const auto gbPath = (tmpDir / "test-gb.sav").string();
    const auto gbaPath = (tmpDir / "test-gba.sav").string();
    g_gb.ramBanks = 1;
    g_gb.savEnabled = g_gb.savDirty = true;
    g_gb.eram[0] = 0x77;
    Check("GB commits one bank", g_gb.SaveFlushFile(gbPath) && !g_gb.savDirty && fs::file_size(gbPath) == 8192);
    g_gb.eram[0] = 0;
    Check("GB reads back the bank", g_gb.SaveLoadFile(gbPath) && g_gb.eram[0] == 0x77);
    g_gb.ramBanks = 16;
    std::vector<uint8_t> padded(128 * 1024, 0x63);
    WriteBytes(gbPath, padded);
    Check("GB maps only available cartridge RAM", g_gb.RamBytes() == sizeof(g_gb.eram) &&
          g_gb.SaveLoadFile(gbPath) && g_gb.eram[sizeof(g_gb.eram) - 1] == 0x63);
    g_gb.eram[0] = padded[0] = 0x41;
    std::vector<uint8_t> readback;
    Check("GB preserves unmapped tail of an existing backup", g_gb.SaveFlushFile(gbPath, true) &&
          yandroid::ReadBinaryFile(gbPath, readback) && readback == padded);
    const auto gbRom = fixtureRoot / "gba" / "hmds-gbtest.gb";
    Check("shared engine loads padded GB backup",
          yeng::Load("gb", gbRom.string(), err) == 0 && yeng::LoadBatteryFile(gbPath));
    g_gb.eram[0] = padded[0] = 0x55;
    Check("shared engine flush keeps unmapped bytes", yeng::FlushBatteryFile(gbPath, false) &&
          yandroid::ReadBinaryFile(gbPath, readback) && readback == padded);
    yeng::Unload();
    g_gb.mbc = 2;
    g_gb.ramEnable = true;
    g_gb.Wr(0xa000, 0xb6);
    Check("MBC2 nibble writes mark battery dirty", g_gb.savDirty && g_gb.eram[0] == 6);
    g_gba.savEnabled = g_gba.savDirty = true;
    g_gba.backupMem[0] = 0x87;
    Check("GBA commits its configured backup capacity", g_gba.SaveFlushFile(gbaPath) &&
          !g_gba.savDirty && fs::file_size(gbaPath) == g_gba.BackupCap());
    g_gba.backupMem[0] = 0;
    Check("GBA reads back the backup", g_gba.SaveLoadFile(gbaPath) && g_gba.backupMem[0] == 0x87);
    g_gba.savDirty = true;
    Check("failed GBA write does not discard unsaved data", !g_gba.SaveFlushFile(tmpDir.string()) && g_gba.savDirty);
}

void CheckOnDemandAudio(const fs::path& tmpDir)
{
    const auto psx = tmpDir / "loop.ps-exe";
    std::vector<uint8_t> exe(0x808);
    std::memcpy(exe.data(), "PS-X EXE", 8);
    exe[0x12] = exe[0x1a] = 1;     // entry and load address 0x80010000
    exe[0x13] = exe[0x1b] = 0x80;
    exe[0x1c] = 8;
    exe[0x801] = 0x40;             // j 0x80010000, nop
    exe[0x803] = 0x08;
    WriteBytes(psx, exe);
    auto finishes = [](const char* core, const fs::path& rom) {
        const int rc = RunCoreAudio(core, rom.string().c_str(), 4);
        return rc == 0 || rc == 4;  // audio or silence, both require actual samples
    };
    Check("CPS2 audio diagnostic terminates", finishes("cps2", samples / "cps2-demo.bin"));
    Check("NeoGeo audio diagnostic terminates", finishes("neogeo", samples / "neogeo-demo.p1"));
    Check("PSX audio diagnostic terminates", finishes("psx", psx));
}

}  // namespace

int main()
{
    std::error_code ec;
    const fs::path origCwd = fs::current_path(ec);
    // Don't delete another test process's files when CTest and the report run together.
    const fs::path tmpDir = fs::temp_directory_path(ec) /
        ("ycore_safety_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (ec || !fs::create_directory(tmpDir, ec)) {
        std::puts("[FAIL] cannot create isolated test directory");
        return 1;
    }

    // 1. Malformed / empty / truncated ROMs across core loaders
    const fs::path emptyFile = tmpDir / "empty.bin";
    const fs::path tinyFile = tmpDir / "tiny.bin";
    const fs::path garbageFile = tmpDir / "garbage.bin";
    WriteBytes(emptyFile, {});
    WriteBytes(tinyFile, { 0xFF, 0x00, 0xAA, 0x55, 0x13 });
    std::vector<uint8_t> junk(4096);
    for (size_t i = 0; i < junk.size(); ++i) junk[i] = (uint8_t)((i * 73u + 19u) & 0xFFu);
    WriteBytes(garbageFile, junk);

    const char* cores[] = { "nds", "gba", "gb", "nes", "md", "sfc", "pce", "wsc", "sms", "msx", "zx", "dos", "n64" };
    for (const char* core : cores) {
        std::string err;
        const int rcEmpty = yeng::Load(core, emptyFile.string(), err);
        if (rcEmpty == 0) yeng::RunFrames(1);
        yeng::Unload();

        err.clear();
        const int rcTiny = yeng::Load(core, tinyFile.string(), err);
        if (rcTiny == 0) yeng::RunFrames(1);
        yeng::Unload();

        err.clear();
        const int rcJunk = yeng::Load(core, garbageFile.string(), err);
        if (rcJunk == 0) yeng::RunFrames(2);
        yeng::Unload();
    }
    Check("malformed/empty/truncated ROMs handled without crash across 13 cores", true);

    // 2. Exercise live cartridge sessions, including invalid and partial saves.
    CheckNdsStates(tmpDir);
    CheckNdsBattery(tmpDir, emptyFile);
    CheckNdsRewindAndScreens();
    CheckRewindBuffer();
    CheckFixedBackups(tmpDir);

    // 3. Corrupt ZIP / truncated ZIP / path-traversal ZIP containment
    {
        std::vector<uint8_t> badZip = { 'P', 'K', 0x03, 0x04, 0xFF, 0xFF, 0x00, 0x01 };
        ZipArchive z;
        Check("ZipOpen rejects truncated/corrupt ZIP", !ZipOpen(badZip.data(), badZip.size(), z));

        const fs::path travZip = tmpDir / "traversal.zip";
        WriteBytes(travZip, MakeStoredZip("../../evil_escape.nes", { 'N', 'E', 'S', 0x1A, 1, 1, 0, 0 }));
        std::string resolved, outCore, outErr;
        const bool okTrav = yandroid::ResolveRomPath(travZip.string(), tmpDir.string(), resolved, outCore, outErr);
        Check("ResolveRomPath confines path-traversal ZIP entry inside zipcache",
              okTrav && outCore == "nes" &&
              resolved.find("zipcache") != std::string::npos &&
              resolved.find("..") == std::string::npos);

        const fs::path absZip = tmpDir / "abs.zip";
        WriteBytes(absZip, MakeStoredZip("/etc/passwd.nes", { 'N', 'E', 'S', 0x1A, 1, 1, 0, 0 }));
        resolved.clear(); outCore.clear(); outErr.clear();
        const bool okAbs = yandroid::ResolveRomPath(absZip.string(), tmpDir.string(), resolved, outCore, outErr);
        Check("ResolveRomPath strips leading slash / absolute path inside zipcache",
              okAbs && resolved.find("zipcache") != std::string::npos && resolved.find("/etc/") == std::string::npos);

        const fs::path badArchive = tmpDir / "corrupt.zip";
        WriteBytes(badArchive, badZip);
        resolved.clear(); outCore.clear(); outErr.clear();
        Check("ResolveRomPath rejects corrupt ZIP with error message",
              !yandroid::ResolveRomPath(badArchive.string(), tmpDir.string(), resolved, outCore, outErr) && !outErr.empty());
    }

    // 4. Corrupt .7z container & malformed LZMA/CHD payloads rejected safely
    {
        std::vector<uint8_t> bad7z = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C, 0x00, 0x04, 0xFF, 0xFF, 0xFF };
        Archive7z a7;
        Check("Archive7zOpen rejects truncated/corrupt .7z safely",
              !Archive7zOpen(bad7z.data(), bad7z.size(), a7));

        std::vector<uint8_t> badCso = { 'C', 'I', 'S', 'O', 0xFF, 0xFF, 0x00, 0x00 };
        std::vector<uint8_t> out;
        std::string errCso;
        Check("DecompressCsoBuffer rejects truncated .cso safely",
              !DecompressCsoBuffer(badCso.data(), badCso.size(), out, 1024 * 1024, &errCso));
    }

    // 5. Corrupt / truncated J2ME RMS store rejected safely
    {
        const fs::path badRms = tmpDir / "corrupt.rms";
        // Valid RSM1 magic, claims 5 records, first record claims 10000 bytes but file ends early
        WriteBytes(badRms, { 'R', 'S', 'M', '1', 5, 0, 0, 0, 0x10, 0x27, 0, 0, 0xAA, 0xBB });
        RmsStore st;
        std::string err;
        Check("RmsStore::Open rejects truncated record cleanly",
              !st.Open("corrupt", tmpDir.string(), err) && st.LastBadRecord() == 1);

        RmsRepairInfo info;
        Check("RmsStore::Repair dry-run flags bad record without crashing",
              RmsStore::Repair(tmpDir.string(), "corrupt", false, &info) &&
              info.magicOk && info.claimed == 5 && info.kept == 0 && info.badRec == 1);
    }

    // 6. DOS sandbox path validation & live INT 21h dos_out/ isolation test
    {
        bool ok = false;
        Check("DosPathToHost rejects drive letter", DosCore::DosPathToHost("C:\\autoexec.bat", &ok, "dos_out/").empty() && !ok);
        Check("DosPathToHost rejects parent traversal ..", DosCore::DosPathToHost("..\\secret.txt", &ok, "dos_out/").empty() && !ok);
        Check("DosPathToHost rejects nested traversal", DosCore::DosPathToHost("sub/../../escape.txt", &ok, "dos_out/").empty() && !ok);
        Check("DosPathToHost rejects leading slash", DosCore::DosPathToHost("/etc/passwd", &ok, "dos/").empty() && !ok);
        Check("DosPathToHost rejects wildcard in file open", DosCore::DosPathToHost("a*.txt", &ok, "dos_out/").empty() && !ok);
        const std::string goodIn = DosCore::DosPathToHost("data\\hello.txt", &ok, "dos/");
        Check("DosPathToHost maps valid relative input into dos/", ok && goodIn == "dos/data/hello.txt");
        const std::string goodOut = DosCore::DosPathToHost("save\\out.bin", &ok, "dos_out/");
        Check("DosPathToHost maps valid relative output into dos_out/", ok && goodOut == "dos_out/save/out.bin");

        // Run live DOS .COM programs inside isolated temp cwd
        const fs::path dosWork = tmpDir / "dos_sandbox_cwd";
        fs::create_directories(dosWork, ec);
        fs::current_path(dosWork, ec);

        // 6a. Escape attempt (..\\escape.txt) must be denied by INT 21h AH=3Ch
        const fs::path evilCom = dosWork / "evil.com";
        WriteBytes(evilCom, MakeDosCreateTestCom("..\\escape.txt"));
        auto dosEvil = std::make_unique<DosCore>();
        std::string dosErr;
        Check("DOS loads evil traversal .COM", dosEvil->LoadROM(evilCom.string(), dosErr));
        for (int f = 0; f < 5 && !dosEvil->Halted(); ++f) dosEvil->RunFrame();
        Check("DOS INT 21h AH=3Ch denies ..\\escape.txt and creates no escaped file",
              dosEvil->Halted() && dosEvil->LastExitCode() == 1 &&
              !fs::exists(tmpDir / "escape.txt", ec));
        dosEvil->CloseAllFiles();

        // 6b. Valid relative write (safe.txt) must land strictly inside dos_out/safe.txt
        const fs::path okCom = dosWork / "safe.com";
        WriteBytes(okCom, MakeDosCreateTestCom("safe.txt"));
        auto dosOk = std::make_unique<DosCore>();
        dosErr.clear();
        Check("DOS loads safe write .COM", dosOk->LoadROM(okCom.string(), dosErr));
        for (int f = 0; f < 5 && !dosOk->Halted(); ++f) dosOk->RunFrame();
        dosOk->CloseAllFiles();
        const fs::path expectedOut = dosWork / "dos_out" / "safe.txt";
        bool contentOk = false;
        if (fs::exists(expectedOut, ec)) {
            std::ifstream f(expectedOut, std::ios::binary);
            std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            contentOk = (body == "OK");
        }
        Check("DOS INT 21h AH=3Ch/40h writes relative path strictly inside dos_out/",
              dosOk->Halted() && dosOk->LastExitCode() == 0 && contentOk &&
              !fs::exists(dosWork / "safe.txt", ec));

        fs::current_path(origCwd, ec);
    }

    // 7. On-demand mixers never return an empty queue.
    CheckOnDemandAudio(tmpDir);

    fs::remove_all(tmpDir, ec);
    std::printf("ycore-safety-test: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
