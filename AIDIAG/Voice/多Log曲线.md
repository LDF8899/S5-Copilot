# SwitchLog · DC-S5 多 Log 曲线插件

`MODS/lc3curve.s5p` 的源码已从只模拟 ARRI LogC3 的单曲线插件扩展为多曲线选择版。菜单显示为 SwitchLog。内部模块名、文件名、Hook 点位、G48/G28 曲线提交方式和 `LC3S` 服务保持兼容；默认曲线仍是原版 ARRI LogC3 EI 800。原有 UI/Q 键逻辑、照片 G28 双份表替换、原片保护逻辑保留。新版会在符合条件时另建 XMP。

## 版本选择

下文的 k 补偿和插件下载对应普通版。另有 [R1 试验版与后期流程](../../dev/SwitchLog-R1.md)，两版同名，只能安装一个。按拍摄时的版本选择后期工具。[完整对照及验证进度](../research/2026-12-31.md)

## 4.1.0 多选版

[下载多选版插件](dist/SwitchLog-4.1.0/MODS/lc3curve.s5p) · [电脑导入工具](../../dev/import_switchlog.py) · [七档滚动模拟](dist/SwitchLog-4.1.0/q-seven.png)

![Q 菜单三选模拟，当前选中 RED Log3G10](dist/SwitchLog-4.1.0/q-three.png)

仅用于已安装 4.1.0 底座的 DC-S5 V2.90。关机后备份运行卡上的 MODS/lc3curve.s5p 和 MODS/LIST.TXT，复制新版插件到 MODS，确认 LIST.TXT 中有单独一行 lc3curve.s5p，保留其他条目，总数不超过 24。重启后生效。回退时关机并恢复备份。模拟图只展示插件叠加层，预览时补入了模拟器未绘制的横向缩放。

在「SwitchLog」页向下滚动，分别打开需要的 Q 开关。首次默认只显示 LogC3。清单以 qmask 保存在插件自己的 KV 中，保存底座设置后可恢复。开机时不自动套用曲线。拍摄时在 Q 菜单的照片格调横条上，勾选项按列表顺序排在原厂 V-Log 右侧，每条占一格。例如只选 LogC3、Log3G10 和 S-Log3 时，向右依次经过 V-Log、LogC3、Log3G10、S-Log3、下一原厂格调。反向拨轮顺序相反。

第一项仍用于直接选择当前曲线，直接选择未勾选的曲线时会临时增加该项。取消勾选当前项会请求恢复原厂 V-Log。录制中锁定清单和曲线。多格仅出现在 Q 菜单的格调横条，主取景器仍只显示当前曲线。只扩展临时绘制副本，原厂格调表和 MY 编号保持原样。

本版插件 37,476 字节，SHA-256 `e1fe4d5a64d06048cb7b5aa92d7b2a562c592530d3fac4edb3631320aafe0d6e`，最大栈 160 字节。4.1.0 SDK Gates 1–3 通过。QEMU L2 使用发行核心验证两组三选、七选、零选、双向拨轮、跨越原厂邻项、配置读回、七条曲线回执和 LUT17 双向加载。含本插件的 24 项组合占用 514176 / 1036288 字节。尚未通过实体机按键、写卡及编码画面验证。

## 在 DaVinci Resolve 19 中调色

打开[离线节点指南](../../dev/resolve_guide.html)，选择拍摄曲线和目标色域。用普通 DaVinci YRGB 项目，先用对应的 SwitchLog 1D LUT 将 G48 还原为 V-Log，再由 CST 将 Panasonic V-Gamut / V-Log 转为 DaVinci Wide Gamut / Intermediate。输入 CST 关闭色调映射、色域映射和两个 OOTF。校正已含 k 补偿。原厂 V-Log 跳过 1D LUT。调色后统一做一次 Rec.709 Gamma 2.4 输出变换。

需要 RED IPP2 时，把输入 CST 的输出改为 REDWideGamutRGB / Log3G10，再接收这种输入的品牌变换。不要在 Log3G10 原片上直接指定 RED 色域。当前以 V-Gamut 为工作假设，仍需固定曝光、白平衡和录制格式的实拍色卡验证。

