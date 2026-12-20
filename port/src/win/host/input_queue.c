/* The input the program sees: the mouse state, a queue of button changes and keys for the AES, and
   keyboard macros. The window (screen_window.c) and test scripts (input_script.c) feed it. */
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "creator.h"
#include "input.h"
#include "stubs.h"

namespace {

constexpr std::size_t queue_limit = 128;          /* events arriving while the queue is full are dropped */
constexpr int start_x = 320;                      /* the pointer starts in the middle of the screen */
constexpr int start_y = 200;
constexpr std::uint32_t loader_buttons_address = 0x4A0DC;   /* svc 0x12 block (0x4A02E) + 0xAE */
constexpr int left_button = 1;
constexpr int right_button = 2;
constexpr int alternate_key = 8;
constexpr int shift_keys_mask = 15;

/* Macros (manual 3.2.1). On the ST the loader records them in its keyboard and AES hooks, which the port does
   not have, so they are done here, as the manual describes them: Alternate + Spacebar starts recording (the
   screen is shown inverted), the next key is the trigger, the keys and clicks after it (with the pointer
   position) are the macro, Alternate + Spacebar ends it. The trigger key then replays it, with the recorded
   pauses (at most 0.5 s each). */
constexpr int macro_key = 0x3920;                 /* Alternate + Spacebar */
constexpr int key_scan_mask = 0xFF00;
constexpr std::size_t macro_count = 32;           /* when all slots are used, the last one is recorded over */
constexpr std::size_t macro_steps = 256;          /* further steps of a long macro are carried out, not recorded */
constexpr DWORD macro_pause_limit = 500;           /* milliseconds */

struct MacroStep {
    int type = 0;
    int value = 0;
    int x_position = 0;
    int y_position = 0;
    int shift = 0;
    DWORD pause = 0;
};

struct Macro {
    int trigger = 0;
    int trigger_shift = 0;
    std::vector<MacroStep> steps;
};

class Input {
public:
    void start()
    {
        const std::scoped_lock lock(mutex_);
        started_ = true;
    }

    [[nodiscard]] bool started() const { return started_; }

