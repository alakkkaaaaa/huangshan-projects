"""Synthesize 小D's Mandarin replies using the installed Windows voice."""

from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
import wave


SPEAKER = Path(__file__).with_name('speak.ps1')


def synthesize(text):
    # The installed Mandarin voice pronounces the letter more reliably in Chinese.
    spoken = re.sub(r'小\s*[dDｄＤ]', '小迪', text)
    with TemporaryDirectory(prefix='xiaod-tts-') as directory:
        path = str(Path(directory) / 'reply.wav')
        process = subprocess.run(
            ['powershell.exe', '-NoProfile', '-NonInteractive', '-File', str(SPEAKER), '-OutputPath', path],
            input=spoken.encode('utf-8'), capture_output=True, timeout=22, creationflags=subprocess.CREATE_NO_WINDOW,
        )
        if process.returncode:
            raise RuntimeError('普通话女声合成失败，请检查 Windows 中文语音是否已安装。')
        with wave.open(path, 'rb') as speech:
            if (speech.getframerate(), speech.getsampwidth(), speech.getnchannels()) != (16000, 2, 1):
                raise ValueError('女声音频格式不符合手表要求。')
            if not 0 < speech.getnframes() <= 14 * 16000:
                raise ValueError('女声回复超出手表支持的时长。')
            return speech.readframes(speech.getnframes())
