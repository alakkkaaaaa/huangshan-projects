# 黄山派项目合集

目标板为 SF32LB52 黄山派。手表应用以 Solution v2.4.0.34 为基准，独立固件使用 sf32lb52-lchspi-ulp_hcpu。请先完整解压到新的短路径目录，保留各工程的相对位置。

## 找到要用的版本

| 项目 | 已有成品 | 源码与说明 |
| --- | --- | --- |
| 小D 语音桌宠 | 应用包/小D-Solution应用.zip | hongqi-solution 内含板端应用与电脑语音桥 |
| 洪起手表版 | 应用包/洪起-Solution应用.zip | 历史安装包，与小D共用 hongqi 标识。现有应用源码对应小D，安装另一版可能覆盖原版 |
| 番茄待办 | 应用包/番茄待办-Solution应用.zip | focus-solution 内含界面、计时服务和共享头文件 |
| 2048 | watch-2048/JA_2048.zip | watch-2048/README.md 内有预览和安装方法，电脑可运行启动预览.ps1 |
| 洪起独立固件 | HongqiVoicePet/board/firmware/project/build_sf32lb52-lchspi-ulp_hcpu | HongqiVoicePet/board 内含固件工程、串口语音桥与 README.md |
| 电脑桌宠预览 | HongqiVoicePet/preview | 参见 HongqiVoicePet/预览说明.md |

外层 ZIP 用于归档。手表应用请选表格中的内层 ZIP，保留其原始目录及校验。独立固件会改写启动区，使用手表应用时无需刷入它。原板的 Flash 备份留在原电脑 D:\HongqiVoicePet\board\backup，未随包分发。flash-board.ps1 会校验备份，缺少备份会停止，请保留此保护。原文档的串口号和历史实测记录仅供参考。

## 重新构建

在解压后的合集根目录打开 PowerShell。小D 和番茄待办共享文件，请保留 hongqi-board、hongqi-solution、focus-solution 和 reference 四个相邻目录。hongqi-board 提供图像生成素材，独立固件在 HongqiVoicePet/board。

- 使用 SiFli SDK v2.5.1 和 Arm GNU Toolchain 14.2.1。脚本默认 SDK 在 D:\siifli\SiFli-SDK\v2.5.1，工具链在用户目录的 .sifli 下，换电脑时按需调整两个 build.ps1。
- 使用带 Pillow 的 Python，可用环境变量 HUANGSHAN_PYTHON 指向解释器。运行 pwsh -NoProfile -File ./focus-solution/build.ps1 或 pwsh -NoProfile -File ./hongqi-solution/build.ps1，分别生成 build/focus.zip 和 build/hongqi.zip。后者是小D。
- 合集里的构建脚本优先使用随包附带的参考头文件和 hcpu.map，并支持指定 Python。未改动的原脚本副本在 reference/原始构建脚本。原项目目录未改动。
- 2048 的开发测试见 watch-2048/README.md。独立固件的构建入口为 HongqiVoicePet/board/build.ps1。
- reference/Solution/安装记录.md 保留官方固件下载地址和校验值。SDK、工具链和官方系统镜像需另备。历史记录中提及的机器日志和驱动备份不在包内。

## 语音环境

小D 使用 hongqi-solution/start-xiaod.cmd，依赖 Windows 中文语音、SenseVoice 识别模型及 Python 环境。原语音桥按 D:\HongqiVoicePet\board 定位，迁移时请按实际目录调整 agent_bridge.py 和启动脚本，确认实际串口。Python 依赖包括 numpy、pyserial、sherpa-onnx、soundfile。洪起独立固件的语音合成另需 GPT-SoVITS 及自己的参考音频，详见 HongqiVoicePet 目录的配置说明。

未收录虚拟环境、模型权重、私人录音、训练数据、真实 API 密钥、设备镜像、运行日志或临时编译缓存。需要在线问答时请在本机从 deepseek.example.json 复制出 deepseek.local.json 并填写自己的密钥。开启后识别文本会发送至对应服务。

## 打包验证

- 4 个原始应用 ZIP 均通过 ZIP 和逐文件 CRC32/MPEG-2 校验。
- 小D、番茄待办按上述工程布局重新编译，生成的 10 个安装文件与原版逐字节相同。
- 2048 的 21 项规则测试和手表接口模拟测试通过。
- 独立固件保留原有三个二进制文件与 sftool_param.json。本次没有烧录设备、连接串口或运行语音服务。
- SHA256SUMS.txt 列出除清单本身外的所有文件。
