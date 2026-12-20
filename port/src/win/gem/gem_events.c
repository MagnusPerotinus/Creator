/* AES events, drop-down menus and dialogs: evnt_multi, menu selection (MN_SELECTED messages),
   form_do, from the input of the screen window (input.h). Without a window (test runs) evnt_multi answers
   timer events and form_do the default object, so runs end; CREATOR_EVENT_LIMIT ends a test run after
   that many events. */
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

#include "creator.h"
#include "gem_tree.hpp"
#include "input.h"
#include "script_wait.h"
#include "stubs.h"

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the ST's logical screen (bios_xbios.c)
extern unsigned char *screen_logical;
OBJECT *menu_current();                           /* gem_objects.c */
bool window_frame_click(int x_position, int y_position);            /* gem_windows.c */
void screen_menu_request_done(const char *text, bool found);   /* screen_window.c */
void screen_open_tutorial();
void screen_open_midi_ports();                                 /* screen_window.c */

void aes_post_message(short type, short handle, short word_1, short word_2, short word_3, short word_4);

namespace {

using gem::node;

/* evnt_multi's event bits */
constexpr unsigned mu_keybd = 1;
constexpr unsigned mu_button = 2;
constexpr unsigned mu_m1 = 4;
constexpr unsigned mu_m2 = 8;
constexpr unsigned mu_mesag = 16;
constexpr unsigned mu_timer = 32;

constexpr short mn_selected = 10;                 /* message: a menu item was chosen */
constexpr short wm_redraw = 20;                  /* message: redraw a window's area */
constexpr std::size_t message_words = 8;          /* an AES message buffer is 8 words */
constexpr std::size_t message_limit = 32;         /* more waiting messages are dropped */
constexpr DWORD double_click_ms = 300;
constexpr DWORD poll_ms = 20;                     /* the menu and dialog loops look at the mouse this often */
constexpr DWORD idle_ms = 50;                     /* evnt_multi looks at the mouse rectangles this often */
constexpr DWORD double_click_poll_ms = 10;
/* The AES counts timer events in ticks of 20 ms (50 Hz): a timer of 0 ms ends at the next tick, not at once. The
   program relies on that: its main loop asks for MU_TIMER 0 and counts the events for the mouse-button repeat
   (30 events before scrolling starts, then one step per event, wait_page_event (0x103030)) - without ticks a held
   button ran a value from 120 to 250 in 0.4 s and the loop kept a CPU core busy. */
constexpr DWORD aes_tick_ms = 20;

/* menu tree: 0 root, 1 the bar, 2 the box with the titles */
constexpr int menu_bar_object = 1;
constexpr int menu_titles = 2;

constexpr std::size_t screen_bytes = 32000;       /* 640 x 400 monochrome: 80 bytes x 400 lines */
constexpr std::size_t menu_text_limit = 63;
constexpr std::size_t compare_limit = 127;
constexpr unsigned byte_mask = 0xFF;
constexpr unsigned byte_shift = 8;
constexpr unsigned word_shift = 16;

/* keys: ASCII in the low byte, scan code in the high byte */
constexpr unsigned key_backspace = 8;
constexpr unsigned key_tab = 9;
constexpr unsigned key_return = 13;
constexpr unsigned first_printable = 32;
constexpr unsigned scan_escape = 0x01;
constexpr unsigned scan_up = 0x48;
constexpr unsigned scan_down = 0x50;

using Message = std::array<short, message_words>;

/* indexes of a message's words */
constexpr std::size_t msg_type = 0;
constexpr std::size_t msg_handle = 3;
constexpr std::size_t msg_x = 4;
constexpr std::size_t msg_y = 5;
constexpr std::size_t msg_w = 6;
constexpr std::size_t msg_h = 7;

struct EventsState {
    std::vector<Message> messages;                /* AES messages for the program (menu choices, window redraws and clicks), oldest first */
    std::string last_menu_text;                   /* the text of the last menu item chosen (trimmed) */
    std::mutex request_mutex;
    std::optional<std::string> requested_menu;    /* text of a menu item asked for from outside */
    long events = 0;                              /* evnt_multi calls (CREATOR_EVENT_LIMIT) */
    long event_limit = -1;
};

EventsState &events()
{
    static EventsState state;
    return state;
}

std::span<unsigned char, screen_bytes> logical_screen()
{
    return std::span<unsigned char, screen_bytes>(screen_logical, screen_bytes);
}

DWORD aes_timer_end(DWORD start, unsigned long timer)
{
    const DWORD end = start + static_cast<DWORD>(timer);
    return (end / aes_tick_ms + 1) * aes_tick_ms; /* the first tick after the time asked for */
}

bool in_rectangle(int x_position, int y_position, int rectangle_x, int rectangle_y, int rectangle_width, int rectangle_height)
{
    return x_position >= rectangle_x && y_position >= rectangle_y && x_position < rectangle_x + rectangle_width
    && y_position < rectangle_y + rectangle_height;
}

struct Mouse {
    int x_position = 0;
    int y_position = 0;
    int buttons = 0;
    int shift = 0;
};

Mouse mouse_now()
{
    Mouse mouse;
    input_state(&mouse.x_position, &mouse.y_position, &mouse.buttons, &mouse.shift);
    return mouse;
}

void drop_pending_input()
{
    InputEvent event{};
    while (input_pop(&event)) {
    }
}

/* ---- drop-down menus: the AES runs them while the mouse is on a title ---- */

/* The text of a menu item for the file selector (its title and Open/Save): "S O N G" -> "SONG" (a space between
   two single letters goes), spaces at the start and doubled ones go, as do spaces and dots at the end. */
std::string trimmed_menu_text(std::string_view text)
{
    const auto char_at = [text](std::size_t index) { return index < text.size() ? text.at(index) : '\0'; };
    std::string trimmed;
    for (std::size_t index = 0; index < text.size() && trimmed.size() < menu_text_limit; index++) {
        const bool space = char_at(index) == ' ';
        const bool spaced_word = space && index >= 1 && char_at(index - 1) != ' '
        && (index < 2 || char_at(index - 2) == ' ') && char_at(index + 1) != 0 &&
                                 char_at(index + 1) != ' ' && (char_at(index + 2) == ' ' || char_at(index + 2) == 0);
        if (space && (trimmed.empty() || trimmed.back() == ' ' || spaced_word)) {
            continue;
        }
        trimmed += char_at(index);
    }
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '.')) {
        trimmed.pop_back();
    }
    return trimmed;
}

