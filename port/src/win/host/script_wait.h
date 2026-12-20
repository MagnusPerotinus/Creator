/* Handshake between the hidden input script and Creator's GEM thread.
   Only the GEM thread reads application memory. */
#ifndef CREATOR_SCRIPT_WAIT_H
#define CREATOR_SCRIPT_WAIT_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The enums are shared with the C17 implementation. */
// NOLINTBEGIN(cppcoreguidelines-use-enum-class)
/* script_save_new expects a new file; script_save_backup expects the "FILE EXISTS!" alert and confirms it. */
enum script_operation { script_startup, script_menu, script_load, script_save_new, script_save_backup };
/* script_select: done once the item is selected; script_disabled: the item must be disabled and the menu
   closes without a selection; script_finish: also wait until the menu handler returns to the main page. */
enum script_click_mode { script_select, script_disabled, script_finish };
/* What the script worker must do next; script_ready = the operation is done. */
enum script_action {
    script_move_item, script_click_item, script_press_exit, script_release_exit,
    script_confirm_backup, script_ready, script_failed
};
// NOLINTEND(cppcoreguidelines-use-enum-class)

void script_wait_enable(void);
void script_begin_click(int item, enum script_click_mode mode);
void script_begin(enum script_operation operation, const char *name);
enum script_action script_wait(unsigned timeout_ms, const char **error);

/* Observations from the application thread, in normal event order. */
void script_menu_selected(const char *request, bool found);
void script_menu_returned(void);
void script_menu_hover(int item, bool disabled);
void script_menu_clicked(int item);
void script_file_selected(const char *filename, bool accepted);
void script_alert(const char *text, int default_button);
void script_song_opened(const char *filename, long handle, bool writing);
void script_transfer(long handle, long requested, long transferred, bool writing);
void script_file_closed(long handle, bool success);
void script_page_ready(void);
void script_page_unlocked(void);

#ifdef __cplusplus
}
#endif
#endif
