/* Sequencer clock of the C-Lab loader, translated from the loader's 68000 code (CREATOR.PRG;
   addresses in the comments, disassembly in Git 97c9a05:creator-work/logs/step43-clock-asm.txt and -asm2.txt).

   On the ST the clock is MFP Timer A: svc 0x13 installs the interrupt routine with Xbtimer, svc 0x37 sets the
   timer's prescaler and count (MFP registers 0xFFFA19 / 0xFFFA1F) and the scale 0x4A0D4. Every timer
   interrupt adds the step 0x4A0BE (from the tempo, FUN_00047266 set_rate_from_tempo) to the 16-bit phase
   0x4A0C2; each carry is one sequencer tick (192 per quarter note): the song position (LOADER_VARS 0x10) moves on and the play
   routine runs. Tempo 120.00 (12000) with the internal timer (153600 Hz / 110) gives 384 ticks a second.

   Here a thread replaces the timer: it counts the interrupts that are due from the timer's rate and runs them
   with interrupt_lock held (the lock stands for the 68000's interrupt mask). The play routine (0x45C10 to
   0x463B4: events out, count-in, MIDI clock) is play_routine.c; the Unitor/Export polling of the external-sync
   routine (0x458AE) is dropped - no such hardware.

   (The three flags tested with "btst #n,(d16,PC)": the displacement follows the bit number, so the address is
   instruction + 4 + d16: hold 0x4A030, tempo following 0x49F93, run 0x4A032.) */
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <thread>

#include <windows.h>
#include <mmsystem.h>

#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

void sound_chip_click(unsigned char period);      /* sound_chip.c: tone period, envelope started */
void recorder_tempo_event(unsigned char *event);  /* recorder.c: FUN_000484CA */
void recorder_tempo_changed();                    /* recorder.c: 0x484A6 */
void song_memory_refresh_end();                   /* song_memory.c: 0x465BC */
int record_state();                               /* recorder.c: FUN_000465F8 */
void tempo_list_follow();                         /* tempo_list.c: FUN_000486CE */
void play_routine();                              /* play_routine.c: 0x45C10-0x463B4 */

void interrupt_lock();
void interrupt_unlock();
void timer_a_interrupt();
double timer_a_rate();

