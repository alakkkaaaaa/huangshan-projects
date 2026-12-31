#include <string.h>

#include "focus_api.h"

struct gui_message;
struct rtc_alarm;
struct rtc_calendar {
    int second, minute, hour, day, month, year, weekday, year_day, dst;
};
struct rtc_setup {
    uint32_t flags;
    struct rtc_calendar calendar;
};
typedef void (*rtc_callback)(struct rtc_alarm *, int64_t);
typedef int (*gui_callback)(struct gui_message *);

/* These three routines are present but not exported in Solution v2.4.0.34.
 * build.ps1 checks their addresses against the reference firmware map. */
#define HOST(address, type) ((type)(uintptr_t)((address) | 1u))
#define RTC_CREATE HOST(0x122ac4ec, struct rtc_alarm *(*)(rtc_callback, struct rtc_setup *))
#define RTC_START HOST(0x122ac398, int (*)(struct rtc_alarm *))
#define UTC_CALENDAR HOST(0x12353d94, struct rtc_calendar *(*)(const int64_t *, struct rtc_calendar *))

extern int64_t time(int64_t *);
extern int rt_alarm_delete(struct rtc_alarm *);
extern long send_msg_to_gui_thread(void *, uint32_t, gui_callback, uint32_t, uint8_t);
extern void app_motor_control(bool on, int16_t milliseconds);
extern int gui_app_run(const char *);
extern bool gui_app_is_active(const char *);
extern int rt_kprintf(const char *, ...);
extern size_t app_nvm_read(const char *, void *, size_t);
extern int app_nvm_write(const char *, const void *, size_t);
extern uint32_t rt_tick_get(void);
extern uint32_t rt_tick_from_millisecond(int32_t);
extern void *rt_timer_create(const char *, void (*)(void *), void *, uint32_t, uint8_t);
extern int rt_timer_control(void *, int, void *);
extern int rt_timer_start(void *);
extern int rt_timer_stop(void *);
extern void *rt_sem_create(const char *, uint32_t, uint8_t);
extern int rt_sem_delete(void *);
extern int rt_sem_take(void *, int32_t);
extern int rt_sem_release(void *);
extern void *rt_thread_create(const char *, void (*)(void *), void *, uint32_t, uint8_t, uint32_t);
extern int rt_thread_startup(void *);
extern int rt_thread_delete(void *);

enum { DEFAULT_WORK = 25 * 60, DEFAULT_REST = 5 * 60, STORAGE_VERSION = 1,
       TIMER_RETENTION = 8, TIMER_SET_TIME = 0 };
static const char storage_key[] = "focus_v1";

struct focus_store {
    uint32_t version;
    uint32_t deadline;
    uint16_t duration, paused_seconds;
    uint8_t phase, task_count;
    struct focus_task tasks[FOCUS_TASK_CAPACITY];
};

static struct focus_store store = {.version = STORAGE_VERSION};
static struct rtc_alarm *alarm;
static void *interval_timer, *interval_event;
static uint32_t tick_deadline, ticks_per_second;
static bool using_ticks;
static bool initialized, show_tasks;

static uint32_t now_seconds(void)
{
    int64_t value = time(NULL);
    return value >= 946684800 && value < UINT32_MAX - FOCUS_MAX_SECONDS ? (uint32_t)value : 0;
}

static unsigned remaining(uint32_t now)
{
    if (!store.deadline) return store.paused_seconds;
    if (using_ticks)
    {
        int32_t ticks = (int32_t)(tick_deadline - rt_tick_get());
        return ticks > 0 ? ((uint32_t)ticks + ticks_per_second - 1) / ticks_per_second : 0;
    }
    return now && now < store.deadline ? store.deadline - now : 0;
}

static bool running_phase(void)
{
    return store.phase == FOCUS_WORK || store.phase == FOCUS_REST;
}

static bool save(const struct focus_store *updated)
{
    if (app_nvm_write(storage_key, updated, sizeof(*updated)) != 0) return false;
    memcpy(&store, updated, sizeof(store));
    return true;
}

static void disarm_rtc(void)
{
    if (!alarm) return;
    rt_alarm_delete(alarm);
    alarm = NULL;
}

