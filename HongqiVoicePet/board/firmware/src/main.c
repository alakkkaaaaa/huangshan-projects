#include <rtthread.h>
#include <rtdevice.h>
#include <drivers/serial.h>
#include <string.h>
#include "bf0_hal.h"
#include "audio_server.h"
#include "mem_section.h"
#include "littlevgl2rtt.h"
#include "lvgl.h"
#include "lv_ex_data.h"

#define RATE 16000
#define RECORD_LIMIT (5 * RATE * 2)
#define PLAY_LIMIT (14 * RATE * 2)
#define FRAME_LIMIT 1024
#define UART_BAUD 460800
#define ACCENT 0x94e3b7
#define CAPTION_WIDTH 288
#define CAPTION_STRIDE (CAPTION_WIDTH / 4)
#define CAPTION_MAX_HEIGHT 162
#define CAPTION_BACKGROUND 0x242e3d
#define CAPTION_FOREGROUND 0xf2f4fa

enum { PING=1, PONG, REC_START, REC_PCM, REC_END, PLAY_BEGIN, PLAY_PCM,
       PLAY_END, ACK, HQ_ERROR, CAPTION, CAPTIONS_READY, CAPTION_SHOWN };
enum caption_kind { INPUT_PREVIEW, REPLY_CAPTION, INPUT_FINAL };

L2_RET_BSS_SECT_BEGIN(hongqi_pcm)
ALIGN(4) static uint8_t pcm[PLAY_LIMIT] L2_RET_BSS_SECT(hongqi_pcm);
L2_RET_BSS_SECT_END

#define DECLARE_IMAGE(name) \
    extern const lv_img_dsc_t hq_##name; \
    extern const int hq_##name##_x, hq_##name##_y
DECLARE_IMAGE(base);
DECLARE_IMAGE(half);
DECLARE_IMAGE(closed);
DECLARE_IMAGE(small);
DECLARE_IMAGE(open);

static rt_device_t uart;
static lv_obj_t *eye, *mouth, *status, *button_text;
static audio_client_t audio;
static volatile uint32_t recorded;
static uint32_t sent;
static uint32_t recorded_at, waited_at, last_ping, played_at, received, expected, queued;
static uint32_t blink_at, blink_since;
static uint32_t rng = 0x48d0ed65;
static unsigned eye_pose = 9, mouth_pose = 9;
static rt_bool_t tap, online;
enum state { IDLE, RECORDING, THINKING, RECEIVING, SPEAKING, NOTICE };
static enum state state;
static uint32_t notice_at;

static struct caption_panel {
    lv_obj_t *viewport;
    lv_obj_t *image;
    lv_obj_t *placeholder;
    lv_img_dsc_t descriptor;
} captions[2];
L2_RET_BSS_SECT_BEGIN(hongqi_captions)
ALIGN(4) static lv_color_t caption_rgb[2][CAPTION_WIDTH * CAPTION_MAX_HEIGHT]
    L2_RET_BSS_SECT(hongqi_captions);
L2_RET_BSS_SECT_END
static uint8_t caption_pixels[CAPTION_STRIDE * CAPTION_MAX_HEIGHT];
static uint8_t caption_kind, caption_rows, caption_total;
static uint8_t caption_to_verify, caption_verified;
static void (*panel_flush_cb)(lv_disp_drv_t *, const lv_area_t *, lv_color_t *);

static uint32_t elapsed(uint32_t at) { return (uint32_t)(lv_tick_get() - at); }

static uint16_t crc_byte(uint16_t crc, uint8_t byte)
{
    crc ^= (uint16_t)byte << 8;
    for (int i=0; i<8; i++)
        crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    return crc;
}

static void send_packet(uint8_t type, const uint8_t *data, uint16_t size)
{
    uint8_t h[] = { 'H', 'Q', type, (uint8_t)size, (uint8_t)(size >> 8) };
    uint16_t crc = 0xffff;
    for (int i=2; i<5; i++) crc = crc_byte(crc, h[i]);
    for (uint16_t i=0; i<size; i++) crc = crc_byte(crc, data[i]);
    uint8_t tail[] = { (uint8_t)crc, (uint8_t)(crc >> 8) };
    rt_device_write(uart, 0, h, sizeof(h));
    if (size) rt_device_write(uart, 0, data, size);
    rt_device_write(uart, 0, tail, sizeof(tail));
}

static void patch(lv_obj_t *object, const lv_img_dsc_t *image, int x, int y)
{
    if (!image) { lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN); return; }
    lv_img_set_src(object, image);
    lv_obj_set_pos(object, x, y);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
}