namespace {

namespace var = loader_var;

enum class TimerRoutine { none, internal, external };   /* 0x459E6 / 0x458AE */

/* MFP Timer A and the thread that stands in for it */
struct ClockState {
    std::recursive_mutex interrupts;              /* held while an "interrupt" runs or is masked */
    std::atomic<unsigned> timer_control{0};       /* TACR: 0 = stopped, 1-7 = prescaler */
    std::atomic<unsigned> timer_data{0};          /* TADR: 0 = 256 */
    std::atomic<TimerRoutine> timer_routine{TimerRoutine::none};
    std::atomic<bool> manual{false};              /* tests run the interrupts themselves */
    std::atomic<bool> thread_started{false};
    std::atomic<bool> system_timers_started{false};
};

ClockState &clock_state()
{
    static ClockState state;
    return state;
}

constexpr double mfp_clock = 2457600.0;           /* MFP timer input, Hz */
constexpr double max_catch_up = 0.1;              /* seconds of interrupts run at most after a stall */
constexpr unsigned timer_data_full = 256;
constexpr unsigned byte_mask = 0xFF;
constexpr unsigned word_mask = 0xFFFF;
constexpr unsigned carry_limit = 0xFFFF;          /* phase + step above this: a tick */

/* tempo (BPM * 100) */
constexpr int tempo_max = 25000;
constexpr unsigned tempo_min = 2500;              /* below it the clock runs at tempo_default */
constexpr unsigned tempo_default = 12000;
constexpr unsigned tempo_double_max = 14400;      /* double rate: above it two ticks per carry */
constexpr unsigned tempo_scale_divisor = 10000;
constexpr unsigned tempo_low = 3000;              /* below it the song's own tempo is taken again */
constexpr std::size_t song_tempo_offset = 0x3F0;  /* song header long: tempo * 10000 */
constexpr std::uint32_t song_tempo_factor = 100;

/* run_flags */
constexpr unsigned run_bit = 0x01;
constexpr unsigned run_at_clock_bit = 0x40;       /* the song starts with the next MIDI clock */
/* clock_flags (the sync mode) */
constexpr unsigned follow_bit = 0x01;             /* tempo following */
constexpr unsigned midi_clock_bit = 0x02;
constexpr unsigned sync_position_bit = 0x04;
constexpr unsigned note_steps_bit = 0x10;         /* notes from MIDI in are outside steps */
constexpr unsigned slow_down_bits = 0x12;
constexpr unsigned timer_table_bit = 0x20;
constexpr unsigned position_only_bit = 0x80;      /* start/stop only move the sync position */
constexpr unsigned mode_clock_sync = 0x84;
constexpr unsigned mode_tempo_list = 0x05;
constexpr unsigned mode_record_tempo = 0xA3;
constexpr unsigned mode_sync_tempo = 0xB1;
/* sync_state */
constexpr unsigned sync_runs_bit = 0x01;
constexpr unsigned sync_start_bits = 0x03;        /* runs, new position */
constexpr unsigned sync_busy_bit = 0x04;
/* relocate_flags */
constexpr unsigned relocate_bit = 0x01;
constexpr unsigned locate_bit = 0x02;
constexpr unsigned locate_request = relocate_bit | locate_bit;
/* tempo_options */
constexpr unsigned one_tick_bit = 0x02;           /* an outside step moves one tick only */

constexpr unsigned char click_follow = 0x2B;      /* sound chip periods of the clicks */
constexpr unsigned char click_note = 0x1B;
constexpr unsigned follow_total_step = 8;
constexpr unsigned shift_mask = 15;
constexpr unsigned note_count_step = 7;
constexpr std::uint32_t tap_timeout = 350;        /* 200 Hz ticks: more than 1.75 s between taps starts again */
constexpr std::uint32_t tap_tempo_factor = 6250;  /* ticks per 200 Hz tick to BPM * 100: 200 * 60 * 100 / 192 */
constexpr int slow_down_step = -0x20;
constexpr unsigned early_clock_ticks = 3;
constexpr int early_clock_extra = 900;
constexpr int early_clock_step = 250;
constexpr int late_clock_step = 4;
constexpr int tempo_event_every = 5;              /* clocks between tempo events (mode 0xA3) */
constexpr int tempo_event_first = 6;
constexpr unsigned lag_limit_ticks = 3000;        /* pending ticks: too far behind */
constexpr int lag_restart = 0x300;                /* pending ticks left after a restart (a bar of 4/4) */
constexpr std::int32_t lag_relocate = 0x600;      /* song position this far ahead of the play position: locate */
constexpr int status_held = 4;                    /* status_word: a tick came while the clock was held */
constexpr int status_table_error = 0x28;

/* TOS system variables in low memory */
constexpr std::size_t hz_200_offset = 0x4BA;
constexpr std::size_t vbclock_offset = 0x462;
constexpr std::size_t frclock_offset = 0x466;
constexpr double hz_200_rate = 200.0;
constexpr double vbl_rate = 71.2;                 /* the monochrome monitor */

be<std::uint32_t> &sysvar_long(std::size_t offset)
{
    auto bytes = std::span(atari_sysvars).subspan(offset, sizeof(std::uint32_t));
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): big-endian ST system variable
    return *reinterpret_cast<be<std::uint32_t> *>(bytes.data());
}

std::uint32_t hz_200() { return sysvar_long(hz_200_offset); }

void add_word(std::uint32_t address, int delta)
{
    loader_word(address) = static_cast<std::int16_t>(loader_word(address) + delta);
}
void add_uword(std::uint32_t address, unsigned delta)
{
    loader_uword(address) = static_cast<std::uint16_t>(loader_uword(address) + delta);
}
void advance_song(std::uint32_t ticks)
{
    loader_long(var::song_position) = loader_long(var::song_position) + ticks;
}

void sequencer_tick();

void clock_thread_main()
{
    using clock = std::chrono::steady_clock;
    timeBeginPeriod(1);
    auto last = clock::now();
    double owed = 0.0;
    for (;;) {
        Sleep(1);
        const auto now = clock::now();
        const double seconds = std::chrono::duration<double>(now - last).count();
        last = now;
        interrupt_lock();
        const double rate = timer_a_rate();
        if (rate <= 0.0) {
            owed = 0.0;
        } else {
            owed += seconds * rate;
            if (owed > rate * max_catch_up) {
                owed = rate * max_catch_up;
            }
            for (; owed >= 1.0; owed -= 1.0) {
                timer_a_interrupt();
            }
        }
        interrupt_unlock();
    }
}

/* TOS system timers in low memory: _hz_200 (0x4BA, 200 Hz, Timer C) and the VBL counters _vbclock
   (0x462) and _frclock (0x466, 71.2 Hz on the monochrome monitor). The program reads _hz_200 for its
   double-click test (read_system_ticks (0x102FC8), poll_mouse_button_repeat (0x1035CA): two presses closer than
   double_click_ticks ticks); while it stood still every press after the start counted as a double click and the first
   click on a value was lost. Counted from the PC clock, so they never fall behind. */
