# 外部参考项目审查：`Lucas-Qh-Lai/lumix-s5-all-in-one`

- 仓库：<https://github.com/Lucas-Qh-Lai/lumix-s5-all-in-one>
- 本次审查提交：`6ed07b1f9953275cbacd82b8e8a8199fc3478d84`（2026-12-27，v1.2.1）
- 本地快照：`C:\相机固件\external\lumix-s5-all-in-one`（仅作为只读参考，未执行仓库脚本/未刷写）
- 许可证：主仓库 MIT；独立 AI 模型仓库 `Lucas-Qh-Lai/lumix-s5-ai-af-models` 为 Apache-2.0（引用/移植需保留许可与出处）

> 审查目的：提取可复用于本项目（`S5 Copilot` / Luminol 底座）的固件地址、只读遥测、HMI 思路与安全经验；不是把它整套固件替换到当前相机。

---

## 1. 首要结论：底座不兼容，严禁混刷

该项目的架构是：

```text
S5___V30.bin（统一底座）
  + S5_MOD.BIN（核心控制中心 + 插件管理器 ABI v4）
  + S5_MODS/S5_{VID,AF,PHOTO,COLOR,LIVE,FLASH,MON,SYS}.S5P
  + S5_CC.CFG（128B 配置）
  + MODS/*.S5P（可选 Luminol S5P3 扩展）
```

当前本项目运行的是 **Luminol `S5_DK.BIN` + `MODS/*.S5P`（ABI v3 / S5P3）**。两者底座/内存布局/插件运行时不同：

- 该仓库 README 明确写明：如果之前刷过 Luminol 或其他第三方固件，**严禁直接覆写**，必须先刷回官方 `S5___V29.bin`（SHA-256 `b2ec4aeec209693b874df8dfdf11fc85b38fa4675b44ec554b7a167f430827e1`）并清理旧 `S5_MOD.BIN` / `S5_CC.CFG` / `MODS/`；
- 不要把它 `dist/` 或源码构建出的 `S5___V30.bin`、`S5_MOD.BIN`、`S5_MODS/*.S5P`、`S5_CC.CFG` 直接复制到当前相机 SD 卡；
- 它的可选 `MODS/*.S5P` 虽然采用 S5P3 格式，但部分（`PREFLIGHT.S5P`、`AFTUNE.S5P` 等）依赖其底座的 `S5PluginStatusTable @ 0x071F8000`、`S5V12ExtState @ S5_MOD_STATE_ADDR` 等私有状态，不能假设可直接在 Luminol 底座工作；需要移植源码并重新验证；
- 该仓库本身也标注部分功能/测试版可能存在 Bug（死机、卡顿、自动重启反馈），所有功能默认关闭。

**因此：作为地址/算法/HMI/协议参考库使用，不替换现有底座。**

---

## 2. 可直接复用到 S5 Copilot / AI 助手的高价值内容

### 2.1 DFD 景深图（24×15 相对深度）

来源：`plugins/p_mon.c`

- 地址：`0x08B317F8`
- 尺寸：`24 × 15` 字节（360 B）
- 原始值语义（项目注释）：
  - `8` = 合焦
  - `< 8` = 近
  - `> 8` = 远
  - `0x1F` = 无效
- 项目内还做了 `3×3 median` + `3:1 IIR` 滤波，分 3 档/5 档映射。

**可用于我们的功能：**

- 把景深图降采样/摘要加入 `CTX1`：
  - 近景/焦内/远景占比；
  - 主体与背景的景深分离趋势；
  - 对焦区域是否落在焦内；
  - 手机端显示景深热图/DoF HUD。
- 这是只读 RAM，不需要 Hook；比 12×12 亮度更适合做“虚化/景深/对焦位置”建议。
- 注意：无 DFD 兼容镜头（手动镜头等）可能全为 `0x1F`，需处理无效值；纳入 `CTX1` 时注意当前 1536B 缓冲区/2048B 协议上限，建议降采样为 12×8 或 6×5 + 统计摘要。

### 2.2 AF / AE 主体识别框与锁焦状态

来源：`plugins/p_af.c`

已验证/使用的地址：

