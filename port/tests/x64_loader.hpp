/* Shared declarations of the x64 song test (x64_song.cpp with x64_loader.cpp,
   x64_arrange.cpp and x64_track_edits.cpp): the test loader setup and the
   checks the other files run on built-in data and on demo songs. */
#pragma once
#include <cstddef>
#include "st_screen.h"

// Size of the song buffer mapped at ST 0x200000; a demo file must fit in it.
inline constexpr std::size_t test_song_capacity = 1 << 20;
// Map ST memory, the loader data and the song buffer, wire the ldr_* pointers
// and return the song buffer.
unsigned char *setup_test_loader();
// Clear the fake GEM object trees and give the items the editors draw into a TEDINFO.
void reset_editor_trees();
// Two ST screen pages (2 * st_page_bytes) the editors draw into.
unsigned char *test_screen();
void check_track_transfers();
void check_arrange_commands();
// Returns the number of arrangement entries checked in the loaded demo.
unsigned check_demo_arrange(std::size_t size);
// Counters summed over all demo songs and printed by x64_song.cpp.
struct DemoEdits {
    unsigned records = 0;    // event records copied between tracks
    unsigned splits = 0;     // channels split
    unsigned visible = 0;    // visible events checked in reverse
    unsigned removed = 0;    // matching controllers deleted from copies
    unsigned pairs = 0;      // note pairs checked in the event list and matrix
    unsigned ticks = 0;      // distinct track ticks
    unsigned steps = 0;      // filtered forward steps
    unsigned attacks = 0;    // note-row hits
    unsigned hyper_rows = 0; // Hyper Edit row addresses checked
};
// Copy each demo track and check the copies; adds to stats.
void check_demo_transfers(std::size_t size, DemoEdits &stats);