void remember_menu_text(OBJECT *tree, int item)
{
    events().last_menu_text = trimmed_menu_text(gem::string_of(node(tree, item)));
}

void redraw(OBJECT *tree, int object)
{
    be<short> x_position{};
    be<short> y_position{};
    objc_offset(tree, static_cast<short>(object), &x_position, &y_position);
    objc_draw(tree, static_cast<short>(object), gem::draw_depth, static_cast<short>(x_position - 1), static_cast<short>(y_position - 1),
              static_cast<short>(node(tree, object).ob_width + 2), static_cast<short>(node(tree, object).ob_height + 2));
}

void select_object(OBJECT *tree, int object, bool enabled) { gem::set_state(node(tree, object), gem::state_selected, enabled); }

int find(OBJECT *tree, int start, int x_position, int y_position)
{
    return objc_find(tree, static_cast<short>(start), 1, static_cast<short>(x_position), static_cast<short>(y_position));
}

/* the drop-down box of `title`: the bar's next sibling holds the boxes in the order of the titles */
int box_of_title(OBJECT *tree, int title)
{
    int box = node(tree, node(tree, menu_bar_object).ob_next).ob_head;
    for (int title_object = node(tree, menu_titles).ob_head; title_object != title && title_object != menu_titles
         && title_object >= 0; title_object = node(tree, title_object).ob_next) {
        box = node(tree, box).ob_next;
    }
    return box;
}

/* the highlight moves from `item` to `now_item` (-1 = none) */
void move_highlight(OBJECT *tree, int box, int item, int now_item)
{
    if (item >= 0) {
        /* an item (G_STRING) draws only its text: the box under it clears the black first */
        select_object(tree, item, false);
        be<short> x_position{};
        be<short> y_position{};
        objc_offset(tree, static_cast<short>(item), &x_position, &y_position);
        objc_draw(tree, static_cast<short>(box), gem::draw_depth, x_position, y_position, node(tree, item).ob_width,
                  node(tree, item).ob_height);
    }
    if (now_item >= 0) {
        select_object(tree, now_item, true);
        redraw(tree, now_item);
    }
}

