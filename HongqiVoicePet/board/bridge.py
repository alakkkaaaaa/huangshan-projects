"""PC half of the Hongqi USB voice link. Models remain on this computer."""
import argparse
import binascii
from concurrent.futures import ThreadPoolExecutor
import io
import json
import os
from pathlib import Path
import re
import shutil
import struct
import time
import urllib.error
import urllib.request

import numpy as np
import serial
from serial.tools.list_ports import comports
import sherpa_onnx
import soundfile as sf

import captions

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / 'sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17'
DEEPSEEK_CONFIG = Path(__file__).with_name('deepseek.local.json')
DEEPSEEK_KEY_PLACEHOLDER = 'YOUR_DEEPSEEK_API_KEY'
RATE = 16000
MAX_RECORD = RATE * 2 * 5
MAX_PLAY = RATE * 2 * 14
MAX_FRAME = 1024
PING, PONG, REC_START, REC_PCM, REC_END, PLAY_BEGIN, PLAY_PCM, PLAY_END, ACK, ERROR, CAPTION, CAPTIONS_READY, CAPTION_SHOWN = range(1, 14)
INPUT_PREVIEW, REPLY_CAPTION, INPUT_FINAL = range(3)
PREVIEW_STEP = int(RATE * 2 * 0.75)

def packet(kind, data=b''):
    if len(data) > MAX_FRAME:
        raise ValueError('Frame exceeds limit')
    body = struct.pack('<BH', kind, len(data)) + data
    return b'HQ' + body + struct.pack('<H', binascii.crc_hqx(body, 0xffff))

