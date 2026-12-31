#ifndef HQ_PHONE_H
#define HQ_PHONE_H

#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

#define PHONE_APP "phonecall"

enum { PHONE_OPEN = 23, PHONE_DIAL, PHONE_ANSWER, PHONE_HANGUP, PHONE_STATUS };

void phone_action(lv_obj_t *page, uint8_t action, const char *target, char *result, size_t size);
void phone_tick(void);
void phone_close(void);

#endif
