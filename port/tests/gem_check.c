/* Checks resources and objects (src/win/gem/gem_objects.c): CR3.RSC loads, trees draw, find and offset work,
   alerts leave the screen as it was. */
#include <windows.h>
#include "check.hpp"
#include <thread>
#include <string_view>
#include <stdio.h>
#include <string.h>
#include "creator.h"
#include "st_screen.h"
#include "stubs.h"
#include "../src/win/host/input.h"
#include "../src/win/gem/resources.hpp"

static int count_black()
{
    int black = 0;
    for (const unsigned char pixels : st_screen) {
        black += __builtin_popcount(pixels);
    }
    return black;
}

static void check_box_text()
{
    char label[] = "CONT";
    TEDINFO text{};
    text.te_ptext = label;
    text.te_color = 0x1100;
    text.te_font = 3;
    OBJECT button{};
    button.ob_next = -1;
    button.ob_head = -1;
    button.ob_tail = -1;
    button.ob_type = 22;   // G_BOXTEXT
    button.ob_state = 32;  // SHADOWED
    button.ob_spec = &text;
    button.ob_x = 10;
    button.ob_y = 10;
    button.ob_height = 28;
    const auto black = [](int column, int row) {
        return (st_screen[row * 80 + column / 8] & (0x80 >> (column % 8))) != 0;
    };
    for (const int thickness : {1, 2}) {
        // Four 8-pixel cells fill the space between the inner frame edges.
        button.ob_width = static_cast<short>(32 + 2 * thickness);
        text.te_thickness = static_cast<short>(thickness);
        text.te_just = 1;  // right
        memset(st_screen, 0, sizeof st_screen);
        objc_draw(&button, 0, 0, 0, 0, 640, 400);
        const int right = 10 + button.ob_width;
        const int bottom = 10 + button.ob_height;
        const int start = 10 + thickness;
        const int depth = 2 * thickness;
        check(!black(right, start - 1) && black(right, start));
        check(!black(start - 1, bottom) && black(start, bottom));
        check(black(right + depth - 1, bottom + depth - 1));
        check(!black(right + depth, bottom) && !black(right, bottom + depth));

        // The text must contribute pixels inside the frame.
        const int border = 2 * thickness * (right - 10 + bottom - 10 - 2 * thickness);
        const int shadow = depth * (right - start + bottom - start + depth);
        check(count_black() > border + shadow);
        // Right and centre must now put the same glyphs at the same positions.
        unsigned char reference[48 * 80];
        memcpy(reference, st_screen, sizeof reference);
        memset(st_screen, 0, sizeof st_screen);
        text.te_just = 2;
        objc_draw(&button, 0, 0, 0, 0, 640, 400);
        check(memcmp(reference, st_screen, sizeof reference) == 0);
    }
}

static void check_button_caption()
{
    char label[] = "OK";
    OBJECT button{};
    button.ob_next = -1;
    button.ob_head = -1;
    button.ob_tail = -1;
    button.ob_type = 26;  // G_BUTTON
    button.ob_spec = label;
    button.ob_x = 10;
    button.ob_y = 10;
    button.ob_width = 94;
    button.ob_height = 16;
    memset(st_screen, 0, sizeof st_screen);
    objc_draw(&button, 0, 0, 0, 0, 640, 400);
    check(count_black() > 2 * (94 + 16 + 2));
    unsigned char reference[26 * 80];
    memcpy(reference, st_screen, sizeof reference);

    // In the TOS Transform dialog the extra column and row follow the caption.
    button.ob_width = 95;
    button.ob_height = 17;
    memset(st_screen, 0, sizeof st_screen);
    objc_draw(&button, 0, 0, 0, 0, 640, 400);
    for (int row = 10; row < 26; ++row) {
        const int offset = row * 80 + 2;  // x = 16..95, inside both frames
        check(memcmp(reference + offset, st_screen + offset, 10) == 0);
    }
}

