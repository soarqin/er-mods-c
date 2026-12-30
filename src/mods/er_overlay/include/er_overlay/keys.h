#pragma once
#include <windows.h>
#include <string.h>
#include <ctype.h>

static inline char *er_overlay_trim_key_(char *s) {
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    return s;
}

#define ER_KEY_IS(a, b) (!_stricmp(a, b))
static inline unsigned er_overlay_chord(const char *name) {
    char buffer[128];
    if (!name || strlen(name) >= sizeof buffer) return 0;
    strcpy(buffer, name);
    char *v = er_overlay_trim_key_(buffer);
    if (!*v) return 0;

    static const struct {
        const char *name;
        unsigned vk;
    } keys[] = {
        {"LWIN", VK_LWIN},
        {"RWIN", VK_RWIN},
        {"LALT", VK_LMENU},
        {"RALT", VK_RMENU},
        {"LCTRL", VK_LCONTROL},
        {"LCONTROL", VK_LCONTROL},
        {"RCTRL", VK_RCONTROL},
        {"RCONTROL", VK_RCONTROL},
        {"LSHIFT", VK_LSHIFT},
        {"RSHIFT", VK_RSHIFT},
        {"LBUTTON", VK_LBUTTON},
        {"LMB", VK_LBUTTON},
        {"RBUTTON", VK_RBUTTON},
        {"RMB", VK_RBUTTON},
        {"CANCEL", VK_CANCEL},
        {"MBUTTON", VK_MBUTTON},
        {"MMB", VK_MBUTTON},
        {"XBUTTON1", VK_XBUTTON1},
        {"XBUTTON2", VK_XBUTTON2},
        {"BACK", VK_BACK},
        {"BACKSPACE", VK_BACK},
        {"TAB", VK_TAB},
        {"CLEAR", VK_CLEAR},
        {"RETURN", VK_RETURN},
        {"ENTER", VK_RETURN},
        {"PAUSE", VK_PAUSE},
        {"CAPITAL", VK_CAPITAL},
        {"CAPSLOCK", VK_CAPITAL},
        {"KANA", VK_KANA},
        {"HANGUL", VK_HANGUL},
        {"JUNJA", VK_JUNJA},
        {"FINAL", VK_FINAL},
        {"HANJA", VK_HANJA},
        {"KANJI", VK_KANJI},
        {"ESCAPE", VK_ESCAPE},
        {"ESC", VK_ESCAPE},
        {"CONVERT", VK_CONVERT},
        {"NONCONVERT", VK_NONCONVERT},
        {"ACCEPT", VK_ACCEPT},
        {"MODECHANGE", VK_MODECHANGE},
        {"SPACE", VK_SPACE},
        {"PAGEUP", VK_PRIOR},
        {"PRIOR", VK_PRIOR},
        {"PAGEDOWN", VK_NEXT},
        {"NEXT", VK_NEXT},
        {"END", VK_END},
        {"HOME", VK_HOME},
        {"LEFT", VK_LEFT},
        {"UP", VK_UP},
        {"RIGHT", VK_RIGHT},
        {"DOWN", VK_DOWN},
        {"SELECT", VK_SELECT},
        {"PRINT", VK_SNAPSHOT},
        {"PRINTSCREEN", VK_SNAPSHOT},
        {"SNAPSHOT", VK_SNAPSHOT},
        {"EXECUTE", VK_EXECUTE},
        {"INSERT", VK_INSERT},
        {"INS", VK_INSERT},
        {"DELETE", VK_DELETE},
        {"DEL", VK_DELETE},
        {"HELP", VK_HELP},
        {"APPS", VK_APPS},
        {"SLEEP", VK_SLEEP},
        {"NUMPAD0", VK_NUMPAD0},
        {"NUMPAD1", VK_NUMPAD1},
        {"NUMPAD2", VK_NUMPAD2},
        {"NUMPAD3", VK_NUMPAD3},
        {"NUMPAD4", VK_NUMPAD4},
        {"NUMPAD5", VK_NUMPAD5},
        {"NUMPAD6", VK_NUMPAD6},
        {"NUMPAD7", VK_NUMPAD7},
        {"NUMPAD8", VK_NUMPAD8},
        {"NUMPAD9", VK_NUMPAD9},
        {"NUM0", VK_NUMPAD0},
        {"NUM1", VK_NUMPAD1},
        {"NUM2", VK_NUMPAD2},
        {"NUM3", VK_NUMPAD3},
        {"NUM4", VK_NUMPAD4},
        {"NUM5", VK_NUMPAD5},
        {"NUM6", VK_NUMPAD6},
        {"NUM7", VK_NUMPAD7},
        {"NUM8", VK_NUMPAD8},
        {"NUM9", VK_NUMPAD9},
        {"MULTIPLY", VK_MULTIPLY},
        {"ADD", VK_ADD},
        {"SEPARATOR", VK_SEPARATOR},
        {"SUBTRACT", VK_SUBTRACT},
        {"MINUS", VK_SUBTRACT},
        {"DECIMAL", VK_DECIMAL},
        {"DIVIDE", VK_DIVIDE},
        {"F1", VK_F1},
        {"F2", VK_F2},
        {"F3", VK_F3},
        {"F4", VK_F4},
        {"F5", VK_F5},
        {"F6", VK_F6},
        {"F7", VK_F7},
        {"F8", VK_F8},
        {"F9", VK_F9},
        {"F10", VK_F10},
        {"F11", VK_F11},
        {"F12", VK_F12},
        {"F13", VK_F13},
        {"F14", VK_F14},
        {"F15", VK_F15},
        {"F16", VK_F16},
        {"F17", VK_F17},
        {"F18", VK_F18},
        {"F19", VK_F19},
        {"F20", VK_F20},
        {"F21", VK_F21},
        {"F22", VK_F22},
        {"F23", VK_F23},
        {"F24", VK_F24},
        {"NUMLOCK", VK_NUMLOCK},
        {"SCROLL", VK_SCROLL},
        {"LMENU", VK_LMENU},
        {"RMENU", VK_RMENU},
        {"BROWSER_BACK", VK_BROWSER_BACK},
        {"BROWSER_FORWARD", VK_BROWSER_FORWARD},
        {"BROWSER_REFRESH", VK_BROWSER_REFRESH},
        {"BROWSER_STOP", VK_BROWSER_STOP},
        {"BROWSER_SEARCH", VK_BROWSER_SEARCH},
        {"BROWSER_FAVORITES", VK_BROWSER_FAVORITES},
        {"BROWSER_HOME", VK_BROWSER_HOME},
        {"VOLUME_MUTE", VK_VOLUME_MUTE},
        {"VOLUME_DOWN", VK_VOLUME_DOWN},
        {"VOLUME_UP", VK_VOLUME_UP},
        {"MEDIA_NEXT_TRACK", VK_MEDIA_NEXT_TRACK},
        {"MEDIA_PREV_TRACK", VK_MEDIA_PREV_TRACK},
        {"MEDIA_STOP", VK_MEDIA_STOP},
        {"MEDIA_PLAY_PAUSE", VK_MEDIA_PLAY_PAUSE},
        {"LAUNCH_MAIL", VK_LAUNCH_MAIL},
        {"LAUNCH_MEDIA_SELECT", VK_LAUNCH_MEDIA_SELECT},
        {"LAUNCH_APP1", VK_LAUNCH_APP1},
        {"LAUNCH_APP2", VK_LAUNCH_APP2},
        {"=", VK_OEM_PLUS},
        {"+", VK_OEM_PLUS},
        {",", VK_OEM_COMMA},
        {"-", VK_OEM_MINUS},
        {".", VK_OEM_PERIOD},
        {";", VK_OEM_1},
        {"/", VK_OEM_2},
        {"~", VK_OEM_3},
        {"`", VK_OEM_3},
        {"[", VK_OEM_4},
        {"\\", VK_OEM_5},
        {"]", VK_OEM_6},
        {"'", VK_OEM_7},
        {"OEM_1", VK_OEM_1},
        {"OEM_PLUS", VK_OEM_PLUS},
        {"OEM_COMMA", VK_OEM_COMMA},
        {"OEM_MINUS", VK_OEM_MINUS},
        {"OEM_PERIOD", VK_OEM_PERIOD},
        {"OEM_2", VK_OEM_2},
        {"OEM_3", VK_OEM_3},
        {"OEM_4", VK_OEM_4},
        {"OEM_5", VK_OEM_5},
        {"OEM_6", VK_OEM_6},
        {"OEM_7", VK_OEM_7},
        {"OEM_8", VK_OEM_8},
        {"PROCESSKEY", VK_PROCESSKEY},
        {"PACKET", VK_PACKET},
        {"ATTN", VK_ATTN},
        {"CRSEL", VK_CRSEL},
        {"EXSEL", VK_EXSEL},
        {"EREOF", VK_EREOF},
        {"PLAY", VK_PLAY},
        {"ZOOM", VK_ZOOM},
        {"PA1", VK_PA1},
        {"OEM_CLEAR", VK_OEM_CLEAR},
    };
    unsigned mods = 0;
    char *plus;
    while (v[0] && v[1] && (plus = strchr(v, '+'))) {
        *plus = 0;
        v = er_overlay_trim_key_(v);
        if (ER_KEY_IS(v, "CTRL") || ER_KEY_IS(v, "CONTROL"))
            mods |= MOD_CONTROL;
        else if (ER_KEY_IS(v, "ALT"))
            mods |= MOD_ALT;
        else if (ER_KEY_IS(v, "SHIFT"))
            mods |= MOD_SHIFT;
        else if (ER_KEY_IS(v, "WIN"))
            mods |= MOD_WIN;
        else
            return 0;
        v = er_overlay_trim_key_(plus + 1);
    }
    if (ER_KEY_IS(v, "CTRL") || ER_KEY_IS(v, "CONTROL")) return (mods | MOD_CONTROL) << 8;
    if (ER_KEY_IS(v, "ALT")) return (mods | MOD_ALT) << 8;
    if (ER_KEY_IS(v, "WIN")) return (mods | MOD_WIN) << 8;
    if (ER_KEY_IS(v, "SHIFT")) return (mods | MOD_SHIFT) << 8;
    if (*v && !v[1] && isalnum((unsigned char)*v)) return (mods << 8) | (unsigned)toupper((unsigned char)*v);
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (ER_KEY_IS(v, keys[i].name)) return (mods << 8) | keys[i].vk;
    return 0;
}
#undef ER_KEY_IS
