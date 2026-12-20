/* Keyboard focus uses distance between right edges and baselines.
   Horizontal movement gives a fivefold penalty to changing rows. */
#include "page_focus.h"

enum {
    no_match = 30000,   /* distance meaning no field lies in the requested direction */
    no_group = -1,
    fast_step = 12,     /* cells moved per arrow key while any modifier key is held */
    row_weight = 5,
    blank = 0x20        /* space written into emptied text cells */
};

struct focus_match {
    short index, group, left, baseline, distance;
};

/* Returns the left or top of the cell in a repeated field nearest to position, stepped one cell
   (or fast_step cells) in the direction of movement when that axis matches. */
static short cell_origin(short position, short start, short extent, short size, short direction, short backward)
{
    if (size <= 0 || extent < size)
        return start;
    short cell = (short)((short)(position - start) / size);
    short step = st_word(st_event_keys_word) ? fast_step : 1;
    short last = (short)(extent / size - 1);
    if (direction == backward && cell > 0)
        cell = (short)(cell - step);
    if (direction == backward + 1 && cell * size < extent - size)
        cell = (short)(cell + step);
    if (cell < 0)
        cell = 0;
    if (cell > last)
        cell = last;
    return (short)(start + cell * size);
}

static bool in_direction(const struct page_cursor *from, const struct page_cursor *candidate, short direction)
{
    switch (direction) {
    case move_left: return candidate->left < from->left;
    case move_right: return candidate->left > from->left;
    case move_up: return candidate->baseline < from->baseline;
    case move_down: return candidate->baseline > from->baseline;
    default: return true;
    }
}

static void consider_field(struct focus_match *best, const struct page_cursor *from, struct page_cursor candidate,
                           const void *field, short group, short direction)
{
    short kind = descriptor_word(field, field_flags);
    short size = descriptor_word(field, cell_size);
    if (kind == horizontal_cells) {
        candidate.left = cell_origin(from->left, candidate.left, candidate.width, size, direction, move_left);
        candidate.width = size;
    } else if (kind == vertical_cells) {
        candidate.baseline = cell_origin(from->baseline, candidate.baseline, candidate.height,
                                         size, direction, move_up);
    }
    if (!in_direction(from, &candidate, direction))
        return;

    short across = (short)(candidate.left + candidate.width - from->left - from->width);
    short down = (short)(candidate.baseline - from->baseline);
    int weight = direction == move_left || direction == move_right ? row_weight : 1;
    short distance = (short)(pc_abs(across) + weight * pc_abs(down));
    if (distance < best->distance)
        *best = (struct focus_match){candidate.index, group, candidate.left, candidate.baseline, distance};
}

static struct focus_match nearest_field(void *tree, void *fields, short count, short direction,
                                        const struct page_cursor *from)
{
    struct focus_match best = {from->index, no_group, 0, 0, no_match};
    short index = (short)(count - 1);
    /* Edit modes (negative) search only the current field, or the field whose index is stored
       negated in its item word. */
    if (direction < 0) {
        short item = descriptor_word(field_at(fields, from->index), field_item);
        index = item < 0 ? (short)-item : from->index;
    }
    /* Walk ordinary fields backwards, but a group's children forwards.
       Keeping the first tie is significant for overlapping controls. */
    for (; index >= 0; --index) {
        short group = no_group;
        short first = index;
        short end = (short)(index + 1);
        if (descriptor_word(field_at(fields, index), field_flags) == field_group) {
            group = index;
            prepare_field_page_item(index);
            unsigned char *parent = page_descriptor(index);
            first = descriptor_word(parent, first_child);
            end = (short)(first + descriptor_word(parent, child_count));
        }
        for (short child = first; child < end; ++child) {
            unsigned char *field = field_at(fields, child);
            if (descriptor_word(field, field_format) & skip_field)
                continue;
            short item = descriptor_word(field, field_item);
            if (item < 0 || (descriptor_word(page_object(tree, item), object_flags) & object_hidden))
                continue;
            consider_field(&best, from, object_cursor(tree, child, item), field, group, direction);
        }
        if (direction < 0)
            break;
    }
    return best;
}

static void write_character(void *field, uint32_t address, long value, short left, short baseline)
{
    write_field_value((long)st_address(field), (long)address, (short)((uint32_t)value >> word_bits_in_long),
                      (short)value, 0, 0);
    draw_parameter_field(value, descriptor_word(field, field_format), left, baseline, 0, 0);
}

