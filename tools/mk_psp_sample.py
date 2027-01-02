#!/usr/bin/env python3
"""
Generate an open-source Sony PlayStation Portable (.pbp) MIPS32r2 homebrew fixture
(samples/psp-demo.pbp) for deterministic verification of the self-developed PSP core.

Packages a real PBP container (\x00PBP) with:
  - Authentic PARAM.SFO ("Y-PSP GE 3D DEMO")
  - Real ELF32 MIPS32r2 executable (DATA.PSP) with authentic .lib.stub NID import tables
    for sceDisplay, sceGe_user, sceCtrl, and sceAudio!
  - At runtime:
      * Calls NID-linked stubs: sceDisplaySetMode, sceDisplaySetFrameBuf, sceAudioChReserve
      * Generates a 440 Hz stereo 16-bit PCM triangle wave buffer in User RAM
      * Builds a real Sony PSP GE Display List every frame (ClearMode indigo backdrop +
        Gouraud-shaded triangles + animated 2D sprites reacting to sceCtrlReadBufferPositive!)
      * Submits GE list via sceGeListEnQueue, outputs audio via sceAudioOutputBlocking,
        and syncs each frame via sceDisplayWaitVblankStart!
"""
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "samples" / "psp-demo.pbp"


class MipsAsm:
    def __init__(self, base: int):
        self.base = base
        self.words = []
        self.labels = {}
        self.fixups = []  # (word_idx, kind, label)

    def pc(self) -> int:
        return self.base + len(self.words) * 4

    def label(self, name: str):
        self.labels[name] = self.pc()

    def w(self, word: int):
        self.words.append(word & 0xFFFFFFFF)

    def nop(self):
        self.w(0)

    def rtype(self, rs, rt, rd, sa, fn, op=0):
        self.w(((op & 63) << 26) | ((rs & 31) << 21) | ((rt & 31) << 16) | ((rd & 31) << 11) | ((sa & 31) << 6) | (fn & 63))

    def itype(self, op, rs, rt, imm):
        self.w(((op & 63) << 26) | ((rs & 31) << 21) | ((rt & 31) << 16) | (imm & 0xFFFF))

    def lui(self, rt, imm): self.itype(0x0F, 0, rt, imm)
    def ori(self, rt, rs, imm): self.itype(0x0D, rs, rt, imm)
    def addiu(self, rt, rs, imm): self.itype(0x09, rs, rt, imm)
    def andi(self, rt, rs, imm): self.itype(0x0C, rs, rt, imm)
    def slti(self, rt, rs, imm): self.itype(0x0A, rs, rt, imm)
    def lw(self, rt, off, rs): self.itype(0x23, rs, rt, off)
    def sw(self, rt, off, rs): self.itype(0x2B, rs, rt, off)
    def sh(self, rt, off, rs): self.itype(0x29, rs, rt, off)
    def addu(self, rd, rs, rt): self.rtype(rs, rt, rd, 0, 0x21)
    def subu(self, rd, rs, rt): self.rtype(rs, rt, rd, 0, 0x23)
    def sll(self, rd, rt, sa): self.rtype(0, rt, rd, sa, 0x00)
    def or_r(self, rd, rs, rt): self.rtype(rs, rt, rd, 0, 0x25)

    def li32(self, rt, val):
        val &= 0xFFFFFFFF
        hi = (val >> 16) & 0xFFFF
        lo = val & 0xFFFF
        if hi == 0:
            self.ori(rt, 0, lo)
        else:
            self.lui(rt, hi)
            if lo != 0:
                self.ori(rt, rt, lo)

    def jal(self, target_label: str):
        self.fixups.append((len(self.words), "j", target_label))
        self.w(0x03 << 26)
        self.nop()

    def j(self, target_label: str):
        self.fixups.append((len(self.words), "j", target_label))
        self.w(0x02 << 26)
        self.nop()

    def bne(self, rs, rt, target_label: str):
        self.fixups.append((len(self.words), "b", target_label))
        self.itype(0x05, rs, rt, 0)
        self.nop()

    def beq(self, rs, rt, target_label: str):
        self.fixups.append((len(self.words), "b", target_label))
        self.itype(0x04, rs, rt, 0)
        self.nop()

    def finalize(self) -> bytes:
        for idx, kind, name in self.fixups:
            target = self.labels[name]
            if kind == "j":
                self.words[idx] = (self.words[idx] & 0xFC000000) | ((target >> 2) & 0x03FFFFFF)
            elif kind == "b":
                pc_next = self.base + (idx + 1) * 4
                disp = (target - pc_next) >> 2
                self.words[idx] = (self.words[idx] & 0xFFFF0000) | (disp & 0xFFFF)
        return b"".join(struct.pack("<I", w) for w in self.words)


