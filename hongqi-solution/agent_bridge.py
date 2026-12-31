"""Run the 小D voice bridge over the original Solution uart1 console."""

import argparse
import re
import struct
import sys
import time
from subprocess import TimeoutExpired
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


BOARD = Path('D:/HongqiVoicePet/board')
sys.path.insert(0, str(BOARD))
from bridge import (  # noqa: E402
    CAPTION, CAPTION_SHOWN, ERROR, INPUT_FINAL, INPUT_PREVIEW, PING, PLAY_BEGIN,
    PLAY_END, PLAY_PCM, PONG, PREVIEW_STEP, RATE, REC_END, REC_PCM, REC_START, REPLY_CAPTION,
    Link, MODEL, packet, recognize_pcm, reply, sherpa_onnx,
)
import serial
from local_tts import synthesize


ACTION, ACTION_RESULT, TEST_INPUT = range(14, 17)
LINK_READY, LINK_CLOSED, TEXT_DONE = range(17, 20)
SET_ALARM, RESUME_MUSIC = 6, 7
(FOCUS_START, FOCUS_STATUS, FOCUS_PAUSE, FOCUS_RESUME, FOCUS_CANCEL, FOCUS_OPEN,
 FOCUS_ADD_TASK, FOCUS_LIST_TASKS, FOCUS_COMPLETE_TASK, FOCUS_DELETE_TASK,
 FOCUS_BREAK, FOCUS_OPEN_TASKS) = range(8, 20)
PHONE_OPEN, PHONE_DIAL, PHONE_ANSWER, PHONE_HANGUP, PHONE_STATUS = range(23, 28)
PHONE_ACTIONS = range(PHONE_OPEN, PHONE_STATUS + 1)
ALARM_DAILY, ALARM_TOMORROW, ALARM_TODAY = 0x0800, 0x1000, 0x2000
FRAME = 640
MAX_CAPTURE = RATE * 2 * 30
_line = re.compile(rb'(?:^|[\r\n])HQ!([0-9a-f]+)\r*\n')


