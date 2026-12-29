# DC-S5 相机参数、波形/亮度数据与 AI 识图研究结论

> **后续实测**　横拍方向、实测字段可信度和视频 QID 已有[更新结论](噜咪研究成果.md)。下文保留早期研究基线。

日期：2026-12-28
研究基线为 `65e5e1e`，以下测试记录来自加入噜咪 HUD 之前的 CTX1 开发版。
目标机身：Panasonic LUMIX DC-S5（MC801，官方固件 V2.90）
固件分析基准：

- `03_program.bin` SHA-256：`fc496d62a91f6e9b1b84807183bb805bc546c9105d2938546b58a66ad9d132fe`，加载基址 `0x06280000`
- `07_postboot3.bin` SHA-256：`435f3b6a4f2f3368107885025dc698acc333f6f048875727bed25b93d49b4dbc`
- `05_postboot1.bin` SHA-256：`e14b32e80c50d52e39edd6f7b725aba34b9f0a4ee12ad38987593f5cc8a8ec5f`

> 本文汇总当前对机身参数的读取实现、已验证/待验证结论、硬件 WFM/3A 数据瓶颈、内录 RAW 可行性、AI 识图/人机交互设计方向，以及真机探针抓取计划。除特别注明外，地址/编码来自官方 V2.90 固件反汇编；模拟测试只能证明实现和协议，不替代真机数值核对。

---

## 1. 当前实现：CTX1 相机数据协议

### 1.1 协议与握手

- 相机端 `AIDIAG/Luminol/plugins/aimic.c` 在原有语音协议上增加：
  - 新握手：手机发送 `S5Q3` + 配对码，相机回复 `RDY2`；旧 `S5Q2/S5AI/RDY1` 保持兼容。
  - 语音帧 `S5V1` 前可发送 `CTX1` 帧：
    `CTX1`（4 字节 ASCII）+ `LE32 payload_len`（上限 2048）+ UTF-8 JSON。
  - 手机 `Receiver.java` 收到 `CTX1` 后暂存为本次问答的 `context`，随后 `assistant.ask(wav, context)`，问答结束后清空。
- 兼容行为：新版插件接受旧手机的 `S5Q2/S5AI`，不发送快照。新版手机问答使用 `S5Q3`，仅接收录音使用 `S5A3`，不自动降级到 0.4 插件。握手成功后若无 `CTX1`，手机按纯语音问答处理。
- 当前 `ctx_frame` 为 1536 字节，模拟数据 payload 969 字节；若后续加入景深图/直方图等字段，需要同步扩容协议上限与 `ctx_frame`。

### 1.2 已发送字段与地址