void system_timers_main()
{
    using clock = std::chrono::steady_clock;
    constexpr DWORD update_ms = 5;
    timeBeginPeriod(1);
    const auto start = clock::now();
    for (;;) {
        Sleep(update_ms);
        const double seconds = std::chrono::duration<double>(clock::now() - start).count();
        const auto vbl = static_cast<std::uint32_t>(seconds * vbl_rate);
        sysvar_long(hz_200_offset) = static_cast<std::uint32_t>(seconds * hz_200_rate);
        sysvar_long(vbclock_offset) = vbl;
        sysvar_long(frclock_offset) = vbl;
    }
}

/* Xbtimer(0, control, data, routine) of the loader; routine none stops the timer. */
void set_timer_a(unsigned control, unsigned data, TimerRoutine routine)
{
    ClockState &state = clock_state();
    interrupt_lock();
    state.timer_control = control;
    state.timer_data = data & byte_mask;
    state.timer_routine = routine;
    interrupt_unlock();
    if (routine != TimerRoutine::none && !state.manual && !state.thread_started.exchange(true)) {
        std::thread(clock_thread_main).detach();
    }
}

/* ---- tempo ---- */

void set_rate_from_tempo()                        /* FUN_00047266 */
{
    int tempo = loader_word(var::tempo);
    if (tempo < 0) {
        tempo = 0;
    }
    if (tempo > tempo_max) {
        tempo = tempo_max;
    }
    loader_word(var::tempo) = static_cast<std::int16_t>(tempo);
    auto rate = static_cast<unsigned>(tempo);
    if (rate < tempo_min) {
        rate = tempo_default;                     /* (the stored tempo stays) */
    }
    loader_word(var::two_ticks) = 0;
    if (loader_word(var::double_rate) != 0) {
        if (rate <= tempo_double_max) {
            rate += rate;                         /* twice the phase step, one tick per carry */
        } else {
            loader_word(var::two_ticks) = 1;      /* the phase step would overflow: two ticks per carry */
        }
    }
    loader_uword(var::phase_step) = static_cast<std::uint16_t>(rate * loader_uword(var::tempo_scale) / tempo_scale_divisor);
}

void change_tempo(int delta)                      /* FUN_00047258 / FUN_00047260 */
{
    add_word(var::tempo, delta);
    set_rate_from_tempo();
}

void record_tempo_change()                        /* FUN_00040F10: with external sync the change is recorded */
{
    if (loader_word(var::external_sync) == 0) {
        return;
    }
    if (loader_byte(var::clock_flags) != mode_sync_tempo) {
        recorder_tempo_changed();
    } else {
        recorder_tempo_event(nullptr);
    }
}

void song_tempo_if_low()                          /* FUN_00048AA6: below 30.00 the song's tempo again */
{
    if (loader_uword(var::tempo) < tempo_low && song::base() != nullptr) {
        loader_uword(var::tempo) = static_cast<std::uint16_t>(be_read32(song::at(song_tempo_offset)) / song_tempo_factor);
    }
}

/* the tempo change `steps` outside steps make, at most follow_limit */
unsigned follow_change(unsigned steps)
{
    const unsigned change = (steps << (loader_uword(var::follow_shift) & shift_mask)) & word_mask;
    const unsigned limit = loader_uword(var::follow_limit);
    return change > limit ? limit : change;
}

void follow_tempo(unsigned steps)                 /* FUN_00040EBC: outside steps adjust the tempo */
{
    add_uword(var::follow_total, steps + follow_total_step);
    if (loader_byte(var::follow_click) != 0) {
        sound_chip_click(click_follow);           /* (not while the floppy is busy: _flock 0x43E) */
    }
    const unsigned change = (steps << (loader_uword(var::follow_shift) & shift_mask)) & word_mask;
    if (change != 0) {
        change_tempo(static_cast<std::int16_t>(follow_change(steps)));
    }
    record_tempo_change();
}

/* ---- notes from MIDI in as outside steps (FUN_00040CB6, clock_note_step) ---- */

void step_done(unsigned steps, unsigned per_step)   /* 0x40EA2 */
{
    loader_word(var::follow_step) = 0;
    loader_uword(var::follow_count) = static_cast<std::uint16_t>(per_step);
    if (loader_word(var::tempo) == 0) {
        song_tempo_if_low();                      /* FUN_00048AA6 */
        set_rate_from_tempo();
        record_tempo_change();
    } else {
        follow_tempo(steps);
    }
}

void restart_taps(unsigned taps)                  /* 0x40D22 */
{
    loader_uword(var::taps_left) = static_cast<std::uint16_t>(taps);
    loader_long(var::first_tap) = hz_200();
    loader_long(var::last_tap) = hz_200();
}

