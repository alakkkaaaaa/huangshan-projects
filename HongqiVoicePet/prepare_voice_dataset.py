from pathlib import Path
import argparse
import os
import subprocess
import soundfile as sf
import sherpa_onnx

ROOT=Path(__file__).resolve().parent
GPT=ROOT/'GPT-SoVITS'

def main():
    parser=argparse.ArgumentParser(description='切分录音并用现有 SenseVoice 离线生成 GPT-SoVITS 标注；完成后必须人工校对')
    parser.add_argument('--input',type=Path,default=ROOT/'voice-data/hongqi/raw')
    parser.add_argument('--output',type=Path,default=ROOT/'voice-data/hongqi/clips')
    parser.add_argument('--labels',type=Path,default=ROOT/'voice-data/hongqi/labels/hongqi.list')
    args=parser.parse_args()
    if not args.input.is_dir() or not any(p.is_file() for p in args.input.iterdir()):
        parser.error(f'请先把干净录音放入：{args.input}')
    if args.input.resolve()==args.output.resolve():
        parser.error('原始录音目录与切分目录必须不同。')
    if args.labels.exists() or (args.output.exists() and any(args.output.glob('*.wav'))):
        parser.error('目标已有切分录音或标注，请检查后另选 --output 和 --labels，以免覆盖人工校对结果。')
    args.output.mkdir(parents=True,exist_ok=True)
    env=os.environ.copy()
    env['PATH']=str(GPT)+os.pathsep+env.get('PATH','')
    env['PYTHONPATH']=str(GPT)+os.pathsep+str(GPT/'GPT_SoVITS')
    subprocess.run([str(GPT/'.venv/Scripts/python.exe'),'tools/slice_audio.py',str(args.input.resolve()),str(args.output.resolve()),'-34','3000','300','10','500','0.9','0.25','0','1'],cwd=GPT,env=env,check=True)
    wavs=sorted(args.output.glob('*.wav'))
    if not wavs:
        raise SystemExit('未生成音频片段，请检查 FFmpeg 和原始录音格式。')
    model=ROOT/'sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17'
    recognizer=sherpa_onnx.OfflineRecognizer.from_sense_voice(model=str(model/'model.int8.onnx'),tokens=str(model/'tokens.txt'),language='zh',use_itn=True,num_threads=4,provider='cpu',debug=False)
    lines=[]
    for index,wav in enumerate(wavs,1):
        audio,rate=sf.read(wav,dtype='float32',always_2d=True)
        stream=recognizer.create_stream();stream.accept_waveform(rate,audio.mean(axis=1));recognizer.decode_stream(stream)
        text=stream.result.text.strip().replace('|','，').replace('\n',' ')
        if text:
            lines.append(f'{wav.resolve().as_posix()}|hongqi|ZH|{text}')
        print(f'已处理 {index}/{len(wavs)}')
    if not lines:
        raise SystemExit('未识别到有效文字，请检查录音。')
    args.labels.parent.mkdir(parents=True,exist_ok=True)
    args.labels.write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(f'标注已生成：{args.labels.resolve()}')
    print('请逐段试听、校对文字，删除噪声和错误片段后再开始训练。')

if __name__=='__main__':
    main()
