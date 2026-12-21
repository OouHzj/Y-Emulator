# -*- coding: utf-8 -*-
"""gbademo.py —— 第 75 轮：GBA 核心的**自写夹具 ROM**（同时是首启内容）

为什么自己写：本机没有任何 GBA/GB ROM（全盘搜索 0 命中），也不能拿商业 ROM 当验收基准
（版权 + 结果不可预期）。自写 ROM 一份东西两用：既是"开机就有内容可跑"，又是指令级考卷。

★ 判定基准独立：ROM 只把**实测值**写进 IWRAM 结果表；**期望值由本脚本用 Python 现算**
  并写到 `hmds-demo.expect.txt` ⇒ 模拟器算错就判红，不会和模拟器一起错得自洽。

    结果表 @ 0x03000400：连续 (u32 tag, u32 value)，tag=0 结束
    计数器   @ 0x03000800：IRQ 处理程序累加的 VBlank 次数
    完成标记 @ 0x03000000：全部测试跑完后写 0x484D4453（"HMDS"）

    python tools/gbademo.py --check     # 交叉验证（用 tools/disasm.py 反汇编回来）+ 生成
    python tools/gbademo.py             # 只生成
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gbaasm import Asm, reg  # noqa: E402

BASE = 0x08000000
TABLE = 0x03000400
IRQCTR = 0x03000800
DONE_MARK = 0x03000000
DONE_VALUE = 0x484D4453
IO = 0x04000000
IO_IRQ = IO + 0x200          # IE@+0, IF@+2
IO_TM3 = IO + 0x100          # TM3CNT_L@+0xC, TM3CNT_H@+0xE
IO_DMA0 = IO + 0xB0          # SAD@0 DAD@4 CNT@8 CTL@0xA
IO_DMA3 = IO + 0xD4
PALETTE = 0x05000000
VRAM = 0x06000000
DMA_SRC = BASE + 0x3000      # ROM 里的 DMA 源数据
# ---- 第 78 轮：DMA Sound（FIFO A）----
PCM_BYTES = [0x20, 0x21, 0x22, 0x23, 0x7F, 0x7E, 0x80, 0x81, 0x01, 0x02, 0x03, 0x04, 0xFF, 0xFE, 0xFD, 0xFC]
PCM_SRC = DMA_SRC + 16       # PCM 表紧跟在 DMA 源后面
TM0_PERIOD = 4096            # 定时器0 周期（CPU 周期）⇒ 每个 FIFO 字节保持 4096/512 = 8 个输出样本
HOLD = TM0_PERIOD // 512
FIFO_SCALE_FULL = 256        # ★ 本核心的幅度约定（100% 档）；硬件只规定 A 音量位是 50%/100%
POOL_BASE = BASE + 0x6000    # 字面量池固定地址（li() 走 r10 相对，池须完整落在 [POOL_BASE, +4KB) 内；
                             # ★ 第 80 轮从 0x4000 后移 —— T23/T24 加入后代码+数据表已涨过 16KB，
                             #   池再放 0x4000 会被代码顶掉 ⇒ li() 读到代码字节当常数，全盘跑飞）

EXPECT = {}                  # tag(int) -> 期望值
PIXES = []                   # (x, y, 期望 RGB565) —— 由本脚本按"想要的画面"独立算，不照抄渲染器
PIXES2 = []                  # ★ 第 80 轮：相位 2（OBJ 一维映射画面）的像素探针
FXPTS = []                   # 第 77 轮新增的探针坐标（要单独断言"没被 R76 的精灵压住"）

OAM = 0x07000000
OBJTILE = VRAM + 0x10000     # 二维映射下 OBJ 字符区起点
CTR_T = 0x03000900           # 定时器 IRQ 计数
CTR_D = 0x03000904           # DMA0 IRQ 计数
CTR_K = 0x03000908           # 按键 IRQ 计数
# ★ 第 80 轮：备份介质三模式 + 相位 2（OBJ 一维映射）
MODEADDR = 0x03000008        # 自检器 --gba-savmode 写入的邮箱：0=SRAM / 1=FLASH / 2=EEPROM
DONE2_MARK = 0x03000004      # 相位 2 标记地址（IRQ 摆好 1D 场景后写）
DONE2_VALUE = 0x484D4452      # "RDMH"
P2CTR = 0x0300000C           # 相位 2 专属 VBlank 计数（主标记写过后才开始累加）
EEBUF = 0x03000A00           # EEPROM 读回 68 半字缓冲
EEBUF2 = 0x03000B00          # EEPROM 写流 81 半字缓冲（运行期构造：计数器值每轮不同）
FLB_BASE = 0x0E000000        # FLASH 命令窗口
MODE = 'sram'                # 期望表生成模式（--mode）：sram / flash64 / flash128 / eeprom64k
# 器件 ID（GBATEK「Flash ROM」Device Types 表，MSB=器件 LSB=厂商）：
#   64K ⇒ Panasonic 1B32h（man=32 dev=1B）；128K ⇒ Sanyo 1362h（man=62 dev=13）
FL_MAN = {'flash64': 0x32, 'flash128': 0x62}
FL_DEV = {'flash64': 0x1B, 'flash128': 0x13}

# IE/IF 位号（五源一致：libgba gba_interrupt.h / 原版 Tonc / GBATEK / gcc-gba 头 / gbadev 镜像）
IE_VBLANK, IE_HBLANK, IE_VCOUNT = 0, 1, 2
IE_TIMER0, IE_TIMER3, IE_SERIAL, IE_DMA0, IE_KEY = 3, 6, 7, 8, 12

# ★ 第 102 轮订正：GBA 硬件调色板/直接色 = **bit0-4=R、bit5-9=G、bit10-14=B**（tonc：RGB(r,g,b)=
#   r|g<<5|b<<10）。R95 曾按 BGR555 信念写 555 字面量 ⇒ 与真机（及 R102 订正后的核心）R/B 颠倒；
#   本表全部字面量按「外场互换」机械翻转（显示语义与 R95 版逐像素一致）。
def _to565(c555):
    r = c555 & 31; g = (c555 >> 5) & 31; b = (c555 >> 10) & 31
    g6 = (g << 1) | (g >> 4)
    return (r << 11) | (g6 << 5) | b

PAL  = {0: 0x0000, 1: 0x001F, 2: 0x03E0, 3: 0x7C00, 4: 0x7FFF}   # BG 调色板（前 5 色，555 真值：1=红 3=蓝）
OPAL = {0: 0x0000, 1: 0x03FF, 2: 0x7FFF, 3: 0x7C1F, 4: 0x2210}  # OBJ 调色板（555 真值）：与 BG **全部不同**
# 期望模型（bg_color/scene_pixel/scene_pixel_fx/mix565）在 **565 屏幕色域**运算 ⇒ 经此视图取色
PALV  = {k: _to565(v) for k, v in PAL.items()}
OPALV = {k: _to565(v) for k, v in OPAL.items()}
# BG 图案：setup_gfx 的 tile0/tile1 每行一个纯色（4bpp，一行 = 4 字节 = 1 个字）
BG_T0 = [1, 3, 1, 3, 3, 1, 3, 1]        # tile #0 的 8 行颜色索引
BG_T1 = [2, 3, 3, 2, 2, 3, 3, 2]        # tile #1 的 8 行颜色索引
# OBJ 字符块（块号 → 该块 8 行共用的那个字）。4bpp 打包：低 nibble = 偶数列，高 nibble = 奇数列，
# 所以「左 4 列有色 / 右 4 列透明」= 0x00001111，反过来 = 0x11110000（不是 0x0505 那类 2bpp 写法）。
# ★ 第 80 轮：块 40/41 = 2D 矩阵下 obj5(tile 8,16x16) 第二行的块（8+32=40、9+32=41）。
#   故意给与块 10/11 **不同**的颜色 —— 2D/1D 两种布局必须读出不同画面，探针才有一刀判伪的能力
#   （上一版两侧同色 ⇒ 布局写错也不会打红，正是 R76 夹具自证的根）。
OBJ_BLOCKS = [(0, 0x11111111), (1, 0x22222222), (2, 0x33333333), (3, 0x44444444),
              (4, 0x00001111), (5, 0x11110000),
              (8, 0x11111111), (9, 0x22222222), (10, 0x33333333), (11, 0x44444444),
              (40, 0x11111111), (41, 0x22222222)]
OBJ_WORD = dict(OBJ_BLOCKS)
# (shape, size) → (宽, 高)。shape 0 正方 / 1 横 / 2 竖 / 3 禁用（宽 0 ⇒ 不画）。
OBJ_HW = {(0, 0): (8, 8),   (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64),
          (1, 0): (16, 8),  (1, 1): (32, 8),  (1, 2): (32, 16), (1, 3): (64, 32),
          (2, 0): (8, 16),  (2, 1): (8, 32),  (2, 2): (16, 32), (2, 3): (32, 64),
          (3, 0): (0, 0),   (3, 1): (0, 0),   (3, 2): (0, 0),   (3, 3): (0, 0)}
BG_PRIO = 3                                       # setup_gfx 里 BG0CNT 的优先级
# ★ 第 80 轮：相位 2 的追加精灵（IRQ 在 VBlank 里摆上；1D 场景模型与 main() 出包关口都用）
OBJ13 = dict(oi=13, x=100, y=130, tile=2, prio=0, size=1, shape=0,
             flipH=False, flipV=False, disable=False, mode=0)
SCENE = []                                        # 场景清单：既生成 OAM，也用来复核手写的像素期望


def obj_block(word, c):
    """块字 word 的第 c 列（0..7）颜色索引：字节号 = c>>1，偶列取低 nibble、奇列取高 nibble"""
    b = (word >> ((c >> 1) * 8)) & 0xFF
    return (b >> ((c & 1) * 4)) & 0xF


def bg_color(x, y):
    """BG0 在 (x,y) 的颜色：地图 = 每列瓦片号 (x//8)&1（setup_gfx 的线性交替写法）"""
    t = ((x >> 3) & 1)
    return PALV[(BG_T1 if t else BG_T0)[y & 7]]


def scene_pixel(x, y, map1d=False, extra=()):
    """按**场景清单**合成 (x,y) 的期望颜色（我想要的画面，独立于模拟器的字节算法）：
       同优先级时 BG 盖 OBJ；OBJ 之间先比优先级、再比 OAM 下标（下标小者在上）。
       ★ 第 80 轮：取块号按 GBATEK「OBJ Tile Mapping」—— 2D = 32 列矩阵（第二行 +32 号），
       1D = 行距 blocksW 号（4bpp）。extra = 相位 2 追加的精灵（obj13，1D 场景专属）。"""
    best = None
    for o in list(SCENE) + list(extra):
        if o['disable'] or o['mode'] != 0:
            continue        # mode 1（半透明）与 2（OBJ 窗口）由 scene_pixel_fx / 核心单独建模
        w, h = OBJ_HW[(o['shape'], o['size'])]
        if not (o['x'] <= x < o['x'] + w and o['y'] <= y < o['y'] + h):
            continue
        col, row = x - o['x'], y - o['y']
        if o['flipH']:
            col = w - 1 - col
        if o['flipV']:
            row = h - 1 - row
        num = (row // 8) * ((w // 8) if map1d else 32) + (col // 8)
        idx = obj_block(OBJ_WORD.get(o['tile'] + num, 0), col % 8)
        if idx == 0:
            continue                              # 色 0 = 透明
        if best is None or (o['prio'], o['oi']) < best[0]:
            best = ((o['prio'], o['oi']), OPALV[idx])
    if best is not None and best[0][0] < BG_PRIO:
        return best[1]
    return bg_color(x, y)


def probe(x, y, c):
    PIXES.append((x, y, c & 0xFFFF))


# ============================ 第 77 轮：窗口 / 马赛克 / 混合 ============================
def mix565(a, b, eva, evb):
    """GBATEK：I = MIN(31, I1st*EVA + I2nd*EVB)；系数 0..16 = 0/16..16/16，**17..31 一律按 16/16**"""
    eva, evb = min(eva, 16), min(evb, 16)
    r = (((a >> 11) & 31) * eva + ((b >> 11) & 31) * evb) >> 4
    g = (((a >> 5) & 63) * eva + ((b >> 5) & 63) * evb) >> 4
    bl = ((a & 31) * eva + (b & 31) * evb) >> 4
    return ((min(r, 31) & 31) << 11) | ((min(g, 63) & 63) << 5) | (min(bl, 31) & 31)


BG1_PAL = {6: 0x2084, 5: 0x001F}          # BG1 棋盘两色（555 真值；与 BG0 的 4 色、OBJ 的 4 色全部不同）
WIN0 = (160, 200, 20, 100)                # X1, X2, Y1, Y2（半开区间；X2/Y2 是"最右/最下 +1"）
MOS = 4                                   # MOSAIC 写 3 ⇒ 尺寸 = 3+1 = 4
BLD = dict(mode=1, first=0x02, second=0x100, eva=8, evb=8)     # 1st=BG1，2nd=BG0；**不含 OBJ**
SEMI_OBJ = (220, 140, 8)                  # 半透明精灵 obj12：x, y, 边长


def in_win0(x, y):
    x1, x2, y1, y2 = WIN0
    return x1 <= x < x2 and y1 <= y < y2


def bg1_index(x, y):
    """BG1 瓦片 #0 = 4bpp 棋盘：(col&1)^(row&1)==0 ⇒ 色 6，否则色 5；开马赛克后按**屏幕** 4x4 分块取样"""
    sx, sy = x - (x % MOS), y - (y % MOS)
    return 6 if (((sx & 1) ^ (sy & 1)) == 0) else 5


def scene_pixel_fx(x, y):
    """第 77 轮那 7 个探针点的期望：只涉及 BG0 / BG1(马赛克) / obj12 / 窗口，**不与 R76 的精灵重叠**"""
    bd = bg_color(x, y)
    ox, oy, osz = SEMI_OBJ
    if ox <= x < ox + osz and oy <= y < oy + osz:
        # 半透明 OBJ：恒作 1st target、恒用 alpha（GBATEK 明写"regardless of BLDCNT bit 4 / bit 6-7"）
        return mix565(OPALV[4], bd, BLD['eva'], BLD['evb'])
    if in_win0(x, y):
        return mix565(_to565(BG1_PAL[bg1_index(x, y)]), bd, BLD['eva'], BLD['evb'])
    return bd                                # 窗口外：WINOUT 关掉了 BG1 与特效


def probe_fx(x, y, c):
    PIXES.append((x, y, c & 0xFFFF))
    FXPTS.append((x, y))


def T(s):
    assert len(s) == 4
    return (ord(s[0]) << 24) | (ord(s[1]) << 16) | (ord(s[2]) << 8) | ord(s[3])


def want(tag, v):
    EXPECT[T(tag)] = v & 0xFFFFFFFF


def PUT(a, tag, vreg):
    """把 (tag, vreg 的当前值) 追加进结果表；r4 = 表指针（自增）"""
    # ★ 用 r11/r12 做暂存：r0-r9 都可能正装着被测结果，用 r0 会把值冲掉（实测过：交回的是标签本身）
    a.li('r11', T(tag))
    a.mov('r12', vreg)
    a.str('r11', 'r4', 4, pre=False)             # 后变址：写在 r4 处再自增（前变址会跳过第一个槽）
    a.str('r12', 'r4', 4, pre=False)


def flags_of(a, tag_n=None, tag_z=None, tag_c=None, tag_v=None):
    """MRS CPSR 后按需把 N/Z/C/V 单 bit 存进结果表"""
    for name, bit in ((tag_n, 31), (tag_z, 30), (tag_c, 29), (tag_v, 28)):
        if not name:
            continue
        a.mrs('r3')
        a.andr('r3', 'r3', 1 << bit)
        a.mov('r3', ('LSR', 'r3', bit))
        PUT(a, name, 'r3')


# ============================================================================
def build():
    a = Asm(BASE)
    a.set_pool_base(POOL_BASE)

    # ---------------- 卡带头（GBATEK：000h 入口 B / 004h-09Fh logo / 0A0h 标题 / 0ACh 游戏码）
    a.b('start')
    logo = (b'HMDS-DEMO-SELF-ASSEMBLED-NO-NINTENDO-LOGO-' + bytes(range(0x20, 0x100)))[:156]
    assert len(logo) == 156, len(logo)
    a.bytes_(logo, 'logo 占位（真机 BIOS 校验；HLE 不校验）')
    a.bytes_(b'HMDSDEMOGBA\0', '游戏标题（12B）')
    a.bytes_(b'HMGB', '游戏码')
    a.halfword(0x0096)                       # 0xB0 = 固定 96h，0xB1 = 头校验和（main() 里回填）
    a.halfword(0)                            # 0xB2 厂商码
    a.word(0)                                # 0xB4 机型/载体类型/容量
    a.bytes_(b'\0' * 8, '0xB8 保留')
    # ★ 头必须正好 192 字节：差 2 字节就会让代码起始丢掉 4 字节对齐 ⇒ ARM 取到垃圾指令
    assert a.size() == 0xC0, '卡带头 = %d 字节，必须 0xC0' % a.size()
    a.pad_to(DMA_SRC, 'pad 到 DMA 源')
    a.bytes_(struct.pack('<8H', 0x1122, 0x2233, 0x3344, 0x4455, 0x5566, 0x6677, 0x7788, 0x8899), 'DMA 源')
    # 第 78 轮：DMA Sound 的 PCM 表（16 字节，故意含 0x7F/0x80 两个极值 ⇒ 一次测出"有符号 8 位"）
    a.bytes_(bytes(PCM_BYTES), 'PCM 表（FIFO A）')
    assert a.size() == 0x3020, 'DMA 源(16)+PCM 表(16) 之后应落在 0x3020，实为 0x%X' % a.size()

    # ---------------- 入口 ----------------
    a.lab('start')
    a.init_pool_base(0x08000000, 0x00006000)   # r10 = 字面量池基址（必须先于任何 li；与 POOL_BASE 同步）
    a.li('r0', 0x03007FA0)
    a.mov('sp', 'r0')
    a.li('r4', TABLE)                          # r4 = 结果表写指针
    a.li('r9', 0x3FF)                            # r9 = 常用掩码（0x3FF 不能作数据处理立即数）

    # ---- T1 ADDS：有符号溢出 ⇒ V=1，结果 0x80000000 ----
    a.mvn('r1', 0)                             # 0xFFFFFFFF
    a.mov('r1', ('LSR', 'r1', 1))              # 0x7FFFFFFF
    a.add('r0', 'r1', 1, s=True)
    want('V1AL', 0x80000000)
    PUT(a, 'V1AL', 'r0')
    flags_of(a, tag_v='V1FL')
    want('V1FL', 1)

    # ---- T2 ADDS：无符号进位 ⇒ C=1 Z=1 ----
    a.mov('r1', 0)
    a.mvn('r1', 0)                             # 0xFFFFFFFF
    a.add('r0', 'r1', 1, s=True)
    want('V2AL', 0)
    PUT(a, 'V2AL', 'r0')
    flags_of(a, tag_c='C2FL', tag_z='Z2FL')
    want('C2FL', 1); want('Z2FL', 1)

    # ---- T3 SUBS：借位 ⇒ C=0 ----
    a.mov('r0', 0)
    a.mov('r1', 1)
    a.sub('r2', 'r0', 'r1', s=True)
    want('V3AL', 0xFFFFFFFF)
    PUT(a, 'V3AL', 'r2')
    flags_of(a, tag_c='C3FL')
    want('C3FL', 0)

    # ---- T4 移位立即数 / MVN ----
    a.mov('r0', 0x00F00000)
    want('M4AA', 0x00F00000); PUT(a, 'M4AA', 'r0')
    a.mvn('r1', 0)
    want('M4AB', 0xFFFFFFFF); PUT(a, 'M4AB', 'r1')
    a.mov('r2', 0x1234)
    a.mov('r2', ('LSL', 'r2', 8))
    want('M4AC', 0x00123400); PUT(a, 'M4AC', 'r2')

    # ---- T5 MUL / MLA ----
    a.mov('r0', 0x1234)
    a.mov('r1', 0x5678)
    a.mul('r2', 'r0', 'r1')
    want('K5AA', 0x1234 * 0x5678); PUT(a, 'K5AA', 'r2')
    a.mov('r3', 100)
    a.mla('r2', 'r0', 'r1', 'r3')
    want('K5AB', 0x1234 * 0x5678 + 100); PUT(a, 'K5AB', 'r2')

    # ---- T6 SMULL / UMULL（负数与无符号的区别）----
    a.li('r0', 0xFFFFFFFF)                     # -1
    a.mov('r1', 2)
    a.mov('r2', 0); a.mov('r3', 0)
    a.smull('r2', 'r3', 'r0', 'r1')
    want('T6LO', (-1 * 2) & 0xFFFFFFFF); PUT(a, 'T6LO', 'r2')
    want('T6HI', 0xFFFFFFFF); PUT(a, 'T6HI', 'r3')
    a.mov('r2', 0); a.mov('r3', 0)
    a.umull('r2', 'r3', 'r0', 'r1')
    want('T7LO', (0xFFFFFFFF * 2) & 0xFFFFFFFF); PUT(a, 'T7LO', 'r2')
    want('T7HI', 1); PUT(a, 'T7HI', 'r3')            # 0xFFFFFFFF*2 = 0x1FFFFFFFE ⇒ 高位 = 1

    # ---- T7 加载/存储宽度 + 符号扩展 ----
    a.li('r5', 0x02000000)                     # r5 = EWRAM 基址（后面所有访存测试都用它）
    a.li('r0', 0xDEADBEEF)
    a.str('r0', 'r5', 0x10)
    a.ldr('r1', 'r5', 0x10)
    want('W8WW', 0xDEADBEEF); PUT(a, 'W8WW', 'r1')
    a.mov('r0', 0x1234)
    a.strh('r0', 'r5', 0x20)
    a.ldrh('r1', 'r5', 0x20)
    want('H8HH', 0x1234); PUT(a, 'H8HH', 'r1')
    a.mov('r0', 0x80)
    a.strb('r0', 'r5', 0x24)
    a.ldrb('r1', 'r5', 0x24)
    want('T8UB', 0x80); PUT(a, 'T8UB', 'r1')
    a.ldrsb('r1', 'r5', 0x24)
    want('T8SB', 0xFFFFFF80); PUT(a, 'T8SB', 'r1')
    a.mov('r0', 0xFF00)
    a.strh('r0', 'r5', 0x28)
    a.ldrsh('r1', 'r5', 0x28)
    want('T8SH', 0xFFFFFF00); PUT(a, 'T8SH', 'r1')   # (s16)0xFF00 = -256 ⇒ 符号扩展是 0xFFFFFF00

    # ---- T8 后变址 + 负偏移 ----
    a.li('r5', 0x02000000)
    a.add('r5', 'r5', 0x10)
    a.mov('r0', 0)
    a.ldr('r1', 'r5', 0x10, pre=False)         # r1 = [0x02000010] = 0xDEADBEEF, r5 += 0x10
    want('P9ST', 0xDEADBEEF); PUT(a, 'P9ST', 'r1')
    want('T9RB', 0x02000020); PUT(a, 'T9RB', 'r5')
    a.ldr('r1', 'r5', -0x10)                   # 负偏移 ⇒ 回到 0x02000010
    want('N9EG', 0xDEADBEEF); PUT(a, 'N9EG', 'r1')

    # ---- T9 LDMIA / PUSH+POP ----
    a.li('r5', 0x02000000)
    a.add('r5', 'r5', 0x40)
    a.mov('r0', 0x111); a.mov('r1', 0x222); a.mov('r2', 0x333)
    a.stmia('r5', ['r0', 'r1', 'r2'], w=True)
    a.li('r5', 0x02000040)
    a.mov('r0', 0); a.mov('r1', 0); a.mov('r2', 0)
    a.ldmia('r5', ['r0', 'r1', 'r2'], w=False)
    want('A9A1', 0x111); PUT(a, 'A9A1', 'r0')
    want('A9A2', 0x222); PUT(a, 'A9A2', 'r1')
    want('A9A3', 0x333); PUT(a, 'A9A3', 'r2')
    a.li('r8', 0xA5A5)
    a.push(['r8'])
    a.mov('r8', 0)
    a.pop(['r8'])
    want('TBPP', 0xA5A5); PUT(a, 'TBPP', 'r8')

    # ---- T10 条件执行 ----
    a.mov('r0', 5)
    a.cmp('r0', 5)
    a.mov('r1', 0x77, cond='EQ')
    a.mov('r1', 0x99, cond='NE')
    want('C1EQ', 0x77); PUT(a, 'C1EQ', 'r1')
    a.cmp('r0', 6)
    a.mov('r2', 0xAA, cond='LT')
    a.mov('r2', 0xBB, cond='GE')
    want('C2LT', 0xAA); PUT(a, 'C2LT', 'r2')

    # ---- T11 SWI Div / Sqrt ----
    a.mov('r0', 100); a.mov('r1', 7)
    a.swi(0x05)
    want('TDIV', 14); PUT(a, 'TDIV', 'r0')
    want('TMOD', 2); PUT(a, 'TMOD', 'r1')
    want('TABS', 14); PUT(a, 'TABS', 'r2')
    a.li('r0', 0xFFFFFF9C)                     # -100（旧写法 SUB r0,r0,r0 会把 r0 变成 0）
    a.mov('r1', 7)
    a.swi(0x05)
    want('TNDV', -100 // 7 if (-100) % 7 == 0 else -(100 // 7)); PUT(a, 'TNDV', 'r0')
    want('TNMD', -(100 % 7)); PUT(a, 'TNMD', 'r1')
    want('TNAB', 14); PUT(a, 'TNAB', 'r2')
    a.mov('r0', 0x1000)
    a.swi(0x07)
    want('TSQR', 0x40); PUT(a, 'TSQR', 'r0')           # sqrt(0x1000) = 64

    # ---- T12 SWI CpuSet（拷贝模式：ROM 常量 → EWRAM，16 个半字）----
    a.li('r0', DMA_SRC)
    a.li('r1', 0x02000100)
    a.mov('r2', 8)                                 # 8 个半字（源只有 8 个），16 位，拷贝模式
    a.swi(0x0A)
    a.li('r3', 0x02000100)
    a.ldrh('r3', 'r3', 0)
    want('TCPY', 0x1122); PUT(a, 'TCPY', 'r3')
    a.li('r3', 0x02000106)
    a.ldrh('r3', 'r3', 0)
    want('TCP2', 0x4455); PUT(a, 'TCP2', 'r3')
    a.li('r3', 0x0200010E)                         # 第 8 个半字（偏移 0x0E）
    a.ldrh('r3', 'r3', 0)
    want('TCP3', 0x8899); PUT(a, 'TCP3', 'r3')

    # ---- T13 DMA0：ROM → EWRAM 8 个半字 ----
    a.li('r2', IO_DMA0)
    a.li('r0', DMA_SRC)
    a.li('r1', 0x02000200)
    a.str('r0', 'r2', 0)                       # SAD
    a.str('r1', 'r2', 4)                       # DAD
    a.mov('r0', 8)
    a.strh('r0', 'r2', 8)                          # DMA0CNT_L = 8 单元（★ 必须 16 位写；32 位写会被折到 0xB8）
    a.mov('r0', 0x8000)                            # 源/目的增量、立即启动、非重复
    a.strh('r0', 'r2', 0xA)                        # DMA0CNT_H = 使能
    a.li('r0', 0x02000200)
    a.ldrh('r0', 'r0', 0)
    want('TDM0', 0x1122); PUT(a, 'TDM0', 'r0')
    a.li('r0', 0x02000206)
    a.ldrh('r0', 'r0', 0)
    want('TDM3', 0x4455); PUT(a, 'TDM3', 'r0')
    a.li('r2', IO_DMA0)
    a.ldr('r0', 'r2', 0xA)
    a.andr('r0', 'r0', 0x8000)
    want('D0OF', 0); PUT(a, 'D0OF', 'r0')     # 非重复 ⇒ 传完自动清使能

    # ---- T14 DMA3：32 位 + 目的固定（4 个字都写同一地址 ⇒ 末次写的胜出）----
    a.li('r1', 0x02000300)
    a.mov('r0', 0x111); a.str('r0', 'r1', 0)
    a.mov('r0', 0x222); a.str('r0', 'r1', 4)
    a.mov('r0', 0x333); a.str('r0', 'r1', 8)
    a.mov('r0', 0x444); a.str('r0', 'r1', 12)
    a.li('r2', IO_DMA3)
    a.li('r0', 0x02000300)
    a.li('r1', 0x02000400)
    a.str('r0', 'r2', 0)
    a.str('r1', 'r2', 4)
    a.mov('r0', 4)
    a.strh('r0', 'r2', 8)                          # DMA3CNT_L = 4 字
    a.li('r0', (1 << 10) | (2 << 5) | 0x8000)      # 32 位、目的固定、立即启动
    a.strh('r0', 'r2', 0xA)                        # DMA3CNT_H
    a.li('r1', 0x02000400)
    a.ldr('r0', 'r1', 0)
    want('D3FX', 0x444); PUT(a, 'D3FX', 'r0')

    # ---- T15 定时器溢出把 IF 拉起来（位号口径未定 ⇒ 只断言"非零"）----
    a.li('r2', IO_IRQ)
    a.mov('r0', 0x3FFF)
    a.strh('r0', 'r2', 2)                      # IF：写 1 清除 ⇒ 全清
    a.li('r3', IO_TM3)
    a.mov('r0', 0xFFFF)
    a.strh('r0', 'r3', 0xC)                    # TM3CNT_L = 重载值
    a.mov('r0', 0xC0)                          # TM3CNT_H = START(bit7) | IRQ(bit6)，分频 0 = F/1
    a.strh('r0', 'r3', 0xE)
    a.li('r2', IO_IRQ)
    a.mov('r1', 0)
    a.lab('tw_loop')
    a.ldrh('r0', 'r2', 2)
    a.cmp('r0', 0)
    a.b('tw_done', cond='NE')
    a.add('r1', 'r1', 1)
    a.cmp('r1', 1000)
    a.b('tw_loop', cond='LT')
    a.b('fail')
    a.lab('tw_done')
    a.li('r3', IO_TM3)
    a.mov('r0', 0)
    a.strh('r0', 'r3', 0xE)                    # 关定时器
    a.mov('r0', 1)
    want('TFIR', 1)
    PUT(a, 'TFIR', 'r0')

    # ---- T16 VBlank IRQ 端到端（bit0 两版口径一致）----
    a.li('r2', IO_IRQ)
    a.mov('r0', 0x3FFF)
    a.strh('r0', 'r2', 2)                      # 清 IF
    a.mov('r0', 1)
    a.strh('r0', 'r2', 0)                      # IE = bit0（VBlank）
    a.li('r1', IO + 0x04)
    a.mov('r0', 0x0008)                        # DISPSTAT bit3 = VBlank IRQ 使能
    a.strh('r0', 'r1', 0)
    a.li('r1', IRQCTR)
    a.mov('r0', 0)
    a.str('r0', 'r1', 0)                       # 计数器清零
    # 向量区（HLE 约定：0x0000-0x3FFF 是可写 RAM）。
    # ★ 不能用 "B handler"：向量在 0x18 而代码在 0x0800xxxx，B 的偏移只有 24 位（±32MB 且被截断）⇒
    #   实测跳到 0x00003630 一路执行空 RAM。GBA 的正规做法是绝对跳转桩：
    #     0x18: LDR PC,[PC,#0x18]   （PC 相对基准 = 本指令 + 8 ⇒ 取 0x38 处的字）
    #     0x38: .word handler
    a.li('r1', 0x00000018)
    a.li('r2', 0xE59FF018)
    a.str('r2', 'r1', 0)
    a.li('r3', lambda s: s['irq_handler'])
    a.str('r3', 'r1', 0x20)
    a.mov('r0', 0)
    a.msr('cpsr_c', 0)                         # 开 IRQ（清 I/F）
    a.li('r6', IRQCTR)
    a.lab('iw_loop')
    a.ldr('r0', 'r6', 0)
    a.cmp('r0', 3)
    a.b('iw_done', cond='GE')
    a.b('iw_loop')
    a.lab('iw_done')
    want('IRQ3', 3)
    PUT(a, 'IRQ3', 'r0')

    # ---- T17 KEYINPUT 空闲 = 0x3FF ----
    a.li('r2', IO + 0x130)
    a.ldrh('r0', 'r2', 0)
    a.andr('r0', 'r0', 'r9')
    want('TKEY', 0x3FF); PUT(a, 'TKEY', 'r0')

    # ---- T18 VCOUNT 单调（读两次，第二次 >= 第一次）----
    a.li('r2', IO + 0x06)
    a.ldrh('r0', 'r2', 0)
    a.ldrh('r1', 'r2', 0)
    a.cmp('r1', 'r0')
    a.mov('r3', 0)
    a.mov('r3', 1, cond='GE')
    want('VCNT', 1); PUT(a, 'VCNT', 'r3')

    # ---- T19 三种 IRQ 端到端（定时器3 / DMA0 / 按键）——位号见 IE_* 常量（五源一致）----
    a.li('r2', IO_IRQ)
    a.mov('r0', 0x3FFF)
    a.strh('r0', 'r2', 2)                          # 清 IF
    a.li('r0', (1 << IE_VBLANK) | (1 << IE_TIMER3) | (1 << IE_DMA0) | (1 << IE_KEY))
    a.strh('r0', 'r2', 0)                          # IE：四个源
    # ★ TM3CNT_L 是**重装值**：写 0xFFFF ⇒ 周期只有 1 拍 ⇒ 每拍一个定时器 IRQ，主程序几乎不前进
    #   （实测 31 帧才爬到 0x08003638，卡在 T19 中间）。改成重装 0 ⇒ 周期 65536 拍 ≈ 1/4 帧。
    a.li('r3', IO_TM3)
    a.mov('r0', 0)
    a.strh('r0', 'r3', 0xC)                        # TM3CNT_L 重载 = 0
    a.mov('r0', 0xC0)                              # START | IRQ
    a.strh('r0', 'r3', 0xE)
    a.li('r2', IO_DMA0)                            # 再搬一次，这次开 DMA IRQ（bit14）
    a.li('r0', DMA_SRC)
    a.li('r1', 0x02000210)
    a.str('r0', 'r2', 0)
    a.str('r1', 'r2', 4)
    a.mov('r0', 4)
    a.strh('r0', 'r2', 8)
    a.li('r0', 0x8000 | 0x4000)
    a.strh('r0', 'r2', 0xA)
    a.li('r1', IO + 0x132)                         # KEYCNT：A 键 + IRQ 使能（任一按下即触发）
    a.li('r0', 0x4001)
    a.strh('r0', 'r1', 0)
    a.mov('r0', 0)
    a.msr('cpsr_c', 0)                             # 开 IRQ
    a.li('r6', IRQCTR)
    a.mov('r0', 0)
    a.str('r0', 'r6', 0)                           # ★ 计数清零：否则 tw2 一进去就 >=3，等于没等
    a.lab('tw2')                                   # 等满 3 帧（VBlank 计数）⇒ 三个源都有机会发
    a.ldr('r0', 'r6', 0)
    a.cmp('r0', 3)
    a.b('tw2', cond='LT')
    # 三个计数器各自判"至少发过一次"：把 >1 夹成 1（定时器3 重载 0xFFFF ⇒ 每拍都溢出，
    # 断言"恰好 1 次"是错的；端到端要证的是"该源确实能进处理程序"，不是发了几次）
    for tag, ctr in (('TMRC', CTR_T), ('DMAC', CTR_D), ('KEYC', CTR_K)):
        a.li('r2', ctr)
        a.ldr('r0', 'r2', 0)
        a.cmp('r0', 1)
        a.mov('r1', 1)
        a.mov('r0', 0, cond='LT')
        a.mov('r0', 'r1', cond='GT')
        want(tag, 1)
        PUT(a, tag, 'r0')
    a.li('r2', IO_TM3)
    a.mov('r0', 0)
    a.strh('r0', 'r2', 0xE)                        # 关定时器，免得继续刷计数
    a.li('r2', IO_IRQ)
    a.mov('r0', 1 << IE_VBLANK)
    a.strh('r0', 'r2', 0)                          # 之后只留 VBlank（用来摆 obj11，证"每帧重画"）

    # ---- T20 IME（04000208h）总开关：IME=0 时 VBlank 挂起也**不得**进处理程序 ----
    #   位号出处 = GBATEK 原文表（本机已抽出正文）：0 VBlank / 1 HBlank / 2 VCount / 3-6 Timer0-3 /
    #   7 Serial / 8-11 DMA0-3 / 12 Keypad / 13 Game Pak / 14-15 未用；IME bit0=1 才看 IE。
    a.li('r2', IO_IRQ)
    a.mov('r0', 0x3FFF)
    a.strh('r0', 'r2', 2)                              # 清 IF
    a.mov('r0', 1 << IE_VBLANK)
    a.strh('r0', 'r2', 0)                              # IE = VBlank
    a.li('r0', IO + 0x208)
    a.mov('r1', 0)
    a.strh('r1', 'r0', 0)                              # IME = 0
    a.li('r1', IRQCTR)
    a.mov('r0', 0)
    a.str('r0', 'r1', 0)                               # 计数清零
    a.li('r3', IO + 0x06)                              # VCOUNT（只读）
    # ★ 顺序必须是"先离开 VBlank，再等进下一次 VBlank"。反过来（先等 >=160）是**空过**的：
    #   T20 一进来就站在上一次 VBlank IRQ 的边上（VCOUNT 已 >=160），第一个循环立刻退出，
    #   IME0 于是"证明"了一个根本没发生过的事件（实测 IME1 因此读成 0）。
    a.lab('w_lo')                                      # 先等新一帧开始（VCOUNT < 160）
    a.ldrh('r0', 'r3', 0)
    a.cmp('r0', 160)
    a.b('w_lo', cond='GE')
    a.lab('w_hi')                                      # 再等**下一次** VBlank 边界（IME=0 期间挂起）
    a.ldrh('r0', 'r3', 0)
    a.cmp('r0', 160)
    a.b('w_hi', cond='LT')
    a.ldr('r0', 'r1', 0)
    want('IME0', 0)                                    # ★ VBlank 已发生并挂起，但处理程序一次都没进
    PUT(a, 'IME0', 'r0')
    a.li('r0', IO + 0x208)
    a.mov('r1', 1)
    a.strh('r1', 'r0', 0)                              # IME = 1 ⇒ 挂起的 VBlank 立刻投递
    a.li('r1', IRQCTR)                                 # ★ 上面把 r1 当临时寄存器用了，必须重载入指针
    a.mov('r0', 200)                                   # 有界空转 200 次（写 0 会倒扣成 0xFFFFFFFF ⇒ 假死）
    a.lab('ime_spin')                                  # 给 CPU 几条指令的窗口
    a.sub('r0', 'r0', 1, s=True)
    a.b('ime_spin', cond='NE')
    a.ldr('r0', 'r1', 0)
    a.cmp('r0', 1)
    a.mov('r0', 0, cond='LT')                          # 一次都没进 ⇒ 判 0（失败）
    a.mov('r1', 1)
    a.mov('r0', 'r1', cond='GT')                       # 多于一次 ⇒ 夹成 1（端到端只证"能投递"）
    want('IME1', 1)
    PUT(a, 'IME1', 'r0')

    # ---- T21 音频：SOUNDCNT_X 门控 + 放音标志 + DMA Sound FIFO A 播放（第 78 轮）----
    #   ★ 断言的是"总开关清零时其他声音寄存器不可访问"（GBATEK 原文）与"bit0-3 = 正在放音"，
    #     以及 FIFO 的字节顺序/有符号/消费速率（见本文件末尾的 AUD 行）。
    a.li('r2', IO + 0x084)
    a.mov('r0', 0)
    a.strh('r0', 'r2', 0)                            # SOUNDCNT_X = 0（总开关关）
    a.li('r3', IO + 0x068)                           # SOUND2CNT_L
    a.mov('r0', 0x1234)
    a.strh('r0', 'r3', 0)                            # 关着写 ⇒ 应被忽略
    a.ldrh('r0', 'r3', 0)
    want('SOFF', 0)                                  # ★ 读回必须是 0
    PUT(a, 'SOFF', 'r0')
    a.li('r2', IO + 0x084)
    a.mov('r0', 0x0080)
    a.strh('r0', 'r2', 0)                            # 开总开关
    a.ldrh('r0', 'r2', 0)
    want('SFXR', 0x0080)                             # bit7 读回 1，bit0-3 此刻全 0
    PUT(a, 'SFXR', 'r0')
    a.li('r3', IO + 0x068)
    a.mov('r0', 0x1234)
    a.strh('r0', 'r3', 0)                            # 开着写 ⇒ 必须生效
    a.ldrh('r0', 'r3', 0)
    want('SONR', 0x1234)
    PUT(a, 'SONR', 'r0')
    a.li('r3', IO + 0x06C)                           # SOUND2CNT_H：freq=1000 + bit15 触发
    a.mov('r0', 0x8000 | 1000)
    a.strh('r0', 'r3', 0)
    a.li('r2', IO + 0x084)
    a.ldrh('r0', 'r2', 0)
    a.andr('r0', 'r0', 0x0002, s=True)               # ★ bit1 = ch2 正在放音（由核心从 running 推导）
    want('SFLG', 2)
    PUT(a, 'SFLG', 'r0')
    # 定时器0：重装 0xF000 ⇒ 周期 4096 拍 ⇒ 每个 FIFO 字节保持 8 个输出样本
    a.li('r2', IO + 0x100)
    a.mov('r0', (65536 - TM0_PERIOD) & 0xFFFF)
    a.strh('r0', 'r2', 0)
    a.mov('r0', 0x0080)                              # START（不开 IRQ、分频 1）
    a.strh('r0', 'r2', 2)
    # FIFO A：先复位（SOUNDCNT_H bit11），再设"100% 音量 + 左右都开 + 用 Timer0"
    a.li('r2', IO + 0x082)
    a.mov('r0', 0x0800)
    a.strh('r0', 'r2', 0)
    a.mov('r0', 0x0304)                              # bit2 = A 100%｜bit8 = A 右｜bit9 = A 左｜bit10=0 ⇒ Timer0
    a.strh('r0', 'r2', 0)
    # DMA1（硬件上服务 Sound A FIFO）：源 = PCM 表，目的 = 0x040000A0 固定，4 个 32 位，重复，启动条件 3
    a.li('r2', IO + 0x0BC)                           # DMA1_SAD
    a.li('r0', PCM_SRC)
    a.str('r0', 'r2', 0)
    a.li('r0', IO + 0x0A0)                           # FIFO_A
    a.str('r0', 'r2', 4)
    a.mov('r0', 4)
    a.strh('r0', 'r2', 8)
    a.mov('r0', 0xB640)                              # 目的**固定(2)**|源自增|重复|32 位|启动=3|使能(bit15)
    #   ★ 目的控制写成 3 是"增量+重载"不是"固定"（docs/GBA.md §3.4）⇒ 目标会走到 0A4h/0A8h/0ACh，
    #     只有第一个字落进 FIFO A，现象是"请求发了、数据像没有、输出全零"。
    a.strh('r0', 'r2', 0xA)
    # ★ SOUNDCNT_L 保持 0 ⇒ Sound1-4 左右都不出声 ⇒ 混音里只剩 FIFO A，平台值可以逐样本精确断言
    a.li('r2', IO + 0x080)
    a.mov('r0', 0)
    a.strh('r0', 'r2', 0)

    # ---- 备份介质用例（第 80 轮）：IWRAM+8 邮箱选路（自检器 --gba-savmode 写入）----
    #   0 = SRAM 直通（T22，R79 原样）｜1 = FLASH 命令（T23，配 --gba-backup flash64/flash128）
    #   2 = EEPROM 位流（T24，配 --gba-backup eeprom64k）
    #   ★ 三段代码都编进同一份 ROM（运行时只走选中的分支）；期望表按 MODE 只收对应分支的 tag。
    a.li('r2', MODEADDR)
    a.ldr('r0', 'r2', 0)
    a.cmp('r0', 1)
    a.b('t23_flash', cond='EQ')
    a.cmp('r0', 2)
    a.b('t24_eeprom', cond='EQ')

    # ---- T22 SRAM 存档直通（0x0E000000）：写签名 + 读回（第 79 轮）----
    #   ★ 这里的**外部证据**是落盘的 .sav 文件（由 verify_gba_sav.py 独立核对），不是模拟器自说自话。
    a.li('r2', 0x0E000000)
    a.li('r0', 0x4D415348)                       # 'HSAM'（小端）
    a.str('r0', 'r2', 0)
    a.li('r0', 0x53415631)                       # '1VAS'
    a.str('r0', 'r2', 4)
    a.li('r0', 0xDEADBEEF)
    a.str('r0', 'r2', 0x100)
    a.mov('r0', 0)
    a.str('r0', 'r2', 8)                         # 显式写 0 ⇒ 证明"清零也落盘"（不是未初始化）
    a.ldr('r0', 'r2', 0)
    if MODE == 'sram': want('SRD0', 0x4D415348)
    PUT(a, 'SRD0', 'r0')
    a.ldr('r0', 'r2', 4)
    if MODE == 'sram': want('SRD4', 0x53415631)
    PUT(a, 'SRD4', 'r0')
    a.ldr('r0', 'r2', 8)
    if MODE == 'sram': want('SRD8', 0x00000000)
    PUT(a, 'SRD8', 'r0')
    a.ldr('r0', 'r2', 0x100)
    if MODE == 'sram': want('SRDB', 0xDEADBEEF)
    PUT(a, 'SRDB', 'r0')
    # 持久计数器：读 0x104 → +1 → 写回。**这是"载入真的生效"的唯一硬证据** ——
    #   签名每次运行都由 ROM 重写，看不出载入；计数器只有上一轮落盘的值得会 +1。
    #   ★ 故意不进期望表（它的值随运行次数变），由 tools/verify_gba_sav.py 在**文件**上核对。
    a.ldr('r0', 'r2', 0x104)
    a.add('r0', 'r0', 1)
    a.str('r0', 'r2', 0x104)
    a.b('bak_done')

    # ---- T23 FLASH 命令（第 80 轮）：序列全部照 GBATEK「Flash ROM」原文 ----
    #   AA@5555 / 55@2AAA / 命令@5555；90h 进 ID、F0h 退、A0h 字节编程、
    #   80h+AA+55+10h 全擦 / +30h@扇区首 擦 4K、B0h+[E000000]=窗口号（128K 专属）。
    a.lab('t23_flash')
    def flw(off, val):                       # FLASH 窗口内字节写（STRB —— 硬件数据总线只有 8 位）
        a.li('r3', FLB_BASE + off)
        a.mov('r0', val)
        a.strb('r0', 'r3', 0)
    def flcmd(cmd):
        flw(0x5555, 0xAA); flw(0x2AAA, 0x55); flw(0x5555, cmd)
    def flrd(off):                           # 字节读 → r0
        a.li('r3', FLB_BASE + off)
        a.ldrb('r0', 'r3', 0)
    # ① ID 模式：[E000000]=厂商 [E000001]=器件（64K=Panasonic 32/1B，128K=Sanyo 62/13）
    flcmd(0x90)
    flrd(0)
    if MODE in FL_MAN: want('FLM0', FL_MAN[MODE])
    PUT(a, 'FLM0', 'r0')
    flrd(1)
    if MODE in FL_DEV: want('FLD0', FL_DEV[MODE])
    PUT(a, 'FLD0', 'r0')
    flcmd(0xF0)
    # ② 擦扇区 4（0x4000-0x4FFF）⇒ 读回应为 FF（擦除态；扇区里可能有上一轮编程的数据 ⇒ 必须先擦再判）
    flcmd(0x80)
    flw(0x5555, 0xAA); flw(0x2AAA, 0x55); flw(0x4000, 0x30)
    flrd(0x4000)
    if MODE in FL_MAN: want('FLS0', 0xFF)
    PUT(a, 'FLS0', 'r0')
    # ③ 编程 0x5A ⇒ 读回 0x5A
    flcmd(0xA0); flw(0x4000, 0x5A)
    flrd(0x4000)
    if MODE in FL_MAN: want('FLW0', 0x5A)
    PUT(a, 'FLW0', 'r0')
    # ④ 不擦再编程 0x0F ⇒ 闪存只能 1→0：0x5A & 0x0F = 0x0A（GBATEK：目标必须先擦过）
    flcmd(0xA0); flw(0x4000, 0x0F)
    flrd(0x4000)
    if MODE in FL_MAN: want('FLA0', 0x5A & 0x0F)
    PUT(a, 'FLA0', 'r0')
    # ⑤ 窗口切换：128K 切窗口 1 编程 0x77@0x2000 再切回 ⇒ 窗口 0 同址应为 FF（两窗独立）；
    #   64K 器件忽略 B0h 后的窗口写 ⇒ 两读同窗同值 0x77（预期差异进各自期望表）
    flcmd(0xB0); flw(0x0000, 1)
    flcmd(0xA0); flw(0x2000, 0x77)
    flrd(0x2000)
    if MODE in FL_MAN: want('FLB1', 0x77)
    PUT(a, 'FLB1', 'r0')
    flcmd(0xB0); flw(0x0000, 0)
    flrd(0x2000)
    if MODE in FL_MAN: want('FLB0', 0xFF if MODE == 'flash128' else 0x77)
    PUT(a, 'FLB0', 'r0')
    # ⑥ 持久计数器 @0x5010（专用扇区 5，除它全 FF）：读旧值+1 ⇒ 擦扇区 ⇒ 编程回写。
    #    编程语义下计数器必须"擦了再写"（0→1 方向不许）；值随运行次数变 ⇒ 不进期望表，
    #    由 tools/verify_gba_flash.py 在落盘文件上核对。
    flrd(0x5010)
    a.add('r0', 'r0', 1)
    a.mov('r5', 'r0')
    flcmd(0x80)
    flw(0x5555, 0xAA); flw(0x2AAA, 0x55); flw(0x5000, 0x30)
    flcmd(0xA0)
    a.li('r3', FLB_BASE + 0x5010)
    a.strb('r5', 'r3', 0)
    a.b('bak_done')

    # ---- T24 EEPROM 位流（第 80 轮）：DMA3 16 位传输，半字只看 bit0（GBATEK「EEPROM」原文）----
    #   读请求 = "11"+14 位地址+"0"，再读 68 位 = 4 忽略 + 64 数据（MSB 先）；
    #   写请求 = "10"+地址+64 数据+"0"，之后读 bit0=1 即就绪。
    a.lab('t24_eeprom')
    EE_WIN = 0x0DFFFF00
    ee_poll_n = [0]
    def ee_dma(src, dst, cnt):               # DMA3：16 位 | 源增 | 目的增 | 立即启动 | 使能
        a.li('r2', IO + 0xD4)                # SAD@0 DAD@4 CNT_L@8 CNT_H@0xA
        a.li('r0', src); a.str('r0', 'r2', 0)
        a.li('r0', dst);  a.str('r0', 'r2', 4)
        a.mov('r0', cnt); a.strh('r0', 'r2', 8)
        a.mov('r0', 0x8000); a.strh('r0', 'r2', 0xA)
    def ee_poll():                           # 读 bit0 直到 1（就绪）；2000 次不就绪 ⇒ fail
        ee_poll_n[0] += 1
        lp, ok = 'epl%d' % ee_poll_n[0], 'epk%d' % ee_poll_n[0]
        a.li('r2', EE_WIN)
        a.mov('r1', 2000)
        a.lab(lp)
        a.ldrh('r0', 'r2', 0)
        a.tst('r0', 1)
        a.b(ok, cond='NE')
        a.sub('r1', 'r1', 1, s=True)
        a.b(lp, cond='NE')
        a.b('fail')
        a.lab(ok)
    # ① 写块 1：固定数据 DE AD BE EF 11 22 44 88（静态位流表在 ROM）
    ee_dma(lambda s: s['tab_ee_w1'], EE_WIN, 81)
    ee_poll()
    # ② 读回块 1 ⇒ EEBUF，跳 4 忽略位后连拼 8 字节
    ee_dma(lambda s: s['tab_ee_r1'], EE_WIN, 17)
    ee_dma(EE_WIN, EEBUF, 68)
    a.li('r3', EEBUF + 8)
    for i, b in enumerate([0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x44, 0x88]):
        a.bl('eebyte')
        if MODE == 'eeprom64k': want('EPB%d' % i, b)
        PUT(a, 'EPB%d' % i, 'r0')
    # ③ 持久计数器：读块 0（初值 FF ⇒ 首轮 +1 = 00）→ 运行期拼写流（计数器值每轮不同）→ 写回
    ee_dma(lambda s: s['tab_ee_r0'], EE_WIN, 17)
    ee_dma(EE_WIN, EEBUF, 68)
    a.li('r3', EEBUF + 8)
    a.bl('eebyte')
    a.add('r0', 'r0', 1)
    a.mov('r5', 'r0')
    # 拼写流到 EEBUF2：[1,0] + 14×0 + 8 字节数据（首字节=r5，后 7 字节查表）+ 终止 0 = 81 半字
    a.li('r6', EEBUF2)
    a.mov('r0', 1); a.strh('r0', 'r6', 2, pre=False)
    a.mov('r0', 0); a.strh('r0', 'r6', 2, pre=False)
    a.mov('r2', 14)
    a.lab('eez')
    a.mov('r0', 0); a.strh('r0', 'r6', 2, pre=False)
    a.sub('r2', 'r2', 1, s=True)
    a.b('eez', cond='NE')
    a.mov('r2', 8)
    a.lab('eeb0')                            # 字节 0 = r5：MSB 先逐位发
    a.tst('r5', 0x80)
    a.mov('r1', 1, cond='NE')
    a.mov('r1', 0, cond='EQ')
    a.strh('r1', 'r6', 2, pre=False)
    a.add('r5', 'r5', 'r5')
    a.sub('r2', 'r2', 1, s=True)
    a.b('eeb0', cond='NE')
    a.li('r7', lambda s: s['tab_ee_d0'])     # 字节 1-7：C0 FF EE 00 11 22 33
    a.mov('r2', 7)
    a.lab('eeby')
    a.ldrb('r5', 'r7', 1, pre=False)
    a.mov('r3', 8)
    a.lab('eebt')
    a.tst('r5', 0x80)
    a.mov('r1', 1, cond='NE')
    a.mov('r1', 0, cond='EQ')
    a.strh('r1', 'r6', 2, pre=False)
    a.add('r5', 'r5', 'r5')
    a.sub('r3', 'r3', 1, s=True)
    a.b('eebt', cond='NE')
    a.sub('r2', 'r2', 1, s=True)
    a.b('eeby', cond='NE')
    a.mov('r0', 0); a.strh('r0', 'r6', 2, pre=False)
    ee_dma(EEBUF2, EE_WIN, 81)
    ee_poll()
    a.lab('bak_done')

    # ---- 图形初始化（模式 0：条纹 BG + OBJ 精灵 + 窗口/马赛克/混合）----
    a.bl('setup_gfx')
    a.bl('setup_obj')
    a.bl('setup_fx')

    # ---- 像素期望：按下文"我想要的画面"逐点写死（BG 蓝=0x001F 绿=0x07E0 红=0xF800；
    #      OBJ 黄=0xFFE1 青=0x07FF 品红=0xF81F 灰=0x8410）。两套调色板刻意全不重复 ⇒ 取错调色板、
    #      取错块号、翻转/优先级/越界裁剪任一处写错都会打红。推导写在每条后面。----
    # ★ 第 95 轮：期望值改按新调色板（555 定义 + PALV/OPALV 565 视图）现算——不再手写 565 字面值，
    #   避免字面/模型两套口径漂移（旧表在敏感度闸下已全打红）。
    PB = [
        (0,   0,  PALV[1], '纯 BG：列块 0 → BG_T0[0]=色1 红'),
        (0,   1,  PALV[3], '纯 BG：BG_T0[1]=色3 蓝（同一瓦片换行就换色 ⇒ 钉死 4bpp 的"行"字节距）'),
        (24,  3,  PALV[2], '纯 BG：列块 3(奇) → BG_T1[3]=色2 绿'),
        (32,  5,  PALV[1], '纯 BG：列块 4(偶) → BG_T0[5]=色1 红'),
        (41, 41,  OPALV[2], 'obj0 青 prio0（该处 BG 是蓝 ⇒ 能证明是精灵不是背景）'),
        (41, 48,  PALV[2], 'obj0 下沿外一格 ⇒ 回到 BG'),
        (45, 45,  OPALV[2], 'obj0 与 obj1 重叠 ⇒ prio0 压 prio1'),
        (50, 50,  OPALV[3], '只剩 obj1 ⇒ 品红'),
        (101, 101, OPALV[1], 'obj2 块4 左半（列 0-3）有色'),
        (105, 105, PALV[3], 'obj2 右半为色 0 = 透明 ⇒ 露出 BG'),
        (121, 61,  PALV[3], 'obj3 prio3 == BG prio3 ⇒ BG 在上（精灵画了也是看不见）'),
        (145, 81,  OPALV[1], 'obj4 = 块4 水平翻转 ⇒ 有色半挪到右半边'),
        (141, 84,  PALV[2], 'obj4 翻转后的透明半边 ⇒ 露 BG'),
        (182, 112, OPALV[1], 'obj5 16x16 左上 = 块8'),
        (192, 112, OPALV[2], 'obj5 右上 = 块9（2D：列方向 +1 号）'),
        (182, 122, OPALV[1], 'obj5 左下 = 块40（★2D=32x32 矩阵：第二行 +32 号；旧错版读块10=品红 ⇒ 一刀判伪）'),
        (192, 122, OPALV[2], 'obj5 右下 = 块41（青；旧错版读块11=灰）'),
        (62,  22,  OPALV[4], 'obj6 灰（obj7 还没开始）'),
        (65,  22,  OPALV[4], 'obj6/obj7 同 prio0 ⇒ OAM 下标小者在上'),
        (69,  22,  OPALV[3], '只剩 obj7 ⇒ 品红'),
        (1,   101, OPALV[1], 'obj8 X=-4 ⇒ 屏内只剩左 4 列，块5 的有色半（列 4-7）正好落在屏内 0-3'),
        (5,   101, PALV[1], 'obj8 右界外 ⇒ BG（列块 0 → BG_T0[5]=色1 红）'),
        (202, 2,   OPALV[3], 'obj9 Y=-3 ⇒ 只显示块的最后 5 行'),
        (202, 8,   PALV[2], 'obj9 下沿外 ⇒ BG'),
        (9,   141, PALV[3], 'obj10 被禁用（attr0 bits12-13=3）⇒ 必须仍是 BG'),
    ]
    for (px, py, prgb, why) in PB:
        probe(px, py, prgb)

    # ---- 第 77 轮：窗口 / 马赛克 / 混合的像素期望（由 scene_pixel_fx 现算）----
    #   这些点都挑在**没有 R76 精灵压着**的位置（main() 里有断言），所以两个模型不会互相打架。
    for (fx, fy, why) in [
        (163, 22, '窗口内：BG1 经 4x4 马赛克取块原点色(色6)，再与 BG0 做 8/8 alpha；**没马赛克**时 BG1 是色5 ⇒ 这条能判马赛克'),
        (160, 20, '窗口左上角 = 马赛克块原点'),
        (177, 55, '窗口中部：BG1 棋盘 + 混合'),
        (163, 10, '窗口外(y<Y1)：WINOUT 关掉 BG1 与特效 ⇒ 只剩 BG0'),
        (205, 55, '窗口外(x>=X2)：同上'),
        (222, 142, '半透明 obj12(attr0 mode=1) 盖在 BG0 上 ⇒ 无视 BLDCNT 的 1st-target 位仍混'),
        (218, 142, '紧挨半透明精灵左侧：未被混色污染'),
    ]:
        probe_fx(fx, fy, scene_pixel_fx(fx, fy))

    # ---- 第 80 轮：相位 2 像素期望（IRQ 把 DISPCNT 切到一维映射 + 摆 obj13 之后的画面）----
    #   场景 = 原 SCENE 全体按 **1D 取块** + obj13(16x16 tile2 @100,130)。
    #   ★ 判伪点：obj5 第二行 1D=块10/11（品红/灰），而 2D=块40/41（黄/青）⇒ 布局错必打红；
    #     obj13 第二行 1D=块4/5（半透明图案），2D 会读块34/35（空 ⇒ 露 BG 红）⇒ 同样一刀判伪。
    #   ⚠ obj() 往 SCENE 注册发生在 build 后段的子程序定义区 ⇒ 这里只登记字面值，
    #     一致性检查在 main() 的出包关口做（与相位 1 同模式）。
    for (px, py, prgb, why) in [
        (182, 112, OPALV[1], 'obj5 左上 = 块8（两种布局同值 ⇒ 基线）'),
        (192, 112, OPALV[2], 'obj5 右上 = 块9（基线）'),
        (182, 122, OPALV[3], 'obj5 左下 ★1D=块10 品红（若按 2D 会读块40=黄）'),
        (192, 122, OPALV[4], 'obj5 右下 ★1D=块11 灰（2D=块41=青）'),
        (102, 132, OPALV[3], 'obj13 左上 = 块2 品红'),
        (110, 132, OPALV[4], 'obj13 右上 = 块3 灰'),
        (102, 138, OPALV[1], 'obj13 左下 ★1D=块4 左半黄（2D=块34 空 ⇒ BG 红）'),
        (110, 138, PALV[3], 'obj13 右下 = 块5 左半透明 ⇒ 露 BG（奇数瓦片列 = BG_T1[2] = 蓝）'),
    ]:
        PIXES2.append((px, py, prgb))

    # ---- 完成标记：必须在图形就绪之后才写 ⇒ 自检取到的那一帧一定是"画面已定稿"的帧 ----
    a.li('r0', DONE_MARK)
    a.li('r1', DONE_VALUE)
    a.str('r1', 'r0', 0)

    # ---- 主循环：空转（**不**改任何显示寄存器）----
    #   第 75 轮这里是"每指令 +1 滚动 BG0HOFS"，画面确实在变，但变到第几档取决于每帧周期记账，
    #   Python 侧算不出独立期望 ⇒ 像素探针没法写。动画改由 VBlank 中断摆 obj11 的 y（见处理程序），
    #   既保证相邻两帧画面不同，又让被探针覆盖的区域恒定。
    a.lab('main_loop')
    a.b('main_loop')

    # ---- fail：死循环（日志里看 PC 就能定位到这条）----
    a.lab('fail')
    a.b('fail')

    # ---- IRQ 处理程序（向量 0x18 跳来）----
    a.lab('irq_handler')
    # ★ 本核心对 r8-r12 是"每模式一份"（见 cpu.h 的已知架构偏差）⇒ 进 IRQ 时 r8-r12 会被读成 0，
    #   池基址 r10 也在其中。故处理程序必须自带 r10 重载，并把 r10 一起压栈/弹回（两种口径下都安全）。
    a.push(['r0', 'r1', 'r2', 'r3', 'r10'])
    a.mov('r10', 0x08000000)
    a.orr('r10', 'r10', 0x00006000)   # ★ 与 POOL_BASE 同步（R80 池搬到 0x6000；这里硬编码 0x4000 会把代码字节当常数 ⇒ IF 永不清 ⇒ IRQ 风暴饿死主流程）
    a.li('r2', IO_IRQ)
    a.ldrh('r3', 'r2', 2)                      # IF 快照
    a.strh('r3', 'r2', 2)                      # 写 1 ⇒ 一次确认全部挂起源
    for slot, bit, ctr in (('h1', 1 << IE_VBLANK, IRQCTR), ('h2', 1 << IE_TIMER3, CTR_T),
                           ('h3', 1 << IE_DMA0, CTR_D), ('h4', 1 << IE_KEY, CTR_K)):
        a.andr('r0', 'r3', bit, s=True)          # ★ 必须 AND**S**：不带 S 的 AND 不改标志，
        a.b(slot, cond='EQ')                     #   后面的 BEQ 判的是"被中断程序"留下的旧标志（实测会误判）
        a.li('r1', ctr)
        a.ldr('r0', 'r1', 0)
        a.add('r0', 'r0', 1)
        a.str('r0', 'r1', 0)
        a.lab(slot)
    # VBlank 里把 obj11 的 y 在 150 ↔ 154 之间摆一下 ⇒ 相邻两帧画面必然不同（该条带无探针）
    a.andr('r0', 'r3', 1 << IE_VBLANK, s=True)
    a.b('hvb', cond='EQ')
    a.li('r1', OAM + 11 * 8)
    a.ldrh('r2', 'r1', 0)
    a.eor('r2', 'r2', 4)
    a.strh('r2', 'r1', 0)
    # ---- 相位 2（第 80 轮）：主标记写完后再过 2 个 VBlank ⇒ DISPCNT 切一维映射 + 摆 obj13 + 写第二标记 ----
    #   自检器先留档相位 1 画面（PIX 探针），再等第二标记取相位 2 画面（PIX2 探针）。
    a.li('r1', DONE2_MARK)                   # 已写过第二标记 ⇒ 只做一次
    a.ldr('r0', 'r1', 0)
    a.li('r2', DONE2_VALUE)
    a.cmp('r0', 'r2')
    a.b('hvb', cond='EQ')
    a.li('r1', DONE_MARK)                    # 主标记没写 ⇒ 相位 1 未定稿，先不启用
    a.ldr('r0', 'r1', 0)
    a.li('r2', DONE_VALUE)
    a.cmp('r0', 'r2')
    a.b('hvb', cond='NE')
    a.li('r1', P2CTR)                        # 定稿后的 VBlank 计数到 2 才切（留整帧渲染余量）
    a.ldr('r0', 'r1', 0)
    a.add('r0', 'r0', 1)
    a.str('r0', 'r1', 0)
    a.cmp('r0', 2)
    a.b('hvb', cond='LT')
    a.li('r2', IO)                           # DISPCNT |= 0x40（bit6 = OBJ 一维映射）
    a.ldrh('r0', 'r2', 0)
    a.orr('r0', 'r0', 0x40)
    a.strh('r0', 'r2', 0)
    a.li('r1', OAM + 13 * 8)                 # obj13：16x16(size1) 一维 tile2 prio0 @ (100,130)
    a.li('r0', 130 | (1 << 14))
    a.strh('r0', 'r1', 0)
    a.li('r0', 100)
    a.strh('r0', 'r1', 2)
    a.mov('r0', 2)
    a.strh('r0', 'r1', 4)
    a.li('r1', DONE2_MARK)
    a.li('r0', DONE2_VALUE)
    a.str('r0', 'r1', 0)
    a.lab('hvb')
    a.pop(['r0', 'r1', 'r2', 'r3', 'r10'])
    # ★ GBA 的 IRQ 返回必须是 SUBS PC, LR, #4 —— 它同时从 SPSR 恢复 CPSR（退出 IRQ 模式）。
    #   旧写法 `SUB LR,LR,#4 / BX LR` 只改 PC，模式与 I 位留在 IRQ ⇒ 主程序在 IRQ 栈上跑飞（实测 PC=0x05392A80）。
    a.sub('pc', 'lr', 4, s=True)

    # ---- 图形初始化子程序 ----
    a.lab('setup_gfx')
    a.push(['lr'])
    # BG 调色板（0x05000000 起，色 0 = 复位后的 0）：**直接从 PAL 字典写**，
    # 之前在这里手敲过一遍字面量，结果写成 0x07C0 而模型算的是 0x07E0 ⇒ 4 条探针打红。
    a.li('r2', PALETTE)
    for ci in (1, 2, 3, 4):
        a.li('r0', PAL[ci])
        a.strh('r0', 'r2', ci * 2)
    # tile #0 与 #1，4bpp：每行 8 像素 = 4 字节 = 1 个字（整行同色才看不出打包错位 ⇒ 这里按
    # BG_T0/BG_T1 逐行换色，让「每字节 2 像素」与「每字节 4 像素」两种写法必然给出不同画面）
    a.li('r3', VRAM)
    for j, c in enumerate(BG_T0):
        a.li('r0', c * 0x11111111)
        a.str('r0', 'r3', j * 4)
    for j, c in enumerate(BG_T1):
        a.li('r0', c * 0x11111111)
        a.str('r0', 'r3', 32 + j * 4)
    # 地图：screenBase = 16 ⇒ 偏移 0x8000；32x32 项，交替 tile 0/1
    a.li('r3', VRAM + 0x8000)
    a.mov('r1', 1)
    a.mov('r2', 32 * 32)
    a.lab('map_loop')
    a.andr('r0', 'r2', 1)
    a.strh('r0', 'r3', 0)
    a.add('r3', 'r3', 2)
    a.sub('r2', 'r2', 1, s=True)
    a.b('map_loop', cond='NE')
    # BG0CNT：charBase=0，screenBase=16 ⇒ 0x1000；★ 优先级 3（用于"同优先级 BG 盖住 OBJ"的探针）
    a.li('r2', IO + 0x08)
    a.mov('r0', 0x1003)
    a.strh('r0', 'r2', 0)
    a.mov('r0', 0)
    a.strh('r0', 'r2', 0x10 - 0x08)
    a.strh('r0', 'r2', 0x12 - 0x08)
    a.li('r2', IO + 0x00)
    a.mov('r0', 0x1100)                        # mode 0 + BG0 使能(bit8=0x0100) + OBJ 使能(bit12=0x1000)
    a.strh('r0', 'r2', 0)
    a.pop(['lr'])
    a.bx('lr')

    # ---------------- 子程序：OBJ 精灵场景 ----------------
    a.lab('setup_obj')
    a.push(['lr'])
    # OBJ 调色板（0x05000200 起）：**故意与 BG 调色板全不同**，否则「取错调色板组」这种 bug
    # 在数值上和取对了一样，探针根本判不出来（实测 BG 绿与 OBJ 绿都是 0x07E0 时会漏）。
    a.li('r2', PALETTE + 0x200)
    a.li('r0', OPAL[1]); a.strh('r0', 'r2', 2)
    a.li('r0', OPAL[2]); a.strh('r0', 'r2', 4)
    a.li('r0', OPAL[3]); a.strh('r0', 'r2', 6)
    a.li('r0', OPAL[4]); a.strh('r0', 'r2', 8)
    # OBJ 字符（二维映射，块号从 0 起，每块 32 字节 = 8 行 × 4 字节）
    a.li('r3', OBJTILE)
    for blk, word in OBJ_BLOCKS:
        a.li('r0', word)
        for j in range(8):
            a.str('r0', 'r3', blk * 32 + j * 4)
    # OAM：attr0 = y | mode<<10 | gfx<<12 | size<<14 ; attr1 = x | shape<<14 | flipV<<13 | flipH<<12
    #       attr2 = tile | prio<<10 | palofs<<12     （位序见 docs/GBA.md §三：色深在 attr0 bit13，**不在 attr2**）
    def obj(idx, x, y, tile, prio, palofs=0, size=0, shape=0, flipH=False, flipV=False,
            c256=False, disable=False, mode=0):
        SCENE.append(dict(oi=idx, x=x, y=y, tile=tile, prio=prio, size=size, shape=shape,
                          flipH=flipH, flipV=flipV, disable=disable, mode=mode))
        gfx = (3 if disable else (1 if c256 else 0))
        a0 = (y & 0xFF) | ((mode & 3) << 10) | (gfx << 12) | ((size & 3) << 14)
        a1 = (x & 0x1FF) | ((shape & 3) << 14) | ((1 << 13) if flipV else 0) | ((1 << 12) if flipH else 0)
        a2 = (tile & 0x3FF) | ((prio & 3) << 10) | ((palofs & 7) << 12)
        a.li('r4', OAM + idx * 8)
        a.li('r0', a0); a.strh('r0', 'r4', 0)
        a.li('r0', a1); a.strh('r0', 'r4', 2)
        a.li('r0', a2); a.strh('r0', 'r4', 4)

    obj(0, 40, 40, 1, 0)                              # 8x8 青 prio0
    obj(1, 44, 44, 2, 1)                              # 8x8 品红 prio1（与 obj0 重叠 ⇒ 比优先级）
    obj(2, 100, 100, 4, 2)                            # 8x8 左半黄/右半透明 ⇒ 透明处露 BG
    obj(3, 120, 60, 3, 3)                             # 8x8 灰 prio3 = BG 同优先级 ⇒ BG 应盖住它
    obj(4, 140, 80, 4, 0, flipH=True)                 # 水平翻转 ⇒ 黄挪到右半边
    obj(5, 180, 110, 8, 0, size=1)                    # 16x16：块 8/9/10/11 四色 ⇒ 钉死多块排列
    obj(6, 60, 20, 3, 0)                              # 同优先级双 OBJ ⇒ 按下标小者胜
    obj(7, 64, 20, 2, 0)
    obj(8, -4, 100, 5, 0)                             # 负 X（attr1 9 位有符号）⇒ 只在屏内 0..3 显示
    obj(9, 200, -3, 2, 0)                             # 负 Y ⇒ 屏内只显示最后 5 行
    obj(10, 8, 140, 3, 0, disable=True)               # attr0 bits12-13=3 ⇒ 必须完全不画
    obj(11, 0, 150, 0, 0)                             # VBlank 处理程序摆它的 y ⇒ 相邻两帧画面不同（此条带无探针）
    # ★ 未使用的 OAM 项必须显式禁用：attr0/1/2 全 0 = "8x8、位于 (0,0)、用块 0"，是**合法可画**的，
    #   于是 12..127 号会在左上角叠一个块 0 颜色的方块（实测 (0,0) 读到的不是 BG 而是 OBJ 黄）。
    #   真机开机 OAM 随机，游戏本来就得逐项初始化 ⇒ 夹具也照做（attr1/attr2 复位后已是 0）。
    a.li('r2', OAM + 12 * 8)
    a.mov('r1', 116)
    a.mov('r0', 0x3000)                               # gfx=3 = 禁用
    a.lab('oam_off')
    a.strh('r0', 'r2', 0)
    a.add('r2', 'r2', 8)
    a.sub('r1', 'r1', 1, s=True)
    a.b('oam_off', cond='NE')
    a.pop(['lr'])
    a.bx('lr')

    # ---------------- 子程序：第 77 轮的窗口 / 马赛克 / 混合场景 ----------------
    a.lab('setup_fx')
    a.push(['lr'])
    # BG 调色板补 5/6 两色（BG1 棋盘用），仍与 BG0 的 4 色、OBJ 的 4 色全部不同
    # ★ 写字典值时必须**按索引对齐**：上一版把 [6] 写到 5 号、[5] 写到 6 号，
    #   于是"马赛克取到色 6"的探针实测读成色 5 的 RGB —— 看着像渲染器的列错位，其实是夹具自己写反。
    a.li('r2', PALETTE)
    a.li('r0', BG1_PAL[5]); a.strh('r0', 'r2', 5 * 2)
    a.li('r0', BG1_PAL[6]); a.strh('r0', 'r2', 6 * 2)
    # BG1 瓦片 #0 放字符基块 1（VRAM+0x4000）：4bpp 棋盘，偶数行 0x56565656、奇数行 0x65656565
    a.li('r3', VRAM + 0x4000)
    a.mov('r0', 0x56565656)
    a.mov('r1', 0x65656565)
    for j in range(8):
        a.str('r0' if j % 2 == 0 else 'r1', 'r3', j * 4)
    # BG1 地图：screenBase = 18 ⇒ VRAM+0x9000；复位后全 0 = 每格都指瓦片 #0 ⇒ 不必写
    # BG1CNT(00Ah)：基块 1（bits2-3=1）｜screenBase 18｜bit6 马赛克｜prio 2（盖住 BG0 的 prio 3）
    a.li('r2', IO + 0x0A)
    a.mov('r0', 0x1246)
    a.strh('r0', 'r2', 0)
    # MOSAIC(04C)：BG 的 H/V 都写 3（该字段是"尺寸减 1"）；OBJ 的马赛克位留 0（使能规则未取证）
    a.li('r2', IO + 0x4C)
    a.mov('r0', 0x0033)
    a.strh('r0', 'r2', 0)
    # 窗口矩形：WIN0H(040) = (X1<<8)|X2，WIN0V(044) = (Y1<<8)|Y2
    # ★ GBATEK 的位序是 **低字节 = 右/下(+1)、高字节 = 左/上**，写反了会得到 X1>X2 的空窗口
    #   （本轮实测：反写 ⇒ 窗口区永不命中，三条"窗口内"探针读成纯 BG0，且"窗口外"探针照样全绿 ⇒ 只会以偏全绿）
    a.li('r2', IO + 0x40)
    a.li('r0', (WIN0[0] << 8) | WIN0[1])
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x44)
    a.li('r0', (WIN0[2] << 8) | WIN0[3])
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x48)                       # WININ：窗口内 BG0-3 + OBJ 全开，且**开色彩特效**(bit5)
    a.mov('r0', 0x003F)
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x4A)                       # WINOUT：窗口外只留 BG0(bit0) + OBJ(bit4)，特效 bit5=0
    a.mov('r0', 0x0011)
    a.strh('r0', 'r2', 0)
    # BLDCNT(050)：mode=1 alpha(bit6)｜1st target = BG1(bit1)｜2nd target = BG0(bit8)
    # ★ 1st target **不含 OBJ(bit4)** ⇒ 普通精灵不会被混色；只有 attr0 mode=1 的半透明精灵无视该位
    a.li('r2', IO + 0x50)
    a.li('r0', (BLD['mode'] << 6) | BLD['first'] | BLD['second'])
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x52)                       # BLDALPHA：EVA=8（低 5 位）、EVB=8（高 5 位）
    a.li('r0', (BLD['evb'] << 8) | BLD['eva'])
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x00)                       # DISPCNT：BG0(8) + BG1(9) + OBJ(12) + WIN0(13)
    a.mov('r0', 0x3300)
    a.strh('r0', 'r2', 0)
    obj(12, SEMI_OBJ[0], SEMI_OBJ[1], 3, 0, mode=1)     # 半透明精灵：块 3 = OBJ 色 4（灰）
    a.pop(['lr'])
    a.bx('lr')

    # ---------------- 第 80 轮：EEPROM 拼字节子程序 + 位流表 + 备份 ID 串 ----------------
    a.lab('eebyte')                      # 输入 r3=半字指针 ⇒ r0=拼出的 1 字节（MSB 先），r3 前进 16 字节
    a.mov('r0', 0)
    for _ in range(8):
        a.ldrh('r1', 'r3', 2, pre=False)
        a.andr('r1', 'r1', 1)
        a.add('r0', 'r0', 'r0')
        a.orr('r0', 'r0', 'r1')
    a.bx('lr')

    def ee_read_bits(addr, n=14):        # 读请求位流："11" + n 位地址(MSB先) + "0"
        return [1, 1] + [(addr >> (n - 1 - i)) & 1 for i in range(n)] + [0]
    def ee_write_bits(addr, data8, n=14):  # 写请求位流："10" + 地址 + 64 数据 + "0"
        bits = [1, 0] + [(addr >> (n - 1 - i)) & 1 for i in range(n)]
        for b in data8:
            bits += [(b >> (7 - i)) & 1 for i in range(8)]
        return bits + [0]
    a.lab('tab_ee_w1')                   # 写块 1（64Kbit：14 位地址，块 1）
    for b in ee_write_bits(1, [0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x44, 0x88]):
        a.halfword(b)
    a.lab('tab_ee_r1')                   # 读块 1 请求（17 半字）
    for b in ee_read_bits(1):
        a.halfword(b)
    a.lab('tab_ee_r0')                   # 读块 0 请求
    for b in ee_read_bits(0):
        a.halfword(b)
    a.lab('tab_ee_d0')                   # 计数器块的后续 7 字节（首字节 = 运行期计数器）
    a.bytes_([0xC0, 0xFF, 0xEE, 0x00, 0x11, 0x22, 0x33])
    a.lab('bak_id')                      # 备份 ID 串（GBATEK：字对齐、4 的倍数长 ⇒ 8 字节补零）
    a.bytes_(b'SRAM_V\x00\x00')
    return a


