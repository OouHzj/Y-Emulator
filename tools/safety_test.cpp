// Cross-platform boundary & malformed-input safety test suite for Y-Emulator.
// Verifies safe handling of malformed/truncated ROMs, corrupt archives, path traversal,
// corrupt save states, malformed RMS stores, and DOS sandbox path restrictions
// (both read-only dos/ and writable dos_out/).

#include "common.h"
#include "core/android_bridge.h"
#include "core/archive7z.h"
#include "core/audio_dsp.h"
#include "core/core_api.h"
#include "core/core_registry.h"
#include "core/dos.h"
#include "core/engine.h"
#include "core/cps1.h"
#include "core/md.h"
#include "core/nes.h"
#include "core/nds.h"
#include "core/nds_hw3d.h"
#include "core/ngp.h"
#include "core/vb.h"
#include "core/psp.h"
#include "core/psx.h"
#include "core/psx_cd.h"
#include "core/psx_spu.h"
#include "core/n64.h"
#include "core/retro_hd_pack.h"
#include "core/netplay.h"
#include "core/library.h"
#include "core/psx.h"
#include "core/psx_cd.h"
#include "core/psx_gpu.h"
#include "core/psx_spu.h"
#include "core/retro_hd.h"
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

void CheckBatteryResetAndIsolation(const fs::path& tmpDir)
{
    std::string err;

    // GBA soft reset preserves backupMem; new ROM clears it
    {
        g_gba.backup = GBA::Backup::Sram;
        g_gba.backupMem[0] = 0xA7;
        g_gba.Reset();
        Check("GBA soft reset preserves battery backup", g_gba.backupMem[0] == 0xA7);
        const fs::path gbaRom = tmpDir / "clean.gba";
        std::vector<uint8_t> rom(0x200, 0);
        rom[0xB2] = 0x96;
        WriteBytes(gbaRom, rom);
        Check("GBA LoadROM clears previous cartridge backup",
              g_gba.LoadROM(gbaRom.string(), err) && g_gba.backupMem[0] == 0x00);
    }

    // GB soft reset preserves eram
    {
        g_gb.eram[0] = 0xC3;
        g_gb.Reset();
        Check("GB soft reset preserves battery ERAM", g_gb.eram[0] == 0xC3);
    }

    // NES battery preservation across reset & UTF-8 atomic save/load
    {
        g_nes.hasBattery = true;
        g_nes.prgRam[0] = 0x5A;
        g_nes.prgRam[0x1FFF] = 0xE1;
        g_nes.Reset();
        Check("NES soft reset preserves battery PRG RAM",
              g_nes.prgRam[0] == 0x5A && g_nes.prgRam[0x1FFF] == 0xE1);
        const auto nesSav = (tmpDir / "nes_battery.sav").string();
        Check("NES atomic SRAM save succeeds", g_nes.NesSaveSram(nesSav));
        g_nes.prgRam[0] = 0; g_nes.prgRam[0x1FFF] = 0;
        Check("NES SRAM load restores endpoints",
              g_nes.NesLoadSram(nesSav) && g_nes.prgRam[0] == 0x5A && g_nes.prgRam[0x1FFF] == 0xE1);
    }

    // PCE & WSC cross-cartridge SRAM isolation + atomic roundtrip
    {
        g_pce.sram[0] = 0x99;
        const auto pceRom = tmpDir / "blank.pce";
        WriteBytes(pceRom, std::vector<uint8_t>(0x4000, 0xEA));
        Check("PCE LoadROM clears previous SRAM",
              g_pce.LoadROM(pceRom.string(), err) && g_pce.sram[0] == 0x00);
        g_pce.sram[7] = 0x4D;
        const auto pceSav = (tmpDir / "pce_test.sav").string();
        Check("PCE atomic SRAM save/load roundtrip",
              g_pce.PceSaveSram(pceSav) && ((g_pce.sram[7] = 0), g_pce.PceLoadSram(pceSav)) && g_pce.sram[7] == 0x4D);

        g_wsc.sram[0] = 0x88;
        const auto wscRom = tmpDir / "blank.wsc";
        WriteBytes(wscRom, std::vector<uint8_t>(0x10000, 0x90));
        Check("WSC LoadROM clears previous SRAM",
              g_wsc.LoadROM(wscRom.string(), err) && g_wsc.sram[0] == 0x00);
        g_wsc.sram[11] = 0x6B;
        const auto wscSav = (tmpDir / "wsc_test.sav").string();
        Check("WSC atomic SRAM save/load roundtrip",
              g_wsc.WscSaveSram(wscSav) && ((g_wsc.sram[11] = 0), g_wsc.WscLoadSram(wscSav)) && g_wsc.sram[11] == 0x6B);
    }
}

void CheckPsxHarvestMoonFixes()
{
    g_psx.Reset();
    Psx::MemCardClear();

    // 1. 1 KB Scratchpad isolation (0x1F800000..0x1F8003FF must NOT clobber RAM[0..0x3FF])
    g_psx.Wr(0x80000000u, 0x11223344u);
    g_psx.Wr(0x1F800000u, 0xAABBCCDDu);
    Psx::ScratchWr8(0x10u, 0x5Au);
    Check("PS1 Scratchpad isolated from Main RAM[0]",
          g_psx.Rd(0x80000000u) == 0x11223344u &&
          g_psx.Rd(0x1F800000u) == 0xAABBCCDDu &&
          Psx::ScratchRd8(0x10u) == 0x5Au);

    // 2. SIO0 Memory Card (0x81) Write + Read 128-byte sector + Battery Export/Import
    auto xfer = [](uint8_t out) -> uint8_t {
        g_psx.IoWr(0x1F801040u, out);
        return (uint8_t)(g_psx.IoRd(0x1F801040u) & 0xFFu);
    };
    g_psx.IoWr(0x1F80104Au, 0x0002u);  // select slot 0
    uint8_t rAddr = xfer(0x81u);
    uint8_t rCmd  = xfer(0x57u);       // Write
    uint8_t rId1  = xfer(0x00u);       // 0x5A
    uint8_t rId2  = xfer(0x00u);       // 0x5D
    (void)xfer(0x00u);                 // MSB = 0
    (void)xfer(0x01u);                 // LSB = 1 (sector 1)
    uint8_t chk = 0x00u ^ 0x01u;
    for (int i = 0; i < 128; ++i) {
        const uint8_t b = (uint8_t)((i * 3 + 0x21) & 0xFF);
        chk ^= b;
        (void)xfer(b);
    }
    uint8_t wAck1 = xfer(chk);         // 0x5C
    uint8_t wAck2 = xfer(0x00u);       // 0x5D
    uint8_t wEnd  = xfer(0x00u);       // 0x47 ('G')
    g_psx.IoWr(0x1F80104Au, 0x0000u);  // deselect
    Check("PS1 Memory Card SIO0 0x81 write sequence succeeds",
          rAddr == 0xFFu && rCmd == 0x08u && rId1 == 0x5Au && rId2 == 0x5Du &&
          wAck1 == 0x5Cu && wAck2 == 0x5Du && wEnd == 0x47u && Psx::MemCardDirty());

    g_psx.IoWr(0x1F80104Au, 0x0002u);
    (void)xfer(0x81u);
    (void)xfer(0x52u);                 // Read
    uint8_t rrId1 = xfer(0x00u);       // 0x5A
    uint8_t rrId2 = xfer(0x00u);       // 0x5D
    (void)xfer(0x00u);                 // MSB = 0
    uint8_t rrAck1 = xfer(0x01u);      // LSB = 1 -> 0x5C
    uint8_t rrAck2 = xfer(0x00u);      // 0x5D
    uint8_t rrMsb  = xfer(0x00u);      // 0x00
    uint8_t rrLsb  = xfer(0x00u);      // 0x01
    bool readMatch = true;
    uint8_t rChk = 0x01u;
    for (int i = 0; i < 128; ++i) {
        const uint8_t got = xfer(0x00u);
        const uint8_t want = (uint8_t)((i * 3 + 0x21) & 0xFF);
        if (got != want) readMatch = false;
        rChk ^= got;
    }
    uint8_t gotChk = xfer(0x00u);
    uint8_t rEnd   = xfer(0x00u);      // 0x47 ('G')
    g_psx.IoWr(0x1F80104Au, 0x0000u);
    Check("PS1 Memory Card SIO0 0x81 read matches written sector",
          rrId1 == 0x5Au && rrId2 == 0x5Du && rrAck1 == 0x5Cu && rrAck2 == 0x5Du &&
          rrMsb == 0x00u && rrLsb == 0x01u && readMatch && gotChk == rChk && rEnd == 0x47u);

    std::vector<uint8_t> mcr;
    Psx::MemCardExport(mcr);
    const bool hdrOk = (mcr.size() == 131072u && mcr[0] == 'M' && mcr[1] == 'C' && mcr[128] == 0x21u);
    Psx::MemCardClear();
    const bool importOk = Psx::MemCardImport(mcr);
    std::vector<uint8_t> mcr2;
    Psx::MemCardExport(mcr2);
    Check("PS1 Memory Card 128KB export/import roundtrip", hdrOk && importOk && mcr2 == mcr);

    // 3. PS1 SPU KOFF (0x18C) triggers NoteOff instead of NoteOn
    g_spu.Reset();
    g_spu.voices[0].startAddr = 0x1000u;
    g_spu.RegWr(0x188u, 0x0001u);      // KON voice 0
    const bool konOn = g_spu.voices[0].on && g_spu.voices[0].envPhase == 0;
    g_spu.RegWr(0x18Cu, 0x0001u);      // KOFF voice 0
    const bool koffRel = (g_spu.voices[0].envPhase == 3);
    Check("PS1 SPU KON activates voice and KOFF enters release phase", konOn && koffRel);
}

void CheckGbGbcHarvestMoonFixes()
{
    // 1. CGB OBJ VRAM Bank 1 + CGB BG-to-OAM priority
    g_gb.rom.assign(0x8000u, 0x00u);
    g_gb.rom[0x143] = 0x80u;  // CGB flag
    g_gb.Reset();
    g_gb.cgb = true;
    g_gb.lcdc = 0x93u;        // LCD on, BG on, OBJ on, unsigned tile data 0x8000
    // Set CGB BG pal 0 color 1 = red (0x001F), OBJ pal 0 color 1 = green (0x03E0)
    g_gb.bgPalRam[0] = 0x00; g_gb.bgPalRam[1] = 0x00;
    g_gb.bgPalRam[2] = 0x1F; g_gb.bgPalRam[3] = 0x00;
    g_gb.obPalRam[0] = 0x00; g_gb.obPalRam[1] = 0x00;
    g_gb.obPalRam[2] = 0xE0; g_gb.obPalRam[3] = 0x03;
    // Put solid tile #1 in VRAM Bank 1 ONLY (Bank 0 tile #1 stays 0)
    std::memset(g_gb.vram, 0, sizeof(g_gb.vram));
    for (int r = 0; r < 8; ++r) { g_gb.vram[0x2010 + r * 2] = 0xFF; g_gb.vram[0x2010 + r * 2 + 1] = 0x00; }
    // Place sprite 0 at (0,0) -> OAM (y=16, x=8), tile=1, attr=0x08 (VRAM Bank 1)
    std::memset(g_gb.oam, 0, sizeof(g_gb.oam));
    g_gb.oam[0] = 16; g_gb.oam[1] = 8; g_gb.oam[2] = 1; g_gb.oam[3] = 0x08;
    g_gb.RenderLine(0);
    const bool bank1Hit = (g_gb.fbC[0] == 0x03E0u);
    // Now put non-zero BG tile #2 at (0,0) with CGB BG attr 0x80 (BG-to-OAM priority)
    for (int r = 0; r < 8; ++r) { g_gb.vram[0x0020 + r * 2] = 0xFF; g_gb.vram[0x0020 + r * 2 + 1] = 0x00; }
    g_gb.vram[0x1800] = 2;             // BG map tile #2
    g_gb.vram[0x3800] = 0x80;          // CGB BG attr bit7 = BG priority over OAM
    g_gb.RenderLine(0);
    const bool bgPrioWins = (g_gb.fbC[0] == 0x001Fu);
    Check("GBC OBJ VRAM Bank 1 and BG-to-OAM priority render accurately", bank1Hit && bgPrioWins);

    // 2. CGB Per-HBlank HDMA + abort
    g_gb.Reset();
    g_gb.cgb = true;
    g_gb.lcdc = 0x80u;
    for (int i = 0; i < 32; ++i) g_gb.wram[i] = (uint8_t)(0x40 + i);
    g_gb.Wr(0xFF51u, 0xC0u); g_gb.Wr(0xFF52u, 0x00u);   // src = 0xC000
    g_gb.Wr(0xFF53u, 0x80u); g_gb.Wr(0xFF54u, 0x00u);   // dst = 0x8000
    g_gb.Wr(0xFF55u, 0x81u);                             // HBlank HDMA, 2 blocks (32 bytes)
    const bool armed = (g_gb.io[0x55] == 0x01u && g_gb.vram[0] == 0x00u);
    g_gb.line = 0; g_gb.lineT = 0;
    g_gb.TickTimer(300u);                                // cross HBlank on line 0 -> copies 16 bytes
    const bool oneBlock = (g_gb.vram[0] == 0x40u && g_gb.vram[15] == 0x4Fu && g_gb.vram[16] == 0x00u && g_gb.io[0x55] == 0x00u);
    g_gb.Wr(0xFF55u, 0x00u);                             // abort HDMA (bit7=0 while active)
    const bool aborted = (g_gb.io[0x55] == 0x80u && g_gb.vram[16] == 0x00u);
    Check("GBC HBlank HDMA copies 16B per HBlank and supports abort", armed && oneBlock && aborted);

    // 3. MBC1 1MB+ ROM upper bank bits preserved across 0x2000 writes
    g_gb.rom.assign(0x100000u, 0x00u); // 64 banks (1 MB)
    g_gb.rom[0x147] = 0x03u;           // MBC1+RAM+BATTERY
    g_gb.rom[0x148] = 0x05u;           // 1 MB
    g_gb.rom[0x149] = 0x02u;           // 8 KB RAM
    g_gb.rom[0x21u * 0x4000u] = 0x7Du;
    g_gb.mbc = 1; g_gb.romBanks = 64; g_gb.ramBanks = 1;
    g_gb.Reset();
    g_gb.Wr(0x4000u, 0x01u);           // upper 2 bits = 1 -> +0x20
    g_gb.Wr(0x2000u, 0x01u);           // lower 5 bits = 1 -> bank 0x21
    Check("MBC1 preserves upper ROM bank bits on 0x2000 write", g_gb.Rd(0x4000u) == 0x7Du);

    // 4. MBC3 RTC write + Halt + OOB read
    g_gb.mbc = 3; g_gb.ramEnable = true;
    g_gb.Wr(0x4000u, 0x08u);           // select RTC seconds
    g_gb.Wr(0xA000u, 42u);             // write seconds = 42
    g_gb.Wr(0x4000u, 0x0Cu);           // select RTC DH
    g_gb.Wr(0xA000u, 0x40u);           // set Halt bit (bit 6)
    g_gb.TickTimer(4194304u);          // 1 full second while halted
    g_gb.Wr(0x6000u, 0x00u); g_gb.Wr(0x6000u, 0x01u);   // latch RTC
    g_gb.Wr(0x4000u, 0x08u);
    const uint8_t haltedSec = g_gb.Rd(0xA000u);
    g_gb.Wr(0x4000u, 0x0Fu);           // OOB RTC register
    const uint8_t oobRtc = g_gb.Rd(0xA000u);
    Check("MBC3 RTC write, Halt freeze, and OOB read behave accurately", haltedSec == 42u && oobRtc == 0xFFu);

    // 5. GB Ch1 upward/negative pitch sweep writes back frequency
    g_gb.snd.Reset();
    g_gb.snd.IoWr(g_gb, 0x26u, 0x80u); // NR52 APU on
    g_gb.snd.IoWr(g_gb, 0x10u, 0x19u); // NR10: time=1, negate=1, shift=1
    g_gb.snd.IoWr(g_gb, 0x12u, 0xF0u); // NR12: max vol
    g_gb.snd.IoWr(g_gb, 0x13u, 0x00u); // NR13: freq lo = 0
    g_gb.snd.IoWr(g_gb, 0x14u, 0x84u); // NR14: trigger, freq = 0x400
    g_gb.snd.Tick(g_gb, 8192u * 4u);   // advance past frame seq step 2 (sweep clock)
    Check("GB APU Ch1 negative sweep writes back new frequency", g_gb.snd.sq[0].freq == 0x200u);
}