static bool finish(uint32_t now, bool notify)
{
    if (!store.deadline || (now < store.deadline && (!using_ticks || remaining(now)))) return false;
    struct focus_store updated;
    memcpy(&updated, &store, sizeof(updated));
    updated.phase = store.phase == FOCUS_WORK ? FOCUS_WORK_DONE : FOCUS_REST_DONE;
    updated.deadline = 0;
    if (!save(&updated))
    {
        /* Keep this session usable even if flash is temporarily unavailable. */
        memcpy(&store, &updated, sizeof(store));
        rt_kprintf("Focus: could not save completed timer\n");
    }
    if (using_ticks) rt_timer_stop(interval_timer);
    using_ticks = false;
    disarm_rtc();
    show_tasks = false;
    rt_kprintf("Focus: %s finished, now %u\n", store.phase == FOCUS_WORK_DONE ? "work" : "break", now);
    if (notify)
    {
        app_motor_control(true, 900);
        if (!gui_app_is_active(FOCUS_APP)) gui_app_run(FOCUS_APP);
    }
    return true;
}

static int on_alarm_in_gui(struct gui_message *message)
{
    (void)message;
    finish(now_seconds(), true);
    return 0;
}

static void post_alarm(void)
{
    uint8_t payload = 0;
    send_msg_to_gui_thread(&payload, sizeof(payload), on_alarm_in_gui, 0, 0);
}

static void on_rtc_alarm(struct rtc_alarm *trigger, int64_t timestamp)
{
    (void)trigger;
    (void)timestamp;
    /* Dispatch in the GUI thread after screen wake, outside the RTC lock. */
    post_alarm();
}

static void interval_elapsed(void *event)
{
    /* Hard timer callback runs in interrupt context. */
    rt_sem_release(event);
}

static void interval_worker(void *event)
{
    while (rt_sem_take(event, -1) == 0) post_alarm();
}

static bool begin_interval(unsigned seconds)
{
    if (!interval_event)
    {
        interval_event = rt_sem_create("focusevt", 0, 0);
        if (!interval_event) return false;
        void *worker = rt_thread_create("focuswrk", interval_worker, interval_event, 2048, 21, 10);
        if (!worker)
        {
            rt_sem_delete(interval_event);
            interval_event = NULL;
            return false;
        }
        if (rt_thread_startup(worker) != 0)
        {
            rt_thread_delete(worker);
            rt_sem_delete(interval_event);
            interval_event = NULL;
            return false;
        }
    }
    if (!interval_timer)
        interval_timer = rt_timer_create("focustmr", interval_elapsed, interval_event, 1, TIMER_RETENTION);
    if (!interval_timer) return false;
    ticks_per_second = rt_tick_from_millisecond(1000);
    uint32_t ticks = ticks_per_second * seconds;
    tick_deadline = rt_tick_get() + ticks;
    using_ticks = rt_timer_control(interval_timer, TIMER_SET_TIME, &ticks) == 0 &&
                  rt_timer_start(interval_timer) == 0;
    return using_ticks;
}

static void stop_interval(void)
{
    if (using_ticks) rt_timer_stop(interval_timer);
    using_ticks = false;
}

static struct rtc_alarm *arm_rtc(uint32_t deadline)
{
    int64_t timestamp = deadline;
    struct rtc_setup setup = {0};
    if (!UTC_CALENDAR(&timestamp, &setup.calendar)) return NULL;
    struct rtc_alarm *next = RTC_CREATE(on_rtc_alarm, &setup);
    if (!next) return NULL;
    if (RTC_START(next) != 0)
    {
        rt_alarm_delete(next);
        return NULL;
    }
    return next;
}

static void initialize(uint32_t now)
{
    if (initialized) return;
    initialized = true;
    struct focus_store saved;
    if (app_nvm_read(storage_key, &saved, sizeof(saved)) != sizeof(saved) ||
        saved.version != STORAGE_VERSION || saved.phase > FOCUS_REST_DONE ||
        saved.task_count > FOCUS_TASK_CAPACITY || saved.duration > FOCUS_MAX_SECONDS ||
        saved.paused_seconds > saved.duration)
        return;
    for (unsigned i = 0; i < saved.task_count; ++i)
        saved.tasks[i].title[FOCUS_TITLE_SIZE - 1] = 0;
    memcpy(&store, &saved, sizeof(store));
    if (finish(now, false) || !store.deadline) return;
    unsigned left = remaining(now);
    if (now && left && left <= store.duration)
    {
        alarm = arm_rtc(store.deadline);
        if (begin_interval(left) || alarm) return;
    }
    /* The RTC can return to 2000 on reboot. Keep a recoverable duration. */
    saved.paused_seconds = left && left <= saved.duration ? left : saved.duration;
    saved.deadline = 0;
    if (!save(&saved)) memcpy(&store, &saved, sizeof(store));
}