| JSON 字段 | 来源地址（V2.90） | 类型/编码 | 含义 |
| --- | --- | --- | --- |
| `av` | `0x08B44746 + 0` | s16 Q8 APEX | 实测光圈 Av |
| `tv` | `0x08B44746 + 4` | s16 Q8 APEX | 实测快门 Tv |
| `sv` | `0x08B44746 + 6` | s16 Q8 APEX | 实测感光度 Sv |
| `sav` | `0x08B44272 + 8` | s16 Q8 APEX | AE 目标 Av |
| `stv` | `0x08B44272 + 0` | s16 Q8 APEX | AE 目标 Tv |
| `ssv` | `0x08B44272 + 0x36` | s16 Q8 APEX | AE 目标 Sv |
| `out6` | `0x08B44272 + 0x12` | u16 | 慢快门取景标志 |
| `ib` | `0x08B44242` | s16 | ISO 基准（Sv 对应 ISO 100） |
| `uiso` | `0x08CC4B6A` | u8 | 0=自动 ISO，非 0=手动 |
| `st` | `0x08CC1864` | u8 | 照片格调 ID |
| `foc` | `0x08B46B54` | u32 mm | 对焦距离 |
| `lens` | `0x090C66D4` | u8 | 电子镜头/卡口通信标志 |
| `vid` | `0x0B397588` | u8 | bit2=视频/创意视频模式 |
| `rec` | `0x0B3939D8` | u8 | 正在录像 |
| `scr` | `0x0B392E98` | u16 | 屏幕状态，`0x1001`=LiveView |
| `fps` | `0x08B44240` | u16 | 实时取景帧率（避免按 u32/相邻地址读入 ISO 基准） |
| `prog` | `0x090C694C` | u8 | 程序模式：`0x10`=A，`0x11`=S，`0x12`=M，其他暂按 P/iA |
| `mm` | `0x090C7144` | u8 | 测光：0=点测，1=中央加权，2=多重，3=高光加权 |
| `fm` | `0x090C946F` | u8 | 对焦模式原始值（`0x090C9408+0x67`） |
| `fmf` | `0x090C946A` | u8 | 对焦模式标志（`+0x62`） |
| `af` | `0x090C9475` | u8 | 对焦区域模式原始值（`+0x6D`，非早期笔记的 `+0xBF`） |
| `afx/afy/afw/afh` | `0x090C7A60..6E` | Q8 归一化 | 活动对焦框：frame_w(+0)/frame_h(+4) 为 u32，x/y/w/h(+8/A/C/E) 为 u16，按 `(coord<<8)/frame_dim` 计算 |
| `afst` | `0x08B2638C` | u16 | AF 状态位（目前解码 bit7=AF 完成，bit1=合焦；全部位语义待真机核对） |
| `wm` | `0x090C9453` | u8 | 白平衡模式（`+0x4B`）；EXIF 路径 12=自动、13=手动 |
| `ws` | `0x090C9454` | u8 | 白平衡子模式（`+0x4C`） |
| `wba` | `0x08B443E6` | s8 | 已应用的 WB 偏移 A-B |
| `wbg` | `0x08B443E7` | s8 | 已应用的 WB 偏移 G-M |
| `focal` | `0x090C6700` | u16 mm | 当前焦距 |
| `fmin` | `0x090C67B2` | u16 mm | 变焦范围最小焦距 |
| `fmax` | `0x090C67B0` | u16 mm | 变焦范围最大焦距 |
| `maxap` | `0x090C66C4` | u16 Av | 镜头最大光圈（变量光圈变焦时是否随焦距变化待真机核对） |
| `lensn` | `*(u32*)(0x08E21ED8+8)+7` | ASCII | 镜头名称（ROM 指针做 DRAM 范围检查，最多 44 字符） |
| `isox` | `0x08B446F8` | u32 | 直接数值 ISO |
| `tvx` | `0x08B44318` | u32 | 实时快门编码：`bit31=1` 时 `(mag)/10` 秒，否则 `10/mag` 秒 |
| `aedev` | `0x08B44266` | s16 Q8 EV | AE 偏差（目标 BV-实测 BV），1/256 EV |
| `ev` | `0x064A4F34(0x090C9408)` | s16 Q8 EV | 固件函数计算的综合 EV 值；Host 测试为 0，真机待核对 |
| `z` | `*(u32**)0x08B44718` | 576 hex 字符 | 144 区 12×12 亮度，u32[144] clamp 到 0..65535，范围校验后读取 |

补充：

- `ev` 的实现：`0x064A4F34` 组合 `0x064A4ED4`（读 `+0x209` 的 0..12 索引，±1 EV 表）和 `0x064A5542`（读 `+0xA6` 选择 `+0xB7`/`+0x258` 后走 0..0x1F 表）；具体合成含义、大范围 ±EV 表示待真机扫描曝光补偿验证。
- 机身数据读取前会 `dcache_clean_inv` 多个相关地址块（AE 区、镜头结构、设置块、镜头表、OSD 状态、AF 框、AF 状态等），确保本地缓存不陈旧。
- 当前对焦模式手机端映射（由 EXIF 路径推得）：`raw 4 + flag` → AF-S/Auto；`raw 5 + flag` → AF-C/连续；`raw 6` → AF-F；其他 → MF。**外部参考项目 `lumix-s5-all-in-one` 报告 `0x090C946F` 的实测值为 3=MF、5/6=AF-C、其余=AF-S**，两者存在口径差异，已列入必测探针清单（见 §5）。

### 1.3 照片格调 ID 参考

V2.90 已整理映射（来自 `POSTBOOT_IMAGING_VIDEO_LENS.md`，部分值仍有未命名区间）：

| `st` | 名称 |
| ---: | --- |
| 0 | Standard |
| 1 | Vivid |
| 2 | Natural |
| 3 | Monochrome |
| 4 | L.Monochrome |
| 5 | Scenery/Landscape |
| 6 | Portrait |
| 9 | Like709 |
| 10 | V-Log |
| 11 | V-Log L |
| 12 | Like2100 (HLG 视频) |
| 13 | L.Monochrome D |
| 14 | Flat |
| 15 | Cinelike D2 |
| 16 | Cinelike V2 |
| 17 | HLG Photo Standard |
| 18..22、24..27 | HLG Photo 变体，尚未逐一命名 |
| 23 | HLG Photo Monochrome |
| 28 | L.ClassicNeo |
| 29 | L.Monochrome S |
| 30..39 | My Photo Style 1..10 |

