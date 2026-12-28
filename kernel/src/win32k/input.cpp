// Keyboard and mouse state, and input that comes in from outside (host.cpp).
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../boot.hpp"
#include "../log.hpp"
#include "../nls.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "window.hpp"

namespace pn::win32k {

Input& input_state() { return shared_state<Input>(SLOT_INPUT); }

u32 key_modifiers() {
    const u8* k = input_state().keys;
    return key_modifiers(k) | (((k[0x5B] | k[0x5C]) & 0x80) ? 8 : 0);
}
u32 key_modifiers(const u8* k) {
    return ((k[0x10] & 0x80) ? 1 : 0) | ((k[0x11] & 0x80) ? 2 : 0) | ((k[0x12] & 0x80) ? 4 : 0);
}

void set_key(u8* keys, u8 vk, bool down) {
    auto set = [&](u8 k) {
        if (down && !(keys[k] & 0x80)) keys[k] ^= 1;
        keys[k] = static_cast<u8>((keys[k] & 1) | (down ? 0x80 : 0));
    };
    set(vk);
    if (vk == 0xA0 || vk == 0xA1) set(0x10);
    if (vk == 0xA2 || vk == 0xA3) set(0x11);
    if (vk == 0xA4 || vk == 0xA5) set(0x12);
    if (vk >= 0x10 && vk <= 0x12) {  // the key without its side is the left one; released, neither is down
        const u8 left = static_cast<u8>(0xA0 + (vk - 0x10) * 2);
        if (down ? !(keys[left + 1] & 0x80) : (keys[left] & 0x80) != 0) set(left);
        if (!down && (keys[left + 1] & 0x80)) set(static_cast<u8>(left + 1));
    }
}

void cursor_pos(i32& x, i32& y) {
    x = input_state().x;
    y = input_state().y;
}

void set_cursor_pos(i32 x, i32 y) {
    input_state().x = std::clamp(x, 0, screen_w() - 1);
    input_state().y = std::clamp(y, 0, screen_h() - 1);
}

Rect cursor_clip() {
    const Input& in = input_state();
    const Rect all{0, 0, screen_w(), screen_h()};
    if (!in.clip_tid) return all;
    const Rect r = intersect(in.clip, all);
    return r.empty() ? all : r;
}

void keep_in_clip(i32& x, i32& y) {
    const Rect r = cursor_clip();
    x = std::clamp(x, r.left, r.right - 1);
    y = std::clamp(y, r.top, r.bottom - 1);
}

u64 mouse_keys() {
    u32 b = input_state().buttons, m = key_modifiers();
    return (b & 3) | ((b & 4) ? 0x10 : 0) | ((m & 1) ? 4 : 0) | ((m & 2) ? 8 : 0);
}

// ---- keyboard layout: US ------------------------------------------------------------------

namespace {

// A US keyboard: the character of a virtual key, or 0.
u32 vk_char(u32 vk, bool shift, bool ctrl, bool caps) {
    if (ctrl && vk >= 'A' && vk <= 'Z') return vk - 'A' + 1;
    if (vk >= 'A' && vk <= 'Z') return (shift != caps) ? vk : vk + 32;
    static const char digits[] = ")!@#$%^&*(";
    if (vk >= '0' && vk <= '9') return shift ? static_cast<u32>(digits[vk - '0']) : vk;
    if (vk >= 0x60 && vk <= 0x69) return '0' + (vk - 0x60);  // numeric keypad
    switch (vk) {
    case 0x20: return ' ';
    case 0x0D: return '\r';
    case 0x08: return '\b';
    case 0x09: return '\t';
    case 0x1B: return 0x1B;
    case 0xBA: return shift ? ':' : ';';
    case 0xBB: return shift ? '+' : '=';
    case 0xBC: return shift ? '<' : ',';
    case 0xBD: return shift ? '_' : '-';
    case 0xBE: return shift ? '>' : '.';
    case 0xBF: return shift ? '?' : '/';
    case 0xC0: return shift ? '~' : '`';
    case 0xDB: return shift ? '{' : '[';
    case 0xDC: return shift ? '|' : '\\';
    case 0xDD: return shift ? '}' : ']';
    case 0xDE: return shift ? '"' : '\'';
    case 0x6A: return '*';
    case 0x6B: return '+';
    case 0x6D: return '-';
    case 0x6E: return '.';
    case 0x6F: return '/';
    }
    return 0;
}

// Where the keys are, as the keyboard numbers them: the key for each scan code, and for those that come after a byte E0.
// The keypad's digits have the scan codes of the keys that they are without Num Lock.
constexpr u8 kKeys[0x80] = {
    0,    0x1B, '1',  '2',  '3',  '4',  '5',  '6',  '7',  '8',  '9',  '0',  0xBD, 0xBB, 0x08, 0x09,  // 00
    'Q',  'W',  'E',  'R',  'T',  'Y',  'U',  'I',  'O',  'P',  0xDB, 0xDD, 0x0D, 0xA2, 'A',  'S',   // 10
    'D',  'F',  'G',  'H',  'J',  'K',  'L',  0xBA, 0xDE, 0xC0, 0xA0, 0xDC, 'Z',  'X',  'C',  'V',   // 20
    'B',  'N',  'M',  0xBC, 0xBE, 0xBF, 0xA1, 0x6A, 0xA4, 0x20, 0x14, 0x70, 0x71, 0x72, 0x73, 0x74,  // 30
    0x75, 0x76, 0x77, 0x78, 0x79, 0x90, 0x91, 0x24, 0x26, 0x21, 0x6D, 0x25, 0x0C, 0x27, 0x6B, 0x23,  // 40
    0x28, 0x22, 0x2D, 0x2E, 0x2C, 0,    0xE2, 0x7A, 0x7B, 0,    0,    0,    0,    0,    0,    0,     // 50
    0,    0,    0,    0,    0x7C, 0x7D, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0,     // 60
    0,    0,    0,    0,    0,    0,    0x87};
constexpr struct {
    u8 scan, vk;
} kExtended[] = {{0x1C, 0x0D}, {0x1D, 0xA3}, {0x35, 0x6F}, {0x37, 0x2C}, {0x38, 0xA5}, {0x47, 0x24}, {0x48, 0x26}, {0x49, 0x21}, {0x4B, 0x25},
                 {0x4D, 0x27}, {0x4F, 0x23}, {0x50, 0x28}, {0x51, 0x22}, {0x52, 0x2D}, {0x53, 0x2E}, {0x5B, 0x5B}, {0x5C, 0x5C}, {0x5D, 0x5D},
                 {0x10, 0xB1}, {0x19, 0xB0}, {0x20, 0xAD}, {0x22, 0xB3}, {0x24, 0xB2}, {0x2E, 0xAE}, {0x30, 0xAF}, {0x32, 0xAC}};

u32 vk_of_scan(u32 scan) {  // 0xE0nn for the second kind; Shift, Ctrl and Alt with their side
    if (scan >> 8 == 0xE0) {
        for (auto& e : kExtended)
            if (e.scan == (scan & 0xFF)) return e.vk;
        return 0;
    }
    return scan < 0x80 ? kKeys[scan] : 0;
}

u32 scan_of_vk(u32 vk) {
    if (vk >= 0x10 && vk <= 0x12) vk = 0xA0 + (vk - 0x10) * 2;
    if (vk >= 0x60 && vk <= 0x69) {
        static constexpr u8 pad[] = {0x52, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49};
        return pad[vk - 0x60];
    }
    if (vk == 0x6E) return 0x53;
    if (vk != 0x0D && vk)
        for (auto& e : kExtended)
            if (e.vk == vk) return 0xE000u | e.scan;
    for (u32 i = 1; vk && i < 0x80; ++i)
        if (kKeys[i] == vk) return i;
    return 0;
}

// What the keys are called that have no character of their own.
const char* key_name(u32 scan, bool extended) {
    if (extended) switch (scan) {
        case 0x1C: return "Num Enter";
        case 0x1D: return "Right Ctrl";
        case 0x35: return "Num /";
        case 0x37: return "Prnt Scrn";
        case 0x38: return "Right Alt";
        case 0x45: return "Num Lock";
        case 0x46: return "Break";
        case 0x47: return "Home";
        case 0x48: return "Up";
        case 0x49: return "Page Up";
        case 0x4B: return "Left";
        case 0x4D: return "Right";
        case 0x4F: return "End";
        case 0x50: return "Down";
        case 0x51: return "Page Down";
        case 0x52: return "Insert";
        case 0x53: return "Delete";
        case 0x5B: return "Left Windows";
        case 0x5C: return "Right Windows";
        case 0x5D: return "Application";
        default: return nullptr;
        }
    static constexpr const char* f[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10"};
    static constexpr const char* f13[] = {"F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23"};
    static constexpr const char* pad[] = {"Num 7", "Num 8", "Num 9", "Num -", "Num 4", "Num 5", "Num 6", "Num +", "Num 1", "Num 2", "Num 3", "Num 0", "Num Del"};
    if (scan >= 0x3B && scan <= 0x44) return f[scan - 0x3B];
    if (scan >= 0x64 && scan <= 0x6E) return f13[scan - 0x64];
    if (scan >= 0x47 && scan <= 0x53) return pad[scan - 0x47];
    switch (scan) {
    case 0x01: return "Esc";
    case 0x0E: return "Backspace";
    case 0x0F: return "Tab";
    case 0x1C: return "Enter";
    case 0x1D: return "Ctrl";
    case 0x2A: return "Shift";
    case 0x36: return "Right Shift";
    case 0x37: return "Num *";
    case 0x38: return "Alt";
    case 0x39: return "Space";
    case 0x3A: return "Caps Lock";
    case 0x45: return "Pause";
    case 0x46: return "Scroll Lock";
    case 0x54: return "Sys Req";
    case 0x57: return "F11";
    case 0x58: return "F12";
    case 0x76: return "F24";
    }
    return nullptr;
}

}  // namespace

// NtUserGetKeyState(vk) / NtUserGetAsyncKeyState(vk): SHORT, high bit down
NTSYS(NtUserGetKeyState) {
    u8 k = queue_of(w32(c).tid).keys[c.arg32(0) & 0xFF];
    return static_cast<u16>(((k & 0x80) ? 0xFF80 : 0) | (k & 1));
}

NTSYS(NtUserGetAsyncKeyState) {
    return (input_state().keys[c.arg32(0) & 0xFF] & 0x80) ? 0x8000 : 0;
}

// NtUserGetKeyboardState(u8[256])
NTSYS(NtUserGetKeyboardState) {
    std::memcpy(gp<void>(c.arg(0)), queue_of(w32(c).tid).keys, 256);
    return 1;
}

NTSYS(NtUserSetKeyboardState) {
    std::memcpy(queue_of(w32(c).tid).keys, gp<void>(c.arg(0)), 256);
    return 1;
}

// NtUserSetCursorPos(x, y)
NTSYS(NtUserSetCursorPos) {
    i32 x = static_cast<i32>(c.arg32(0)), y = static_cast<i32>(c.arg32(1));
    keep_in_clip(x, y);
    set_cursor_pos(x, y);
    input_state().warped = now_ms();
    return 1;
}

// NtUserGetKeyboardLayout(tid) -> HKL
NTSYS(NtUserGetKeyboardLayout) { return 0x04090409; }

// NtUserGetKeyboardLayoutName(UNICODE_STRING*)
NTSYS(NtUserGetKeyboardLayoutName) {
    u64 us = c.arg(0);
    if (!us || !*gp<u64>(us + 8) || gp<u16>(us)[1] < 18) return 0;
    std::memcpy(gp<void>(*gp<u64>(us + 8)), u"00000409", 18);
    *gp<u16>(us) = 16;
    return 1;
}

// NtUserGetKeyboardLayoutList(count, HKL*)
NTSYS(NtUserGetKeyboardLayoutList) {
    if (c.arg32(0) && c.arg(1)) *gp<u64>(c.arg(1)) = 0x04090409;
    return 1;
}

// NtUserMapVirtualKeyEx(code, type, ?, hkl): MAPVK_VK_TO_VSC 0, VSC_TO_VK 1, VK_TO_CHAR 2, VSC_TO_VK_EX 3, VK_TO_VSC_EX 4
NTSYS(NtUserMapVirtualKeyEx) {
    u32 code = c.arg32(0), type = c.arg32(1);
    switch (type) {
    case 0: return scan_of_vk(code) & 0xFF;
    case 1: {
        u32 vk = vk_of_scan(code);
        return vk >= 0xA0 && vk <= 0xA5 ? 0x10 + (vk - 0xA0) / 2 : vk;
    }
    case 2:  // the unshifted character, letters in upper case
        if (code >= 'A' && code <= 'Z') return code;
        if (code >= '0' && code <= '9') return code;
        return vk_char(code, false, false, false);
    case 3: return vk_of_scan(code);
    case 4: return scan_of_vk(code);
    }
    return 0;
}

// NtUserGetKeyNameText(lParam of a key's message, buffer, characters) -> its length. Bit 25: the side does not matter.
NTSYS(NtUserGetKeyNameText) {
    u32 lp = c.arg32(0), scan = lp >> 16 & 0xFF, room = c.arg32(2);
    bool extended = lp & 1u << 24;
    if (lp & 1u << 25) {
        if (scan == 0x36) scan = 0x2A, extended = false;
        if (scan == 0x1D || scan == 0x38) extended = false;
    }
    std::u16string name;
    if (const char* n = key_name(scan, extended)) name.assign(n, n + std::strlen(n));
    else if (u32 vk = extended ? 0 : vk_of_scan(scan))
        if (u32 ch = vk >= 'A' && vk <= 'Z' ? vk : vk_char(vk, false, false, false)) name.assign(1, static_cast<char16_t>(ch));
    if (!c.arg(1) || !room) return 0;
    if (name.size() >= room) name.resize(room - 1);
    std::memcpy(gp<void>(c.arg(1)), name.c_str(), name.size() * 2 + 2);
    return name.size();
}

// NtUserVkKeyScanEx(ch, hkl) -> vk | shift << 8
NTSYS(NtUserVkKeyScanEx) {
    u32 ch = c.arg32(0) & 0xFFFF;
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 'A';
    if (ch >= 'A' && ch <= 'Z') return 0x100 | ch;
    if (ch >= '0' && ch <= '9') return ch;
    if (ch == ' ') return 0x20;
    for (u32 vk = 0xBA; vk <= 0xDE; ++vk) {
        if (vk_char(vk, false, false, false) == ch) return vk;
        if (vk_char(vk, true, false, false) == ch) return 0x100 | vk;
    }
    for (u32 vk = '0'; vk <= '9'; ++vk)
        if (vk_char(vk, true, false, false) == ch) return 0x100 | vk;
    return static_cast<u64>(-1);
}

// ---- input lines --------------------------------------------------------------------------
//
//   k <vk> <1|0>        a key down or up (Windows virtual-key code)
//   c <codepoint>       a character, as a keyboard with an input method sends it
//   t <utf-8 text>      characters
//   m <x> <y> <buttons> [<dx> <dy>]  the pointer, in screen pixels; buttons: 1 left, 2 right, 4 middle; how far a
//                       mouse went, which is more than the pointer does at the edge of the screen
//   w <delta>           the mouse wheel, in WHEEL_DELTA units of 120; positive is away
//   h <delta>           the same sideways; positive is to the right
//   p <utf-8 text>      the clipboard's text, from outside; \\n and \\\\ are escapes
//   a <pid>             brings a process's window to the front

namespace {

// Where the keyboard goes: the focus of the foreground thread.
Window* keyboard_target() {
    if (Queue* q = find_queue(foreground_thread())) {
        if (Window* f = window(q->focus)) return f;
        if (Window* a = window(q->active)) return a;
    }
    for (Window* k = desktop()->first_child(); k; k = k->next())
        if (k->visible() && !k->destroying && !k->server_proc && !(k->style() & WS_DISABLED)) return k;
    return nullptr;
}

void post_input(Window* w, u32 msg, u64 wp, u64 lp) {
    if (!w) return;
    Queue& q = queue_of(w->tid);
    Input& in = input_state();
    if (msg < 0x200) in.typed = now_ms();
    q.input.push_back(Msg{w->hwnd, msg, wp, lp, static_cast<u32>(now_ms()), in.x, in.y, false});
    q.notify(0x1 /*QS_KEY*/);
}

void key(u8 vk, bool down, bool extended = false) {
    Input& in = input_state();
    const bool was_down = in.keys[vk] & 0x80;
    set_key(in.keys, vk, down);
    u32 mods = key_modifiers();
    bool alt = mods & 4, ctrl = mods & 2, is_alt = vk == 0x12 || vk == 0xA4 || vk == 0xA5;
    bool is_win = vk == 0x5B || vk == 0x5C;
    if (is_win && down) in.win_alone = !(mods & 7);
    else if (!is_win) in.win_alone = false;
    // A hot key goes to the program that asked for it, the others to the window in front.
    if (down && hot_key(vk, mods)) {
        in.eaten = vk;
        in.alt_alone = false;
        return;
    }
    if (!down && vk == in.eaten) {
        in.eaten = 0;
        return;
    }
    if (vk == 0x2C && down) capture_screen_to_clipboard(alt, (mods & 8) != 0);
    if ((is_win && !down && in.win_alone) || (vk == 0x1B && down && (mods & 15) == 2)) shell_task_list();
    if (vk == 0x1B && down && (mods & 15) == 2) {
        in.eaten = vk;
        return;
    }
    if (is_alt && down) in.alt_alone = !ctrl;
    else if (!is_alt) in.alt_alone = false;
    u32 msg = (alt && !ctrl) || is_alt || vk == 0x79 ? (down ? 0x104u : 0x105u) : (down ? 0x100u : 0x101u);
    const u32 scan = vk == 0x13 ? 0x45 : scan_of_vk(vk);  // Pause has the number of Num Lock, which is an extended key
    const bool quiet = raw_key(vk, scan | (extended ? 0xE000 : 0), down);
    u64 lp = 1 | (u64(scan & 0xFF) << 16) | (alt ? 1ull << 29 : 0) | (was_down || !down ? 1ull << 30 : 0) | (down ? 0 : 1ull << 31);
    if (scan >> 8 || extended || vk == 0x90) lp |= 1ull << 24;
    // Messages name Shift, Ctrl and Alt without the side, of which the extended bit and the scan code tell.
    if (vk >= 0xA0 && vk <= 0xA5) vk = static_cast<u8>(0x10 + (vk - 0xA0) / 2);
    if (quiet) return;
    post_input(keyboard_target(), msg, vk, lp);
}

void character(u32 ch) {
    Window* w = keyboard_target();
    if (ch > 0xFFFF) {
        ch -= 0x10000;
        post_input(w, 0x102, 0xD800 + (ch >> 10), 1);
        post_input(w, 0x102, 0xDC00 + (ch & 0x3FF), 1);
        return;
    }
    post_input(w, 0x102 /*WM_CHAR*/, ch, 1);
}

// The pointer left the window that asked to hear of it.
void check_leave(i32 x, i32 y, Window* now) {
    Input& in = input_state();
    u64 h = now ? now->hwnd : 0;
    if (Window* old = window(in.over)) {
        Queue& q = queue_of(old->tid);
        Window* t = window(q.track_hwnd);
        if (t && (q.track_flags & 2)) {
            Rect cl = t->client();
            bool inside = h == t->hwnd && ((q.track_flags & 0x10) || (x >= cl.left && x < cl.right && y >= cl.top && y < cl.bottom));
            if (!inside) {
                bool nc = q.track_flags & 0x10;
                q.track_flags = 0;
                q.track_hwnd = 0;
                q.hover_due = 0;
                post_message(t, nc ? 0x2A2 : 0x2A3 /*WM_MOUSELEAVE*/, 0, 0);
            }
        }
    }
    in.over = h;
}

void pointer(i32 x, i32 y, u32 buttons, const i32* moved = nullptr) {
    Input& in = input_state();
    const i32 dx = moved ? moved[0] : x - in.said_x, dy = moved ? moved[1] : y - in.said_y;
    in.said_x = x;
    in.said_y = y;
    // A game that puts the pointer back into the middle all the time wants to know how far the mouse went.
    if (moved && in.warped && now_ms() - in.warped < 1000) x = in.x + dx, y = in.y + dy;
    if (moved) keep_in_clip(x, y);
    const bool moved_only = (dx || dy) && raw_move(dx, dy);
    set_cursor_pos(x, y);
    u32 old = in.buttons;
    in.buttons = buttons;
    Window* over = window_from_point(in.x, in.y);
    Window* cap = window(in.capture);
    Window* w = cap ? cap : over;
    if (!cap) check_leave(in.x, in.y, over);
    if (over && over->server_proc) {  // a menu follows the finger
        in.touch_x = in.x;
        in.touch_y = in.y;
        in.touch = 2;
    }
    if (!w || !w->tid) return;
    in.last_input = now_ms();
    Queue& q = queue_of(w->tid);
    if (q.hover_due) q.hover_due = now_ms() + q.hover_time;
    // The thread that gets it finds out what part of which window it is (message.cpp).
    auto send = [&](u32 msg) {
        if (msg == 0x200 && !q.input.empty() && q.input.back().raw && q.input.back().message == 0x200) {
            Msg& m = q.input.back();  // moves run together
            m.x = in.x;
            m.y = in.y;
            m.wParam = mouse_keys();
            return;
        }
        q.input.push_back(Msg{w->hwnd, msg, mouse_keys(), 0, static_cast<u32>(now_ms()), in.x, in.y, true});
        q.notify(msg == 0x200 ? 0x2 : 0x4);
    };
    static const struct { u32 bit, down; } kButtons[] = {{1, 0x201}, {2, 0x204}, {4, 0x207}};
    bool any = false;
    for (auto& b : kButtons) {
        if (!((buttons ^ old) & b.bit)) continue;
        any = true;
        in.alt_alone = false;
        // RI_MOUSE_LEFT_BUTTON_DOWN 1, _UP 2, and so on for the right and the middle one
        const u32 first = b.bit == 1 ? 1 : b.bit == 2 ? 4 : 0x10;
        const bool quiet = raw_button((buttons & b.bit) ? first : first * 2, 0);
        set_key(input_state().keys, static_cast<u8>(b.bit), (buttons & b.bit) != 0);  // VK_LBUTTON 1, VK_RBUTTON 2, VK_MBUTTON 4
        if (b.bit == 1 && (buttons & 1)) {
            in.click = now_ms();
            in.click_in = w->hwnd;
            in.click_at_x = in.x;
            in.click_at_y = in.y;
        }
        if (!quiet) send((buttons & b.bit) ? b.down : b.down + 1);
    }
    if (!any && !moved_only) send(0x200);
}

void wheel(i32 delta, bool sideways = false) {
    Input& in = input_state();
    if (raw_button(sideways ? 0x800 : 0x400, u32(delta) & 0xFFFF)) return;
    Window* w = window(in.capture);
    if (!w) w = window_from_point(in.x, in.y);
    if (!w || !w->tid) w = keyboard_target();
    u64 wp = (u64(u32(delta) & 0xFFFF) << 16) | mouse_keys();
    u64 lp = u64(u32(in.x) & 0xFFFF) | (u64(u32(in.y) & 0xFFFF) << 16);
    post_input(w, sideways ? 0x20E /*WM_MOUSEHWHEEL*/ : 0x20A /*WM_MOUSEWHEEL*/, wp, lp);
}

}  // namespace

void input_line(const std::string& line) {
    if (line.size() < 2) return;
    const char* a = line.c_str() + 2;
    UserGuard g;
    switch (line[0]) {
    case 'k': {
        unsigned vk = 0, down = 0;
        if (std::sscanf(a, "%u %u", &vk, &down) == 2) key(static_cast<u8>(vk), down != 0);
        break;
    }
    case 'c': {
        unsigned ch = 0;
        if (std::sscanf(a, "%u", &ch) == 1) character(ch);
        break;
    }
    case 't': {
        std::u16string s = cp_to_utf16(65001, std::string(a));
        for (char16_t ch : s) character(ch == u'\n' ? u'\r' : ch);
        break;
    }
    case 'w': {
        int d = 0;
        if (std::sscanf(a, "%d", &d) == 1) wheel(d);
        break;
    }
    case 'h': {
        int d = 0;
        if (std::sscanf(a, "%d", &d) == 1) wheel(d, true);
        break;
    }
    case 'm': {
        int x = 0, y = 0, by[2] = {};
        unsigned b = 0;
        const int n = std::sscanf(a, "%d %d %u %d %d", &x, &y, &b, &by[0], &by[1]);
        if (n >= 3) pointer(x, y, b, n == 5 ? by : nullptr);
        break;
    }
    case 'I':
        clipboard_set_image(line);
        break;
    case 'p': {
        std::string s;
        for (const char* p = a; *p; ++p) {
            if (*p == '\\' && p[1]) {
                ++p;
                if (*p == 'n') s += "\r\n";
                else s += *p;
            } else {
                s += *p;
            }
        }
        clipboard_set_text(cp_to_utf16(65001, s));
        break;
    }
    case 'd': {  // for debugging: the windows, in z-order
        std::function<void(Window*, int)> show = [&](Window* w, int depth) {
            for (Window* k = w->first_child(); k; k = k->next()) {
                const Rect &r = k->rect(), &cl = k->client();
                PN_INFO("[tree] %*s%llx %s '%s' %d,%d %dx%d client %d,%d %dx%d style %x ex %x%s%s layered %x surface %d%s", depth * 2, "",
                        k->hwnd, narrow(k->cls ? str(k->cls->name) : u"").c_str(), narrow(k->title()).c_str(), r.left,
                        r.top, r.width(), r.height(), cl.left, cl.top, cl.width(), cl.height(), k->style(), k->exstyle(),
                        k->visible() ? "" : " hidden", k->has_shape ? " shaped" : "", k->layered, k->surf != nullptr, k->glass ? " glass" : "");
                show(k, depth + 1);
            }
        };
        show(desktop(), 0);
        break;
    }
    case 'a': {
        unsigned pid = 0;
        if (std::sscanf(a, "%u", &pid) != 1) break;
        for (Window* k = desktop()->first_child(); k; k = k->next())
            if (k->pid == pid && k->visible() && !k->server_proc) {
                activate(nullptr, k);
                break;
            }
        break;
    }
    }
}

// NtUserSendInput(count, INPUT*, size of one) -> how many were taken
NTSYS(NtUserSendInput) {
    u32 n = c.arg32(0);
    if (!c.arg(1) || c.arg32(2) != 40) {
        set_last_error(c, 87);
        return 0;
    }
    for (u32 i = 0; i < n; ++i) {
        u64 at = c.arg(1) + u64(i) * 40, in = at + 8;
        u32 type = *gp<u32>(at);
        if (type == 1) {  // the keyboard
            u16 vk = *gp<u16>(in), scan = *gp<u16>(in + 2);
            u32 flags = *gp<u32>(in + 4);
            bool up = flags & 2 /*KEYEVENTF_KEYUP*/;
            if (flags & 4 /*KEYEVENTF_UNICODE*/) {
                if (!up) post_input(keyboard_target(), 0x102, scan, 1);
            } else {
                const bool extended = flags & 1;
                if (flags & 8 /*KEYEVENTF_SCANCODE*/) vk = static_cast<u16>(vk_of_scan(scan | (extended ? 0xE000 : 0)));
                if (vk) key(static_cast<u8>(vk), !up, extended && vk == 0x0D);
            }
        } else if (type == 0) {  // the mouse
            i32 dx = *gp<i32>(in), dy = *gp<i32>(in + 4), data = *gp<i32>(in + 8);
            u32 flags = *gp<u32>(in + 12), buttons = input_state().buttons;
            i32 x = input_state().x, y = input_state().y;
            if (flags & 1) {  // MOUSEEVENTF_MOVE
                bool absolute = flags & 0x8000;
                x = absolute ? static_cast<i32>(i64(dx) * screen_w() / 65536) : x + dx;
                y = absolute ? static_cast<i32>(i64(dy) * screen_h() / 65536) : y + dy;
                keep_in_clip(x, y);
            }
            for (u32 b = 0; b < 3; ++b) {
                if (flags & (2u << (2 * b))) buttons |= 1u << b;
                if (flags & (4u << (2 * b))) buttons &= ~(1u << b);
            }
            const i32 by[2] = {(flags & 1) ? dx : 0, (flags & 1) ? dy : 0};
            if ((flags & 1) || buttons != input_state().buttons) pointer(x, y, buttons, (flags & 0x8001) == 0x8001 ? nullptr : by);
            if (flags & 0x800) wheel(data);
            if (flags & 0x1000) wheel(data, true);
        }
    }
    return n;
}

// ---- translation --------------------------------------------------------------------------

// NtUserTranslateMessage(MSG*, flags): WM_KEYDOWN -> WM_CHAR
NTSYS(NtUserTranslateMessage) {
    u64 m = c.arg(0);
    if (!m) return 0;
    u32 msg = *gp<u32>(m + 8);
    if (msg != 0x100 && msg != 0x104) return 0;
    Window* w = window(*gp<u64>(m));
    if (!w) return 0;
    u32 vk = static_cast<u32>(*gp<u64>(m + 0x10));
    const u8* keys = queue_of(w->tid).keys;
    u32 mods = key_modifiers(keys);
    bool caps = keys[0x14] & 1;
    u32 ch = vk_char(vk, mods & 1, (mods & 2) && !(mods & 4), caps);
    if (!ch) return 0;
    Queue& q = queue_of(w->tid);
    q.posted.push_front(Msg{w->hwnd, msg == 0x104 ? 0x106u : 0x102u, ch, *gp<u64>(m + 0x18),
                            static_cast<u32>(now_ms()), 0, 0, false});
    return 1;
}

// NtUserToUnicodeEx(vk, scan, keystate[256], buffer, count, flags, hkl) -> characters
NTSYS(NtUserToUnicodeEx) {
    u32 vk = c.arg32(0);
    const u8* ks = c.arg(2) ? gp<u8>(c.arg(2)) : nullptr;
    u64 buf = c.arg(3);
    i32 n = static_cast<i32>(c.arg32(4));
    if (!ks || !buf || n < 1) return 0;
    u32 ch = vk_char(vk, ks[0x10] & 0x80, (ks[0x11] & 0x80) && !(ks[0x12] & 0x80), ks[0x14] & 1);
    if (!ch) return 0;
    *gp<char16_t>(buf) = static_cast<char16_t>(ch);
    return 1;
}

// NtUserGetCursorPos(POINT*)
NTSYS(NtUserGetCursorPos) {
    if (!c.arg(0)) return 0;
    i32 x, y;
    cursor_pos(x, y);
    gp<i32>(c.arg(0))[0] = x;
    gp<i32>(c.arg(0))[1] = y;
    return 1;
}

}  // namespace pn::win32k
