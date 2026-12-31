# 洪起黄山派移植

洪起使用独立固件，目标为 SF32LB52 黄山派（sf32lb52-lchspi-ulp_hcpu）。开发板负责界面、录音和播放，电脑运行 SenseVoice 和 GPT-SoVITS。

## 使用

1. 用 USB 数据线连接黄山派。有外接喇叭时，把喇叭接到开发板的 SPK 接口。
2. 在本目录运行 `pwsh -NoProfile -File start-tts.ps1`。等待本机 TTS 服务启动。
3. 在另一个终端运行 `start-bridge.cmd --port COM9`。连接后板端显示 Ready。
4. 点 Talk 开始录音，点 Done 结束，也可等约 5 秒自动结束。电脑识别并合成语音，开发板收到后开始播放，嘴部跟随声音强弱变化。

串口运行于 460800 波特，传输 16 kHz、16 位单声道音频。

## 接入 DeepSeek

打开电脑端 `board/deepseek.local.json`，把 `DEEPSEEK_API_KEY` 的值 `YOUR_DEEPSEEK_API_KEY` 换成自己的 API Key 并保存。语音桥会在生成每次回复前读取该文件，保存后下一次对话生效。保留占位值时，语音桥也支持读取已有的 `DEEPSEEK_API_KEY` 环境变量。两处都未配置时，洪起在本机复述。

洪起默认用 `deepseek-flash`。电脑会把最终识别出的文字发给 DeepSeek，拿到回复后再生成字幕和语音。录音识别和语音合成在电脑上运行。请将带有真实 Key 的配置文件留在本机。

## 验证与恢复

- 运行 `pwsh -NoProfile -File build.ps1` 编译固件。
- 用 `start-bridge.cmd --test-wav ..\recording.wav` 测试电脑识别与合成，生成 `voice-check.wav`。
- 2026-11-13 已核对实际加载微软签名 CH340 3.8.2023.2。新固件通过烧录读回校验，串口报告 LCD 初始化、首帧绘制和握手成功，电脑已收到板端实录并发回合成语音。
- `backup/solution-full-20261113.bin` 为原 Solution 的完整 16 MiB Flash 备份。大小和 SHA-256 记录在 `backup/backup-manifest.json`。恢复时先退出语音桥，再运行 `pwsh -NoProfile -File flash-board.ps1 -Port COM9 -RestoreSolution`，写回洪起安装所覆盖的启动区。恢复脚本会先核对备份和当前串口驱动。
