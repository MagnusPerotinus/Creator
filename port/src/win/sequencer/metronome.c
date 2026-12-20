/* Clock and metronome outputs driven by play_routine.c. */
#include <cstdint>

#include "creator.h"
#include "loader_addresses.hpp"
#include "loader_memory.hpp"

void loader_send_control(unsigned char byte);     /* loader_midi.c: FUN_00047CC2 */
void loader_send_byte(unsigned char byte);        /* loader_midi.c: FUN_00041B06 */
void loader_send_status(unsigned char status, unsigned char port_channel);   /* loader_midi.c: FUN_000419A0 */
void sound_chip_click(unsigned char period);      /* sound_chip.c */

namespace {
namespace var = loader_var;

constexpr unsigned char midi_note_on = 0x90;
constexpr unsigned midi_status_bit = 0x80;
constexpr unsigned char click_period = 0x3B;      /* the sound chip's click */
constexpr int owed_limit = 1000;                  /* clocks sent at once after a count-in */
}  // namespace

/* ---- the metronome (step 48) ---- */

void midi_click()                                 /* FUN_000472FA: the click note, on and at once off */
{
    const auto note = static_cast<unsigned char>(loader_word(var::click_note));
    loader_send_status(midi_note_on, static_cast<unsigned char>(loader_word(var::click_port)));
    loader_send_byte(note);
    loader_send_byte(static_cast<unsigned char>(loader_word(var::click_velocity)));
    loader_send_byte(note);
    loader_send_byte(0);
    loader_byte(var::running_status) = 0;
}

void metronome_tick()                             /* 0x45DE0: every click_ticks ticks of the play position */
{
    if (loader_word(var::click_on) == 0) {
        return;
    }
    const std::uint32_t every = loader_uword(var::click_ticks);
    if (every == 0) {
        return;                                   /* (divu by 0 would trap on the ST) */
    }
    const std::uint32_t position = loader_long(var::play_position);
    if (position / every > UINT16_MAX || position % every != 0) {
        return;                                   /* (divu.w: no click on an overflow either) */
    }
    sound_chip_click(click_period);               /* (not while the floppy is busy: _flock 0x43E) */
    loader_set_bits(var::start_sent, 1);
    if (loader_word(var::midi_click_on) != 0) {
        midi_click();
    }
}

/* 0x45E28: the MIDI clock (clock_byte, 0xF8) every clock_reload ticks on the control port; a negative counter
   (count-in) sends the clocks it owes at once */
void midi_clock_tick()
{
    int counter = loader_word(var::clock_counter);
    const auto byte = static_cast<unsigned char>(loader_word(var::clock_byte));
    const bool send = byte >= midi_status_bit;
    if (counter < 0) {
        for (int owed = 0; counter < 0 && owed < owed_limit; owed++) {
            if (send) {
                loader_send_control(byte);
            }
            counter = static_cast<std::int16_t>(counter + loader_word(var::clock_reload));
        }
        loader_word(var::clock_counter) = static_cast<std::int16_t>(counter);
        return;
    }
    if (counter == 0) {
        /* (0x49FFB: FUN_00040F30 clocks the Unitor/Export ports - dropped) */
        if (send) {
            loader_send_control(byte);
        }
        counter = loader_word(var::clock_reload);
    }
    loader_word(var::clock_counter) = static_cast<std::int16_t>(counter - 1);
}