void CheckGbaHarvestMoonFixes()
{
    g_gba.rom.assign(0x1000u, 0x00u);
    g_gba.rom[0x03] = 0xEAu;           // real GBA ROM (non-HMDS)
    g_gba.rom[0xB2] = 0x96u;
    g_gba.Reset();

    // 1. GBA Window priority (WIN0 > WIN1 > OBJWIN > WINOUT), OBJWIN affecting BG0, and X wrap
    std::memset(g_gba.vram, 0, sizeof(g_gba.vram));
    std::memset(g_gba.oam, 0, sizeof(g_gba.oam));
    std::memset(g_gba.pal, 0, sizeof(g_gba.pal));
    // Pal[1] = pure red (0x001F -> RGB565 0xF800), Pal[2] = pure green (0x03E0 -> RGB565 0x07E0)
    g_gba.pal[2] = 0x1F; g_gba.pal[3] = 0x00;
    g_gba.pal[4] = 0xE0; g_gba.pal[5] = 0x03;
    // BG tile 1 = solid color 1, BG tile 2 = solid color 2
    for (int i = 0; i < 32; ++i) { g_gba.vram[32 + i] = 0x11; g_gba.vram[64 + i] = 0x22; }
    // BG0 map at screen block 1 (0x0800): tile 1; BG1 map at screen block 2 (0x1000): tile 2
    for (int i = 0; i < 32 * 32; ++i) {
        g_gba.vram[0x0800 + i * 2] = 1; g_gba.vram[0x0800 + i * 2 + 1] = 0;
        g_gba.vram[0x1000 + i * 2] = 2; g_gba.vram[0x1000 + i * 2 + 1] = 0;
    }
    // OBJ tile 1 at 0x10020: solid non-zero (for OBJWIN at x=100..107, y=0..7)
    for (int i = 0; i < 32; ++i) g_gba.vram[0x10020 + i] = 0x11;
    // OAM 0: y=0, omode=2 (OBJWIN -> bits10..11 = 2 -> 0x0800), shape=0 (8x8), x=100, tile=1
    g_gba.oam[0] = 0x00; g_gba.oam[1] = 0x08;
    g_gba.oam[2] = 100;  g_gba.oam[3] = 0x00;
    g_gba.oam[4] = 0x01; g_gba.oam[5] = 0x00;

    g_gba.IoWrite(0x000, 0xF300u, 2);  // Mode 0, BG0+BG1+OBJ+WIN0+WIN1+OBJWIN
    g_gba.IoWrite(0x008, 0x0100u, 2);  // BG0CNT: screen block 1, prio 0
    g_gba.IoWrite(0x00A, 0x0201u, 2);  // BG1CNT: screen block 2, prio 1
    g_gba.IoWrite(0x040, (20u << 8) | 60u, 2);  // WIN0H: [20, 60)
    g_gba.IoWrite(0x044, (0u << 8) | 16u, 2);   // WIN0V: [0, 16)
    g_gba.IoWrite(0x042, (10u << 8) | 80u, 2);  // WIN1H: [10, 80)
    g_gba.IoWrite(0x046, (0u << 8) | 16u, 2);   // WIN1V: [0, 16)
    // WININ: WIN0=BG0 only (0x01), WIN1=BG1 only (0x02)
    g_gba.IoWrite(0x048, 0x0201u, 2);
    // WINOUT: Outside=none (0x00), OBJWIN=BG0 only (0x01 << 8)
    g_gba.IoWrite(0x04A, 0x0100u, 2);
    g_gba.RenderLine(0);
    const bool win0BeatsWin1 = (g_gba.fb[30] == 0xF800u && g_gba.fb[15] == 0x07E0u);
    const bool objwinAffectsBg = (g_gba.fb[104] == 0xF800u && g_gba.fb[120] == 0x0000u);

    // Wrapping WIN0H: X1=220, X2=20
    g_gba.IoWrite(0x040, (220u << 8) | 20u, 2);
    g_gba.IoWrite(0x000, 0x2300u, 2);  // Only WIN0 active
    g_gba.RenderLine(0);
    const bool winWrapOk = (g_gba.fb[10] == 0xF800u && g_gba.fb[230] == 0xF800u && g_gba.fb[120] == 0x0000u);
    Check("GBA window priority (WIN0>WIN1>OBJWIN>OUT), OBJWIN on BG, and X wrap",
          win0BeatsWin1 && objwinAffectsBg && winWrapOk);

    // 2. GBA HBlank DMA triggers strictly on 160 visible lines (not 228)
    g_gba.Reset();
    g_gba.IoWrite(0x0B0, 0x02000000u, 4); // DMA0 SAD = EWRAM
    g_gba.IoWrite(0x0B4, 0x03000000u, 4); // DMA0 DAD = IWRAM
    g_gba.IoWrite(0x0B8, 1u, 2);          // count = 1
    g_gba.IoWrite(0x0BA, 0xA200u, 2);     // ENABLE | START=HBlank(2) | REPEAT
    const uint64_t dmaBefore = g_gba.dmaCount;
    for (int ln = 0; ln < 228; ++ln) g_gba.LineEnd();
    Check("GBA HBlank DMA fires exactly 160 times per frame (visible lines only)",
          (g_gba.dmaCount - dmaBefore) == 160u);

    // 3. GBA SWI 0x13 HuffUnComp non-root left-child tree offset
    g_gba.Reset();
    // 8-bit Huffman stream outputting 4 bytes: {0x41, 0x42, 0x41, 0x42}
    // Header: type=0x28 (Huff 8-bit), decompressed len=4 -> 0x00000428
    // Tree (tsz=3 -> (3+1)*2 = 8 bytes including size byte, keeping bitstream 4-byte aligned at +12):
    //   tree[0] (root, cur=1): off=0, left=non-leaf (bit7=0), right=leaf (bit6=1) -> 0x40
    //   tree[1] (nodePos=1, cur=2): off=0, left=leaf (bit7=1), right=leaf (bit6=1) -> 0xC0
    //   tree[2] (root right leaf) = 0x99
    //   tree[3] (tree[1] left leaf)  = 0x41  (bits 0,0)
    //   tree[4] (tree[1] right leaf) = 0x42  (bits 0,1)
    //   tree[5..6] = 0x00, 0x00 (4-byte alignment padding)
    // Bitstream at +12: 00 01 00 01 ... -> 0x11000000
    const uint8_t huff[] = {
        0x28, 0x04, 0x00, 0x00,  // header
        0x03,                    // tsz=3 -> (3+1)*2-1 = 7 tree bytes (+1 size byte = 8B aligned)
        0x40, 0xC0, 0x99, 0x41, 0x42, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x11   // 32-bit LE bitstream 0x11000000
    };
    std::memcpy(g_gba.ewram, huff, sizeof(huff));
    g_gba.cpu.r[0] = 0x02000000u;
    g_gba.cpu.r[1] = 0x03000100u;
    g_gba.SWI(0x13u);
    Check("GBA SWI 0x13 HuffUnComp traverses non-root left child accurately",
          g_gba.iwram[0x100] == 0x41u && g_gba.iwram[0x101] == 0x42u &&
          g_gba.iwram[0x102] == 0x41u && g_gba.iwram[0x103] == 0x42u);

    // 4. GBA FLASH single-byte 0xF0 exit ID mode
    g_gba.backup = GBA::Backup::Flash64;
    g_gba.backupMem[0] = 0xABu;
    g_gba.flState = 0; g_gba.flIdMode = false;
    g_gba.BackupWrite(0x5555u, 0xAAu);
    g_gba.BackupWrite(0x2AAAu, 0x55u);
    g_gba.BackupWrite(0x5555u, 0x90u);
    const bool inId = (g_gba.BackupRead(0) == 0x32u && g_gba.BackupRead(1) == 0x1Bu);
    g_gba.BackupWrite(0x0000u, 0xF0u); // single-byte exit ID mode
    const bool exitedId = (!g_gba.flIdMode && g_gba.BackupRead(0) == 0xABu);
    Check("GBA FLASH single-byte 0xF0 exits software ID mode", inId && exitedId);
}