Log/HLG 判定辅助函数：`is_vlog_style 0x066A07F4`（10/11）、`is_hlg_photo_style 0x066A07E6`（17..27）、`is_hlg_style 0x066A2034`（HLG Photo + 12）。

---

## 2. 已验证的构建与模拟测试

当时的开发改动：

- `AIDIAG/Luminol/plugins/aimic.c`
- `AIDIAG/Luminol/tests/test_aimic_host.c`
- `AIDIAG/Voice/android/src/DeepSeek.java`
- `AIDIAG/Voice/android/src/Receiver.java`
- `AIDIAG/Voice/android/src/LinkService.java`
- `AIDIAG/Voice/tests/Client.java`

已完成验证：

1. **Host ASan/UBSan 模拟器**：`dev/test-host.sh` 构建通过；`run_loopback.sh` 通过两轮录音/问答/朗读协议测试，相机数据 payload 长度 969 字节。
2. **Android 真机回环**：通过 `adb shell app_process` 在 PKG110 手机上运行 `Client`，`PASS camera context received (969 bytes)`，录音、`ANS2/ERR2`、朗读与异常路径全部通过。
3. **Java 离线解析/提示词**：`TestDescribe` 成功编译并对模拟 CTX1 输出中文解释，包含程序模式、镜头/焦距、对焦/对焦框/AF 状态、白平衡偏移、直接 ISO/快门编码/AE 偏差、12×12 亮度网格。
4. **ARM 插件 Gate 3**：`AIMIC.S5P` 构建通过：`payload=11880 B, bss=2396 B, relocs=442, total=13680 B, FPU=NEON-VFPv4(softfp), Zero-ARM-BLX=OK, max_stack=240 B`。
5. **构建产物/部署记录（开发版）**：
   - `build/AIMIC.S5P` 与卡上 `E:\MODS\AIMIC.S5P` SHA-256：`ade97d219940bcfe60fef24bdb23c34b4badbe69df60111d0634cd1c4cfee98f`
   - `build/S5Voice-dev.apk` SHA-256：`b36002c2355b052e987b7df3c0eef2813382c3566d53bbe712e3d31aafa3e205`，已安装 `cn.s5.voice.dev`
   - 原始 0.4 备份仍在 `firmware_backup/AIMIC-0.4.S5P`（`f14b1671...`）和 `AIDIAG/Voice/dist/`。

> 上述验证均基于模拟/回环；真机需核对新增地址读取值是否与屏幕/菜单一致，尤其是 `fm/fmf/af/afx..afh/afst/wm/ws/ev/aedev/maxap/lensn`。

---

## 3. AI 识图与人机交互设计结论

### 3.1 Log 曲线下的硬规则（已确定）

用户明确要求：

> 使用 Log 曲线时，曝光以波形/亮度分区数据为准；画面仅用于构图建议。

实现规则：

- 识别 Log/Log-like 格调：V-Log（`st=10`）、V-Log L（`11`）、Like2100 HLG（`12`）、HLG Photo（`17..27`）。
- 在识图请求中携带 `log_mode=true`、`exposure_source="waveform_zone_ae"`、`image_role="composition_only"`。
- 提示词硬约束：
  - 画面只判断主体位置、人物朝向、背景杂乱、地平线、边缘裁切、遮挡、构图平衡；
  - 禁止根据缩略图判断曝光、亮度、对比度、饱和度、偏色；
  - V-Log/HLG 画面发灰、低对比、低饱和是曲线表现，不是曝光错误；
  - 曝光建议必须来自 144 区亮度、实测曝光 `av/tv/sv`、AE 目标、`aedev`、`ev`、ISO/快门/光圈、测光模式；
  - 画面与遥测冲突时以遥测/分区的结论为准。
- 输出拆成 `exposure`（遥测来源）与 `composition`（画面来源），手机端分卡显示；相机 HUD/语音只用短句。
- 非 Log 格调下识图可以辅助判断曝光/色彩，但与机身实测冲突时仍以实测为准；Monochrome 不应建议提高饱和度。

### 3.2 图像来源路线

