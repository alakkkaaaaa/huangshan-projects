#include <string.h>

#include "lvgl.h"
#include "focus_api.h"

typedef void (*page_handler_t)(int, void *);
extern void dynamic_app_register(const char *, const char *, int (*)(void *), const void *);
extern int gui_app_regist_msg_handler_ext(const char *, page_handler_t, void *, uint32_t);
extern void intent_reinit(void *, const char *);
extern const char *intent_get_string(void *, const char *);
extern void gui_app_goback(void);
extern const lv_font_t *lvsf_get_font_from_size(uint16_t);
extern int rt_kprintf(const char *, ...);

enum { PAGE_START, PAGE_RESUME, PAGE_PAUSE, PAGE_STOP };
enum { BACKGROUND = 0x131922, SURFACE = 0x232d3a, MUTED = 0x9baabc, INK = 0xf4f7fa,
       ACCENT = 0x8be1b7, ACCENT_INK = 0x16332b, RED = 0xf4a39b };
enum { UI_BACK = 100, UI_SHORTER, UI_LONGER, UI_NEW, UI_CLOSE, UI_CONFIRM, UI_DELETE };

static lv_obj_t *page, *body, *timer_tab, *task_tab, *notice, *dialog, *input;
static lv_obj_t *arc, *clock_label;
static lv_timer_t *refresh_timer;
static focus_api service;
static struct focus_view view;
static uint8_t displayed_phase, displayed_pause, displayed_tab;
static unsigned work_minutes = 25, task_selected;
static uint32_t notice_at;

static void action_event(lv_event_t *event);

static void surface(lv_obj_t *obj, uint32_t color, unsigned radius)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
}

static lv_obj_t *label(lv_obj_t *parent, const char *value, uint16_t size, uint32_t color)
{
    lv_obj_t *obj = lv_label_create(parent);
    const lv_font_t *font = lvsf_get_font_from_size(size);
    if (font) lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, value);
    return obj;
}

static lv_obj_t *button(lv_obj_t *parent, const char *name, int x, int y, int w, int h,
                        unsigned command, bool primary)
{
    lv_obj_t *obj = lv_btn_create(parent);
    surface(obj, primary ? ACCENT : SURFACE, 14);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x476858), LV_STATE_PRESSED);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_center(label(obj, name, 21, primary ? ACCENT_INK : INK));
    lv_obj_add_event_cb(obj, action_event, LV_EVENT_CLICKED, (void *)(uintptr_t)command);
    return obj;
}

static void set_tab(lv_obj_t *tab, bool selected)
{
    lv_obj_set_style_bg_color(tab, lv_color_hex(selected ? ACCENT : SURFACE), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(tab, 0), lv_color_hex(selected ? ACCENT_INK : INK), 0);
}

static void clock_text(void)
{
    if (!clock_label) return;
    unsigned seconds = view.phase == FOCUS_IDLE ? work_minutes * 60 : view.seconds;
    char clock[12];
    rt_snprintf(clock, sizeof(clock), "%02u:%02u", seconds / 60, seconds % 60);
    lv_label_set_text(clock_label, clock);
    lv_arc_set_value(arc, view.duration && view.phase != FOCUS_IDLE ?
                    seconds * 100 / view.duration : 100);
}

static void draw_timer(void)
{
    arc = lv_arc_create(body);
    lv_obj_set_size(arc, 206, 206);
    lv_obj_align(arc, LV_ALIGN_TOP_MID, 0, 2);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_range(arc, 0, 100);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(SURFACE), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(ACCENT), LV_PART_INDICATOR);
    const char *state = "专注时长";
    if (view.phase == FOCUS_WORK) state = view.paused ? "专注暂停" : "专注中";
    if (view.phase == FOCUS_REST) state = view.paused ? "休息暂停" : "休息中";
    if (view.phase == FOCUS_WORK_DONE) state = "专注完成";
    if (view.phase == FOCUS_REST_DONE) state = "休息结束";
    lv_obj_align(label(body, state, 22, ACCENT), LV_ALIGN_TOP_MID, 0, 56);
    clock_label = label(body, "", 44, INK);
    lv_obj_align(clock_label, LV_ALIGN_TOP_MID, 0, 95);
    clock_text();

    if (view.phase == FOCUS_IDLE)
    {
        button(body, "−5", 10, 80, 56, 50, UI_SHORTER, false);
        button(body, "+5", 276, 80, 56, 50, UI_LONGER, false);
        button(body, "开始专注", 6, 222, 330, 57, FOCUS_START, true);
    }
    else if (view.phase == FOCUS_WORK_DONE || view.phase == FOCUS_REST_DONE)
    {
        button(body, "完成", 6, 222, 118, 57, FOCUS_ACKNOWLEDGE, false);
        bool rest = view.phase == FOCUS_WORK_DONE;
        button(body, rest ? "休息 5 分钟" : "再专注一轮", 134, 222, 202, 57,
               rest ? FOCUS_BREAK : FOCUS_START, true);
    }
    else
    {
        button(body, "结束", 6, 222, 118, 57, FOCUS_CANCEL, false);
        button(body, view.paused ? "继续" : "暂停", 134, 222, 202, 57,
               view.paused ? FOCUS_RESUME : FOCUS_PAUSE, true);
    }
}