仓库根目录运行 `python -X utf8 dev/resolve_switchlog.py` 生成工具包，依赖 NumPy。Linux 下用 `python3 dev/test-resolve-switchlog.py` 测试脚本和 DCTL 数学核，需要 C 编译器。脚本复用旧 XMP 命名空间，按 G48 指纹匹配，未在 Resolve 中实测。

## SwitchLog 图标和素材标识

![格调图标的放大和小尺寸预览](duolog.svg)

图中用的是编译后的 PB1 轮廓，白色放大、琥珀底为 2 倍绘制模拟。实际 Q 菜单和取景器调用机内字体，字距及描边需要在机身复核。格调列表与详情使用每条曲线各自的三层矢量图标。Q 菜单保留五道光芒，长行独立缩小。取景器只压缩超宽的行，路径绘制失败时退回对应曲线的文字。照片回执只在 LogC3 下供 LC3S 确认。

菜单的「18% 灰码值 / 后期补偿」取自 G48 拟合表的 18% 插值和 −log₂(k)，单位为全范围 10-bit 码值和 EV。仅在回执匹配时显示。补偿用于逆曲线后的线性图像，已在解码中除以 k 时不要再补一次。S-Log3 为 +0.29，C-Log3 和 N-Log 为 +0.18，D-Log 为 +0.09 EV。其余三条为 0。

### 录制与导入

