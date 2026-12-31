#include "voice.h"
#include <stdbool.h>
#include <string.h>

/* The installed Solution uses a different audio_parameter_t from SDK v2.5.1. */
struct audio_params {
    uint8_t codec, tsco;
    uint32_t write_rate, write_cache;
    uint8_t write_channels, write_bits, need_3a, disable_agc;
    uint32_t read_rate, read_cache;
    uint8_t read_channels, read_bits;
};
_Static_assert(sizeof(struct audio_params) == 28 && offsetof(struct audio_params, read_rate) == 16,
               "Solution v2.4 audio ABI");

struct audio_data { const uint8_t *data; uint32_t length; };
typedef int (*audio_cb)(uint8_t, void *, uint32_t);
typedef struct uart_device *device_t;
typedef int (*rx_cb)(device_t, size_t);
/* rt_device_set_rx_indicate and the serial driver use these offsets in v2.4.0.34. */
struct uart_device {
    uint8_t base[40];
    uint16_t open_flags;
    uint8_t reference_count, device_id;
    rx_cb rx_indicate;
};
_Static_assert(offsetof(struct uart_device, open_flags) == 40, "Solution v2.4 UART flags");
_Static_assert(offsetof(struct uart_device, rx_indicate) == 44, "Solution v2.4 UART ABI");

extern void *audio_open(uint8_t, uint8_t, struct audio_params *, audio_cb, void *);
extern int audio_close(void *);
extern int audio_write(void *, uint8_t *, uint32_t);
extern device_t rt_device_find(const char *);
extern int rt_device_set_rx_indicate(device_t, rx_cb);
extern size_t rt_device_read(device_t, long, void *, size_t);
extern size_t rt_device_write(device_t, long, const void *, size_t);
extern long rt_hw_interrupt_disable(void);
extern void rt_hw_interrupt_enable(long);
extern void rt_enter_critical(void);
extern void rt_exit_critical(void);
extern void *app_malloc(size_t);
extern void app_free(void *);
extern int rt_kprintf(const char *, ...);

enum { PING=1, PONG, REC_START, REC_PCM, REC_END, PLAY_BEGIN, PLAY_PCM, PLAY_END,
       ACK, HQ_ERROR, CAPTION, CAPTIONS_READY, CAPTION_SHOWN, ACTION, ACTION_RESULT, TEST_INPUT,
       LINK_READY, LINK_CLOSED, TEXT_DONE };
enum { IDLE, LISTENING, FINISHING, THINKING, RECEIVING, PLAYING };
enum { RATE = 16000, MIC_RING_SIZE = 65536, PLAY_LIMIT = RATE * 2 * 14,
       FRAME = 640, TEXT_LIMIT = 224, UART_BUFFERED_RX = 0x300, RX_RING_SIZE = 4096 };
static const char hex[] = "0123456789abcdef";
static lv_obj_t *speaker_label, *caption_label, *talk_label;
static hq_action_t run_action;
static device_t uart;
static rx_cb old_rx;
static uint8_t *pcm;
static void *audio;
static volatile uint32_t recorded, sent;
static volatile bool recording_overrun;
static uint32_t expected, received, queued, phase_since, last_ping;
static uint32_t last_announce, last_activity;
static uint8_t phase;
static bool online, timed_recording;
static bool mouth_open;
static uint8_t rx_ring[RX_RING_SIZE];
static volatile size_t rx_head, rx_tail;
static char rx_line[2 * (FRAME + 5)];
static size_t rx_used;
static uint8_t prefix;

