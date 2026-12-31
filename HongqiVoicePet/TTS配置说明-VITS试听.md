# 洪起：本地文字转语音配置

目录：D:\HongqiVoicePet。复用现有 Python 3.13 虚拟环境。
模型：sherpa-onnx 的 vits-icefall-zh-aishell3，CPU 推理，中文，174 个预置音色。
本文件和测试脚本已准备，模型尚未下载，尚未验证实际合成。

## 1. 检查依赖

```powershell
cd D:\HongqiVoicePet
.\.venv\Scripts\python.exe -c "import sherpa_onnx, soundfile; print('依赖就绪')"
```

如果缺少依赖：

```powershell
.\.venv\Scripts\python.exe -m pip install sherpa-onnx soundfile
```

## 2. 下载并完整解压模型

浏览器下载链接：
https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-icefall-zh-aishell3.tar.bz2

将文件保存到 D:\HongqiVoicePet 后执行：

```powershell
tar -xvf vits-icefall-zh-aishell3.tar.bz2
```

也可以用终端下载（网络正常时）：

```powershell
curl.exe -L --fail --retry 3 -o vits-icefall-zh-aishell3.tar.bz2 "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-icefall-zh-aishell3.tar.bz2"
```

下载命令失败时不要继续解压，改用浏览器下载。浏览器应把模型存到本项目目录。

预期文件：

```text
D:\HongqiVoicePet\
  tts_test.py
  .venv\
  vits-icefall-zh-aishell3\
    model.onnx
    lexicon.txt
    tokens.txt
    phone.fst
    date.fst
    number.fst
```

保留完整模型包的附属文件及许可说明，不要只复制 model.onnx。

## 3. 合成并播放

```powershell
.\.venv\Scripts\python.exe tts_test.py --text "你好，我是洪起，很高兴见到你。" --play
```

默认音色编号 21。WAV 输出为 D:\HongqiVoicePet\tts_output.wav。
--play 使用 Windows 默认声音输出；要用 W820NB 收听，在 Windows 声音设置中选择它作为输出设备。

只生成文件：

```powershell
.\.venv\Scripts\python.exe tts_test.py --text "今天也要保持好心情。"
```

换音色、调整语速、保留不同输出文件：

```powershell
.\.venv\Scripts\python.exe tts_test.py --text "你好，我是洪起。" --sid 41 --speed 1.1 --output voice41.wav --play
```

音色编号范围 0 到 173，可试听 21、41、45 等，编号不代表固定性别或风格。
语速 1.0 正常，1.1 稍快，0.9 稍慢。

## 4. 验证与边界

下载完成后断网再合成，验证语音生成离线可用。ASR 与 TTS 是两个不同模型。
本模型主要用于中文，英文缩写、多音字和数字读法需试听；首版让 DeepSeek 尽量输出简短中文。
TTS 不使用麦克风，因此不受 Python 麦克风权限开关影响。
当前脚本每次运行都会加载模型；后续服务会在启动时加载一次。
板端接入时需把生成音频转换为协商的 16 kHz 单声道并编码为 Opus。

官方参考：https://k2-fsa.github.io/sherpa/onnx/tts/pretrained_models/vits.html