/* the last tap: the tempo the taps gave goes into the clock and the song header. False when it is out of range
   (the song does not start). */
bool tempo_from_taps(unsigned taps, unsigned per_step)
{
    constexpr std::uint32_t never = 0x7FFFFFFFU;
    constexpr std::uint32_t jump_back = 0x7E000000U;

    const song::Event before(loader_pointer(var::write_pointer));
    song_memory_refresh_end();
    const song::Event after(loader_pointer(var::write_pointer));
    if (!(after == before) && before.valid()) {   /* the record buffer moved: a jump to the new one */
        before.next().set_raw(never);
        before.set_raw(jump_back);
        before.set_tail(1);
    }
    std::uint32_t beats = ((taps * per_step) & word_mask) * tap_tempo_factor;
    const std::uint32_t elapsed = (hz_200() - loader_long(var::first_tap)) & word_mask;
    if (elapsed == 0) {
        return false;
    }
    if (loader_word(var::double_rate) != 0) {
        beats >>= 1U;
    }
    std::uint32_t tempo = beats / elapsed;        /* divu.w: on overflow D1 keeps its low word */
    if (tempo > word_mask) {
        tempo = beats & word_mask;
    }
    if (tempo < tempo_min || tempo > static_cast<std::uint32_t>(tempo_max)) {
        return false;
    }
    loader_uword(var::tempo) = static_cast<std::uint16_t>(tempo);
    be_write32(song::at(song_tempo_offset), tempo * song_tempo_factor);
    set_rate_from_tempo();
    return true;
}

/* Stopped: the song starts at the first note, or after note_taps taps at the tempo they give */
void tap_start(unsigned per_step)
{
    const unsigned taps = loader_uword(var::note_taps);
    unsigned steps = 0;
    if (taps != 0) {
        if (loader_uword(var::taps_left) == 0) {
            restart_taps(taps);
            return;
        }
        steps = loader_uword(var::taps_left);     /* (D0 keeps the count before it goes down) */
        loader_uword(var::taps_left) = static_cast<std::uint16_t>(steps - 1);
        if (loader_uword(var::taps_left) != 0) {
            if (hz_200() - loader_long(var::last_tap) > tap_timeout) {   /* more than 1.75 s: count again */
                restart_taps(taps);
            } else {
                loader_long(var::last_tap) = hz_200();
            }
            return;
        }
        if (!tempo_from_taps(taps, per_step)) {
            loader_uword(var::taps_left) = 0;
            return;
        }
    }
    loader_word(var::follow_count) = 0;           /* 0x40DD4: run */
    loader_set_bits(var::run_flags, run_bit);
    step_done(steps, per_step);
}

/* Running: a note is the next outside step; the tempo follows how early or late it comes */
void running_step(unsigned per_step)
{
    const unsigned count = loader_uword(var::follow_count);   /* ticks still due before this step */
    if (count == 0) {
        step_done(0, per_step);
        return;
    }
    const unsigned window = loader_uword(var::follow_negative);
    if (loader_word(var::follow_negative) < 0) {
        advance_song(count);
        step_done(count, per_step);
        return;
    }
    const std::uint32_t step_start = loader_long(var::follow_position);
    const std::uint32_t since = loader_long(var::song_position) - step_start;
    loader_long(var::follow_position) = 0;
    if (since > window) {                         /* too late after the last step: early for the next */
        if (count < window) {
            loader_uword(var::follow_step) = static_cast<std::uint16_t>(count);
        }
        return;
    }
    if (!loader_has_bits(var::tempo_options, one_tick_bit)) {   /* back to where the step began */
        loader_long(var::song_position) = step_start;
        loader_long(var::play_position) = step_start;
        loader_uword(var::follow_count) = static_cast<std::uint16_t>(per_step);
    }
    loader_word(var::follow_step) = 0;
    add_uword(var::follow_total, since + follow_total_step);
    if (loader_byte(var::follow_click) != 0) {
        sound_chip_click(click_follow);           /* (not while the floppy is busy: _flock 0x43E) */
    }
    const unsigned change = follow_change(since & word_mask);
    change_tempo(static_cast<std::int16_t>(-static_cast<int>(change)));   /* the clock ran ahead of the note: slower */
    record_tempo_change();
}

/* ---- MIDI clock and start / continue / stop from MIDI in (0x48850, 0x489A6) ----

   clock_flags (0x49F93) says what the song follows: bit 1 MIDI clock (each F8 = clock_ticks ticks, counted
   down by the tick in follow_count; the tempo is pulled towards the clocks), bit 2 a sync position that
   grows by sync_step per clock and is looked up in the tempo list (tempo_list.c), bit 7 = start/stop only
   move the sync position. follow_spp (0x4A070) must be set for FA/FB/FC to act (it also allows the song
   position pointer, recorder.c). */

