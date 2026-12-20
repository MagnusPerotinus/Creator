/* Recording modes return the original completion code. The loader
   moves track data before the UI merges, names or reindexes it. */
#include "song_panel.h"

/* finish_recording results; reference_object: the object that holds a recorded sync reference;
   track_name: object offset of the name (svc_15); channel_field, sync_format, sync_flags: track
   parameters; keep_flags: bits of the channel parameter kept after an overdub;
   sync_prompt: atari_mem offset of the alert text asked after a reference recording (ST 0x131F68);
   sync_reset: key code (ST Undo key, scan 0x61) passed to svc_0C when that alert is answered
   with button 1. */
enum {
    finish_normal = 1, punch = 2, overdub = 8, reference = 16,
    reference_object = 5, track_name = 22, channel_field = 3, keep_flags = 0xe0,
    sync_format = 5, sync_flags = 6, sync_prompt = 0x31f68, sync_reset = 0x6100
};

/* Chooses the finish action from the sync/record mode: external mode 1 normal, a recording
   over existing data punches in, mode 2 overdubs, mode 4 records the sync reference. */
static short recording_action(short *object, short external)
{
    if (external == 1)
        return finish_normal;
    if (decoded(st_recording_ptr) && object_has_data(*object))
        return punch;
    if (external == 2)
        return overdub;
    if (external == 4) {
        *object = reference_object;
        return reference;
    }
    return 0;
}

static void restore_record_cursor(void)
{
    if (remember_or_find_event(0, arrange_object))
        st_put_word(st_record_finish_word, 1);
}

static char *name_of(short object)
{
    return (char *)st_pointer((uint32_t)svc_15(track_name, object));
}

static void merge_recording(short action, short object)
{
    char *source = name_of(undo_object);
    pc_strcpy(name_of(object), source);
    swap_pattern_entries(undo_object, object);
    if (st_word(st_midi_panel_word) == 2) {
        if (action == punch) {
            clear_track_channel(object);
        } else {
            short flags = track_parameter_get(channel_field, object);
            track_parameter_set(channel_field, object, (short)(flags & keep_flags));
        }
    }
    merge_tracks(undo_object, object, 0);
    if (action == punch) {
        set_track_name_tag(object, atari_mem + st_punched_text);
        set_decoded(st_relocate_ptr, edit_lock);
        svc_22(object);
        set_decoded(st_relocate_ptr, relocation_mask);
    } else {
        set_track_name_tag(object, atari_mem + st_dubbed_text);
    }
}

static void finish_reference(void)
{
    track_parameter_set(sync_flags, reference_object, 0);
    track_parameter_set(sync_format, reference_object, decoded(st_frame_format_ptr));
    short mode = (short)song_header_get(sync_offset);
    rebuild_sync_reference((short)(mode == 1 || mode == -1), mode);
    apply_sync_reference_settings();
    if (alert_from_text(2, atari_mem + sync_prompt) == 1)
        svc_0C(sync_reset);
}

/* 0x1074B6 finish_recording
   Keeps the take with svc_0B (record buffer, object 1, becomes the target; the old events go to
   the undo object), then names it and merges, punches or builds the sync reference. Objects 0
   and 1 cannot be record targets. */
short finish_recording(short from, short target, short mode)
{
    enum { clear_record_bits = 0x7f7f };
    set_decoded(st_sync_mode_ptr, decoded(st_sync_mode_ptr) & clear_record_bits);
    short external = decoded(st_external_sync_ptr);
    if (!external && !decoded(st_recording_ptr) && !st_word(st_record_state_word))
        return 0;
    if (target < 0)
        target = from;
    short object = from;
    short action = recording_action(&object, external);
    if (check_event_reserve() || !action)
        return 0;
    if (object == 0 || object == 1) {
        form_alert(1, (const char *)atari_mem + st_illegal_track_text);
        return 0;
    }

    remember_or_find_event(1, 0);
    set_decoded(st_move_depth_ptr, 1);
    set_decoded(st_relocate_ptr, edit_lock);
    set_decoded(st_recording_ptr, 0);
    long result = svc_0B(object);
    if (!result)
        set_decoded(st_record_select_ptr, 0);
    set_decoded(st_move_depth_ptr, 0);
    set_decoded(st_relocate_ptr, relocation_mask);
    if (result) {
        prepare_record_track(mode, target);
        if (action == punch) {
            svc_22(object);
            set_decoded(st_relocate_ptr, relocation_mask);
        }
        restore_record_cursor();
        return 0;
    }

    tidy_recorded_track(object);
    restore_record_cursor();
    unsigned char *name = atari_mem + st_recorded_name_byte;
    if (object != st_word(st_saved_track_word) || *name == '*')
        name = atari_mem + st_record_ok_text;
    pc_strcpy(name_of(object), (const char *)name);
    if (action == punch || action == overdub)
        merge_recording(action, object);
    else if (action == reference)
        finish_reference();
    prepare_record_track(mode, target);
    return action;
}
