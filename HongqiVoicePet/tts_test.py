from pathlib import Path
import argparse
import time

import sherpa_onnx
import soundfile as sf

ROOT = Path(__file__).resolve().parent
MODEL_DIR = ROOT / 'vits-icefall-zh-aishell3'


def main():
    parser = argparse.ArgumentParser(description='本地中文文字转语音：VITS aishell3')
    parser.add_argument('--text', default='你好，我是洪起。今天有什么可以帮你的吗？')
    parser.add_argument('--sid', type=int, default=21, help='音色编号：0 到 173')
    parser.add_argument('--speed', type=float, default=1.0, help='语速，大于 1 更快')
    parser.add_argument('--output', type=Path, default=ROOT / 'tts_output.wav')
    parser.add_argument('--play', action='store_true', help='通过 Windows 默认输出设备播放')
    args = parser.parse_args()
    if not args.text.strip():
        parser.error('输入文字不能为空。')
    if not 0 <= args.sid <= 173:
        parser.error('aishell3 音色编号必须在 0 到 173 之间。')
    if args.speed <= 0:
        parser.error('语速必须大于 0。')
    required = ('model.onnx', 'lexicon.txt', 'tokens.txt', 'phone.fst', 'date.fst', 'number.fst')
    missing = [name for name in required if not (MODEL_DIR / name).is_file()]
    if missing:
        parser.error(f'模型目录 {MODEL_DIR} 缺少文件：{", ".join(missing)}。请先下载并完整解压模型。')

    config = sherpa_onnx.OfflineTtsConfig(
        model=sherpa_onnx.OfflineTtsModelConfig(
            vits=sherpa_onnx.OfflineTtsVitsModelConfig(
                model=str(MODEL_DIR / 'model.onnx'),
                lexicon=str(MODEL_DIR / 'lexicon.txt'),
                tokens=str(MODEL_DIR / 'tokens.txt'),
            ),
            num_threads=4,
            provider='cpu',
            debug=False,
        ),
        rule_fsts=','.join(str(MODEL_DIR / name) for name in ('phone.fst', 'date.fst', 'number.fst')),
        max_num_sentences=1,
    )
    if not config.validate():
        raise RuntimeError('语音合成配置验证失败，请检查模型文件。')

    print('正在加载语音合成模型……')
    started = time.perf_counter()
    tts = sherpa_onnx.OfflineTts(config)
    print(f'模型加载耗时：{time.perf_counter() - started:.2f} 秒')
    started = time.perf_counter()
    audio = tts.generate(args.text, sid=args.sid, speed=args.speed)
    elapsed = time.perf_counter() - started
    if len(audio.samples) == 0:
        raise RuntimeError('未生成音频，请先用简单中文短句测试。')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    sf.write(args.output, audio.samples, audio.sample_rate, subtype='PCM_16')
    print(f'合成耗时：{elapsed:.2f} 秒')
    print(f'音频时长：{len(audio.samples) / audio.sample_rate:.2f} 秒')
    print(f'采样率：{audio.sample_rate} Hz；音色编号：{args.sid}')
    print(f'已保存：{args.output.resolve()}')
    if args.play:
        import winsound
        print('正在通过 Windows 默认输出设备播放……')
        winsound.PlaySound(str(args.output.resolve()), winsound.SND_FILENAME)


if __name__ == '__main__':
    main()