| 地址 | 含义 |
| --- | --- |
| `0x090C663C..4D` | 主 AF/主体框 `x1,y1,x2,y2`；`+0x10` attr，`+0x11 == 2` 为 `LOCKED` |
| `0x090C6678` / `0x090C667A` | CDNN 参考宽/高（u16） |
| `0x090C64C4` | 15 槽硬件人脸通道（每槽 24B，status @ `+0x14`） |
| `0x090C714C` | 0x124B 主硬件人脸缓冲 |
| `0x090C7270` | 0x4DC 次硬件人脸缓冲 |
| `0x090C723C` | AE 人脸计数（u8） |
| `0x090C7970` | AE 主体框 `x1,y1,x2,y2`；`0x090C7980` 类型，`0x090C7990` 使能 |
| `0x08C9ADF8` | OSD 人脸框数量 |
| `0x066F9BE0` | Focus-Window Builder（每帧刷新 `0x090C663C`） |
| `0x06702382` | CEVA-XM4 CDNN 结果送入对焦追踪器的入口 |

**可用于我们的功能：**

- 把主体框、AE 主体框、锁焦状态加入 `CTX1`；
- 手机缩略图叠加主体框，和识图 API 的检测框对照；
- AI 提示词增加“主体位置/占比/是否锁焦/AE 是否优先主体”；
- 对焦建议可区分“未检测到主体 / 主体未锁 / 已锁焦”。

**注意：** 外部项目报告 `0x090C946F`（对焦模式）的实测口径为 `3=MF、5/6=AF-C、其余=AF-S`；这与我们从 EXIF 路径推得的 `4/flag -> AF-S/Auto、5 -> AF-C/连续、6 -> AF-F、其他 MF` 存在差异。该字段已列入我们真机 `diffprobe` 必测项，不能直接改写现有映射。

### 2.3 500Hz IMU FIFO1（手持稳定性 / Gyroflow）

来源：`plugins/p_mon.c`

- 控制/影子结构：`0x08A9DB90 + 0x64` -> FIFO1 基址
- 写索引：`FIFO1 + 0x1800`
- 环形槽：64 槽 × `0x60` 字节
- 样本字段（i32 数组）：
  - gyro：`w[1] >> 15`、`-w[2] >> 15`、`-w[0] >> 15`
  - accel：`-w[10]`、`w[9]`、`w[11]`
- 外部项目将 500Hz gyro/accel 采样到 128 样本环，录制结束写 `.gcsv`（Gyroflow 格式）。

**可用于我们的功能：**

- HUD/手机端实时“手持稳定度/抖动条”；
- 慢门拍摄前抖动风险提示；
- 相机姿态/水平参考（需要进一步确认坐标轴/安装方向）；
- 可选 Gyroflow `.gcsv` 伴生文件（偏视频后期，非 AI 助手核心）。

### 2.4 视频活动 QID 与 44 档规格目录

来源：

- `plugins/p_mon.c` / `plugins/cinhud.c` 等：`0x08CC2038`（当前视频 QID）、`0x08CC5534`（MOV QID fallback）
- `mod/s5_vid_catalog.h`
- `desktop-app/src/core/videoCatalog.ts`（44 条 TS 镜像）

**可用于我们的功能：**

- 当前 `CTX1` 只有 `vid/rec/fps`，无法区分 6K OG、5.9K、4K 400M ALL-I、FHD 120p 等；
- 读取活动 QID，在手机端映射为：
  - QID（十六进制）
  - 分组：6K / 5.9K / 3K / 4K-A / C4K / 4K / FHD
  - 传感器区域：OG 3:2 / Full / APS-C / APS-C 4:3
  - 帧率、bit depth、codec、码率、ALL-I 标记
- 用于 AI 视频建议/HMI 规格卡片，避免模型误判拍摄规格。

### 2.5 LUMIX Lab 相册/缩略图/文件流通道

来源：

- `s5p3_pkgs/lumixlab.c`
- `s5p3_pkgs/lumixlab_inc/s5_lab_gallery.h`
- `s5p3_pkgs/lumixlab_inc/s5_lab_http.h`

能力：

- USB-C PTP：
  - `0x9912` 相册列表数量
  - `0x9913` 601B/条相册信息
  - `0x9915` 提取 EXIF IFD1 缩略图/内嵌 JPEG 预览（chunked）
  - `0x9916/0x9917` 选择并流式传输原文件
  - 支持 RAW（RW2）/JPG/RAW+JPG/MP4/MOV/HSP
- Wi-Fi HTTPS（需相应 NET 底座/路由）：
  - `/media/gallery/info`
  - `/media/gallery/thumbnail`
  - `/media/image`
  - `/media/transfer/count|info|notify`
  - `/lut/*`、`/remote/get-state`

**可用于我们的功能：**

