#include <stdint.h>

/* Matches the resource ABI of the original Solution dynamic apps. */
struct language {
    const char *locale;
    const char *const *translations;
};

static const char *const names[] = {"小D"};
static const struct language en = {"en_US", names};
static const struct language zh = {"zh_CN", names};
const struct language *const lv_i18n_lang_pack[] = {&en, &zh, 0};
