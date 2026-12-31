#include <string.h>
#include <stdbool.h>
#include "phone.h"
#include "voice.h"

/* Exported Solution v2.4.0.34 phone services. */
struct phone_contact { char number[20], name[81]; };
struct call_info {
    uint8_t conn_idx, call_count, active_idx, ring_type, active_state;
};

extern const struct phone_contact *contacts_all_get(void);
extern unsigned contacts_num_get(void);
extern uint8_t app_bt_get_profile_state(uint8_t profile);
extern const struct call_info *app_bt_get_call_info(void);
extern int phonecall_comm_make_call_proc(char *number, char *name);
extern void phonecall_data_3way_control(uint8_t command);
extern const lv_font_t *lvsf_get_font_from_size(uint16_t size);
extern int rt_snprintf(char *, size_t, const char *, ...);
extern int rt_kprintf(const char *, ...);

enum { PROFILE_HFP = 0, PROFILE_CONNECTED = 2, MAX_CONTACTS = 200 };
enum { CALL_IDLE, CALL_ON_HOLD, CALL_INCOMING, CALL_ACTIVE, CALL_DIALING, CALL_RINGING, CALL_WAITING };
enum { SYSTEM_ANSWER = 0, SYSTEM_HANGUP = 1 };

static lv_obj_t *dialog;
static char pending_number[20], pending_name[81];
static uint32_t shown_at;
static bool dial_ready;

static bool connected(void)
{
    return app_bt_get_profile_state(PROFILE_HFP) == PROFILE_CONNECTED;
}

static uint8_t call_state(void)
{
    const struct call_info *info = app_bt_get_call_info();
    return info && info->call_count ? info->active_state : CALL_IDLE;
}

static bool normalize_number(const char *text, char number[20])
{
    size_t length = 0;
    unsigned digits = 0;
    for (; *text; ++text)
    {
        char ch = *text;
        if (ch == ' ' || ch == '-' || ch == '(' || ch == ')') continue;
        if (length == 19) return false;
        if (ch >= '0' && ch <= '9') ++digits;
        else if (ch != '+' || length) return false;
        number[length++] = ch;
    }
    number[length] = 0;
    return digits >= 3 && digits <= 15;
}

static const char *resolve_target(const char *target)
{
    pending_name[0] = 0;
    if (normalize_number(target, pending_number)) return NULL;
    if (!*target) return "请说电话号码或联系人姓名。";
    const struct phone_contact *contacts = contacts_all_get();
    unsigned count = contacts_num_get();
    if (!contacts || !count) return "通讯录为空，请说号码，或先在手机上同步联系人。";
    if (count > MAX_CONTACTS) count = MAX_CONTACTS;
    char unique[20] = {0};
    for (unsigned i = 0; i < count; ++i)
    {
        const struct phone_contact *contact = &contacts[i];
        if (strncmp(contact->name, target, sizeof(contact->name)) != 0) continue;
        char raw[21], number[20] = {0};
        memcpy(raw, contact->number, sizeof(contact->number));
        raw[sizeof(contact->number)] = 0;
        if (!normalize_number(raw, number)) continue;
        if (unique[0] && strcmp(unique, number) != 0) return "找到多个同名号码，请直接说电话号码。";
        memcpy(unique, number, sizeof(unique));
    }
    if (!unique[0]) return "通讯录里没有找到这个联系人，请说电话号码。";
    memcpy(pending_number, unique, sizeof(unique));
    rt_snprintf(pending_name, sizeof(pending_name), "%s", target);
    return NULL;
}

static void dismiss(void)
{
    if (dialog) lv_obj_del(dialog);
    dialog = NULL;
}

void phone_close(void)
{
    dismiss();
    pending_number[0] = pending_name[0] = 0;
    dial_ready = false;
}

static void dial_button(lv_event_t *event)
{
    if ((uintptr_t)lv_event_get_user_data(event))
    {
        dismiss();
        dial_ready = true;
    }
    else
    {
        phone_close();
        voice_notice("已取消拨号。");
    }
}

static lv_obj_t *phone_label(lv_obj_t *parent, const char *value, unsigned size, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    const lv_font_t *font = lvsf_get_font_from_size(size);
    if (font) lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, value);
    return label;
}

