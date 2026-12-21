# 各核四口径总表

> **本文件由 `python tools/core_verdicts.py --write` 生成，请勿手改。**
>
> 实测方法：`--<core>-exam`（stdout + `emu_log.txt`）、`--<core>-sample`；
> 文档必须是 `docs/<CORE>.md` 或 `docs/<CORE>_*.md`；
> 样例必须是 `samples-tracked` 认可的入库文件或固定输出。

| 核 | 能启动 | 有考卷 | 有样例 | 有文档 | 判定 | 样例来源 |
|---|---|---|---|---|---|---|
| nds | ✅ | ✅ 34 条 | ✅ 指标 21033 | ✅ | **4/4** | `samples/nds-3d.nds` |
| gba | ✅ | ✅ 20 条 | ✅ 指标 30032 | ✅ | **4/4** | `gba/hmds-demo.gba` |
| gb | ✅ | ✅ 36 条 | ✅ 指标 17366 | ✅ | **4/4** | `gba/hmds-gbtest.gb` |
| nes | ✅ | ✅ 20 条 | ✅ 指标 53055 | ✅ | **4/4** | `gba/hmds-nesdemo.nes` |
| md | ✅ | ✅ 102 条 | ✅ 指标 67568 | ✅ | **4/4** | `gba/hmds-mddemo.bin` |
| pce | ✅ | ✅ 14 条 | ✅ 指标 54272 | ✅ | **4/4** | `gba/hmds-pcedemo.bin` |
| wsc | ✅ | ✅ 18 条 | ✅ 指标 30208 | ✅ | **4/4** | `gba/hmds-wscdemo.wsc` |
| sfc | ✅ | ✅ 43 条 | ✅ 指标 50176 | ✅ | **4/4** | `gba/hmds-sfcdemo.bin` |
| n64 | ✅ | ✅ 41 条 | ✅ 指标 34960 | ✅ | **4/4** | `gba/hmds-n64demo.n64` |
| dos | ✅ | ✅ 111 条 | ✅ 指标 2800 | ✅ | **4/4** | `gba/hmds-dosdemo.com` |
| ss | ✅ | ✅ 19 条 | ✅ 指标 35712 | ✅ | **4/4** | `samples/ss-demo.bin` |
| cps1 | ✅ | ✅ 12 条 | ✅ 指标 85760 | ✅ | **4/4** | `samples/cps1-demo.bin` |
| sms | ✅ | ✅ 25 条 | ✅ 指标 43008 | ✅ | **4/4** | `gba/hmds-sms-draw.sms` |
| psx | ✅ | ✅ 11 条 | ✅ 指标 5151 | ✅ | **4/4** | `内置场景` |
| msx | ✅ | ✅ 156 条 | ✅ 指标 473 | ✅ | **4/4** | `内置场景` |
| zx | ✅ | ✅ 163 条 | ✅ 指标 102 | ✅ | **4/4** | `内置场景` |
| neogeo | ✅ | ✅ 7 条 | ✅ 指标 59100 | ✅ | **4/4** | `samples/neogeo-demo.p1` |
| cps2 | ✅ | ✅ 9 条 | ✅ 指标 24204 | ✅ | **4/4** | `samples/cps2-demo.bin` |

## 仍是 3/4 以下的核

**没有。全部 18 个核都是 4/4。**

## 样例的五种形式

| 形式 | 核 | 怎么验证 |
|---|---|---|
| **ROM 文件** | nds gba gb nes md pce wsc sfc n64 dos sms neogeo | `nonUniform > 0` |
| **ROM + 图块伴随文件** | cps1 | `samples/cps1-demo.bin` + `+gfx` |
| **手写 CPU 程序** | ss | `samples/ss-demo.bin`（SH-2 写 VDP2）|
| **最小 ROM + 内置图案** | cps2 | `samples/cps2-demo.bin` |
| **内置场景** | msx zx psx | `lit` / `gpu_px` |

> **4/4 共 18 / 18 个。**