1. **MVP：手机相机/相册图片**（无需改相机插件）——先验证识图提示词与手机 UI；
2. **正式：相机实时缩略图**——插件从 `ccd_mon_out->sMon8x8YcInfo` 抓低分辨率线性 YUV，通过 `aimic` 新增 `IMG1` 帧发送给手机；手机转 JPEG 后与 `CTX1` 一起请求识图 API；
3. **拍后点评**——通过静态照片管线/`photo_register` 或 LUMIX Lab 相册缩略图/JPEG 通道取得刚拍照片。

### 3.3 交互方向（已讨论，待实现）

- “AI 看一眼”按钮 / 语音问答：抓当前缩略图 + 当前参数 → 识图 API；
- 拍前预览与拍后点评；
- 手机实时缩略图叠加九宫格、AF 框（用 `afx/afy/afw/afh`）、亮度分区/直方图；
- 视觉挑战/构图评分；
- 场景识别 → 参数/LUT/白平衡建议；
- 连续追问（保留最近 1–2 张图与回答）；
- 语音场记/拍摄复盘（缩略图 + 参数 + 语音转文字）；
- “AI 描述画面”朗读模式；
- 结构化输出（`subject/exposure/composition/settings/short/detail`），短句用于相机 HUD/朗读。

### 3.4 图像与参数对齐要求

- 每次图像抓取与 `CTX1` 快照带同一时间戳/序号，避免画面与参数错位；
- 图片建议压到长边 512–768px JPEG（q70–80，约 50–100KB），按需触发，不连续上传视频；
- 提示词说明图像是 LiveView 低清缩略图还是最终照片、相机画幅/格调；低清图不用于判定锐度/噪点；
- 识别错误/无图时回退到纯遥测建议。

---

## 4. 硬件 WFM / 3A 统计数据：现状与瓶颈

### 4.1 硬件 WFM 无数据回读

结论：**不能直接读取硬件 WFM 的逐列/直方图数值**。

证据链：

- `AVIO_SetWfm (0x0678DA82)` → `0x0678D93E` → `0x0658BE58 / 0x0658C04A` → `AVIO` 统一命令分发 `0x06482A18` 的 `0x1E/0x20` 命令；
- 固件只暴露模式、尺寸、位置、透明度、开关、颜色等**配置写入**；
- 状态变量 `0x08AB4D0C`、`0x09119670`、`0x08A9D560` 只反映配置/开关，没有逐列波形或直方图 bin 数组；
- WFM 在 AVIO 显示合成侧直接绘制到 LCD/EVF/HDMI 的 WFM/Overlay 平面，没有 DDR 结果缓冲区或数据 DMA/readback 命令；
- `SCREEN_GRAB`/截图只能拿 OSD 显示缓冲的图像（且未必包含硬件 WFM 平面），不是数值且不适合实时分析。

因此 Log 模式下当前用 **144 区亮度 + AE/曝光参数**作为波形代理；后续目标是把下面的硬件统计或软件波形接入 `CTX1`。

### 4.2 硬件 3A 统计/直方图 SRAM（可读路径已定位，目的/布局待探针）

- 统计读取函数：`0x0678C820`，包装函数 `0x0676A990`；
- 源 MMIO：
  - `0x7C196500`（色彩/亮度直方图与多区统计）
  - `0x7C18B900`（AE/AWB/AF 统计与直方图）
- 描述符（`r0`）字段：
  - `+0x00` / `+0x04`：统计源选择
  - `+0x08`：每行字节数（`u16`）
  - `+0x0A`：行数（`u16`）
  - `+0x0C`：DDR 目标地址（`u32`）
- 可见调用点：`0x06728922`、`0x06782DB8` 等；调用者构造栈上描述符。
- **未解决**：实际 DDR 目的缓冲区地址、直方图 bin 数/布局、统计类型（YC/RAW/AE）、更新时序、与 Log/WFM 的关系。
- 抓取方法：Hook `0x0678C820` / `0x0676A990` 记录描述符和 `dst` 指针，采样目标缓冲区前 64B/CRC/变化率，只在描述符变化时写日志；之后反解布局并与 144 区/硬件 WFM 对照。

### 4.3 `sMon8x8YcInfo` 线性监看流（软件波形候选）

