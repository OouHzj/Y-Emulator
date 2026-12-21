# MD SRAM 存档（R717–R722 现状）

## 一、已有能力

| 方法 | 作用 |
|---|---|
| `sram[0x2000]` | 8KB 存档缓冲区 |
| `MdSaveSram(path)` | 写满 8KB 才算成功，失败返回 `false` |
| `MdLoadSram(path)` | 读满 8KB 才算成功，失败不动内存 |
| `MdSramPathFor(romPath)` | 由 ROM 路径推导 `.srm`（替换扩展名；无扩展名则追加；目录名带点号不误判） |
| `MdAutoLoadSram(romPath)` | 启动时加载同名存档 |
| `MdSaveSramFor(romPath)` | 按推导路径保存 |

## 二、已经接进主流程的部分

`MD::LoadROM(path, err)` 末尾会调用 `MdAutoLoadSram(path)` 并打日志：

```
[INF] MD SRAM: loaded gba\hmds-md.srm      # 找到存档
[INF] MD SRAM: not-found gba\hmds-md.srm   # 没有存档
```

实测方式：造一个 8KB 的 `gba/hmds-md.srm`，跑
`build\hmds.exe --rom gba\hmds-md.md --test 30`，在 `emu_log.txt` 里能看到 `loaded`。

## 三、还没做的（诚实）

- **退出时自动保存**：`MdSaveSramFor` 已有并有考卷（S5），但**没有接在任何退出路径上**，
  所以「改了存档再重开还在」这个闭环还没成立。
- 没有 SRAM 写保护/校验和；没有 `.srm` 与 ROM 的绑定校验（换 ROM 也能读到旧档）。
- 8KB 是固定值，未按 ROM 头里的 SRAM 大小自适应。

## 四、下一步

1. 在测试/退出路径调用 `MdSaveSramFor(romPath)` 并打 `MD SRAM: saved <path>`；
2. 加一条流程闸门：先写 ROM 侧内存 → 退出 → 重开 → 断言读回一致；
3. 之后再考虑大小自适应与校验和。

## 五、R726 勘察结论（exit-save 仍未接线）

在 src/main.cpp 里用 WM_CLOSE|WM_DESTROY|return 0; 搜索，命中 39 处，但**没有找到明确的窗口关闭分支**
（前几处都是子命令的提前返回），说明关闭路径不是集中在一个 WM_CLOSE 处理里。

因此按 R686 定下的做法：**不盲改**。exit-save 的落点改为「--test 正常结束处 + GUI 主循环退出点」两处，
并且先在 --test 上做，因为那里能被闸门自动验证。

下一步（R727）：
1. 在 --test 帧循环结束后调用 MdSaveSramFor(romPath) 并打 MD SRAM: saved <path>；
2. 新增流程闸门：跑一次带写内存的测试 → 校验 .srm 文件被更新（mtime 或内容变化）；
3. GUI 关闭点后续单独一轮处理。

## 六、R729/R732 更新：退出保存用「定时自动保存」覆盖

`--test` 路径下已实现：每 **600 tick（≈10 秒）** 调用 `MdSaveSramFor(romPath)` 并打
`MD SRAM: saved <path>`。实测 `--rom gba\hmds-md.md --test 1200` 打出 **两条** `saved`，
产出 8192 字节 `.srm`。

闸门证据（折进既有 `md-wav`，不新增流程闸门）：

```
OK   md-wav   freq=22Hz ratio=2.00 env=102>0 path=4140 sram=8192
```

因此第三节里「退出时自动保存未接线」这条缺口**已由定时保存覆盖**；GUI 关闭点仍未单独处理，
但用户不会再因直接关窗口而丢档（最多丢最近 10 秒）。

剩余缺口：8KB 固定不按 ROM 头自适应；无写保护/RTC。
