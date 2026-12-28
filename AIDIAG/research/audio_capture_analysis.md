# DC-S5 一代免录像取 PCM：音频监听/采集链路静态分析

日期：2026-12-28  
分析对象：官方 `S5___V29.bin`（SHA-256 `b2ec4aeec209693b874df8dfdf11fc85b38fa4675b44ec554b7a167f430827e1`）

解包产物与哈希：

| 文件 | VA 映射 | SHA-256 |
|---|---|---|
| `official_v29/03_program.bin` | `VA = 0x06280000 + 文件偏移` | `fc496d62a91f6e9b1b84807183bb805bc546c9105d2938546b58a66ad9d132fe` |
| `07_postboot3.bin` | `VA = 0x07707000 + 文件偏移` | `435f3b6a4f2f3368107885025dc698acc333f6f048875727bed25b93d49b4dbc` |
| `05_postboot1.bin` | `VA = 0x07267000 + 文件偏移` | `e14b32e80c50d52e39edd6f7b725aba34b9f0a4ee12ad38987593f5cc8a8ec5f` |
| `09_postboot5.bin` | `VA = 0x07f07000 + 文件偏移` | `8912a67ac38cba6edd4f15810322dd0142f3497c20cb077dbfaa203001896286` |

本文只给出静态反汇编证据；没有声称已在真机上完成取音验证。

---

## 1. 结论摘要

1. **`AVIO_AUDIO_mon_out_start` 不是麦克风采集入口。**
   - 它把 `{base_adr, buf_size, page_size, func}` 交给 `0x064A5D18`。
   - `0x064A5D18` 与 `AVIO_AUDIO_Play_Start (0x064A5808)` 共用，最终经 `0x064C034A -> 0x064BD750 -> 0x064CC884/0x064CC90C` 写 **`0x7C140618` / `0x7C14061C`** 等播放/监听输出 DMA 寄存器。
   - QEMU `pvc03v.c` 对 `0x7C140618/0x7C14061C` 的注释为“source PA / byte length”（PCM 输出 DMA 源地址与长度）。
   - 因此它属于音频输出/监听播放路径，不能作为“从机身麦克风读 PCM 到 CPU”的入口。

2. **`AVIO_AUDIO_mon_out_rec_init/start/stop` 也不是 PCM 采集启动。**
   - `0x064B0FFE` 构造的配置正常会设置跳过采集 DMA 的标志（配置块 `+0x1a`），`0x0649D082` 在该标志下直接走 `0x0649D162` 的跳过分支。
   - `0x064B10CC` 调用点在 `0x063BB708` 传入的第 4 个参数实际是数据表指针 `0x06F49948`，不是函数指针；这也反证该路径不注册采集回调。

3. **真正能取 PCM 的是 `AVIO_AUDIO_Rec_Init` → `AVIO_AUDIO_Rec_Start` 路径。**
   - 初始化：`0x064A563A` 调 `0x0649CD50` / `0x0649CE0C`（后者为内部 `avio_audio_rec_init`，内部会调用 `CDC_RecInit 0x0647BCB0`）。
   - 启动：`0x064A56D2` 调 `0x0649D082`（内部 `avio_audio_rec_start`）→ `0x064BD9EA` → `0x064CC4A6` 写采集寄存器 `0x7C140604..`，并设置 `0x7C140600 = 1`。
   - 回调：IRQ 176 的处理链 `0x0649721E -> 0x064BD9CA` 读取 `0x7C1407D0` 等状态，非零时调用回调槽 `0x08AB42FC` 中登记的函数。
   - 数据由硬件 DMA 写入调用方提供的 `base_adr` 环形缓冲区；回调本身是通知，不是把 PCM 作为参数传入（电影路径回调忽略传入的 r0）。

4. **调用方已确认：** `07_postboot3` 在 `0x0774451C` 调 `Rec_Init`，在 `0x0774453C` 调 `Rec_Start`。这是录像启动路径的一部分，但底层 `Rec_Init/Start` 本身没有检查“是否正在录像”；能否在拍照/待机下独立调用仍需实机验证音频子系统前提。

---

## 2. 目标函数签名