static void task_detail(lv_event_t *event);
static void task_toggle(lv_event_t *event);

static void draw_tasks(void)
{
    lv_obj_t *list = lv_obj_create(body);
    surface(list, BACKGROUND, 0);
    lv_obj_set_size(list, 342, 218);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_pos(list, 0, 3);
    if (!view.task_count)
    {
        lv_obj_align(label(list, "暂无待办", 24, MUTED), LV_ALIGN_TOP_MID, 0, 72);
        lv_obj_align(label(list, "可对小D说「记一下，交报告」", 18, MUTED), LV_ALIGN_TOP_MID, 0, 113);
    }
    bool has_done = false;
    for (unsigned i = 0; i < view.task_count; ++i)
    {
        const struct focus_task *task = &view.tasks[i];
        has_done |= task->done != 0;
        lv_obj_t *row = lv_obj_create(list);
        surface(row, SURFACE, 14);
        lv_obj_set_size(row, 334, 62);
        lv_obj_set_pos(row, 2, i * 68);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *check = lv_btn_create(row);
        surface(check, task->done ? ACCENT : 0x374658, 10);
        lv_obj_set_size(check, 46, 46);
        lv_obj_set_pos(check, 8, 8);
        lv_obj_center(label(check, task->done ? LV_SYMBOL_OK : "", 20, ACCENT_INK));
        lv_obj_add_event_cb(check, task_toggle, LV_EVENT_CLICKED, (void *)(uintptr_t)(i + 1));

        lv_obj_t *title = label(row, task->title, 22, task->done ? MUTED : INK);
        lv_obj_set_size(title, 249, 49);
        lv_obj_set_pos(title, 65, 7);
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        lv_obj_add_flag(title, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(title, task_detail, LV_EVENT_CLICKED, (void *)(uintptr_t)(i + 1));
    }
    button(body, "添加", 6, 230, has_done ? 154 : 330, 52, UI_NEW, true);
    if (has_done) button(body, "清除完成项", 171, 230, 165, 52, FOCUS_CLEAR_DONE, false);
}

static void draw_body(void)
{
    lv_obj_clean(body);
    arc = clock_label = NULL;
    displayed_phase = view.phase;
    displayed_pause = view.paused;
    displayed_tab = view.show_tasks;
    set_tab(timer_tab, !displayed_tab);
    set_tab(task_tab, displayed_tab);
    if (displayed_tab) draw_tasks();
    else draw_timer();
}

static void refresh(lv_timer_t *timer)
{
    (void)timer;
    if (!service) return;
    unsigned previous_seconds = view.seconds;
    service(0, 0, NULL, &view, NULL, 0);
    if (displayed_phase != view.phase || displayed_pause != view.paused || displayed_tab != view.show_tasks)
    {
        if (dialog && displayed_tab != view.show_tasks)
        {
            lv_obj_del(dialog);
            dialog = input = NULL;
        }
        draw_body();
    }
    else if (previous_seconds != view.seconds) clock_text();
    if (notice_at && (uint32_t)(lv_tick_get() - notice_at) > 2800)
    {
        lv_label_set_text(notice, "");
        notice_at = 0;
    }
}

static void toast(const char *message)
{
    lv_label_set_text(notice, message);
    notice_at = lv_tick_get();
}

static void close_dialog(void)
{
    if (dialog) lv_obj_del(dialog);
    dialog = input = NULL;
    task_selected = 0;
}

static void make_dialog(void)
{
    close_dialog();
    dialog = lv_obj_create(page);
    surface(dialog, BACKGROUND, 0);
    lv_obj_set_size(dialog, 390, 450);
    lv_obj_center(dialog);
    lv_obj_clear_flag(dialog, LV_OBJ_FLAG_SCROLLABLE);
    button(dialog, "返回", 24, 23, 82, 44, UI_CLOSE, false);
}

static void task_detail(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    if (!index || index > view.task_count) return;
    make_dialog();
    task_selected = index;
    lv_obj_t *title = label(dialog, view.tasks[index - 1].title, 26, INK);
    lv_obj_set_width(title, 312);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 133);
    button(dialog, "删除待办", 26, 329, 338, 56, UI_DELETE, false);
}

static void send_command(unsigned command, unsigned value, const char *title)
{
    char message[FOCUS_RESULT_SIZE];
    service(command, value, title, &view, message, sizeof(message));
    draw_body();
    toast(message);
}

static void task_toggle(lv_event_t *event)
{
    unsigned index = (uintptr_t)lv_event_get_user_data(event);
    send_command(FOCUS_TOGGLE_TASK, index, NULL);
    lv_obj_t *list = lv_obj_get_child(body, 0);
    if (index && index <= view.task_count)
        lv_obj_scroll_to_view(lv_obj_get_child(list, index - 1), LV_ANIM_OFF);
}