- V71 静态复核修正了旧笔记的正负号。MC801 V2.90 的 `0x06704DFE` 加载 `0x08C4EA34`，传给 `0x067032C8` 填写 0x1D8 字节。随后 `0x06704E1C` 加载同一个地址，`0x06704E3A` 调用调试包装器 `0x067AA9BE`，后者把同样长度的结构复制到 `0x08C4E738` 供打印。后者仅是调试副本，不应用作实时来源。
- 格式化函数 `0x067A88B8` 将 r6 设为结构基址 + 0xD4。在 `0x067A8EEE` 开始使用 **负偏移** −0x68、−0x64 等取值。下表均以原始结构基址 `0x08C4EA34` 为准。取值含义有静态证据，真机是否持续更新仍待验证。

| 字段 | 结构偏移 |
|---|---|
| unMonImageId | +0x0C，u16 |
| ulSizeH / ulSizeV / ulLineOffset_byte | +0x6C / +0x70 / +0x74 |
| ulWriteAddr_lsi / ulWriteAddrC_lsi | +0x78 / +0x7C |
| eFormat / eBitSize / eCompress | +0x80 / +0x84 / +0x88 |
| pWriteBuffer | +0x94，仅作描述符记录，不解引用 |

V71 不挂接打印函数，先检查描述符边界，再按严格条件读取少量样本。格式枚举、UV 顺序、是否分块、缓存同步及相对 View Assist 的位置都未验证。详见[视觉实测](../Voice/视觉诊断V71.md)。

### 4.4 144 区亮度语义（待标定）

- `*(u32**)0x08B44718` -> `u32[144]`（12×12）。
- 未确认：数值是线性亮度还是经过 gamma、空间方向/旋转、更新帧率、与 V-Log IRE/WFM 的映射、测光权重是否影响。
- 抓取：遮挡四角/中心、灰卡、阶梯光、ND/曝光补偿变化，同时记录 144 区、AE、`aedev`、`ev`，并与硬件 WFM/灰卡对照拟合。

---

## 5. 模糊参数与真机探针抓取计划

沿用之前音频采样的方法论：`diffprobe`（菜单/设置块差分）+ `hookprobe`（临时 Hook 捕获描述符/指针）+ `sceneprobe`（场景/曝光时间序列）；日志统一走 `S5_SYS_LOG` / `A:\S5_DK.LOG`，按键事件作分段标记，先 Host/QEMU 后真机。

### 5.1 参数/枚举待核对清单