/* Insertion shifts from the right, deletion from the cursor. The ST
   leaves the final cell alone when no character can be shifted. */
static void shift_characters(struct page_cursor *cursor, void *field, uint32_t page, short mode, short stride,
                             short size, short columns)
{
    short first = st_word(st_page_index_word);
    short last = (short)(columns - 1);
    if (first >= last)
        return;
    bool inserting = mode == insert_cell;
    int direction = inserting ? -1 : 1;
    int cell = inserting ? last : first;
    int stop = inserting ? first : last;
    int left = cursor->left + (cell - first) * size;
    for (; cell != stop; cell += direction) {
        uint32_t address = page + (uint32_t)(short)(cell * stride);
        long value = blank;
        if (mode != clear_cells) {
            uint32_t source = address + (uint32_t)(direction * stride);
            value = read_field_value(field, st_pointer(source));
        }
        write_character(field, address, value, (short)left, cursor->baseline);
        left += direction * size;
    }
    write_character(field, page + (uint32_t)(short)(stop * stride), blank, (short)left, cursor->baseline);
}

/* Selects the matched cell in a repeated field and applies a text edit mode to character cells. */
static void focus_cell(struct page_cursor *cursor, const struct focus_match *best, void *fields,
                       uint32_t page, short mode)
{
    unsigned char *field = field_at(fields, cursor->index);
    short kind = descriptor_word(field, field_flags);
    short size = descriptor_word(field, cell_size);
    if (size <= 0)
        return;
    if (kind == vertical_cells) {
        select_cell(cursor, field, (short)((short)(best->baseline - cursor->baseline) / size));
    } else if (kind == horizontal_cells) {
        short cell = (short)((short)(best->left - cursor->left) / size);
        short columns = (short)(cursor->width / size);
        unsigned char *value = field_at(fields, descriptor_word(field, cell_descriptor));
        bool editing = mode >= insert_cell && mode <= backspace_cell && field_type(value) == character_format;
        if (editing && mode == backspace_cell && cell > 0)
            --cell;
        if (editing && mode == clear_cells)
            cell = 0;
        select_cell(cursor, field, cell);
        if (editing)
            shift_characters(cursor, value, page, mode, descriptor_word(field, cell_stride), size, columns);
    }
}

/* 0x102512 edit_selected_page_field
   Moves the focus frame (edit modes 0..3 are directions, -1 initial focus) or edits a text cell
   (modes -2..-5, only for a character field with a negative item word). Returns 1 when a field was found. */
short edit_selected_page_field(short field_count, short edit_mode, void *tree, void *fields, long page_data,
                               long object_out, long index_out, long x_out, long y_out, long width_out,
                               long height_out, long offset_out)
{
    st_put_word(st_digit_timeout_word, 0);
    unsigned char *current = field_at(fields, output_word(index_out));
    if (edit_mode < initial_focus &&
        (field_type(current) != character_format || descriptor_word(current, field_item) >= 0))
        return 0;
    short displacement = edit_mode < 0 ? st_word(st_data_offset_word) : 0;
    hide_mouse();
    draw_frame_and_check_dongle(frame_clear, frame_clear, 0, 0, 0, 0);
    struct page_cursor cursor = {
        output_word(object_out), output_word(index_out), output_word(x_out), output_word(y_out),
        output_word(width_out), output_word(height_out), output_word(offset_out)
    };
    struct focus_match best = nearest_field(tree, fields, field_count, edit_mode, &cursor);
    if (best.distance < no_match || edit_mode == initial_focus) {
        if (best.group != no_group)
            prepare_field_page_item(best.group);
        else
            st_put_word(st_data_offset_word, displacement);
        short item = descriptor_word(field_at(fields, best.index), field_item);
        cursor = object_cursor(tree, best.index, item);
        focus_cell(&cursor, &best, fields, (uint32_t)page_data, edit_mode);
        save_cursor(&cursor, object_out, index_out, x_out, y_out, width_out, height_out, offset_out);
    }
    st_put_word(st_selected_page_word, cursor.index);
    unsigned char *selected = field_at(fields, cursor.index);
    compute_field_drawing_bounds(cursor.width, cursor.height, selected);
    draw_frame_and_check_dongle(frame_select, frame_select, cursor.left, cursor.baseline, cursor.width, cursor.height);
    report_page_value(read_field_value(selected, st_pointer((uint32_t)page_data + (uint32_t)cursor.offset)));
    return (short)(best.distance < no_match);
}