void advance_sync()
{
    loader_long(var::sync_position) = loader_long(var::sync_position) + loader_long(var::sync_step);
}

/* 0x48462: no MIDI clock sync - a clock moves the sync position */
void sync_position_clock(unsigned mode, unsigned char *write_at)
{
    if (!loader_has_bits(var::sync_state, sync_runs_bit)) {
        return;
    }
    if (mode == mode_clock_sync) {                /* 0x48474 */
        advance_sync();
        if (loader_has_bits(var::start_sent, 1)) {
            loader_clear_bits(var::start_sent, 1);
            recorder_tempo_event(write_at);       /* FUN_000484CE */
        }
    } else if ((mode & byte_mask) == mode_tempo_list) {   /* 0x486A4: along the tempo list */
        advance_sync();
        if (!loader_has_bits(var::sync_state, sync_busy_bit)) {
            tempo_list_follow();
        }
    }
}

void next_tick_now()
{
    loader_uword(var::phase) = static_cast<std::uint16_t>(1U - loader_uword(var::phase_step));
}

void midi_clock_in(unsigned char *write_at)       /* 0x48850 */
{
    if (loader_has_bits(var::run_flags, run_at_clock_bit)) {
        loader_clear_bits(var::run_flags, run_at_clock_bit);
        loader_set_bits(var::run_flags, run_bit);
    }
    const unsigned mode = loader_uword(var::sync_mode_word);
    if ((mode & midi_clock_bit) == 0) {
        sync_position_clock(mode, write_at);
        return;
    }
    if (loader_word(var::tempo) == 0) {
        song_tempo_if_low();
    }
    const unsigned count = loader_uword(var::follow_count);
    if (count != 0) {                             /* the clock came before its ticks were played: faster */
        if (loader_has_bits(var::run_flags, run_bit)) {
            advance_song(count);
        }
        if (count > early_clock_ticks) {
            add_word(var::tempo, early_clock_extra);
        }
        add_word(var::tempo, early_clock_step);
        set_rate_from_tempo();
        next_tick_now();
    } else if (static_cast<unsigned>(loader_uword(var::phase)) + loader_uword(var::phase_step) <= carry_limit) {
        next_tick_now();                          /* the next tick comes now */
        change_tempo(late_clock_step);            /* FUN_00047260 */
    }
    if (loader_byte(var::clock_flags) == mode_record_tempo && loader_has_bits(var::run_flags, run_bit)) {   /* 0x488D4 */
        add_word(var::tempo_event_wait, -1);
        if (loader_word(var::tempo_event_wait) < 0) {
            loader_word(var::tempo_event_wait) = tempo_event_every;
            recorder_tempo_event(nullptr);        /* FUN_000484CA */
        }
    }
    loader_uword(var::follow_count) = loader_uword(var::clock_ticks).get();
    if (loader_word(var::double_rate) != 0) {
        add_uword(var::follow_count, loader_uword(var::clock_ticks));
    }
}

void midi_start_in(bool from_start)               /* 0x489D0 (FA) / 0x48A5A (FB) */
{
    const unsigned mode = loader_uword(var::sync_mode_word);
    if ((mode & sync_position_bit) != 0) {        /* sync position: from 0 (FA) or where it is (FB) */
        if (from_start) {
            loader_long(var::sync_position) = 0;
        }
        loader_set_bits(var::sync_state, from_start ? sync_start_bits : sync_runs_bit);
        if ((mode & position_only_bit) == 0) {
            loader_set_bits(var::run_flags, run_at_clock_bit);   /* the song starts with the next clock */
        }
        return;
    }
    if (from_start) {
        loader_set_bits(var::relocate_flags, relocate_bit);
    }
    song_tempo_if_low();
    if (from_start) {
        loader_long(var::song_position) = song::first_bar;
    }
    loader_word(var::follow_count) = 0;
    if (loader_word(from_start ? var::start_count : var::continue_count) != 0) {
        add_uword(var::follow_count, loader_uword(var::clock_ticks));
    }
    loader_set_bits(var::run_flags, run_bit);
    if (from_start) {
        if (loader_byte(var::clock_flags) == mode_record_tempo) {
            loader_word(var::tempo_event_wait) = tempo_event_first;
            recorder_tempo_event(nullptr);
        }
        loader_set_bits(var::relocate_flags, locate_bit);
    }
}

