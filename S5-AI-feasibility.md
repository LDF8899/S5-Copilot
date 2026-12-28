# DC-S5 一代 · S5助手 3.5.0 机身语音助手可行性

目标是由机身麦克风收音，相机只负责发起请求、传数据和显示回复。安卓负责语音识别、实时天气查询、图像理解和参数建议。不开手机麦克风，不自动修改拍摄参数。

## 只读检查

- [随附源码](D:/松下/S5助手3.5.0_Windows_x64/S5助手3.5.0/Source/Luminol/Runtime350.zip) 基于 358f71af，包含独立整合。后续开发以此为准。参见[运行清单](D:/松下/S5助手3.5.0_Windows_x64/S5助手3.5.0/runtime/manifest.json)和[无线说明](D:/松下/S5助手3.5.0_Windows_x64/S5助手3.5.0/NET与LUMIXLab使用说明.txt)。
- SD 上的核心和全部 20 个插件与 Payload 同名文件逐一比对 SHA-256 均相同。安装镜像也与 NET 包一致。这不能证明机身当前的底座版本或热点状态。
- 清单选择了 19 个插件，含 lumixlab。19 个 S5P3 文件的版本和载荷 CRC 均通过，载荷加静态零初始化区共 329860 字节。文档上限为 24 个、分段共 1012 KiB。轻量插件预计有空间，仍需验证堆、菜单资源和实际加载情况。
- 未读取 DCIM 照片或视频，未修改 SD 或安装包。已做实机 USB 枚举，未做插件、安卓或 QEMU 联调。

## 实机 USB 检查记录

Windows 识别到 DC-S5（04DA:2370，WinUSB，USB 服务模式）。仅枚举系统录音端点和标准 USB 描述符，没有发起厂商命令或读写机身内存。设备报告两个配置，各有一个厂商专用接口（FF/A0/B0），两个批量端点和一个中断端点。两者都未声明 USB Audio Class。Windows 和 FFmpeg 均未列出 S5 录音输入，故没有录音。

切换至 PC (Tether) 后，DC-S5 重新枚举为 04DA:2374，Windows 使用 WPD/MTP。两个配置各有一个静态图像传输接口（06/01/01），没有 USB Audio Class。系统和 FFmpeg 均未出现 S5 录音输入。未调用其他麦克风。

以上结果只说明两种模式均不能通过标准 USB 音频输入采集，不能用来判断固件内部能否取到机身麦克风数据。松下的 [LUMIX Webcam Software 说明](https://av.jpn.support.panasonic.com/support/global/cs/soft/download/lumix_webcam.html) 也说明该软件不提供电脑音频输入。

## Runtime350.zip 内的开发依据

以下路径相对于压缩包内 Luminol 目录。

| 文件 | 线索 |
|---|---|
| sdk/include/s5_service_abi.h 第 26–36 行 | 11 项服务，未见麦克风录音服务 |
| 同文件第 96、145–150、170、196–199 行 | 文件定位、HUD、弹窗、按键绑定、TCP 收发 |
| sdk/include/s5_net_abi.h 第 68 行 | 单帧载荷上限 4096 字节，需要分块、超时与断线处理 |
| plugins/lumixlab_inc/s5_lab_gallery.h 第 9、877 行附近 | 已有 MP4/MOV 索引及照片缩略图提取逻辑 |
| plugins/AGENTS.md 和 docs/guides/plugin-development.md | S5P3，8.3 文件名，注册纯内存，耗时任务延后，单函数栈最多 1024 字节，大缓存按需分配。卸载清理资源，关机不写卡，使用统一日志。按要求执行主机检查及 QEMU 验证 |

## 机身取音的三个候选方案

1. **直接无线对话**。未找到无需录像即可读出连续麦克风采样的实例。必须先在不录像、不用手机麦克风时取得可听懂的语音，再验证结束后录影、休眠、回放和卸载正常。电平跳动不算通过。
2. **录像后提问**。仅在用户接受时采用。由用户明确选择已结束写入的短片，安卓判断有无音轨并解码。先验证离线样片，再验证按需传输。不得默认上传最近视频、扫描整张卡或自动删除文件。
3. **HDMI 输出转安卓 USB 采集设备**。先验证拍照待机是否带声音、采集设备是否提供 USB 音频输入、安卓是否选中外部音源。断开后停止，禁止回退到手机麦克风。未做硬件验证。

## 后续验证

- 优先确认机身取音。若只接受纯无线直接对话，解决采集之前不要把插件视为可交付。
- 用独立插件和安卓前台应用测试本地 Wi-Fi 中文消息往返。配对由用户确认，不接管既有热点。验证安卓联网、断开重连、相机录制期间及卸载行为。
- 天气用手机授权位置或指定城市及带时间戳的数据。构图仅用明确选中的预览。曝光建议可读照片 EXIF，标注为上张照片数据。缺少画面和参数时给通用建议。
- 明确触发收音，显示状态并可取消。默认不上传原片，不记录语音及对话，不在卡上存 API 密钥。

## 公开资料

- [双声道电平研究](https://github.com/mide233/lumix_s5_research/blob/99016c1493b6bd736243223fb7e7e0870911fb20/notes/SENSOR_ISP_RAW_AND_LIVEVIEW.md#L368-L405) 和 [视频录音编码研究](https://github.com/mide233/lumix_s5_research/blob/99016c1493b6bd736243223fb7e7e0870911fb20/notes/DISPLAY_AUDIO_STORAGE_LINUX_COPROC.md#L317-L322)
- [松下 DC-S5 说明书 HDMI 声音输出](https://www.panasonic.com/content/dam/Panasonic/au/en/PDF/DC-S5-basic-user-manual.pdf#page=136)
- [Android USB 音频](https://source.android.com/docs/core/audio/usb)、[网络选择](https://developer.android.com/reference/android/net/Network) 和 [媒体提取](https://developer.android.com/reference/android/media/MediaExtractor)