static const char *update_timer(unsigned command, unsigned value, uint32_t now)
{
    struct focus_store next;
    memcpy(&next, &store, sizeof(next));
    const char *message;
    unsigned seconds = 0;
    switch (command)
    {
    case FOCUS_START:
    case FOCUS_BREAK:
        if (running_phase()) return "有一轮计时尚未结束，请先结束它。";
        if (!value) value = command == FOCUS_START ? DEFAULT_WORK : DEFAULT_REST;
        if (value < 3 || value > FOCUS_MAX_SECONDS) return "请设定不超过 90 分钟的有效时长。";
        if (!now) return "读取手表时钟失败。";
        next.duration = value;
        next.paused_seconds = 0;
        next.deadline = now + value;
        next.phase = command == FOCUS_START ? FOCUS_WORK : FOCUS_REST;
        seconds = value;
        message = command == FOCUS_START ? "专注已开始。" : "休息已开始。";
        break;
    case FOCUS_PAUSE:
        if (!store.deadline) return "当前没有正在进行的计时。";
        next.paused_seconds = remaining(now);
        if (!next.paused_seconds) return "当前没有正在进行的计时。";
        next.deadline = 0;
        message = "已暂停番茄钟。";
        break;
    case FOCUS_RESUME:
        if (!store.paused_seconds) return "当前没有暂停的番茄钟。";
        if (!now) return "读取手表时钟失败。";
        next.deadline = now + store.paused_seconds;
        seconds = store.paused_seconds;
        next.paused_seconds = 0;
        message = "已继续番茄钟。";
        break;
    default:
        if (store.phase == FOCUS_IDLE) return "当前没有番茄钟。";
        next.deadline = 0;
        next.paused_seconds = 0;
        next.phase = FOCUS_IDLE;
        message = "已结束番茄钟。";
        break;
    }

    struct rtc_alarm *next_alarm = NULL;
    if (seconds)
    {
        next_alarm = arm_rtc(next.deadline);
        if (!begin_interval(seconds) && !next_alarm) return "无法启动手表提醒。";
    }
    if (!save(&next))
    {
        if (next_alarm) rt_alarm_delete(next_alarm);
        if (seconds) stop_interval();
        return "保存失败，请重试。";
    }
    if (!seconds) stop_interval();
    disarm_rtc();
    alarm = next_alarm;
    if (next.deadline)
        rt_kprintf("Focus: armed %u seconds, tick deadline %u, RTC deadline %u\n",
                   seconds, using_ticks ? tick_deadline : 0, next.deadline);
    return message;
}

static unsigned task_index(unsigned value, const char *title)
{
    if (title && *title)
        for (unsigned i = 0; i < store.task_count; ++i)
            if (strcmp(store.tasks[i].title, title) == 0) return i;
    if (value && value <= store.task_count) return value - 1;
    return store.task_count;
}

static bool valid_title(const char *title)
{
    if (!title) return false;
    size_t size = strlen(title);
    if (!size || size >= FOCUS_TITLE_SIZE) return false;
    for (size_t i = 0; i < size; ++i)
        if ((unsigned char)title[i] > ' ' && title[i] != 127) return true;
    return false;
}

static const char *update_tasks(unsigned command, unsigned value, const char *title)
{
    struct focus_store next;
    memcpy(&next, &store, sizeof(next));
    unsigned index = task_index(value, title);
    const char *message;
    switch (command)
    {
    case FOCUS_ADD_TASK:
        if (!valid_title(title)) return "请用一个简短的待办名称（最多 21 个汉字）。";
        if (index < next.task_count) return "已有同名待办。";
        if (next.task_count == FOCUS_TASK_CAPACITY) return "待办已满，请先清理一项。";
        index = next.task_count++;
        memset(&next.tasks[index], 0, sizeof(next.tasks[index]));
        memcpy(next.tasks[index].title, title, strlen(title));
        message = "已添加待办。";
        break;
    case FOCUS_COMPLETE_TASK:
    case FOCUS_TOGGLE_TASK:
        if (index == next.task_count) return "未找到这条待办。";
        if (command == FOCUS_COMPLETE_TASK && next.tasks[index].done) return "这条待办已完成。";
        next.tasks[index].done = !next.tasks[index].done;
        message = next.tasks[index].done ? "已标为完成。" : "已恢复为待办。";
        break;
    case FOCUS_DELETE_TASK:
        if (index == next.task_count) return "未找到这条待办。";
        for (unsigned i = index + 1; i < next.task_count; ++i)
            memcpy(&next.tasks[i - 1], &next.tasks[i], sizeof(next.tasks[i]));
        --next.task_count;
        memset(&next.tasks[next.task_count], 0, sizeof(next.tasks[0]));
        message = "已删除待办。";
        break;
    default:
        next.task_count = 0;
        for (unsigned i = 0; i < store.task_count; ++i)
            if (!store.tasks[i].done)
                memcpy(&next.tasks[next.task_count++], &store.tasks[i], sizeof(next.tasks[0]));
        if (next.task_count == store.task_count) return "没有已完成的待办。";
        memset(next.tasks + next.task_count, 0, (FOCUS_TASK_CAPACITY - next.task_count) * sizeof(next.tasks[0]));
        message = "已清除完成项。";
        break;
    }
    return save(&next) ? message : "保存失败，请重试。";
}