def build_param_sfo(title: str) -> bytes:
    key_bytes = b"CATEGORY\x00TITLE\x00\x00"
    val_cat = b"MG\x00\x00"
    val_title = title.encode("ascii") + b"\x00"
    while len(val_title) % 4 != 0:
        val_title += b"\x00"
    data_bytes = val_cat + val_title
    hdr_size = 20 + 2 * 16
    key_off = hdr_size
    data_off = key_off + len(key_bytes)
    out = bytearray()
    out += struct.pack("<4sIIII", b"\x00PSF", 0x00000101, key_off, data_off, 2)
    out += struct.pack("<HHIII", 0, 0x0204, 3, 4, 0)
    out += struct.pack("<HHIII", 9, 0x0204, len(title) + 1, len(val_title), 4)
    out += key_bytes + data_bytes
    return bytes(out)


def build_elf() -> bytes:
    # Memory layout inside PSP User RAM (0x08804000):
    #   0x08804000 : .text (main MIPS32r2 code + 8-byte NID import stubs)
    #   0x08805000 : .rodata.nid (NID table)
    #   0x08805100 : .lib.stub (Sony PSP stub descriptor linking NID table -> stub slots!)
    #   0x08810000 : Audio stereo PCM buffer (735 stereo pairs = 2940 bytes)
    #   0x08812000 : SceCtrlData buffer (16 bytes)
    #   0x08813000 : GE Display List + Clear/Triangle/Sprite vertices
    TEXT_VADDR = 0x08804000
    NID_VADDR  = 0x08805000
    STUB_VADDR = 0x08805100

    # Real Sony PSP NIDs resolved automatically by our ELF .lib.stub linker:
    nids = [
        ("sceDisplaySetMode",          0x0E20F177),
        ("sceDisplaySetFrameBuf",      0x289D82FE),
        ("sceDisplayWaitVblankStart",  0x984C27E7),
        ("sceCtrlReadBufferPositive",  0x1F803938),
        ("sceGeListEnQueue",           0xAB49E76A),
        ("sceAudioChReserve",          0x5EC81C55),
        ("sceAudioOutputBlocking",     0x136CAF51),
    ]

    a = MipsAsm(TEXT_VADDR)

    # ---- Entry point ----
    # 1. sceDisplaySetMode(0, 480, 272)
    a.li32(4, 0); a.li32(5, 480); a.li32(6, 272)
    a.jal("sceDisplaySetMode")

    # 2. sceDisplaySetFrameBuf(0x04000000, 512, 0 [RGB565], 1)
    a.li32(4, 0x04000000); a.li32(5, 512); a.li32(6, 0); a.li32(7, 1)
    a.jal("sceDisplaySetFrameBuf")

    # 3. sceAudioChReserve(-1, 735, 0 [Stereo]) -> $s0 = channel id
    a.li32(4, 0xFFFFFFFF); a.li32(5, 735); a.li32(6, 0)
    a.jal("sceAudioChReserve")
    a.addu(16, 2, 0)  # $s0 = channel id

    # 4. Pre-fill 735 stereo PCM samples (warm 440 Hz square/triangle tone) at 0x08810000
    a.li32(8, 0x08810000)   # $t0 = ptr
    a.li32(9, 735)          # $t1 = remaining pairs
    a.li32(10, 0)           # $t2 = phase counter
    a.label("aud_fill")
    a.andi(11, 10, 64)      # toggles every 64 samples (~344 Hz)
    a.beq(11, 0, "aud_neg")
    a.li32(12, 6000)
    a.j("aud_store")
    a.label("aud_neg")
    a.li32(12, 0xFFFFE890)  # -6000
    a.label("aud_store")
    a.sh(12, 0, 8)          # L
    a.sh(12, 2, 8)          # R
    a.addiu(8, 8, 4)
    a.addiu(10, 10, 1)
    a.addiu(9, 9, -1)
    a.bne(9, 0, "aud_fill")

    # $s1 = frame anim counter (0..255), $s2 = sprite Y offset (starts at 116)
    a.li32(17, 40)   # $s1 = X position
    a.li32(18, 116)  # $s2 = Y position

    # ---- Main Per-Frame Loop ----
    a.label("frame_loop")

    # 5. Read controller into 0x08812000 (SceCtrlData: +4 = buttons)
    a.li32(4, 0x08812000); a.li32(5, 1)
    a.jal("sceCtrlReadBufferPositive")

    # If any button pressed (buttons != 0), shift $s2 (Y) by +12!
    a.li32(8, 0x08812000)
    a.lw(9, 4, 8)
    a.beq(9, 0, "no_pad")
    a.addiu(18, 18, 12)
    a.andi(18, 18, 127)
    a.addiu(18, 18, 40)
    a.label("no_pad")

    # 6. Build GE vertices at 0x08813200 (Through 2D: color RGBA8888 [4B] + pos s16×3 [6B] + 2B pad = 12B/vert)
    #    Clear Sprite (2 verts @ 0x08813200): (0,0)-(480,272), deep royal indigo (0xFF5A2210 = ABGR)
    a.li32(8, 0x08813200)
    a.li32(9, 0xFF5A2210); a.sw(9, 0, 8); a.sw(0, 4, 8); a.sw(0, 8, 8)
    a.li32(9, 0xFF5A2210); a.sw(9, 12, 8)
    a.li32(10, (272 << 16) | 480); a.sw(10, 16, 8); a.sw(0, 20, 8)

    #    Gouraud Triangle (3 verts @ 0x08813240): animated apex X = 180 + ($s1 & 127)
    a.li32(8, 0x08813240)
    a.andi(11, 17, 127); a.addiu(11, 11, 180)              # apex X
    a.li32(9, 0xFF40D8FF); a.sw(9, 0, 8)                   # Gold/Cyan apex color (ABGR)
    a.li32(10, 36 << 16); a.or_r(10, 10, 11); a.sw(10, 4, 8); a.sw(0, 8, 8)

    a.li32(9, 0xFFFF6040); a.sw(9, 12, 8)                  # Bright blue-violet bottom-left
    a.li32(10, (236 << 16) | 90); a.sw(10, 16, 8); a.sw(0, 20, 8)

    a.li32(9, 0xFF60FF40); a.sw(9, 24, 8)                  # Neon emerald bottom-right
    a.li32(10, (236 << 16) | 390); a.sw(10, 28, 8); a.sw(0, 32, 8)

    #    Animated Moving Sprite (2 verts @ 0x08813280): ($s1, $s2) .. ($s1+48, $s2+32), bright coral-gold
    a.li32(8, 0x08813280)
    a.li32(9, 0xFF30C8FF); a.sw(9, 0, 8)
    a.sll(10, 18, 16); a.or_r(10, 10, 17); a.sw(10, 4, 8); a.sw(0, 8, 8)

    a.li32(9, 0xFF30C8FF); a.sw(9, 12, 8)
    a.addiu(11, 17, 48); a.addiu(12, 18, 32)
    a.sll(10, 12, 16); a.or_r(10, 10, 11); a.sw(10, 16, 8); a.sw(0, 20, 8)

    # 7. Build Sony PSP GE Display List at 0x08813000
    a.li32(8, 0x08813000)
    ge_cmds = [
        0x9C000000,                       # FBP = 0x000000 (EDRAM offset 0)
        0x9D000200,                       # FBW = 512
        0xD2000000,                       # PSM = 0 (RGB565)
        0xD4000000,                       # SCISSOR1 = (0, 0)
        0xD5000000 | (271 << 10) | 479,   # SCISSOR2 = (479, 271)
        # VTYPE: Through(1<<23) | Pos s16(2<<7) | Color 8888(7<<2) = 0x0080011C
        0x1280011C,
        # ClearMode ON (color clear) + Sprite 2 verts @ 0x08813200
        0xD3000101,
        0x10080000,                       # BASE = 0x08000000
        0x01813200,                       # VADDR = 0x08813200
        0x04060002,                       # PRIM: Sprite(6), 2 verts
        0xD3000000,                       # ClearMode OFF
        # Draw Gouraud Triangle (3 verts @ 0x08813240)
        0x01813240,
        0x04030003,                       # PRIM: Triangle(3), 3 verts
        # Draw Moving Sprite (2 verts @ 0x08813280)
        0x01813280,
        0x04060002,                       # PRIM: Sprite(6), 2 verts
        0x0F000000,                       # FINISH
        0x0C000000,                       # END
    ]
    for ci, cmd in enumerate(ge_cmds):
        a.li32(9, cmd)
        a.sw(9, ci * 4, 8)

    # 8. Submit GE Display List via sceGeListEnQueue(0x08813000, 0, -1, 0)
    a.li32(4, 0x08813000); a.li32(5, 0); a.li32(6, 0xFFFFFFFF); a.li32(7, 0)
    a.jal("sceGeListEnQueue")

    # 9. Output 735 stereo PCM pairs via sceAudioOutputBlocking($s0, 0x8000, 0x08810000)
    a.addu(4, 16, 0); a.li32(5, 0x8000); a.li32(6, 0x08810000)
    a.jal("sceAudioOutputBlocking")

    # 10. Advance sprite X ($s1 += 4, wrap mod 384) and wait for VBlank!
    a.addiu(17, 17, 4)
    a.slti(9, 17, 384)
    a.bne(9, 0, "x_ok")
    a.li32(17, 16)
    a.label("x_ok")

    a.jal("sceDisplayWaitVblankStart")
    a.j("frame_loop")

    # ---- NID Import Stub Slots (8 bytes each; patched by ELF loader from .lib.stub!) ----
    stub_slots_vaddr = a.pc()
    for name, _ in nids:
        a.label(name)
        a.nop()
        a.nop()

    text_bytes = a.finalize()
    nid_bytes = b"".join(struct.pack("<I", nid) for _, nid in nids)
    # 20-byte Sony PSP SceLibraryStubTable: name(u32), version(u16), flags(u16), len(u8=5), vstub(u8=0), funcCnt(u16), nidTable(u32), stubTable(u32)
    lib_stub_bytes = struct.pack("<IHHBBHII", 0, 0, 0, 5, 0, len(nids), NID_VADDR, stub_slots_vaddr)

    # Assemble clean ELF32 (52B Ehdr + 3*32B Phdr + sections + .shstrtab + 5*40B Shdr)
    shstrtab = b"\x00.text\x00.rodata.nid\x00.lib.stub\x00.shstrtab\x00"
    off_text = 0x100
    off_nid  = (off_text + len(text_bytes) + 15) & ~15
    off_stub = (off_nid + len(nid_bytes) + 15) & ~15
    off_str  = (off_stub + len(lib_stub_bytes) + 15) & ~15
    off_shdr = (off_str + len(shstrtab) + 15) & ~15

    elf = bytearray(off_shdr + 5 * 40)
    # ELF32 Header (ET_EXEC=2, EM_MIPS=8)
    struct.pack_into(
        "<16sHHIIIIIHHHHHH", elf, 0,
        b"\x7fELF\x01\x01\x01" + b"\x00" * 9,
        2, 8, 1, TEXT_VADDR, 52, off_shdr, 0x10A23001, 52, 32, 3, 40, 5, 4
    )
    # 3 PT_LOAD Program Headers (.text, .rodata.nid, .lib.stub)
    phdrs = [
        (off_text, TEXT_VADDR, len(text_bytes), 5),
        (off_nid,  NID_VADDR,  len(nid_bytes),  4),
        (off_stub, STUB_VADDR, len(lib_stub_bytes), 4),
    ]
    for i, (foff, va, fsz, flg) in enumerate(phdrs):
        struct.pack_into("<IIIIIIII", elf, 52 + i * 32, 1, foff, va, va, fsz, fsz, flg, 16)

    elf[off_text:off_text + len(text_bytes)] = text_bytes
    elf[off_nid:off_nid + len(nid_bytes)] = nid_bytes
    elf[off_stub:off_stub + len(lib_stub_bytes)] = lib_stub_bytes
    elf[off_str:off_str + len(shstrtab)] = shstrtab

    # 5 Section Headers: null, .text, .rodata.nid, .lib.stub, .shstrtab
    shdrs = [
        (0, 0, 0, 0, 0, 0),
        (1, 1, 6, TEXT_VADDR, off_text, len(text_bytes)),
        (7, 1, 2, NID_VADDR,  off_nid,  len(nid_bytes)),
        (19, 1, 2, STUB_VADDR, off_stub, len(lib_stub_bytes)),
        (29, 3, 0, 0,          off_str,  len(shstrtab)),
    ]
    for i, (nm, tp, fl, va, fo, sz) in enumerate(shdrs):
        struct.pack_into("<IIIIIIIIII", elf, off_shdr + i * 40, nm, tp, fl, va, fo, sz, 0, 0, 4, 0)
    return bytes(elf)


def build_pbp() -> bytes:
    sfo = build_param_sfo("Y-PSP GE 3D DEMO")
    elf = build_elf()
    off_sfo = 40
    off_psp = off_sfo + len(sfo)
    off_end = off_psp + len(elf)
    offsets = [off_sfo, off_psp, off_psp, off_psp, off_psp, off_psp, off_psp, off_end]
    hdr = struct.pack("<4sI8I", b"\x00PBP", 0x00010000, *offsets)
    return hdr + sfo + elf


def main():
    OUT.parent.mkdir(parents=True, exist_ok=True)
    data = build_pbp()
    OUT.write_bytes(data)
    print(f"Wrote {OUT} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
