#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "lvgl.h"
#include "voice.h"
#include "phone.h"
#include "../focus-solution/focus_api.h"

/* Solution v2.4.0.34 dynamic app ABI, matched to the official Compass app. */
typedef void (*page_handler_t)(int message, void *param);
typedef int32_t (*key_handler_t)(lv_key_t key, lv_indev_state_t state);
typedef void *device_t;
extern void dynamic_app_register(const char *, const char *, int (*)(void *), const void *);
extern int gui_app_regist_msg_handler_ext(const char *, page_handler_t, void *, uint32_t);
extern void intent_reinit(void *, const char *);
extern const char *intent_get_string(void *, const char *);
extern int gui_app_run(const char *);
extern const lv_font_t *lvsf_get_font_from_size(uint16_t);
extern int32_t keypad_handler_register(key_handler_t);
extern int rt_kprintf(const char *, ...);
extern device_t rt_device_find(const char *);
extern size_t rt_device_read(device_t, long, void *, size_t);
extern int rt_device_open(device_t, uint16_t);
extern int rt_device_close(device_t);
extern void rt_pm_request(uint8_t);
extern void rt_pm_release(uint8_t);
extern size_t app_nvm_read(const char *, void *, size_t);
extern int app_nvm_write(const char *, const void *, size_t);
extern int64_t time(int64_t *);
extern int rt_snprintf(char *, size_t, const char *, ...);

struct system_alarm {
    uint32_t list[2];
    uint8_t hour, minute, type, repeat_days, state, flags;
    void *rtc_alarm;
};
_Static_assert(offsetof(struct system_alarm, rtc_alarm) == 16, "Solution v2.4 alarm ABI");
extern struct system_alarm *alarm_get_node(uint8_t, uint8_t, uint8_t, uint8_t);
extern struct system_alarm *alarm_add_node(uint8_t, uint8_t, uint8_t, bool, uint8_t, bool);
extern void alarm_open_node(struct system_alarm *, bool);
extern void alarm_del_node(struct system_alarm *);
extern void alarm_save_to_nvm_sys(void);
extern void protocol_sync_alarm_info(void);
extern bool music_get_playback_status(void);
extern int music_play(void *);

struct system_time {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
    uint16_t milliseconds;
    uint8_t weekday;
};
extern const struct system_time *service_current_time_get(bool);

enum { PAGE_START, PAGE_RESUME, PAGE_PAUSE, PAGE_STOP };
enum { AI_KEY = 17, AI_GPIO = 43, DEBOUNCE_MS = 30 };
enum { SET_ALARM = 6, RESUME_MUSIC, ALARM_DAILY = 0x0800, ALARM_TOMORROW = 0x1000, ALARM_TODAY = 0x2000 };
static const char app_id[] = "hongqi";
static const char portrait_file[] = "/dynamic_app/app/installer/hongqi_portrait.bin";
static const char thumbnail_file[] = "/dynamic_app/app/installer/hongqi_tn.bin";

struct timer_state {
    uint32_t deadline;
    uint16_t paused;
    uint16_t duration;
};

static struct timer_state countdown;
static lv_obj_t *page, *speaker_text, *caption_text, *talk_text;
static lv_obj_t *pet_eyes, *pet_mouth;
static const lv_img_dsc_t *eye_frame, *mouth_frame;
static uint32_t next_blink, next_pose;
extern const lv_img_dsc_t hq_half, hq_closed, hq_small, hq_open;
extern const int hq_half_x, hq_half_y, hq_closed_x, hq_closed_y;
extern const int hq_small_x, hq_small_y, hq_open_x, hq_open_y;
static lv_timer_t *poll;
static device_t pins;
static bool active, sampled_pressed, ai_pending, touch_recording;
static int raw_key = -1;
static uint32_t key_changed_at, last_ai_at;
static uint32_t launch_at;
static const char *launch_app;
static bool pm_held;

static lv_obj_t *text(lv_obj_t *parent, const char *value, uint16_t size, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    const lv_font_t *font = lvsf_get_font_from_size(size);
    if (font) lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, value);
    return label;
}

static uint32_t now_seconds(void)
{
    int64_t value = time(NULL);
    return value > 0 ? (uint32_t)value : 0;
}

static unsigned remaining(uint32_t now)
{
    if (countdown.deadline) return now < countdown.deadline ? countdown.deadline - now : 0;
    return countdown.paused;
}

static void save_timer(void)
{
    if (app_nvm_write(app_id, &countdown, sizeof(countdown)) != 0)
        rt_kprintf("HQ: timer save failed\n");
}

