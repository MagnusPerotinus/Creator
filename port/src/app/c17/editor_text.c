/* Text lives in six-byte continuation records following an event and its attributes. */
#include "song_panel.h"

#include <string.h>

/* Text events are Creator meta events (status 0x70); the note byte says the kind: 1 tempo, 58-61
   text kinds. text_dialog is a resource tree, notepad_page entry 12 of the program's own tree table;
   the notepad's 16 lines lie at notepad_offset in the settings object. */
enum {
    text_class = 0x70, system_class = 0xf0, tempo_code = 1, caption = 58, annotation = 59,
    text_note = 60, alternate_text = 61, text_mark = 0x40, text_width = 80, text_dialog = 18,
    text_fields = 9, attribute_bytes = 2 * record_size, notepad_page = -12,
    notepad_fields = 0x7e * 2, notepad_offset = 0xe58, notepad_count = 16
};

static bool text_status(void)
{
    return (decoded(st_status_ptr) & status_mask) == text_class;
}

static int records_needed(const unsigned char *text)
{
    int last = text_width - 1;
    while (last >= 0 && text[last] == ' ')
        --last;
    /* Preserve the extra byte following a line break in the last pair. */
    if (last > 0 && text[last - 1] == '\n')
        ++last;
    return (last + record_size) / record_size;
}

/* Grow or shrink the continuation records after `first` to `needed` records. */
static void resize_text(int needed, uint32_t first)
{
    st_run_cursor(st_decode_callback);
    while (decoded(st_flags_ptr))
        decode_at(st_cursor_value() + record_size);
    uint32_t end = st_cursor_value();
    int existing = (short)pc_ldiv((long)(end - first), record_size);
    int change = needed - existing;
    if (change > 0 && !check_edit_allowed()) {
        svc_21(st_pointer(end), st_pointer(end + (uint32_t)(change * record_size)));
        adjust_editor_event_counts(change);
        set_decoded(st_flags_ptr, record_size);
        for (int count = 0; count < change; ++count) {
            st_run_cursor(st_encode_callback);
            st_set_cursor(st_cursor_value() + record_size);
        }
    } else if (change < 0) {
        svc_20(st_pointer(end - (uint32_t)(-change * record_size)), st_pointer(end));
        adjust_editor_event_counts(change);
    }
    decode_at(first);
}

static bool empty_attributes(void)
{
    const unsigned char *fields = st_cell_pointer(st_status_ptr);
    for (int index = 0; index < record_size; ++index) {
        if (be_read16(fields + index * 2))
            return false;
    }
    return true;
}

static void delete_record(void)
{
    uint32_t event = st_cursor_value();
    svc_20(st_pointer(event), st_pointer(event + record_size));
    adjust_editor_event_counts(-1);
}

/* The text became empty: drop its attribute record when unused, and a standalone text event too. */
static void remove_empty_text(void)
{
    decode_at(st_cursor_value() - record_size);
    if (!decoded(st_flags_ptr))
        return;
    decode_at(st_cursor_value() - record_size);
    bool standalone = text_status() && decoded(st_note_ptr) == text_note;
    decode_at(st_cursor_value() + record_size);
    if (!standalone && !empty_attributes())
        return;
    delete_record();
    decode_at(st_cursor_value() - record_size);
    if (!decoded(st_flags_ptr) && text_status() && decoded(st_note_ptr) == text_note) {
        delete_record();
        if (st_long(st_object_events_ptr) < (long)st_cursor_value())
            st_set_cursor(st_cursor_value() - record_size);
        st_run_cursor(st_decode_callback);
    }
}

/* 0x124DA8 store_text_in_events */
void store_text_in_events(void)
{
    st_put_word(st_event_text_word, 0);
    atari_mem[st_text_end_byte] = 0;
    unsigned char *text = atari_mem + st_transform_work_long;
    encode_text_codes(text, text);
    int needed = records_needed(text);
    uint32_t first = st_cursor_value();
    resize_text(needed, first);
    if (!needed) {
        remove_empty_text();
        return;
    }
    short used = 0;
    while (decoded(st_flags_ptr)) {
        used = write_event_chars(text);
        text += record_size;
        decode_at(st_cursor_value() + record_size);
    }
    decode_at(st_cursor_value() - record_size);
    set_decoded(st_flags_ptr, used);
    st_run_cursor(st_encode_callback);
    decode_at(first);
    st_put_word(st_event_text_word, 1);
}

/* Find or make the event that will carry the text: a text event at the cursor is used; otherwise
   (at the end, on a system event or without Shift) a new text event is inserted. Text attaches after
   an attribute record, added when missing. False for tempo events or when no change is allowed. */
