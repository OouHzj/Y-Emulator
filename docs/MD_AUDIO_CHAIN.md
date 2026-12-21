# MD 音频链（R671–R682）现状与接线说明

> 目的：把「已经做好什么、还差什么、怎么验证」写成一份可交接的短文档，避免下次接手时只看代码猜。

## 一、七环结构

| 环 | 代码位置（`src/core/md.h`） | 说明 |
|---|---|---|
| 1. 取样 | `FmSample()` / `Ym6Output()` | FM 单操作器正弦（默认关闭）、DAC 通道 6 |
| 2. 混音 | `MdMixSample()` | 两者相加；默认都关 → 恒 0 |
| 3. 填帧 | `MdFillPcm(n)` | 用混音值填 `mdPcm` |
| 4. 计数 | `mdPcmSamples` / `MdPushAudio()` | 样本数与推送帧数 |
| 5. 队列 | `MdFlushToQueue()` / `MdTakeQueue(n)` | 待播样本队列 |
| 6. 消费 | `MdAudioConsume(maxQueue)` | 超上限才取走，保证不无限增长 |
| 7. 步进 | `MdAudioFrame(n)` / `mdAudioTicks` | 一帧填 → 推 → 入队 → 计数 |

## 二、默认行为（关键）

- `fmEnable = false`、DAC 未使能 ⇒ `MdMixSample()` 恒 0 ⇒ **整条链输出静音**。
- 因此 `audio-latency` 等既有音频闸门全程 `10/10+` 未受影响，NDS 双哈希亦未变。

## 三、怎么验证

```powershell
python tools\regress.py --only md-exam,audio-latency,nds-vhash900
```

- `md-exam` 里 MIX/PCM/CNT/PUSH/QUE/FRM/TCK 共 17 条覆盖七环；
- `audio-latency` 确认既有音频路径零回归；
- `nds-vhash900` 确认跨核未受影响。

## 四、还缺什么（诚实）

1. **没有消费者定时驱动**：`MdAudioFrame` 目前只被考卷调用，未挂进主帧循环。
2. **没有 Win32 输出**：队列里的样本没有交给 `waveOutWrite` 之类的设备接口。
3. **FM 太单薄**：单操作器正弦 + TL 衰减，无 ADSR、无反馈、无算法组合。
4. **DAC 是常量**：不是真实 PCM 流，也没有采样率联动。

## 五、下一步顺序（R683 起）

1. 在 MD 核的 `--test` 帧循环里调用 `MdAudioFrame(735)` + `MdAudioConsume(4096)`；
2. 在 `--md-status` 暴露 `mdAudioTicks` / `mdConsumed` / 队列长度；
3. 最后接 `waveOut`（可选，取决于是否要在无音频设备的环境里保持闸门可跑 —— 若接了就绪，务必用「设备不可用则降级为纯账目」的方式，避免 CI 挂）。

## 六、R686 勘察结论（只读代码，不改主循环）

读 src/core/md.cpp 的 MD::RunFrame() 后确认三点：

1. **入口位置**：RunFrame() 开头 if (!g_md) g_md = this;，随后按约 127840 周期/帧推进 Musashi；
   另有 MD_STATE_TEST 环境变量控制的存档自检在 rame >= 30 时执行一次。
2. **挂钩点**：音频步进应放在**帧尾**（Musashi 执行完之后），这样一帧的音频对应一帧的总线时间，
   而不是先出声再执行。
3. **风险**：md-exam 里的 TCK 断言（60 帧 = 60 次推进）会与 RunFrame 内的自动推进**叠加**，
   因此落地时必须二选一：
   - 方案 A：RunFrame 内加 if (audioAuto && !examMode) 守卫，考卷里关掉自动推进；
   - 方案 B：不在 RunFrame 挂钩，改在 --test 的主循环层推进（与 g_core->RunFrame() 同级），
     这样考卷路径完全不受影响。

**推荐方案 B**：主循环层改动最小、可回退，且不会让考卷依赖隐式状态。

R687 将按方案 B 实施：在 MD 核的 --test 循环里每帧调用 MdAudioFrame(735) 与 MdAudioConsume(4096)，
并用「帧数与音频 tick 同步增长」的闸门断言。

## 七、五层验证（R671–R708 累计，全部闸门化）

| 层 | 闸门 | 实测值 |
|---|---|---|
| 结构 | `md-wav` | `hdr=True rate=44100 len=4096` |
| 非常量 | `md-wav` | `vary=True` |
| 音高 | `md-wav` | `freq` 落在 20..20000 Hz |
| 频率线性 | `md-wav`（两次运行） | `ratio=2.00`（fnum 0x4000→0x8000） |
| 包络衰减 | `md-wav`（`MD_WAV_DR=1`） | `env=102>0`（同一文件前半段 vs 后半段） |
| 计数自洽 | `md-audio-on` | `samples=ticks*735`、`consumed+queue=samples`、`push=ticks` |
| 峰值有界 | `md-audio-on` | `peak` 在 1..127 |

