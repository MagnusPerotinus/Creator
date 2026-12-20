/* Header, object names and the initial tracks of an empty song. */
#include "song_panel.h"

/* name_start, name_stride: song offsets (svc_14) of the 9-byte names: index 0 gets the
   st_original_text name, 1..16 the empty track name. name_offset: object header offset of a
   track name. tempo_bpm, record_setting, left_bank, right_bank: song header offsets. The left and
   right banks hold the locator pairs: a current position, then eight more at 4-byte steps, each
   pair locator_interval (0xC00 ticks = four 4/4 bars at 192 per quarter) after the previous. */
enum {
    name_start = 100, name_stride = 9, named_tracks = 12, name_offset = 0x16,
    tempo_bpm = 6, initial_tempo = 120, record_setting = 0x32b,
    left_bank = 0x388, right_bank = 0x3b0, first_left = 0x1df0, first_right = 0x29ef,
    locator_count = 8, locator_stride = 4, locator_interval = 0xc00
};

/* 0x120D6C init_song_names */
void init_song_names(void)
{
    for (short index = 0; index <= tracks_per_pattern; ++index) {
        char *destination = (char *)st_pointer(svc_14((short)(name_start + index * name_stride)));
        enum st_cell text = index ? st_empty_track_text : st_original_text;
        pc_strcpy(destination, (char *)atari_mem + text);
    }
}

/* 0x120B7E init_song_header */
void init_song_header(void)
{
    song_header_set(record_setting, 0);
    song_header_set(tempo_bpm, initial_tempo);
    song_header_set(beats_offset, 4);
    song_header_set(unit_offset, 0);
    song_header_set(grid_offset, 4);
    song_header_set(pattern_offset, 1);
    song_header_set(left_bank, first_left);
    song_header_set(right_bank, first_right);
    init_export_names();

    for (short pair = 0; pair < locator_count; ++pair) {
        short offset = (short)((pair + 1) * locator_stride);
        long delta = pair * locator_interval;
        song_header_set((short)(left_bank + offset), first_left + delta);
        song_header_set((short)(right_bank + offset), first_right + delta);
    }
}

/* Creates the 16 tracks of pattern 0 and names the first twelve from the resource text. */
static void create_tracks(void)
{
    for (short track = 0; track < tracks_per_pattern; ++track) {
        svc_17(object_number(track, 0));
        init_object(track, 0, (short)(track + 1));
    }
    init_object(1, 1, 1);
    for (short index = 0; index < named_tracks; ++index) {
        unsigned char *names = find_text(atari_mem + st_default_track_key_byte);
        long target = object_field_address(name_offset, (short)(index + 1), 0);
        copy_bytes(name_width, st_pointer(target), names + index * name_width);
    }
}

/* 0x1203CE new_song */
void new_song(void)
{
    svc_0D();
    init_song_names();
    init_song_header();
    create_tracks();

    short pattern = (short)song_header_get(pattern_offset);
    st_put_word(st_selected_pattern_word, pattern);
    set_decoded(st_active_pattern_ptr, pattern);
    short track = st_word(st_selected_track_word);
    set_decoded(st_active_track_ptr, track);
    set_decoded(st_selected_object_ptr, object_number(track, pattern));
    svc_13(initial_tempo * tempo_scale); /* 120.00 BPM in hundredths */
    driver_command(1);
    add_new_pattern();
    copy_object_header(0, 1);
    st_put_word(st_screen_mode_word, 1);
    init_song_parameters();
    apply_song_transport_settings();
    apply_song_settings();
    unchanged_settings_hook();
}
