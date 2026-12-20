/* Hidden runs wait for the real menu, file and redraw sequence. A title
   change only means that GEMDOS opened the file. The menu and file hooks
   below never send input, skip a dialog or modify the application. */
#include "script_wait.h"
#include "st_memory.h"
#include <string.h>
#include <windows.h>

/* Stages of the current request. Menu click: dropdown, move_item, highlight, click_item, selection.
   Load / save: menu, selector, (backup_prompt, confirm_backup,) opening, transferring, closing, then page
   (load, and startup from the beginning) or main_page (save), and complete. On page an open NOTEPAD is first
   closed through press_exit, exiting, release_exit, main_page. The *_item, *_exit and
   confirm_backup stages hand an action to the worker in script_wait; the others wait for the GEM thread. */
enum stage {
    idle, dropdown, move_item, highlight, click_item, selection,
    menu, menu_handler, selector, backup_prompt, confirm_backup, opening, transferring, closing,
    page, press_exit, exiting, release_exit, main_page, complete, failed
};

static const char *const waiting_for[] = {
    [idle] = "script operation", [menu] = "menu selection",
    [dropdown] = "menu opening", [highlight] = "menu highlight", [selection] = "mouse selection",
    [menu_handler] = "menu handler", [selector] = "file selector",
    [backup_prompt] = "backup prompt", [opening] = "song open", [transferring] = "song transfer",
    [closing] = "song close", [page] = "song page", [exiting] = "NOTEPAD exit", [main_page] = "main page"
};

/* One script worker per process. Its synchronization objects must survive
   quick_exit, just like the input queue. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static bool enabled;  /* Set on the GEM thread before starting the script worker. */
static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE changed = CONDITION_VARIABLE_INIT;
static struct {
    enum script_operation operation;
    enum stage stage;
    const char *name;  /* Borrowed until the worker receives the result. */
    const char *error;
    long handle;
    int menu_item;
    enum script_click_mode click_mode;
} request;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

void script_wait_enable(void)
{
    enabled = true;
}

static void fail(const char *reason)
{
    request.error = reason;
    request.stage = failed;
    WakeConditionVariable(&changed);
}

/* Exercise GEM hit testing. Click an enabled item only once highlighted.
   A disabled item must dismiss the menu without sending MN_SELECTED. */
void script_begin_click(int item, enum script_click_mode mode)
{
    AcquireSRWLockExclusive(&lock);
    request.menu_item = item;
    request.click_mode = mode;
    request.stage = dropdown;
    ReleaseSRWLockExclusive(&lock);
}

void script_menu_hover(int item, bool disabled)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == dropdown) {
        request.stage = move_item;
        WakeConditionVariable(&changed);
    } else if (request.stage == highlight && item >= 0) {
        if (item != request.menu_item) {
            fail("wrong menu item highlighted");
        } else if (disabled != (request.click_mode == script_disabled)) {
            fail("unexpected menu enable state");
        } else {
            request.stage = click_item;
            WakeConditionVariable(&changed);
        }
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_menu_clicked(int item)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == selection) {
        int expected = request.click_mode == script_disabled ? -1 : request.menu_item;
        if (item != expected) {
            fail("wrong menu item selected");
        } else if (request.click_mode == script_finish) {
            request.stage = menu_handler;
        } else {
            request.stage = complete;
            WakeConditionVariable(&changed);
        }
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_begin(enum script_operation operation, const char *name)
{
    AcquireSRWLockExclusive(&lock);
    request.operation = operation;
    request.name = name;
    request.error = NULL;
    request.stage = operation == script_startup ? page : menu;
    if (operation != script_startup && (!name || !*name))
        fail(operation == script_menu ? "missing menu name" : "missing CREATOR_FSEL");
    ReleaseSRWLockExclusive(&lock);
}

/* Arm the next stage before returning to the worker. A fast application
   can acknowledge a press or a key before the worker calls wait again. */
enum script_action script_wait(unsigned timeout_ms, const char **error)
{
    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    enum script_action action = script_failed;
    AcquireSRWLockExclusive(&lock);
    for (;;) {
        if (request.stage == move_item) {
            request.stage = highlight;
            action = script_move_item;
        } else if (request.stage == click_item) {
            request.stage = selection;
            action = script_click_item;
        } else if (request.stage == press_exit) {
            request.stage = exiting;
            action = script_press_exit;
        } else if (request.stage == release_exit) {
            request.stage = main_page;
            action = script_release_exit;
        } else if (request.stage == confirm_backup) {
            request.stage = opening;
            action = script_confirm_backup;
        } else if (request.stage == complete) {
            action = script_ready;
            request.stage = idle;
        } else if (request.stage == failed) {
            *error = request.error;
        } else {
            ULONGLONG now = GetTickCount64();
            if (now >= deadline)
                fail(waiting_for[request.stage]);
            else if (!SleepConditionVariableSRW(&changed, &lock, (DWORD)(deadline - now), 0) &&
                     GetLastError() != ERROR_TIMEOUT)
                fail("script synchronization");
            /* Recheck the stage even after a timeout. The action may have
               arrived while the worker was reacquiring the lock. */
            continue;
        }
        break;
    }
    ReleaseSRWLockExclusive(&lock);
    return action;
}

void script_menu_selected(const char *text, bool found)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == menu) {
        const char *wanted = request.operation == script_load ? "Load Song" : "Save Song";
        if (request.operation == script_menu)
            wanted = request.name;
        if (!found || strcmp(text, wanted) || !st_word(st_menus_enabled_word))
            fail("wrong or unavailable menu item");
        else
            request.stage = request.operation == script_menu ? menu_handler : selector;
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_menu_returned(void)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == menu_handler)
        request.stage = main_page;
    ReleaseSRWLockExclusive(&lock);
}

