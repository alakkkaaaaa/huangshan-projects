#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Solution v2.4.0.34. prepare_shortcut.py verifies the source image and call site. */
#define HOST(address, type) ((type)(uintptr_t)((address) | 1u))

struct gui_message;
typedef int (*gui_callback)(struct gui_message *);
typedef long (*gui_post)(void *, uint32_t, gui_callback, uint32_t, uint8_t);
typedef bool (*query)(void);
typedef bool (*active_app)(char *);
typedef int (*run_app)(const char *);
typedef const char *(*app_id_fn)(void);

/* These addresses and the timer layout are for the verified HCPU image only. */
#define GUI_ACTIVE HOST(0x121ee784, query)
#define AOD_RUNNING HOST(0x12332790, query)
#define SYSTEM_READY HOST(0x121ee9a4, query)
#define AOD_CURRENT HOST(0x123325b8, struct aod_description *(*)(void))
#define AOD_LOOKUP HOST(0x12332658, struct aod_node *(*)(const char *))
#define AOD_SELECT HOST(0x12332584, void (*)(struct aod_description *))
#define AOD_START HOST(0x123327b0, void (*)(void))
#define SET_SLEEP_TYPE HOST(0x12342fe4, uint16_t (*)(uint16_t))
#define POST_GUI HOST(0x600327f4, gui_post)
#define LOG HOST(0x2001a7c0, int (*)(const char *, ...))
#define ORIGINAL_EVENT HOST(0x12237184, long (*)(uint8_t))
#define SCHED_LOCK HOST(0x1225c7f0, void (*)(void))
#define SCHED_UNLOCK HOST(0x1225c8cc, void (*)(void))

enum { LOCK_PIN = 34, FUNCTION_PIN = 43, PRESSED = 0, LONG_PRESSED = 2, CLICKED = 3 };
enum { WAKE_AND_POST = 0, PM_ACTION_SLEEP = 6, AOD_SLEEP = 2, DEEP_SLEEP = 7, PM_IDLE = 1 };
enum { DOUBLE_CLICK_MS = 480, TIMER_CLASS = 10, SOFT_RETENTION_TIMER = 12 };
enum screen { OTHER, BLACK, ALWAYS_ON, WATCH_FACE };

struct aod_description;
struct aod_node { struct aod_description *desc; };

struct rtc_handle {
    volatile uint32_t *registers;
    uint32_t hour_format, integer, fraction, subsecond;
};

__attribute__((used, section(".text.rtc_init")))
int load_rtc_prescaler(struct rtc_handle *rtc, uint32_t mode)
{
    enum { SKIP_INIT = 1, KEEP_ALARMS_REINIT = 2, CONTROL = 2, PRESCALER = 4 };
    uint32_t expected = (rtc->integer << 24) | (rtc->fraction << 10) | rtc->subsecond;
    /* On reset the RC-clock board can keep the crystal's default divider.
     * Load the calibrated divider without clearing the calendar or alarm. */
    if (mode == SKIP_INIT && !(rtc->registers[CONTROL] & 1) &&
        rtc->subsecond == 256 && rtc->integer >= 20 && rtc->integer <= 55 &&
        rtc->registers[PRESCALER] != expected)
        mode = KEEP_ALARMS_REINIT;
    return HOST(0x121955dc, int (*)(struct rtc_handle *, uint32_t))(rtc, mode);
}

struct lock_click {
    enum screen origin;
};

struct system_timer {
    uint8_t fields[48];
    struct lock_click *parameter;
};
_Static_assert(offsetof(struct system_timer, parameter) == 48, "Solution timer ABI");

static const char app_id[] = "hongqi";
static const char descriptor[] = "/dynamic_app/app/installer/hongqi.dsc";
static const char timer_name[] = "lockclick";

/* The display driver must choose idle mode whenever the native AOD is running,
 * even if Settings has automatic AOD disabled. Ordinary sleep still uses the
 * original test. Only the two panel power transitions call this helper. */
__attribute__((used, section(".text.aod_panel"))) bool aod_panel_is_valid(void)
{
    return AOD_RUNNING() || HOST(0x1233276c, query)();
}

static int open_assistant(struct gui_message *message)
{
    (void)message;
    if (!HOST(0x121edbe0, active_app)((char *)app_id))
        return HOST(0x121ed948, run_app)(app_id);
    return 0;
}

static const char *watch_face(void)
{
    return HOST(0x12221c7c, app_id_fn)();
}

static enum screen current_screen(void)
{
    if (AOD_RUNNING()) return ALWAYS_ON;
    if (!GUI_ACTIVE()) return BLACK;
    const char *face = watch_face();
    return face && HOST(0x121ee50a, active_app)((char *)face) ? WATCH_FACE : OTHER;
}

static bool can_handle(void)
{
    return SYSTEM_READY() && !HOST(0x121ee794, query)() &&
           !HOST(0x1222194c, uint16_t (*)(void))() && !HOST(0x12343400, query)();
}

static long post(gui_callback callback)
{
    uint8_t payload = 0;
    return POST_GUI(&payload, sizeof(payload), callback, 0, WAKE_AND_POST);
}

static int show_aod(struct gui_message *message)
{
    (void)message;
    if (!can_handle() || AOD_RUNNING()) return 0;
    struct aod_description *desc = AOD_CURRENT();
    if (!desc)
    {
        struct aod_node *node = AOD_LOOKUP("analog");
        if (!node || !node->desc) return 0;
        AOD_SELECT(node->desc);
    }
    AOD_START();
    if (AOD_RUNNING())
    {
        /* Match the native AOD redraw path: suspend LVGL, keep the panel on. */
        SET_SLEEP_TYPE(AOD_SLEEP);
        LOG("AOD key: single -> native AOD\n");
    }
    return 0;
}