static void check_title_highlight(OBJECT *tree, short title)
{
    be<short> left{}, top{};
    objc_offset(tree, title, &left, &top);
    const int width = tree[title].ob_width;
    const int height = tree[title].ob_height;
    check(top == 0 && height == 19);
    check(left >= 0 && left + width <= 640 && width > 2);
    if (top != 0 || height != 19 || left < 0 || left + width > 640 || width <= 2)
        return;

    // TOS leaves the perimeter alone, including the line beneath the bar.
    unsigned char normal[19 * 80], highlighted[19 * 80];
    memcpy(normal, st_screen, sizeof normal);
    memcpy(highlighted, normal, sizeof highlighted);
    for (int row = 1; row < height - 1; ++row) {
        for (int column = left + 1; column < left + width - 1; ++column)
            highlighted[row * 80 + column / 8] ^= static_cast<unsigned char>(0x80 >> (column % 8));
    }
    for (int pass = 0; pass < 2; ++pass) {
        menu_tnormal(tree, title, 0);
        check(memcmp(st_screen, highlighted, sizeof highlighted) == 0);
        menu_tnormal(tree, title, 1);
        check(memcmp(st_screen, normal, sizeof normal) == 0);
    }
}

static OBJECT *check_menu()
{
    check(rsrc_load((char *)"CR3.RSC") == 1);
    be<OBJECT *> menu{};
    check(rsrc_gaddr(0, 0, &menu) == 1 && (OBJECT *)menu != nullptr);
    OBJECT *tree = menu;
    if (tree == nullptr) {
        return nullptr;
    }
    check(tree[0].ob_width == 640 && (tree[1].ob_type & 0xFF) == 20);    /* menu: root, THEBAR (G_BOX) */
    memset(st_screen, 0, sizeof st_screen);
    menu_bar(tree, 1);
    check(count_black() > 300);
    /* The first two Desk slots open native Windows tools. Other ST-only items stay disabled. */
    check(strstr((const char *)(void *)tree[17].ob_spec, "MIDI Ports...") != nullptr && (tree[17].ob_state & 8) == 0);
    check(strstr((const char *)(void *)tree[18].ob_spec, "Tutorial...") != nullptr && (tree[18].ob_state & 8) == 0);
    for (const int item : {19, 20, 21, 22, 41, 135, 138, 140, 141, 142}) {
        check((tree[item].ob_state & 8) != 0);
    }
    check((tree[24].ob_state & 8) == 0 && (tree[111].ob_state & 8) == 0);   /* Load Song, Clock Out */
    int title = tree[2].ob_head;                                           /* first title (THEACTIVE's child) */
    be<short> x_position{}, y_position{};
    objc_offset(tree, (short)title, &x_position, &y_position);
    check(objc_find(tree, 0, 8, (short)(x_position + 2), (short)(y_position + 2)) == title);
    check(objc_find(tree, 0, 8, -5, -5) == -1);
    for (int item = title; item <= tree[2].ob_tail; ++item)
        check_title_highlight(tree, static_cast<short>(item));

    return tree;
}

static void check_alert()
{
    memcpy(st_screen + 100 * 80, "pattern-pattern-pattern", 24);           /* an alert restores the screen */
    static unsigned char before[32000];
    memcpy(before, st_screen, sizeof before);
    check(form_alert(2, (char *)"[1][Line one|Line two][OK|Cancel]") == 2);
    check(memcmp(before, st_screen, sizeof before) == 0);
}