/* how the mouse left an open drop-down box */
struct MenuStep {
    bool clicked = false;                         /* a click ended the menu */
    int item = -1;                                /* the item under the mouse then, -1 none */
    int next_title = -1;                          /* the mouse went to this title instead */
};

/* the box of `title` is open: follows the mouse until a click or another title */
MenuStep track_menu(OBJECT *tree, int title, int box)
{
    MenuStep step;
    while (!step.clicked) {
        const Mouse mouse = mouse_now();
        const int now_title = mouse.y_position < gem::menu_height ? find(tree, menu_titles, mouse.x_position, mouse.y_position) : -1;
        if (now_title > menu_titles && now_title != title) {   /* another title */
            step.next_title = now_title;
            return step;
        }
        int now_item = find(tree, box, mouse.x_position, mouse.y_position);
        const int hovered = now_item == box ? -1 : now_item;
        const bool disabled = hovered >= 0 && gem::has_state(node(tree, hovered), gem::state_disabled);
        if (now_item == box || disabled) {
            now_item = -1;
        }
        if (now_item != step.item) {              /* highlight follows the mouse */
            move_highlight(tree, box, step.item, now_item);
            step.item = now_item;
        }
        InputEvent event{};
        script_menu_hover(hovered, disabled);
        while (!step.clicked && input_pop(&event)) {
            step.clicked = event.type == input_button && event.value != 0;
        }
        if (!step.clicked) {                      /* a click ends it (outside: nothing chosen) */
            input_wait(poll_ms);
        }
    }
    return step;
}

/* The screen manager keeps the click: wait for the release and drop it, else the program (which reads the
   button state itself) took the same click for the page below the item (Flags > Mouse as Slider also
   changed the MIDI channel of track 1). */
void wait_for_release()
{
    while (mouse_now().buttons != 0) {
        if (!input_wait(poll_ms)) {
            break;
        }
    }
    drop_pending_input();                         /* the release (and keys typed meanwhile) */
}

/* Menu tree: 0 root, 1 the bar, 2 THEACTIVE with the titles; the bar's next sibling holds the drop-down
   boxes in the order of the titles. Returns true when an item was chosen (message prepared). */
bool run_menu(OBJECT *tree, int mouse_x, int mouse_y)
{
    int title = find(tree, menu_titles, mouse_x, mouse_y);
    if (title <= menu_titles) {
        return false;
    }
    const std::vector<unsigned char> behind(logical_screen().begin(), logical_screen().end());
    int chosen_item = -1;
    for (bool open = true; open;) {
        const int box = box_of_title(tree, title);
        std::ranges::copy(behind, logical_screen().begin());
        select_object(tree, title, true);
        redraw(tree, title);
        gem::set_flag(node(tree, box), gem::flag_hidden, false);
        redraw(tree, box);
        const MenuStep step = track_menu(tree, title, box);
        if (!step.clicked) {                      /* on to another title */
            select_object(tree, title, false);
            title = step.next_title;
            continue;
        }
        if (step.item >= 0) {
            select_object(tree, step.item, false);
            chosen_item = step.item;
        } else {
            select_object(tree, title, false);
        }
        std::ranges::copy(behind, logical_screen().begin());
        redraw(tree, title);
        wait_for_release();
        open = false;
    }
    script_menu_clicked(chosen_item);
    if (chosen_item < 0) {
        return false;
    }
    const auto *label = gem::string_of(node(tree, chosen_item));
    const bool tutorial = gem::text_has(label, gem::tutorial_item);
    if (tutorial || gem::text_has(label, gem::midi_ports_item)) {
        select_object(tree, title, false);
        redraw(tree, title);
        remember_menu_text(tree, chosen_item);
        if (tutorial) {
            screen_open_tutorial();
        } else {
            screen_open_midi_ports();
        }
        return false;                             /* nothing for the program */
    }
    remember_menu_text(tree, chosen_item);
    aes_post_message(mn_selected, static_cast<short>(title), static_cast<short>(chosen_item), 0, 0, 0);   /* title stays selected */
    return true;
}

/* ---- menu choices asked for from outside: the window's close question runs "Save Song", the
   script command "menu text" any item. Handled by the program's next evnt_multi, like a click. ---- */

/* the letters and digits of a text in lower case: the menu spaces some words out ("Save  S O N G") */
std::string letters_only(std::string_view text)
{
    std::string letters;
    for (const char character : text) {
        const auto code = static_cast<unsigned char>(character);
        if (std::isalnum(code) != 0 && letters.size() < compare_limit) {
            letters += static_cast<char>(std::tolower(code));
        }
    }
    return letters;
}