static void check_timer(void)
{
    if (countdown.deadline && !remaining(now_seconds()))
    {
        countdown.deadline = 0;
        save_timer();
        voice_notice("时间到");
        rt_kprintf("HQ: timer finished\n");
    }
}

static void talk_event(lv_event_t *event)
{
    if (!active) return;
    lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) touch_recording = voice_begin();
    else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && touch_recording)
    {
        touch_recording = false;
        voice_end();
    }
}

static void set_alarm(uint16_t value, char *result, size_t size)
{
    enum { USER_ALARM = 1, ALARM_ENABLED = 1, EVERY_DAY = 0x7f };
    unsigned minutes = value & 0x07ff;
    bool daily = (value & ALARM_DAILY) != 0;
    bool tomorrow = (value & ALARM_TOMORROW) != 0;
    bool today = (value & ALARM_TODAY) != 0;
    if (minutes >= 24 * 60 || (value & 0xc000) || daily + tomorrow + today > 1)
    {
        rt_snprintf(result, size, "请告诉我有效的闹钟时间。");
        return;
    }
    const struct system_time *clock = service_current_time_get(true);
    if (!clock || clock->hour >= 24 || clock->minute >= 60)
    {
        rt_snprintf(result, size, "请先校准手表时间。");
        return;
    }
    unsigned now = clock->hour * 60u + clock->minute;
    if (today && minutes <= now)
    {
        rt_snprintf(result, size, "今天的这个时间已经过了。");
        return;
    }
    if (tomorrow && minutes > now)
    {
        rt_snprintf(result, size, "该时间今天还未到，请在系统闹钟里设置。");
        return;
    }
    uint8_t hour = minutes / 60, minute = minutes % 60;
    uint8_t days = daily ? EVERY_DAY : 0;
    struct system_alarm *alarm = alarm_get_node(hour, minute, USER_ALARM, days);
    if (alarm)
    {
        if (alarm->state != ALARM_ENABLED) alarm_open_node(alarm, true);
    }
    else
    {
        alarm = alarm_add_node(hour, minute, USER_ALARM, daily, days, true);
        if (!alarm)
        {
            rt_snprintf(result, size, "系统闹钟已满，请先删除一个。");
            return;
        }
        if (alarm->state != ALARM_ENABLED || !alarm->rtc_alarm)
        {
            alarm_del_node(alarm);
            rt_snprintf(result, size, "闹钟启动失败，请检查手表时间。");
            return;
        }
    }
    if (alarm->state != ALARM_ENABLED || !alarm->rtc_alarm)
    {
        rt_snprintf(result, size, "闹钟启动失败，请检查手表时间。");
        return;
    }
    alarm_save_to_nvm_sys();
    protocol_sync_alarm_info();
    rt_snprintf(result, size, "已设置%s%02u:%02u的闹钟。",
                daily ? "每天" : minutes > now ? "今天" : "明天", hour, minute);
    rt_kprintf("HQ: system alarm %02u:%02u repeat %u\n", hour, minute, days);
}

static void perform_action(uint8_t action, uint16_t value, const char *title, char *result, size_t size)
{
    uint32_t now = now_seconds();
    if (action == 1 && value && value <= 3600 && now)
    {
        countdown = (struct timer_state){.deadline = now + value, .duration = value};
        save_timer();
        rt_snprintf(result, size, "已开始 %u 秒计时。", value);
        rt_kprintf("HQ: timer running, remaining %u\n", value);
    }
    else if (action == 2)
    {
        unsigned left = remaining(now);
        rt_snprintf(result, size, "剩余 %u 分 %u 秒。", left / 60, left % 60);
    }
    else if (action == 3)
    {
        launch_app = "JA_2048";
        launch_at = lv_tick_get() + 1500;
        rt_snprintf(result, size, "正在打开 2048。");
    }
    else if (action == 4 && now && countdown.deadline && remaining(now))
    {
        countdown.paused = remaining(now);
        countdown.deadline = 0;
        save_timer();
        rt_snprintf(result, size, "计时已暂停。");
    }
    else if (action == 5 && now && countdown.paused)
    {
        countdown.deadline = now + countdown.paused;
        countdown.paused = 0;
        save_timer();
        rt_snprintf(result, size, "计时已继续。");
    }
    else if (action == SET_ALARM) set_alarm(value, result, size);
    else if (action == RESUME_MUSIC)
    {
        if (music_get_playback_status()) rt_snprintf(result, size, "音乐正在播放。");
        else if (music_play(NULL) == 0) rt_snprintf(result, size, "已发送继续播放指令。");
        else rt_snprintf(result, size, "当前没有可继续的音乐。");
        rt_kprintf("HQ: system music %s\n", result);
    }
    else if (action >= FOCUS_START && action <= FOCUS_OPEN_TASKS)
    {
        focus_api service = focus_connect();
        if (!service || !service(action, value, title, NULL, result, size))
            rt_snprintf(result, size, "请先安装番茄待办应用。");
        else if (action == FOCUS_OPEN || action == FOCUS_OPEN_TASKS)
        {
            launch_app = FOCUS_APP;
            launch_at = lv_tick_get() + 1500;
            rt_snprintf(result, size, "正在打开%s。", action == FOCUS_OPEN ? "番茄钟" : "待办");
        }
    }
    else if (action == PHONE_OPEN)
    {
        launch_app = PHONE_APP;
        launch_at = lv_tick_get() + 1500;
        rt_snprintf(result, size, "正在打开电话应用。");
    }
    else if (action >= PHONE_DIAL && action <= PHONE_STATUS)
        phone_action(page, action, title, result, size);
    else rt_snprintf(result, size, "当前无法执行这项操作。");
}