void midi_stop_in()                               /* 0x48ACA (FC) */
{
    const unsigned mode = loader_uword(var::sync_mode_word);
    if ((mode & sync_position_bit) != 0) {
        loader_clear_bits(var::sync_state, sync_runs_bit);
        if ((mode & position_only_bit) == 0) {
            loader_clear_bits(var::run_flags, run_bit);
        }
        return;
    }
    loader_clear_bits(var::run_flags, run_bit);
    advance_song(loader_uword(var::follow_count));   /* the ticks still owed */
    if (record_state() == 1) {                    /* FUN_000465F8 */
        loader_word(var::stop_request) = 1;
    }
}

/* ---- the tick (0x45A00) ---- */

void play_pending_ticks()                         /* 0x45BF2..0x463B6 */
{
    play_routine();
    loader_word(var::pending_ticks) = 0;          /* 0x463B6 */
}

void check_play_lag()                             /* 0x45B34..0x45BEE */
{
    add_word(var::lag_check, 1);
    if (loader_uword(var::pending_ticks) == lag_limit_ticks) {
        loader_word(var::pending_ticks) = lag_restart;   /* too far behind: jump the song position back */
        loader_long(var::song_position) = loader_long(var::play_position).get();
        loader_set_bits(var::relocate_flags, locate_request);
        loader_clear_bits(var::run_flags, run_bit);
    } else {
        const auto lag = static_cast<std::int32_t>(loader_long(var::song_position) - loader_long(var::play_position));
        if (lag >= 0) {
            loader_word(var::other_time_on) = 0;
            if (loader_byte(var::relocate_flags) == 0) {
                if (lag >= lag_relocate) {
                    loader_set_bits(var::relocate_flags, locate_request);
                }
                if ((static_cast<unsigned>(lag) & word_mask) >= loader_uword(var::tick_lag_max)) {
                    loader_uword(var::tick_lag_max) = static_cast<std::uint16_t>(lag);
                }
            }
        }
    }
    loader_word(var::lag_check) = 0;
}

/* what the tick does while the tempo follows something */
struct FollowResult {
    bool count_down = true;                       /* follow_count goes down (0x45AAC) */
    bool advance = true;                          /* the song position moves on (0x45AC2) */
};

/* follow_count ran out: the next outside step, or the tempo slows down until one comes */
FollowResult follow_count_ran_out()
{
    const unsigned sync = loader_byte(var::clock_flags);
    bool slow_down = false;
    if ((sync & note_steps_bit) != 0) {
        unsigned steps = loader_uword(var::follow_step);
        if (steps != 0) {
            loader_word(var::follow_step) = 0;
            const unsigned per_step = loader_uword(var::follow_steps);
            if (steps >= per_step) {
                steps = per_step;
            }
            if (loader_has_bits(var::tempo_options, one_tick_bit)) {
                loader_uword(var::follow_count) = static_cast<std::uint16_t>(per_step - 1);
                advance_song(1);
            } else {
                loader_uword(var::follow_count) = static_cast<std::uint16_t>(per_step - steps);
                advance_song(steps);
            }
            follow_tempo(steps);
        } else if (loader_word(var::follow_negative) < 0) {
            slow_down = true;
        } else {
            loader_uword(var::follow_count) = loader_uword(var::follow_steps).get();
            loader_long(var::follow_position) = loader_long(var::song_position).get();
        }
    } else if ((sync & slow_down_bits) != 0) {
        slow_down = true;
    } else {
        return FollowResult{false, false};
    }
    if (slow_down) {
        change_tempo(slow_down_step);
        return FollowResult{false, false};
    }
    return FollowResult{};
}

void sequencer_tick()
{
    if (loader_has_bits(var::clock_hold, 1)) {    /* held: count the tick only */
        loader_word(var::status_word) = status_held;
        add_word(var::missed_ticks, 1);
        return;
    }
    FollowResult follow;
    if (loader_has_bits(var::clock_flags, follow_bit)) {   /* tempo following */
        if (loader_word(var::follow_count) == 0) {
            follow = follow_count_ran_out();
        }
        if (follow.count_down) {                  /* 0x45AAC */
            add_word(var::follow_count, -1);
            if (loader_word(var::follow_count) != 0 && loader_word(var::two_ticks) != 0) {
                add_word(var::follow_count, -1);
            }
        }
    }
    if (follow.advance) {                         /* 0x45AC2 */
        bool running = loader_has_bits(var::run_flags, run_bit);
        if (!running && loader_has_bits(var::run_flags, run_at_clock_bit)) {
            loader_byte(var::run_flags) =
                static_cast<unsigned char>((loader_byte(var::run_flags) & ~run_at_clock_bit) | run_bit);
            running = true;
        }
        if (running) {
            advance_song(loader_word(var::two_ticks) != 0 ? 2 : 1);
        }
    }
    /* 0x45AEE: protection (when 0x4A0E8 equals 0x4A006 it overwrites a saved return address with the song
       header's pointer 0x3D8) - left out, like the other sabotage. */
    add_word(var::pending_ticks, 1);
    if (loader_word(var::pending_ticks) == 1) {
        play_pending_ticks();
    } else if (loader_word(var::lag_check) == 0) {
        check_play_lag();
    }
}

