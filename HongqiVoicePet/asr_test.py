from pathlib import Path
import sys
import time

import sherpa_onnx
import sounddevice as sd
import soundfile as sf

ROOT = Path(__file__).resolve().parent
MODEL_DIR = ROOT / 'sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17'


def main():
    for name in ('model.int8.onnx', 'tokens.txt'):
        path = MODEL_DIR / name
        if not path.is_file():
            raise FileNotFoundError(f'缺少文件：{path}')

    print('正在加载模型……')
    started = time.perf_counter()
    recognizer = sherpa_onnx.OfflineRecognizer.from_sense_voice(
        model=str(MODEL_DIR / 'model.int8.onnx'),
        tokens=str(MODEL_DIR / 'tokens.txt'),
        language='zh',
        use_itn=True,
        num_threads=4,
        provider='cpu',
        debug=False,
    )
    print(f'模型加载耗时：{time.perf_counter() - started:.2f} 秒')

    if '--mic' in sys.argv:
        # Match only W820NB input devices; never silently select another mic.
        host_apis = sd.query_hostapis()
        candidates = [
            (index, info)
            for index, info in enumerate(sd.query_devices())
            if 'w820nb' in info['name'].lower()
            and info['max_input_channels'] > 0
        ]
        if not candidates:
            raise RuntimeError('未找到 W820NB 麦克风，请连接耳机并确认免提麦克风已启用。')
        api_priority = {
            'Windows WASAPI': 0, 'Windows DirectSound': 1,
            'MME': 2, 'Windows WDM-KS': 3,
        }
        candidates.sort(
            key=lambda item: api_priority.get(
                host_apis[item[1]['hostapi']]['name'], 9,
            )
        )
        input_device, _ = candidates[0]
        mic_info = sd.query_devices(input_device, 'input')
        sample_rate = int(mic_info['default_samplerate'])
        sd.check_input_settings(
            device=input_device, samplerate=sample_rate,
            channels=1, dtype='float32',
        )
        print(f"录音设备：{mic_info['name']}；采样率：{sample_rate} Hz")
        input('按回车开始录音，随后说话，5 秒后自动结束……')
        audio = sd.rec(
            frames=5 * sample_rate,
            device=input_device,
            samplerate=sample_rate,
            channels=1,
            dtype='float32',
        )
        sd.wait()
        wave_path = ROOT / 'recording.wav'
        sf.write(wave_path, audio, sample_rate, subtype='PCM_16')
        audio = audio[:, 0]
        print(f'录音已保存：{wave_path}')
    else:
        wave_path = (
            Path(sys.argv[1])
            if len(sys.argv) > 1
            else MODEL_DIR / 'test_wavs' / 'zh.wav'
        )
        audio, sample_rate = sf.read(wave_path, dtype='float32', always_2d=True)
        audio = audio.mean(axis=1)

    if len(audio) == 0:
        raise ValueError('音频为空')

    stream = recognizer.create_stream()
    stream.accept_waveform(sample_rate, audio)
    started = time.perf_counter()
    recognizer.decode_stream(stream)
    elapsed = time.perf_counter() - started
    print(f'音频时长：{len(audio) / sample_rate:.2f} 秒')
    print(f'识别耗时：{elapsed:.2f} 秒')
    print('识别文字：', stream.result.text)


if __name__ == '__main__':
    main()


