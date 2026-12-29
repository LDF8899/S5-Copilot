# 一代 DC-S5 原生 Log 诊断 LP1

适用于 MC801 V2.90、Luminol 3.5.0 ABI v3。插件独立编译和主机模拟已通过，待 QEMU 共载与实机验证。按当前 0x0675F21C 分支 0 的反汇编假设，仅读取 8 个候选 RAM 槽以及格调和录制状态。启动时只注册菜单，诊断需手动开启。每次运行最多 180 秒或四段录像。

## 独立构建

参考[开发环境](../../开发环境.md)启用 WSL 虚拟环境和 Arm 工具链，在仓库根目录运行 `python3 dev/build-camera.py --plugin logprobe`。产物为 `build/LOGPROBE.S5P`。默认构建仍为 AIMIC。见[原厂参数调查与离线对照](../research/DC-S5-native-log.md)。

## 一次测量

1. 备份现有卡上的 MODS/LIST.TXT。把本地构建的插件复制到卡上 MODS/LOGPROBE.S5P，在 MODS/LIST.TXT 独立一行添加 LOGPROBE.S5P。总数需在底座容量内。若已满，先在这份备份的副本中注释一个闲置插件。恢复时还原原清单，移除本次新增文件。
2. 用固定机位、稳定照明、手动曝光和手动白平衡拍同一张灰阶与色卡。推荐 ISO 640、同一 10-bit MOV 规格，关闭查看辅助、自动 ISO 及其他调色插件。打开全局调试日志，进入「Log 诊断」，点一次「开始或提前结束」。
3. 依次选择 **标准 → V-Log → 标准 → V-Log**。每次退出菜单等 2 秒，录 5 秒，停录后再等 2 秒。中途不要切到回放。记录四个文件名。第 4 段停止后等 5 秒，回到诊断页确认「已保存」。若提前结束，缺失的阶段会被跳过。
4. 等写卡灯熄灭，正常关机。保存卡根目录 S5_DK.LOG 和四个原始 MOV。日志环为 4 KiB，分析之前尽早归档本次文件。
5. 在仓库根目录运行下方命令。仅有日志时可去掉 --movies 和其后四个路径。带视频时会用 ffprobe 读取松下 XML、ISO 和录制规格，文件顺序由操作者指定。

```powershell
python -X utf8 dev/read-logprobe.py S5_DK.LOG --movies A1.MOV B1.MOV A2.MOV B2.MOV
```

## 判读

每 100 ms 检查录像状态。0 为开录前最近的待机采样（约每 500 ms），1 为检测到开录，2 为开录至少 1.5 秒后，3 为检测到停录至少 500 ms 后。调度延时会影响精度，无法定位到视频首帧。日志行依次为片号、阶段、会话相对毫秒、录像标志、格调和两个候选副本、双读不一致位图、8 槽摘要。每槽的四组 16 位指纹分别对应 +0x864、+0x89C、+0x8D4、+0x90C，每组 28 个值，仅比较低 14 位。摘要存在碰撞可能。

先看录制稳定阶段。只有两次标准相同、两次 V-Log 相同、两组互异且双读一致的项才会输出。再看待机和停录阶段是否也出现。若无候选，需继续确认其余参数分支、动态槽轮换或量化方式。若出现候选，分别复测两轮，四段始终使用 V-Log，第一轮仅交替关闭和打开查看辅助，第二轮仅交替两档光圈，解析时加 --control。控制组也反复变化的项需要进一步区分。结论只能定位相关性，下一轮才能针对少量候选采集完整节点值、测试单调性并对齐 MOV 灰阶响应。

## 主机复现

在 WSL 的 AIDIAG/Luminol 目录运行。主机模拟只让槽 3 的 +0x8D4 随格调切换，四个阶段都应找到这组差异。该地址用于模拟验证。

```bash
gcc -std=gnu11 -O1 -Wall -Wextra -Werror -no-pie -fsanitize=address,undefined -DS5_HOST_TEST -Isdk/include tests/test_logprobe.c -o /tmp/s5-test-logprobe
/tmp/s5-test-logprobe > /tmp/s5-logprobe-sim.txt
python3 ../../dev/read-logprobe.py /tmp/s5-logprobe-sim.txt
```