void script_file_selected(const char *filename, bool accepted)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == selector) {
        if (!accepted || _stricmp(request.name, filename))
            fail("file selection cancelled or changed");
        else
            request.stage = request.operation == script_save_backup ? backup_prompt : opening;
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_alert(const char *text, int default_button)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    /* the file selector's overwrite alert; its default (3rd) button is RENAME; Return chooses it */
    if (request.stage == backup_prompt && default_button == 3 && text &&
        strstr(text, "FILE EXISTS!") && strstr(text, "[Cancel|Delete|RENAME]")) {
        request.stage = confirm_backup;
        WakeConditionVariable(&changed);
    } else if (request.stage != idle && request.stage != failed && request.stage != complete) {
        fail("unexpected alert");
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_song_opened(const char *filename, long handle, bool writing)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == backup_prompt) {
        fail("expected an existing song and backup prompt");
    } else if (request.stage == opening) {
        if (_stricmp(request.name, filename) || writing != (request.operation != script_load)) {
            fail("wrong song or access mode");
        } else {
            request.handle = handle;
            request.stage = transferring;
        }
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_transfer(long handle, long requested, long transferred, bool writing)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == transferring && request.handle == handle) {
        if (requested <= 0 || requested != transferred || writing != (request.operation != script_load))
            fail("incomplete song transfer");
        else
            request.stage = closing;
    }
    ReleaseSRWLockExclusive(&lock);
}

void script_file_closed(long handle, bool success)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if ((request.stage == transferring || request.stage == closing) && request.handle == handle) {
        if (!success || request.stage != closing)
            fail("song closed without a complete transfer");
        else
            request.stage = request.operation == script_load ? page : main_page;
    }
    ReleaseSRWLockExclusive(&lock);
}

static bool notepad_open(void)
{
    /* notepad_dialog uses resource -12, index 12 in the dialog table. */
    enum { notepad = 12, pointer_bytes = 4 };
    uint32_t tree = be_read32(atari_mem + st_dialog_trees_byte + notepad * pointer_bytes);
    return st_word(st_dialog_depth_word) == 1 && tree && be_read32(atari_mem + st_page_tree_ptr) == tree;
}

/* Called at evnt_multi with no pending GEM messages and the mouse up.
   For a load, the selector's WM_REDRAW must have run before this point. */
void script_page_ready(void)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == page && notepad_open()) {
        request.stage = press_exit;
        WakeConditionVariable(&changed);
    } else if ((request.stage == main_page || request.stage == page) &&
               st_word(st_menus_enabled_word) && !st_word(st_screen_mode_word) && !st_word(st_key_pending_word) &&
               !st_word(st_dialog_depth_word) && !st_word(st_redraw_depth_word) &&
               st_word(st_main_window_word) == st_word(st_top_window_word) && st_word(st_main_window_word)) {
        request.stage = complete;
        WakeConditionVariable(&changed);
    }
    ReleaseSRWLockExclusive(&lock);
}

/* run_dialog_on_screen releases its mouse lock when the field page
   returns, before waiting for the physical button to come up. */
void script_page_unlocked(void)
{
    if (!enabled)
        return;
    AcquireSRWLockExclusive(&lock);
    if (request.stage == exiting && notepad_open()) {
        request.stage = release_exit;
        WakeConditionVariable(&changed);
    }
    ReleaseSRWLockExclusive(&lock);
}