static void add_button(const char *title, int x, bool primary)
{
    lv_obj_t *button = lv_btn_create(dialog);
    lv_obj_set_size(button, 141, 56);
    lv_obj_align(button, LV_ALIGN_BOTTOM_LEFT, x, -17);
    lv_obj_set_style_bg_color(button, lv_color_hex(primary ? 0x90dcaf : 0x34435a), 0);
    lv_obj_set_style_radius(button, 14, 0);
    lv_obj_center(phone_label(button, title, 21, primary ? 0x163427 : 0xe8eff9));
    lv_obj_add_event_cb(button, dial_button, LV_EVENT_CLICKED, (void *)(uintptr_t)primary);
}

static void confirm_dial(lv_obj_t *page)
{
    dialog = lv_obj_create(page);
    lv_obj_set_size(dialog, 340, 228);
    lv_obj_center(dialog);
    lv_obj_clear_flag(dialog, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(dialog, lv_color_hex(0x202936), 0);
    lv_obj_set_style_bg_opa(dialog, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(dialog, 0, 0);
    lv_obj_set_style_radius(dialog, 24, 0);
    lv_obj_set_style_border_width(dialog, 0, 0);
    lv_obj_align(phone_label(dialog, "确认拨号", 24, 0x90dcaf), LV_ALIGN_TOP_MID, 0, 20);
    if (pending_name[0])
    {
        lv_obj_t *name = phone_label(dialog, pending_name, 21, 0xe8eff9);
        lv_obj_set_width(name, 302);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 65);
    }
    lv_obj_align(phone_label(dialog, pending_number, 26, 0xf0f5ff), LV_ALIGN_TOP_MID, 0, pending_name[0] ? 104 : 84);
    add_button("取消", 21, false);
    add_button("拨打", 178, true);
    shown_at = lv_tick_get();
    rt_kprintf("HQ: dial confirmation opened\n");
}

void phone_tick(void)
{
    if (dialog && lv_tick_elaps(shown_at) >= 30000)
    {
        phone_close();
        voice_notice("拨号确认已超时。");
    }
    if (!dial_ready) return;
    dial_ready = false;
    if (!connected()) voice_notice("手机的蓝牙通话连接已断开。");
    else if (call_state() != CALL_IDLE) voice_notice("已有电话正在进行。");
    else
    {
        /* The native API may switch pages immediately, so pass it stack copies. */
        char number[sizeof(pending_number)], name[sizeof(pending_name)];
        memcpy(number, pending_number, sizeof(number));
        memcpy(name, pending_name, sizeof(name));
        if (phonecall_comm_make_call_proc(number, name[0] ? name : NULL) != 0)
            voice_notice("电话未拨出，请检查手机信号和蓝牙。");
    }
    pending_number[0] = pending_name[0] = 0;
}

void phone_action(lv_obj_t *page, uint8_t action, const char *target, char *result, size_t size)
{
    const char *message;
    uint8_t state = call_state();
    if (!connected()) message = "请先在手机蓝牙设置中连接手表，并开启通话音频。";
    else if (action == PHONE_DIAL)
    {
        phone_close();
        message = state == CALL_IDLE ? resolve_target(target) : "已有电话正在进行。";
        if (!message)
        {
            confirm_dial(page);
            message = "请在手表上确认拨号。";
        }
    }
    else if (action == PHONE_ANSWER)
    {
        if (state == CALL_INCOMING)
        {
            phonecall_data_3way_control(SYSTEM_ANSWER);
            message = "已发送接听请求。";
        }
        else message = "目前没有可接听的来电。";
    }
    else if (action == PHONE_HANGUP)
    {
        if (state >= CALL_ON_HOLD && state <= CALL_WAITING)
        {
            phonecall_data_3way_control(SYSTEM_HANGUP);
            message = "已发送挂断请求。";
        }
        else message = "当前没有通话。";
    }
    else
    {
        switch (state)
        {
        case CALL_INCOMING: case CALL_WAITING: message = "有来电。"; break;
        case CALL_ON_HOLD: message = "通话保持中。"; break;
        case CALL_ACTIVE: message = "正在通话。"; break;
        case CALL_DIALING: case CALL_RINGING: message = "正在拨号。"; break;
        default: message = "蓝牙通话已连接，目前没有通话。"; break;
        }
    }
    rt_snprintf(result, size, "%s", message);
}