### 2.1 `AVIO_AUDIO_Rec_Init` (`0x064A563A`)

```c
void AVIO_AUDIO_Rec_Init(uint32_t SampleFreq,
                         uint32_t BitDepth,
                         uint32_t FilMode,
                         uint32_t FadeIn);
```

- 日志字符串：`AVIO_AUDIO_Rec_Init(SampleFreq:%d, BitDepth:%d, FilMode:%d, FadeIn:%d)`。
- 先调用 `0x064B0E14(SampleFreq, BitDepth)` 把二者写入 RAM `0x0631AE66`。
- 清空 32 字节配置块后：
  - `config+0x00 = SampleFreq`
  - `config+0x04 = BitDepth`
  - `config+0x08 = 0x064786A4(0)`（模式相关值）
  - `config+0x0C = FilMode`
  - `config+0x10 = (uint8_t)0x064786E2()`（模式 1..7 返回 1，否则 0）
  - `config+0x14 = 0x064786CE()`（代码传入 `CDC_RecInit` 的 `mic_type` 参数）
  - `config+0x18/0x19`：当 `FilMode==0`、`mic_type ∈ {0,1,7}`、且 `SampleFreq & 0xf != 1` 时为 `1`，否则为 `0`
  - `config+0x1A/0x1B/0x1C = 0`
- 调用顺序：`0x0649CD50(config)` → `0x0647AC2A(1)` → `0x0649CE0C(config)`。
  - `0x0649CD50` 把 32B 配置拷到 `0x08B4F398`，并写 `[0x08A94FDC]=1`。
  - `0x0649CE0C`（`avio_audio_rec_init`）把配置拷到活动块 `0x08B4F378`，并配置音频硬件/编解码器（`CDC_RecInit`）。

### 2.2 `AVIO_AUDIO_Rec_Start` (`0x064A56D2`)

```c
void AVIO_AUDIO_Rec_Start(uint32_t base_adr,
                          uint32_t buf_size,
                          uint32_t page_size,
                          void (*callback)(uint32_t),
                          uint32_t FilMode);
```

- 日志字符串：`AVIO_AUDIO_Rec_Start(base_adr %x, buf_size %x, page_size %x, FilMode %x)`；日志只打印第 1、2、3、5 个参数（第 4 个 callback 不打印）。
- 先调用 `0x0649D68A()`：若状态 `0x08A95044[1]` 非零，清掉并调用 `0x064BD60E`（清硬件启动位）。
- 构造 `{base_adr, buf_size, page_size, callback}` 后调用 `0x0649D082`。
- `0x0649D082`（`avio_audio_rec_start`）：
  - 若活动配置 `0x08B4F378 + 0x1A` 或 `+0x1B` 非零，跳到 `0x0649D162`，**不启动采集 DMA**（电平显示/`mon_out_rec` 路径使用此分支）。
  - 否则把 `page_size`、`buf_size` 非零检查后交给 `0x064BD9EA`。
- `0x064BD9EA` 把 callback 写入全局槽 `0x08AB42FC`，配置定时器通道 `0x0D`，构建底层参数后经 `0x064BD5F2` 进入 `0x064CC4A6` 写采集寄存器并启 DMA。

### 2.3 `AVIO_AUDIO_Rec_Stop` (`0x064A5724`)

```c
void AVIO_AUDIO_Rec_Stop(uint32_t FilMode);
```

- 日志字符串：`AVIO_AUDIO_Rec_Stop(FilMode %x)`。
- 调 `0x0649D67C`：
  - 若全局 `0x08A95044[0]==0`：返回 0 → 调 `0x0649D174`（`avio_audio_rec_stop`），再 `0x0647AC2A(0)`。
  - 若 `[0]==1`：置 `0x08A95044[1]=1`（stop request）后直接返回；`0x0649D55C` 的周期逻辑会看到该请求并再次调用 `Rec_Stop`。
- `0x0649D174` 的清理顺序（经 `0x064BDAD0` 等）：
  - 停定时器通道 `0x0D`（`0x06554D28(0x0D)`）；
  - **清回调槽 `0x08AB42FC = 0`**；
  - 调 `0x064BD60E` 清 `0x7C140600` 和全局 `0x90D8718`；
  - 清状态 `0x08A95044+2`，执行 `0x0647BDC2` 等音频收尾。