验收命令：

```powershell
python tools\regress.py --only md-exam,md-sample,md-audio-on,md-wav,audio-latency,nds-vhash900
```

环境变量：`MD_AUDIO_ON=1`（开 FM）、`MD_AUDIO_DR`（衰减率）、`MD_WAV_FNUM`（写入 WAV 的 fnum）、`MD_WAV_DR`（WAV 衰减率）。

## 八、想听声音的三种做法（R711 起）

1. **默认落盘**：`build\hmds.exe --md-exam` 会写 `build/md_exam.wav`，日志里有一条
   `MD WAV: build/md_exam.wav (4140 bytes)`；直接双击这个文件即可播放。
2. **指定路径**：先设 `MD_WAV_PATH`，再跑同一条命令，例如把输出放到音乐目录，
   日志会回显路径与字节数。
3. **边跑边开 FM**：设 `MD_AUDIO_ON=1` 后再跑 `--rom gba\hmds-md.md --test 120`，
   可看到 `MD audio stats: ... peak=92`，说明实时路径也在出声（只是仍未接声卡）。

注意：默认不带 `MD_AUDIO_ON` 时整条链输出静音（`peak=0`），这是刻意设计，
用来保证既有音频闸门零回归。

## 九、R866 勘察：存在两条 MD 音频通路

| 通路 | 载体 | 谁在用 |
|---|---|---|
| **设备通路** | `md.h` 里的 `MdAudio snd;`（`md_snd.h`） | `core_api.cpp` 的 MD 适配器 `PopAudio` → `g_md.snd.PopOut(...)` → `main.cpp` 的 `AudioFeed()` → **waveOut** |
| **测试通路** | `md.h` 里的 `mdAudioQueue`（R671 起本会话所做） | `--md-exam` 的 WAV 落盘、`md-wav`/`md-audio-on` 闸门 |

也就是说：**MD 其实早就接到了 waveOut**，本会话那套 `mdAudioQueue` 是并行的一套测试用管线。

因此 `COVERAGE.md` 里「没有任何核接声卡输出」这条**不准确**，已在 R866 修正为
「waveOut 通路存在（`MdAudio::PopOut` → `AudioFeed`），但**未经听感/波形验证**」。

### 尚未验证的部分（诚实）

- 没有在真实窗口会话里跑过，`g_hwo` 是否成功打开、缓冲是否被消费，均**未实测**；
- 两条通路是否产生重复/冲突输出，未验证；
- 裸样例 ROM 不写声音寄存器，故设备通路在自检里必然是静音。

### 下一步（R867 起）

1. 在窗口模式下加一行日志确认 `waveOut 已打开`（`g_hwo != nullptr`）；
2. 用 `MD_AUDIO_ON=1` 让 FM 出声，观察 `AudioFeed` 的 `take > 0` 是否出现；
3. 若两条通路冲突，就把 `mdAudioQueue` 改成仅供测试，设备输出统一走 `snd`。

## 十、设备通路实测（R867–R868）

先前第九节只做了「通路存在」的判断，本轮把它验完了。

### 10.1 设备能打开

```powershell
$env:MD_AUDIO_DEVICE=1
build\hmds.exe --md-exam
# emu_log.txt:
# [INF] AUDIO DEVICE: init=1 hwo=00000121205de7e0
# [INF] AUDIO DEVICE: after feed hwo=00000121205de7e0
```

`waveOutOpen` 成功，四缓冲环准备完毕（`init=1`、句柄非空）。

### 10.2 真能出声

考卷 `AUDIO P11`：

1. 写 PSG：`0x8E`（ch0 频率低位）、`0x01`（高位 → 周期 0x01E）、`0x90`（最大音量）；
2. `TickZ80(200000)`；
3. `PopOut(512, buf)` 并取峰值。

结果 `pairs > 0` 且 `peak > 0` —— **波形真的被合成出来了**，而这条 ring 就是
`AudioFeed()` 交给 waveOut 的同一个缓冲。

### 10.3 现在的结论边界

| 断言 | 状态 |
|---|---|
| waveOut 能打开 | ✅ 实测（R867） |
| PSG → ring 有信号 | ✅ 实测（R868） |
| 扬声器里听感正常 | ⚠️ 需要真实音频环境，属人耳验收 |
| FM（YM2612）出声 | ✅ 实测（R871，考卷 `AUDIO P12`：PSG 全静音后仍有非零峰值） |

### 10.4 两条合成分支互不冒充

| 考卷 | 手法 | 判据 |
|---|---|---|
| `AUDIO P11` | 只写 PSG，不碰 FM | `PopOut` 非零峰值 |
| `AUDIO P12` | **先把 4 个 PSG 通道设最大衰减**，再 key-on FM | `PopOut` 非零峰值 |

因为 P12 里 PSG 已静音，峰值只能来自 YM2612；反之 P11 未配置 FM。
两条断言互相独立，任何一条坏掉都会单独变红。
