# S5 语音 0.2

当前版本请看 [免密钥测试、DeepSeek 设置与机身朗读](DeepSeek-0.2.md)。[插件](dist/AIMIC.S5P) · [安卓应用](dist/S5Voice.apk) · [部署校验](dist/card.json)。0.1 真实 Wi-Fi 收音已获用户确认。以下为 0.1 阶段记录，旧文件见 [备份](backup-0.1/README.md)。

## S5 语音 0.1 · 实机验证

适用于本机一代 DC-S5、S5 助手 3.5.0 NET 及本次已实测的音频配置。已安装的插件和手机应用使用相同的协议。当前只做本地录音传输、回放、导出。不会调用云端或手机麦克风。

## 第一次使用

1. 安全弹出 LUMIX 卡，关机插回卡槽 1，P 档开机。无需更新固件。不要同时启动旧的 AI 采集诊断。
2. 断开原厂 Wi-Fi 和蓝牙连接。在 Luminol → LUMIX Lab 开启「独立热点」，等显示热点就绪。查看「热点名称/密码」，让手机连接此 Wi-Fi。手机提示无互联网时保留连接。无需运行松下手机应用。
3. 机身进入 Luminol → AI 语音，按「开启或关闭接收连接」。手机打开「S5 语音」，点「连接相机」。手机和相机均显示六位数字，完全一致才在相机点「配对码一致，允许连接」。不同则关闭并重开相机端连接。仅在可信的相机独立热点使用，协议用明文 TCP，配对码用于人工识别设备，没有应用层加密。
4. 显示已连接后半按快门回到取景。长按 LVF 约 0.45 秒，看到「正在聆听」后开始说话。先试 3 秒，然后再试 8 秒，松开发送，到 12 秒自动结束。不要在聆听中使用快门、切换模式、休眠、热卸载插件或关机。录音中按红色录像键会尝试取消本次收音。
5. 手机应出现波形、收到的秒数和播放按钮。手机完整落盘后相机才会提示收到。每次只保留最新一条，选「导出 WAV」可另存。导出时会离开前台，返回后重新配对。应用不在后台收音。
6. 测完在手机断开，关闭机身 AI 语音及独立热点。配对期间取景下 LVF 短按也被占用，断开后恢复。若出现停止异常，等机身结束写卡后正常关机，暂停测试。若需回退，关机取卡，只删除 MODS/LIST.TXT 最后一行 AIMIC.S5P。[清单备份](../before/LIST.pre-AIMIC.TXT)。

## 验证与排查

- 如连不上，记录手机文字及相机连接状态。确认手机 Wi-Fi 地址属于 192.168.54.x，手机保留相机热点，本地网络权限可用，应用保持前台。应用只将相机 TCP 套接字绑定到该 Wi-Fi。
- 如已连接但没有聆听提示，记录是否切换了取景器、是否有其他 LVF 绑定。如有中断，记录是否超过 2.7 秒，保留调试日志 S5_DK.LOG 中的 [AIMIC] 行。断开或异常丢弃未完成采集。相机没有另存语音文件。
- 已通过 ARM 构建检查、QEMU 22 插件共载热卸载、主机 ASan/UBSan 模拟、电脑 TCP 和一加 Ace 5 通过 USB 转发 TCP 的接收代码测试。端到端测试使用合成输入，逐样本验证 8 秒和约 12 秒，第三条中断不覆盖旧文件。故障注入会有 start failed、discarded 等预期日志。真实相机按键、HUD、DMA 回绕和真实 Wi-Fi 尚待验证。
- [实机接收测试日志](dist/phone-test.log) · [QEMU](dist/micq.log) · [写卡核验](dist/card.json) · [相机插件](dist/AIMIC.S5P) · [测试签名 APK](dist/S5Voice.apk)

## 开发交接

- [AIMIC 源码](../Luminol/plugins/aimic.c) 使用原有 S5 助手工程。1 MiB 的缓冲区有 512 页，每页 256 帧。检查地址顺序并滞后两页读取，主通道平均为 48 kHz 单声道 16-bit LE，最长 12 秒。保守丢弃末端两页，实测长度会略短。独立录音与传输分开，总堆需求约 2.1 MiB。当前暂不使用手机语音识别或 API 密钥。
- [安卓接收逻辑](android/src/Receiver.java) 和 [主界面](android/src/Main.java)。手机向 192.168.54.1:53515 发送 ASCII 的 S5AI 和六位数字，机身确认回 RDY1。空闲 PING/PONG。每条 S5V1 加小端 32 位序号和字节数，接 PCM。安卓完整保存为 WAV 后回 OKAY。传输不完整则丢弃临时文件。
- 构建沿用 WSL Ubuntu 的 ~/s5diag350/work，按交接说明同步源码。运行 tools/build_devkit.py --mod-only --no-firmware --sanitize-host，再运行 tools/run_qemu_suite.py --only aimic,allplg。以 gcc -O1 -g -no-pie -fsanitize=address,undefined -DS5_HOST_TEST -Isdk/include tests/test_aimic_host.c -o ../hostmic 构建模拟器。Windows 使用 pwsh -File android/build.ps1 构建本地测试包。运行 python tests/loopback.py 做主机联调，已连接授权手机时可加 --android 验证手机运行时。临时端口和测试文件在结束时清理。
- 下一阶段先确认真实录音跨页没有断音，再接安卓端中文 ASR 或支持音频输入的模型。确认服务商支持 WAV 规格，必要时在手机重采样。聊天中不要粘贴密钥。