static void clear_captions(void)
{
    caption_rows = caption_to_verify = caption_verified = 0;
    for (unsigned i = 0; i < 2; i++)
    {
        lv_obj_scroll_to_y(captions[i].viewport, 0, LV_ANIM_OFF);
        lv_obj_add_flag(captions[i].image, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(captions[i].placeholder, LV_OBJ_FLAG_HIDDEN);
    }
    lv_label_set_text(captions[0].placeholder, "Listening...");
}

static void verify_caption_flush(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *buffer)
{
    if (caption_to_verify)
    {
        unsigned index = caption_to_verify - 1 == REPLY_CAPTION;
        lv_area_t image, viewport, visible;
        lv_obj_get_coords(captions[index].image, &image);
        lv_obj_get_content_coords(captions[index].viewport, &viewport);
        lv_area_move(&image, driver->offset_x, driver->offset_y);
        lv_area_move(&viewport, driver->offset_x, driver->offset_y);
        if (_lv_area_intersect(&visible, &image, &viewport) &&
            _lv_area_intersect(&visible, &visible, area))
        {
            lv_color_t white = lv_color_hex(CAPTION_FOREGROUND);
            unsigned stride = lv_area_get_width(area);
            for (int y = visible.y1; y <= visible.y2 && caption_to_verify; y++)
            {
                for (int x = visible.x1; x <= visible.x2; x++)
                {
                    unsigned src = (y - image.y1) * CAPTION_WIDTH + x - image.x1;
                    unsigned dst = (y - area->y1) * stride + x - area->x1;
                    if (caption_rgb[index][src].full == white.full && buffer[dst].full == white.full)
                    {
                        caption_verified = caption_to_verify;
                        caption_to_verify = 0;
                        break;
                    }
                }
            }
        }
    }
    panel_flush_cb(driver, area, buffer);
}

static void receive_caption(const uint8_t *data, uint16_t size)
{
    if (size <= 3 || (size - 3) % CAPTION_STRIDE != 0) return;
    uint8_t kind = data[0], row = data[1], height = data[2];
    unsigned next_row = row + (size - 3) / CAPTION_STRIDE;
    if (kind > INPUT_FINAL || height > CAPTION_MAX_HEIGHT || next_row > height) return;
    if (state != THINKING && (state != RECORDING || kind != INPUT_PREVIEW)) return;

    if (row == 0)
    {
        caption_kind = kind;
        caption_total = height;
        caption_rows = 0;
    }
    if (row != caption_rows || kind != caption_kind || height != caption_total) return;
    memcpy(caption_pixels + row * CAPTION_STRIDE, data + 3, size - 3);
    caption_rows = next_row;
    if (caption_rows != caption_total) return;

    unsigned index = kind == REPLY_CAPTION;
    struct caption_panel *panel = &captions[index];
    unsigned bytes = height * CAPTION_STRIDE;
    /* Expand the serial mask to the same RGB565 format as the portrait. */
    lv_color_t bg = lv_color_hex(CAPTION_BACKGROUND);
    lv_color_t fg = lv_color_hex(CAPTION_FOREGROUND);
    lv_color_t shades[] = {bg, lv_color_mix(fg, bg, 85), lv_color_mix(fg, bg, 170), fg};
    lv_color_t *pixels = caption_rgb[index];
    for (unsigned i = 0; i < bytes; i++)
    {
        uint8_t mask = caption_pixels[i];
        *pixels++ = shades[mask >> 6];
        *pixels++ = shades[(mask >> 4) & 3];
        *pixels++ = shades[(mask >> 2) & 3];
        *pixels++ = shades[mask & 3];
    }
    panel->descriptor.header.h = height;
    panel->descriptor.data_size = height * CAPTION_WIDTH * sizeof(lv_color_t);
    lv_img_set_src(panel->image, &panel->descriptor);
    lv_obj_set_size(panel->image, CAPTION_WIDTH, height);
    lv_obj_add_flag(panel->placeholder, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(panel->image, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(panel->viewport);
    lv_obj_scroll_to_y(panel->viewport, kind == INPUT_PREVIEW ? height : 0, LV_ANIM_OFF);
    caption_to_verify = kind + 1;
    caption_rows = 0;
}

static void eyes(unsigned pose)
{
    if (eye_pose == pose) return;
    eye_pose = pose;
    if (pose == 2) patch(eye, &hq_closed, hq_closed_x, hq_closed_y);
    else if (pose == 1) patch(eye, &hq_half, hq_half_x, hq_half_y);
    else patch(eye, NULL, 0, 0);
}

static void lips(unsigned pose)
{
    if (mouth_pose == pose) return;
    mouth_pose = pose;
    if (pose == 2) patch(mouth, &hq_open, hq_open_x, hq_open_y);
    else if (pose == 1) patch(mouth, &hq_small, hq_small_x, hq_small_y);
    else patch(mouth, NULL, 0, 0);
}

static void show(enum state next, const char *message)
{
    state = next;
    lv_label_set_text(status, message);
    lv_label_set_text(button_text, next == RECORDING ? "Done" : "Talk");
    lv_obj_center(button_text);
    if (next != SPEAKING) lips(0);
}

static void idle(void)
{
    show(IDLE, online ? "Ready" : "Connect PC");
}

static void fail(const char *message)
{
    if (audio) { audio_close(audio); audio = NULL; }
    notice_at = lv_tick_get();
    show(NOTICE, message);
}

static int record_audio(audio_server_callback_cmt_t cmd, void *user, uint32_t data)
{
    (void)user;
    if (cmd == as_callback_cmd_data_coming)
    {
        const audio_server_coming_data_t *frame = (const audio_server_coming_data_t *)data;
        uint32_t offset = recorded;
        uint32_t count = frame->data_len & ~1u;
        if (count > RECORD_LIMIT - offset) count = RECORD_LIMIT - offset;
        if (count)
        {
            memcpy(pcm + offset, frame->data, count);
            recorded = offset + count;
        }
    }
    return 0;
}

static audio_client_t open_audio(rt_bool_t record)
{
    audio_parameter_t p = {0};
    p.read_samplerate = p.write_samplerate = RATE;
    p.read_bits_per_sample = p.write_bits_per_sample = 16;
    p.read_channnel_num = p.write_channnel_num = 1;
    p.write_cache_size = 4096;
    p.read_cache_size = 2048;
    return audio_open(record ? AUDIO_TYPE_LOCAL_RECORD : AUDIO_TYPE_LOCAL_MUSIC,
                      record ? AUDIO_RX : AUDIO_TX, &p, record ? record_audio : NULL, NULL);
}

static void start_record(void)
{
    recorded = sent = 0;
    audio = open_audio(RT_TRUE);
    if (!audio) { fail("Microphone error"); return; }
    clear_captions();
    recorded_at = lv_tick_get();
    show(RECORDING, "Listening...");
    send_packet(REC_START, NULL, 0);
}

static void send_record_chunk(uint32_t end)
{
    uint32_t count = end - sent;
    if (count > FRAME_LIMIT) count = FRAME_LIMIT;
    send_packet(REC_PCM, pcm + sent, count);
    sent += count;
}

static void finish_record(void)
{
    audio_close(audio);
    audio = NULL;
    show(THINKING, "Thinking...");
    lv_timer_handler();
    uint32_t end = recorded;
    while (sent < end) send_record_chunk(end);
    send_packet(REC_END, NULL, 0);
    waited_at = lv_tick_get();
}

static void receive(uint8_t type, const uint8_t *p, uint16_t n)
{
    if (type == PING && !n)
    {
        last_ping = lv_tick_get();
        if (!online) { online = RT_TRUE; if (state == IDLE) idle(); }
        send_packet(PONG, NULL, 0);
        send_packet(CAPTIONS_READY, NULL, 0);
    }
    else if (type == CAPTION) receive_caption(p, n);
    else if (type == PLAY_BEGIN && n == 4 && state == THINKING)
    {
        expected = (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
        if (!expected || expected > sizeof(pcm) || expected % 2) { fail("Audio too large"); return; }
        received = 0;
        waited_at = lv_tick_get();
        show(RECEIVING, "Receiving...");
        send_packet(ACK, &type, 1);
    }
    else if (type == PLAY_PCM && state == RECEIVING)
    {
        if (!n || (n & 1) || n > expected-received) { fail("Audio data error"); return; }
        memcpy(pcm+received, p, n);
        received += n;
        waited_at = lv_tick_get();
        send_packet(ACK, &type, 1);
    }
    else if (type == PLAY_END && !n && state == RECEIVING && received == expected)
    {
        audio = open_audio(RT_FALSE);
        if (!audio) { fail("Speaker error"); return; }
        queued = 0;
        played_at = lv_tick_get();
        show(SPEAKING, "Speaking...");
        send_packet(ACK, &type, 1);
    }
    else if (type == HQ_ERROR && (state == RECORDING || state == THINKING || state == RECEIVING))
    {
        fail("Check PC service");
    }
}

static void read_packets(void)
{
    static uint8_t frame[FRAME_LIMIT+7];
    static uint16_t pos, end;
    uint8_t incoming[128];
    rt_size_t n;
    while ((n = rt_device_read(uart, 0, incoming, sizeof(incoming))) != 0)
    {
        for (rt_size_t i=0; i<n; i++)
        {
            uint8_t b = incoming[i];
            if (pos == 0 && b != 'H') continue;
            if (pos == 1 && b != 'Q') { pos = b == 'H' ? 1 : 0; continue; }
            frame[pos++] = b;
            if (pos == 5)
            {
                uint16_t size = frame[3] | (frame[4]<<8);
                if (size > FRAME_LIMIT) { pos = 0; continue; }
                end = size + 7;
            }
            if (pos >= 7 && pos == end)
            {
                uint16_t crc = 0xffff;
                for (uint16_t j=2; j<end-2; j++) crc = crc_byte(crc, frame[j]);
                if (crc == (uint16_t)(frame[end-2] | (frame[end-1]<<8)))
                    receive(frame[2], frame+5, end-7);
                pos = 0;
            }
        }
    }
}

static void play_tick(void)
{
    uint32_t ms = elapsed(played_at);
    for (int i=0; i<4 && queued<received; i++)
    {
        uint32_t n = received-queued;
        if (n > 640) n = 640;
        int written = audio_write(audio, pcm+queued, n);
        if (written < 0) { fail("Speaker unavailable"); return; }
        if (written == 0) break;
        queued += written;
    }
    uint32_t pos = (ms > 40 ? ms - 40 : 0) * (RATE / 500);
    uint32_t sum = 0, count = 0;
    for (uint32_t i=pos; i+1<received && i<pos+640; i+=2)
    {
        int sample = (int16_t)(pcm[i] | (pcm[i+1]<<8));
        sum += sample < 0 ? -sample : sample;
        count++;
    }
    uint32_t level = count ? sum / count : 0;
    lips(level > 1600 ? 2 : level > 340 ? 1 : 0);
    if ((queued == received && ms >= received/(RATE/500)+200) || ms > 15000)
    {
        audio_close(audio);
        audio = NULL;
        idle();
    }
}

static void click(lv_event_t *event)
{
    (void)event;
    tap = RT_TRUE;
}

static lv_obj_t *label(const char *value, const lv_font_t *font, int y, uint32_t color)
{
    lv_obj_t *object = lv_label_create(lv_scr_act());
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_label_set_text(object, value);
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y);
    return object;
}

static void caption_panel(lv_obj_t *screen, struct caption_panel *panel,
                          const char *title, const char *empty, int y, uint32_t color)
{
    lv_obj_t *card = lv_obj_create(screen);
    lv_obj_set_size(card, 308, 76);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_radius(card, 13, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(CAPTION_BACKGROUND), 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *heading = lv_label_create(card);
    lv_label_set_text(heading, title);
    lv_obj_set_style_text_font(heading, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(heading, lv_color_hex(color), 0);
    lv_obj_set_pos(heading, 10, 4);

    panel->viewport = lv_obj_create(card);
    lv_obj_set_size(panel->viewport, CAPTION_WIDTH, 52);
    lv_obj_set_pos(panel->viewport, 10, 22);
    lv_obj_set_style_bg_opa(panel->viewport, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(panel->viewport, 0, 0);
    lv_obj_set_style_pad_all(panel->viewport, 0, 0);
    lv_obj_set_scroll_dir(panel->viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel->viewport, LV_SCROLLBAR_MODE_ACTIVE);

    panel->placeholder = lv_label_create(panel->viewport);
    lv_label_set_text(panel->placeholder, empty);
    lv_obj_set_style_text_font(panel->placeholder, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(panel->placeholder, lv_color_hex(0xa4b3c8), 0);
    lv_obj_set_pos(panel->placeholder, 0, 4);
    panel->image = lv_img_create(panel->viewport);
    lv_obj_set_pos(panel->image, 0, 0);
    lv_obj_add_flag(panel->image, LV_OBJ_FLAG_HIDDEN);
    panel->descriptor.header.cf = LV_IMG_CF_TRUE_COLOR;
    panel->descriptor.header.w = CAPTION_WIDTH;
    panel->descriptor.data = (const uint8_t *)caption_rgb[panel - captions];
}

static rt_bool_t uart_ready;
static void boot_note(const char *note)
{
    if (uart_ready) rt_device_write(uart, 0, note, strlen(note));
}

static int hq_uart_init(void)
{
    uart = rt_device_find("uart1");
    if (!uart) return -RT_ERROR;
    struct serial_configure cfg = RT_SERIAL_CONFIG_DEFAULT;
    cfg.baud_rate = UART_BAUD;
    cfg.bufsz = 4096;
    uart_ready = rt_device_control(uart, RT_DEVICE_CTRL_CONFIG, &cfg) == RT_EOK &&
                 rt_device_open(uart, RT_DEVICE_OFLAG_RDWR | RT_DEVICE_FLAG_DMA_RX) == RT_EOK;
    if (!uart_ready) return -RT_ERROR;
    uart->open_flag &= ~RT_DEVICE_FLAG_STREAM;
    boot_note("HQBOOT early\n");
    return RT_EOK;
}
INIT_PREV_EXPORT(hq_uart_init);

int main(void)
{
    if (!uart_ready) hq_uart_init();
    boot_note("HQBOOT main\n");
    if (littlevgl2rtt_init("lcd") != RT_EOK) {
        boot_note("HQBOOT lcd-error\n");
        return -1;
    }
    boot_note("HQBOOT lcd\n");
    lv_disp_drv_t *display = lv_disp_get_default()->driver;
    panel_flush_cb = display->flush_cb;
    display->flush_cb = verify_caption_flush;
    lv_ex_data_pool_init();
    lv_obj_t *screen = lv_scr_act();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x171e2b), 0);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    status = label("", &lv_font_montserrat_16, 378, 0xf2f4fa);
    lv_obj_set_width(status, 300);
    lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(status, LV_ALIGN_TOP_MID, 0, 378);
    lv_obj_t *portrait = lv_obj_create(screen);
    lv_obj_set_size(portrait, hq_base.header.w, hq_base.header.h);
    lv_obj_align(portrait, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_set_style_pad_all(portrait, 0, 0);
    lv_obj_set_style_border_width(portrait, 0, 0);
    lv_obj_set_style_bg_opa(portrait, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(portrait, LV_OBJ_FLAG_SCROLLABLE);
    patch(lv_img_create(portrait), &hq_base, 0, 0);
    eye = lv_img_create(portrait);
    mouth = lv_img_create(portrait);
    eyes(0);
    caption_panel(screen, &captions[0], "You", "Tap Talk to speak", 221, 0xaecaff);
    caption_panel(screen, &captions[1], "Hongqi", "Waiting for a reply", 300, ACCENT);
    lv_obj_t *button = lv_btn_create(screen);
    lv_obj_set_size(button, 160, 40);
    lv_obj_align(button, LV_ALIGN_TOP_MID, 0, 400);
    lv_obj_set_style_bg_color(button, lv_color_hex(ACCENT), 0);
    lv_obj_add_event_cb(button, click, LV_EVENT_CLICKED, NULL);
    button_text = lv_label_create(button);
    lv_obj_set_style_text_color(button_text, lv_color_hex(0x171e2b), 0);
    lv_obj_set_style_text_font(button_text, &lv_font_montserrat_24, 0);


    idle();
    if (!uart_ready) lv_label_set_text(status, "USB serial error");
    blink_at = 3500;
    blink_since = lv_tick_get();
    boot_note("HQBOOT ui\n");
    lv_timer_handler();
    boot_note("HQBOOT first-draw\n");
    while (1)
    {
        if (uart_ready) read_packets();
        if (online && elapsed(last_ping)>6000 && (state == IDLE || state == NOTICE))
        {
            online = RT_FALSE;
            idle();
        }
        if (tap)
        {
            tap = RT_FALSE;
            if (state == IDLE && online) start_record();
            else if (state == RECORDING && elapsed(recorded_at)>=500) finish_record();
        }
        if (state == RECORDING && (elapsed(recorded_at)>=5100 || recorded>=RECORD_LIMIT))
            finish_record();
        if (state == RECORDING)
        {
            uint32_t end = recorded;
            if (end - sent >= FRAME_LIMIT) send_record_chunk(end);
        }
        if ((state == THINKING || state == RECEIVING) &&
            elapsed(waited_at) > (state == THINKING ? 90000 : 5000)) fail("PC response timed out");
        if (state == SPEAKING) play_tick();
        if (state == NOTICE && elapsed(notice_at)>3600) idle();

        uint32_t blink_ms = elapsed(blink_since);
        if (blink_ms < blink_at) eyes(0);
        else if (blink_ms < blink_at+65) eyes(1);
        else if (blink_ms < blink_at+155) eyes(2);
        else if (blink_ms < blink_at+240) eyes(1);
        else
        {
            eyes(0);
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            blink_at = 3000 + rng % 4001;
            blink_since = lv_tick_get();
        }
        lv_timer_handler();
        if (caption_verified)
        {
            uint8_t kind = caption_verified - 1;
            send_packet(CAPTION_SHOWN, &kind, 1);
            caption_verified = 0;
        }
        rt_thread_mdelay(5);
    }
}