- 实现“拍后点评”：取最新照片的 EXIF 缩略图/JPEG 预览/原图，与 `CTX1` 一起发送识图 API；
- 我们的 `AIDIAG/Luminol/plugins/lumixlab.c` 已有相近协议框架，可对照它的 gallery/thumbnail 实现按需增强；
- 手机 App 目前走相机热点 TCP，可用现有 `aimic` 协议打包 `IMG1` 缩略图；若需要高分辨率完整照片，再评估 LUMIX Lab 通道/USB-C PTP。

### 2.6 胶片配方 `.lumirecipe.json`

来源：`desktop-app/src/core/filmRecipe.ts`

- 单文件 JSON：
  - `schema: "lumiprism-film-recipe-v1"`
  - 名称/作者/备注/创建时间
  - `color`：色彩引擎模式、LUT 槽位、LUT 强度、抖动、双 LUT、风格绑定、胶片型号、拍立得边框、美颜等
  - 可选 `embeddedCube`：原始文件名、SD 8.3 文件名、`.cube` 内容（最大 12MB，严格校验 3D LUT）

**可用于我们的功能：**

- 作为 AI 推荐“风格配方”的导出/分享格式：
  - LUT + 白平衡偏移 + 照片格调 + 曝光补偿等；
  - 手机 App 可保存/导入/分享配方；
  - 后续接入 `lut17.s5p` 时，按配方写 LUT/提示槽位。
- 注意：其字段对应外部项目的 `S5_COLOR` 配置，我们的插件字段需要另做映射。

### 2.7 机内/HMI 交互参考

来源：`src/control_center.c`、`docs/DEVELOPER_ARCHITECTURE.md`、`s5p3_pkgs/preflight.c`

可借鉴的交互细节：

- 按 `eglQuerySurface` 返回的完整物理 surface 尺寸清屏（LCD 960×640 / EVF 1024×768），避免只清 960×640 导致 EVF 边缘露出原生画面；
- 32px 脏条带差量渲染 + 静止帧零上传；
- 4 项以上选项的纵向快捷选择器；
- 每项 DISP 三行帮助文案；
- 异步延迟保存配置，避免阻塞渲染；
- `PREFLIGHT.S5P` 的只读拍摄前自检面板（总状态 PASS/WARN + 分项健康 + 刷新），可作为我们“拍摄体检 HUD/手机卡片”的交互参考；但其状态表依赖外部底座，不能直接运行。

### 2.8 其他可选择性借鉴的固件功能（不是当前主线）

| 功能 | 出处 | 说明 |
| --- | --- | --- |
| False Color（仅 LCD） | `p_mon.c` | 通过 AVIO View Assist LUT 槽位实现，不读回 WFM 像素；可参考做监看模式 |
| Synchro Scan 防闪烁 | `p_mon.c` | 快门同步频率微调，减少 LED/室内灯横纹 |
| 3K OG 48/50/60p、True 24p、Super35 48p、FHD 120p/100p 含录音、24-bit 48kHz LPCM、HDMI 不断流、1.25×/1.65× 反挤压、10-bit S&Q、视频 NR/锐化 0% | `p_vid.c` / `s5_vid_catalog.h` | 比当前 `v_patch` 多一些规格；可按单点 anchor 移植，但应遵守“不追极限”的取舍 |
| 逐照片格调绑定 LUT、100 槽 SD LUT、双 LUT 预烘焙、胶片模拟、拍立得边框 | `p_color.c` | 与现有 `lut17`/`spktr` 有重叠；配方/绑定思路可参考 |
| Live Photo MotionPhoto、HLG `.HSP`→HEIC、RW2 型号标签改写 | `p_live.c` | 功能型想法，非 AI 助手主线 |
| 96MP 手持高像素、Live ND 14-bit、连拍档位 | `p_photo.c` | 高风险且与当前方向无关；注意外部也封禁 `0x502` 手持路径，仅使用 `0x501` 8 帧方案 |
| `recmag.c` 只读探针 | `s5p3_pkgs/recmag.c` | 只读记录 REC/AF/镜头/半按状态到统一日志，是我们做 `diffprobe/hookprobe` 的日志/安全写法参考 |

---

## 3. AI 对焦改善能否使用？

### 3.1 完整 AI AF 插件：不能直接装

外部项目的 `S5_AF.S5P`（源码 `plugins/p_af.c`，约 2707 行）是它自己 ABI v4 底座的核心插件，不是 Luminol S5P3 独立插件：

