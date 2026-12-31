# SwitchLog R1 视频曲线试验包

仅适用于一代 DC-S5 V2.90 和 S5 助手 4.1.0。R1 与普通版二选一。尚未在真机上验证录像、菜单和写卡，不要直接用于重要拍摄。先下载并打开 [R1 研究报告](../AIDIAG/Voice/dist/SwitchLog-R1/R1研究报告.html)，原厂对照、型号证据、社区项目与测试方法均可离线阅读。

[机身插件](../AIDIAG/Voice/dist/SwitchLog-R1/MODS/lc3curve.s5p) · [拟合数据](../AIDIAG/Voice/dist/SwitchLog-R1/compare.csv) · [R1 节点指南](../AIDIAG/Voice/dist/SwitchLog-R1/Resolve/使用指南.html)

仓库提供报告、插件和验证数据。按文末命令生成完整 Resolve 目录，输出包含 LUT、DCTL、导入脚本和测试图。插件 SHA-256 为 `e43c6e1e3f9c4801ef5fbcc9a34f0821d6169e5398ca7b6351369d7256c65d8b`。已在重启后核对插件加载，实拍效果仍待验证。

## 相机和回退
1. 关机后备份卡上 MODS/lc3curve.s5p 和 MODS/LIST.TXT。只把 MODS/lc3curve.s5p 复制到卡上同名位置。保持清单中 lc3curve.s5p 单独一行，不得重复加载。保留其他插件，清单最多 24 项。回退时关机并恢复原插件和原清单。
2. 进入 SwitchLog R1，原厂 V-Log 基础上选曲线。录制前等待回执和 XMP Ready。停录后至少留 3 秒，确认 XMP OK 再继续。原片与同名 XMP 一起保存。LP5 原厂对照时应关闭 SwitchLog。
3. 本轮只优化 G48。LogC3、LogC4 不变。G28 照片表沿用旧版，照片与取景可能亮度不同。ISO、传感器、色域矩阵和原片标签未改。菜单 0 EV 只表示不再做全局缩放补偿，局部拟合误差依旧存在。

## 导入与调色
每次拍摄建立单独 R1 目录。改动的五条曲线有新 G48 指纹，旧版与试验版工具会跳过对方的这五种指纹。两条 ARRI 表相同。文件名的品牌后缀不含版本号，不要丢弃 XMP 或混用同名 LUT。原卡先完整备份，导入脚本只处理能确认的片段。
打开 Resolve/使用指南.html。使用 Resolve/import_switchlog.py 导入 R1 视频。把 Resolve/SwitchLogR1_G48 整个目录放入 LUT 目录。普通 YRGB 下先套 R1 曲线对应 1D LUT，再用 Panasonic V-Gamut / V-Log 到 DWG / Intermediate 的 CST。停止使用旧版 EV 补偿。Studio 批量匹配的首节点标签为 SWITCHLOGR1。DCTL 与 1D LUT + 输入 CST 二选一。旧版素材仍用旧版工具包。
本包已做离线数学测试、模拟卡、SDK 和 QEMU 验证。尚未在 Resolve 里运行脚本或做 GPU 编译验证。compare.csv 对照旧版和 R1，Resolve/validation.csv 检查逆变换。

## 开发复现
在仓库根目录运行 python -X utf8 dev/switchlog_r1.py。依赖 NumPy。它生成隔离的 build/SwitchLog-R1/source/dev 及离线报告。再运行 python -X utf8 build/SwitchLog-R1/source/dev/resolve_switchlog.py --out build/SwitchLog-R1/Resolve。
在 dev/sync-runtime410.py 的正常命令中追加 --switchlog-r1 并使用新的 --name 才会准备 R1 构建目录。默认构建仍为普通版。拟合器不可达状态用无穷大表示，避免超出 323 的路径被当成可行解。