bool text_contains(std::string_view text, std::string_view part)
{
    const std::string wanted = letters_only(part);
    return !wanted.empty() && letters_only(text).find(wanted) != std::string::npos;
}

/* finds the enabled item whose text contains `wanted`, selects its title and sends MN_SELECTED */
bool choose_menu_item(OBJECT *tree, std::string_view wanted)
{
    const int boxes = node(tree, menu_bar_object).ob_next;   /* drop-down boxes in the order of the titles */
    int title = node(tree, menu_titles).ob_head;
    for (int box = node(tree, boxes).ob_head; box > 0 && box != boxes && title > menu_titles;
         box = node(tree, box).ob_next, title = node(tree, title).ob_next) {
        for (int item = node(tree, box).ob_head; item > 0 && item != box; item = node(tree, item).ob_next) {
            const OBJECT &object = node(tree, item);
            if (gem::type_of(object) == gem::type_string && !gem::has_state(object, gem::state_disabled) &&
                text_contains(gem::string_of(object), wanted)) {
                if (gem::text_has(gem::string_of(object), gem::tutorial_item)) {
                    remember_menu_text(tree, item);
                    screen_open_tutorial();
                    return true;
                }
                if (gem::text_has(gem::string_of(object), gem::midi_ports_item)) {   /* the port's own item */
                    remember_menu_text(tree, item);
                    screen_open_midi_ports();
                    return true;
                }
                select_object(tree, title, true); /* as after a click on the title */
                redraw(tree, title);
                remember_menu_text(tree, item);
                log_note("menu item {} (title {})", item, title);
                aes_post_message(mn_selected, static_cast<short>(title), static_cast<short>(item), 0, 0, 0);
                return true;
            }
        }
    }
    return false;
}

void run_requested_menu(OBJECT *menu)
{
    EventsState &state = events();
    std::optional<std::string> wanted;
    {
        const std::lock_guard<std::mutex> lock(state.request_mutex);
        wanted.swap(state.requested_menu);
    }
    if (!wanted) {
        return;
    }
    const bool found = menu != nullptr && choose_menu_item(menu, *wanted);
    log_note("menu request \"{}\": {}", *wanted, found ? state.last_menu_text : "no such enabled item");
    script_menu_selected(wanted->c_str(), found);
    screen_menu_request_done(wanted->c_str(), found);
}

/* ---- evnt_multi ---- */

bool event_limit_reached()
{
    EventsState &state = events();
    if (state.event_limit < 0) {
        // NOLINTNEXTLINE(concurrency-mt-unsafe): the port never changes its environment
        const char *text = std::getenv("CREATOR_EVENT_LIMIT");
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-magic-numbers): decimal
        state.event_limit = text != nullptr ? std::strtol(text, nullptr, 10) : 0;
    }
    if (state.event_limit <= 0) {
        return false;
    }
    state.events++;
    return state.events >= state.event_limit;
}

/* a second press soon after `event`: a double click */
int count_clicks(const InputEvent &event, unsigned mask, unsigned wanted)
{
    const DWORD until = event.time + double_click_ms;
    while (GetTickCount() < until) {
        InputEvent next{};
        if (!input_pop(&next)) {
            input_wait(double_click_poll_ms);
        } else if (next.type == input_button && (static_cast<unsigned>(next.value) & mask) == wanted) {
            return 2;
        }
    }
    return 1;
}

/* ---- form_do ---- */

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the text buffer of a TEDINFO in the program's memory
char &char_at(char *text, std::size_t index) { return text[index]; }

/* Editable field: te_ptext edited with the keys; the template decides the length. */
void edit_key(OBJECT *tree, int field, unsigned key)
{
    auto *ted = static_cast<TEDINFO *>(static_cast<void *>(node(tree, field).ob_spec));
    char *text = static_cast<char *>(static_cast<void *>(ted->te_ptext));
    const std::size_t length = std::strlen(text);
    const int text_size = static_cast<short>(ted->te_txtlen);
    const std::size_t room = text_size > 0 ? static_cast<std::size_t>(text_size) - 1 : 0;
    const unsigned ascii = key & byte_mask;
    if (ascii == key_backspace && length > 0) {
        char_at(text, length - 1) = 0;
    } else if ((key >> byte_shift) == scan_escape) {   /* Escape clears */
        char_at(text, 0) = 0;
    } else if (ascii >= first_printable && length < room) {
        char_at(text, length) = static_cast<char>(ascii);
        char_at(text, length + 1) = 0;
    }
    redraw(tree, field);
}