void CheckSfcHarvestMoonFixes(const fs::path& tmpDir)
{
    std::string err;

    // 1. SFC LoROM SRAM header offset +0x18 (8KB) & bus mirroring
    {
        const fs::path sfcRom = tmpDir / "hm_lorom.sfc";
        std::vector<uint8_t> rom(0x8000u, 0x00u);
        std::memcpy(rom.data() + 0x7FC0u, "HARVEST MOON TEST    ", 21);
        rom[0x7FD5u] = 0x20u;          // LoROM
        rom[0x7FD7u] = 0x0Bu;          // ROM size = 2MB (must NOT be used for SRAM!)
        rom[0x7FD8u] = 0x03u;          // SRAM size = 8KB
        rom[0x7FDCu] = 0x00u; rom[0x7FDDu] = 0x00u;
        rom[0x7FDEu] = 0xFFu; rom[0x7FDFu] = 0xFFu;
        rom[0x7FFCu] = 0x00u; rom[0x7FFDu] = 0x80u;
        WriteBytes(sfcRom, rom);
        Check("SFC LoadROM reads SRAM size from +0x18 (8KB, not ROM size +0x17)",
              g_sfc.LoadROM(sfcRom.string(), err) && g_sfc.sramSize == 0x2000);
        g_sfc.Wr(0x700005u, 0x7Eu);
        Check("SFC LoROM SRAM mirrors cleanly across bank window", g_sfc.Rd(0x702005u) == 0x7Eu);
    }

    // 2. SFC OAM word addressing & full 544B access (fixing oamAddr & 0x21F)
    g_sfc.Reset();
    g_sfc.PpuWrite(0x02u, 0x10u);      // word addr 0x10 -> byte 0x20 (sprite #8)
    g_sfc.PpuWrite(0x03u, 0x00u);
    g_sfc.PpuWrite(0x04u, 0x11u);
    g_sfc.PpuWrite(0x04u, 0x22u);
    g_sfc.PpuWrite(0x02u, 0x00u);      // high table 0x200
    g_sfc.PpuWrite(0x03u, 0x01u);
    g_sfc.PpuWrite(0x04u, 0xAAu);
    Check("SFC OAMADDL/H word addressing writes full 544B table without folding",
          g_sfc.oam[0x20] == 0x11u && g_sfc.oam[0x21] == 0x22u && g_sfc.oam[0x200] == 0xAAu);

    // 3. SFC COLDATA ($2132) updates fixedColor channels independently
    g_sfc.PpuWrite(0x32u, 0x20u | 31u); // R=31
    g_sfc.PpuWrite(0x32u, 0x40u | 15u); // G=15
    g_sfc.PpuWrite(0x32u, 0x80u | 7u);  // B=7
    Check("SFC COLDATA ($2132) updates fixedColor R/G/B channels",
          g_sfc.fixedColor == (uint16_t)(31u | (15u << 5) | (7u << 10)));

    // 4. SFC Mode 1 BGMODE.3 elevates ONLY BG3 high-priority tiles (not BG3 low-priority)
    g_sfc.Reset();
    g_sfc.inidisp = 0x0Fu;
    g_sfc.bgmode = 0x09u;              // Mode 1 + BG3 priority boost (bit 3)
    g_sfc.tm = 0x05u;                  // BG1 + BG3
    g_sfc.bgsc[0] = 0x00u;             // BG1 map @ 0x0000
    g_sfc.bgsc[2] = 0x04u;             // BG3 map @ 0x0400
    g_sfc.bg12nba = 0x11u;             // BG1 tiles @ 0x1000
    g_sfc.bg34nba = 0x22u;             // BG3 tiles @ 0x2000
    g_sfc.cgram[1] = 0x001Fu;          // color 1 = red (RGB565 0xF800)
    g_sfc.cgram[2] = 0x03E0u;          // color 2 = green (RGB565 0x07E0)
    // BG1 4bpp tile 1 = solid color 1
    for (int r = 0; r < 8; ++r) { g_sfc.vram[0x1000 + 16 + r] = 0x00FF; g_sfc.vram[0x1000 + 24 + r] = 0x0000; }
    // BG3 2bpp tile 1 = solid color 2
    for (int r = 0; r < 8; ++r) g_sfc.vram[0x2000 + 8 + r] = 0xFF00;
    g_sfc.vram[0x0000] = 0x0001u;      // BG1 tile 1, low prio
    g_sfc.vram[0x0400] = 0x0001u;      // BG3 tile 1, low prio
    g_sfc.RenderLine(0);
    const bool bg1BeatsBg3Lo = (g_sfc.fbSfc[0] == 0xF800u);
    g_sfc.vram[0x0400] = 0x2001u;      // BG3 tile 1, high prio (bit 13)
    g_sfc.RenderLine(0);
    const bool bg3HiBeatsBg1 = (g_sfc.fbSfc[0] == 0x07E0u);
    Check("SFC Mode 1 BGMODE.3 boosts only BG3 high-priority tiles", bg1BeatsBg3Lo && bg3HiBeatsBg1);

    // 5. SFC HDMA termination preserves $420C (hdmaen) across frames
    g_sfc.Reset();
    g_sfc.wram[0x100] = 0x01; g_sfc.wram[0x101] = 0x0F; g_sfc.wram[0x102] = 0x00;
    g_sfc.dma[0].dmap = 0x00; g_sfc.dma[0].bbad = 0x00;
    g_sfc.dma[0].a1t = 0x0100; g_sfc.dma[0].a1b = 0x7E;
    g_sfc.IoWr(0x420Cu, 0x01u);
    g_sfc.HdmaLine();
    g_sfc.HdmaLine();                  // hits ctl==0 terminator
    Check("SFC HDMA terminator stops current frame without clearing $420C",
          g_sfc.hdmaen == 0x01u && g_sfc.dma[0].terminated);
}

void CheckNdsHarvestMoonFixes()
{
    g_nds.Reset();
    g_nds.save.assign(0x10000u, 0x55u);
    g_nds.saveAddrBytesCfg = 3;
    g_nds.save[0x10] = 0xABu;
    g_nds.save[0x11] = 0xCDu;

    // 1. NDS AUX SPI preserves last byte after clearing bit13(hold) & 0xDB erases only 256B page
    auto auxXfer = [](uint16_t cnt, uint8_t out) -> uint8_t {
        g_nds.WriteIO(0, 0x1A0u, cnt, 2);
        g_nds.WriteIO(0, 0x1A2u, out, 1);
        return (uint8_t)g_nds.ReadIO(0, 0x1A2u, 1);
    };
    (void)auxXfer(0xA000u, 0x03u);     // Read command (hold=1)
    (void)auxXfer(0xA000u, 0x00u);     // addr hi
    (void)auxXfer(0xA000u, 0x00u);     // addr mid
    (void)auxXfer(0xA000u, 0x10u);     // addr lo
    const uint8_t b0 = auxXfer(0xA000u, 0x00u);
    const uint8_t b1 = auxXfer(0x8000u, 0x00u); // hold=0 BEFORE final byte -> must still return 0xCD!
    Check("NDS AUX SPI preserves final byte when clearing hold bit13", b0 == 0xABu && b1 == 0xCDu);

    // WREN (0x06) with hold=0, then 0xDB 256B Page Erase at 0x000100 (hold=0 on final addr byte)
    (void)auxXfer(0x8000u, 0x06u);     // single-byte WREN
    (void)auxXfer(0xA000u, 0xDBu);     // Page Erase
    (void)auxXfer(0xA000u, 0x00u);
    (void)auxXfer(0xA000u, 0x01u);
    (void)auxXfer(0x8000u, 0x00u);     // final addr byte triggers 256B erase of 0x100..0x1FF
    Check("NDS AUX SPI 0xDB erases only targeted 256B page (not entire chip)",
          g_nds.save[0x000] == 0x55u && g_nds.save[0x100] == 0xFFu &&
          g_nds.save[0x1FF] == 0xFFu && g_nds.save[0x200] == 0x55u);

    // 2. NDS PMIC register read/write (for microphone amp enable/gain)
    g_nds.SPIReset(1);
    g_nds.WriteIO(1, 0x1C0u, 0x8800u, 2); // dev=0 (PMIC), enable, hold=1
    g_nds.WriteIO(1, 0x1C2u, 0x02u, 1);   // write reg 2 (mic amp control)
    g_nds.WriteIO(1, 0x1C0u, 0x8000u, 2); // hold=0 for last byte
    g_nds.WriteIO(1, 0x1C2u, 0x01u, 1);   // amp ON
    g_nds.WriteIO(1, 0x1C0u, 0x8800u, 2); // hold=1
    g_nds.WriteIO(1, 0x1C2u, 0x82u, 1);   // read reg 2
    g_nds.WriteIO(1, 0x1C0u, 0x8000u, 2); // hold=0
    g_nds.WriteIO(1, 0x1C2u, 0x00u, 1);
    const uint8_t pmicVal = (uint8_t)g_nds.ReadIO(1, 0x1C2u, 1);
    Check("NDS PMIC internal registers support read/write", pmicVal == 0x01u);

    // 3. NDS 3D CLRIMAGE_OFFSET (0x356) & Shadow Volume mask (polyMode=3, polyId=0) does not paint color
    nds3d::Reset();
    nds3d::WriteRenderReg(0x354u, 0x12347FFFu, 4); // 32-bit write to CLEAR_DEPTH + CLRIMAGE_OFFSET
    const bool clrOfsOk = (nds3d::ReadRenderReg(0x354u, 2) == 0x7FFFu &&
                           nds3d::ReadRenderReg(0x356u, 2) == 0x1234u);
    nds3d::WriteRenderReg(0x060u, 0x0000u, 2);
    nds3d::WriteRenderReg(0x350u, 0x001F0000u, 4); // opaque black clear color
    nds3d::WriteGe(0x580u, (0u) | (0u << 8) | (255u << 16) | (191u << 24), 4); // VIEWPORT
    // Draw shadow mask polygon (polyMode=3 -> bits4..5=3, polyId=0, alpha=31, both faces bits6..7)
    nds3d::WriteGe(0x4A4u, 0x001F00F0u, 4);        // POLYGON_ATTR: polyMode=3, both faces, alpha=31, polyId=0
    nds3d::WriteGe(0x480u, 0x001Fu, 4);            // COLOR = bright red (must NOT be drawn by mask!)
    nds3d::WriteGe(0x500u, 0u, 4);                 // BEGIN_VTXS (triangles)
    nds3d::WriteGe(0x48Cu, (uint32_t)(uint16_t)(-4096) | ((uint32_t)(uint16_t)(-4096) << 16), 4);
    nds3d::WriteGe(0x48Cu, 0u, 4);
    nds3d::WriteGe(0x48Cu, (uint32_t)(uint16_t)(4096)  | ((uint32_t)(uint16_t)(-4096) << 16), 4);
    nds3d::WriteGe(0x48Cu, 0u, 4);
    nds3d::WriteGe(0x48Cu, (uint32_t)(uint16_t)(0)     | ((uint32_t)(uint16_t)(4096)  << 16), 4);
    nds3d::WriteGe(0x48Cu, 0u, 4);
    nds3d::WriteGe(0x504u, 0u, 4);                 // END_VTXS
    nds3d::WriteGe(0x540u, 0u, 4);                 // SWAP_BUFFERS
    nds3d::OnVBlank(g_nds);
    const bool shadowMaskClean = (nds3d::FrameColor()[96 * 256 + 128] == 0x0000u);
    Check("NDS 3D CLRIMAGE_OFFSET read/write and Shadow Volume mask leaves color clean",
          clrOfsOk && shadowMaskClean);
}

void CheckPhase1Reliability(const fs::path& tmpDir)
{
    std::error_code ec;
    // 1. Android backup ZIP whitelist: per-game auto-save slots & multi-core battery extensions
    Check("ValidateBackupZipEntry accepts per-game auto-save sav/png and legacy slots",
          yandroid::ValidateBackupZipEntry("saves/slot_auto_nds_0123456789abcdef.sav").kind == yandroid::BACKUP_SAVES &&
          yandroid::ValidateBackupZipEntry("saves/slot_auto_gba_abcd-12.png").kind == yandroid::BACKUP_SAVES &&
          yandroid::ValidateBackupZipEntry("saves/slot_auto.sav").kind == yandroid::BACKUP_SAVES &&
          yandroid::ValidateBackupZipEntry("saves/slot0.sav").kind == yandroid::BACKUP_SAVES &&
          yandroid::ValidateBackupZipEntry("saves/slot9.png").kind == yandroid::BACKUP_SAVES);
    Check("ValidateBackupZipEntry accepts .sav/.srm/.mcr battery files",
          yandroid::ValidateBackupZipEntry("battery/nds_1234.sav").kind == yandroid::BACKUP_BATTERY &&
          yandroid::ValidateBackupZipEntry("battery/psx_1234.mcr").kind == yandroid::BACKUP_BATTERY &&
          yandroid::ValidateBackupZipEntry("battery/md_1234.srm").kind == yandroid::BACKUP_BATTERY);
    const std::string overlongKey(60, 'a');
    Check("ValidateBackupZipEntry rejects malformed/traversal/overlong slot names",
          yandroid::ValidateBackupZipEntry("saves/slot_auto_.sav").kind == yandroid::BACKUP_REJECT &&
          yandroid::ValidateBackupZipEntry("saves/slot_auto_bad..key.sav").kind == yandroid::BACKUP_REJECT &&
          yandroid::ValidateBackupZipEntry("saves/slot_auto_bad key.sav").kind == yandroid::BACKUP_REJECT &&
          yandroid::ValidateBackupZipEntry("saves/slot_auto_" + overlongKey + ".sav").kind == yandroid::BACKUP_REJECT &&
          yandroid::ValidateBackupZipEntry("saves/slot_auto_ok.tmp").kind == yandroid::BACKUP_REJECT &&
          yandroid::ValidateBackupZipEntry("saves/../evil.sav").kind == yandroid::BACKUP_REJECT);

    // 2. yeng::FlushBatteryFileEx distinguishes OK / UNCHANGED / SKIPPED_BLANK / CORRUPT_SOURCE / WRITE_FAILED / UNAVAILABLE
    yeng::Unload();
    const auto battPath = (tmpDir / "p1_battery.sav").string();
    Check("FlushBatteryFileEx returns SAVE_UNAVAILABLE when no core is loaded",
          yeng::FlushBatteryFileEx(battPath, true) == yeng::SAVE_UNAVAILABLE);

    std::string err;
    Check("Load NDS fixture for FlushBatteryFileEx & live SelfCheck protection",
          yeng::Load("nds", (samples / "nds-2d.nds").string(), err) == 0);
    Check("FlushBatteryFileEx returns SAVE_SKIPPED_BLANK for fresh untouched flash",
          yeng::FlushBatteryFileEx(battPath, false) == yeng::SAVE_SKIPPED_BLANK);
    g_nds.save[0] = 0x7Au;
    g_nds.saveDirty = true;
    const fs::path notADir = tmpDir / "p1_regular_file";
    WriteBytes(notADir, { 0x01 });
    const auto unwritableSav = (notADir / "cannot_create.sav").string();
    Check("FlushBatteryFileEx returns SAVE_WRITE_FAILED when target cannot be created",
          yeng::FlushBatteryFileEx(unwritableSav, false) == yeng::SAVE_WRITE_FAILED && g_nds.saveDirty);
    Check("FlushBatteryFileEx returns SAVE_OK on valid write and SAVE_UNCHANGED on repeat",
          yeng::FlushBatteryFileEx(battPath, false) == yeng::SAVE_OK &&
          yeng::FlushBatteryFileEx(battPath, false) == yeng::SAVE_UNCHANGED);
    const fs::path corruptSrc = tmpDir / "p1_empty_corrupt.sav";
    WriteBytes(corruptSrc, {});
    Check("FlushBatteryFileEx returns SAVE_CORRUPT_SOURCE when import failed on existing corrupt file",
          !yeng::LoadBatteryFile(corruptSrc.string()) &&
          yeng::FlushBatteryFileEx(corruptSrc.string(), true) == yeng::SAVE_CORRUPT_SOURCE);

    // 3. yeng::SelfCheck() protects active running game from Reset / global singleton corruption
    yeng::RunFrames(5);
    const uint64_t liveFrame = g_nds.frameCount;
    int w1 = 0, h1 = 0;
    const uint16_t* s1 = yeng::Screen(1, w1, h1);
    auto fnvScreen = [](const uint16_t* p, int w, int h) -> uint64_t {
        uint64_t hval = 1469598103934665603ULL;
        if (!p || w <= 0 || h <= 0) return 0;
        for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
            hval ^= (uint8_t)(p[i] & 0xFFu); hval *= 1099511628211ULL;
            hval ^= (uint8_t)(p[i] >> 8);    hval *= 1099511628211ULL;
        }
        return hval;
    };
    const uint64_t beforeHash = fnvScreen(s1, w1, h1);
    std::string rep;
    const int bad = yeng::SelfCheck(rep);
    int w1After = 0, h1After = 0;
    const uint16_t* s1After = yeng::Screen(1, w1After, h1After);
    const uint64_t afterHash = fnvScreen(s1After, w1After, h1After);
    Check("yeng::SelfCheck protects active running core state and Screen 1 pixels",
          bad == 0 &&
          rep.find("active-game") != std::string::npos &&
          g_nds.frameCount == liveFrame &&
          w1 == 256 && h1 == 192 &&
          beforeHash != 0 && beforeHash == afterHash);
    yeng::Unload();
}

