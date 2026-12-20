/* Column mute masks, the per-track strip and mouse painting. */
#include "pattern_panel.h"

enum {
    mask_slots = 10,
    first_masks = 0x28,             /* song header: 10 stored mute words, tracks 1-16 */
    second_masks = 0x2e4,           /* song header: the matching words for tracks 17-32 */
    invalid_slot = 31,              /* error code for the loader status word */
    mute_event = 0x70,              /* Creator meta event; data 3 mutes a track, 4 unmutes it */
    mute_on = 3,
    mute_off = 4,
    stop_column = 0x4000,           /* loader request 0x4A03A: end the notes of a column's 16 tracks */
    stop_channel = 0x2000,          /* loader request 0x4A03A: end the notes of one play slot */
    strip_item = 0x68,              /* main tree object of the track number strip (channel_flags button) */
    strip_width = 21,
    label_x = 5,
    tall_baseline = 7,
    compact_baseline = 5,
    text_size = 8,
    tall_row = 16,
    all_channels = 999,             /* channel_flags_click action for the arrange_flags button: all tracks */
    right_button = 2,
    left_button = 1
};

static short current_column(void)
{
    return (short)(decoded(st_status_ptr) & column_mask);
}

static void set_masks(short first, short second)
{
    st_put_word(st_channels_first_word, first);
    st_put_word(st_channels_second_word, second);
}

static void repaint_flags(void)
{
    hide_mouse();
    restore_mouse_shape(draw_channel_flags());
}

/* 0x11ECA8 insert_arrange_channel_mask: store the cursor entry's mute masks in slot `mask_index`, or
   recall the slot: record a mute event for each changed track and give the masks to the loader. */
void insert_arrange_channel_mask(short store, short mask_index)
{
    if (st_word(st_editor_open_word))
        return;
    if (mask_index < 0 || mask_index >= mask_slots) {
        set_decoded(st_loader_status_ptr, invalid_slot);
        return;
    }

    short first_offset = (short)(first_masks + 2 * mask_index);
    short second_offset = (short)(second_masks + 2 * mask_index);
    if (store) {
        read_arrange_entry();
        song_header_set(first_offset, st_word(st_channels_first_word));
        be_write16(st_pointer((uint32_t)svc_14(second_offset)), (uint16_t)st_word(st_channels_second_word));
        return;
    }

    st_run_cursor(st_decode_callback);
    st_put_word(st_channels_first_word, svc_2F(current_column()));
    uint16_t first = (uint16_t)song_header_get(first_offset);
    short second = (short)be_read16(st_pointer((uint32_t)svc_14(second_offset)));
    /* The ST records changes to channels 1..15, then installs both full words. */
    short result = 0;
    for (short channel = 1; channel < tracks_per_pattern; ++channel) {
        unsigned bit = 1U << (channel - 1);
        if ((first ^ st_word(st_channels_first_word)) & bit)
            result = insert_event_at_song_position(mute_event, (first & bit) ? mute_on : mute_off, channel);
    }
    set_arrange_channel_masks((short)first, second);
    st_run_cursor(st_decode_callback);
    if (!result) {
        repaint_flags();
        apply_channel_mask();
    }
    set_decoded(st_end_notes_ptr, stop_column | current_column());
}

/* 0x11269A apply_channel_mask */
void apply_channel_mask(void)
{
    short column = current_column();
    if (!decoded(st_paired_tracks_ptr))
        st_put_word(st_channels_second_word, svc_2F((short)(column + 1)));
    svc_29(column, st_word(st_channels_first_word), st_word(st_channels_second_word));
}

/* 0x1126E6 update_channel_flags */
void update_channel_flags(void)
{
    st_run_cursor(st_decode_callback);
    set_decoded(st_channel_request_ptr, 0);
    short first = st_word(st_channels_first_word);
    short second = st_word(st_channels_second_word);
    short column = current_column();
    st_put_word(st_channels_first_word, svc_2F(column));
    st_put_word(st_channels_second_word, svc_2F((short)(column + 1)));
    repaint_flags();
    set_masks(first, second);
}

/* 0x112754 draw_channel_flags */
short draw_channel_flags(void)
{
    unsigned char left_bytes[2], top_bytes[2];
    objc_offset((struct OBJECT *)st_cell_pointer(st_main_tree_ptr), strip_item, left_bytes, top_bytes);
    short left = (short)be_read16(left_bytes);
    if (st_word(st_redraw_depth_word) >= full_redraw) {
        st_put_word(st_draw_channels_word, -1);
        clear_rectangle(left, (short)be_read16(top_bytes), strip_width, (short)(st_word(st_font_height_word) * tracks_per_pattern));
    }
    short top = (short)(st_word(st_track_y_word) - st_word(st_text_cell_word));
    if (st_word(st_track_height_word) == tall_row)
        ++top;
    short first = (short)(current_column() * tracks_per_pattern + 1);
    set_font_small();
    for (short row = 0; row <= st_word(st_last_row_word); ++row) {
        short muted = channel_mask_get(row);
        unsigned char *cached = atari_mem + st_channel_cache_byte + row;
        if (first != st_word(st_draw_channels_word) || muted != (int8_t)*cached) {
            *cached = (unsigned char)muted;
            draw_channel_flag(muted, (short)(first + row), left, top);
        }
        top = (short)(top + st_word(st_track_height_word));
    }
    st_put_word(st_draw_channels_word, first);
    return set_font_normal();
}