| 参数 | 当前候选/地址 | 模糊点 | 抓取方法 |
| --- | --- | --- | --- |
| 程序模式 | `0x090C694C`、`0x08CC1820` | P/A/S/M/iA/C1/C2/C3/SCN/视频/S&Q 全部编码 | 拨盘/菜单逐档切换 + 日志 + EXIF |
| 对焦模式 | `0x090C946F`、`0x090C946A` | 3=MF? 5/6=AF-C? 4/flag、其他值含义；与 EXIF 口径差异 | 拨杆/菜单全模式切换 + UI/EXIF 对照 |
| AF 区域 | `0x090C9475` | 0..5 与识别/追踪/225区/区域/单区/精确点对应顺序 | Q 菜单逐项切换 |
| AF 框坐标 | `0x090C7A60..6E` | 原始像素 vs 归一化、方向、画幅/裁剪/视频变化 | 对焦框四角/中心移动 + 切换画幅 |
| AF 状态字 | `0x08B2638C`、`0x08B26258` | bit7/bit1 含义、状态 2/3/5/6 | 遮挡/远近/AF-C/追踪，记录跳变 |
| 白平衡模式/子模式 | `0x090C9453`、`0x090C9454`、`0x08B443E2` | wm 全部取值、ws 名称/Kelvin/自定义 | 遍历 WB 菜单 + MakerNote |
| WB 偏移 | `0x08B443E6/E7`、`0x090C9412/9414` | UI 每格 vs 原始字节步长、±范围 | A-B/G-M 全范围扫描 |
| 照片格调 | `0x08CC1864` | HLG Photo 18..22/24..27、My Style 1..10 | 28 项菜单逐项切换 |
| 格调子参数 | `0x090C945A..60` | 7 字节编码/中性值/范围/符号 | 每项 min/mid/max 扫描 |
| 图像质量/画幅/尺寸 | `0x08CC182A`、`0x08CC182E`、`0x08CC1828` | 枚举值（画幅见过 0x900/0xA00 等） | 菜单逐项切换 + EXIF/UI 分辨率 |
| 色彩空间 | getter `0x0659A170(1)`/`0x067204AA` | direct RAM 字段未定位 | 切换 sRGB/AdobeRGB + 内存 diff |
| 驱动模式 | `0x08CA9654 + 0x30` bits[7:4]，子表 `0x06F0FE9C[0..6]={8,7,10,9,1,6,2}` | 各档位/子模式名称 | 驱动拨盘与子菜单逐档 |
| 防抖/IBIS/OIS | `0x090C9408+0x1C`、`0x08CC182B`、`0x08CC1831` | raw 0..8 名称、状态值 0/1/5/ff、镜头 OIS | 防抖菜单逐项 + MakerNote |
| 镜头焦距/最大光圈 | `0x090C6700`、`0x090C66C4`、`0x090C66C6` | 变焦时 maxap 是否变化；转接/手动镜头 | 20-60mm 逐焦段记录 |
| 对焦距离 | `0x08B46B54` | 单位、无穷远哨兵、MF/无镜头行为 | 已知距离 + 卷尺实测 |
| 曝光补偿综合值 | `0x064A4F34`，相关 `+0x209/+0xA6/+0xB7/+0x258/+0x266/+0x268` | 两部分含义、±3/±5EV 表示 | 扫曝光补偿/闪光补偿，记录 raw + EXIF |
| AE 偏差/直接 ISO/快门编码 | `0x08B44266`、`0x08B446F8`、`0x08B44318` | 符号/零点/长曝光 bit31/ISO 扩展 | M 档快门/ISO 扫码 + 遮挡测光 |
| 视频活动 QID | `0x08CC2038`、`0x08CC5534` | 各 QID 与规格对应 | 切换所有视频规格记录 QID，合并 `rec_mode` 表 |
| 快门类型 | 候选 `0x066D301B`、`0x066D328F` 等 | live 可读字段未定位 | 切换 EFCS/机械/电子 + 内存 diff |
| Auto ISO 上下限/最低快门 | 未定位 | 地址未知 | diffprobe 扫 `0x090C9400`/`0x08CC0DA0` 设置块 |
| 闪光模式/状态 | `0x08B441EC+0x22B`、`0x08CC1824` 等 | 模式映射、HSS/补偿 | 需热靴闪光灯，低优先级 |
| 硬件 WFM/3A | 见 §4 | 无直接回读；3A 目的/布局未知 | `hookprobe` + 缓冲区差分 |
| 折痕：焦距/镜头/名称 | `0x08E21ED8+8`、`0x08E21B80` 等 | 热插拔安全、转接环/无镜头 | 只读范围检查 + 镜头存在/缺失状态 |
| 主体识别/DFD/IMU | 见外部参考文档 §2 | 框坐标、置信度、景深图、IMU 同步 | 读取/转储，外部项目已给地址与字段 |

### 5.2 建议的真机抓取轮次

1. **Menu sweep（diffprobe）**：程序模式、照片格调、质量/画幅/尺寸、WB 模式/子模式/偏移、对焦模式/区域、驱动模式、防抖、格调子参数；
2. **AF/镜头 sweep**：对焦框四角/中心、画幅切换、对焦距离标定、变焦/光圈/镜头信息；
3. **曝光/波形 sweep（sceneprobe）**：遮挡四角/灰卡/ND/曝光补偿/ISO/快门，记录 144 区/AE/`ev`/`aedev`，对照 WFM 与 3A 探针；
4. **Hook probe**：3A 统计读取 `0x0678C820/0x0676A990`；`ccd_mon_out` 优先用 V71 的固定结构验证；
5. **Video sweep**：所有视频规格 QID + 录制热状态。

### 5.3 探针安全约束

- 只读、有限时长、默认关闭、可热卸载；
- 所有指针先检查 DRAM 范围/对齐/长度，不追任意指针；
- 录制中不启动、不扰动；
- 日志仅在低优先级任务/延后任务中通过统一 `S5_SYS_LOG` 刷盘，不在定时器/IRQ 中写卡；
- 不触碰 Luminol 红线区，先验证函数签名/锚点。

---

## 6. 内录 RAW 与高清规格可行性结论

### 6.1 内录 RAW 视频

结论：**原厂内部录制路径不存在 RAW 视频编码器/封装器；普通插件无法解锁真正的内录 RAW。**