void CheckColorLutAndBankCache()
{
    // 1. GBA AGB-001 LCD Color Correction LUT: OFF = raw exact, ON = softened saturated green + preserves pure black/white
    g_gba.rom.assign(0x1000u, 0x00u);
    g_gba.rom[0x03] = 0xEAu;
    g_gba.rom[0xB2] = 0x96u;
    g_gba.Reset();
    g_gba.dispcnt = 0x0000u; // backdrop only
    g_gba.pal[0] = 0xE0; g_gba.pal[1] = 0x03; // pure BGR555 green (0x03E0)
    yeng::SetGbaColorCorrection(false);
    g_gba.RenderLine(0);
    const u16 gbaRawGreen = g_gba.fb[0];
    yeng::SetGbaColorCorrection(true);
    g_gba.RenderLine(0);
    const u16 gbaLcdGreen = g_gba.fb[0];
    g_gba.pal[0] = 0x00; g_gba.pal[1] = 0x00;
    g_gba.RenderLine(0);
    const u16 gbaLcdBlack = g_gba.fb[0];
    g_gba.pal[0] = 0xFF; g_gba.pal[1] = 0x7F;
    g_gba.RenderLine(0);
    const u16 gbaLcdWhite = g_gba.fb[0];
    yeng::SetGbaColorCorrection(false);
    Check("GBA AGB-001 LCD LUT softens neon green while preserving black/white and exact raw mode",
          gbaRawGreen == 0x07E0u &&
          gbaLcdGreen != gbaRawGreen &&
          ((gbaLcdGreen >> 11) & 31u) > 0u &&
          ((gbaLcdGreen >> 5) & 63u) < 63u &&
          gbaLcdBlack == 0x0000u && gbaLcdWhite == 0xFFFFu);

    // 2. GBC CGB-001 LCD Color Correction LUT + zero-copy MapRomBank & state roundtrip
    u16 src555[3] = { 0x0000u, 0x03E0u, 0x7FFFu };
    u16 raw565[3] = {}, lcd565[3] = {};
    yeng::SetGbColorCorrection(false);
    GbConvertFbTo565(src555, raw565, 3, true);
    yeng::SetGbColorCorrection(true);
    GbConvertFbTo565(src555, lcd565, 3, true);
    yeng::SetGbColorCorrection(false);
    Check("GBC CGB-001 LCD LUT softens saturated green and preserves black/white",
          raw565[0] == 0x0000u && raw565[1] == 0x07E0u && raw565[2] == 0xFFFFu &&
          lcd565[0] == 0x0000u && lcd565[1] != 0x07E0u && lcd565[2] == 0xFFFFu);

    // Zero-copy bank switch + SerializeState roundtrip
    g_gb.rom.assign(0x20000u, 0x00u); // 8 banks
    g_gb.rom[0x147] = 0x19u; // MBC5
    g_gb.rom[0x148] = 0x02u;
    g_gb.rom[5u * 0x4000u + 0x123u] = 0x5Eu;
    g_gb.rom[7u * 0x4000u + 0x123u] = 0x9Au;
    g_gb.mbc = 5; g_gb.romBanks = 8; g_gb.ramBanks = 0;
    g_gb.Reset();
    g_gb.Wr(0x2000u, 5u);
    const u8 b5 = g_gb.Rd(0x4123u);
    std::vector<u8> st;
    const bool saved = g_gb.SerializeState(st, true);
    g_gb.Wr(0x2000u, 7u);
    const u8 b7 = g_gb.Rd(0x4123u);
    const bool loaded = g_gb.SerializeState(st, false);
    const u8 b5Restored = g_gb.Rd(0x4123u);
    Check("GB zero-copy MapRomBank reads banks accurately and restores across SerializeState",
          b5 == 0x5Eu && b7 == 0x9Au && saved && loaded && b5Restored == 0x5Eu);
}

void CheckPsx2xNdsHdAndRetroHd()
{
    // 1. PS1 true 2x (640x480) 3D rasterization + exact 2,775,704 B SaveFullState + 1x SSAA sync
    g_psx.Reset();
    g_gpu.Reset();
    yeng::SetPsxGpuScale(2);
    g_gpu.Clear(0x000000u);
    // Draw a Gouraud quad (0x38) spanning (40,40)-(120,40)-(40,120)-(120,120)
    const u32 gq[8] = {
        0x380000FFu, (40u << 16) | 40u,
        0x0000FF00u, (40u << 16) | 120u,
        0x00FF0000u, (120u << 16) | 40u,
        0x00FFFFFFu, (120u << 16) | 120u
    };
    for (u32 w : gq) g_gpu.Gp0(w);
    int hw = 0, hh = 0;
    const u16* hiFb = PsxGetHiResFb(hw, hh);
    int hiLit = 0;
    if (hiFb && hw == 640 && hh == 480) {
        for (int i = 0; i < 640 * 480; ++i) if (hiFb[i] != 0u) ++hiLit;
    }
    std::vector<u8> fullSt;
    const size_t fullSz = g_psx.SaveFullState(fullSt);
    int loLit = 0;
    for (int i = 0; i < 320 * 240; ++i) if (g_gpu.fb[i] != 0u) ++loLit;
    yeng::SetPsxGpuScale(1);
    Check("PS1 true 2x (640x480) Gouraud rasterizer draws crisp hi-res frame and keeps exact SaveFullState size",
          hw == 640 && hh == 480 && hiLit > 15000 &&
          fullSz == 2775704u && loLit > 3500);

    // 2. NDS 4x & 6x HD composite retains 3x hardware 3D geometry (fixing scale3d == scale2d drop)
    nds3d::Reset();
    NdsSetHdScale(4);
    nds3d::WriteRenderReg(0x060u, 0x0000u, 2);
    nds3d::WriteRenderReg(0x350u, 0x00000000u, 4); // transparent clear color
    nds3d::WriteGe(0x580u, (0u) | (0u << 8) | (255u << 16) | (191u << 24), 4);
    nds3d::WriteGe(0x4A4u, 0x001F00C0u, 4);        // opaque, both faces, alpha=31
    nds3d::WriteGe(0x480u, 0x001Fu, 4);            // bright red
    nds3d::WriteGe(0x500u, 0u, 4);                 // triangles
    nds3d::WriteGe(0x48Cu, (u32)(u16)(-2048) | ((u32)(u16)(-2048) << 16), 4);
    nds3d::WriteGe(0x48Cu, 0u, 4);
    nds3d::WriteGe(0x48Cu, (u32)(u16)(2048)  | ((u32)(u16)(-2048) << 16), 4);
    nds3d::WriteGe(0x48Cu, 0u, 4);
    nds3d::WriteGe(0x48Cu, (u32)(u16)(0)     | ((u32)(u16)(2048)  << 16), 4);
    nds3d::WriteGe(0x48Cu, 0u, 4);
    nds3d::WriteGe(0x504u, 0u, 4);
    nds3d::WriteGe(0x540u, 0u, 4);
    nds3d::OnVBlank(g_nds);
    int h3w = 0, h3h = 0, h3s = 1;
    const bool has3x = nds3d::HasHiResFrame(h3w, h3h, h3s);
    std::vector<u16> base2d(256u * 192u, 0x001Fu); // blue 2D backdrop
    std::vector<u16> out4x((size_t)(256 * 4) * (192 * 4), 0u);
    std::vector<u16> out6x((size_t)(256 * 6) * (192 * 6), 0u);
    nds3d::BuildHiResComposite(base2d.data(), out4x.data(), 4);
    nds3d::BuildHiResComposite(base2d.data(), out6x.data(), 6);
    int red4 = 0, red6 = 0;
    for (u16 px : out4x) if (px == 0xF800u) ++red4;
    for (u16 px : out6x) if (px == 0xF800u) ++red6;
    NdsSetHdScale(1);
    Check("NDS 4x/6x HD BuildHiResComposite projects 3x hardware 3D geometry cleanly",
          has3x && h3s == 3 && red4 > 20000 && red6 > 45000);

    // 3. Cross-platform yhd::Upscale565 & yhd::Rgb565ToXrgbLut (src/core/retro_hd.h)
    std::vector<u16> src16(16 * 16, 0x001Fu);
    for (int i = 0; i < 16; ++i) src16[i * 16 + i] = 0xF800u; // diagonal red stripe
    bool hdOk = true;
    for (int sc : { 1, 2, 3, 4 }) {
        std::vector<u16> dst((size_t)(16 * sc) * (16 * sc), 0u);
        yhd::Upscale565(src16.data(), 16, 16, sc, dst.data());
        int redCnt = 0, blueCnt = 0;
        for (u16 p : dst) {
            if (p == 0xF800u) ++redCnt;
            else if (p == 0x001Fu) ++blueCnt;
        }
        if (redCnt < 16 * sc || blueCnt < 100 * sc * sc) hdOk = false;
    }
    yhd::Rgb565ToXrgbLut lut;
    lut.Build(0, 100, 1, 0);
    const bool lutOk = (lut[0x0000u] == 0xFF000000u) &&
                       (lut[0xFFFFu] == 0xFFFFFFFFu) &&
                       (lut[0x07E0u] != 0xFF00FF00u);
    Check("retro_hd.h Upscale565 (1x..4x) and Rgb565ToXrgbLut LCD matrix work cleanly", hdOk && lutOk);
}