- 未找到对 `0x08A95044[0]` 的写者（只有 6 处读/写 `+1/+2` 等）；该 active 位在正常录像路径是否恒为 0 仍需实机确认。

### 2.4 `AVIO_AUDIO_mon_out_start` (`0x064B0EBA`)

实际为 6 参数接口（`mon_type` 不在参数表里）：

```c
void AVIO_AUDIO_mon_out_start(uint32_t SampleFreq,
                              uint32_t BitDepth,
                              uint32_t base_adr,
                              uint32_t buf_size,
                              uint32_t page_size,
                              void *func);
```

- `mon_type` 由内部 `0x0659864A` 从 `0x08A9D944 + 0x2C` 读取后仅用于日志。
- 调用 `0x064A5C76(&cfg)`，再调用 `0x064A5D18(&{base_adr,buf_size,page_size,func})`。
- 两个调用点（`0x065986E8`、`0x065988AA`）的 `func` 都是 0；`AVSYNC_audio_monitor_out (0x065987F8)` 会周期性把状态块 `[+0x34..+0x44]` 作为参数传入。
- 与 `AVIO_AUDIO_Play_Start` 共用 `0x064A5D18` → `0x064C034A` → `0x064BD750` → `0x064CC884/0x064CC90C`，写 `0x7C140618`（PCM 源地址）/`0x7C14061C`（长度）等播放 DMA 寄存器。

---

## 3. 采集数据与回调

### 3.1 IRQ 176 注册/回调链

- program 的 `0x063B5400` 附近用 `0x065DD09C(id, {ctx, handler})` 逐个注册中断处理函数：
  - 表大小上限 `0x1C0`（448），与 GIC INTID 数一致。
  - 在 `0x063B5708` 从字面量池 `0x063B58B8` 取 `0x0649721F`（Thumb 入口 `0x0649721E`），随后 `0x063B5710 movs r0,#0xB0` 注册到 **ID 0xB0 = 176**。
- `0x0649721E`：直接跳 `0x064BD9CA`。
- `0x064BD9CA`：
  1. 从 `0x08AB42FC` 取 callback；为 0 直接返回。
  2. 调 `0x064BD8AC`（`0x064CC9A8`）读取状态：
     - `status[0] = *(uint32_t *)0x7C1407D0`
     - `status[1..7] = *(uint32_t *)(0x7C140824..0x7C14083C)`
  3. 若 `status[0] != 0`，调用 `callback(status[0])`。
- 回调运行在 IRQ 上下文（同侧 `0x065477BC` 检查 `in_isr (0x068F8DB8)` 选择队列发送接口），因此回调必须极短且不可阻塞/分配/打日志。

### 3.2 实机确认结果（第五轮，AIDIAG2）

- **`0x7C1407D0` 已确认是当前页地址**：回调参数 `r0` 从 `base` 起每次增加 `page_size=0x800`（实测前四次为 `base+0x0/+0x800/+0x1000/+0x1800`），2.022 秒共 378 次回调。
- 环形缓冲页写入与回调同步：1 MiB 缓冲配 `0x800` 页，本次约写入 379 页数据（最后非零字节 `0xBD97E`），未回绕；回调次数与数据量接近，一页一次通知。
- `0x7C140824..0x7C14083C` 7 个状态字的含义仍未确认；当前消费回调没有使用它们。本次未观察到回调丢失或重复的直接证据。

### 3.3 采集寄存器写入

`0x064CC4A6`（由 `0x064BD5F2` 调用）写：

| 寄存器 | 写入值 |
|---|---|
| `0x7C140604` | `base_adr` |
| `0x7C140608` | `buf_size` |
| `0x7C14060C` | `2` 或 `4`（由 `mic_type` 计算的通道/字节模式，见 `0x0649D082`） |
| `0x7C14066C` | 由局部配置拼接的控制位 |
| `0x7C140670` | 配置控制位 |
| `0x7C1407D4` | `page_size` |
| `0x7C1407D8` | `buf_size / page_size`（页数，`u16`） |
| `0x7C140804..0x7C14081C` | 7 个通道/字段（当前构造为零） |

