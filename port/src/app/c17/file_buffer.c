/* Song settings and MIDI files share Creator's temporary screen buffer. */
#include "song_files.h"

enum { input_bytes = 16000, full_buffer = 1, write_failed = 2, output_offset = 12 };

static void read_block(void)
{
    long count = st_long(st_scratch_size_long) + 1;
    st_put_long(st_file_read_index_long, -1);
    long read = Fread(st_word(st_input_handle_word), count, st_cell_pointer(st_scratch_ptr));
    /* A short read can also mean the file changed after the selector closed. */
    long start = st_long(st_file_bytes_read_long);
    if (read < st_long(st_input_file_size_long) - start && read < count)
        st_put_long(st_input_file_size_long, start + (read > 0 ? read : 0));
}

/* 0x12D19C read_file_buffered */
/* handle + handle_bias starts reading that file into the screen buffer; any other command returns the next
   byte, or -1 at the end of the file. */
short read_file_buffered(short command)
{
    if (command > handle_bias) {
        short file = (short)(command - handle_bias);
        st_put_word(st_input_handle_word, file);
        reserve_screen_buffer(1, 1, input_bytes);
        st_put_long(st_file_bytes_read_long, 0);
        Fseek(0, file, 0);
        read_block();
        return 0;
    }
    long used = st_long(st_file_bytes_read_long);
    if (used >= st_long(st_input_file_size_long))
        return -1;
    if (st_long(st_file_read_index_long) >= st_long(st_scratch_size_long)) {
        read_block();
        if (used >= st_long(st_input_file_size_long))
            return -1;
    }
    long index = st_long(st_file_read_index_long) + 1;
    st_put_long(st_file_read_index_long, index);
    st_put_long(st_file_bytes_read_long, used + 1);
    return st_cell_pointer(st_scratch_ptr)[index];
}

/* 0x12D978 read_file_bytes */
short read_file_bytes(long count, void *data)
{
    unsigned char *out = data;
    for (long index = 0; index < count; ++index) {
        short value = read_file_buffered(0);
        if (value < 0)
            return 0;
        out[index] = (unsigned char)value;
    }
    return (short)(count >= 0);
}

/* 0x12D9A2 skip_file_bytes */
short skip_file_bytes(long count)
{
    for (long index = 0; index < count; ++index) {
        if (read_file_buffered(0) < 0)
            return 0;
    }
    return (short)(count >= 0);
}

/* 0x12D248 open_read_file */
short open_read_file(void *mask, void *path, long filename)
{
    file_screen_if_needed();
    if (select_file(mask, path, filename))
        return -1;
    void *name = st_pointer((uint32_t)filename);
    long size = file_size(path, name);
    st_put_long(st_input_file_size_long, size);
    if (size >= 0) {
        short file = open_file_in_path(0, path, name);
        if (file > 0) {
            renew_song_and_wait_for_header(show_busy_mouse(), 0);
            set_decoded(st_move_depth_ptr, 1);
            read_file_buffered((short)(file + handle_bias));
            return file;
        }
    }
    alert_from_text(1, atari_mem + st_file_key_b3_open_read_file_byte);
    return -1;
}

/* 0x1134AA close_read_file */
void close_read_file(short file)
{
    Fclose(file);
    reserve_screen_buffer(show_arrow_mouse(), 0, 0);
    set_decoded(st_move_depth_ptr, 0);
    set_decoded(st_relocate_ptr, relocation_mask);
}

static short flush_file(void)
{
    if (st_word(st_write_pending_word) == full_buffer) {
        st_put_word(st_write_pending_word, 0);
        if (alert_from_text(1, atari_mem + st_file_key_o2_byte) == 1)
            return full_buffer;
    }
    uint32_t start = (uint32_t)st_long(st_file_write_start_ptr);
    long count = (long)((uint32_t)st_long(st_file_write_cursor_ptr) - start);
    if (count > 0 && Fwrite(st_word(st_output_handle_word), count, st_pointer(start)) != count) {
        st_put_word(st_write_pending_word, write_failed);
        show_file_write_error();
    }
    st_put_long(st_file_write_cursor_ptr, (long)start);
    return st_word(st_write_pending_word);
}

/* 0x12D0C0 write_file_byte */
/* Commands: up to handle_bias, a byte to buffer; handle + handle_bias, start output to that file, buffered
   in song memory behind object 1's header; flush_output, write the buffer out. The buffer ends at the loader's
   memory limit: then full_buffer is returned and the next flush shows an alert first. */
short write_file_byte(short command)
{
    if (command <= handle_bias) {
        uint32_t cursor = (uint32_t)st_long(st_file_write_cursor_ptr);
        if (cursor >= be_read32(st_cell_pointer(st_limit_ptr))) {
            st_put_word(st_write_pending_word, full_buffer);
            return full_buffer;
        }
        *st_pointer(cursor) = (unsigned char)command;
        st_put_long(st_file_write_cursor_ptr, (long)(cursor + 1));
        return 0;
    }
    if (command < flush_output) {
        short file = (short)(command - handle_bias);
        st_put_word(st_output_handle_word, file);
        Fseek(0, file, 0);
        long start = svc_15(object_header, 1) + output_offset;
        st_put_long(st_file_write_cursor_ptr, start);
        st_put_long(st_file_write_start_ptr, start);
        st_put_word(st_write_pending_word, 0);
        return (short)(start - output_offset);
    }
    if (command == flush_output)
        return flush_file();
    return st_word(st_write_pending_word);
}