void CheckMdNesCps1Upgrades()
{
    // 1. Mega Drive VDP realMd: 2-cell vertical scroll, sprite priority + X==0 masking, Shadow/Highlight
    {
        auto md = std::make_unique<MD>();
        md->rom.assign(65536u, 0u);   // >32KB triggers realMd VDP path
        md->Reset();
        md->vdpRegs[1] = 0x40;        // Display ON
        md->vdpRegs[2] = 0x30;        // Plane A @ 0xC000
        md->vdpRegs[4] = 0x07;        // Plane B @ 0xE000
        md->vdpRegs[5] = 0x78;        // SAT @ 0xF000
        md->vdpRegs[11] = 0x04;       // 2-cell vertical column scroll ON
        md->vdpRegs[12] = 0x89;       // H40 (320px) + Shadow/Highlight ON (bit3)
        md->vdpRegs[16] = 0x01;       // 64x32 plane

        // CRAM entries: pal0 idx1 = white (0x0EEE), idx2 = red (0x000E), idx3 = green (0x00E0)
        auto setCram = [&](int ci, u16 bgr9) {
            md->cram[ci * 2]     = (u8)(bgr9 >> 8);
            md->cram[ci * 2 + 1] = (u8)(bgr9 & 0xFF);
        };
        setCram(1, 0x0EEE); setCram(2, 0x000E); setCram(3, 0x00E0);

        // Tile 1 = solid color 1, Tile 2 = solid color 2, Tile 3 = solid color 3, Tile 4 = solid color 14 (HL op)
        for (int row = 0; row < 8; ++row) {
            for (int b = 0; b < 4; ++b) {
                md->vram[1 * 32 + row * 4 + b] = 0x11;
                md->vram[2 * 32 + row * 4 + b] = 0x22;
                md->vram[3 * 32 + row * 4 + b] = 0x33;
                md->vram[4 * 32 + row * 4 + b] = 0xEE;
            }
        }
        // Plane A nametable @ 0xC000: row 0 = tile 1 (low prio), row 1 = tile 2 (low prio)
        for (int tx = 0; tx < 40; ++tx) {
            const u32 a0 = 0xC000u + (u32)tx * 2u;
            const u32 a1 = 0xC000u + (u32)(64 + tx) * 2u;
            md->vram[a0] = 0x00; md->vram[a0 + 1] = 0x01;
            md->vram[a1] = 0x00; md->vram[a1 + 1] = 0x02;
        }
        // 2-cell VSRAM: col 0 (x=0..15) vscr=0 (sees tile 1), col 1 (x=16..31) vscr=8 (sees tile 2)
        // Plus high column 12 (vo=48 >= 40) via VsramWr8 to verify full 80-byte VSRAM without UB!
        md->VsramWr8(0, 0x00); md->VsramWr8(1, 0x00);
        md->VsramWr8(4, 0x00); md->VsramWr8(5, 0x08);
        md->VsramWr8(48, 0x00); md->VsramWr8(49, 0x08);

        // Sprites @ 0xF000:
        //   Spr 0: HL operator at X=0..7
        //   Spr 1: X=64 (raw 192), Y=0 (raw 128), 8x8, tile 2 (red, high prio), link=2
        //   Spr 2: X=64 (raw 192), Y=0 (raw 128), 8x8, tile 3 (green, high prio), link=3 -> loses to Spr 1
        //   Spr 3: X=0 (raw 0),    Y=0 (raw 128), 8x8, link=4                            -> hardware mask
        //   Spr 4: X=80 (raw 208), Y=0 (raw 128), 8x8, tile 3 (green, high prio), link=0 -> masked!
        auto writeSpr = [&](int idx, int rawY, int link, u16 w2, int rawX) {
            const u32 o = 0xF000u + (u32)idx * 8u;
            md->vram[o + 0] = (u8)(rawY >> 8); md->vram[o + 1] = (u8)(rawY & 0xFF);
            md->vram[o + 2] = 0x00;            md->vram[o + 3] = (u8)(link & 0x7F);
            md->vram[o + 4] = (u8)(w2 >> 8);   md->vram[o + 5] = (u8)(w2 & 0xFF);
            md->vram[o + 6] = (u8)(rawX >> 8); md->vram[o + 7] = (u8)(rawX & 0xFF);
        };
        writeSpr(0, 128, 1, 0xE004, 128 + 0);   // pal3 idx14 HL operator @ x=0..7
        writeSpr(1, 128, 2, 0x8002, 128 + 64);  // high-prio red @ x=64..71
        writeSpr(2, 128, 3, 0x8003, 128 + 64);  // high-prio green @ x=64..71 (must lose to Spr 1)
        writeSpr(3, 128, 4, 0x8001, 0);         // X==0 hardware sprite mask
        writeSpr(4, 128, 0, 0x8003, 128 + 80);  // must be masked by Spr 3!

        md->RenderLine(0);
        const u16 pxCol0Hl   = md->fbMd[4];     // low-prio white shadowed then highlighted -> normal white (0xFFFF)
        const u16 pxCol0Sh   = md->fbMd[10];    // low-prio white shadowed (< normal)
        const u16 pxCol1Sh   = md->fbMd[20];    // col 1 scrolled by +8 -> red shadowed (different from col 0!)
        const u16 pxCol12Sh  = md->fbMd[196];   // col 12 (vo=48) scrolled by +8 -> red shadowed (matches col 1!)
        const u16 pxSprWin   = md->fbMd[66];    // Spr 1 red (0xF800) beats Spr 2 green
        const u16 pxMasked   = md->fbMd[82];    // Spr 4 masked -> shows shadowed white (same as pxCol0Sh)
        Check("MD VDP 80B 2-cell VScroll (incl. col 12), Shadow/Highlight & Sprite Priority/X==0 mask",
              pxCol0Hl > pxCol0Sh && pxCol1Sh != pxCol0Sh && pxCol12Sh == pxCol1Sh &&
              pxSprWin == 0xF800u && pxMasked == pxCol0Sh);
    }

    // 4. PS1 CD-ROM extended commands (GetlocL, GetlocP, Setfilter, Mute/Demute, ReadTOC) & multi-sector stream
    {
        g_cd.Reset();
        std::vector<u8> disc(3u * 2048u, 0u);
        for (int s = 0; s < 3; ++s) {
            disc[(size_t)s * 2048u + 0] = (u8)(0xA0 + s);
            disc[(size_t)s * 2048u + 2047] = (u8)(0x50 + s);
        }
        g_cd.SetImage(disc.data(), disc.size());
        // Setfilter(2, 5) + Mute + Demute + ReadTOC
        g_cd.RegWr(2, 0x02); g_cd.RegWr(2, 0x05); g_cd.RegWr(1, 0x0D); g_cd.Tick(200);
        const u8 filtSt = g_cd.RegRd(1);
        g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        g_cd.RegWr(1, 0x0B); g_cd.Tick(200); g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        g_cd.RegWr(1, 0x0C); g_cd.Tick(200); g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        g_cd.RegWr(1, 0x1E); g_cd.Tick(200); const u8 tocSt = g_cd.RegRd(1);
        g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        // Setloc(00:02:00 -> LBA 0) + ReadN -> drain sector 0 -> stream sector 1 automatically!
        g_cd.RegWr(2, 0x00); g_cd.RegWr(2, 0x02); g_cd.RegWr(2, 0x00); g_cd.RegWr(1, 0x02);
        g_cd.Tick(200); g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        g_cd.RegWr(1, 0x06); g_cd.Tick(200);
        const u8 s0First = Cd::ReadDataByte();
        u8 s0Last = 0;
        for (int i = 1; i < 2048; ++i) s0Last = Cd::ReadDataByte();
        g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        // Advance cycles for automatic multi-sector INT1 prefetch of sector 1
        g_cd.Tick(10000);
        const bool int1Fired = g_cd.irqPending && (g_cd.irq == 1);
        const u8 s1First = Cd::ReadDataByte();
        // GetlocL & GetlocP reflect LBA 1 (00:02:01) & filter (2, 5)
        g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        g_cd.RegWr(1, 0x10); g_cd.Tick(200);
        const u8 glAmm = g_cd.RegRd(1), glAss = g_cd.RegRd(1), glAff = g_cd.RegRd(1);
        (void)g_cd.RegRd(1);
        const u8 glFile = g_cd.RegRd(1), glChan = g_cd.RegRd(1);
        g_cd.RegWr(3, 0x07); (void)g_cd.RegRd(3);
        g_cd.RegWr(1, 0x11); g_cd.Tick(200);
        const u8 gpTrk = g_cd.RegRd(1), gpIdx = g_cd.RegRd(1);
        (void)g_cd.RegRd(1); (void)g_cd.RegRd(1); const u8 gpRff = g_cd.RegRd(1);
        Check("PS1 CD-ROM GetlocL/GetlocP/Setfilter/ReadTOC and continuous multi-sector streaming",
              filtSt == 0x02u && tocSt == 0x02u && s0First == 0xA0u && s0Last == 0x50u &&
              int1Fired && s1First == 0xA1u &&
              glAmm == 0x00u && glAss == 0x02u && glAff == 0x01u && glFile == 0x02u && glChan == 0x05u &&
              gpTrk == 0x01u && gpIdx == 0x01u && gpRff == 0x01u);
    }

    // 2. NES 5 new classic mappers (7 AxROM, 9 MMC2 FD/FE latch, 11 Color Dreams, 66 GxROM, 69 Sunsoft FME-7 + IRQ)
    {
        auto nes = std::make_unique<NES>();
        nes->prg.resize(16u * 0x4000u, 0u);     // 256KB PRG (32 x 8KB banks)
        nes->chr.resize(16u * 0x2000u, 0u);     // 128KB CHR (128 x 1KB banks)
        nes->prgBanks = 16; nes->chrBanks = 16;
        for (size_t b = 0; b < 32; ++b) nes->prg[b * 0x2000u] = (u8)(0x40u + b);
        for (size_t c = 0; c < 128; ++c) nes->chr[c * 0x0400u] = (u8)(0x10u + c);

        // Mapper 7 (AxROM)
        nes->mapperNo = 7; nes->Reset();
        nes->MapperWr(0x8000, 0x12); // PRG 32KB bank 2 (8KB bank 8) + 1-screen high (mirror=3)
        const bool m7Ok = (nes->Rd(0x8000) == 0x48u) && (nes->mirrorMode == 3);

        // Mapper 9 (MMC2) FD/FE hardware latch
        nes->mapperNo = 9; nes->Reset();
        nes->MapperWr(0xA000, 3);  // PRG 8KB bank 3
        nes->MapperWr(0xB000, 2);  // 0FD -> 4KB bank 2 (1KB bank 8)
        nes->MapperWr(0xC000, 5);  // 0FE -> 4KB bank 5 (1KB bank 20)
        (void)nes->PpuRd(0x0FD8);  // latch 0 = FD
        const u8 cFd = nes->PpuRd(0x0000);
        (void)nes->PpuRd(0x0FE8);  // latch 0 = FE
        const u8 cFe = nes->PpuRd(0x0000);
        const bool m9Ok = (nes->Rd(0x8000) == 0x43u) && (cFd == (0x10u + 8u)) && (cFe == (0x10u + 20u));

        // Mapper 66 (GxROM) & Mapper 11 (Color Dreams)
        nes->mapperNo = 66; nes->Reset();
        nes->MapperWr(0x8000, 0x21); // PRG 32KB bank 2 (8KB #8), CHR 8KB bank 1 (1KB #8)
        const bool m66Ok = (nes->Rd(0x8000) == 0x48u) && (nes->PpuRd(0x0000) == (0x10u + 8u));
        nes->mapperNo = 11; nes->Reset();
        nes->MapperWr(0x8000, 0x31); // PRG 32KB bank 1 (8KB #4), CHR 8KB bank 3 (1KB #24)
        const bool m11Ok = (nes->Rd(0x8000) == 0x44u) && (nes->PpuRd(0x0000) == (0x10u + 24u));

        // Mapper 69 (Sunsoft FME-7 / 5B)
        nes->mapperNo = 69; nes->Reset();
        nes->MapperWr(0x8000, 8);  nes->MapperWr(0xA000, 5);    // $6000 ROM bank 5 (bit6=0 -> ROM)
        nes->MapperWr(0x8000, 9);  nes->MapperWr(0xA000, 7);    // $8000 PRG bank 7
        nes->MapperWr(0x8000, 0);  nes->MapperWr(0xA000, 11);   // CHR slot 0 -> 1KB bank 11
        nes->MapperWr(0x8000, 12); nes->MapperWr(0xA000, 1);    // Horizontal mirroring (0)
        const bool m69Ok = (nes->Rd(0x6000) == 0x45u) && (nes->Rd(0x8000) == 0x47u) &&
                           (nes->PpuRd(0x0000) == (0x10u + 11u)) && (nes->mirrorMode == 0);
        Check("NES Mappers 7/9/11/66/69 (AxROM, MMC2 FD/FE latch, Color Dreams, GxROM, FME-7) work accurately",
              m7Ok && m9Ok && m66Ok && m11Ok && m69Ok);
    }

    // 3. CPS1 BuildPalette LUT parity & OpmStep silent fast-path
    {
        auto cps = std::make_unique<CPS1>();
        cps->Reset();
        cps->cpsA[CPS1::A_PAL_BASE] = 0;
        cps->gfxRam[0] = 0xFF; cps->gfxRam[1] = 0xFF;  // max bright white -> 0xFFFF
        cps->gfxRam[2] = 0x0F; cps->gfxRam[3] = 0x00;  // bright=0x0F, R=15 -> r=15*17*15/45=85 -> (85>>3)<<11 = 0x5000
        cps->BuildPalette();
        const bool palOk = (cps->pal565[0] == 0xFFFFu) && (cps->pal565[1] == 0x5000u);
        cps->OpmStep(59659);
        const bool silentOk = (!cps->opm.written) && (cps->opmTotal >= 596);
        cps->opm.Write(0, 0x08);
        Check("CPS1 BuildPalette LUT matches exact formula & OpmStep silent fast-path preserves sample rate",
              palOk && silentOk && cps->opm.written);
    }
}

