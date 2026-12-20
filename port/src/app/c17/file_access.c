/* GEMDOS works on names relative to the selected drive. The disk
   transfer area holds an unaligned big-endian size at byte 26. */
#include "song_files.h"

enum { dta_bytes = 44, size_field = 26, create_mode = 0x2000, drive_prefix = 2 };

/* 0x12CDDE build_current_path */
void build_current_path(void *path, void *mask)
{
    char *text = path;
    text[0] = (char)('A' + Dgetdrv());
    text[1] = ':';
    Dgetpath(text + drive_prefix, 0);
    append_text(path, mask);
}

/* 0x12CE12 select_file */
short select_file(void *mask, void *path, long filename)
{
    unsigned char button[2] = {0};
    build_current_path(path, mask);
    return fsel_input(path, (char *)st_pointer((uint32_t)filename), button) && be_read16(button) ? 0 : -1;
}

/* 0x12CE4A set_drive_and_path */
/* Make the drive and folder of "X:\folder\mask" current. The text after the last backslash is cleared
   in `path` itself. */
short set_drive_and_path(void *path)
{
    char *text = path;
    Dsetdrv((short)(text[0] - 'A'));
    short length = text_length_word(path);
    short end = length;
    while (end >= drive_prefix && text[end] != '\\')
        --end;
    if (end < drive_prefix)
        return -1;
    memset(text + end + 1, 0, (size_t)(length - end));
    return Dsetpath(text + drive_prefix);
}

static short search_file(void *name, long *size)
{
    /* GEMDOS retains the pointer until the next search. */
    static unsigned char dta[dta_bytes];
    Fsetdta(dta);
    short error = Fsfirst(name, 0);
    if (!error && size)
        *size = (long)be_read32(dta + size_field);
    return error;
}

/* 0x12CFFA file_size */
long file_size(void *path, void *name)
{
    long size = -1;
    if (!set_drive_and_path(path))
        search_file(name, &size);
    return size;
}

/* 0x12CE80 read_file_part */
long read_file_part(long offset, long count, void *path, void *name, long destination)
{
    long size = file_size(path, name);
    if (offset < 0 || count < 0 || size < offset || count > size - offset)
        return -1;
    short handle = (short)Fopen(name, 0);
    if (handle <= 0)
        return -1;
    long read = -1;
    if (Fseek(offset, handle, 0) >= 0)
        read = Fread(handle, count, st_pointer((uint32_t)destination));
    Fclose(handle);
    return read == count ? read : -1;
}

/* 0x12CEFE open_file_in_path */
short open_file_in_path(short mode, void *path, void *name)
{
    if (set_drive_and_path(path) || search_file(name, NULL))
        return -1;
    short file = (short)Fopen(name, mode);
    return file > 0 ? file : -1;
}

/* 0x12CF46 create_file */
/* Create `name` in the folder of `path`. A file that already exists is not overwritten: the write
   error alert shows and -1 is returned. */
short create_file(void *path, void *name)
{
    if (!set_drive_and_path(path) && search_file(name, NULL) < 0) {
        short file = (short)Fcreate(name, create_mode);
        if (file > 0) {
            Fseek(0, file, 0);
            return file;
        }
    }
    show_file_write_error();
    return -1;
}

/* 0x12CFAE write_whole_file */
long write_whole_file(long count, void *path, void *name, long source)
{
    if (count < 0)
        return -1;
    short handle = create_file(path, name);
    if (handle < 0)
        return -1;
    long written = Fwrite(handle, count, st_pointer((uint32_t)source));
    Fclose(handle);
    if (written != count) {
        delete_file(path, name);
        show_file_write_error();
        return -1;
    }
    return written;
}

/* 0x12D036 rename_file */
void rename_file(void *path, void *name, long replacement)
{
    if (!set_drive_and_path(path) && !search_file(name, NULL))
        Frename(0, name, (char *)st_pointer((uint32_t)replacement));
}

/* 0x12D07E delete_file */
void delete_file(void *path, void *name)
{
    if (!set_drive_and_path(path) && !search_file(name, NULL))
        Fdelete(name);
}