随后 `0x064BD5F2` 写 `0x7C140600 = 1` 与 RAM `0x90D8718 = 1`；`0x064BD60E` 将二者清 0。

---

## 4. 电影录制路径的缓冲与格式

### 4.1 真实调用点（`07_postboot3.bin`）

`0x0774441C`（由 `0x07744BEC` 的主状态机调用）→ `0x0774451C / 0x0774453C`：

- `Rec_Init` 实参：
  - `SampleFreq = 0x07745C6A()`：配置字段 `[+4]==1` 时返回 3，否则 2。
  - `BitDepth = 0x07745C5A()`：配置字段 `[+8]==1` 时返回 1，否则 0。
  - `FilMode = 0`
  - `FadeIn = 0x0786437A()`（0 或 1）
- `Rec_Start` 实参：
  - `base_adr = 0x0773EBD8(0)` 查表得到的 `arena + 0x48000`
  - `buf_size = 0x0773ED62(0) = 0x24000`（147,456 B）
  - `page_size = *(uint32_t *)(0x0B3C94E8 + 0x6C)`（或状态块偏移；初值见下）
  - `callback = 0x077443E9`（Thumb 入口 `0x077443E8`）
  - `FilMode = 0`（栈上第 5 参）

### 4.2 缓冲来源和 4 MiB arena

`0x0773E804`：

1. 调 `0x067E2E80(0x400000, 7, 0)` 申请 4 MiB DRAM（与 Luminol `S5HeapSvc` 底层同一个官方分配器 `0x067E2E80`）。
2. 用 `0x067E30C8` / `0x067E310C` 取地址与大小，写入调用方传入的 `struct {addr, size}`。
3. `0x0773E86E` 从该 arena 切分缓冲并初始化 `0x0B3D5A30` 的表：
   - 四个 0x24000 流缓冲：`A`、`A+0x24000`、`A+0x48000`、`A+0x6c000`（`A` 是 4 MiB base）
   - 另有 LPCM 编码用大缓冲（地址 `A+0x6c000`，大小随配置）
   - `Rec_Start` 使用 **idx 0 = `A + 0x48000`，大小 `0x24000`**
   - `AVD_getAudioBufferInfo`（`0x0775D85E` 调用 `0x0787F17A`）用 **idx 2 = `A + 0x6c000`**

`0x0B3D5A30` 表项中，地址/size 数组按 4 个 stream 索引取；抓取路径的 idx 0 是：

- 地址：`A + 0x48000`
- 大小：`0x24000`

### 4.3 page_size

`0x07744ADE..0x07744B1A` 根据音频配置写状态块 `0x0B3C94E8+0x6C`：

- 基础：`0x800` 或 `0x1000`（由 `0x06478972(0x400,0)==0x1000` 判断）
- 若录音配置 `[+8]==1`：
  - `[+4]==0` → `0xC00`
  - `[+4]==1` → `0x1800`

因此可选页大小为：`0x800`(2048)、`0xC00`(3072)、`0x1000`(4096)、`0x1800`(6144) 字节。

### 4.4 格式线索与实机确认

静态线索：

- `0x06478972`（日志名 `AVIO_AUDIO_GetInputDataByte(sample, bitdepth)`）只是尺寸计算函数，不取数据：
  - `BitDepth` 枚举 0 → 每样本 2 字节，枚举 1 → 每样本 3 字节（即 16/24-bit）。
  - 通道/字节乘数由 `0x06478956()` 按 `mic_type` 返回 2 或 4。
  - 公式：`size = sample_count × (2 或 3) × (2 或 4)`。
- `SampleFreq` 枚举 2/3 对应 `0x0649CE0C` 中的两个时钟分支（2 → `0x30`，否则 `0x10`）。
- `AVC_CapStart[LPCM]` 日志附近出现 `SampleCnt = 0x600 (1536)`；与页大小 `0x1800 (6144) = 1536 × 4` 吻合。

第五轮实测（创意视频待机，`SampleFreq=2, BitDepth=0, FilMode=0`）：