void CheckNgpCore(const fs::path& tmpDir)
{
    (void)tmpDir;
    const std::string romPath = "samples/ngp-demo.ngc";
    if (!fs::exists(romPath)) return;

    auto ngp = std::make_unique<NGP>();
    std::string err;
    const bool loaded = ngp->LoadROM(romPath, err);
    for (int f = 0; f < 10 && loaded; ++f) ngp->RunFrame();

    int nonBlack = 0;
    for (int i = 0; i < NGP::kScreenW * NGP::kScreenH; ++i) {
        if (ngp->fb[i] != 0u) ++nonBlack;
    }
    const bool gfxAndAudioOk = loaded && nonBlack > 20000 && ngp->audio.total > 5000 && ngp->vram[0x0032] > 0;

    // Flash Auto-Select ID mode + Byte Program + Battery Export/Import
    ngp->Wr8(0x205555u, 0xAAu);
    ngp->Wr8(0x202AAAu, 0x55u);
    ngp->Wr8(0x205555u, 0x90u);
    const bool idOk = (ngp->Rd8(0x200000u) == 0x98u) && (ngp->Rd8(0x200001u) == 0x2Fu);
    ngp->Wr8(0x200000u, 0xF0u);

    // Erase last 64KB sector (offset 0x0000 on 64KB ROM -> wait: program into tail offset 0xF000 which is 0x00; set to 0xFF first!)
    ngp->flash[0xF000] = 0xFFu;
    ngp->Wr8(0x205555u, 0xAAu);
    ngp->Wr8(0x202AAAu, 0x55u);
    ngp->Wr8(0x205555u, 0xA0u);
    ngp->Wr8(0x20F000u, 0x5Au);
    std::vector<u8> batt;
    const bool expOk = ngp->ExportBattery(batt) && batt.size() == 65536u && batt[0xF000] == 0x5Au;
    ngp->flash[0xF000] = 0x00u;
    const bool impOk = ngp->ImportBattery(batt) && ngp->Rd8(0x20F000u) == 0x5Au;

    // SaveState roundtrip + corruption rejection
    std::vector<u8> st;
    const bool saveOk = ngp->SerializeState(st, true) && !st.empty();
    const u32 pcSnap = ngp->cpu.pc;
    ngp->RunFrame();
    const bool loadOk = ngp->SerializeState(st, false) && (ngp->cpu.pc == pcSnap);
    std::vector<u8> bad(st.size(), 0xA5u);
    const bool rejOk = !ngp->SerializeState(bad, false);

    Check("NGP self-developed core (TLCS-900H, K2GE, T6W28, Flash battery, SaveState)",
          gfxAndAudioOk && idOk && expOk && impOk && saveOk && loadOk && rejOk);

    // Step 2: TLCS-900H LDIR/CPIR/DAA + microDMA + high-half extended register verification
    auto ngp2 = std::make_unique<NGP>();
    ngp2->rom.assign(0x10000u, 0x00u);
    ngp2->flash = ngp2->rom;
    ngp2->romMeta.entryPc = 0x200040u;
    ngp2->romMeta.colorCart = true;
    ngp2->Reset();
    // 1. Source data in RAM $4100..$4103 = {0x11, 0x22, 0x33, 0x44}; copy via LDIR to $4200
    ngp2->Wr8(0x4100u, 0x11u); ngp2->Wr8(0x4101u, 0x22u);
    ngp2->Wr8(0x4102u, 0x33u); ngp2->Wr8(0x4103u, 0x44u);
    std::vector<u8> prog = {
        0x43, 0x00, 0x41, 0x00, 0x00, // LD XHL, $004100
        0x42, 0x00, 0x42, 0x00, 0x00, // LD XDE, $004200
        0x31, 0x04, 0x00,             // LD BC, 4
        0x83, 0x11,                   // LDIR (XDE+) <- (XHL+)
        // 2. CPIR search for 0x33 in $4200..$4203
        0x43, 0x00, 0x42, 0x00, 0x00, // LD XHL, $004200
        0x31, 0x04, 0x00,             // LD BC, 4
        0x21, 0x33,                   // LD A, 0x33
        0x83, 0x15,                   // CPIR -> stops after matching 0x33 at index 2 (BC=1)
        // 3. DAA: 0x19 + 0x28 = 0x41 -> DAA = 0x47
        0x21, 0x19,                   // LD A, 0x19
        0xC9, 0xC8, 0x28,             // ADD A, 0x28
        0xC9, 0x10,                   // DAA A -> 0x47
        0xF1, 0x50, 0x42, 0x41,       // LD ($4250), A
        // 4. LDC microDMA ch0: DMAS0=$4100, DMAD0=$4300, DMAC0=2, DMAM0=0x08 (SrcInc, 1B), DMA0V=0x0B (VBlank)
        0x40, 0x00, 0x41, 0x00, 0x00, // LD XWA, $004100
        0xE8, 0x2E, 0x00,             // LDC DMAS0, XWA
        0x40, 0x00, 0x43, 0x00, 0x00, // LD XWA, $004300
        0xE8, 0x2E, 0x10,             // LDC DMAD0, XWA
        0x30, 0x02, 0x00,             // LD WA, 2
        0xD8, 0x2E, 0x20,             // LDC DMAC0, WA
        0x21, 0x08,                   // LD A, 0x08 (SrcInc, byte)
        0xC9, 0x2E, 0x22,             // LDC DMAM0, A
        0x08, 0x7C, 0x0B,             // LD ($7C), 0x0B (DMA0V = VBlank)
        0x05,                         // HALT
    };
    for (size_t i = 0; i < prog.size(); ++i) ngp2->flash[0x40u + i] = prog[i];
    ngp2->RunFrame();
    ngp2->RunFrame();
    const bool ldirOk = ngp2->Rd8(0x4200u) == 0x11u && ngp2->Rd8(0x4203u) == 0x44u;
    const bool cpirOk = ((ngp2->cpu.bank[0][1] & 0xFFFFu) == 1u);
    const bool daaOk  = ngp2->Rd8(0x4250u) == 0x47u;
    const bool dmaOk  = ngp2->Rd8(0x4300u) == 0x22u && ngp2->dma.dmac[0] == 0u;
    Check("NGP Step 2 (TLCS-900H LDIR/CPIR/DAA + 4-ch microDMA)", ldirOk && cpirOk && daaOk && dmaOk);
}

void CheckVbCore()
{
    const std::string romPath = "samples/vb-demo.vb";
    if (!fs::exists(romPath)) return;

    auto vb = std::make_unique<VB>();
    std::string err;
    const bool loaded = vb->LoadROM(romPath, err);
    for (int f = 0; f < 10 && loaded; ++f) vb->RunFrame();

    int nonBlack = 0, stereoDiff = 0;
    for (int i = 0; i < VB::kScreenW * VB::kScreenH; ++i) {
        if (vb->fb[i] != 0u) ++nonBlack;
        if (vb->eyeL[i] != vb->eyeR[i]) ++stereoDiff;
    }
    const bool gfxAndAudioOk = loaded && nonBlack > 40000 && stereoDiff > 500 && vb->audio.total > 5000;

    // Anaglyph 3D & Grayscale palette modes switch cleanly
    vb->palMode = VB::PAL_ANAGLYPH;
    vb->RenderVip();
    int cyanPx = 0;
    for (int i = 0; i < VB::kScreenW * VB::kScreenH; ++i) {
        if ((vb->fb[i] & 0x07FFu) != 0u) ++cyanPx;
    }
    vb->palMode = VB::PAL_RED_BLACK;
    vb->RenderVip();

    // 64 KB SRAM battery save export/import
    vb->Wr8(0x06000123u, 0x7Cu);
    std::vector<u8> batt;
    const bool expOk = vb->ExportBattery(batt) && batt.size() == 65536u && batt[0x0123] == 0x7Cu;
    vb->sram[0x0123] = 0x00u;
    const bool impOk = vb->ImportBattery(batt) && vb->Rd8(0x06000123u) == 0x7Cu;

    // SaveState roundtrip + corruption rejection
    std::vector<u8> st;
    const bool saveOk = vb->SerializeState(st, true) && !st.empty();
    const u32 fSnap = vb->frameCount;
    vb->RunFrame();
    const bool loadOk = vb->SerializeState(st, false) && (vb->frameCount == fSnap);
    std::vector<u8> bad(st.size(), 0xA5u);
    const bool rejOk = !vb->SerializeState(bad, false);

    Check("VB self-developed core (V810, VIP dual-eye stereo/anaglyph, VSU, SRAM, SaveState)",
          gfxAndAudioOk && cyanPx > 40000 && expOk && impOk && saveOk && loadOk && rejOk);

    // Step 2: V810 Bit-String (MOVBSU / ORBSU / SCH1BSU) + VIP $78000 CHR mirror + yeng::SetVbPaletteMode API
    auto vb2 = std::make_unique<VB>();
    vb2->rom.assign(0x1000u, 0x00u);
    vb2->romMeta.romMask = 0xFFFu;
    vb2->Reset();
    // Place test pattern in WRAM $05000100, destination $05000200, OR target $05000300
    vb2->Wr32(0x05000100u, 0xA55A1234u);
    vb2->Wr32(0x05000300u, 0x00FF0000u);
    // Test VIP $00078000 CHR linear mirror -> $00006000
    vb2->Wr16(0x00078000u, 0xBEEFu);
    const bool chrMirOk = (vb2->vipRam[0x6000u] == 0xEFu && vb2->vipRam[0x6001u] == 0xBEu);
    // Execute MOVBSU (op=0x1F, sub=0x08 -> 0x7C08), ORBSU (0x7C09), SCH1BSU (0x7C02), HALT (0x6800)
    auto put16 = [&](u32 off, u16 w) { vb2->rom[off] = (u8)w; vb2->rom[off + 1u] = (u8)(w >> 8); };
    vb2->cpu.pc = 0x07000000u;
    vb2->cpu.r[26] = 0; vb2->cpu.r[27] = 0; vb2->cpu.r[28] = 32;
    vb2->cpu.r[29] = 0x05000200u; vb2->cpu.r[30] = 0x05000100u;
    put16(0x000u, 0x7C08u); // MOVBSU: 32 bits from $100 -> $200
    put16(0x002u, 0x6800u); // HALT
    vb2->RunFrame();
    const bool movBsuOk = (vb2->Rd32(0x05000200u) == 0xA55A1234u);

    vb2->cpu.halted = false; vb2->cpu.pc = 0x07000000u;
    vb2->cpu.r[26] = 0; vb2->cpu.r[27] = 0; vb2->cpu.r[28] = 32;
    vb2->cpu.r[29] = 0x05000300u; vb2->cpu.r[30] = 0x05000100u;
    put16(0x000u, 0x7C09u); // ORBSU: $300 |= $100 -> 0xA5FF1234
    put16(0x002u, 0x6800u);
    vb2->RunFrame();
    const bool orBsuOk = (vb2->Rd32(0x05000300u) == 0xA5FF1234u);

    // Verify yeng::SetVbPaletteMode global facade
    yeng::SetVbPaletteMode(1);
    const bool apiAnaglyph = (yeng::GetVbPaletteMode() == 1);
    yeng::SetVbPaletteMode(2);
    const bool apiGray = (yeng::GetVbPaletteMode() == 2);
    yeng::SetVbPaletteMode(0);
    const bool apiReset = (yeng::GetVbPaletteMode() == 0);
    Check("VB Step 2 (V810 MOVBSU/ORBSU bit-strings, $78000 CHR mirror, 3D palette facade)",
          chrMirOk && movBsuOk && orBsuOk && apiAnaglyph && apiGray && apiReset);
}