    std::optional<InputEvent> next()
    {
        const std::scoped_lock lock(mutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        InputEvent event = queue_.front();
        queue_.pop_front();
        return event;
    }

    bool wait(unsigned long milliseconds)
    {
        if (!started_) {
            return false;
        }
        std::unique_lock lock(mutex_);
        if (!woken_) {
            if (milliseconds == INFINITE) {
                wake_.wait(lock, [this] { return woken_; });
            } else {
                wake_.wait_for(lock, std::chrono::milliseconds(milliseconds), [this] { return woken_; });
            }
        }
        woken_ = false;
        return true;
    }

    void wake()
    {
        {
            const std::scoped_lock lock(mutex_);
            woken_ = true;
        }
        wake_.notify_all();
    }

    void push(int type, int value)                 /* into the queue (a macro step or a direct event) */
    {
        if (type == input_button) {
            set_loader_buttons(value);
        }
        {
            const std::scoped_lock lock(mutex_);
            if (queue_.size() < queue_limit) {
                queue_.push_back({ type, value, mouse_x_, mouse_y_, buttons_, shift_, GetTickCount() });
            }
        }
        wake();
    }

    void from_user(int type, int value)            /* through the macro recorder */
    {
        if (!macro_filter(type, value)) {
            push(type, value);
        }
    }

    [[nodiscard]] MouseState mouse() const { return { mouse_x_, mouse_y_, buttons_, shift_ }; }
    void set_mouse(int x_position, int y_position) { mouse_x_ = x_position; mouse_y_ = y_position; }
    void set_buttons(int buttons) { buttons_ = buttons; }
    void set_shift(int shift) { shift_ = shift; }
    [[nodiscard]] bool recording() const { return recording_ >= 0; }

private:
    /* The loader keeps the mouse buttons itself (from the keyboard processor): bit 1 = left, bit 0 = right;
       read_mouse (0x12EB96) takes the buttons from there, not from vq_mouse. */
    static void set_loader_buttons(int buttons)
    {
        loader_uword(loader_buttons_address) =
            static_cast<std::uint16_t>(((buttons & left_button) != 0 ? 2 : 0) | ((buttons & right_button) != 0 ? 1 : 0));
    }

    void play(std::size_t index)                   /* a macro's steps, with their pauses (own thread) */
    {
        const std::vector<MacroStep> steps = macros_.at(index).steps;
        for (const MacroStep &step : steps) {
            Sleep(std::min(step.pause, macro_pause_limit));
            mouse_x_ = step.x_position;
            mouse_y_ = step.y_position;
            const int saved_shift = shift_;
            shift_ = step.shift;
            if (step.type == input_button) {
                buttons_ = step.value;
            }
            push(step.type, step.value);
            shift_ = saved_shift;
        }
        playing_ = false;
    }

    bool macro_filter(int type, int value)         /* true: the event was taken by the macro function */
    {
        const bool alternate = (shift_ & alternate_key) != 0;
        if (type == input_key && (value & key_scan_mask) == (macro_key & key_scan_mask) && alternate) {
            toggle_recording();
            return true;
        }
        if (recording_ >= 0) {
            return record(type, value);
        }
        if (type == input_key && !playing_) {
            for (std::size_t index = 0; index < macro_count; index++) {
                const Macro &macro = macros_.at(index);
                if (macro.trigger == value && macro.trigger_shift == (shift_ & shift_keys_mask) && !macro.steps.empty()) {
                    playing_ = true;
                    std::thread([this, index] { play(index); }).detach();
                    return true;
                }
            }
        }
        return false;
    }

    void toggle_recording()
    {
        if (recording_ >= 0) {                     /* end recording */
            Macro &macro = macros_.at(static_cast<std::size_t>(recording_));
            if (wants_trigger_) {
                macro.trigger = 0;
            }
            log_note("macro {}: {} steps for key 0x{:04X}", recording_, macro.steps.size(), macro.trigger);
            recording_ = -1;
        } else {
            std::size_t free_slot = 0;
            while (free_slot < macro_count - 1 && macros_.at(free_slot).trigger != 0) {
                free_slot++;
            }
            recording_ = static_cast<int>(free_slot);
            wants_trigger_ = true;
        }
        screen_invalidate();                       /* shown inverted while recording */
    }

    bool record(int type, int value)               /* true: taken (the trigger key); false: recorded and carried out */
    {
        Macro &macro = macros_.at(static_cast<std::size_t>(recording_));
        if (wants_trigger_) {
            if (type != input_key) {
                return true;                       /* clicks before the trigger key are ignored */
            }
            for (std::size_t index = 0; index < macro_count; index++) {   /* the same trigger again replaces the old macro */
                Macro &other = macros_.at(index);
                if (static_cast<int>(index) != recording_ && other.trigger == value && other.trigger_shift == (shift_ & shift_keys_mask)) {
                    other.trigger = 0;
                }
            }
            macro.trigger = value;
            macro.trigger_shift = shift_ & shift_keys_mask;
            macro.steps.clear();
            wants_trigger_ = false;
            last_time_ = GetTickCount();
            return true;
        }
        if (macro.steps.size() < macro_steps) {
            const DWORD now = GetTickCount();
            macro.steps.push_back({ type, value, mouse_x_, mouse_y_, shift_, now - last_time_ });
            last_time_ = now;
        }
        return false;
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    bool woken_ = false;
    std::deque<InputEvent> queue_;
    std::atomic<bool> started_ = false;
    std::atomic<int> mouse_x_ = start_x;
    std::atomic<int> mouse_y_ = start_y;
    std::atomic<int> buttons_ = 0;
    std::atomic<int> shift_ = 0;
    std::array<Macro, macro_count> macros_{};
    int recording_ = -1;                            /* -1 off, else the macro being recorded */
    bool wants_trigger_ = false;
    DWORD last_time_ = 0;
    std::atomic<bool> playing_ = false;
};

Input &input()
{
    static Input state;
    return state;
}

}  // namespace

std::optional<InputEvent> input_next() { return input().started() ? input().next() : std::nullopt; }
MouseState input_mouse() { return input().mouse(); }
bool input_wait(unsigned long milliseconds) { return input().wait(milliseconds); }
bool input_available() { return input().started(); }
void input_start_window() { input().start(); }
void input_test_start() { input().start(); }
void input_from_window(int type, int value) { input().from_user(type, value); }
void input_set_mouse(int x_position, int y_position) { input().set_mouse(x_position, y_position); }
void input_set_buttons(int buttons) { input().set_buttons(buttons); }
void input_set_shift(int shift) { input().set_shift(shift); }
void input_wake() { input().wake(); }
bool screen_macro_recording() { return input().recording(); }

void input_test_event(int type, int value, int x_position, int y_position)
{
    input().set_mouse(x_position, y_position);
    if (type == input_button) {
        input().set_buttons(value);
    }
    if (type != input_move) {
        input().from_user(type, value);
    }
}

/* Next button press or key (alerts): false without a window. */
bool screen_wait_input(int *x_position, int *y_position, int *key)
{
    constexpr int ascii_mask = 0xFF;
    for (;;) {
        while (const std::optional<InputEvent> event = input_next()) {
            if ((event->type == input_button && event->value != 0) || event->type == input_key) {
                *x_position = event->x_position;
                *y_position = event->y_position;
                *key = event->type == input_key ? (event->value & ascii_mask) : 0;
                return true;
            }
        }
        if (!input_wait(INFINITE)) {
            return false;
        }
    }
}