/* ---- the 12-byte entries of the position table (direct entry 1) ---- */

constexpr std::ptrdiff_t entry_size = 12;

// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the table's entries lie one after another
unsigned char *entry_offset(unsigned char *entry, std::ptrdiff_t offset) { return entry + offset; }

}  // namespace

void interrupt_lock()                             /* "ori #0x700,SR": no timer interrupt until unlock */
{
    clock_state().interrupts.lock();
}

void interrupt_unlock()
{
    clock_state().interrupts.unlock();
}

double timer_a_rate()                             /* interrupts a second, 0 while stopped */
{
    static constexpr std::array<double, 8> prescaler{0, 4, 10, 16, 50, 64, 100, 200};
    const ClockState &state = clock_state();
    const unsigned control = state.timer_control;
    const unsigned data = state.timer_data;
    if (control < 1 || control >= prescaler.size() || state.timer_routine == TimerRoutine::none) {
        return 0.0;
    }
    return mfp_clock / prescaler.at(control) / (data == 0 ? timer_data_full : data);
}

void clock_set_manual(bool manual) { clock_state().manual = manual; }

void timer_a_interrupt()                          /* 0x459E6 (0x458AE first polls the Unitor: dropped) */
{
    const unsigned sum = static_cast<unsigned>(loader_uword(var::phase)) + loader_uword(var::phase_step);
    loader_uword(var::phase) = static_cast<std::uint16_t>(sum);
    if (sum > carry_limit) {
        sequencer_tick();
    }
}

void system_timers_start()
{
    if (!clock_state().system_timers_started.exchange(true)) {
        std::thread(system_timers_main).detach();
    }
}

void clock_set_tempo(short tempo)                 /* play_routine.c (0x462D8): tempo * 100, then FUN_00047266 */
{
    loader_word(var::tempo) = tempo;
    set_rate_from_tempo();
}

void clock_note_step()                            /* FUN_00040CB6 (from FUN_0004814A, under the lock) */
{
    if (!loader_has_bits(var::clock_flags, note_steps_bit)) {   /* notes are outside steps only in this mode */
        return;
    }
    const unsigned per_step = loader_uword(var::follow_steps);
    loader_long(var::next_due) = 0;
    add_uword(var::note_step_count, note_count_step);
    if (loader_byte(var::note_click) != 0) {
        sound_chip_click(click_note);
    }
    if (!loader_has_bits(var::run_flags, run_bit)) {
        tap_start(per_step);
    } else {
        running_step(per_step);
    }
}

long svc_1A()                                     /* 0x40CB6: an outside step from the program (a key) */
{
    interrupt_lock();
    clock_note_step();
    interrupt_unlock();
    return 0;
}

/* From the receive routines (recorder.c, under the lock): F8 clock, FA start, FB continue, FC stop;
   `write_at` is the record write pointer (A1) for tempo events. */
void clock_midi_in(unsigned char status, unsigned char *write_at)
{
    constexpr unsigned char midi_clock = 0xF8;
    constexpr unsigned char midi_start = 0xFA;
    constexpr unsigned char midi_continue = 0xFB;
    constexpr unsigned char midi_stop = 0xFC;

    if (status == midi_clock) {
        midi_clock_in(write_at);
        return;
    }
    if (loader_word(var::follow_spp) == 0) {      /* 0x489A6 */
        return;
    }
    if (status == midi_start || status == midi_continue) {
        midi_start_in(status == midi_start);
    } else if (status == midi_stop) {
        midi_stop_in();
    }
}

/* Direct entry 1 (0x487A2): the entry of the 12-byte position table (list_start first, list_search last used)
   that holds `position`, searched from the last one used. Sets found_position (its position), found_long (long
   at +6), found_word (word at +10), found_byte (byte at +4 / 2); returns the entry's position. */