static uint16_t crc_byte(uint16_t crc, uint8_t value)
{
    crc ^= (uint16_t)value << 8;
    for (unsigned bit = 0; bit < 8; ++bit)
        crc = (crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
    return crc;
}

static void encode(char *out, uint8_t value)
{
    out[0] = hex[value >> 4];
    out[1] = hex[value & 15];
}

static void send_frame(uint8_t type, const void *data, uint16_t size)
{
    if (!uart || size > FRAME) return;
    char output[2 * (FRAME + 5) + 6];
    memcpy(output, "\r\nHQ!", 5);
    uint8_t header[] = {type, size, size >> 8};
    uint16_t crc = 0xffff;
    unsigned pos = 5;
    for (unsigned i = 0; i < size + 3u; i++, pos += 2)
    {
        uint8_t value = i < 3 ? header[i] : ((const uint8_t *)data)[i - 3];
        crc = crc_byte(crc, value);
        encode(output + pos, value);
    }
    encode(output + pos, crc);
    encode(output + pos + 2, crc >> 8);
    output[pos + 4] = '\n';
    // Stock log threads share this polled TX port. Keep each short frame intact.
    rt_enter_critical();
    rt_device_write(uart, 0, output, pos + 5);
    rt_exit_critical();
}

static void show(uint8_t next, const char *label)
{
    if (next != PLAYING) mouth_open = false;
    phase = next;
    phase_since = lv_tick_get();
    lv_label_set_text(talk_label, label);
    lv_obj_center(talk_label);
}

bool voice_is_speaking(void)
{
    return phase == PLAYING && mouth_open;
}

static void show_caption(bool reply, const char *text)
{
    lv_label_set_text(speaker_label, reply ? "小D" : "你");
    lv_obj_set_style_text_color(speaker_label, lv_color_hex(reply ? 0xafe8c8 : 0xb9cbff), 0);
    lv_label_set_text(caption_label, text);
}

void voice_notice(const char *message)
{
    if (phase == IDLE) show_caption(true, message);
}

static void close_audio(void)
{
    if (audio) { audio_close(audio); audio = NULL; }
}

static int incoming_audio(uint8_t event, void *context, uint32_t value)
{
    (void)context;
    if (event == 7 && pcm && value)
    {
        const struct audio_data *frame = (const struct audio_data *)(uintptr_t)value;
        uint32_t start = recorded;
        uint32_t count = frame->length & ~1u;
        if (count > MIC_RING_SIZE - (start - sent))
        {
            recording_overrun = true;
            return 0;
        }
        uint32_t offset = start % MIC_RING_SIZE;
        uint32_t first = MIC_RING_SIZE - offset;
        if (first > count) first = count;
        memcpy(pcm + offset, frame->data, first);
        if (first < count) memcpy(pcm, frame->data + first, count - first);
        recorded = start + count;
    }
    return 0;
}

static void *open_audio(bool record)
{
    struct audio_params params = {
        .write_rate = RATE, .write_cache = 4096, .write_channels = 1, .write_bits = 16,
        .read_rate = RATE, .read_cache = 2048, .read_channels = 1, .read_bits = 16,
    };
    return audio_open(record ? 6 : 4, record ? 2 : 1, &params, record ? incoming_audio : NULL, NULL);
}

static int receive_uart(device_t device, size_t size)
{
    // Drain the serial FIFO in its receive callback. Decode on the LVGL thread.
    uint8_t bytes[32];
    while (size)
    {
        size_t count = rt_device_read(device, 0, bytes, size < sizeof(bytes) ? size : sizeof(bytes));
        if (!count) break;
        size -= count;
        for (size_t i = 0; i < count; i++)
        {
            size_t head = rx_head;
            size_t next = (head + 1) % RX_RING_SIZE;
            if (next == rx_tail) continue;
            rx_ring[head] = bytes[i];
            rx_head = next;
        }
    }
    return 0;
}

void voice_start(lv_obj_t *speaker, lv_obj_t *caption, lv_obj_t *button, hq_action_t action)
{
    speaker_label = speaker;
    caption_label = caption;
    talk_label = button;
    run_action = action;
    online = false;
    last_activity = lv_tick_get();
    rx_head = rx_tail = rx_used = prefix = 0;
    show(IDLE, "等待连接");
    device_t device = rt_device_find("uart1");
    if (!device || !(device->open_flags & UART_BUFFERED_RX))
    {
        show(IDLE, "串口不可用");
        return;
    }
    pcm = app_malloc(PLAY_LIMIT);
    if (!pcm)
    {
        show(IDLE, "音频内存不足");
        return;
    }
    long level = rt_hw_interrupt_disable();
    old_rx = device->rx_indicate;
    rt_device_set_rx_indicate(device, receive_uart);
    uart = device;
    rt_hw_interrupt_enable(level);
    last_announce = lv_tick_get();
    send_frame(LINK_READY, NULL, 0);
    rt_kprintf("HQ: voice console ready (flags 0x%x)\n", device->open_flags);
}

void voice_stop(void)
{
    close_audio();
    if (uart)
    {
        if (online) send_frame(LINK_CLOSED, NULL, 0);
        long level = rt_hw_interrupt_disable();
        if (uart->rx_indicate == receive_uart) rt_device_set_rx_indicate(uart, old_rx);
        uart = NULL;
        rt_hw_interrupt_enable(level);
    }
    if (pcm) { app_free(pcm); pcm = NULL; }
    online = false;
    phase = IDLE;
}

bool voice_begin(void)
{
    if (phase != IDLE) return false;
    if (!online)
    {
        if (uart) show(IDLE, "等待连接");
        return false;
    }
    lv_disp_trig_activity(NULL);
    recorded = sent = 0;
    recording_overrun = timed_recording = false;
    audio = open_audio(true);
    if (!audio)
    {
        show(IDLE, "麦克风不可用");
        return false;
    }
    show_caption(false, "");
    show(LISTENING, "录音中");
    send_frame(REC_START, NULL, 0);
    rt_kprintf("HQ: recording started\n");
    return true;
}

void voice_end(void)
{
    if (phase != LISTENING) return;
    close_audio();
    if (recording_overrun)
    {
        send_frame(HQ_ERROR, NULL, 0);
        show(IDLE, "按住说话");
        show_caption(true, "录音传输中断，请重试");
        return;
    }
    show(FINISHING, "正在识别…");
}

void voice_toggle(void)
{
    if (phase == LISTENING) voice_end();
    else if (voice_begin()) timed_recording = true;
}

static void receive_frame(uint8_t type, const uint8_t *data, uint16_t size)
{
    uint8_t ack = type;
    if (type == PING && !size)
    {
        last_ping = lv_tick_get();
        if (!online && phase == IDLE) show(IDLE, "按住说话");
        if (!online) rt_kprintf("HQ: voice bridge connected\n");
        online = true;
        send_frame(PONG, NULL, 0);
        const uint8_t capabilities[] = {1};
        send_frame(CAPTIONS_READY, capabilities, sizeof(capabilities));
    }
    else if (type == CAPTION && size > 1 && size <= TEXT_LIMIT && data[0] <= 2 &&
             (phase == THINKING || (phase == LISTENING && data[0] == 0)))
    {
        char text[TEXT_LIMIT];
        memcpy(text, data + 1, size - 1);
        text[size - 1] = 0;
        show_caption(data[0] == 1, text);
        send_frame(CAPTION_SHOWN, data, 1);
    }
    else if (type == ACTION && phase == THINKING && size >= 3 && size <= 66 && run_action)
    {
        char title[64] = {0};
        char result[TEXT_LIMIT] = {0};
        if (size > 3) memcpy(title, data + 3, size - 3);
        run_action(data[0], data[1] | (data[2] << 8), title, result, sizeof(result));
        send_frame(ACTION_RESULT, result, strlen(result));
    }
    else if (type == TEST_INPUT && phase == IDLE && online && !size)
    {
        show(THINKING, "正在处理…");
        send_frame(ACK, &ack, 1);
    }
    else if (type == TEXT_DONE && phase == THINKING && !size)
    {
        show(IDLE, "按住说话");
        send_frame(ACK, &ack, 1);
    }
    else if (type == PLAY_BEGIN && phase == THINKING && size == 4)
    {
        expected = (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
        if (!expected || expected > PLAY_LIMIT || (expected & 1)) return;
        received = 0;
        show(RECEIVING, "正在接收回复…");
        send_frame(ACK, &ack, 1);
    }
    else if (type == PLAY_PCM && phase == RECEIVING && size && !(size & 1) && size <= expected - received)
    {
        memcpy(pcm + received, data, size);
        received += size;
        phase_since = lv_tick_get();
        send_frame(ACK, &ack, 1);
    }
    else if (type == PLAY_END && phase == RECEIVING && !size && received == expected)
    {
        audio = open_audio(false);
        if (!audio) { show(IDLE, "扬声器不可用"); return; }
        queued = 0;
        show(PLAYING, "正在播放");
        send_frame(ACK, &ack, 1);
        rt_kprintf("HQ: playback started\n");
    }
    else if (type == HQ_ERROR && phase != IDLE)
    {
        close_audio();
        show(IDLE, "语音服务失败，可重试");
    }
}

static int nibble(uint8_t value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

static void decode_line(void)
{
    uint8_t bytes[FRAME + 5];
    if (rx_used < 10 || (rx_used & 1)) return;
    uint16_t crc = 0xffff;
    unsigned count = rx_used / 2;
    for (unsigned i = 0; i < count; i++)
    {
        int a = nibble(rx_line[i * 2]), b = nibble(rx_line[i * 2 + 1]);
        if (a < 0 || b < 0) return;
        bytes[i] = (a << 4) | b;
        if (i < count - 2) crc = crc_byte(crc, bytes[i]);
    }
    uint16_t size = bytes[1] | (bytes[2] << 8);
    if (size != count - 5 || crc != (bytes[count - 2] | bytes[count - 1] << 8)) return;
    receive_frame(bytes[0], bytes + 3, size);
}

static void read_frames(void)
{
    static const char marker[] = "HQ!";
    size_t end = rx_head;
    while (rx_tail != end)
    {
        size_t tail = rx_tail;
        uint8_t ch = rx_ring[tail];
        rx_tail = (tail + 1) % RX_RING_SIZE;
        if (prefix < 3) prefix = ch == marker[prefix] ? prefix + 1 : ch == 'H';
        else if (ch == '\n') { decode_line(); prefix = 0; rx_used = 0; }
        else if (ch == '\r') continue;
        else if (rx_used < sizeof(rx_line)) rx_line[rx_used++] = ch;
        else { prefix = 0; rx_used = 0; }
    }
}

void voice_tick(void)
{
    if (!uart) return;
    read_frames();
    if (phase != IDLE && lv_tick_elaps(last_activity) >= 1000)
    {
        last_activity = lv_tick_get();
        lv_disp_trig_activity(NULL);
    }
    if (!online && lv_tick_elaps(last_announce) >= 1000)
    {
        last_announce = lv_tick_get();
        send_frame(LINK_READY, NULL, 0);
    }
    uint32_t elapsed = lv_tick_elaps(phase_since);
    if (phase == LISTENING && timed_recording && elapsed >= 5000) voice_end();
    if (phase == LISTENING || phase == FINISHING)
    {
        for (unsigned i = 0; i < 2; i++)
        {
            uint32_t end = recorded;
            uint32_t start = sent;
            uint32_t count = end - start;
            if (!count || (count < FRAME && phase == LISTENING)) break;
            uint32_t offset = start % MIC_RING_SIZE;
            if (count > FRAME) count = FRAME;
            if (count > MIC_RING_SIZE - offset) count = MIC_RING_SIZE - offset;
            send_frame(REC_PCM, pcm + offset, count);
            sent = start + count;
        }
        if (phase == FINISHING && sent == recorded)
        {
            send_frame(REC_END, NULL, 0);
            show(THINKING, "正在处理…");
            rt_kprintf("HQ: recording sent %u bytes\n", sent);
        }
    }
    else if (phase == PLAYING)
    {
        /* Follow the reply's PCM envelope, leaving the mouth closed in pauses. */
        uint32_t offset = elapsed * (RATE / 500);
        uint32_t limit = offset + RATE / 25;
        if (limit > received) limit = received;
        unsigned energy = 0, samples = 0;
        for (uint32_t i = offset; i + 1 < limit; i += 16)
        {
            int sample = (int16_t)(pcm[i] | (pcm[i + 1] << 8));
            energy += sample < 0 ? -sample : sample;
            ++samples;
        }
        mouth_open = samples && energy > samples * 340;
        for (unsigned i = 0; i < 2 && queued < received; i++)
        {
            uint32_t chunk = received - queued;
            if (chunk > 1920) chunk = 1920;
            int written = audio_write(audio, pcm + queued, chunk);
            if (written > 0) queued += written;
            if (written < 0) { close_audio(); show(IDLE, "播放失败"); return; }
            if (!written) break;
        }
        if ((queued == received && elapsed >= received / (RATE / 500) + 240) || elapsed > 15000)
        {
            close_audio();
            show(IDLE, online ? "按住说话" : "等待连接");
            rt_kprintf("HQ: playback finished\n");
        }
    }
    else if ((phase == THINKING && elapsed > 90000) || (phase == RECEIVING && elapsed > 5000))
        show(IDLE, "电脑回复超时");
    else if (phase == IDLE && online && lv_tick_elaps(last_ping) > 6000)
    {
        online = false;
        show(IDLE, "等待连接");
    }
}