static int32_t ai_key(lv_key_t key, lv_indev_state_t state)
{
    if (!active || (int)key != AI_KEY) return 0;
    if (!pins && state == LV_INDEV_STATE_PRESSED) ai_pending = true;
    return 1;
}

static void sample_ai_key(void)
{
    struct { uint16_t pin, level; } sample = {AI_GPIO, 0xffff};
    if (!pins || rt_device_read(pins, 0, &sample, sizeof(sample)) != sizeof(sample) || sample.level > 1)
        return;
    uint32_t tick = lv_tick_get();
    if (raw_key == -1) sampled_pressed = sample.level != 0;
    if (raw_key != sample.level)
    {
        raw_key = sample.level;
        key_changed_at = tick;
    }
    if ((uint32_t)(tick - key_changed_at) >= DEBOUNCE_MS && sampled_pressed != (sample.level != 0))
    {
        sampled_pressed = sample.level != 0;
        if (sampled_pressed) ai_pending = true;
    }
}

static void pet_overlay(lv_obj_t *overlay, const lv_img_dsc_t **current,
                        const lv_img_dsc_t *frame, int x, int y)
{
    if (*current == frame) return;
    *current = frame;
    if (frame)
    {
        lv_img_set_src(overlay, frame);
        lv_obj_set_pos(overlay, x, y);
        lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
    }
    else lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
}

static void animate_pet(void)
{
    uint32_t tick = lv_tick_get();
    int32_t blink = tick - next_blink;
    if (blink < 0 || blink >= 145)
    {
        if (blink >= 145) next_blink = tick + 2600 + (tick % 1900);
        pet_overlay(pet_eyes, &eye_frame, NULL, 0, 0);
    }
    else if (blink >= 40 && blink < 105)
        pet_overlay(pet_eyes, &eye_frame, &hq_closed, hq_closed_x, hq_closed_y);
    else
        pet_overlay(pet_eyes, &eye_frame, &hq_half, hq_half_x, hq_half_y);

    if (!voice_is_speaking())
    {
        next_pose = tick;
        pet_overlay(pet_mouth, &mouth_frame, NULL, 0, 0);
    }
    else if ((int32_t)(tick - next_pose) >= 0)
    {
        next_pose = tick + 95;
        if (mouth_frame == &hq_open)
            pet_overlay(pet_mouth, &mouth_frame, &hq_small, hq_small_x, hq_small_y);
        else
            pet_overlay(pet_mouth, &mouth_frame, &hq_open, hq_open_x, hq_open_y);
    }
}

static void update(lv_timer_t *timer)
{
    (void)timer;
    if (!active) return;
    sample_ai_key();
    if (ai_pending)
    {
        ai_pending = false;
        uint32_t tick = lv_tick_get();
        if ((uint32_t)(tick - last_ai_at) >= 180)
        {
            last_ai_at = tick;
            rt_kprintf("HQ: AI key PA43\n");
            lv_disp_trig_activity(NULL);
            if (!touch_recording) voice_toggle();
        }
    }
    voice_tick();
    animate_pet();
    phone_tick();
    if (!active) return;
    check_timer();
    if (launch_at && (int32_t)(lv_tick_get() - launch_at) >= 0)
    {
        launch_at = 0;
        if (gui_app_run(launch_app) != 0) voice_notice("无法打开应用");
    }
}