/* 0x11282C draw_channel_flag */
void draw_channel_flag(short muted, short number, short left, short top)
{
    /* The two displayed digits start four bytes into the formatted field. */
    char text[text_size] = {0};
    short baseline = st_word(st_track_height_word) == tall_row ? tall_baseline : compact_baseline;
    short height = (short)(st_word(st_text_cell_word) + 1);
    short_to_text(number, 4, text);
    if (muted) {
        fill_rectangle(left, top, strip_width, height);
        vswr_mode(st_word(st_vdi_word), 3);   /* XOR: light digits on the filled box */
    } else {
        clear_rectangle(left, top, strip_width, height);
    }
    draw_text_fast((short)(left + label_x), (short)(top + baseline), text + 4);
    if (muted)
        vswr_mode(st_word(st_vdi_word), 1);
}

static void remember_masks(void)
{
    st_put_word(st_saved_mask_first_word, st_word(st_channels_first_word));
    st_put_word(st_saved_mask_second_word, st_word(st_channels_second_word));
}

/* Click on the arrange_flags button: Alternate inverts all masks; otherwise the left button unmutes and
   the right button mutes all tracks, and a second click (or ending a solo) restores the saved masks. */
static void toggle_all(void)
{
    short first = st_word(st_channels_first_word);
    short second = st_word(st_channels_second_word);
    if (st_word(st_event_keys_word) & alternate_key) {
        set_masks((short)~first, (short)~second);
        return;
    }
    if (!st_word(st_solo_mask_word)) {
        short buttons = st_word(st_mouse_buttons_word);
        if (buttons != left_button && buttons != right_button)
            return;
        short mask = buttons == right_button ? -1 : 0;
        if (first != mask || second != mask) {
            remember_masks();
            set_masks(mask, mask);
            return;
        }
    }
    st_put_word(st_solo_mask_word, 0);
    set_masks(st_word(st_saved_mask_first_word), st_word(st_saved_mask_second_word));
}

static void solo_row(short row)
{
    if (!st_word(st_solo_mask_word)) {
        remember_masks();
        st_put_word(st_solo_mask_word, 1);
    }
    set_masks(-1, -1);
    channel_mask_set(row, 0);
}

static short mouse_track(void)
{
    return row_from_y(st_word(st_track_y_word));
}

/* 0x1128D8 channel_flags_click: toggle the mute of the track under the mouse and of each track the
   drag passes; with a modifier key solo that track instead. */
void channel_flags_click(short action, short vertical)
{
    read_mouse_scaled(-1, vertical);
    bool muted = channel_mask_get(mouse_track()) != 0;
    short result = 0;
    do {
        if (check_arrange_event())
            return;
        read_arrange_entry();
        if (decoded(st_external_sync_ptr))
            st_put_word(st_channels_first_word, svc_2F(current_column()));

        short row = mouse_track();
        if (action == all_channels) {
            toggle_all();
        } else if (st_word(st_event_keys_word)) {
            solo_row(row);
        } else {
            /* The first row sets the direction for the entire drag. */
            st_put_word(st_solo_mask_word, 0);
            if (!muted)
                channel_mask_set(row, 1);
            result = insert_event_at_song_position(mute_event, muted ? mute_off : mute_on, (short)(row + 1));
            if (muted)
                channel_mask_set(row, 0);
        }
        repaint_flags();
        write_arrange_entry();
        st_run_cursor(st_decode_callback);
        short channel = (short)(row + current_column() * tracks_per_pattern + 1);
        set_decoded(st_end_notes_ptr, stop_channel | channel);
        if (!result)
            apply_channel_mask();

        do {
            read_mouse_scaled(list_header, (short)(st_word(st_track_height_word) - 1));
        } while (row == mouse_track() && st_word(st_mouse_buttons_word));
    } while (st_word(st_mouse_buttons_word));
}

/* 0x112A9A row_from_y */
short row_from_y(short baseline)
{
    short height = st_word(st_track_height_word);
    short row = 0;
    if (height == st_word(st_font_height_word))
        row = mouse_row_from_baseline(baseline);
    else
        row = (short)((short)(st_word(st_mouse_y_word) - (baseline - height + 2)) / height);
    return row < 0 ? 0 : row;
}
