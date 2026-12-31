# 洪起：可训练音色的本地 TTS

配置验收：2026-10-15。GPU 运算、离线模型加载、中文合成、本地 API、训练 WebUI 和录音切分/标注均已验证。
测试句约 2.16 秒生成 4.48 秒、32 kHz 的 WAV；这是一轮测试结果，耗时会随句子和机器负载变化。示例：`output/tts-install-test.wav`。

当前方案为 GPT-SoVITS v2，使用独立 Python 3.12、PyTorch 2.6.0 + CUDA 12.4。
原有 `.venv` 为 SenseVoice 语音识别环境，保持独立；旧 `tts_test.py` 是 VITS 固定音色试听示例，当前方案不使用它。

## 日常文字转语音

1. 双击 `启动TTS服务.cmd`，等待终端显示服务在 127.0.0.1:9880 启动。
2. 双击 `合成语音.cmd`，合成默认测试句并播放；或在 PowerShell 执行：

```powershell
cd D:\HongqiVoicePet
.\.venv\Scripts\python.exe tts_client.py --text "你好，我是洪起，今天也一起学习吧。" --play
```

默认生成 `D:\HongqiVoicePet\output\tts.wav`。
播放使用 Windows 默认输出设备，需要用 W820NB 收听时，在系统声音设置里选它。
生成文字和语音都只经过本机服务，不调用云 TTS。

默认参考音频为你已有的 5 秒测试录音的副本：`voice-data/reference/test-reference.wav`。
对应文字由本地 SenseVoice 生成，保存于同目录 `reference.json`。请试听并校对 `prompt_text` 后再评估音色质量。
这是安装验证用的参考音频，不代表已经训练出洪起的专属音色。
可以准备另一段 3～10 秒干净录音，在 `reference.json` 更改绝对路径、准确文字和语言。

## 音色训练

为释放显存，先双击 `停止TTS服务.cmd`（或在 TTS 服务窗口按 Ctrl+C）关闭合成服务，再进行训练。

1. 将同一说话人、风格一致的干净录音放进 `voice-data/hongqi/raw`。
   建议准备 10～30 分钟，优先手机近距离或 USB 麦克风录音，保留原始文件。
2. 双击 `准备训练录音.cmd`。程序使用官方切分器分段，并复用现有 SenseVoice 在 CPU 上生成标注。
3. 逐段试听 `voice-data/hongqi/clips`，人工校对 `voice-data/hongqi/labels/hongqi.list`。
   标注格式为：`音频绝对路径|hongqi|ZH|与录音完全一致的文字`。
   删除噪声、重叠说话、空白和识别错误片段对应的标注行。
4. 双击 `打开音色训练.cmd`，在浏览器访问 http://127.0.0.1:9874 。
5. 模型版本选 v2，实验名使用 hongqi，文本路径填上述 `.list` 文件，音频目录填 clips 目录。
6. 在数据集准备页依次提取文本/BERT、HuBERT 与语义特征。
7. 在训练页分别训练 SoVITS 和 GPT。默认 batch size 已限制为 2；显存不足时降为 1。
   初次训练使用版本自带轮数作为起点，试听保留不同检查点，避免单纯提高轮数导致过拟合。
8. 在推理页加载匹配的 GPT 与 SoVITS 权重，用未出现在训练集的句子试听。
9. 满意后将 `GPT-SoVITS/hongqi_tts.yaml` 中的两个权重路径改为训练结果，再启动 API。

训练录音预处理工具不会覆盖已有标注和音频片段；再次处理时请用新的输出目录，避免丢失人工校对结果。
主训练路径不依赖额外下载云 ASR 模型；WebUI 中其他 ASR、去伴奏工具需要各自的可选权重，未包含在基础配置内。
尚未启动任何音色训练，因为当前没有确认的训练数据集。

## 本地接口与资源

- 合成 API：http://127.0.0.1:9880/docs
- 训练 WebUI：http://127.0.0.1:9874
- API 配置：`GPT-SoVITS/hongqi_tts.yaml`
- 官方源码版本：`GPT-SoVITS/SOURCE_COMMIT.txt`
- Windows 本地调整记录：`GPT-SoVITS/LOCAL_CHANGES.md`
- 安装后的固定依赖：`GPT-SoVITS/requirements-installed.txt`（验收后生成）

服务只绑定本机，不开启公网分享。默认启动入口开启本地模型离线模式。
未安装显卡驱动、系统 CUDA 或修改全局 Python。
DeepSeek 问答与桌宠动画尚未接入此 TTS 服务。