static void list_tasks(char *result, size_t size)
{
    unsigned pending = 0;
    for (unsigned i = 0; i < store.task_count; ++i)
        if (!store.tasks[i].done) ++pending;
    if (!pending)
    {
        rt_snprintf(result, size, "没有未完成的待办。");
        return;
    }
    rt_snprintf(result, size, "还有 %u 项。", pending);
    if (size < FOCUS_RESULT_SIZE) return;
    unsigned listed = 0;
    for (unsigned i = 0; i < store.task_count && listed < 3; ++i)
    {
        if (store.tasks[i].done) continue;
        const char *title = store.tasks[i].title;
        size_t cut = strlen(title);
        if (cut > 39)
        {
            cut = 39;
            while (((unsigned char)title[cut] & 0xc0) == 0x80) --cut;
        }
        char name[40] = {0};
        memcpy(name, title, cut);
        size_t offset = strlen(result);
        rt_snprintf(result + offset, size - offset, "第%u项：%s%s。", i + 1, name, title[cut] ? "…" : "");
        ++listed;
    }
    if (listed < pending)
    {
        size_t offset = strlen(result);
        rt_snprintf(result + offset, size - offset, "其余可在待办里查看。");
    }
}

__attribute__((visibility("default")))
bool focus_service_v1(unsigned command, unsigned value, const char *title,
                      struct focus_view *view, char *result, size_t size)
{
    uint32_t now = now_seconds();
    initialize(now);
    finish(now, true);
    const char *message = "";
    switch (command)
    {
    case 0:
        break;
    case FOCUS_START: case FOCUS_PAUSE: case FOCUS_RESUME: case FOCUS_CANCEL: case FOCUS_BREAK:
    case FOCUS_ACKNOWLEDGE:
        message = update_timer(command, value, now);
        break;
    case FOCUS_ADD_TASK: case FOCUS_COMPLETE_TASK: case FOCUS_DELETE_TASK:
    case FOCUS_TOGGLE_TASK: case FOCUS_CLEAR_DONE:
        message = update_tasks(command, value, title);
        break;
    case FOCUS_OPEN: case FOCUS_OPEN_TASKS:
        show_tasks = command == FOCUS_OPEN_TASKS;
        break;
    case FOCUS_STATUS:
        if (running_phase() && result && size)
        {
            unsigned seconds = remaining(now);
            rt_snprintf(result, size, "%s%s剩 %u 分 %u 秒。",
                        store.phase == FOCUS_WORK ? "专注" : "休息",
                        store.paused_seconds ? "已暂停，还" : "还", seconds / 60, seconds % 60);
            result = NULL;
        }
        else if (store.phase == FOCUS_WORK_DONE) message = "专注已结束，可以开始休息。";
        else if (store.phase == FOCUS_REST_DONE) message = "休息已结束。";
        else message = "当前没有番茄钟。";
        break;
    case FOCUS_LIST_TASKS:
        if (result && size) list_tasks(result, size);
        result = NULL;
        break;
    default:
        return false;
    }
    if (result && size) rt_snprintf(result, size, "%s", message);
    if (view)
    {
        view->seconds = remaining(now);
        view->duration = store.duration;
        view->phase = store.phase;
        view->paused = store.paused_seconds != 0;
        view->task_count = store.task_count;
        view->show_tasks = show_tasks;
        memcpy(view->tasks, store.tasks, sizeof(view->tasks));
    }
    return true;
}