static bool prepare_text(short *field, short *flags)
{
    bool at_end = position() >= tick_mask && !decoded(st_flags_ptr);
    short mark = 0;
    if (!at_end && text_status()) {
        *field = decoded(st_velocity_ptr);
    } else if (at_end || (decoded(st_status_ptr) & status_mask) == system_class
               || !(st_word(st_event_keys_word) & shift_keys)) {
        set_decoded(st_status_ptr, text_class);
        if (insert_event(text_class, 0))
            return false;
        set_decoded(st_note_ptr, text_note);
        set_decoded(st_velocity_ptr, 0);
        st_run_cursor(st_encode_callback);
        mark = text_mark;
    }
    if (text_status() && decoded(st_note_ptr) == tempo_code)
        return false;
    *flags = decoded(st_status_ptr);
    decode_at(st_cursor_value() + record_size);
    if (!decoded(st_flags_ptr)) {
        if (check_edit_allowed()) {
            st_set_cursor(st_cursor_value() - record_size);
            return false;
        }
        uint32_t event = st_cursor_value();
        svc_21(st_pointer(event), st_pointer(event + record_size));
        adjust_editor_event_counts(1);
        set_decoded(st_flags_ptr, 2);
        memset(st_cell_pointer(st_status_ptr), 0, attribute_bytes);
        set_decoded(st_note_ptr, mark);
        set_decoded(st_status_ptr, mark);
        st_run_cursor(st_encode_callback);
        *flags = st_word(st_insert_flags_word);
    }
    return true;
}

static void update_text_header(void)
{
    st_set_cursor(st_cursor_value() - attribute_bytes);
    if ((long)st_cursor_value() < st_long(st_object_events_ptr)) {
        st_set_cursor((uint32_t)st_long(st_object_events_ptr));
        return;
    }
    st_run_cursor(st_decode_callback);
    if (!text_status())
        return;
    short note = decoded(st_note_ptr);
    short field = (int8_t)atari_mem[st_text_field_byte];
    if (note == caption || note == annotation) {
        set_decoded(st_velocity_ptr, field);
        st_run_cursor(st_encode_callback);
    } else if (note == text_note || note == alternate_text) {
        short flags = (short)(atari_mem[st_text_flags_byte] & channel_mask);
        st_put_word(st_insert_flags_word, flags);
        set_decoded(st_status_ptr, text_class | flags);
        st_put_word(st_insert_field_word, field);
        set_decoded(st_velocity_ptr, field);
        st_run_cursor(st_encode_callback);
        decode_at(st_cursor_value() + record_size);
        if (decoded(st_flags_ptr) && note == text_note) {
            set_decoded(st_velocity_ptr, (int8_t)atari_mem[st_text_length_byte]);
            st_run_cursor(st_encode_callback);
        }
        st_set_cursor(st_cursor_value() - record_size);
    }
}

/* 0x1249B6 insert_text_event: edit the text of the cursor event in the text dialog (Esc key, or the
   text filter button dragged into the list). */
void insert_text_event(void)
{
    open_object_in_editor(-1);
    uint32_t saved = st_cursor_value();
    if (cursor_to_event_head()) {
        st_set_cursor(saved);
        return;
    }
    st_run_cursor(st_decode_callback);
    short field = 0, flags = 0;
    if (!prepare_text(&field, &flags)) {
        redraw_editor();
        return;
    }
    short length = decoded(st_velocity_ptr);
    st_set_cursor(st_cursor_value() + record_size);
    int count = read_event_text();
    if (count < 1)
        field = st_word(st_insert_field_word);
    atari_mem[st_text_field_byte] = (unsigned char)field;
    atari_mem[st_text_length_byte] = (unsigned char)length;
    atari_mem[st_text_flags_byte] = (unsigned char)flags;
    unsigned char *text = atari_mem + st_transform_work_long;
    for (int index = count; index < text_width; ++index)
        text[index] = ' ';
    short left = (short)(st_word(st_arrange_x_word) - editor_margin);
    short top = row_baseline(st_word(st_cursor_row_word));
    run_dialog_at(text_dialog, 0, 1, atari_mem + st_insert_text_fields_byte, text, left, top, text_fields);
    st_put_word(st_list_dirty_word, 1);
    store_text_in_events();
    update_text_header();
    st_run_cursor(st_decode_callback);
}

/* 0x127C9C notepad_dialog */
void notepad_dialog(void)
{
    uint32_t data = (uint32_t)svc_15(object_header, settings_object);
    run_dialog_default(notepad_page, 0, 0, atari_mem + st_map_fields_words + notepad_fields,
                       st_pointer(data + notepad_offset), notepad_count);
}
