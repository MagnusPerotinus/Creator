/* Big-endian offsets shared by the Transform page and editor commands. */
#ifndef CREATOR_TRANSFORM_RULE_H
#define CREATOR_TRANSFORM_RULE_H

#include "event_fields.h"

/* A rule is rule_size bytes. rule_channel, rule_note and rule_velocity are
   low/high byte pairs (high exclusive); the *_source words give the output value,
   or minus an editor column to keep the event's own value. rule_length is -1 for
   no change. rule_match holds the match_* bits, rule_action is 0 (transform),
   remove_events or copy_events. delete_mode is a mode for
   init_transform_from_event, not a rule value. */
enum {
    rule_match = 0,
    rule_time = 1,
    rule_operations = 2,
    rule_begin = 4,
    rule_end = 8,
    rule_min_length = 12,
    rule_max_length = 16,
    rule_bar_begin = 20,
    rule_bar_end = 22,
    rule_status = 24,
    rule_channel = 25,
    rule_note = 27,
    rule_velocity = 29,
    rule_output_status = 31,
    rule_channel_source = 34,
    rule_note_source = 36,
    rule_velocity_source = 38,
    rule_length = 40,
    rule_target = 42,
    rule_add = 44,
    rule_ramp_start = 48,
    rule_ramp_end = 50,
    rule_map = 53,
    rule_scale = 54,
    rule_action = 58,
    rule_size = 80,

    match_status = 1,
    match_channel = 4,
    match_note = 16,
    exclude_note = 48,
    delete_mode = 100,
    remove_events = 1,
    copy_events = 2,
    first_bar = 7680,
    pseudo_status = 0x70,
    controller_status = 0xb0,
    channel_mask = 15,
    header_size = 44,
    settings_object = 7
};

static inline short rule_word(const unsigned char *rule, int offset)
{
    return (short)be_read16(rule + offset);
}

static inline long rule_long(const unsigned char *rule, int offset)
{
    return (long)be_read32(rule + offset);
}

#endif