/* what form_do needs to know about a dialog */
struct Dialog {
    int count = 0;
    int default_object = -1;
    int first_exit = -1;
};

Dialog look_at_dialog(OBJECT *tree)
{
    Dialog dialog;
    for (bool more = true; more; dialog.count++) {
        const OBJECT &object = node(tree, dialog.count);
        if (gem::has_flag(object, gem::flag_default) && dialog.default_object < 0) {
            dialog.default_object = dialog.count;
        }
        if (gem::has_flag(object, gem::flag_exit) && dialog.first_exit < 0) {
            dialog.first_exit = dialog.count;
        }
        more = !gem::has_flag(object, gem::flag_last);
    }
    return dialog;
}

/* the next editable field from `edit` in direction `step` */
int next_field(OBJECT *tree, const Dialog &dialog, int edit, int step)
{
    int next = edit;
    for (int index = 0; index < dialog.count; index++) {
        next = (next + step + dialog.count) % dialog.count;
        if (gem::has_flag(node(tree, next), gem::flag_editable)) {
            break;
        }
    }
    return next;
}

/* a click on a selectable object: a radio button takes the selection from its group, others toggle */
void click_selectable(OBJECT *tree, int object)
{
    if (gem::has_flag(node(tree, object), gem::flag_radio)) {
        const int group = gem::parent_of(tree, object);
        for (int column_index = group >= 0 ? static_cast<int>(node(tree, group).ob_head) : -1; column_index >= 0
             && column_index != group; column_index = node(tree, column_index).ob_next) {
            if (gem::has_flag(node(tree, column_index), gem::flag_radio) && column_index != object
                && gem::has_state(node(tree, column_index), gem::state_selected)) {
                select_object(tree, column_index, false);
                redraw(tree, column_index);
            }
        }
        select_object(tree, object, true);
    } else {
        select_object(tree, object, !gem::has_state(node(tree, object), gem::state_selected));
    }
    redraw(tree, object);
}

/* CREATOR_EVENT_TRACE=1: log every evnt_multi that returns more than its timer (messages, keys, buttons) */
bool event_trace()
{
    static const bool wanted = std::getenv("CREATOR_EVENT_TRACE") != nullptr;   // NOLINT(concurrency-mt-unsafe): read once
    return wanted;
}

/* the trace line of one evnt_multi result: what it returned, the message words, key, button and pointer */
void trace_event_result(unsigned flags, unsigned result, std::span<const be<short>> message, unsigned key, short buttons,
                        short mouse_x, short mouse_y)
{
    Message words{};
    std::ranges::copy(message.first(words.size()), words.begin());
    log_note("evnt_multi 0x{:X} -> 0x{:X}: message {} {} {} {}, key 0x{:X}, button {} at {},{}", flags, result,
             static_cast<short>(words.at(msg_type)), static_cast<short>(words.at(msg_handle)), static_cast<short>(words.at(msg_x)),
             static_cast<short>(words.at(msg_y)), key, buttons, mouse_x, mouse_y);
}

}  // namespace

/* Queues an AES message for the program: words type, sender ap_id 1, extra length 0, handle, then 4 words
   (for WM_REDRAW the x, y, w, h of the area). */
void aes_post_message(short type, short handle, short word_1, short word_2, short word_3, short word_4)
{
    std::vector<Message> &messages = events().messages;
    if (type == wm_redraw) {                      /* WM_REDRAW of the same window: merge into one */
        for (Message &message : messages) {
            if (message.at(msg_type) == wm_redraw && message.at(msg_handle) == handle) {
                const int start_x = std::min<int>(message.at(msg_x), word_1);
                const int start_y = std::min<int>(message.at(msg_y), word_2);
                const int end_x = std::max(message.at(msg_x) + message.at(msg_w), word_1 + word_3);
                const int end_y = std::max(message.at(msg_y) + message.at(msg_h), word_2 + word_4);
                message.at(msg_x) = static_cast<short>(start_x);
                message.at(msg_y) = static_cast<short>(start_y);
                message.at(msg_w) = static_cast<short>(end_x - start_x);
                message.at(msg_h) = static_cast<short>(end_y - start_y);
                return;
            }
        }
    }
    if (messages.size() >= message_limit) {
        return;
    }
    messages.push_back(Message{type, 1, 0, handle, word_1, word_2, word_3, word_4});
}

