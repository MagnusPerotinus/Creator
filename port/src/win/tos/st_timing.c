/* ST timing for loops that count calls instead of time (step 67). Several loops of the program poll the mouse
   without waiting and rely on the time the ST needs for each call: drag_list_item (0x103232) waits 651 vq_mouse calls
   (about 0.16 s) before a held click becomes a drag, wait_for_drag_button_change 170 calls for the second button, and
   transport_click_loop (0x11CB74) repeats a held value step as fast as objc_find, the step and the redraw allow. On a PC these
   calls take microseconds, so a drag started at once and a value ran away. st_time() charges the time a call
   took on the ST (8 MHz, TOS 1.04 estimates: AES/VDI trap and work) and sleeps when the program runs ahead of
   it; code that is already slower than the ST is not slowed down further. Only the AES/VDI calls these loops
   make are charged (vq_mouse, objc_find), so long computations (loading, transforms) keep the PC's speed.
   CREATOR_ST_TIMING = percent of the estimates (default 100; 0 = off, 200 = twice as slow). */
#include <chrono>
#include <cstdlib>

#include <windows.h>

#include "input.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr double percent = 100.0;
constexpr double microseconds_per_second = 1e6;
constexpr double milliseconds_per_second = 1000.0;
constexpr double idle_gap = 0.05;                 /* seconds behind the charged time: the program was idle */
constexpr double wait_from = 0.002;               /* seconds ahead of the ST from which the call waits */

struct TimingState {
    double scale = 1.0;                           /* 0 = off */
    bool started = false;
    Clock::time_point start;
    double owed = 0.0;                            /* ST time charged since start, in seconds */

    TimingState()
    {
        // NOLINTNEXTLINE(concurrency-mt-unsafe): read once, before any other thread changes the environment
        const char *text = std::getenv("CREATOR_ST_TIMING");
        if (text != nullptr) {
            scale = std::strtod(text, nullptr) / percent;
        }
    }
};

TimingState &timing()
{
    static TimingState state;
    return state;
}

}  // namespace

void st_time(unsigned microseconds)
{
    TimingState &state = timing();
    if (state.scale <= 0) {
        return;
    }
    const Clock::time_point now = Clock::now();
    if (!state.started) {
        state.started = true;
        timeBeginPeriod(1);                       /* Sleep(1) in about 1 ms */
        state.start = now;
    }
    double elapsed = std::chrono::duration<double>(now - state.start).count();
    if (elapsed - state.owed > idle_gap) {        /* the program was idle or slower: start a new period */
        state.start = now;
        state.owed = 0;
        elapsed = 0;
    }
    state.owed += microseconds * state.scale / microseconds_per_second;
    if (state.owed - elapsed >= wait_from) {      /* ahead of the ST by 2 ms or more: wait */
        Sleep(static_cast<DWORD>((state.owed - elapsed) * milliseconds_per_second));
    }
}