class Link:
    def __init__(self, port):
        self.port = port
        self.buf = bytearray()
        self.captions_ready = False

    def send(self, kind, data=b''):
        self.port.write(packet(kind, data))

    def receive(self, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            start = self.buf.find(b'HQ')
            if start < 0:
                if len(self.buf) > 1:
                    del self.buf[:-1]
            else:
                del self.buf[:start]
                if len(self.buf) >= 5:
                    kind, length = struct.unpack_from('<BH', self.buf, 2)
                    if length > MAX_FRAME:
                        del self.buf[:2]
                        continue
                    size = length + 7
                    if len(self.buf) >= size:
                        body = self.buf[2:size-2]
                        crc, = struct.unpack_from('<H', self.buf, size-2)
                        if crc == binascii.crc_hqx(body, 0xffff):
                            del self.buf[:size]
                            return kind, bytes(body[3:])
                        del self.buf[:2]
                        continue
            self.buf.extend(self.port.read(min(8192, self.port.in_waiting or 1)))
        return None

    def send_wait(self, kind, data=b''):
        self.send(kind, data)
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            reply = self.receive(max(0, deadline-time.monotonic()))
            if reply == (ACK, bytes([kind])):
                return
        raise TimeoutError('开发板未确认音频数据')

    def play(self, pcm):
        self.send_wait(PLAY_BEGIN, struct.pack('<I', len(pcm)))
        for offset in range(0, len(pcm), MAX_FRAME):
            self.send_wait(PLAY_PCM, pcm[offset:offset + MAX_FRAME])
        self.send_wait(PLAY_END)

    def caption(self, channel, text):
        if self.captions_ready:
            for frame in captions.frames(channel, text):
                self.send(CAPTION, frame)
            if channel != INPUT_PREVIEW:
                deadline = time.monotonic() + 1
                while time.monotonic() < deadline:
                    if self.receive(max(0, deadline - time.monotonic())) == (CAPTION_SHOWN, bytes((channel,))):
                        print('开发板已显示' + ('回复字幕。' if channel == REPLY_CAPTION else '识别字幕。'), flush=True)
                        break

def request(url, payload, timeout, headers=None, limit=2000000):
    req = urllib.request.Request(
        url, data=json.dumps(payload, ensure_ascii=False).encode('utf-8'),
        headers={'Content-Type': 'application/json', **(headers or {})},
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as response:
            data = response.read(limit + 1)
    except urllib.error.HTTPError as exc:
        raise RuntimeError(f'服务请求失败，HTTP {exc.code}') from None
    if len(data) > limit:
        raise ValueError('服务返回内容超出大小限制')
    return data

def synthesize(text):
    ref = json.loads((ROOT / 'voice-data/reference/reference.json').read_text(encoding='utf-8-sig'))
    result = request('http://127.0.0.1:9880/tts', {
        'text': text, 'text_lang': 'zh',
        'ref_audio_path': ref['ref_audio_path'], 'prompt_text': ref['prompt_text'],
        'prompt_lang': ref.get('prompt_lang', 'zh'), 'text_split_method': 'cut5',
        'batch_size': 1, 'speed_factor': 1.0, 'media_type': 'wav',
        'streaming_mode': False, 'seed': 42, 'parallel_infer': True, 'use_cuda_graph': False,
    }, timeout=42)
    wave, rate = sf.read(io.BytesIO(result), dtype='float32', always_2d=True)
    samples = wave.mean(axis=1)
    if not len(samples):
        raise ValueError('语音合成返回空音频')
    if rate == 2 * RATE:
        samples = samples[:len(samples)//2*2].reshape(-1, 2).mean(axis=1)
    elif rate != RATE:
        positions = np.arange(round(len(samples) * RATE / rate)) * (rate / RATE)
        samples = np.interp(positions, np.arange(len(samples)), samples)
    if len(samples) * 2 > MAX_PLAY:
        raise ValueError('回答语音超过 14 秒，请缩短答复')
    peak = float(np.max(np.abs(samples)))
    if peak < 1e-5:
        raise ValueError('合成音频接近静音')
    gain = min(5, 0.68 / peak)
    return (np.clip(samples*gain, -.92, .92)*32767).astype('<i2').tobytes()

def recognize(model, samples, rate):
    stream = model.create_stream()
    stream.accept_waveform(rate, np.ascontiguousarray(samples, dtype=np.float32))
    model.decode_stream(stream)
    return stream.result.text.strip()


def recognize_pcm(model, pcm):
    samples = np.frombuffer(pcm, '<i2').astype(np.float32) / 32768
    text = recognize(model, samples, RATE)
    return text if any(char.isalnum() for char in text) else ''


def dump_pcm(pcm):
    try:
        samples = np.frombuffer(pcm, '<i2')
        if not len(samples):
            return
        out = Path(__file__).with_name('rec-dump')
        out.mkdir(exist_ok=True)
        name = time.strftime('%H%M%S') + '.wav'
        sf.write(out / name, samples, RATE, subtype='PCM_16')
        peak = float(np.max(np.abs(samples.astype(np.float32)))) / 32768
        print(f'录音已保存 rec-dump/{name}，{len(pcm)/(2*RATE):.1f} 秒，峰值 {peak:.3f}', flush=True)
    except OSError as exc:
        print(f'录音保存失败：{exc}', flush=True)


def conversation(link, recognizer, model, executor):
    audio = None
    last_ping = 0
    connected = False
    preview = None
    previewed_bytes = 0
    shown = ''
    preview_confirmed = False
    while True:
        now = time.monotonic()
        if now - last_ping > 1.5 and audio is None:
            link.send(PING)
            last_ping = now
        if preview is not None and preview.done():
            try:
                text = preview.result()
                if audio is not None and text and text != shown:
                    link.caption(INPUT_PREVIEW, text)
                    shown = text
            except (RuntimeError, ValueError) as exc:
                print(f'暂定识别失败：{exc}', flush=True)
            preview = None

        message = link.receive(.2)
        if message is None:
            if audio is not None and time.monotonic() - last_record > 4:
                audio = None
                link.send(ERROR)
            continue
        kind, data = message
        if kind == PONG and not connected:
            print('开发板已连接。点一下屏幕上的 Talk 开始录音。', flush=True)
            connected = True
        elif kind == CAPTIONS_READY and not data:
            if not link.captions_ready:
                print('开发板字幕已启用。', flush=True)
            link.captions_ready = True
        elif kind == CAPTION_SHOWN and audio is not None and data == bytes((INPUT_PREVIEW,)):
            if not preview_confirmed:
                print('开发板已在录音期间显示暂定字幕。', flush=True)
                preview_confirmed = True
        elif kind == REC_START and not data:
            audio = bytearray()
            last_record = time.monotonic()
            preview = None
            previewed_bytes = 0
            shown = ''
            preview_confirmed = False
        elif kind == REC_PCM and audio is not None:
            last_record = time.monotonic()
            if len(audio) + len(data) <= MAX_RECORD and data and len(data) % 2 == 0:
                audio.extend(data)
                if link.captions_ready and preview is None and len(audio) - previewed_bytes >= PREVIEW_STEP:
                    previewed_bytes = len(audio)
                    preview = executor.submit(recognize_pcm, recognizer, bytes(audio))
            else:
                audio = None
                link.send(ERROR)
        elif kind == REC_END and audio is not None and not data:
            try:
                dump_pcm(bytes(audio))
                final = executor.submit(recognize_pcm, recognizer, bytes(audio)) if audio else None
                text = final.result() if final is not None else ''
                link.caption(INPUT_FINAL, text or '未听清')
                print(f'识别：{text}', flush=True)
                answer = reply(text, model)
                link.caption(REPLY_CAPTION, answer)
                print(f'洪起：{answer}', flush=True)
                link.play(synthesize(answer))
                print('开发板已接收语音。', flush=True)
            except (RuntimeError, OSError, ValueError, KeyError, TypeError) as exc:
                print(f'语音处理失败：{exc}', flush=True)
                link.send(ERROR)
            finally:
                audio = None
                preview = None

def deepseek_api_key():
    try:
        config = json.loads(DEEPSEEK_CONFIG.read_text(encoding='utf-8-sig'))
    except FileNotFoundError:
        config = {}
    except (ValueError, OSError) as exc:
        raise RuntimeError('无法读取 deepseek.local.json，请检查 JSON 格式和文件权限。') from exc
    key = config.get('DEEPSEEK_API_KEY', '') if isinstance(config, dict) else None
    if not isinstance(key, str):
        raise RuntimeError('deepseek.local.json 中的 DEEPSEEK_API_KEY 应为字符串。')
    key = key.strip()
    if key and key != DEEPSEEK_KEY_PLACEHOLDER:
        return key
    key = os.getenv('DEEPSEEK_API_KEY', '').strip()
    return '' if key == DEEPSEEK_KEY_PLACEHOLDER else key


APP_ALIASES = {
    '微信': 'WeChat.exe', 'weixin': 'WeChat.exe', 'wechat': 'WeChat.exe',
    'qq': 'QQ.exe',
    '记事本': 'notepad.exe', 'notepad': 'notepad.exe',
    '计算器': 'calc.exe', 'calculator': 'calc.exe',
    '画图': 'mspaint.exe', 'paint': 'mspaint.exe',
    '浏览器': 'msedge.exe', 'edge': 'msedge.exe',
    'chrome': 'chrome.exe', '谷歌浏览器': 'chrome.exe',
    '资源管理器': 'explorer.exe', '文件管理器': 'explorer.exe',
    '任务管理器': 'taskmgr.exe',
    '网易云音乐': 'cloudmusic.exe',
    '哔哩哔哩': 'bilibili.exe', 'b站': 'bilibili.exe',
    '设置': 'ms-settings:',
}

OPEN_APP_TOOL = {'type': 'function', 'function': {
    'name': 'open_app',
    'description': '在用户电脑上启动一个应用。',
    'parameters': {'type': 'object', 'properties': {
        'name': {'type': 'string', 'description': '应用名称，如 微信、记事本、计算器、浏览器'}},
        'required': ['name']},
}}


def open_app(name):
    key = re.sub(r'[。！？.!?,，\s]+$', '', (name or '').strip())
    if not key:
        return False
    target = APP_ALIASES.get(key) or APP_ALIASES.get(key.lower()) or key + '.exe'
    try:
        path = shutil.which(target)
        os.startfile(path or target)
        return True
    except (OSError, ValueError):
        return False


def reply(text, model, *, assistant_name='洪起'):
    if not text:
        return '我没听清，请再说一遍。'
    key = deepseek_api_key()
    system = f'你是桌宠{assistant_name}。用自然中文直接回答，最多三十个汉字。不要用表格、Markdown 或表情符号。需要打开应用时调用 open_app 工具；没有对应工具的事情不要假装已经做了。'
    if not key:
        match = re.search(r'(?:帮我|请)?打开(.+)', text)
        if match and open_app(match.group(1)):
            return '好的，已经打开' + match.group(1)[:12] + '。'
        return '我听到你说，' + text[:24].rstrip('。！？.!?') + '。'
    messages = [{'role': 'system', 'content': system}, {'role': 'user', 'content': text}]
    data = json.loads(request('https://api.deepseek.com/chat/completions', {
        'model': model, 'messages': messages, 'tools': [OPEN_APP_TOOL],
        'max_tokens': 120, 'stream': False,
        'thinking': {'type': 'disabled'},
    }, headers={'Authorization': f'Bearer {key}'}, timeout=25, limit=250000))
    message = data['choices'][0]['message']
    calls = message.get('tool_calls')
    if calls:
        messages.append(message)
        for call in calls:
            fn = call.get('function', {})
            if fn.get('name') == 'open_app':
                args = json.loads(fn.get('arguments') or '{}')
                ok = open_app(args.get('name'))
                messages.append({'role': 'tool', 'tool_call_id': call.get('id'),
                                 'content': '已启动' if ok else '启动失败：找不到该应用'})
        data = json.loads(request('https://api.deepseek.com/chat/completions', {
            'model': model, 'messages': messages,
            'max_tokens': 120, 'stream': False,
            'thinking': {'type': 'disabled'},
        }, headers={'Authorization': f'Bearer {key}'}, timeout=25, limit=250000))
        message = data['choices'][0]['message']
    value = (message.get('content') or '').strip()
    return value[:52] or '这次没有生成答案，请再试一次。'

def main():
    parser = argparse.ArgumentParser(description='洪起黄山派 USB 语音桥')
    parser.add_argument('--port', help='指定串口；默认自动识别单个 CH340')
    parser.add_argument('--model', default=os.getenv('HONGQI_LLM_MODEL', 'deepseek-flash'))
    parser.add_argument('--test-wav', type=Path, help='从文件测试识别与合成，不连接板子')
    args = parser.parse_args()
    recognizer = sherpa_onnx.OfflineRecognizer.from_sense_voice(
        model=str(MODEL/'model.int8.onnx'), tokens=str(MODEL/'tokens.txt'),
        language='zh', use_itn=True, num_threads=4, provider='cpu', debug=False,
    )
    try:
        if deepseek_api_key():
            print(f'DeepSeek 已配置，模型为 {args.model}。', flush=True)
        else:
            print('DeepSeek 未配置。当前会复述原话，填写 deepseek.local.json 后下一次对话生效。', flush=True)
    except RuntimeError as exc:
        print(exc, flush=True)
    if args.test_wav:
        samples, rate = sf.read(args.test_wav, dtype='float32', always_2d=True)
        text = recognize(recognizer, samples.mean(axis=1), rate)
        if not text:
            raise RuntimeError('测试音频没有识别结果')
        answer = reply(text, args.model)
        pcm = synthesize(answer)
        output = Path(__file__).with_name('voice-check.wav')
        sf.write(output, np.frombuffer(pcm, '<i2'), RATE)
        print(f'识别：{text}\n合成：{answer}\n音频：{len(pcm)/(2*RATE):.2f} 秒', flush=True)
        return
    ports = [p.device for p in comports() if (p.vid, p.pid) == (0x1a86, 0x7523)]
    if not args.port and len(ports) != 1:
        raise SystemExit('请连接黄山派，或用 --port COM9 指定串口。')
    with ThreadPoolExecutor(max_workers=1) as executor:
        while True:
            port = serial.Serial(baudrate=460800, timeout=.04, write_timeout=2)
            port.port = args.port or ports[0]
            port.dtr = port.rts = False
            try:
                port.open()
                port.set_buffer_size(rx_size=65536, tx_size=16384)
                link = Link(port)
                print(f'已打开 {port.port}，等待洪起固件响应。', flush=True)
                conversation(link, recognizer, args.model, executor)
            except serial.SerialException as exc:
                print(f'串口异常：{exc}。1 秒后自动重连。', flush=True)
                time.sleep(1)
            finally:
                try:
                    port.close()
                except Exception:
                    pass

if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        pass