class ConsoleLink(Link):
    def __init__(self, port, watch_log=None):
        super().__init__(port)
        self.console = bytearray()
        self.watch_log = watch_log

    def send(self, kind, data=b''):
        if len(data) > FRAME:
            raise ValueError('手表数据帧过大')
        self.port.write(b'HQ!' + packet(kind, data)[2:].hex().encode('ascii') + b'\n')

    def receive(self, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            match = _line.search(self.console)
            if match:
                raw = bytes.fromhex(match[1].decode('ascii'))
                del self.console[:match.end()]
                if len(raw) >= 5:
                    kind, length = struct.unpack_from('<BH', raw)
                    data = raw[3:-2]
                    if length == len(data) <= FRAME and packet(kind, data)[2:] == raw:
                        return kind, data
                continue
            if len(self.console) > 8192:
                del self.console[:-2048]
            chunk = self.port.read(self.port.in_waiting or 1)
            if self.watch_log and chunk:
                self.watch_log.write(chunk)
            self.console.extend(chunk)
        return None

    def caption(self, channel, text):
        clean = ' '.join(text.split())
        encoded = clean.encode('utf-8')[:223].decode('utf-8', errors='ignore').encode('utf-8')
        if clean:
            channel_byte = bytes((channel,))
            self.send(CAPTION, channel_byte + encoded)
            if channel != INPUT_PREVIEW:
                deadline = time.monotonic() + 1
                while time.monotonic() < deadline:
                    if self.receive(max(0, deadline - time.monotonic())) == (CAPTION_SHOWN, channel_byte):
                        print('手表已显示' + ('回复字幕。' if channel == REPLY_CAPTION else '输入字幕。'), flush=True)
                        break
                else:
                    raise TimeoutError('手表未确认显示字幕')

    def play(self, pcm):
        self.send_wait(PLAY_BEGIN, struct.pack('<I', len(pcm)))
        for offset in range(0, len(pcm), FRAME):
            self.send_wait(PLAY_PCM, pcm[offset:offset + FRAME])
        self.send_wait(PLAY_END)

    def execute(self, action, value=0, title=''):
        encoded = title.encode('utf-8')
        if len(encoded) > 63:
            return '待办名称太长，请缩短到 21 个汉字以内。'
        self.send(ACTION, struct.pack('<BH', action, value) + encoded)
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            response = self.receive(max(0, deadline - time.monotonic()))
            if response and response[0] == ACTION_RESULT:
                return response[1].decode('utf-8')
        raise TimeoutError('手表未返回执行结果')


_digits = {char: value for value, char in enumerate('零一二三四五六七八九')}
_digits['两'] = 2
_digits['〇'] = 0
_alarm_number = r'(?:[0-9]{1,2}|[零〇一二三四五六七八九两十]{1,3})'
_alarm_time = re.compile(rf'({_alarm_number})(?:点|时)(?:(半)|({_alarm_number})分?)?|([0-9]{{1,2}})[:：]([0-9]{{2}})')
_alarm_request = re.compile(
    r'(?:请)?(?:帮我|给我)?(?:设置|设定|设|定|加|添加)(?:一个|个|一下)?(?:闹钟(?:在|到|为)?|在|到|为)?'
)
_address = re.compile(r'^(?:小\s*[dDｄＤ]|小迪|小弟|洪起)[，、,：:\s]*')


def number(text):
    if text.isascii() and text.isdecimal():
        return int(text)
    if '十' in text:
        tens, _, ones = text.partition('十')
        return 10 * _digits.get(tens, 1) + _digits.get(ones, 0)
    return _digits.get(text, 0)


def alarm_for(text):
    if '闹钟' not in text:
        return None
    if not _alarm_request.match(text):
        return None
    rest = _alarm_request.sub('', text, count=1)
    result = re.fullmatch(r'(每天|明天|今天)?(凌晨|早上|上午|中午|下午|傍晚|晚上)?(.+?)(?:的?闹钟)?', rest)
    if not result:
        return None
    day, period, clock = result.groups()
    match = _alarm_time.fullmatch(clock)
    if not match:
        return None
    hour_text, half, minute_text, hours_24, minutes_24 = match.groups()
    hour = number(hour_text or hours_24)
    minute = 30 if half else number(minute_text or minutes_24 or '0')
    if period in ('下午', '傍晚', '晚上') and 1 <= hour < 12:
        hour += 12
    elif period == '凌晨' and hour == 12:
        hour = 0
    elif period == '中午' and 1 <= hour <= 2:
        hour += 12
    if hour > 23 or minute > 59:
        return None
    day_flag = {'每天': ALARM_DAILY, '明天': ALARM_TOMORROW, '今天': ALARM_TODAY}.get(day, 0)
    return SET_ALARM, hour * 60 + minute + day_flag


def focus_action_for(text):
    # Leave internal spaces and punctuation in task titles as spoken or typed.
    text = re.sub(r'^(?:请[，、,\s]*)?(?:(?:帮我|给我)[，、,\s]*)?', '', text.strip())
    text = text.rstrip('。！？，.!?, ')
    match = re.fullmatch(r'(?:记一下|记下|加(?:一个|个)?[待代]办|添加(?:一个|个)?[待代]办|新建(?:一个|个)?[待代]办)[：:，,、\s]*(.+)', text)
    if match:
        title = match[1].strip('「」“”" ')
        if title:
            return FOCUS_ADD_TASK, 0, title
    match = re.fullmatch(r'(完成|删除|勾掉|取消)(?:这条|这个|一条|一个)?[待代]办[：:，,、\s]*(.+)', text)
    if not match:
        by_number = re.fullmatch(r'(完成|删除|勾掉)\s*第\s*([1-8一二三四五六七八])\s*(?:条|项|个)(?:[待代]办)?', text)
        if by_number:
            return FOCUS_DELETE_TASK if by_number[1] == '删除' else FOCUS_COMPLETE_TASK, number(by_number[2])
    else:
        by_number = re.fullmatch(r'第\s*([1-8一二三四五六七八])\s*(?:条|项|个)?', match[2])
        command = FOCUS_DELETE_TASK if match[1] in ('删除', '取消') else FOCUS_COMPLETE_TASK
        if by_number:
            return command, number(by_number[1])
        return command, 0, match[2].strip('「」“”" ')

    compact = re.sub(r'[\s、，。！？!?]', '', text).replace('代办', '待办')
    commands = (
        (r'(?:打开|进入|启动)(?:番茄钟|番茄待办|专注应用)', FOCUS_OPEN),
        (r'(?:打开|进入)(?:我的)?待办(?:事项|列表)?', FOCUS_OPEN_TASKS),
        (r'(?:查看|查询|列出|读一下)(?:我的)?待办(?:事项|列表)?|(?:我)?(?:还有|有)哪些待办(?:事项)?|还剩什么待办', FOCUS_LIST_TASKS),
        (r'(?:番茄钟|专注|休息)(?:还剩多久|剩余时间|状态)|查看番茄钟', FOCUS_STATUS),
        (r'暂停(?:番茄钟|专注|休息)', FOCUS_PAUSE),
        (r'(?:继续|恢复)(?:番茄钟|专注|休息)', FOCUS_RESUME),
        (r'(?:结束|取消|停止)(?:番茄钟|专注|休息)', FOCUS_CANCEL),
    )
    for pattern, command in commands:
        if re.fullmatch(pattern, compact):
            return command, 0
    duration = r'([0-9]{1,2}|[一二三四五六七八九两十]{1,3})(分钟|分|秒钟|秒)'
    match = re.fullmatch(rf'(?:开始|开启|启动)?(?:一轮|一个|个)?(番茄钟|专注|休息)(?:{duration})?', compact)
    if match:
        mode, amount, unit = match.groups()
    else:
        match = re.fullmatch(rf'(?:开始|开启|启动)?{duration}(?:的)?(番茄钟|专注|休息)', compact)
        if not match:
            return None
        amount, unit, mode = match.groups()
    seconds = number(amount) * (60 if unit.startswith('分') else 1) if amount else 0
    return FOCUS_BREAK if mode == '休息' else FOCUS_START, max(1, seconds) if amount else 0


_phone_digits = str.maketrans('０１２３４５６７８９＋零〇一幺二两三四五六七八九',
                              '0123456789+0011223456789')
_phone_command = re.compile(r'^(?:请[，,、\s]*)?(?:(?:帮我|给我)[，,、\s]*)?')


def phone_action_for(text):
    text = _phone_command.sub('', text).strip().rstrip('。！？!?，,')
    compact = re.sub(r'[\s、，,]', '', text)
    if compact in ('打电话', '打个电话', '拨号') or re.fullmatch(
        r'(?:打开|进入|启动)(?:系统)?(?:电话(?:应用|拨号盘)?|拨号盘)', compact
    ):
        return PHONE_OPEN, 0
    if re.fullmatch(r'(?:接听|接)(?:这个)?(?:电话|来电)', compact):
        return PHONE_ANSWER, 0
    if re.fullmatch(r'(?:挂断|挂掉|挂|拒接|结束)(?:当前|这个)?(?:电话|通话|来电)', compact):
        return PHONE_HANGUP, 0
    if re.fullmatch(r'(?:蓝牙通话连接了吗|电话状态|通话状态|有没有来电|有来电吗|正在通话吗)', compact):
        return PHONE_STATUS, 0
    match = re.fullmatch(
        r'(?:(?:拨打(?:电话(?:给|到)?)?|拨号(?:到|给)?|打电话给|打给)[：:，,、\s]*(.*?)'
        r'|给[：:，,、\s]*(.+?)(?:打电话|拨电话|打个电话))', text)
    if match:
        target = (match[1] if match[1] is not None else match[2]).strip('「」“”" ')
        digits = re.sub(r'[\s、，,\-－()（）]', '', target.translate(_phone_digits))
        if re.fullmatch(r'\+?[0-9]+', digits):
            target = digits
        return PHONE_DIAL, 0, target
    return None


def action_for(text):
    text = _address.sub('', text.strip(), count=1)
    phone = phone_action_for(text)
    if phone:
        return phone
    focus = focus_action_for(text)
    if focus:
        return focus
    text = re.sub(r'[\s、，。！？!?]', '', text)
    alarm = alarm_for(text)
    if alarm:
        return alarm
    if re.fullmatch(r'(?:请)?(?:帮我|给我)?(?:继续播放(?:音乐|歌曲|这首歌)?|恢复播放(?:音乐|歌曲)?|继续放(?:音乐|歌)|(?:音乐|这首歌)继续播放)', text):
        return RESUME_MUSIC, 0
    if re.fullmatch(r'(?:请|帮我|给我)?(?:打开|启动|进入)(?:游戏)?(?:2048|二[零〇]四八|两千零四十八|二千零四十八)(?:小游戏|游戏)?', text):
        return 3, 0
    if re.fullmatch(r'(?:请|帮我)?(?:还剩多久|计时剩余多久|查看剩余时间|剩余时间)', text):
        return 2, 0
    if re.fullmatch(r'(?:请|帮我)?暂停(?:计时|倒计时)?', text):
        return 4, 0
    if re.fullmatch(r'(?:请|帮我)?(?:继续|恢复)(?:计时|倒计时)?', text):
        return 5, 0
    match = re.fullmatch(r'(?:请|帮我|给我)?(?:设置|开始|设)?(?:个|一个)?(?:倒?计时)?([0-9]{1,4}|[零一二三四五六七八九两十]{1,3})(分钟|分|秒钟|秒)(?:的)?(?:倒?计时)?', text)
    if match and ('计时' in text or '设置' in text):
        seconds = number(match[1]) * (60 if match[2].startswith('分') else 1)
        if 0 < seconds <= 3600:
            return 1, seconds
    return None


def answer(link, text, model):
    action = action_for(text)
    question = _address.sub('', text.strip(), count=1)
    if action is None and '闹钟' in question and _alarm_request.match(question):
        return '请说具体时间，比如设置早上七点半的闹钟。'
    if action:
        return link.execute(*action)
    if re.fullmatch(r'(?:请问)?(?:你是谁|你叫什么(?:名字)?|你的名字是什么|介绍一下自己)[。！？!?\s]*', question):
        return '我是小D，你的手表桌宠。'
    return reply(text, model, assistant_name='小D')


def respond(link, text, model, quiet=False):
    link.caption(INPUT_FINAL, text or '未听清')
    response = answer(link, text, model)
    print(f'小D：{response}', flush=True)
    link.caption(REPLY_CAPTION, response)
    action = action_for(text)
    if quiet or (action and (action[0] in PHONE_ACTIONS or
                            action[0] in (3, RESUME_MUSIC, FOCUS_OPEN, FOCUS_OPEN_TASKS))):
        link.send_wait(TEXT_DONE)
    else:
        try:
            pcm = synthesize(response)
        except (OSError, ValueError, RuntimeError, TimeoutExpired) as exc:
            print(f'语音合成失败：{exc}', flush=True)
            link.send_wait(TEXT_DONE)
            return
        link.play(pcm)
        print('手表已接收回复音频。', flush=True)


def converse(link, recognizer, model, executor):
    print('等待手表打开小D…', flush=True)
    connected = False
    last_ping = last_seen = 0.0
    audio = None
    preview = None
    previewed_bytes = 0
    shown = ''
    too_long = False
    while True:
        now = time.monotonic()
        if connected and now - last_seen > 5:
            connected = False
            audio = preview = None
            print('等待手表重新打开小D…', flush=True)
        if connected and now - last_ping >= 1.5:
            link.send(PING)
            last_ping = now
        if preview and preview.done():
            try:
                text = preview.result()
                if audio is not None and text and text != shown:
                    link.caption(INPUT_PREVIEW, text)
                    shown = text
            except (RuntimeError, ValueError) as exc:
                print(f'暂定识别失败：{exc}', flush=True)
            preview = None

        frame = link.receive(.15)
        if frame is None:
            continue
        kind, data = frame
        if kind == LINK_READY:
            link.send(PING)
            last_ping = now
        elif kind == PONG:
            if not connected:
                print('小D已连接。按住屏幕上的「按住说话」，松开发送。', flush=True)
            connected = True
            last_seen = now
        elif kind == LINK_CLOSED:
            connected = False
            audio = preview = None
            print('小D已退出，等待重新打开…', flush=True)
        elif kind == REC_START:
            audio = bytearray()
            preview = None
            previewed_bytes = 0
            shown = ''
            too_long = False
        elif kind == ERROR:
            audio = preview = None
        elif kind == REC_PCM and audio is not None:
            if not data or len(data) % 2:
                audio = preview = None
                link.send(ERROR)
                continue
            if len(audio) + len(data) > MAX_CAPTURE:
                too_long = True
            if too_long:
                continue
            audio.extend(data)
            if preview is None and len(audio) - previewed_bytes >= PREVIEW_STEP:
                previewed_bytes = len(audio)
                preview = executor.submit(recognize_pcm, recognizer, bytes(audio))
        elif kind == REC_END and audio is not None:
            try:
                if too_long:
                    link.caption(REPLY_CAPTION, '录音超过 30 秒，请分段说。')
                    link.send_wait(TEXT_DONE)
                    print('录音超过 30 秒。', flush=True)
                else:
                    text = executor.submit(recognize_pcm, recognizer, bytes(audio)).result() if audio else ''
                    print(f'识别：{text}', flush=True)
                    respond(link, text, model)
            except (RuntimeError, OSError, ValueError, KeyError, TypeError) as exc:
                print(f'语音处理失败：{exc}', flush=True)
                link.send(ERROR)
            finally:
                last_seen = time.monotonic()
                audio = preview = None


def make_port(name):
    port = serial.Serial(port=None, baudrate=1000000, timeout=.035, write_timeout=2)
    port.port = name
    port.dtr = port.rts = False
    return port


def check_connection(args):
    port = make_port(args.port)
    with port:
        port.set_buffer_size(rx_size=65536, tx_size=16384)
        link = ConsoleLink(port, args.watch_log)
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            frame = link.receive(.4)
            if frame == (LINK_READY, b''):
                link.send(PING)
            if frame == (PONG, b''):
                break
        else:
            raise SystemExit('请从手表菜单打开小D，再运行测试。')
        print('小D已连接。', flush=True)
        if args.test_text:
            link.send_wait(TEST_INPUT)
            respond(link, args.test_text, args.model, args.quiet_test)


def run_bridge(args, recognizer, executor):
    waiting = False
    while True:
        try:
            with make_port(args.port) as port:
                port.set_buffer_size(rx_size=65536, tx_size=16384)
                if waiting:
                    print(f'{args.port} 已重新连接。', flush=True)
                waiting = False
                converse(ConsoleLink(port, args.watch_log), recognizer, args.model, executor)
        except serial.SerialException as exc:
            if not waiting:
                print(f'{args.port} 暂时不可用，正在自动重连。{exc}', flush=True)
                waiting = True
            time.sleep(2)


def main():
    import os
    parser = argparse.ArgumentParser(description='小D Solution 语音桥')
    parser.add_argument('--port', default='COM9')
    parser.add_argument('--model', default=os.getenv('HONGQI_LLM_MODEL', 'deepseek-flash'))
    parser.add_argument('--test-text', help='发送一句测试文字给已打开的小D')
    parser.add_argument('--quiet-test', action='store_true', help='测试时只显示文字')
    parser.add_argument('--check', action='store_true', help='只验证手表通信')
    parser.add_argument('--watch-log', type=argparse.FileType('wb', bufsize=0), help='记录手表串口输出')
    args = parser.parse_args()
    if args.check or args.test_text:
        check_connection(args)
        return
    recognizer = sherpa_onnx.OfflineRecognizer.from_sense_voice(
        model=str(MODEL / 'model.int8.onnx'), tokens=str(MODEL / 'tokens.txt'),
        language='zh', use_itn=True, num_threads=4, provider='cpu', debug=False,
    )
    with ThreadPoolExecutor(max_workers=1) as executor:
        run_bridge(args, recognizer, executor)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        pass
