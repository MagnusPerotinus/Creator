/* Replay GEM and GEMDOS observations without a window or disk.
   A zero deadline checks the precise stage where a stalled run stops. */
#include "../src/win/host/script_wait.h"
#include "st_memory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): isolated ST memory for this test
unsigned char atari_mem[0x40000];
static const char name[] = "AUTOLOAD.SON";
static const char backup[] = "[2][FILE EXISTS!|RENAME old to AUTOLOAD.BON][Cancel|Delete|RENAME]";

static void expect(enum script_action expected, const char *reason)
{
    const char *error = NULL;
    enum script_action action = script_wait(0, &error);
    if (action != expected || (reason && (!error || strcmp(error, reason)))) {
        fprintf(stderr, "Expected %d (%s), got %d (%s)\n", expected, reason ? reason : "",
                action, error ? error : "");
        exit(EXIT_FAILURE);
    }
}

static void select_song(enum script_operation operation)
{
    script_begin(operation, name);
    script_menu_selected(operation == script_load ? "Load Song" : "Save Song", true);
    script_file_selected(name, true);
}

static void transfer(bool writing)
{
    script_song_opened(name, 19, writing);
    script_transfer(19, 256, 256, writing);
    script_file_closed(19, true);
}

static void startup(void)
{
    script_begin(script_startup, NULL);
    st_put_word(st_dialog_depth_word, 1);
    st_put_long(st_page_tree_ptr, 0x123456);
    be_write32(atari_mem + st_dialog_trees_byte + 12 * 4, 0x123456);
    script_page_ready();
    expect(script_press_exit, NULL);
    script_page_unlocked();
    expect(script_release_exit, NULL);
    st_put_word(st_dialog_depth_word, 0);
    script_page_ready();
    expect(script_failed, "main page"); /* menus still disabled */

    st_put_word(st_menus_enabled_word, 1);
    script_begin(script_startup, NULL);
    st_put_word(st_screen_mode_word, 1);
    script_page_ready();
    expect(script_failed, "song page"); /* transport update still pending */
    st_put_word(st_screen_mode_word, 0);
    script_begin(script_startup, NULL);
    script_page_ready();
    expect(script_ready, NULL);
}

static void mouse_menu(void)
{
    script_begin_click(75, script_select);
    script_menu_hover(-1, false);
    expect(script_move_item, NULL);
    script_menu_hover(75, false);
    expect(script_click_item, NULL);
    script_menu_clicked(75);
    expect(script_ready, NULL);

    script_begin_click(75, script_select);
    script_menu_hover(-1, false);
    expect(script_move_item, NULL);
    script_menu_hover(76, false);
    expect(script_failed, "wrong menu item highlighted");

    script_begin_click(75, script_select);
    script_menu_hover(-1, false);
    expect(script_move_item, NULL);
    script_menu_hover(75, false);
    expect(script_click_item, NULL);
    script_menu_clicked(-1);
    expect(script_failed, "wrong menu item selected");

    script_begin_click(158, script_disabled);
    script_menu_hover(-1, false);
    expect(script_move_item, NULL);
    script_menu_hover(158, true);
    expect(script_click_item, NULL);
    script_menu_clicked(-1);
    expect(script_ready, NULL);

    script_begin_click(158, script_disabled);
    script_menu_hover(-1, false);
    expect(script_move_item, NULL);
    script_menu_hover(158, false);
    expect(script_failed, "unexpected menu enable state");

    script_begin_click(158, script_finish);
    script_menu_hover(-1, false);
    expect(script_move_item, NULL);
    script_menu_hover(158, false);
    expect(script_click_item, NULL);
    script_menu_clicked(158);
    script_menu_returned();
    script_page_ready();
    expect(script_ready, NULL);
}

static void commands(void)
{
    script_begin(script_menu, "Force Legato");
    script_menu_selected("Force Legato", true);
    script_page_ready();
    expect(script_failed, "menu handler");
    script_begin(script_menu, "Force Legato");
    script_menu_selected("Force Legato", true);
    script_menu_returned();
    script_page_ready();
    expect(script_ready, NULL);

    /* Startup or a previous successful operation cannot satisfy another load. */
    select_song(script_load);
    transfer(false);
    script_page_ready();
    expect(script_ready, NULL);
    script_begin(script_load, name);
    script_menu_selected("Load Song", true);
    script_page_ready();
    expect(script_failed, "file selector");
    script_begin(script_load, name);
    script_menu_selected("Load Song", false);
    expect(script_failed, "wrong or unavailable menu item");
    script_begin(script_load, name);
    script_menu_selected("Load Song", true);
    script_file_selected("ROLAND.SON", true);
    expect(script_failed, "file selection cancelled or changed");
    script_begin(script_load, name);
    script_menu_selected("Load Song", true);
    script_file_selected(name, false);
    expect(script_failed, "file selection cancelled or changed");
}

static void files(void)
{
    select_song(script_load);
    script_song_opened(name, 19, false);
    script_transfer(20, 256, 256, false);
    script_file_closed(20, true);
    script_page_ready();
    expect(script_failed, "song transfer");
    select_song(script_load);
    script_song_opened(name, 19, false);
    script_transfer(19, 256, 255, false);
    expect(script_failed, "incomplete song transfer");
    select_song(script_save_new);
    script_song_opened(name, 19, true);
    script_transfer(19, 256, 256, true);
    script_file_closed(19, false);
    expect(script_failed, "song closed without a complete transfer");

    select_song(script_save_new);
    script_alert(backup, 3);
    expect(script_failed, "unexpected alert");
    select_song(script_save_backup);
    script_alert(backup, 2);
    expect(script_failed, "unexpected alert");
    select_song(script_save_backup);
    script_alert(backup, 3);
    expect(script_confirm_backup, NULL);
    transfer(true);
    script_page_ready();
    expect(script_ready, NULL);

    select_song(script_save_new);
    transfer(true);
    st_put_word(st_redraw_depth_word, 1);
    script_page_ready();
    expect(script_failed, "main page");
}

int main(void)
{
    script_wait_enable();
    st_put_word(st_main_window_word, 1);
    st_put_word(st_top_window_word, 1);
    startup();
    mouse_menu();
    commands();
    files();
    puts("Script menu, file, NOTEPAD and redraw checks passed");
    return 0;
}
