from pathlib import Path
import argparse
import json
import time
import urllib.request
import urllib.error

ROOT = Path(__file__).resolve().parent

def main():
    parser=argparse.ArgumentParser(description='洪起本地 GPT-SoVITS 客户端')
    parser.add_argument('--text',default='你好，我是洪起。现在可以在电脑上离线生成语音了。')
    parser.add_argument('--reference',type=Path,default=ROOT/'voice-data/reference/reference.json')
    parser.add_argument('--output',type=Path,default=ROOT/'output/tts.wav')
    parser.add_argument('--speed',type=float,default=1.0)
    parser.add_argument('--play',action='store_true')
    parser.add_argument('--stop',action='store_true',help='停止本机 TTS 服务以释放显存')
    args=parser.parse_args()
    if args.stop:
        try:
            with urllib.request.urlopen('http://127.0.0.1:9880/control?command=exit',timeout=5) as response:
                response.read()
        except (urllib.error.URLError, ConnectionError, TimeoutError):
            pass
        print('已发送本机 TTS 停止请求；如果服务未启动，则无需操作。')
        return
    if not args.text.strip() or args.speed<=0:
        parser.error('文字不能为空，语速需大于 0。')
    if not args.reference.is_file():
        parser.error(f'参考录音配置不存在：{args.reference}')
    ref=json.loads(args.reference.read_text(encoding='utf-8-sig'))
    request_data={
        'text':args.text,'text_lang':'zh',
        'ref_audio_path':ref['ref_audio_path'],
        'prompt_text':ref['prompt_text'],'prompt_lang':ref.get('prompt_lang','zh'),
        'text_split_method':'cut5','batch_size':1,'speed_factor':args.speed,
        'media_type':'wav','streaming_mode':False,'seed':42,
        'parallel_infer':True,'use_cuda_graph':False,
    }
    request=urllib.request.Request('http://127.0.0.1:9880/tts',data=json.dumps(request_data,ensure_ascii=False).encode('utf-8'),headers={'Content-Type':'application/json'},method='POST')
    started=time.perf_counter()
    try:
        with urllib.request.urlopen(request,timeout=240) as response:
            audio=response.read()
    except urllib.error.HTTPError as exc:
        raise SystemExit(f'TTS 返回错误 {exc.code}: {exc.read().decode("utf-8",errors="replace")}') from exc
    except urllib.error.URLError as exc:
        raise SystemExit('无法连接本地 TTS。请先运行“启动TTS服务.cmd”，等待模型加载完成。') from exc
    if len(audio)<44 or audio[:4]!=b'RIFF':
        raise SystemExit('服务未返回有效 WAV 音频，请查看服务日志。')
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_bytes(audio)
    print(f'合成完成：{args.output.resolve()}；请求耗时 {time.perf_counter()-started:.2f} 秒')
    if args.play:
        import winsound
        winsound.PlaySound(str(args.output.resolve()),winsound.SND_FILENAME)

if __name__=='__main__':
    main()
