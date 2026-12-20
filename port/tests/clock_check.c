/* Checks the sequencer clock (src/win/sequencer/clock.c): timer rate, tempo -> phase step, ticks a second, and the
   thread that runs the timer interrupts. */
#include <cstdio>
#include "check.hpp"
#include <windows.h>
#include "creator.h"
#include "stubs.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"

void metronome_tick();
long sound_chip_clicks();
void clock_midi_in(unsigned char status, unsigned char *write_at);

LOADER_VARS *loader_variables();
double timer_a_rate();
void timer_a_interrupt();
void clock_set_manual(bool manual);
void interrupt_lock();
void interrupt_unlock();


static unsigned short word_at(uint32_t address) { return be_read16(loader_address(address)); }
static uint32_t position() { return (uint32_t)loader_variables()->song_position; }

/* Runs the interrupts of `seconds` at the timer's rate; returns how far the song position moved. */
static uint32_t run_seconds(double seconds)
{
    uint32_t start = position();
    long interrupts = (long)(timer_a_rate() * seconds + 0.5);
    for (long index = 0; index < interrupts; index++) {
        timer_a_interrupt();
    }
    return position() - start;
}

static void check_tempo_changes()
{
    // Change tempo while playing. Run for two minutes of simulated time
    // across the double-rate threshold, including the first carry after a change.
    for (unsigned pass = 0; pass < 10; ++pass) {
        for (unsigned rate = 0; rate <= 1; ++rate) {
            be_write16(loader_address(0x4A0A2), static_cast<unsigned short>(rate));
            for (unsigned bpm : {60u, 120u, 144u, 145u, 200u, 90u}) {
                be_write16(loader_address(0x49F88), static_cast<unsigned short>(100 * bpm));
                svc_37();
                const auto elapsed = run_seconds(1.0);
                const auto expected = bpm * 192u * (rate + 1u) / 60u;
                check(elapsed + 3 >= expected && elapsed <= expected + 3);
                check(word_at(0x4A144) == (rate && bpm > 144 ? 1 : 0));
                check(word_at(0x4A0E8) == 0);
            }
        }
    }
}

static void check_metronome()
{
    namespace var = loader_var;
    const auto position_before = static_cast<uint32_t>(loader_long(var::play_position));
    const auto start_sent = loader_byte(var::start_sent);
    const auto enabled = word_at(var::click_on);
    const auto midi = word_at(var::midi_click_on);
    const auto interval = word_at(var::click_ticks);
    constexpr unsigned quarter = 192;
    constexpr unsigned beats = 4;
    loader_uword(var::click_on) = 1;
    loader_uword(var::midi_click_on) = 0;
    loader_uword(var::click_ticks) = quarter;

    // The metronome runs just before the MIDI clock. Even a silent click
    // must advance the chip envelope without writing to the diagnostic file.
    const long before = sound_chip_clicks();
    for (unsigned tick = 0; tick < beats * quarter; ++tick) {
        loader_long(var::play_position) = song::first_bar + tick;
        metronome_tick();
        check(sound_chip_clicks() == before + 1 + static_cast<long>(tick / quarter));
    }
    const auto log = test::read_file("creator-stubs.log");
    check(!log.empty() && log.find("sound chip: click ") == std::string::npos);

    loader_long(var::play_position) = position_before;
    loader_byte(var::start_sent) = start_sent;
    loader_uword(var::click_on) = enabled;
    loader_uword(var::midi_click_on) = midi;
    loader_uword(var::click_ticks) = interval;
}

static void check_external_clock()
{
    namespace var = loader_var;
    constexpr unsigned char pulse = 0xF8;
    clock_set_manual(true);
    loader_byte(var::run_flags) = 0;
    loader_uword(var::sync_mode_word) = 2;
    loader_word(var::double_rate) = 0;
    loader_uword(var::clock_ticks) = 8;
    loader_word(var::tempo) = 12000;
    loader_uword(var::follow_count) = 1;
    clock_midi_in(pulse, nullptr);
    check(loader_word(var::tempo) == 12250 && loader_uword(var::follow_count) == 8);
    // Eight ticks still due when the next pulse arrives. Apply the extra correction.
    clock_midi_in(pulse, nullptr);
    check(loader_word(var::tempo) == 13400);
    loader_word(var::double_rate) = 1;
    loader_uword(var::follow_count) = 0;
    loader_uword(var::phase) = 0;
    clock_midi_in(pulse, nullptr);
    check(loader_word(var::tempo) == 13404 && loader_uword(var::follow_count) == 16);
    svc_10();
}

