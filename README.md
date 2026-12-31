<div align="center">

# S5 Copilot

**简体中文**　·　[English](README.en.md)

**一代 LUMIX S5 的两款插件　·　噜咪 LUMI 语音助手　·　SwitchLog 多 Log 曲线**

长按 Q 向噜咪提问，短按 Q 打开原厂快捷菜单，拨动拨轮切换 Log 曲线。

[SwitchLog](#switchlog)　·　[噜咪快速体验](#快速体验)　·　[开发进度](AIDIAG/Voice/开发进度.md)　·　[研究成果](AIDIAG/research/噜咪研究成果.md)　·　[开发路线](ROADMAP.md)　·　[技术研究](AIDIAG/research/camera_telemetry_and_vision.md)　·　[参与项目](#参与项目)

<a href="assets/lumi/concept-01.png"><img src="assets/lumi/concept-01.png" width="37%" alt="噜咪角色设定，镜头脸、红色快门和三种表情"></a> <a href="assets/lumi/viewfinder.gif"><img src="assets/lumi/viewfinder.gif" width="60%" alt="取景器动画演示，噜咪聆听、思考、挥手，再用聊天气泡回答"></a>

<sub>左侧为角色设定，右侧为开发版 HUD 动画。点击可看大图。动画使用插件绘图指令，背景和字体为模拟，尚待真机验证。</sub>

</div>

## SwitchLog

**把常用的 Log 曲线放进相机的 Q 菜单。** 在插件页勾选需要的曲线，回到取景画面，短按 Q 进入「照片格调」，从原厂 V-Log 向右拨就能依次选用。默认只显示 LogC3，也可以同时勾选七条。

[![SwitchLog 七档 Q 菜单模拟，琥珀色表示当前选中的曲线](AIDIAG/Voice/dist/SwitchLog-4.1.0/q-scroll.gif)](AIDIAG/Voice/dist/SwitchLog-4.1.0/q-seven.png)

<sub>Q 菜单模拟演示，点击查看七档静态图。依次为 ARRI LogC3 EI 800、ARRI LogC4、RED Log3G10、Sony S-Log3、Canon C-Log3、Nikon N-Log 和 DJI D-Log。</sub>

### 选哪个版本？

| 版本 | 适用场景 | 插件与说明 |
| --- | --- | --- |
| 普通版 | 使用原有七条曲线，继续处理普通版素材 | [下载插件](AIDIAG/Voice/dist/SwitchLog-4.1.0/MODS/lc3curve.s5p) · [多选与导入](AIDIAG/Voice/多Log曲线.md) · [达芬奇指南](dev/resolve_guide.html) |
| R1 试验版 | 测试新的视频亮度分配。两条 ARRI 曲线不变，Sony、Canon、Nikon 和 DJI 取消全局输入缩放 | [下载插件](AIDIAG/Voice/dist/SwitchLog-R1/MODS/lc3curve.s5p) · [R1 说明](dev/SwitchLog-R1.md) · [达芬奇指南](AIDIAG/Voice/dist/SwitchLog-R1/Resolve/使用指南.html) |

**安装**　仅适用于一代 DC-S5 V2.90 和 S5 助手 4.1.0。关机后备份运行卡上的 `MODS/lc3curve.s5p` 和 `MODS/LIST.TXT`。两个版本同名，选一个放进 `MODS`，确认清单里只有一行 `lc3curve.s5p`，保留其他插件。重启后先试录一段，核对画面与旁挂文件。

**拍摄**　录制前确认曲线名称和 `XMP Ready`。停录后等约 3 秒，看到 `XMP OK` 再换卡或关机。原片保留松下编号，曲线名称和版本指纹写入同名文件，例如 `PANA0966.MOV` 和 `PANA0966.XMP`。导入时一起复制。

**达芬奇还原**　按拍摄版本选择工具。在普通 DaVinci YRGB 项目中，先用对应的 1D LUT 还原到 V-Log，再用 CST 从 Panasonic V-Gamut / V-Log 转到 DaVinci Wide Gamut / Intermediate。使用配套 DCTL 时跳过这两步。插件调整亮度曲线，机内色域仍按 V-Gamut 处理，不能仅凭 LogC3 的名字就指定 ARRI Wide Gamut。

### 同一档曝光，七条曲线怎么分配亮度？

<a href="AIDIAG/Voice/dist/SwitchLog-4.1.0/01-compare.png"><img src="AIDIAG/Voice/dist/SwitchLog-4.1.0/01-compare.png" width="41%" alt="普通版七条 G48 曲线与品牌公式的叠图及误差"></a> <a href="AIDIAG/Voice/dist/SwitchLog-4.1.0/02-stops.png"><img src="AIDIAG/Voice/dist/SwitchLog-4.1.0/02-stops.png" width="56%" alt="普通版七条曲线和原厂 V-Log 每档曝光分配的 10-bit 码值"></a>

<sub>左图对照普通版 G48 表与品牌公开公式，右图显示每增加一档曝光分配的 10-bit 码值。点击可放大。图中是数学计算结果，实拍编码与色域仍待验证。</sub>

以 S-Log3 为例，18% 灰在普通版约为 **399**，R1 约为 **420**，更接近公开公式。两版素材要分别还原。

[曲线手册 PDF](AIDIAG/Voice/dist/SwitchLog-4.1.0/SwitchLog曲线手册.pdf) · [交互手册](AIDIAG/Voice/dist/SwitchLog-4.1.0/SwitchLog曲线手册.html) · [R1 对照报告](AIDIAG/Voice/dist/SwitchLog-R1/R1研究报告.html) · [九张电子色卡](dev/switchlog_charts/README.md) · [研究记录与复现步骤](AIDIAG/research/2026-12-31.md)

## 噜咪 LUMI · 眼睛留在取景器里，按住 Q 问一句

[0.7.6 回放点评说明](AIDIAG/research/噜咪PB03回放点评.md) · [开发进度](AIDIAG/Voice/开发进度.md)

**「我在拍 25 帧视频，想让动作看起来自然一点，快门该怎么调？」**

> **噜咪**　可以先试 1/50 秒。如果你现在用的是 1/200 秒，改完会多进两档光。想保留现在的景深，可以用两档 ND 抵消。

这是一次示例问答。按住 Q 说话，松开后，手机处理录音并把答案送回相机。你可以直接看文字，也可以打开机身朗读。开发版还会在松开按键时附上一份机身快照，让回答有当下的参数可参考。

### 你能用到什么

| | [S5 Voice 0.4](AIDIAG/Voice/dist/) · 已归档 | 噜咪 0.7.6 · 当前源码 |
| --- | --- | --- |
| 语音交互 | LVF 按住说话、文字回答、可选朗读 | 配对后在空闲取景时长按 Q 提问，短按 Q 保留快捷菜单，LVF 交还原厂 |
| 相机数据 | 只发送本轮语音 | 语音快照、可关闭的空闲采样、手机选图与实验性 RAW 回放点评 |
| 取景器 | 文字提示面板 | 噜咪侧耳聆听、思考、挥手，回答显示在气泡里 |
| 验证范围 | 已部署，网络分流和朗读体验待复测 | 横拍方向已用真机标定，安卓回放及模拟联测通过。新版 Q 键与取景、回放诊断待机身验证 |

**横拍亮区定位已验证。** 手机可在本地显示 12 × 12 热力图。空闲取景时，默认约每 32 秒向手机发送一份参数和亮度摘要，在设置中可以关闭自动诊断。采样无需启动麦克风或调用云端。仅凭这些数值无法识别主体、颜色或是否过曝。

[![DC-S5 横拍分区标定，左上、右上、右下、左下、中央和全黑](AIDIAG/research/dc-s5-landscape.png)](AIDIAG/research/噜咪研究成果.md)

## 快速体验

> [!IMPORTANT]
> 这是独立开发的实验项目，适用范围仅限已验证的一代 DC-S5（MC801、V2.90，PB03 与 SwitchLog 采用 S5 助手 4.1.0 底座）。请先核对底座与版本。不要混刷其他项目的固件或跨 ABI 加载插件。

1. **选版本**　按[本轮说明](AIDIAG/research/2026-12-31.md)使用配套的 4.1.0 插件和安卓 `-Trial` 包。先看[视觉诊断实测](AIDIAG/Voice/视觉诊断V71.md)和[Q 键与预览测试](AIDIAG/Voice/噜咪0.7-Q测试.md)。视觉诊断在机身独立运行，测试时保持接收关闭。[0.4 配套文件](AIDIAG/Voice/dist/) 仅用于历史版本。
2. **本地测光**　在可信的相机独立热点上开启「AI 语音」，手机关闭云端问答后点「连接相机」，核对配对码并在机身确认。开启自动诊断后回到横拍取景，等待手机刷新测光。
3. **开口提问**　回到取景画面，长按 Q 约 0.45 秒，看到聆听提示后说话，最长约 12 秒。松开发送，短按 Q 的快捷菜单在松开时触发，需用实机确认。正式问答需要在手机端配置 DeepSeek 并确保能访问互联网。

**数据和费用**　免密钥测试不调用云端。手机选图或回放缩略图须在手机单次确认后才随问题发送至云端，视觉诊断只写机身统一日志。开启问答后，录音送往 DeepSeek 转写，转写文本和可用的机身参数用于生成回答。可选系统离线朗读或另计费的云端朗读。机身和手机之间使用明文 TCP，配对码仅供人工核对。详见[资源与费用预算](AIDIAG/research/copilot_budgets.md)。

## 为什么把噜咪画在相机上

相机只做离拍摄最近的几件事。它读取已有参数、采集语音、显示回答。噜咪的圆脸、眨眼和挥手由机身图形接口直接绘制，复用已有的 **100 ms HUD 刷新**，无需加载首页的 GIF 或新增动画定时器。对话结束后，取景画面留给摄影师。

手机承担参数解码、网络分流和语音处理。后续的曝光判断、运动分析和提醒去重也优先放在手机本地。只有提问或授权的复杂事件才需要调用模型。

| 想了解 | 从这里开始 |
| --- | --- |
| 光圈、快门、ISO 和亮度数据从哪来 | [CTX1 字段与标定计划](AIDIAG/research/camera_telemetry_and_vision.md) |
| 为什么先测待机和休眠 | [带宽、电池与 Token 对照测试](AIDIAG/research/copilot_budgets.md) |
| DFD 景深、对焦框和 IMU 有哪些可能 | [外部项目研究与兼容性](AIDIAG/research/external_reference_lumix-s5-all-in-one.md) |

## 参与项目

最有帮助的反馈是一段具体的拍摄经历。比如「拍采访时白平衡突然变了，希望在两条素材之间提醒我」。欢迎在 [Issues](https://github.com/LDF8899/S5-Copilot/issues) 写下你的机型、拍摄设置和希望噜咪开口的时机。没有相机也可以参与[脱敏回放、规则测试和翻译](ROADMAP.md#参与验证)。

如果你也想看看一代 S5 还能做什么，欢迎给 **S5 Copilot** 点个 Star。

<details>
<summary><strong>开发者入口 · 构建、源码、测试与历史版本</strong></summary>


## 换电脑先看这里

1. 读 [开发环境与从零构建](开发环境.md)，按工作内容装依赖。手机现有 0.4 不用卸载，开发版可并排安装。日常编译语音插件不需要原厂固件。
2. 读 [交接记录](AIDIAG/交接.md) 顶部的当前进度。只带手机和 SD 卡可以继续编码、构建、回放已有测试与模拟通信。机身麦克风、热点分流、扬声器和 Q 键 需要相机实测。
3. 有相机时先按[视觉诊断指南](AIDIAG/Voice/视觉诊断V71.md)测试三张色卡并保留日志，再单独验证 Q 键和语音。

| 工作内容 | 入口 |
| --- | --- |
| 相机按键、采集、Wi-Fi、文字叠加、扬声器 | [aimic.c](AIDIAG/Luminol/plugins/aimic.c) · [主机模拟](AIDIAG/Luminol/tests/test_aimic_host.c) · [QEMU 用例](AIDIAG/Luminol/tools/test_aimic_qemu.py) |
| 安卓界面、前台服务与专用 Wi-Fi | [Main](AIDIAG/Voice/android/src/Main.java) · [LinkService](AIDIAG/Voice/android/src/LinkService.java) · [CameraWifi](AIDIAG/Voice/android/src/CameraWifi.java) |
| 传输、问答、语音分段 | [Receiver](AIDIAG/Voice/android/src/Receiver.java) · [DeepSeek](AIDIAG/Voice/android/src/DeepSeek.java) · [SpeechAudio](AIDIAG/Voice/android/src/SpeechAudio.java) |
| 研究依据 | [早期可行性](S5-AI-feasibility.md) · [音频采集分析](AIDIAG/research/audio_capture_analysis.md) · [相机参数/识图/RAW/探针](AIDIAG/research/camera_telemetry_and_vision.md) · [外部参考项目审查](AIDIAG/research/external_reference_lumix-s5-all-in-one.md) · [来源与证据](AIDIAG/research/evidence.json) · [六轮实测](AIDIAG/real/) |
| 操作与故障复盘 | [配对、免密钥测试与问答](AIDIAG/Voice/DeepSeek-0.2.md) · [连续录音与后台连接](AIDIAG/Voice/0.3测试.md) · [0.4 分流与朗读](AIDIAG/Voice/0.4测试.md) |
| 0.4 历史安装件 | [AIMIC.S5P](AIDIAG/Voice/dist/AIMIC.S5P) · [S5Voice.apk](AIDIAG/Voice/dist/S5Voice.apk) · [SHA-256 记录](AIDIAG/Voice/dist/card.json) |
| 历史快照 | [0.1](AIDIAG/Voice/backup-0.1/) · [0.2](AIDIAG/Voice/backup-0.2/) · [0.3](AIDIAG/Voice/backup-0.3/) |

</details>

## 0.4 已知边界

- 0.3 实机连续收音成功。0.4 已通过模拟传输、双缓冲切换和 SDK 加载检查，真实网络分流及朗读听感仍待复测。
- 收音最长约 12 秒。手机只保留最近一条录音，重要录音先导出。问答只使用本次语音转写，没有实时画面、定位或曝光参数输入。
- 本地测试不需要 API Key。开启问答后新录音会发往 DeepSeek，可能产生费用。可选系统离线中文朗读或另计费的云端朗读。密钥和相机热点密码只在手机填写。
- 手机与机身通过独立热点上的明文 TCP 传输，配对码用于人工核对。只在可信热点使用。录音和朗读时不要同时录像、热卸载或断电。
- 原厂固件、固件解包、私人 RAW/WAV、Android 签名库、个人凭据和 SDK 中的热点私钥头文件不在仓库。早期记录中的本机路径、录音试听链接仅供追溯。无需运行 SD 卡根目录更新包。

## 来源

相机端保留 S5 助手 3.5.0 的 Luminol 源码基础及相关开发文档，见 [SDK 构建说明](AIDIAG/Luminol/BUILD-350.txt)、[MIT 许可](AIDIAG/Luminol/LICENSE) 和 [第三方声明](AIDIAG/Luminol/THIRD_PARTY_NOTICES.md)。PB03 与 SwitchLog 的 4.1.0 构建请按[底座同步记录](AIDIAG/Voice/底座同步410.md)生成独立开发树。
