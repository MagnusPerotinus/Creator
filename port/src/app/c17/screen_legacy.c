/* Atari services reached from the screen and file commands. All OS and
   device requests go through the existing host boundary. */
#include "song_panel.h"
#include <string.h>

/* note_table_bytes, screen_bytes, limit_gap: blocks reserved at the top of song memory.
   lynex_message: AES message number sent to the LYNEX accessory. format_key: the Flopfmt magic
   0x87654321; fill_pattern: 0xE5E5 virgin sector data; auto_serial: Protobt random serial number.
   cluster_bytes, sectors_per_cluster: DISKINFO offsets of b_secsiz and b_clsiz (first long: b_free).
   check_song_key accepts n * (n + 1) where n + 1 has 7 of its low 16 bits set. */
enum {
    note_table_bytes = 0x15e0, screen_bytes = 0x8000, limit_gap = 16,
    alignment_mask = 255, score_entry = 6, message_size = 16, lynex_message = 99,
    pointer_offset = 8, floppy_tracks = 80, sectors = 9, sector_size = 512,
    format_key = -0x789abcdf, fill_pattern = -0x1a1b, second_side = 256,
    auto_serial = 0x1000000, cluster_bytes = 8, sectors_per_cluster = 12,
    key_bits = 16, required_bits = 7, pause_cycles = 4000
};

/* 0x10358E enter_supervisor */
void enter_supervisor(void)
{
    if (!st_word(st_supervisor_word)) {
        st_put_word(st_supervisor_word, 1);
        st_put_long(st_supervisor_stack_long, Super(NULL));
    }
}

/* 0x1035AE leave_supervisor */
void leave_supervisor(void)
{
    if (st_word(st_supervisor_word)) {
        st_put_word(st_supervisor_word, 0);
        Super(st_cell_pointer(st_supervisor_stack_long));
    }
}

/* 0x12EAAA set_memory_limits */
void set_memory_limits(long block_bytes)
{
    uint32_t base = be_read32(st_cell_pointer(st_loader_ptr));
    uint32_t notes = (base + (uint32_t)block_bytes - note_table_bytes) & ~(uint32_t)alignment_mask;
    be_write32(st_cell_pointer(st_note_table_ptr), notes);
    st_put_long(st_saved_screen_ptr, (long)(notes - screen_bytes));
    be_write32(st_cell_pointer(st_limit_ptr), notes - screen_bytes - limit_gap);
}

/* 0x12EB16 run_notator_ftn */
void run_notator_ftn(void)
{
    Pexec(0, (char *)atari_mem + st_notator_ftn_text, NULL, NULL);
    st_put_word(st_score_active_word, 1);
    st_put_word(st_entry_rows_word, score_entry);
}

/* 0x12EB58 start_par_tab */
void start_par_tab(void)
{
    Pexec(4, NULL, st_cell_pointer(st_par_tab_long), NULL);
}

/* 0x12FFFA notify_lynex */
void notify_lynex(short closing)
{
    if (!closing) {
        st_put_word(st_lynex_id_word, appl_find((char *)atari_mem + st_lynex_text));
        if (st_word(st_lynex_id_word) >= 0)
            form_alert(1, (const char *)atari_mem + st_lynex_port_text);
    }
    if (st_word(st_lynex_id_word) < 0)
        return;
    /* The ST clears the message after assigning its open/close word. */
    unsigned char message[message_size] = {0};
    be_write16(message, lynex_message);
    be_write16(message + 2, (uint16_t)st_word(st_gem_ap_id_word));
    be_write32(message + pointer_offset, (uint32_t)svc_36());
    appl_write(st_word(st_lynex_id_word), message_size, message);
}

/* 0x12CB94 disk_free_bytes */
long disk_free_bytes(void *path)
{
    if (set_drive_and_path(path)) {
        form_alert(1, (const char *)atari_mem + st_filename_error_text);
        return -1;
    }
    unsigned char space[message_size] = {0};
    Dfree(space, 0);
    long count = pc_lmul((long)be_read32(space), (long)be_read32(space + sectors_per_cluster));
    return pc_lmul(count, (long)be_read32(space + cluster_bytes));
}

/* 0x12CC56 format_floppy */
short format_floppy(short drive, short sides, void *buffer)
{
    short error = 0;
    short side_count = sides == 2 ? 2 : 1;
    for (short track = 0; track < floppy_tracks; ++track) {
        draw_progress_circle(track);
        for (short side = 0; side < side_count; ++side) {
            if (Flopfmt(buffer, 0, drive, sectors, track, side, 1, format_key, fill_pattern))
                error = (short)(track + side * second_side);
        }
    }
    memset(buffer, 0, sectors * sector_size);
    for (short side = 0; side < side_count; ++side) {
        for (short track = 0; track < 2; ++track)
            Flopwr(buffer, 0, drive, 1, track, side, sectors);
    }
    Protobt(buffer, auto_serial, (short)(1 + side_count), 0);
    for (short side = 0; side < side_count; ++side)
        Flopwr(buffer, 0, drive, 1, 0, side, 1);
    return error;
}

/* 0x12E04A check_song_key */
short check_song_key(long key)
{
    long previous = key;
    long factor = key >> 1;
    while (pc_abs((short)(previous - factor)) > 2) {
        previous = factor;
        factor = (factor >> 1) + pc_ldiv(key >> 1, factor);
    }
    long next = factor + 1;
    if (pc_lmul(factor, next) != key)
        return 0;
    int bits = 0;
    for (int bit = 0; bit < key_bits; ++bit) {
        bits += (int)(next & 1);
        next >>= 1;
    }
    return bits == required_bits ? 1 : 0;
}

/* 0x11CC5A send_two_messages */
void send_two_messages(void *first, void *second)
{
    Midiws(message_length_to_f7(first), first);
    Midiws(message_length_to_f7(second), second);
}

/* 0x11CC82 send_messages_with_pause */
void send_messages_with_pause(void *first, void *second, long prefix)
{
    void *message = st_pointer((uint32_t)prefix);
    Midiws(message_length_to_f7(message), message);
    /* Preserve the original short delay before the pair. */
    for (volatile int remaining = pause_cycles; remaining >= 0; --remaining) {
    }
    send_two_messages(first, second);
}

/* 0x12E190 dummy_callback_rts_1 */
void dummy_callback_rts_1(void)
{
}

/* 0x12E192 dummy_callback_rts_2 */
void dummy_callback_rts_2(void)
{
}