- 有效数据约 776.6 KB / 2.022 s ≈ 384,060 B/s = **48,000 × 4 声道 × 2 B**。
- 寄存器 `0x7C14060C=4`；故实测格式为 **48 kHz、16-bit signed little-endian、4 声道交错（8 B/帧）**，`SampleFreq=2` 即 48 kHz、`BitDepth=0` 即 16-bit。
- 1 MiB 缓冲、页大小 `0x800`（2048 B）时每页 256 帧；约 379 页数据无溢出/回绕。
- ch0/ch1 为主麦克风左右声道语音（相关度 0.958，语音段 0.70–1.85 s）；ch2/ch3 逐样本完全相等且电平比 ch0 低约 41 dB（备份/串扰通道），主取音只用 ch0/ch1。
- 详细日志、哈希及试听 wav 见 `../real/test05/结果.md`。

### 4.5 回调后的消费方式

- 电影路径回调 `0x077443E8`：
  - 固定写全局描述符 `0x0B3DA38C`：`[+4]=0x2004`、`[+8]=0x4001A`、`[+0x10]=0`；
  - 调 `0x065477BC`（`in_isr` 检查）；
  - 通过队列 id（`0x07864736` 取 `[0x0B3C97CC]`）把描述符投递给任务：
    - ISR 分支经 `0x07311CE0 -> 0x065968D4`；
    - 非 ISR 分支经 `0x07311D28 -> 0x0657B7F4 (psnd_dtq)`。
  - 回调**忽略** IRQ 处理链传入的 r0（即 `[0x7C1407D0]` 的值）。
- 这说明底层回调只负责“通知数据就绪”，实际 PCM 由消费任务从 `base_adr` 环形缓冲读取。第五轮 AIDIAG2 实测确认回调参数就是刚就绪页的地址（`base + 页号×page_size`），消费方可用该地址定位数据页。

---

## 5. 与 Luminol 插件结合时的边界

- Luminol 插件可以直接以函数指针形式调用固件函数（`burst.c`、`cn_lang.c` 等有先例）。
- `S5HeapSvc::alloc(size, 128/4096)` 底层同样走官方 `0x067E2E80` DRAM 分配器（Bank 0 Cached 16 MiB slab），可申请连续缓冲；DMA 写入后 CPU 读取需考虑 cache 维护（`S5SysSvc::dcache_clean_inv`）。
- 独立调用 `AVIO_AUDIO_Rec_Init/Start` 的前提已在创意视频待机（`rec=0, vid=1`）由第五轮实测确认：
  1. `Rec_Init(2,0,0,0)` 后活动配置 `+0x18/+0x19=1`、`+0x1a/+0x1b=0`；未录像时音频 ADC/codec/时钟可独立工作。
  2. `Rec_Start` 后 `0x7C140600=1`（硬件运行标志 `0x090D8718=1`），回调槽登记成功并按页回调。
  3. 停止一次成功清除 `hw/slot/0x7C140600`；回调运行在 IRQ 176 上下文，插件卸载前仍须确认停止完成且回调槽为 0。
  4. `0x08A95044[0]` active 位写者仍未定位；`Rec_Stop` 的 deferred 分支未触发，未单独验证。
  5. 不得与录像/电影录音路径同时使用：两者共享配置块 `0x08B4F378`、回调槽 `0x08AB42FC`、定时器通道 0x0D 和采集寄存器。
  6. P 档待机是否同样允许独立采集尚未实测；第五轮只验证了创意视频待机。

## 6. 下一步建议

静态与硬件语义确认已完成，后续转向正式插件与验收：

1. **现场验收**：确认第五轮两步 UI 提示、试听 `real/test05/mic_ch01_48k.wav` 是否听清短语、无新 MOV、原厂电平条正常、测试后拍照/录像/休眠/卸载正常。
2. **正式取音插件**：只使用 ch0/ch1（48 kHz/16-bit LE），按页消费环形缓冲并维护读指针；保留 REC 检查、用户主动触发、短时采集、可取消、不联网、不自动录音；离线补测页边界、缓冲回绕、序号连续、超时、卸载/关机清理。
3. **安卓传输**：独立取音验收通过后再做最小传输原型；3.5.0 网络单帧上限 4096 字节，需留协议头和序号。