# ------------------------------------------------------------------ 交叉验证
def load_disasm():
    """tools/disasm.py 在模块尾部无条件调 main() ⇒ 剥掉那行再 exec，拿它的解码器做独立对照。"""
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'disasm.py')
    src = open(p, encoding='utf-8').read().replace('\nmain()', '\n')
    ns = {'__name__': 'disasm_lib'}
    exec(compile(src, p, 'exec'), ns)
    return ns['arm_one']


def cross_check(a, blob, syms):
    """装配器 vs 反汇编器：每条声明了助记符的指令，反汇编回来必须同类。"""
    arm_one = load_disasm()
    bad = []
    n = 0
    for i, (gen, text, mn) in enumerate(a.items):
        if not mn or isinstance(gen, tuple):
            continue
        off = a.offsets[i]
        w = struct.unpack_from('<I', blob, off)[0]
        dis = arm_one(w, BASE + off)
        if not dis.upper().startswith(mn.upper()):
            bad.append('  0x%08X  装配=%-28s 反汇编=%s' % (BASE + off, text, dis))
        n += 1
    return n, bad


def main():
    global MODE
    # 输出固定写在 CWD 下的 gba/（项目文档的所有命令都从仓库根目录调本脚本 ⇒ 即 <仓库>/gba）。
    out_dir = 'gba'
    os.makedirs(out_dir, exist_ok=True)
    # ★ 第 80 轮：一份 ROM × 四张期望表（备份介质三模式共用主体；只有备份分支与期望 tag 不同）
    modes = [('sram', 'hmds-demo.expect'),
             ('flash128', 'hmds-demo-flash128.expect'),
             ('flash64', 'hmds-demo-flash64.expect'),
             ('eeprom64k', 'hmds-demo-eeprom.expect')]
    for i, av in enumerate(sys.argv):                     # --mode <名> 只影响**期望表**（ROM 全同）
        if av == '--mode' and i + 1 < len(sys.argv):
            modes = [(m, f) for m, f in modes if m == sys.argv[i + 1]]
            if not modes:
                print('未知 --mode：%s' % sys.argv[i + 1]); return 1
    romBlob = None
    crossA = None
    for m, fname in modes:
        MODE = m
        EXPECT.clear(); PIXES.clear(); PIXES2.clear(); FXPTS.clear(); SCENE.clear()
        a = build()
        # 关口一：手写的像素字面期望必须与"场景清单模型"算出来的相等 ⇒ 拦掉我自己数错 nibble/块的笔误。
        fxset = set(FXPTS)
        bad = [(x, y, c, scene_pixel(x, y)) for (x, y, c) in PIXES
               if (x, y) not in fxset and scene_pixel(x, y) != c]
        # 关口二：第 77 轮那些点必须真的没被 R76 的精灵压住，否则两个模型会互相掩盖
        overlap = [(x, y) for (x, y) in FXPTS
                   if scene_pixel(x, y) != bg_color(x, y)]
        bad += [(x, y, c, scene_pixel_fx(x, y)) for (x, y, c) in PIXES
                if (x, y) in fxset and scene_pixel_fx(x, y) != c]
        # 关口三（第 80 轮）：相位 2 的字面期望必须与"1D 场景模型"算出的相等
        bad += [(x, y, c, scene_pixel(x, y, map1d=True, extra=(OBJ13,))) for (x, y, c) in PIXES2
                if scene_pixel(x, y, map1d=True, extra=(OBJ13,)) != c]
        if bad or overlap:
            if overlap:
                print('FX 探针点被 R76 精灵覆盖（模型会打架）：%s' % overlap[:6])
            print('像素期望自相矛盾（字面 vs 场景模型），拒绝出包：')
            for x, y, c, mm in bad[:10]:
                print('  (%3d,%3d) 字面=0x%04X 模型=0x%04X' % (x, y, c, mm))
            return 1
        blob, syms = a.build()
        if romBlob is None:
            romBlob = blob
            crossA = a
        elif blob != romBlob:                            # 四模式必须产出同一份 ROM
            print('模式 %s 的 ROM 与首个模式不同 —— 期望分支泄漏进了代码！' % m); return 1
        # 头校验和（GBATEK：0BEh = -(sum(0B0h..0BDh)+0x196) & 0xFF；真机 BIOS 会校验，HLE 不校验 ⇒ 仍按规范填）
        s = sum(blob[0xB0:0xBD]) + 0x196
        blob = blob[:0xBD] + bytes([(-s) & 0xFF]) + blob[0xBE:]
        exp = out_dir + '/' + fname
        with open(exp, 'w', encoding='utf-8', newline='\n') as f:
            f.write('# GBA 夹具期望值（tools/gbademo.py 现算，与模拟器实现无关）—— 模式 %s\n' % m)
            for k in sorted(EXPECT):
                name = ''.join(chr((k >> sh) & 0xFF) for sh in (24, 16, 8, 0))
                f.write('%s 0x%08X\n' % (name, EXPECT[k]))
            f.write('# 像素探针：PIX x y 0xRRRR（期望画面由本脚本独立算出，不是照抄渲染器）\n')
            for x, y, c in PIXES:
                f.write('PIX %d %d 0x%04X\n' % (x, y, c))
            f.write('# 相位 2 探针（IRQ 切一维映射 + obj13 之后的画面）：PIX2 x y 0xRRRR\n')
            for x, y, c in PIXES2:
                f.write('PIX2 %d %d 0x%04X\n' % (x, y, c))
            # 第 78 轮：DMA Sound 期望 = "每个 FIFO 字节保持 HOLD 个样本，值 = 有符号字节 × 幅度档"
            #   ★ 顺序（Data0 最先）、有符号解释、消费速率（= 定时器周期/512）都是 GBATEK 原文；
            #     ×256 这个绝对幅度是**本核心约定**（gba_sound.h 顶部写死），别引用成硬件规格。
            f.write('# 音频平台：AUDH 每字节保持的样本数；AUD 该平台应出现的 16 位样本值（左右同值）\n')
            f.write('AUDH %d\n' % HOLD)
            for b in PCM_BYTES:
                sv = b if b < 0x80 else b - 256
                f.write('AUD %d\n' % (sv * FIFO_SCALE_FULL))
        print('期望 %-28s 模式=%-9s tag %d 条 + PIX %d + PIX2 %d' % (fname, m, len(EXPECT), len(PIXES), len(PIXES2)))
    with open(out_dir + '/hmds-demo.gba', 'wb') as f:
        f.write(romBlob)
    print('ROM  gba/hmds-demo.gba  %d 字节' % len(romBlob))
    if '--check' in sys.argv:
        n, bad = cross_check(crossA, romBlob, crossA.syms)
        print('交叉验证：装配器声明 %d 条指令，与 tools/disasm.py 反汇编比对 ⇒ %s'
              % (n, '全部一致' if not bad else '%d 条不一致' % len(bad)))
        for b in bad[:20]:
            print(b)
        if bad:
            return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
