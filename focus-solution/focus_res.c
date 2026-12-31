struct language {
    const char *locale;
    const char *const *translations;
};

static const char *const english[] = {"Focus"};
static const char *const chinese[] = {"番茄待办"};
static const struct language en = {"en_US", english};
static const struct language zh = {"zh_CN", chinese};
__attribute__((visibility("default")))
const struct language *const lv_i18n_lang_pack[] = {&en, &zh, 0};