1. 等「当前曲线」显示目标名称，首次启用时等「素材 XMP」显示 Ready。录像中以 10 ms 定时器检查同一代回执和 G48 影子表。该证据只说明采样时的驱动状态，不能证明每个编码帧。仅处理七条插件曲线，关闭插件时的普通录像不加标识。
2. 停录后留约 3 秒，等出现如 `0966 XMP OK`，再开录、换卡或关机。按卡槽分别检查最高编号的 DCF 目录，支持大写 8.3 格式的 MOV、MP4。停录约 2 秒后扫描，至少再隔 600 ms 确认文件名和 64 位大小稳定。只允许单个新增且编号上升的文件，或下一编号目录内的唯一影片。两次扫描一致才写入并读回同名 XMP。原片名称、像素、内嵌元数据均保持原样。
3. 例如 `PANA0966.MOV` 旁生成 `PANA0966.XMP`，含曲线名称、V-Gamut、原文件名、字节数及 G48 指纹。XMP 使用 [Adobe XMP 命名空间](https://developer.adobe.com/xmp/docs/xmp-namespaces/) 中的 Label 和 dc:subject，附加字段使用独立命名空间。剪辑软件对视频旁挂文件的读取行为各异。按[松下 S5 文件夹及编号规则](https://help.na.panasonic.com/wp-content/uploads/2024/02/DCS5_DVQX2063ZA_ENG.pdf#page=43)保留卡内编号。
4. 在仓库根目录运行以下命令，示例卡为 E 盘。先预览，第二行才复制。导入目录按卡或拍摄日期分开选，避免不同卡的同名文件冲突。

~~~powershell
python -X utf8 dev/import_switchlog.py E:/ D:/Footage/S5-A --dry-run
python -X utf8 dev/import_switchlog.py E:/ D:/Footage/S5-A
~~~

导入得到例如 `100_PANA/PANA0966_Sony_S-Log3.MOV` 和同名 XMP。工具只复制匹配的片段，校验文件名、字节数、标签和已知指纹，不会覆盖目标。无 XMP、目标已存在、字段不匹配时打印 SKIP 并返回非零。它不是整卡备份工具。文件名和大小不能唯一鉴别跨卡重名且大小相同的原片，请将旁挂文件与原片一起保存。

|素材 XMP|含义|
|---|---|
|--|未启用或缺少文件服务|
|... / REC|正在等待目录扫描或录制中|
|G48 ?|没有录前目录基线、回执中断或上段尚未保存就再次开录|
|File ?|无法唯一确认新素材，含分段、多文件、非最高目录或文件还在增长|
|XMP exists|已有同名文件，跳过|
|I/O ?|调度、读写或回读失败，检查卡上文件|

不要把未标识素材按相邻片段推断。快速连录、换卡、断电和分段可能漏标。目录比较假定拍摄期间没有其他设备改动卡。同名检查和创建是两个 SDK 调用，不支持与另一个写卡程序并行创建同名 XMP。

### 研究依据和复测

[LP1](../research/LP1-0954-0957-实测分析.md) 的标准/V-Log 对照同时改变 ISO 与编码范围。[LP2 记录](原生Log诊断.md)只提供候选分支和摘要。[LP3](../research/LP3-0958-0961-实测分析.md) 的固定窗口无重复响应。[LP4](../research/LP4-0962-0965-实测分析.md) 的 G48 原厂表 24/24 命中，唯一跟随白平衡的组呈三通道增益特征。[色域对照](../../dev/ISP-gamut.md)显示在彩色块上仅换曲线与线性域转换存在明显差别。本版沿用现有 G48/G28 数据，不写 ISP 色彩矩阵。文件标识分开记录 Gamma 与 V-Gamut，不能据品牌自动推断另一套基色。

查阅资料包括 [Panasonic V-Log / V-Gamut](https://pro-av.panasonic.net/en/cinema_camera_varicam_eva/support/pdf/VARICAM_V-Log_V-Gamut.pdf)、[ARRI LogC4 规范](https://www.arri.com/resource/blob/278790/f3318e8c9c65617d8c5ca3f8b3e32051/2023-05-arri-logc4-specification-data.pdf)、[RED IPP2](https://docs.red.com/955-0192_v7.3/RANGER_GEMINI_HTML_v7.3/Content/5_Advanced_Menus/Image/ImagePipline.htm)、[Sony S-Log](https://www.sony.com/electronics/support/e-mount-body-ilce-7-series/ilce-7rm3/articles/00145908)、[Canon Log 白皮书](https://downloads.canon.com/nw/learn/white-papers/cinema-eos/white-paper-canon-log-gamma-curves.pdf)、[Nikon N-Log](https://download.nikonimglib.com/archive6/p1zg3002SlfH06b9dEy55dRQIf59/TG_N-Log_Edit_%28En%2901.pdf)和 [DJI D-Log / D-Gamut 下载页](https://www.dji.com/downloads/products/zenmuse-x7)。输入缩放和机内图标属于本项目适配。

在 WSL 仓库根目录运行以下测试。图标测试用实际 C 数组，文件测试用 SDK 头文件与模拟文件系统。

~~~bash
python3 dev/log_marks.py
python3 dev/test-log-marks.py --svg AIDIAG/Voice/duolog.svg
python3 dev/test-switchlog.py
~~~

实机验收时分别录制 LogC3、S-Log3、D-Log 和关闭四段，记录目录编号、G48、XMP、回放和导入结果。再测试连续开停、分段、双卡备份、旧 XMP、卡满与断电恢复。下面的 SDK 构建和 QEMU 记录属于旧版，不覆盖本次修改。

## 机身与传感器范围

本插件针对 DC-S5（IMX410，原厂 V-Log 网格）。已由原厂 V-Log 图推导出该网格的等效场景线性范围：

- 黑点 `x=4096`（`L=0`），网格末端 `x=139008`，对应 `L≈15.37`（相对 18% 灰 `L=0.18` 约为 +6.42 EV）。
- 原厂 V-Log 在末端输出 906 个 10-bit 码值，黑点 128；网格共 48 段（G48 视频/取景）和 28 段（G28 静态照片）。
- 每个段增量限制在 `0..323` 个 quarter-code（原厂表最大值），10-bit 码值 = quarter-code / 4。

任何替代曲线都要在 `L=0..15.37` 内映射到 `0..1023` 且不能超过 1023（否则高光截断），同时满足 48/28 段增量限制。下表曲线均通过脚本 DP 拟合验证。

## 已加入曲线与拟合结果

`k` 是为适配该传感器范围对曲线输入做的曝光比例映射；`k=1` 即官方曲线默认 18% 灰锚点。`黑/18%/90%/上限` 为 10-bit 码值；`余量` = 1023 − 上限；`误差` 为 48 段（G48）和 28 段（G28）分段线性表相对解析曲线的 RMS/峰值（10-bit 码值）。

|曲线|k|黑|18%|90%|上限|余量|G48 误差 RMS/峰|G28 误差 RMS/峰|说明|
|---|---:|---:|---:|---:|---:|---:|---|---|---|
|ARRI LogC3 EI 800|1.00|94.9|400.0|572.3|882.9|140.1|原厂参考数组|原厂参考数组|默认；与原版 lc3curve/LUT17 完全兼容|
|ARRI LogC4|1.00|95.0|284.8|427.6|696.1|326.9|0.34 / 1.61|0.53 / 1.61|ALEXA 35 世代；17 停曲线，在 IMX410 10-bit 上只用了约 68% 码值，暗部精度较低|
|RED Log3G10|1.00|93.7|341.0|494.5|775.6|247.4|0.82 / 4.01|0.96 / 4.11|RED 16+ 停曲线；不裁切，但 −4 EV 处约 28 码/停（ARRI 约 41.5）|
|Sony S-Log3|0.82|95.0|398.8|575.6|896.5|126.5|0.21 / 1.69|0.56 / 2.36|14+ 停世代；缩放 −0.29 EV 后 18% 落在 399，拟合好、暗部码率佳|
|Canon C-Log3|0.88|128.0|335.9|558.0|1009.8|13.2|0.15 / 0.57|0.67 / 1.82|2018 世代；原始 k=1 时上限 1030.6 会裁切，缩至 k=0.88/约 −0.18 EV 后留 13 码余量；暗部线性段较平，10-bit 提升阴影时易见色阶|
|Nikon N-Log|0.88|127.2|357.2|584.0|1009.7|13.3|0.72 / 3.44|0.96 / 3.44|原始 k=1 时上限 1028.9 会裁切，缩至 k=0.88/约 −0.18 EV 后留 13 码余量；暗部步进较粗|
|DJI D-Log|0.94|95.0|401.3|579.2|901.4|121.6|0.39 / 2.23|0.67 / 2.48|缩放 −0.09 EV；锚点与 V-Log/ARRI 接近，不裁切|

### 未加入/不建议的世代

- **Fujifilm F-Log（第一代，12 停）**：在 `L≈7.28` 就超过 1023，相对 IMX410 网格上限会丢掉约 1.1 停高光；不加入。
- **Fujifilm F-Log2（14+ 停）**：不裁切、码率也好，但陡峭的暗部趾部超出原厂 48/28 段的 323 quarter-code 增量限制；在保持原厂段宽时，暗部（低于 18% 超过约 3.6 EV）最优拟合仍有约 6～7.5 码误差。要正确支持它必须为它重排段宽并做新的硬件验证，本版先不加入。
- **Sony S-Log2 / Canon C-Log2 等旧世代**：设计动态范围更低，高光更容易截断，且没有相对 S-Log3/C-Log3 的优势，不加入。
- **ARRI LogC4** 虽不裁切，但它是为 17 停传感器设计，在 IMX410 10-bit 上高光只到 696、暗部斜率偏低；保留供选择，但不推荐作为默认。

### 推荐

1. **综合最合适：ARRI LogC3 EI 800**——不需要缩放、锚点与曲线拟合最好、高光余量 140 码、与原版 LUT17/`LC3800.S5L` 联动保持。
2. **想用 14 停世代曲线：Sony S-Log3**——缩放后 18% 灰约 399，拟合误差低，暗部比 RED/Canon 更有码率；需记住曝光偏移约 −0.29 EV。
3. **如果要 RED 工作流**：选 RED Log3G10，无裁切；但暗部 10-bit 精度比 LogC3/S-Log3 低。
4. F-Log/F-Log2、旧 S-Log2/C-Log2 不建议在本传感器 + 10-bit 内录上使用。

## 实现方式

- 源码：[dev/lc3curve_multi.c](../../dev/lc3curve_multi.c)，表头：[dev/lc3curve_curves.h](../../dev/lc3curve_curves.h)，拟合生成器：[dev/logcurve_fit.py](../../dev/logcurve_fit.py)。
- `provision()` 启动时复制原厂 48 段网格宽度到每条曲线各自的 270 字节 Packet；校验每条曲线增量均 ≤323；用 24 字节 nibble 宽度 + 96 字节小端增量重算 120 字节影子 FNV-1a 指纹（与硬件提交后的影子区比对）。ARRI LogC3 仍使用原版 `delta[48]`/`still_dy[28]`，影子指纹仍为 `0x39B6DA0C`。
- 视频/取景（G48）：Hook `0x0651544C` 的 `gamma_call`，按当前选中曲线把原厂 V-Log 包替换为该曲线 Packet；提交后校验影子指纹并记录 receipt 令牌；录像中只允许沿用已确认曲线，不允许切换；改拨盘/退出/超时自动恢复原厂 V-Log。
- 静态照片（G28）：Hook `0x0673C680` 的 `still_call`，对选中曲线的 28 段 `still_dy` 做相同的临时替换/恢复，仍然校验对象两份参考表并报告结果；照片确认与 G48 取景回执独立。
- 菜单：`SwitchLog` 页第一项改为 ENUM「SwitchLog」，可选 `Off (V-Log)` 和上表 7 条曲线（共 8 项）。Q 菜单按勾选清单插入独立格子。HUD/格调标题/格调条角标会按当前曲线显示名称；非 ARRI 曲线不显示 ARRI 徽标/字样。
- LUT17/`LC3800.S5L`：`LC3S` 服务只在选中并确认 ARRI LogC3 时返回 `LC3_CONFIRMED`，其余曲线返回 `LC3_WAIT`，避免把 LogC3 专用 LUT 套到其他曲线。其余曲线在取景/照片端仍为原厂 V-Gamut，不修改色域与元数据。
- 安全边界沿用原版：仅替换 Gamma 表，不做 RGB/色度矩阵或曝光修改，在停录后新增 XMP，使用底座 KV 保存 Q 清单，不修改原片或固件；要求 DC-S5 V2.90 指令字与表哈希匹配、HookSvc v3 独占、reboot-only。

## 上一版构建与测试记录

- 生成器：`python -X utf8 dev/logcurve_fit.py` 重建 `dev/lc3curve_curves.h`，并重新打印锚点、最大增量、误差与影子指纹。
- 4.1.0 SDK 构建（WSL，`tools/build_devkit.py --mod-only --no-firmware --sanitize-host`）Gates 1-3 通过，`out/mods/lc3curve.s5p` 23068 字节，SHA-256 `1bc822c3c7d5cd03cd61fc2b6b87ccc3c0d7ad8913839777a969b30761645974`。
- 主机 ASan/UBSan `tests/test_lc3curve.c` 通过；QEMU L2 `tools/test_lc3curve_qemu.py` 原版流程全部通过；另用临时扩展测试切换 ARRI LogC4、RED Log3G10、关闭、切回 ARRI LogC3，核对影子指纹、receipt 与标签均通过。
- 卡上旧版 `lc3curve.s5p` 备份在 `.local/lc3-multi/lc3curve-original-4.1.0.s5p`。

## 使用注意

- 菜单选中其他曲线前需先回到取景、保持 V-Log；录像中不可切换。切换曲线后需等下一帧 G48 发布成功，状态栏「当前曲线」才会显示新曲线名。
- 由于色域保持不变，后期仍按「Panasonic V-Gamut + 所选 Gamma」输入；不要按曲线品牌默认的色域（如 AWG3/S-Gamut3）直接套用。C-Log3/N-Log 的 k=0.88 属于为避免 10-bit 顶格裁切做的曝光缩放，后期需补偿约 +0.18 EV；S-Log3 需补偿约 +0.29 EV。
- 本插件不改变 MOV/JPEG 元数据（仍写 V-Log/V-Gamut），也不保证跨机型的绝对色准；曲线拟合只针对 DC-S5 V2.90 原厂网格与 10-bit 全范围模型。