static void make_page(void)
{
    memset(&countdown, 0, sizeof(countdown));
    if (app_nvm_read(app_id, &countdown, sizeof(countdown)) != sizeof(countdown) ||
        countdown.duration > 3600 || countdown.paused > 3600 || remaining(now_seconds()) > 3600)
        memset(&countdown, 0, sizeof(countdown));

    page = lv_obj_create(lv_scr_act());
    lv_obj_set_size(page, 390, 450);
    lv_obj_center(page);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_pad_all(page, 0, 0);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x151b28), 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *portrait = lv_img_create(page);
    lv_img_set_src(portrait, portrait_file);
    lv_obj_align(portrait, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_set_style_pad_all(portrait, 0, 0);
    lv_obj_clear_flag(portrait, LV_OBJ_FLAG_SCROLLABLE);
    pet_eyes = lv_img_create(portrait);
    pet_mouth = lv_img_create(portrait);
    lv_obj_add_flag(pet_eyes, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pet_mouth, LV_OBJ_FLAG_HIDDEN);
    eye_frame = mouth_frame = NULL;
    next_blink = lv_tick_get() + 1400;

    lv_obj_t *transcript = lv_obj_create(page);
    lv_obj_set_size(transcript, 314, 106);
    lv_obj_align(transcript, LV_ALIGN_TOP_MID, 0, 261);
    lv_obj_set_style_bg_color(transcript, lv_color_hex(0x222c40), 0);
    lv_obj_set_style_bg_opa(transcript, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(transcript, 17, 0);
    lv_obj_set_style_border_width(transcript, 0, 0);
    lv_obj_set_style_pad_all(transcript, 0, 0);
    lv_obj_clear_flag(transcript, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    speaker_text = text(transcript, "", 16, 0xafe8c8);
    lv_obj_align(speaker_text, LV_ALIGN_TOP_MID, 0, 8);
    caption_text = text(transcript, "", 19, 0xf2f4fa);
    lv_obj_set_size(caption_text, 284, 70);
    lv_obj_align(caption_text, LV_ALIGN_TOP_MID, 0, 31);
    lv_obj_set_style_text_align(caption_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(caption_text, 2, 0);
    lv_label_set_long_mode(caption_text, LV_LABEL_LONG_DOT);

    lv_obj_t *talk = lv_btn_create(page);
    lv_obj_set_size(talk, 282, 54);
    lv_obj_align(talk, LV_ALIGN_BOTTOM_MID, 0, -17);
    lv_obj_set_style_bg_color(talk, lv_color_hex(0x38598b), 0);
    lv_obj_set_style_bg_color(talk, lv_color_hex(0x547ab3), LV_STATE_PRESSED);
    lv_obj_set_style_radius(talk, 18, 0);
    lv_obj_add_flag(talk, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(talk, talk_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(talk, talk_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(talk, talk_event, LV_EVENT_PRESS_LOST, NULL);
    talk_text = text(talk, "按住说话", 21, 0xf2f4fa);
    lv_obj_center(talk_text);
    rt_kprintf("HQ: page ready\n");
}

static void page_event(int event, void *param)
{
    (void)param;
    switch (event)
    {
    case PAGE_START: make_page(); break;
    case PAGE_RESUME:
        active = true;
        pins = rt_device_find("pin");
        if (pins && rt_device_open(pins, 1) != 0) pins = NULL;
        raw_key = -1;
        last_ai_at = lv_tick_get() - 180;
        sampled_pressed = ai_pending = touch_recording = false;
        keypad_handler_register(ai_key);
        if (!pm_held) { rt_pm_request(0); pm_held = true; }
        voice_start(speaker_text, caption_text, talk_text, perform_action);
        poll = lv_timer_create(update, 20, NULL);
        check_timer();
        rt_kprintf("HQ: resumed\n");
        break;
    case PAGE_PAUSE:
    case PAGE_STOP:
        phone_close();
        if (active)
        {
            voice_stop();
            if (pins) { rt_device_close(pins); pins = NULL; }
            keypad_handler_register(NULL);
        }
        launch_at = 0;
        if (pm_held) { rt_pm_release(0); pm_held = false; }
        active = false;
        if (poll) { lv_timer_del(poll); poll = NULL; }
        if (event == PAGE_STOP && page)
        {
            lv_img_cache_invalidate_src(&hq_half);
            lv_img_cache_invalidate_src(&hq_closed);
            lv_img_cache_invalidate_src(&hq_small);
            lv_img_cache_invalidate_src(&hq_open);
            lv_obj_del(page);
            page = NULL;
        }
        break;
    }
}

static int app_main(void *intent)
{
    const char *subpage = intent_get_string(intent, app_id);
    if (!subpage && gui_app_regist_msg_handler_ext(app_id, page_event, NULL, 0) != 0) return -1;
    intent_reinit(intent, app_id);
    return 0;
}

void module_init(void *module)
{
    (void)module;
    dynamic_app_register(app_id, "小D", app_main, thumbnail_file);
}