/* Feed the queue as the window would. */
static void check_input(OBJECT *tree)
{
    be<short> x_position{}, y_position{};
    be<short> message[8]{}, mouse_x{}, mouse_y{}, mouse_buttons{}, key_shift{}, key_result{}, button_clicks{};
    input_test_event(INPUT_KEY, 0x1E61, 0, 0);                             /* key 'a' */
    check(evnt_multi(0x21, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, message, 1000, 0, &mouse_x, &mouse_y, &mouse_buttons,
                     &key_shift, &key_result, &button_clicks) == 1
          && key_result == 0x1E61);
    input_test_event(INPUT_BUTTON, 1, 100, 120);                           /* left button pressed */
    check(evnt_multi(0x22, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, message, 1000, 0, &mouse_x, &mouse_y, &mouse_buttons,
                     &key_shift, &key_result, &button_clicks) == 2
          && mouse_x == 100 && mouse_y == 120 && button_clicks == 1);
    input_test_event(INPUT_BUTTON, 0, 100, 120);
    check(evnt_multi(0x02, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, message, 0, 0, &mouse_x, &mouse_y, &mouse_buttons,
                     &key_shift, &key_result, &button_clicks) == 2);
    input_test_event(0, 0, 50, 60);                                         /* mouse inside rectangle 1 */
    check(evnt_multi(0x24, 1, 1, 1, 0, 40, 50, 20, 20, 0, 0, 0, 0, 0, message, 1000, 0, &mouse_x, &mouse_y,
                     &mouse_buttons, &key_shift, &key_result, &button_clicks) == 4);
    unsigned long start = GetTickCount();                                   /* timer only */
    check(evnt_multi(0x20, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, message, 40, 0, &mouse_x, &mouse_y, &mouse_buttons,
                     &key_shift, &key_result, &button_clicks) == 0x20
          && GetTickCount() - start >= 30);

    /* menu: the mouse on the first title opens it; a click on its first item sends MN_SELECTED */
    const int first_title = tree[2].ob_head;
    const int first_box = tree[tree[1].ob_next].ob_head;
    const int first_item = tree[first_box].ob_head;
    be<short> item_left{}, item_top{};
    objc_offset(tree, (short)first_item, &item_left, &item_top);
    static int item_x, item_y;
    item_x = item_left + 4; item_y = item_top + 4;
    objc_offset(tree, (short)first_title, &x_position, &y_position);
    input_test_event(0, 0, x_position + 4, y_position + 4);
    std::thread helper([] {
        Sleep(100);
        input_test_event(0, 0, item_x, item_y);
        Sleep(100);
        input_test_event(INPUT_BUTTON, 1, item_x, item_y);
        input_test_event(INPUT_BUTTON, 0, item_x, item_y);
    });
    check(evnt_multi(0x30, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, message, 3000, 0, &mouse_x, &mouse_y, &mouse_buttons,
                     &key_shift, &key_result, &button_clicks) == 0x10
          && message[0] == 10 && message[3] == first_title && message[4] == first_item);
    helper.join();
    input_test_event(0, 0, 300, 300);
    InputEvent rest{};
    while (input_pop(&rest)) {}
}

static void check_dialog_redraw()
{
    const short handle = wind_create(0, 100, 50, 400, 300);
    check(handle > 0);
    check(wind_open(handle, 100, 50, 400, 300) == 1);
    be<short> message[8]{};
    const auto receive = [&]() {
        be<short> mouse_x{}, mouse_y{}, buttons{}, shift{}, key{}, clicks{};
        return evnt_multi(0x30, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, message, 20, 0,
                          &mouse_x, &mouse_y, &buttons, &shift, &key, &clicks);
    };
    const auto expect_redraw = [&](int left, int top, int width, int height) {
        check(receive() == 0x10 && message[0] == 20 && message[3] == handle);
        check(message[4] == left && message[5] == top && message[6] == width && message[7] == height);
    };
    expect_redraw(101, 51, 398, 298);  // opening exposes the entire work area

    // Closing a dialog to the right of the channel strip must leave its labels alone.
    form_dial(3, 0, 0, 0, 0, 240, 150, 140, 50);
    expect_redraw(240, 150, 140, 50);
    form_dial(3, 0, 0, 0, 0, 470, 310, 60, 80);
    expect_redraw(470, 310, 29, 39);
    form_dial(3, 0, 0, 0, 0, 499, 120, 10, 10);
    check(receive() == 0x20);  // no work area exposed
    check(wind_close(handle) == 1);
    check(wind_delete(handle) == 1);
}

