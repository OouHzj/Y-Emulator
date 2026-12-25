// Cross-platform boundary & malformed-input safety test suite for Y-Emulator.
// Verifies safe handling of malformed/truncated ROMs, corrupt archives, path traversal,
// corrupt save states, malformed RMS stores, and DOS sandbox path restrictions
// (both read-only dos/ and writable dos_out/).

#include "common.h"
#include "core/android_bridge.h"
#include "core/archive7z.h"
#include "core/dos.h"
#include "core/engine.h"
#include "core/rms.h"
#include "core/zipfile.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

void LogInit(const char* path) { (void)path; }
void LogWrite(LogLevel, const char*, ...) {}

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

}  // namespace

int main()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path origCwd = fs::current_path(ec);
    const fs::path tmpDir = fs::temp_directory_path(ec) / "ycore_safety_test_tmp";
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);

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

    // 2. Corrupt / truncated save states must be rejected cleanly
    {
        Check("LoadState rejects empty blob when unloaded", !yeng::LoadState(""));
        Check("LoadState rejects garbage magic", !yeng::LoadState("NOT_A_VALID_STATE_HEADER_1234567890"));
        Check("LoadState rejects truncated header", !yeng::LoadState("HMDSSAV"));
    }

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

    fs::remove_all(tmpDir, ec);
    std::printf("ycore-safety-test: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
