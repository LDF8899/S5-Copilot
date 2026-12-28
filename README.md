# S5 Voice · 一代 LUMIX DC-S5 语音助手

**当前版本 0.4，手机和 SD 卡已部署。** 在取景画面长按 LVF 约 0.45 秒，用机身麦克风说话，松开后由安卓处理。相机显示回答，可选机身扬声器朗读。仅适用于本项目验证过的一代 DC-S5（MC801、V2.90 系列、S5 助手 3.5.0 NET 环境）。

## 换电脑先看这里

1. 读 [开发环境与从零构建](开发环境.md)，按工作内容装依赖。手机现有 0.4 不用卸载，开发版可并排安装。日常编译语音插件不需要原厂固件。
2. 读 [交接记录](AIDIAG/交接.md) 顶部的当前进度。只带手机和 SD 卡可以继续编码、构建、回放已有测试与模拟通信。机身麦克风、热点分流、扬声器和 LVF 需要相机实测。
3. 有相机时按 [0.4 测试步骤](AIDIAG/Voice/0.4测试.md) 操作。优先确认其他应用能否使用移动网络、锁屏是否断线、长回答是否还卡顿。

| 工作内容 | 入口 |
| --- | --- |
| 相机按键、采集、Wi-Fi、文字叠加、扬声器 | [aimic.c](AIDIAG/Luminol/plugins/aimic.c) · [主机模拟](AIDIAG/Luminol/tests/test_aimic_host.c) · [QEMU 用例](AIDIAG/Luminol/tools/test_aimic_qemu.py) |
| 安卓界面、前台服务与专用 Wi-Fi | [Main](AIDIAG/Voice/android/src/Main.java) · [LinkService](AIDIAG/Voice/android/src/LinkService.java) · [CameraWifi](AIDIAG/Voice/android/src/CameraWifi.java) |
| 传输、问答、语音分段 | [Receiver](AIDIAG/Voice/android/src/Receiver.java) · [DeepSeek](AIDIAG/Voice/android/src/DeepSeek.java) · [SpeechAudio](AIDIAG/Voice/android/src/SpeechAudio.java) |
| 研究依据 | [早期可行性](S5-AI-feasibility.md) · [音频采集分析](AIDIAG/research/audio_capture_analysis.md) · [来源与证据](AIDIAG/research/evidence.json) · [六轮实测](AIDIAG/real/) |
| 操作与故障复盘 | [配对、免密钥测试与问答](AIDIAG/Voice/DeepSeek-0.2.md) · [连续录音与后台连接](AIDIAG/Voice/0.3测试.md) · [0.4 分流与朗读](AIDIAG/Voice/0.4测试.md) |
| 已部署文件 | [AIMIC.S5P](AIDIAG/Voice/dist/AIMIC.S5P) · [S5Voice.apk](AIDIAG/Voice/dist/S5Voice.apk) · [SHA-256 记录](AIDIAG/Voice/dist/card.json) |
| 历史快照 | [0.1](AIDIAG/Voice/backup-0.1/) · [0.2](AIDIAG/Voice/backup-0.2/) · [0.3](AIDIAG/Voice/backup-0.3/) |

## 已知边界

- 0.3 实机连续收音成功。0.4 已通过模拟传输、双缓冲切换和 SDK 加载检查，真实网络分流及朗读听感仍待复测。
- 收音最长约 12 秒。手机只保留最近一条录音，重要录音先导出。问答只使用本次语音转写，没有实时画面、定位或曝光参数输入。
- 本地测试不需要 API Key。开启问答后新录音会发往 DeepSeek，可能产生费用。可选系统离线中文朗读或另计费的云端朗读。密钥和相机热点密码只在手机填写。
- 手机与机身通过独立热点上的明文 TCP 传输，配对码用于人工核对。只在可信热点使用。录音和朗读时不要同时录像、热卸载或断电。
- 原厂固件、固件解包、私人 RAW/WAV、Android 签名库、个人凭据和 SDK 中的热点私钥头文件不在仓库。早期记录中的本机路径、录音试听链接仅供追溯。无需运行 SD 卡根目录更新包。

## 来源

相机端保留 S5 助手 3.5.0 的 Luminol 源码基础及相关开发文档，见 [SDK 构建说明](AIDIAG/Luminol/BUILD-350.txt)、[MIT 许可](AIDIAG/Luminol/LICENSE) 和 [第三方声明](AIDIAG/Luminol/THIRD_PARTY_NOTICES.md)。请从本仓库的 `AIDIAG/Luminol` 开发。
