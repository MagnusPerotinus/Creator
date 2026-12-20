/* The svc 0x33 table is part of the ST memory interface. Creator copies
   all but entry 4 (the unwrapped version of entry 3) into 0x138718..34. */
#pragma once

#include <cstddef>
#include "be.hpp"
#include "page_callbacks.hpp"

long loader_transform_matches(const void *settings);

struct LoaderEntries {
    be<cursor_entry *> decode;
    be<position_entry *> find_position;
    be<cursor_entry *> encode;
    be<cursor_entry *> note_off;
    be<cursor_entry *> note_off_internal;
    be<task_entry *> score_message;
    be<task_entry *> second_message;
    be<transform_entry *> transform;
};

static_assert(sizeof(LoaderEntries) == 0x20);
static_assert(offsetof(LoaderEntries, note_off) == 0x0C);
static_assert(offsetof(LoaderEntries, score_message) == 0x14);
static_assert(offsetof(LoaderEntries, transform) == 0x1C);