static void make_editor(void)
{
    make_dialog();
    lv_obj_align(label(dialog, "添加待办", 26, INK), LV_ALIGN_TOP_MID, 0, 30);
    input = lv_textarea_create(dialog);
    lv_obj_set_size(input, 334, 53);
    lv_obj_align(input, LV_ALIGN_TOP_MID, 0, 82);
    lv_textarea_set_one_line(input, true);
    lv_textarea_set_max_length(input, FOCUS_TITLE_SIZE - 1);
    lv_textarea_set_placeholder_text(input, "英文 / 数字，中文可语音添加");
    button(dialog, "保存", 27, 153, 336, 47, UI_CONFIRM, true);
    lv_obj_t *keyboard = lv_keyboard_create(dialog);
    lv_obj_set_size(keyboard, 366, 221);
    lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, -16);
    lv_keyboard_set_textarea(keyboard, input);
    lv_obj_add_event_cb(keyboard, action_event, LV_EVENT_READY, (void *)(uintptr_t)UI_CONFIRM);
    lv_obj_add_event_cb(keyboard, action_event, LV_EVENT_CANCEL, (void *)(uintptr_t)UI_CLOSE);
}

static void action_event(lv_event_t *event)
{
    unsigned command = (uintptr_t)lv_event_get_user_data(event);
    if (command == UI_BACK)
    {
        gui_app_goback();
        return;
    }
    if (command == UI_CLOSE)
    {
        close_dialog();
        return;
    }
    if (!service)
    {
        toast("番茄待办服务未安装");
        return;
    }
    switch (command)
    {
    case UI_SHORTER: case UI_LONGER:
        if (command == UI_SHORTER && work_minutes > 5) work_minutes -= 5;
        if (command == UI_LONGER && work_minutes < 90) work_minutes += 5;
        clock_text();
        break;
    case UI_NEW:
        make_editor();
        break;
    case UI_CONFIRM:
        if (input)
        {
            const char *title = lv_textarea_get_text(input);
            char clean[FOCUS_TITLE_SIZE];
            while (*title == ' ') ++title;
            size_t size = strlen(title);
            while (size && title[size - 1] == ' ') --size;
            if (!size || size >= sizeof(clean)) break;
            memcpy(clean, title, size);
            clean[size] = 0;
            close_dialog();
            send_command(FOCUS_ADD_TASK, 0, clean);
        }
        break;
    case UI_DELETE:
    {
        unsigned index = task_selected;
        close_dialog();
        send_command(FOCUS_DELETE_TASK, index, NULL);
        break;
    }
    default:
        send_command(command, command == FOCUS_START ? work_minutes * 60 : 0, NULL);
        break;
    }
}

static void make_page(void)
{
    page = lv_obj_create(lv_scr_act());
    surface(page, BACKGROUND, 0);
    lv_obj_set_size(page, 390, 450);
    lv_obj_center(page);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    button(page, LV_SYMBOL_LEFT, 24, 21, 54, 43, UI_BACK, false);
    lv_obj_align(label(page, "番茄待办", 28, INK), LV_ALIGN_TOP_MID, 0, 27);
    timer_tab = button(page, "番茄钟", 24, 80, 166, 48, FOCUS_OPEN, true);
    task_tab = button(page, "待办", 200, 80, 166, 48, FOCUS_OPEN_TASKS, false);
    body = lv_obj_create(page);
    surface(body, BACKGROUND, 0);
    lv_obj_set_size(body, 342, 291);
    lv_obj_set_pos(body, 24, 136);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    notice = label(page, "", 17, ACCENT);
    lv_obj_align(notice, LV_ALIGN_BOTTOM_MID, 0, -8);
    if (service) service(0, 0, NULL, &view, NULL, 0);
    else toast("番茄待办服务未安装");
    draw_body();
    rt_kprintf("Focus: page ready\n");
}

static void page_event(int event, void *param)
{
    (void)param;
    switch (event)
    {
    case PAGE_START:
        service = focus_connect();
        make_page();
        break;
    case PAGE_RESUME:
        if (service) service(0, 0, NULL, &view, NULL, 0);
        draw_body();
        if (!refresh_timer) refresh_timer = lv_timer_create(refresh, 250, NULL);
        rt_kprintf("Focus: resumed, phase %u, tasks %u\n", view.phase, view.task_count);
        break;
    case PAGE_PAUSE: case PAGE_STOP:
        if (refresh_timer) lv_timer_del(refresh_timer);
        refresh_timer = NULL;
        close_dialog();
        if (event == PAGE_STOP && page)
        {
            lv_obj_del(page);
            page = NULL;
        }
        break;
    }
}

static int app_main(void *intent)
{
    if (!intent_get_string(intent, FOCUS_APP) &&
        gui_app_regist_msg_handler_ext(FOCUS_APP, page_event, NULL, 0) != 0)
        return -1;
    intent_reinit(intent, FOCUS_APP);
    return 0;
}

__attribute__((visibility("default"))) void module_init(void *module)
{
    (void)module;
    dynamic_app_register(FOCUS_APP, "番茄待办", app_main, FOCUS_DIRECTORY "focus_tn.bin");
}