/* Clicking an exit button ends form_do with that object's number. */
static void check_dialog()
{
    be<short> item_left{}, item_top{};
    for (int tree_index = 1; tree_index < 17; tree_index++) {
        be<OBJECT *> dialog_address{};
        rsrc_gaddr(0, (short)tree_index, &dialog_address);
        OBJECT *dialog = dialog_address;
        int exit_object = -1;
        for (int index = 0; exit_object < 0; index++) {
            if ((dialog[index].ob_flags & 4) && !(dialog[index].ob_state & 8)) exit_object = index;
            if (dialog[index].ob_flags & 0x20) break;
        }
        if (exit_object < 0) continue;
        be<short> center_x{}, center_y{}, center_width{}, center_height{};
        form_center(dialog, &center_x, &center_y, &center_width, &center_height);
        objc_offset(dialog, (short)exit_object, &item_left, &item_top);
        input_test_event(INPUT_BUTTON, 1, item_left + 2, item_top + 2);
        input_test_event(INPUT_BUTTON, 0, item_left + 2, item_top + 2);
        check(form_do(dialog, 0) == exit_object);
        return;
    }
    check(false);  /* CR3.RSC must contain an enabled exit button to exercise form_do. */
}

bool gem_disk_dialog(char *path, char *file, be<short> *button, bool saving);

/* The picker owns a separate tree. These calls only choose a name. They never
   open a file or pass the selection to a command in the sequencer. */
static void check_file_selector(OBJECT *menu)
{
    char path[128] = "C:\\*.SON";
    char file[13]{};
    be<short> button{};
    InputEvent pending{};
    while (input_pop(&pending)) {}
    for (const char key : std::string_view("Tesx\bt\r")) {
        input_test_event(input_key, key, 0, 0);
    }
    input_test_event(input_key, 27, 0, 0);
    check(gem_disk_dialog(path, file, &button, true));
    check(button == 1 && std::string_view(file) == "TEST.SON");
    check(std::string_view(path) == "C:\\*.SON");
    button = 0;
    input_test_event(input_key, 27, 0, 0);
    check(gem_disk_dialog(path, file, &button, false));
    check(button == 0 && std::string_view(file) == "TEST.SON");

    // A blank arrangement name must never reach the writer as just ".ARR".
    while (input_pop(&pending)) {}
    char arrange_path[128] = "C:\\*.ARR";
    file[0] = 0;
    input_test_event(input_key, '\r', 0, 0);
    input_test_event(input_key, 27, 0, 0);
    check(gem_disk_dialog(arrange_path, file, &button, true));
    check(button == 0 && file[0] == 0);
    be<OBJECT *> current{};
    check(rsrc_gaddr(0, 0, &current) == 1 && current == menu);
}

static void check_library(gem::Library id, int expected)
{
    gem::Resources library(id);
    check(library.tree_count() == static_cast<size_t>(expected));
    check(!library.tree(-1) && !library.tree(expected));
    if (library.tree_count() != static_cast<size_t>(expected))
        return;
    auto *end = library.tree(0) + library.object_count();
    for (int i = 0; i < expected; ++i) {
        auto *root = library.tree(i);
        auto *limit = i + 1 == expected ? end : library.tree(i + 1);
        for (auto *node = root; node < limit; ++node) {
            check(((node->ob_flags & 0x20) != 0) == (node + 1 == limit));
            for (short link : {short(node->ob_next), short(node->ob_head), short(node->ob_tail)})
                check(link >= -1 && link < limit - root);
        }
    }
}

int main()
{
    check_library(gem::Library::desktop, 17);
    check_library(gem::Library::panels, 32);
    check_library(gem::Library::about, 4);
    check_library(gem::Library::selector, 1);
    check_box_text();
    check_button_caption();
    OBJECT *tree = check_menu();
    check_alert();
    input_test_start();
    if (tree != nullptr) {
        check_input(tree);
        check_dialog();
        check_dialog_redraw();
        check_file_selector(tree);
    }
    return check_result("gem_check");
}