- `rec_mode` 表 `0x06E3B180`（243×60B）：
  - `container_codec_cls`：0=AVCHD，1=MP4 H.264，4=MP4/MHS，5=MOV H.264，8=MOV HEVC 10-bit；
  - `codec_family`：H.264 4:2:0、H.264 10-bit 4:2:2、HEVC 10-bit 4:2:0；
  - 没有 ProRes RAW/BRAW/CinemaDNG 等内录编码器或容器。
- **HDMI RAW 仅外部输出**：门禁 `0x08CC59E6==1`，对应传感器 key `0x32/33/35/36/73/74`、`drive_id 0x01/0x0C/0x0D`（12-bit 5.9K/4.1K/3.5K）；显示路径而非 SD 写卡路径。普通 HDMI 欺骗器只能模拟普通显示器 EDID，不能提供 RAW 流，也没有内部写入器；即便伪造兼容录像机 EDID 也仍只走 HDMI，普通采集卡无法解码。
- 静态 RAW（RW2）路径独立：ISP-FE RAW DMA 写入 `0x08FAC7C4` 图像内存池，`postboot3` 做 RW2/EXIF 封装；`lvcnd.c` 能 Hook 静态 Live View Composite 的 14-bit Bayer 帧，但那是静态/合成路径，不是视频 VCL 编码路径。
- 带宽：5.9K 12-bit 24p 约 700–900 MB/s；4.1K 12-bit 24p 约 350 MB/s；UHS-I SDR50 实际约 40–45 MB/s，槽 1 UHS-II 理论上限 156–312 MB/s，远不够；高速卡只改善现有 400M ALL-I（50 MB/s）等码率，不解决 RAW 通路/带宽。即使自定义抓 RAW 序列，最多只能做低帧率全分辨率或低分辨率实验，不是正常视频。

### 6.2 6K Open Gate 10-bit 4:2:2 与高帧率

- **6K OG 10-bit 4:2:2 没机会**：
  - HEVC 编码器只有 10-bit 4:2:0；
  - H.264 10-bit 4:2:2 是单核、只配置到 4K/C4K/4K-A/1080p；
  - 无 6K/5.9K H.264 422 的 rec_mode/RCP/rc12/VBV2 配置；6K OG 200M HEVC 已使用 91 MiB VCL 池，贴近红线。
- **6K OG 更高帧率**：
  - 现有稳定方案是 6K OG 23.98p 10-bit 4:2:0 HEVC 200M（`0x00ED`），不可随意提码率/提高帧率；
  - 传感器表列出 6064×4040 12-bit 支持 29.97/25/23.98/24，`rec_mode` 表残留 6K 29.97 条目（如 HFA `0x0265`）等，但缺少已验证的菜单/白名单/码控/热稳定方案；现有 `v_patch` 仅实机验证并开放 23.98p；
  - 25/29.97p 会增加 4%–25% 像素吞吐与热负荷，可能触发编码器/热保护，属于高风险实验方向，不建议作为可用规格。
- 现有高质量内部路线：
  - 6K OG 23.98p 10-bit 4:2:0 HEVC 200M；
  - 5.9K 29.97p（可 250/265M）/25p/23.98p 10-bit 4:2:0 HEVC；
  - 4K/C4K/4K-A 400M ALL-I 10-bit 4:2:2 29.97p；
  - 3K OG 2880×1920 2×2 合并 48/50/60p 10-bit 4:2:0 HEVC 200M（v_patch 的 `解锁 3K OpenGate` 选项，默认关闭）。

---

## 7. 参考项目与衍生方向

- 最新外部参考项目审查见 [`external_reference_lumix-s5-all-in-one.md`](external_reference_lumix-s5-all-in-one.md)。
- 关键可复用项：DFD 24×15 景深图、AF/AE 主体框、500Hz IMU FIFO、视频 QID 目录、LUMIX Lab 相册/缩略图通道、`.lumirecipe.json` 配方、HMI/UI 交互模式、AF 改善 Hook 思路。
- 后续优先级建议：
  1. 将 DFD 景深图、主体/AF/AE 框、AF 锁定状态、活动视频 QID 接入 `CTX1`（只读、低风险）；
  2. 实现手机端“看图 + 参数”卡片和 Log 波形规则；
  3. 通过 LUMIX Lab/相册通道或相机缩略图实现拍后点评；
  4. 真机执行 §5 探针，补齐 3A 统计/`sMon8x8YcInfo`/模糊枚举；
  5. 如确实需要 AF 改善，优先移植不依赖自定义模型的 AF-C/AF-S Hook 插件，而不是整体切外部固件底座。
