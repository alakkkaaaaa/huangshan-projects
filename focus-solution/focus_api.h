#ifndef FOCUS_API_H
#define FOCUS_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FOCUS_APP "focus"
#define FOCUS_DIRECTORY "/dynamic_app/app/installer/"
#define FOCUS_RESULT_SIZE 224
#define FOCUS_TASK_CAPACITY 8
#define FOCUS_TITLE_SIZE 64
#define FOCUS_MAX_SECONDS (90u * 60u)

/* Keep command numbers stable for the Hongqi serial bridge. */
enum focus_command {
    FOCUS_START = 8, FOCUS_STATUS, FOCUS_PAUSE, FOCUS_RESUME, FOCUS_CANCEL,
    FOCUS_OPEN, FOCUS_ADD_TASK, FOCUS_LIST_TASKS, FOCUS_COMPLETE_TASK, FOCUS_DELETE_TASK,
    FOCUS_BREAK, FOCUS_OPEN_TASKS, FOCUS_TOGGLE_TASK, FOCUS_CLEAR_DONE, FOCUS_ACKNOWLEDGE
};

enum focus_phase { FOCUS_IDLE, FOCUS_WORK, FOCUS_REST, FOCUS_WORK_DONE, FOCUS_REST_DONE };

struct focus_task {
    char title[FOCUS_TITLE_SIZE];
    uint8_t done;
};

struct focus_view {
    unsigned seconds;
    unsigned duration;
    uint8_t phase;
    uint8_t paused;
    uint8_t task_count;
    uint8_t show_tasks;
    struct focus_task tasks[FOCUS_TASK_CAPACITY];
};

typedef bool (*focus_api)(unsigned command, unsigned value, const char *title,
                          struct focus_view *view, char *result, size_t size);

/* All callers run on the Solution GUI thread. Keep the service loaded for
 * this boot so its RTC callback remains valid after either UI closes. */
extern void *dlmodule_find(const char *name);
extern void *dlopen(const char *path, int flags);
extern void *dlsym(void *module, const char *name);
extern int rt_snprintf(char *buffer, size_t size, const char *format, ...);

static inline focus_api focus_connect(void)
{
    void *module = dlmodule_find("focus_core");
    if (!module) module = dlopen(FOCUS_DIRECTORY "focus_core.so", 1);
    return module ? (focus_api)dlsym(module, "focus_service_v1") : NULL;
}

#endif
