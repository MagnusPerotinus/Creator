/* The C-Lab dongle (step 57). The loader's dongle_query (0x43FC4, hidden code run from the vector area)
   strobes $FB00F2, then reads the word at $FB0000 + challenge (count + 1) times; the last word is the answer.
   The dongle's logic is not documented anywhere and no dump exists, so the port gives each question the
   answer that keeps the program on the path a genuine dongle gives; every one is read from the code that
   uses it (count, challenge = D0, D1 & ~1; dongle_low_byte keeps the low byte, draw_frame_and_check_dongle (0x100B28) the high byte):

     0x1207BE  song base += 12 - answer(n, 40)                         low 12   (base unchanged)
     0x11FFAA  song base += 2 * answer(m + 1, m) - answer(n, 3n) - 2   low 2, 2 (shift 0)
     0x11F752  record-track base record_track_base = answer(20, 30) - 3; the loader's own default for it
               (svc 0x11 + 0x32 = 0x49FB8) is 1, and get_play_start_position (0x124002) adds base - 1 to the loader's event
               pointer (0x4A184)                                                       low 4    (base 1)
     0x11D2BE  timer_slot_count = answer(base + 8, base + 1); update_screen (0x1161B2) needs 13 (= header 0x1C + 9, as
               init_sequencer sets it), else it skips its timer slots 0x1A-0x22          low 13
     update_screen (0x1161B2) asks (4 * 10 + 0x11, 24) through draw_frame_and_check_dongle (0x100B28) / hook_138174 every 64 timer events; a
               high byte other than 0x81 sets global_position_enabled = 10, which changes editing (refresh_working_object_in_editor,
               mouse_value_step (0x10353A) step sizes, check_arrange_event (0x112B1C))                                   high 0x81
     0x11D2BE, 0x11EA7C  results not used (they only touch the dongle)

   The loader's other dongle touches and its checksums with delayed sabotage are not part of the port. The
   main program's direct cartridge reads (run_main_key_checks on every key: $FA00EA, $FB00EA, $FB0000 + table
   bytes, through trap #8 service 5) store the result in svc 0x12 + 0x1E, which nothing reads: they answer
   0x8100 (song_memory.c, svc 0x05). */

#include "creator.h"
#include "stubs.h"

namespace {

constexpr unsigned dongle_high_byte = 0x8100;     /* draw_frame_and_check_dongle (0x100B28)'s check */
constexpr unsigned low_byte = 0xFF;

/* the low bytes of the answers */
constexpr unsigned answer_default = 12;           /* 0x1207BE and the unused questions */
constexpr unsigned answer_song_offset = 2;        /* dongle_song_offset (0x11FFAA) */
constexpr unsigned answer_record_base = 4;        /* record-track base 1 (select_pattern (0x11F752)) */
constexpr unsigned answer_timer_slots = 13;       /* timer_slot_count (0x11D2BE: base 1 -> (9, 2)) */

/* the questions */
constexpr int record_base_count = 20;
constexpr int record_base_challenge = 30;
constexpr int timer_slots_difference = 7;         /* (base + 8) - (base + 1) */
constexpr int logged_questions = 12;

}  // namespace

unsigned short dongle_answer(int count, int challenge)
{
    challenge &= ~1;
    unsigned low = answer_default;
    if (challenge == ((3 * count) & ~1) || count == challenge + 1) {
        low = answer_song_offset;
    } else if (count == record_base_count && challenge == record_base_challenge) {
        low = answer_record_base;
    } else if (count - challenge == timer_slots_difference) {
        low = answer_timer_slots;
    }
    static int logged;
    if (logged < logged_questions) {
        logged++;
        log_note("dongle question ({}, {}) -> 0x{:04X}", count, challenge, dongle_high_byte | low);
    }
    return static_cast<unsigned short>(dongle_high_byte | low);
}

/* dongle_low_byte ran dongle_query through self-modifying code (it wrote `jsr (A0)` into the drawing loop
   draw_vertical_bar_scanlines); replaced. d2 is not part of the question. */
short dongle_low_byte(short count, short challenge, short /*d2*/)
{
    return static_cast<short>(dongle_answer(count, challenge) & low_byte);
}

/* 0x100B28 passes the two words loaded by frame_check_compatibility_hook. */
short loader_dongle_entry(int count, int challenge)
{
    return static_cast<short>(dongle_answer(count, challenge));
}
