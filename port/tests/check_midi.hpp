/* Test helper for checks that read the MIDI log file written by midi_log.h. */
#ifndef CREATOR_CHECK_MIDI_HPP
#define CREATOR_CHECK_MIDI_HPP

#include "check.hpp"
#include "midi_log.h"

namespace test {

// The clock never waits for the file. Tests inspecting a live trace need a barrier.
inline std::string read_midi_log(const char *path)
{
    check(midi_log_flush());
    return read_file(path);
}

} // namespace test
#endif