int main()
{
    svc_0E();
    svc_0D();
    clock_set_manual(true);
    check(timer_a_rate() == 0.0);
    check_metronome();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): a line of test output
    printf("clock_check: loader image flags 0x49F91=%02X 0x49F93=%02X 0x4A0A2=%04X 0x4A030=%02X\n",
           *(unsigned char *)loader_address(0x49F91), *(unsigned char *)loader_address(0x49F93), word_at(0x4A0A2),
           *(unsigned char *)loader_address(0x4A030));
    *(unsigned char *)loader_address(0x49F91) = 0;      /* no tempo following, internal timer table */
    *(unsigned char *)loader_address(0x49F93) = 0;
    *(unsigned char *)loader_address(0x4A030) = 0;
    *(unsigned char *)loader_address(0x4A032) = 0;
    be_write16(loader_address(0x4A0A2), 0);

    svc_13(12000);                                    /* Xbtimer(0, 2, 0x97): 2457600 / 10 / 151 */
    check(timer_a_rate() > 1627.4 && timer_a_rate() < 1627.6 && word_at(0x49F88) == 12000);
    svc_37();                                         /* internal table: 2457600 / 16 / 110, scale 0x3AAA */
    check(timer_a_rate() > 1396.3 && timer_a_rate() < 1396.4);
    check(word_at(0x4A0D4) == 0x3AAA && word_at(0x4A0BE) == 12000u * 0x3AAA / 10000 && word_at(0x4A0DE) == 0x1B);

    check(run_seconds(1.0) == 0);                     /* the position stands until it runs */
    *(unsigned char *)loader_address(0x4A032) |= 1;   /* run (step 45: 0x4A032, not 0x4A030) */
    uint32_t ticks = run_seconds(1.0);                /* 120 BPM, 192 per quarter: 384 a second */
    check(ticks >= 383 && ticks <= 385);
    check(word_at(0x4A0E8) == 0);                     /* the play routine took each tick */

    be_write16(loader_address(0x49F88), 6000);           /* 60 BPM */
    svc_37();
    ticks = run_seconds(2.0);
    check(ticks >= 383 && ticks <= 385);

    check_tempo_changes();

    be_write16(loader_address(0x4A0A2), 1);              /* double rate: twice the ticks at every tempo */
    be_write16(loader_address(0x49F88), 6000);           /* 60 BPM: phase step doubled */
    svc_37();
    check(word_at(0x4A144) == 0);
    ticks = run_seconds(2.0);
    check(ticks >= 766 && ticks <= 770);
    be_write16(loader_address(0x49F88), 20000);          /* 200 BPM: above 144, two ticks per carry */
    svc_37();
    check(word_at(0x4A144) == 1);
    ticks = run_seconds(1.0);
    check(ticks >= 1278 && ticks <= 1282);
    be_write16(loader_address(0x4A0A2), 0);

    *(unsigned char *)loader_address(0x4A030) |= 1;      /* held (0x4A030): ticks are counted, not played */
    check(run_seconds(0.1) == 0 && word_at(0x4A00A) > 0 && word_at(0x49F86) == 4);
    *(unsigned char *)loader_address(0x4A030) &= ~1;

    be_write16(loader_address(0x49F88), 12000);          /* the thread: about 384 ticks in a second */
    svc_37();
    clock_set_manual(false);
    svc_13(12000);
    svc_37();
    interrupt_lock();
    uint32_t start = position();
    interrupt_unlock();
    Sleep(1000);
    interrupt_lock();
    ticks = position() - start;
    interrupt_unlock();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): a line of test output
    printf("clock_check: thread ran %u ticks in a second\n", (unsigned)ticks);
    check(ticks >= 330 && ticks <= 440);
    svc_10();
    check(timer_a_rate() == 0.0);

    check_external_clock();
    return check_result("clock_check");
}
