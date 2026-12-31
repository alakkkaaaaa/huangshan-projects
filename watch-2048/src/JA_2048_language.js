import { get_current_locale } from 'lv';

// The firmware also reads these arrays as text when populating the menu.
// Preserve the line-oriented layout used by its shipped JA_app examples.
export var lang_name = [
"English_US",
"English_GB",
"简体中文",
"繁體中文",
"русский",
"Deutsch",
"Italiano",
"Français",
"Polski",
"Português",
"Idioma español",
];

export var lang_dic = {
"key_qjs_name":[
"2048",
"2048",
"2048",
"2048",
"2048",
"2048",
"2048",
"2048",
"2048",
"2048",
"2048",
],
};

export function app_get_str(key, fallback) {
    var index = lang_name.indexOf(get_current_locale());
    if (index < 0) index = 0;
    return lang_dic[key] ? lang_dic[key][index] : fallback;
}