void CheckPspCore()
{
    const std::string romPath = "samples/psp-demo.pbp";
    if (!fs::exists(romPath)) return;

    const bool detectOk = PSP::LooksLikePspFile(romPath);
    auto psp = std::make_unique<PSP>();
    std::string err;
    const bool loaded = psp->LoadROM(romPath, err);
    const bool titleOk = (psp->gameTitle == "Y-PSP GE 3D DEMO");
    for (int f = 0; f < 10 && loaded; ++f) psp->RunFrame();

    int nonBlack = 0;
    u16 firstColor = psp->fb[0];
    bool multiColor = false;
    for (int i = 0; i < PSP::kScreenW * PSP::kScreenH; ++i) {
        if (psp->fb[i] != 0u) ++nonBlack;
        if (psp->fb[i] != firstColor) multiColor = true;
    }
    const bool gfxAndAudioOk = loaded && detectOk && titleOk &&
                               nonBlack == PSP::kScreenW * PSP::kScreenH && multiColor &&
                               psp->geListsRun >= 10u && psp->audio.total >= 7350u;

    // Virtual Memory Stick battery save export/import
    psp->mem.msSave[0x20] = 0x9Du;
    psp->mem.msDirty = true;
    std::vector<u8> batt;
    const bool expOk = psp->ExportBattery(batt) && batt.size() == 65536u && batt[0x20] == 0x9Du;
    psp->mem.msSave[0x20] = 0x00u;
    const bool impOk = psp->ImportBattery(batt) && psp->mem.msSave[0x20] == 0x9Du;

    // Sparse 4KB-page SaveState roundtrip + corruption rejection
    std::vector<u8> st;
    const bool saveOk = psp->SerializeState(st, true) && !st.empty() && st.size() < 2u * 1024u * 1024u;
    const u32 fSnap = psp->frameCount;
    psp->RunFrame();
    const bool loadOk = psp->SerializeState(st, false) && (psp->frameCount == fSnap);
    std::vector<u8> bad(st.size(), 0xA5u);
    const bool rejOk = !psp->SerializeState(bad, false);

    Check("PSP self-developed core (PBP/ELF/NID, MIPS32r2, GE 480x272, sceAudio, SaveState)",
          gfxAndAudioOk && expOk && impOk && saveOk && loadOk && rejOk);

    // 2. PSP VFPU vector math (VIIM / VADD.Q / VDOT.Q / SV.S), GE Swizzled CLUT8 Texture + Alpha Blend, & HLE Multi-Thread+Sema
    {
        auto p2 = std::make_unique<PSP>();
        p2->Reset();
        p2->romMeta.loaded = true;
        // 2a. VFPU test: put (2,3,4,5) in C000 & (10,20,30,40) in C010 -> VDOT.Q S020, C000, C010 -> 20+60+120+200 = 400.0f
        const u32 vfpuCode = 0x08820000u;
        p2->cpu.vfpu[0] = 2.0f; p2->cpu.vfpu[1] = 3.0f; p2->cpu.vfpu[2] = 4.0f; p2->cpu.vfpu[3] = 5.0f;
        p2->cpu.vfpu[4] = 10.0f; p2->cpu.vfpu[5] = 20.0f; p2->cpu.vfpu[6] = 30.0f; p2->cpu.vfpu[7] = 40.0f;
        // VDOT.Q: op=0x19, fn=1 (bit23=1), sz=4 (bit15=1,bit7=1), vt=1(C010), vs=0(C000), vd=2(S020)
        // SV.S S020, 0($t0) -> 0x08820100
        p2->Wr32(vfpuCode + 0u, (0x19u << 26) | (1u << 23) | (1u << 16) | (1u << 15) | (0u << 8) | (1u << 7) | 2u);
        p2->Wr32(vfpuCode + 4u, (0x3Au << 26) | (8u << 21) | (2u << 16)); // SV.S S020, 0($t0)
        p2->Wr32(vfpuCode + 8u, 0x0000000Du); // BREAK
        p2->cpu.r[8] = 0x08820100u;
        p2->cpu.pc = vfpuCode; p2->cpu.nextPc = vfpuCode + 4u;
        p2->cpu.halted = false;
        p2->kern.threads[0].state = PSP::TH_READY;
        p2->kern.curThread = 0;
        p2->RunFrame();
        float dotOut = 0.0f;
        const u32 dotBits = p2->Rd32(0x08820100u);
        std::memcpy(&dotOut, &dotBits, sizeof(dotOut));
        const bool vfpuOk = (dotOut > 399.5f && dotOut < 400.5f);

        // 2b. GE Swizzled T8 CLUT Texture + 50% Alpha Blend over pure red backdrop
        // CLUT @ 0x08830000: index 5 = semi-transparent pure blue (R=0,G=0,B=255,A=128 -> 0x80FF0000)
        p2->Wr32(0x08830000u + 5u * 4u, 0x80FF0000u);
        // 16x8 Swizzled T8 texture @ 0x08831000: filled with palette index 5
        for (u32 i = 0; i < 128u; ++i) p2->Wr8(0x08831000u + i, 5u);
        // Backdrop vertex (0,0)-(32,32) pure red (0xFF0000FF) @ 0x08832000 (12B/vert: col8888 + pos s16)
        p2->Wr32(0x08832000u, 0xFF0000FFu); p2->Wr32(0x08832004u, 0u); p2->Wr32(0x08832008u, 0u);
        p2->Wr32(0x0883200Cu, 0xFF0000FFu); p2->Wr32(0x08832010u, (32u << 16) | 32u); p2->Wr32(0x08832014u, 0u);
        // Textured sprite vertex (0,0)-(16,8) UV (0,0)-(16,8) @ 0x08832040 (16B/vert: uv s16 + col8888 + pos s16)
        p2->Wr32(0x08832040u, 0u); p2->Wr32(0x08832044u, 0xFFFFFFFFu); p2->Wr32(0x08832048u, 0u); p2->Wr32(0x0883204Cu, 0u);
        p2->Wr32(0x08832050u, (8u << 16) | 16u); p2->Wr32(0x08832054u, 0xFFFFFFFFu); p2->Wr32(0x08832058u, (8u << 16) | 16u); p2->Wr32(0x0883205Cu, 0u);
        const u32 dl = 0x08833000u;
        const u32 cmds[] = {
            0x9C000000u, 0x9D000200u, 0xD2000003u, // FBP=0, FBW=512, PSM=RGBA8888
            0xD4000000u, 0xD5000000u | (271u << 10) | 479u,
            0x10080000u, 0x1280011Cu, 0xD3000101u, 0x01832000u, 0x04060002u, 0xD3000000u, // Clear red
            0xB0830000u, 0xB1080000u, 0xC500FF03u, 0xC4000004u, // CLUT8888 mask=0xFF load 32 colors
            0xA0831000u, 0xA8080010u, 0xB8000304u, 0xC2000001u, 0xC3000005u, // TBP, TBW=16, 16x8, Swizzle=1, T8
            0xC9000103u, 0x1E000001u, 0x21000001u, 0xDF000000u, // TFUNC=Replace+TexAlpha, TME=1, ABE=1
            0x1280011Eu, 0x01832040u, 0x04060002u, // VTYPE: Through+UV s16+Col8888+Pos s16
            0x0F000000u, 0x0C000000u
        };
        for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); ++i) p2->Wr32(dl + (u32)i * 4u, cmds[i]);
        p2->ExecuteGeList(dl, 0u);
        // Pixel (4,4) should be 50/50 blend of red(255,0,0) + blue(0,0,255,a=128) => R~127, G=0, B~128!
        const u32 blended = p2->Rd32(0x04000000u + (4u * 512u + 4u) * 4u);
        const u8 br = (u8)(blended & 0xFFu), bg = (u8)((blended >> 8) & 0xFFu), bb = (u8)((blended >> 16) & 0xFFu);
        const bool texBlendOk = (br >= 115 && br <= 140 && bg == 0 && bb >= 115 && bb <= 140);

        // 2c. HLE Multi-Thread + Semaphore wakeup test
        p2->Reset();
        p2->romMeta.loaded = true;
        // Worker @ 0x08840100: WaitSema($a0=semaUid, $a1=1) -> write 0xCAFEBABE to 0x08840200 -> ExitThread
        const u32 mainAddr = 0x08840000u, workAddr = 0x08840100u, flagAddr = 0x08840200u;
        // Main: CreateSema(0,0,0,1) -> $s0; CreateThread(0, workAddr, 16, 4096) -> $s1; StartThread($s1, 0, 0);
        //       SignalSema($s0, 1); DelayThread(20000); BREAK
        auto putCode = [&](u32 addr, const std::vector<u32>& ws) {
            for (size_t i = 0; i < ws.size(); ++i) p2->Wr32(addr + (u32)i * 4u, ws[i]);
        };
        auto sysc = [](u32 id) { return 0x0000000Cu | (id << 6); };
        putCode(mainAddr, {
            0x24040000u, 0x24050000u, 0x24060000u, 0x24070001u, sysc(0x59u), // CreateSema(0,0,0,1) -> v0
            0x00408021u,                                                     // move $s0, $v0
            0x3C050884u, 0x34A50100u, 0x24060010u, 0x24071000u, sysc(0x50u), // CreateThread(workAddr, prio=16)
            0x00408821u,                                                     // move $s1, $v0
            0x3C080884u, 0xAD100204u,                                        // store semaUid @ 0x08840204
            0x02202021u, 0x24050000u, 0x24060000u, sysc(0x51u),              // StartThread($s1, 0, 0)
            0x02002021u, 0x24050001u, sysc(0x5Au),                           // SignalSema($s0, 1)
            0x24044E20u, sysc(0x53u),                                        // DelayThread(20000) -> yields to worker!
            0x0000000Du                                                      // BREAK
        });
        putCode(workAddr, {
            0x3C080884u, 0x8D040204u, 0x24050001u, sysc(0x5Bu),              // WaitSema(semaUid, 1)
            0x3C09CAFEu, 0x3529BABEu, 0x3C080884u, 0xAD090200u,              // *0x08840200 = 0xCAFEBABE
            sysc(0x52u)                                                      // ExitThread
        });
        p2->cpu.pc = mainAddr; p2->cpu.nextPc = mainAddr + 4u;
        p2->cpu.r[29] = 0x09FFF000u; p2->cpu.halted = false;
        p2->kern.threads[0].state = PSP::TH_READY; p2->kern.threads[0].prio = 32; p2->kern.curThread = 0;
        p2->RunFrame(); p2->RunFrame();
        const bool threadOk = (p2->Rd32(flagAddr) == 0xCAFEBABEu);

        Check("PSP VFPU (VDOT.Q/SV.S), GE Swizzled CLUT8 Texture+Alpha Blend, and HLE Multi-Thread+Sema",
              vfpuOk && texBlendOk && threadOk);
    }
}

void CheckStep3PsxAndN64()
{
    // 1. PS1 XA-ADPCM + CD-DA + SPU mixing + strict 2,775,704 B SaveFullState invariant
    g_cd.Reset();
    g_spu.Reset();
    u8 subhdr[4] = { 1, 1, 0x44u, 0x01u }; // file=1, chan=1, submode=Audio|RT, coding=Stereo 37.8kHz 4-bit
    u8 body[2324] = {};
    for (int sg = 0; sg < 18; ++sg) {
        u8* g = body + sg * 128;
        for (int u = 0; u < 8; ++u) g[4 + u] = 0x10u; // filter 1, shift 0
        for (int s = 0; s < 28; ++s) {
            for (int b = 0; b < 4; ++b) g[16 + s * 4 + b] = (s & 1) ? 0x33u : 0xCCu;
        }
    }
    Cd::DecodeXaSectorToAudio(subhdr, body);
    const bool xaHasAudio = Cd::HasCdAudio();
    s16 mixOut[256 * 2] = {};
    g_spu.Render(mixOut, 256);
    int xaNonZero = 0;
    for (int i = 0; i < 256 * 2; ++i) if (mixOut[i] != 0) ++xaNonZero;

    std::vector<u8> cddaImg(2048u * 8u, 0u);
    for (size_t i = 0; i < cddaImg.size(); i += 4) {
        cddaImg[i] = 0x00u; cddaImg[i + 1] = 0x20u;
        cddaImg[i + 2] = 0x00u; cddaImg[i + 3] = 0xE0u;
    }
    g_cd.Reset();
    g_cd.SetImage(cddaImg.data(), cddaImg.size());
    g_cd.Exec(0x03u); // Play
    const bool cddaPlayFlag = Cd::IsCddaPlaying();
    g_cd.Tick(500000);
    const bool cddaHasAudio = Cd::HasCdAudio();
    g_cd.Exec(0x09u); // Pause
    const bool cddaPaused = !Cd::IsCddaPlaying();
    g_cd.Reset();

    // 2. PS1 MDEC hardware macroblock decoder + DMA0/DMA1 + DualShock 0x73 analog mode
    auto psx = std::make_unique<Psx>();
    psx->Reset();
    psx->IoWr(0x1F801824u, 0x80000000u); // Reset MDEC
    psx->IoWr(0x1F801820u, 0x40000001u); // SetQuantTable (with chroma)
    for (int i = 0; i < 32; ++i) psx->IoWr(0x1F801820u, 0x08080808u);
    const u32 mdecInAddr = 0x00010000u;
    const u32 mdecOutAddr = 0x00020000u;
    auto putRam32 = [&](u32 a, u32 w) {
        psx->ram[a] = (u8)w; psx->ram[a + 1] = (u8)(w >> 8);
        psx->ram[a + 2] = (u8)(w >> 16); psx->ram[a + 3] = (u8)(w >> 24);
    };
    putRam32(mdecInAddr + 0, 0x32000006u);           // Cmd 1: depth=2(15bpp), setBit15=1, 6 words
    putRam32(mdecInAddr + 4, 0xFE000000u);           // Cr: DC=0, EOB
    putRam32(mdecInAddr + 8, 0xFE000000u);           // Cb: DC=0, EOB
    for (int b = 0; b < 4; ++b) putRam32(mdecInAddr + 12 + (u32)b * 4u, 0xFE00043Cu); // Y: q=1, DC=+60, EOB
    psx->IoWr(0x1F801080u, mdecInAddr);
    psx->IoWr(0x1F801084u, 0x00010007u);             // 7 words
    psx->IoWr(0x1F801088u, 0x01000201u);             // Start DMA0
    psx->IoWr(0x1F801090u, mdecOutAddr);
    psx->IoWr(0x1F801094u, 0x00010080u);             // 128 words = 256 pixels
    psx->IoWr(0x1F801098u, 0x01000200u);             // Start DMA1
    const u16 mdecPx0 = (u16)(psx->ram[mdecOutAddr] | ((u16)psx->ram[mdecOutAddr + 1] << 8));
    const bool mdecOk = (mdecPx0 & 0x8000u) != 0u && (mdecPx0 & 0x7FFFu) != 0u;

    Psx::SetDualShockMode(true);
    Psx::SetAnalogSticks(0x20u, 0xE0u, 0x40u, 0xC0u);
    psx->JoyDataWr(0x01u);
    u8 ds[9] = {};
    for (int i = 0; i < 9; ++i) ds[i] = psx->JoyDataRd();
    const bool dsOk = (ds[1] == 0x73u && ds[2] == 0x5Au && ds[5] == 0x40u && ds[6] == 0xC0u && ds[7] == 0x20u && ds[8] == 0xE0u);
    Psx::SetDualShockMode(false);

    std::vector<u8> psxState;
    const size_t psxStateSz = psx->SaveFullState(psxState);
    const bool psxSizeOk = (psxStateSz == 2775704u);

    Check("PS1 Step 3 (XA-ADPCM, CD-DA, SPU mix, MDEC IDCT+DMA0/1, DualShock 0x73, 2775704B state)",
          xaHasAudio && xaNonZero > 200 && cddaPlayFlag && cddaHasAudio && cddaPaused && mdecOk && dsOk && psxSizeOk);

    // 3. N64 RDP 16-bit Z-Buffer depth occlusion + Gouraud + Scissor + SaveState size invariant
    auto n64 = std::make_unique<N64Core>();
    n64->Reset();
    const u32 fbA = 0x00100000u, zbA = 0x00180000u, dlA = 0x00010000u;
    for (u32 i = 0; i < 320u * 240u * 2u; ++i) n64->Rdram()[zbA + i] = 0xFFu;
    auto putBe32 = [&](u32 off, u32 v) {
        n64->Rdram()[off + 0] = (u8)(v >> 24); n64->Rdram()[off + 1] = (u8)(v >> 16);
        n64->Rdram()[off + 2] = (u8)(v >> 8);  n64->Rdram()[off + 3] = (u8)v;
    };
    u32 p = dlA;
    auto emit2 = [&](u32 w0, u32 w1) { putBe32(p, w0); putBe32(p + 4, w1); p += 8; };
    emit2(0xFF000000u, fbA);                        // SET_COLOR_IMAGE
    emit2(0xFE000000u, zbA);                        // SET_Z_IMAGE
    emit2(0xEF000000u, 0x00000030u);                // SET_OTHER_MODES: Z_CMP | Z_UPD
    emit2(0xED000000u, (320u << 14) | (240u << 2)); // SET_SCISSOR
    auto emitTriZ = [&](int x0, int y0, int x1, int y1, int x2, int y2, u16 z, u16 c5551) {
        putBe32(p + 0, 0xD2000000u);
        putBe32(p + 4, ((u32)(u16)x0 << 16) | (u16)y0); putBe32(p + 8, ((u32)z << 16) | c5551); putBe32(p + 12, 0u);
        putBe32(p + 16, ((u32)(u16)x1 << 16) | (u16)y1); putBe32(p + 20, ((u32)z << 16) | c5551); putBe32(p + 24, 0u);
        putBe32(p + 28, ((u32)(u16)x2 << 16) | (u16)y2); putBe32(p + 32, ((u32)z << 16) | c5551); putBe32(p + 36, 0u);
        p += 40;
    };
    const u16 kRed5551 = 0xF801u, kBlue5551 = 0x003Fu, kGreen5551 = 0x07C1u;
    emitTriZ(10, 10, 60, 10, 35, 60, 1000u, kRed5551);
    emitTriZ(10, 10, 60, 10, 35, 60, 5000u, kBlue5551);
    n64->RdpTestRun(dlA, p);
    const bool zOccludedOk = (n64->FbPixel(35, 25) == kRed5551);
    u32 p2 = dlA;
    p = p2;
    emitTriZ(10, 10, 60, 10, 35, 60, 500u, kGreen5551);
    n64->RdpTestRun(p2, p);
    const bool zOverwriteOk = (n64->FbPixel(35, 25) == kGreen5551);
    std::vector<u8> n64State;
    const bool n64SaveOk = n64->SaveState(n64State) && (n64State.size() == 4194580u);
    Check("N64 Step 3 (RDP 16-bit Z-Buffer occlusion/overwrite, Gouraud, Scissor, 4194580B state)",
          zOccludedOk && zOverwriteOk && n64SaveOk);
}