- 依赖 `S5_MOD.BIN` 提供的 `S5CoreApi`/`S5V12ExtState`/`hook_patch_bl`/私有状态表和菜单；
- 依赖模型目录 `A:\S5_AF\*.BIN`（`ALL_SUBJECTS.BIN`、`HUMAN_EYE.BIN`、`VEHICLE.BIN`、`WILDLIFE.BIN` 等，单模型上限 4 MiB）；
- 通过 `*(0x08AA7AE4)` 热替换 CEVA-XM4 模型缓冲，并执行 `CEVA_STOP 0x067977BC` → 写模型 → 缓存维护 → `CEVA_START 0x067976FA` → 清 Pipe3 busy `0x08AA7B74` → `CEVA_LOAD 0x0679782C`；
- 接管原厂人脸/人眼检测和 AF/AE 主体通道（`0x090C663C`、`0x090C64C4`、`0x090C714C`、`0x090C7970` 等）；
- 模型仓库为独立 `Lucas-Qh-Lai/lumix-s5-ai-af-models`（Apache-2.0）。

若原样使用，必须刷它的整套 `S5___V30.bin + S5_MOD.BIN + S5_AF.S5P` 底座，和当前 Luminol 插件/`AIMIC` 体系不兼容；且其 README/CHANGELOG 也说明是 beta/部分功能未经充分验证，存在死机/重启风险。

### 3.2 可移植的非模型 AF 改善（推荐）

`p_af.c` 中不依赖自定义模型的 AF-C/AF-S Hook 可以作为独立 Luminol S5P3 插件移植：

| Hook 点 | 作用 |
| --- | --- |
| `0x0661148E`（BL `0x066267B8`） | AF-C State-2 抖动/往复抑制 |
| `0x0660257E` / `0x0660276A`（BL `0x06601DFE`） | State-2→State-3 快速切换 |
| `0x065FEF2E`（BL `0x06623774`） | State-3 60Hz 峰值跟踪/DFD 唤醒 |
| `0x066115DE`（BL `0x0661139A`） | State-3 LENS_CMD 0x1D 马达速度/制动优化 |
| `0x06606A18` + `0x065FE542/57E/5BC` | State-4 锁定稳定性/抗频闪/主体唤醒 |
| `0x0661154C` / `0x065FF0BA` | AF-S 微步与合焦确认精度 |

建议做成默认关闭、可回退的独立插件（例如 `afboost.s5p`），用 Luminol `api->hook_bl()` 和自有 KV/菜单实现，先在 Host/QEMU 验证锚点/恢复，再真机 A/B。State-4 可读取原厂 `0x090C663C` 主体框，不依赖自定义 CDNN 模型。

### 3.3 建议

- 只做 AI 助手/构图建议：**不需要**改对焦，直接读取 §2.2 的主体框/锁焦状态即可；
- 想改善对焦体验：优先移植 **§3.2 非模型 Hook 改善**；
- 想要完整人眼/动物/车辆自定义模型接管：单独立项、单独实验分支，移植 `p_af.c` + 模型仓库，不要混进当前 AI 助手分支。

---

## 4. 安全红线与注意事项

- 不混刷底座：当前 Luminol 机器不要刷外部 `S5___V30.bin`；如必须尝试，先备份/准备官方 V2.90 还原卡，并理解风险；
- 不直接把外部 `MODS/*.S5P` 放进当前卡：部分依赖其私有状态表/核心 API；
- 仓库中标注的高风险功能不要碰：5.4K Open Gate（`0x00F0/0x00EF` 已封禁）、手持高像素 `0x502`、ARIA LogC3（色度误差）、`hdrgm` 实验、WebUSB 服务模式解锁/刷机链路；
- 外部仓库未提供预编译二进制（`dist/` 只有 `SHA256SUMS.txt`）；不要在不清楚行为的情况下直接运行仓库脚本；
- 引用代码/思路时保留 MIT / Apache-2.0 出处与许可声明。

---

## 5. 推荐下一步

1. **只读接入**：在 `aimic` 中增加 DFD 景深摘要、主体/AF/AE 框、AF 锁定、活动视频 QID；先做 Host/QEMU mock 测试；
2. **手机端 HMI**：主体框/景深/构图辅助叠加，配合识图 API 的构图建议；
3. **拍后图片通道**：研究/复用现有 `lumixlab.s5p` 的 EXIF 缩略图/预览接口，实现拍后识图点评；
4. 用外部项目的 `p_af.c` 地址/逻辑做 `diffprobe` 对照，核实 `0x090C946F`（对焦模式）和 AF 框坐标口径；
5. 如后续要 AF 改善，按 §3.2 做独立轻量插件，而不是切整套底座。