/* the text of the last menu item chosen (trimmed): the file selector takes its title and Open/Save from it */
const char *aes_last_menu_text() { return events().last_menu_text.c_str(); }

void aes_request_menu(const char *text)           /* any thread */
{
    EventsState &state = events();
    const std::lock_guard<std::mutex> lock(state.request_mutex);
    state.requested_menu = text;
}

/* AES evnt_multi: waits for any of the events in flags_word (MU_KEYBD, MU_BUTTON, MU_M1/M2, MU_MESAG, MU_TIMER)
   and returns the bits of those that happened. Runs the menu bar itself when the mouse is on a title. */
short evnt_multi(short flags_word, short bclicks, short bmask, short bstate, short m1flags, short m1x, short m1y, short m1w,
                 short m1h, short m2flags, short m2x, short m2y, short m2w, short m2h, be<short> *msgbuf, short timer_lo,
                 short timer_hi, be<short> *mouse_x, be<short> *mouse_y, be<short> *mbutton, be<short> *kstate, be<short> *kreturn,
                 be<short> *breturn)
{
    stub_once("evnt_multi");
    if (event_limit_reached()) {
        log_note("event limit reached: {} different placeholders were called", stub_count());
        // Script workers must not destroy shared objects while the UI or timer still uses them.
        std::quick_exit(0);
    }
    const unsigned flags = static_cast<std::uint16_t>(flags_word);
    const unsigned mask = static_cast<std::uint16_t>(bmask);
    const unsigned wanted_buttons = static_cast<std::uint16_t>(bstate) & mask;
    const unsigned long timer = static_cast<unsigned long>(static_cast<std::uint16_t>(timer_lo)) |
                                static_cast<unsigned long>(static_cast<std::uint16_t>(timer_hi)) << word_shift;
    const DWORD timer_end = aes_timer_end(timeGetTime(), timer);
    std::vector<Message> &messages = events().messages;
    if (messages.empty() && input_mouse().buttons == 0) {
        script_page_ready();
    }
    for (;;) {
        const Mouse mouse = mouse_now();
        unsigned result = 0;
        *mouse_x = static_cast<short>(mouse.x_position);
        *mouse_y = static_cast<short>(mouse.y_position);
        *mbutton = static_cast<short>(mouse.buttons);
        *kstate = static_cast<short>(mouse.shift);
        if (!input_available()) {                 /* test run: only time passes */
            return static_cast<short>(mu_timer);
        }
        OBJECT *menu = menu_current();
        run_requested_menu(menu);
        if (menu != nullptr && mouse.y_position < gem::menu_height && mouse.buttons == 0 &&
            find(menu, menu_titles, mouse.x_position, mouse.y_position) > menu_titles) {
            run_menu(menu, mouse.x_position, mouse.y_position);
        }
        if ((flags & mu_mesag) != 0 && !messages.empty()) {
            std::ranges::copy(messages.front(), std::span<be<short>, message_words>(msgbuf, message_words).begin());
            messages.erase(messages.begin());
            result |= mu_mesag;
        }
        InputEvent event{};
        while ((result & (mu_keybd | mu_button)) == 0 && input_pop(&event)) {
            if (event.type == input_key && (flags & mu_keybd) != 0) {
                *kreturn = static_cast<short>(event.value);
                *kstate = static_cast<short>(event.shift);
                result |= mu_keybd;
            } else if (event.type == input_button && event.value != 0 && window_frame_click(event.x_position, event.y_position)) {
                continue;                         /* a window frame: the AES made a message of it */
            } else if (event.type == input_button && (flags & mu_button) != 0 &&
                       (static_cast<unsigned>(event.value) & mask) == wanted_buttons) {
                /* a second press soon after: double click. Not while a timer runs too: the main loop (timer 0)
                   reads the buttons itself on each tick and counts double clicks itself (wait_page_event
                   (0x103030)); waiting here would hide short clicks from it. */
                const bool wait_for_second = bclicks > 1 && bstate != 0 && (flags & mu_timer) == 0;
                const int clicks = wait_for_second ? count_clicks(event, mask, wanted_buttons) : 1;
                *mouse_x = static_cast<short>(event.x_position);
                *mouse_y = static_cast<short>(event.y_position);
                *mbutton = static_cast<short>(event.value);
                *kstate = static_cast<short>(event.shift);
                *breturn = static_cast<short>(clicks);
                result |= mu_button;
            }
        }
        if ((flags & mu_m1) != 0 && in_rectangle(mouse.x_position, mouse.y_position, m1x, m1y, m1w, m1h) != (m1flags != 0)) {
            result |= mu_m1;
        }
        if ((flags & mu_m2) != 0 && in_rectangle(mouse.x_position, mouse.y_position, m2x, m2y, m2w, m2h) != (m2flags != 0)) {
            result |= mu_m2;
        }
        const DWORD now = timeGetTime();
        if ((flags & mu_timer) != 0 && static_cast<long>(now - timer_end) >= 0) {
            result |= mu_timer;
        }
        if (result != 0) {
            if ((result & ~mu_timer) != 0 && event_trace()) {
                trace_event_result(flags, result, std::span<const be<short>>(msgbuf, message_words), static_cast<std::uint16_t>(*kreturn),
                                   *mbutton, *mouse_x, *mouse_y);
            }
            return static_cast<short>(result);
        }
        const DWORD wait = (flags & mu_timer) != 0 ? timer_end - now : idle_ms;
        input_wait(std::min(wait, idle_ms));      /* also looks at the mouse rectangles regularly */
    }
}