long loader_find_position_entry(long position)
{
    constexpr std::uint32_t last_position = 0xFFFFEU;
    constexpr std::uint32_t end_mark = 0x80000000U;
    constexpr std::ptrdiff_t long_offset = 6;
    constexpr std::ptrdiff_t word_offset = 10;
    constexpr std::ptrdiff_t byte_offset = 4;

    auto wanted = static_cast<std::uint32_t>(position);
    if (wanted >= song::list_end) {
        wanted = last_position;
    }
    unsigned char *const first = loader_pointer(var::list_start);
    unsigned char *entry = loader_pointer(var::list_search);
    if (first == nullptr || entry == nullptr) {
        stub_once("direct entry 1: position table not set up yet");
        return 0;
    }
    std::uint32_t found = 0;
    bool error = false;
    bool at_start = false;
    for (;;) {                                    /* 0x487BE: back while the entry lies after the position */
        found = be_read32(entry) & song::position_mask;
        if (found < wanted) {
            for (;;) {                            /* 0x487E2: forward while the next entry is not after it */
                std::uint32_t next = be_read32(entry_offset(entry, entry_size));
                if ((next & end_mark) != 0) {
                    error = true;
                    break;
                }
                next &= song::position_mask;
                if (next > wanted) {
                    break;
                }
                found = next;
                entry = entry_offset(entry, entry_size);
            }
            break;
        }
        if (found == wanted) {
            break;
        }
        if (entry <= first) {
            at_start = true;
            break;
        }
        entry = entry_offset(entry, -entry_size);
        if (entry < first) {
            error = true;
            break;
        }
    }
    if (error) {
        loader_word(var::status_word) = status_table_error;
    }
    if (error || at_start) {                      /* 0x48836: back to the first entry, position 0 */
        set_loader_pointer(var::list_search, first);
        found = 0;
    } else {
        set_loader_pointer(var::list_search, entry);
    }
    loader_long(var::found_position) = found;     /* 0x48804 (reads the entry it stopped at) */
    loader_long(var::found_long) = be_read32(entry_offset(entry, long_offset)) & ~end_mark;
    loader_word(var::found_word) = static_cast<std::int16_t>(be_read16(entry_offset(entry, word_offset)));
    loader_byte(var::found_byte) = static_cast<unsigned char>(*entry_offset(entry, byte_offset) >> 1U);
    return static_cast<long>(found);
}

/* ---- loader services ---- */

long svc_10()                                     /* 0x47186: stop the real-time system (Timer A part) */
{
    constexpr unsigned stop_data = 0x1267;        /* FUN_000472C0: Xbtimer(0, 0, 0x1267, 0x1267) */
    set_timer_a(0, stop_data, TimerRoutine::none);
    stub_once("svc_10: vectors, Timer C, MIDI in back to TOS (FUN_00043994)");
    return 0;
}

long svc_13(short tempo)                          /* 0x472E0: start the sequencer clock */
{
    constexpr unsigned start_control = 2;         /* Xbtimer(0, 2, 0x97, routine) */
    constexpr unsigned start_data = 0x97;
    loader_word(var::tempo) = tempo;
    loader_byte(var::tempo_source) = 0;
    const bool external = loader_has_bits(var::timer_source, 1);   /* FUN_00047190 */
    set_timer_a(start_control, start_data, external ? TimerRoutine::external : TimerRoutine::internal);
    return 0;
}

long svc_37()                                     /* 0x471C6: timer resolution */
{
    struct Resolution {
        int constant;                             /* timer_constant, read by the program */
        unsigned data;                            /* the timer's count */
        std::uint16_t scale;                      /* tempo_scale */
    };
    constexpr Resolution internal{0x1B, 0x6E, 0x3AAA};
    constexpr Resolution table_0{0x28, 0xA0, 0x5555};
    constexpr Resolution table_1{0x26, 0x99, 0x51EB};
    constexpr Resolution table_other{0x20, 0x80, 0x4444};
    constexpr unsigned divide_by_16 = 3;          /* 0xFFFA19 = 3, 0xFFFA1F = data */
    /* each count and scale make tempo 120.00 about 384 ticks a second: 2457600 / 16 / data interrupts, phase step
       tempo * scale / 10000 */

    Resolution chosen = internal;                 /* (with the Unitor it first reads 0xFA8029) */
    if (loader_has_bits(var::clock_flags, timer_table_bit)) {
        const unsigned table = loader_uword(var::timer_table);
        chosen = table == 0 ? table_0 : (table & byte_mask) == 1 ? table_1 : table_other;
    }
    loader_word(var::timer_constant) = static_cast<std::int16_t>(chosen.constant);
    ClockState &state = clock_state();
    interrupt_lock();
    state.timer_control = divide_by_16;
    state.timer_data = chosen.data;
    loader_uword(var::tempo_scale) = chosen.scale;
    set_rate_from_tempo();
    interrupt_unlock();
    return 0;
}
