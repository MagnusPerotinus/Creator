/* Input from the screen window (screen_window.c) or a test script (input_script.c) for the AES (gem_events.c,
   gem_objects.c, gem_windows.c): the mouse state and a queue of button changes and keys (input_queue.c). */
#ifndef INPUT_H
#define INPUT_H

#include <optional>

inline constexpr int input_move = 0;      /* only the mouse moved (scripts) */
inline constexpr int input_button = 1;    /* value = the new button state (1 left, 2 right) */
inline constexpr int input_key = 2;       /* value = scan << 8 | ascii */

struct InputEvent {
    int type = input_move;
    int value = 0;
    int x_position = 0;                            /* mouse position in ST pixels */
    int y_position = 0;
    int buttons = 0;
    int shift = 0;                        /* Kbshift bits: 1 right shift, 2 left shift, 4 Control, 8 Alternate */
    unsigned long time = 0;               /* GetTickCount */
};

struct MouseState {
    int x_position = 0;
    int y_position = 0;
    int buttons = 0;
    int shift = 0;
};

std::optional<InputEvent> input_next();            /* the next queued event, if any */
MouseState input_mouse();                          /* where the mouse is now */
bool input_wait(unsigned long milliseconds);       /* waits for input; false without a window */
bool input_available();                            /* a window or a script delivers input */
bool screen_wait_input(int *x_position, int *y_position, int *key);  /* next button press or key (alerts) */
void input_test_start();                           /* tests and scripts: input without a window */
void input_test_event(int type, int value, int x_position, int y_position);   /* type input_move: only move the mouse */
void st_time(unsigned microseconds);               /* st_timing.c: the time a call took on the ST */

/* for the window (screen_window.c) */
void input_start_window();
void input_from_window(int type, int value);      /* through the macro recorder */
void input_set_mouse(int x_position, int y_position);
void input_set_buttons(int buttons);
void input_set_shift(int shift);
void input_wake();                                 /* movement: wakes waits for mouse rectangles */
bool screen_macro_recording();
void screen_invalidate();                          /* screen_window.c: redraw soon */

/* the older pointer forms, for callers not converted yet */
inline bool input_pop(InputEvent *event)
{
    const std::optional<InputEvent> next = input_next();
    if (next) {
        *event = *next;
    }
    return next.has_value();
}
inline void input_state(int *x_position, int *y_position, int *buttons, int *shift)
{
    const MouseState mouse = input_mouse();
    *x_position = mouse.x_position;
    *y_position = mouse.y_position;
    *buttons = mouse.buttons;
    *shift = mouse.shift;
}
inline constexpr int INPUT_BUTTON = input_button;   // NOLINT(readability-identifier-naming): until gem_* are converted
inline constexpr int INPUT_KEY = input_key;         // NOLINT(readability-identifier-naming): until gem_* are converted

#endif