/* AES form_do: runs a dialog until an EXIT or TOUCHEXIT object is clicked or Return picks the DEFAULT one;
   returns that object. start is the first editable field (0: the first one in the tree). */
short form_do(OBJECT *tree, short start)
{
    const Dialog dialog = look_at_dialog(tree);
    if (event_trace()) {
        log_note("form_do: tree {}, default object {}, input {}", static_cast<void *>(tree), dialog.default_object, input_available());
    }
    if (!input_available()) {                     /* test run */
        const int answer = dialog.default_object >= 0 ? dialog.default_object : dialog.first_exit;
        log_note("form_do: no window, answers object {}", answer);
        return static_cast<short>(answer);
    }
    int edit = start > 0 ? start : -1;
    for (int index = 0; index < dialog.count && edit < 0; index++) {
        if (gem::has_flag(node(tree, index), gem::flag_editable)) {
            edit = index;
        }
    }
    for (;;) {
        InputEvent event{};
        if (!input_pop(&event)) {
            input_wait(INFINITE);
            continue;
        }
        if (event.type == input_key) {
            const auto key = static_cast<unsigned>(event.value);
            const unsigned ascii = key & byte_mask;
            const unsigned scan = key >> byte_shift;
            if (ascii == key_return && dialog.default_object >= 0) {   /* Return: the default button */
                select_object(tree, dialog.default_object, true);
                redraw(tree, dialog.default_object);
                return static_cast<short>(dialog.default_object);
            }
            if (edit >= 0 && (ascii == key_tab || scan == scan_down || scan == scan_up)) {   /* Tab / arrows: next field */
                edit = next_field(tree, dialog, edit, scan == scan_up ? -1 : 1);
            } else if (edit >= 0) {
                edit_key(tree, edit, key);
            }
            continue;
        }
        if (event.type != input_button || event.value == 0) {
            continue;
        }
        const int object = objc_find(tree, 0, gem::draw_depth, static_cast<short>(event.x_position), static_cast<short>(event.y_position));
        if (object < 0 || gem::has_state(node(tree, object), gem::state_disabled)) {
            continue;
        }
        const unsigned object_flags = gem::flags_of(node(tree, object));
        if ((object_flags & gem::flag_editable) != 0) {
            edit = object;
        }
        if ((object_flags & gem::flag_selectable) != 0) {
            click_selectable(tree, object);
        }
        if ((object_flags & (gem::flag_exit | gem::flag_touch_exit)) != 0) {
            if ((object_flags & gem::flag_exit) != 0) {   /* exit buttons wait for the release */
                for (bool held = true; held; held = (static_cast<unsigned>(mouse_now().buttons) & 1U) != 0) {
                    input_wait(poll_ms);
                }
            }
            if (event_trace()) {
                log_note("form_do: click at {},{} -> object {}", event.x_position, event.y_position, object);
            }
            return static_cast<short>(object);
        }
    }
}
