#ifndef HONGQI_VOICE_H
#define HONGQI_VOICE_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

typedef void (*hq_action_t)(uint8_t action, uint16_t value, const char *text, char *result, size_t size);
void voice_start(lv_obj_t *speaker, lv_obj_t *caption, lv_obj_t *button, hq_action_t action);
void voice_stop(void);
void voice_tick(void);
bool voice_begin(void);
void voice_end(void);
void voice_toggle(void);
void voice_notice(const char *message);
bool voice_is_speaking(void);

#endif
