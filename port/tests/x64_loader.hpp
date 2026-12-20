#pragma once
#include <cstddef>
#include "st_screen.h"

inline constexpr std::size_t test_song_capacity = 1 << 20;
unsigned char *setup_test_loader();
void reset_editor_trees();
unsigned char *test_screen();
void check_track_transfers();
void check_arrange_commands();
unsigned check_demo_arrange(std::size_t size);
struct DemoEdits {
    unsigned records = 0;
    unsigned splits = 0;
    unsigned visible = 0;
    unsigned removed = 0;
    unsigned pairs = 0;
    unsigned ticks = 0;
    unsigned steps = 0;
    unsigned attacks = 0;
    unsigned hyper_rows = 0;
};
void check_demo_transfers(std::size_t size, DemoEdits &stats);