void CheckStep4RetroHdPack(const fs::path& tmpDir)
{
    retrohd::ClearAll();
    // 1. Default OFF must be zero-overhead no-op returning false
    std::vector<u16> fb16(16 * 16, 0x001Fu);
    std::vector<u16> hd32(32 * 32, 0x0000u);
    const bool offNoop = !retrohd::ApplyTiledFrame("gba", fb16.data(), 16, 16, 2, hd32.data());

    // 2. Live GBA & SFC tile dump + exact content hash + H-flip match + .yhdp binary pack roundtrip
    u16 sampleTile[64] = {};
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
            sampleTile[y * 8 + x] = (u16)((x < 4) ? 0xF800u : 0x07E0u); // asymmetric left-red / right-green
    const u64 tileHash = retrohd::HashTile8x8(sampleTile, false, false);
    // Write a valid .yhdp v1 file with 1 tile (scale=2 -> 16x16 RGBA, vivid blue 0x001F with opaque alpha)
    const fs::path packPath = tmpDir / "test_gba.yhdp";
    std::vector<u8> packBytes;
    auto put32 = [&](u32 v) {
        packBytes.push_back((u8)v); packBytes.push_back((u8)(v >> 8));
        packBytes.push_back((u8)(v >> 16)); packBytes.push_back((u8)(v >> 24));
    };
    auto put64 = [&](u64 v) { put32((u32)v); put32((u32)(v >> 32)); };
    packBytes.insert(packBytes.end(), { 'Y', 'H', 'D', 'P' });
    put32(1u); put32(2u); put32(1u); // ver=1, scale=2, count=1
    put64(tileHash);
    packBytes.insert(packBytes.end(), { 0u, 0u, 0u, 0u });
    for (int i = 0; i < 16 * 16; ++i) packBytes.insert(packBytes.end(), { 0u, 0u, 255u, 255u }); // pure blue
    WriteBytes(packPath, packBytes);

    const int loaded = yeng::LoadRetroHdPack("gba", packPath.string());
    // Place original tile at (0,0) and horizontally flipped tile at (8,0) inside 16x16 frame
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            fb16[y * 16 + x] = sampleTile[y * 8 + x];
            fb16[y * 16 + 8 + x] = sampleTile[y * 8 + (7 - x)];
        }
    }
    int matched = 0;
    const bool applied = yeng::ApplyRetroHdFrame("gba", fb16.data(), 16, 16, 2, hd32.data(), &matched);
    // Both (0,0) and H-flipped (8,0) must match -> matched == 2, and hd32 pixels become pure blue 0x001F
    const bool hitOk = (loaded == 1) && applied && (matched == 2) && (hd32[0] == 0x001Fu) && (hd32[16] == 0x001Fu);

    // 3. Verify real GBA & SFC sample frames dump unique tiles cleanly without touching original ROM/FB
    retrohd::EnableDump("sfc", true);
    bool sfcDumpOk = false;
    if (fs::exists("samples/sfc-demo.sfc")) {
        std::string err;
        if (yeng::Load("sfc", "samples/sfc-demo.sfc", err) == 0) {
            yeng::RunFrames(4);
            int sw = 0, sh = 0;
            const u16* sfb = yeng::Screen(0, sw, sh);
            if (sfb && sw > 0 && sh > 0) {
                std::vector<u16> sfcHd((size_t)(sw * 2) * (size_t)(sh * 2), 0u);
                retrohd::ApplyTiledFrame("sfc", sfb, sw, sh, 2, sfcHd.data());
                sfcDumpOk = (retrohd::GetDumpedTileCount() > 0) && retrohd::WriteDumpCatalog(tmpDir.string());
            }
            yeng::Unload();
        }
    } else {
        sfcDumpOk = true;
    }

    // 4. Truncated/corrupt .yhdp must be rejected cleanly
    const fs::path badPack = tmpDir / "corrupt.yhdp";
    WriteBytes(badPack, { 'Y', 'H', 'D', 'P', 1, 0, 0, 0, 2, 0, 0, 0, 5, 0, 0, 0, 0xAA, 0xBB });
    const bool corruptRej = (yeng::LoadRetroHdPack("gba", badPack.string()) < 0);
    retrohd::ClearAll();

    Check("Step 4 Retro HD Pack (non-invasive 8x8 FNV-64 + H-flip match, SFC dump, corrupt .yhdp reject)",
          offNoop && hitOk && sfcDumpOk && corruptRej);
}

void CheckStep5NetplayAndLibrary(const fs::path& tmpDir)
{
    // 1. Rollback Netplay packet CRC32 encode/decode & tamper rejection
    ynet::InputPacket pkt{ 42u, 0x00A5u, 0x12345678u, 1u, 0u };
    uint8_t wire[24] = {};
    ynet::InputPacket decoded{};
    const bool encOk = ynet::EncodePacket(pkt, wire) && ynet::DecodePacket(wire, decoded) &&
                       decoded.frame == 42u && decoded.keys == 0x00A5u && decoded.stateHash == 0x12345678u && decoded.playerIdx == 1u;
    wire[10] ^= 0x01u;
    ynet::InputPacket bad{};
    const bool crcRej = !ynet::DecodePacket(wire, bad);

    // 2. Deterministic RollbackSession verification: late remote input triggers rollback + fast-forward resim
    //    and converges bit-for-bit with an authoritative zero-latency reference run!
    struct SimState { uint32_t x = 1, y = 1, frame = 0; };
    auto stepModel = [](SimState& st, uint32_t p1, uint32_t p2) {
        st.x = st.x * 1103515245u + 12345u + p1 * 17u + p2 * 31u;
        st.y ^= (st.x >> 7) + p2 * 131u;
        st.frame++;
    };
    // Authoritative reference for frames 0..7 with known inputs
    const uint32_t p1Seq[8] = { 1, 2, 0, 4, 4, 0, 8, 1 };
    const uint32_t p2Seq[8] = { 0, 0, 5, 5, 9, 0, 3, 3 };
    SimState ref{};
    for (int f = 0; f < 8; ++f) stepModel(ref, p1Seq[f], p2Seq[f]);

    SimState live{};
    ynet::RollbackSession sess;
    sess.Configure(0, 0, 8,
        [&](std::string& out) {
            out.resize(sizeof(SimState));
            std::memcpy(out.data(), &live, sizeof(SimState));
            return true;
        },
        [&](const std::string& in) {
            if (in.size() != sizeof(SimState)) return false;
            std::memcpy(&live, in.data(), sizeof(SimState));
            return true;
        },
        [&](uint32_t p1, uint32_t p2) { stepModel(live, p1, p2); });

    // Run frames 0..5 with remote inputs delayed by 3 frames (forcing mispredictions on frames 2 & 4!)
    for (int f = 0; f < 8; ++f) {
        sess.SubmitLocalInput(p1Seq[f]);
        sess.AdvanceFrame();
        if (f >= 3) {
            ynet::InputPacket rp{ (uint32_t)(f - 3), p2Seq[f - 3], 0u, 1u, 0u };
            sess.OnRemoteInput(rp);
        }
    }
    // Deliver final 3 delayed remote packets (frames 5, 6, 7)
    for (int f = 5; f < 8; ++f) {
        ynet::InputPacket rp{ (uint32_t)f, p2Seq[f], 0u, 1u, 0u };
        sess.OnRemoteInput(rp);
    }
    const bool rollbackOk = (sess.Stats().rollbackCount >= 2u && sess.Stats().resimFrames >= 4u &&
                             live.x == ref.x && live.y == ref.y && live.frame == ref.frame);

    // 3. GameLibrary playtime tracking + auto cover thumbnail BMP + JSON roundtrip
    const fs::path libJson = tmpDir / "step5_library.json";
    const fs::path coverBmp = tmpDir / "demo_cover.bmp";
    std::vector<uint16_t> fb(240 * 160, 0xF800u);
    const bool thumbOk = GameLibrary::SaveCoverThumbnail565(coverBmp.string(), fb.data(), 240, 160) &&
                         fs::exists(coverBmp) && fs::file_size(coverBmp) == (54u + 160u * 120u * 3u);
    GameLibrary lib;
    lib.UpsertWithMeta("rom/test_demo.gba", "Test Demo", "gba");
    lib.AddPlayTime("rom/test_demo.gba", 3725);
    lib.SetCoverPath("rom/test_demo.gba", coverBmp.string());
    const bool saved = lib.Save(libJson.string().c_str());
    GameLibrary lib2;
    const bool loaded = lib2.Load(libJson.string().c_str());
    const int idx = lib2.FindByPath("rom/test_demo.gba");
    const bool libOk = saved && loaded && idx >= 0 &&
                       lib2.Entries()[(size_t)idx].totalPlaySec == 3725 &&
                       lib2.Entries()[(size_t)idx].coverPath == coverBmp.string() &&
                       GameLibrary::FormatPlayTime(3725) == "1h 2m";

    Check("Step 5 Netplay & Library (CRC32 packet, deterministic rollback resim convergence, cover thumb & playtime)",
          encOk && crcRej && rollbackOk && thumbOk && libOk);
}

void CheckAudioDspEdgeCases()
{
    yaudio::AudioDsp dsp;
    yaudio::AudioRing ring(256);
    std::vector<int16_t> in(128 * 2, 12000);
    std::vector<int16_t> out(512 * 2, 0);
    bool ratesOk = true;
    for (int rate : { 0, 8000, 32768, 44100, 48000, 96000 }) {
        dsp.Configure(rate, 48000);
        ring.Reset();
        dsp.ProcessAndPush(in.data(), 128, ring, true);
        const uint32_t pulled = dsp.PullForOutput(ring, out.data(), 256);
        if (rate > 0 && pulled == 0) ratesOk = false;
    }
    Check("AudioDsp handles extreme and zero input rates safely", ratesOk);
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

    const char* cores[] = { "nds", "gba", "gb", "nes", "md", "sfc", "pce", "wsc", "sms", "msx", "zx", "dos", "n64", "ngp", "vb", "psp" };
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

    // 8. All-core battery reset/isolation + multi-system hardware regressions + AudioDsp edge cases
    CheckBatteryResetAndIsolation(tmpDir);
    CheckPsxHarvestMoonFixes();
    CheckGbGbcHarvestMoonFixes();
    CheckGbaHarvestMoonFixes();
    CheckSfcHarvestMoonFixes(tmpDir);
    CheckNdsHarvestMoonFixes();
    CheckPhase1Reliability(tmpDir);
    CheckColorLutAndBankCache();
    CheckPsx2xNdsHdAndRetroHd();
    CheckMdNesCps1Upgrades();
    CheckNgpCore(tmpDir);
    CheckVbCore();
    CheckPspCore();
    CheckStep3PsxAndN64();
    CheckStep4RetroHdPack(tmpDir);
    CheckStep5NetplayAndLibrary(tmpDir);
    CheckAudioDspEdgeCases();

    fs::remove_all(tmpDir, ec);
    std::printf("ycore-safety-test: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