static int show_watch_face(struct gui_message *message)
{
    (void)message;
    if (!can_handle()) return 0;
    const char *face = watch_face();
    if (face)
    {
        HOST(0x121ed948, run_app)(face);
        LOG("AOD key: double -> watch face\n");
    }
    return 0;
}

static int turn_display_off(struct gui_message *message)
{
    (void)message;
    if (!can_handle() || current_screen() != WATCH_FACE) return 0;
    /* Bypass the automatic AOD choice for an explicit request to go dark. */
    SET_SLEEP_TYPE(DEEP_SLEEP);
    LOG("AOD key: double -> black screen\n");
    HOST(0x121ee848, void (*)(uint8_t))(PM_ACTION_SLEEP);
    return 0;
}

static int forward_watch_face_click(struct gui_message *message)
{
    (void)message;
    if (can_handle() && current_screen() == WATCH_FACE)
    {
        /* Same buffered keypad dispatch as the original clicked path. */
        uint8_t code = HOST(0x122370a8, uint8_t (*)(uint32_t))(LOCK_PIN);
        volatile uint8_t *key = (volatile uint8_t *)0x6036ff28;
        key[0] = code;
        key[1] = 1;
    }
    return 0;
}

static void finish_single_click(void *parameter)
{
    struct lock_click *click = parameter;
    SCHED_LOCK();
    enum screen origin = click->origin;
    click->origin = OTHER;
    SCHED_UNLOCK();
    if (origin == OTHER) return;
    LOG("AOD key: single classified, origin=%u state=%u\n", origin, current_screen());
    if (can_handle())
    {
        if (origin == BLACK && current_screen() == BLACK) post(show_aod);
        else if (origin == WATCH_FACE && current_screen() == WATCH_FACE) post(forward_watch_face_click);
    }
    HOST(0x122ab8dc, void (*)(uint8_t))(PM_IDLE);
}

static struct system_timer *get_lock_timer(bool create)
{
    struct system_timer *timer = HOST(0x60030734, struct system_timer *(*)(const char *, uint8_t))
                                 (timer_name, TIMER_CLASS);
    if (timer || !create) return timer;
    struct lock_click *click = HOST(0x2001b4f2, void *(*)(size_t, size_t))(1, sizeof(*click));
    if (!click) return 0;
    uint32_t ticks = HOST(0x6002e1c4, uint32_t (*)(int32_t))(DOUBLE_CLICK_MS);
    timer = HOST(0x60033b6c, struct system_timer *(*)(const char *, void (*)(void *), void *,
                                                    uint32_t, uint8_t))
            (timer_name, finish_single_click, click, ticks, SOFT_RETENTION_TIMER);
    if (!timer) HOST(0x2001b074, void (*)(void *))(click);
    return timer;
}

static long on_lock_key(uint8_t action, long original)
{
    enum screen now = current_screen();
    struct system_timer *timer = get_lock_timer(action == CLICKED && now != OTHER);
    if (!timer) return original;
    struct lock_click *click = timer->parameter;
    SCHED_LOCK();
    enum screen first = click->origin;
    if (first != OTHER && (action == CLICKED || action == LONG_PRESSED))
    {
        click->origin = OTHER;
        HOST(0x60033874, int (*)(void *))(timer);
        SCHED_UNLOCK();
        if (action == CLICKED)
        {
            LOG("AOD key: double classified, origin=%u state=%u\n", first, now);
            if (first == BLACK || first == ALWAYS_ON) post(show_watch_face);
            else if (now == WATCH_FACE) post(turn_display_off);
        }
        HOST(0x122ab8dc, void (*)(uint8_t))(PM_IDLE);
        return action == CLICKED ? 1 : original;
    }
    if (action == CLICKED && now != OTHER)
    {
        HOST(0x122ab870, void (*)(uint8_t))(PM_IDLE);
        click->origin = now;
        if (HOST(0x60033a28, int (*)(void *))(timer) == 0)
        {
            SCHED_UNLOCK();
            LOG("AOD key: first click, state=%u\n", now);
            return 1;
        }
        click->origin = OTHER;
        HOST(0x122ab8dc, void (*)(uint8_t))(PM_IDLE);
    }
    SCHED_UNLOCK();
    /* Do not let the first raw press/release wake AOD before click classification. */
    if (action < LONG_PRESSED && (now == BLACK || now == ALWAYS_ON))
        return 1;
    return original;
}

long __attribute__((used, noinline)) shortcut_handle(uint8_t action, uint32_t pin)
{
    long original = ORIGINAL_EVENT(action);
    if (original == 1 || !can_handle())
        return original;
    if (pin == LOCK_PIN)
        return on_lock_key(action, original);
    if (pin != FUNCTION_PIN || action != CLICKED)
        return original;

    bool sleeping = !GUI_ACTIVE() || AOD_RUNNING();
    const char *clock = watch_face();
    if (!sleeping && (!clock || !HOST(0x121edbe0, active_app)((char *)clock)))
        return original;
    if (HOST(0x1225e93a, int (*)(const char *, int))(descriptor, 0) != 0)
        return original;

    /* The system queue wakes the GUI and dispatches this callback after resume. */
    const char *log = sleeping ? "HQ: AI shortcut from sleep\n" : "HQ: AI shortcut from watch face\n";
    if (post(open_assistant) != 0)
        return original;
    LOG(log);
    return 1;
}

__attribute__((naked, used, section(".text.shortcut"))) void button_event(void)
{
    __asm__ volatile("mov r0, r4\n"
                     "mov r1, r6\n"
                     "b.w shortcut_handle");
}
