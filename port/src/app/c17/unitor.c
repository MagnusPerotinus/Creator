/* C-Lab Unitor and sync accessory commands share the same position.
   Midiws takes a last byte index. The loader hook takes one signed byte. */
#include "song_panel.h"

/* stopped_code, moving_code, locate_code: command byte of the Unitor position
   message; sync_*: the matching byte of the sync accessory message.
   cycle_prefix: ST address of the sysex sent before the cycle messages.
   extension_call: XBIOS opcode whose call 2 reads and call 1 sets the output
   state around a command. link_flags: byte offset in the block at st_loader_f8_ptr.
   set_bit, clear_bit: send_unitor_command codes from 64 switch an output on, from
   128 off; the code minus the base is the output number (six per sysex group).
   toggle_position, cancel_position: further send_unitor_command codes. */
enum {
    data_start = 7, digits = 6, nibble_bits = 4, nibble_mask = 15, end_sysex = 0xf7,
    position_limit = 0xfff00, reference_lead = 4000, time_bytes = 10, format_factor = 32,
    stopped_code = 0x12, moving_code = 0x15, locate_code = 0x18,
    sync_stop = 0x7a, sync_play = 0x7d, sync_locate = 0x7c, sync_saved = 0x79,
    cycle_prefix = 0x3349d, cycle_pause = 4000, reset_pause = 5000,
    extension_call = 0x6c81, link_flags = 34, port_shift = 5, set_bit = 64, clear_bit = 128,
    enable = 0x11, disable = 0x12, shift_mask = 63, mask_bits = 32, group_size = 6, a_length = 8, m_length = 9,
    toggle_position = 22, cancel_position = 21, short_message = 6, position_message = 10
};

static void pause_output(int cycles)
{
    for (volatile int remaining = cycles; remaining >= 0; --remaining) {
    }
}

/* 0x11CC08 send_number_sysex */
void send_number_sysex(short count)
{
    uint32_t bits = (uint32_t)st_long(st_unitor_command_state_long);
    unsigned char *message = atari_mem + st_sysex_number_message_byte;
    for (int digit = 0; digit < digits; ++digit) {
        message[data_start + digit] = (unsigned char)('0' | (bits & nibble_mask));
        bits >>= nibble_bits;
    }
    atari_mem[st_sysex_number_digits_byte + count] = end_sysex;
    Midiws((short)(count + data_start), message);
}

/* 0x11CCB6 send_sysex_bytes */
void send_sysex_bytes(short last_index, void *message_data)
{
    typedef long byte_fn(short);
    const int8_t *bytes = message_data;
    for (int index = 0; index <= last_index; ++index) {
        byte_fn *output = (byte_fn *)(uintptr_t)st_cell_pointer(st_loader_15c_callback);
        if (output)
            output(bytes[index]);
    }
}

/* 0x11CCDC send_sysex_message_pair */
void send_sysex_message_pair(void *first, void *second)
{
    send_sysex_bytes(message_length_to_f7(first), first);
    send_sysex_bytes(message_length_to_f7(second), second);
}

/* 0x11CD00 send_sysex_preamble_and_pair */
void send_sysex_preamble_and_pair(void *first, void *second, long prefix)
{
    void *message = st_pointer((uint32_t)prefix);
    send_sysex_bytes(message_length_to_f7(message), message);
    pause_output(cycle_pause);
    send_sysex_message_pair(first, second);
}

static void position_codes(unsigned char command, unsigned char sync)
{
    atari_mem[st_unitor_smpte_command_byte] = command;
    atari_mem[st_sync_sysex_command_byte] = sync;
}

static void cycle_messages(bool start, bool via_loader)
{
    void *first = atari_mem + (start ? st_unitor_sysex_12_71_22_byte : st_unitor_sysex_12_71_21_byte);
    void *second = atari_mem + (start ? st_sync_sysex_4e_33_byte : st_sync_sysex_4e_32_byte);
    long prefix = (long)st_address(atari_mem + cycle_prefix);
    if (via_loader)
        send_sysex_preamble_and_pair(first, second, prefix);
    else
        send_messages_with_pause(first, second, prefix);
}

/* 0x11CD32 send_tempo_cycle_messages */
void send_tempo_cycle_messages(long ending)
{
    typedef long begin_fn(void);
    begin_fn *begin = (begin_fn *)(uintptr_t)st_cell_pointer(st_loader_158_callback);
    if (begin)
        begin();
    if (!ending) {
        if (!(decoded(st_cycle_flags_ptr) & 2))
            return;
        if (st_word(st_unitor_cycle_word)) {
            cycle_messages(true, true);
            st_put_word(st_tempo_position_sent_word, 1);
        } else {
            send_sysex_message_pair(atari_mem + st_unitor_sysex_11_18_byte, atari_mem + st_sync_sysex_56_byte);
            st_put_word(st_cycle_sent_word, 1);
        }
        return;
    }
    if (st_word(st_unitor_cycle_word)) {
        cycle_messages(false, true);
        pause_output(cycle_pause);
    } else if (decoded(st_cycle_flags_ptr) & 2) {
        st_put_word(st_transport_button_state_word, 1);
        st_read_pointer(st_cell_pointer(st_loader_ptr))[second_cycle_offset] = 0;
        set_decoded(st_cycle_flags_ptr, decoded(st_cycle_flags_ptr) & ~2);
    }
    send_sysex_message_pair(atari_mem + st_unitor_sysex_11_45_byte, atari_mem + st_sync_sysex_57_byte);
    st_put_word(st_cycle_sent_word, 0);
    if (decoded(st_cycle_flags_ptr) & 1) {
        position_codes(moving_code, sync_play);
        send_sysex_message_pair(atari_mem + st_unitor_position_sysex_byte, atari_mem + st_sync_position_sysex_byte);
    }
}

/* 0x11CE42 position_to_smpte_message */
short position_to_smpte_message(long tick)
{
    long time = 0;
    if (tick < 0) {
        time = (long)(0u - (uint32_t)tick);
    } else {
        unsigned char reference[4] = {0};
        short error = resolve_sync_time_reference(tick > position_limit ? position_limit : tick, reference);
        if (error && error != 2)
            return 0;
        time = error ? st_long(st_reference_format_long) - reference_lead : (long)be_read32(reference);
    }
    /* The decoder writes five words. The messages use the low bytes
       of the first four, with the frame format above the hour bits. */
    unsigned char words[time_bytes] = {0};
    decode_smpte_position(time < 0 ? 0 : time, words);
    unsigned char *unitor = atari_mem + st_unitor_smpte_hours_byte;
    unsigned char *sync = atari_mem + st_sync_sysex_hours_byte;
    words[1] = (unsigned char)(words[1] + (decoded(st_frame_format_ptr) & 3) * format_factor);
    for (int part = 0; part < 4; ++part)
        sync[part] = unitor[part] = words[2 * part + 1];
    if (decoded(st_run_ptr))
        position_codes(moving_code, sync_play);
    else
        position_codes(stopped_code, sync_stop);
    return 1;
}

/* 0x11CE0E send_unitor_position */
void send_unitor_position(void)
{
    if (st_word(st_unitor_word)) {
        uint32_t start = (uint32_t)song_header_get(locator_setting);
        start += be_read32(st_cell_pointer(st_pre_roll_ptr));
        position_to_smpte_message((long)(start - (uint32_t)song_header_get(bar_length_offset)));
    }
}

static void select_output(short command)
{
    bool set = command < clear_bit;
    short index = (short)(command - (set ? set_bit : clear_bit));
    unsigned shift = (unsigned)index & shift_mask;
    uint32_t bit = shift < mask_bits ? 1u << shift : 0;
    uint32_t mask = (uint32_t)st_long(st_unitor_command_state_long);
    atari_mem[st_unitor_m_command_byte] = atari_mem[st_unitor_a_command_byte] = set ? enable : disable;
    st_put_long(st_unitor_command_state_long, (long)(set ? mask | bit : mask & ~bit));
    for (short count = 2; count <= digits; count += 2)
        send_number_sysex(count);

    atari_mem[st_unitor_a_low_byte] = 0;
    atari_mem[st_unitor_m_low_byte] = 0;
    atari_mem[st_unitor_m_middle_byte] = 0;
    atari_mem[st_unitor_a_parameter_byte] = set_bit;
    atari_mem[st_unitor_m_parameter_byte] = set_bit;
    static const enum st_cell banks[] = {
        st_unitor_a_low_byte, st_unitor_a_parameter_byte, st_unitor_m_low_byte,
        st_unitor_m_middle_byte, st_unitor_m_parameter_byte
    };
    if (index >= 0 && index < (int)(sizeof banks / sizeof banks[0]) * group_size)
        atari_mem[banks[index / group_size]] |= (unsigned char)(1u << (index % group_size));
    if (index < 2 * group_size)
        Midiws(a_length, atari_mem + st_unitor_sysex_13_11_a_byte);
    else
        Midiws(m_length, atari_mem + st_unitor_sysex_13_11_m_byte);
}

static void stop_position(void)
{
    if (st_word(st_tempo_position_sent_word)) {
        st_put_word(st_tempo_position_sent_word, 0);
        cycle_messages(false, false);
    }
}

/* Send the Unitor and sync accessory messages for a send_unitor_command code.
   2 sends the message used when a cycle starts and 3 the one used when it ends;
   0 sends the latter plus 11 12 / 53. 1 sends the start message, or with cycle on
   a play position at the left locator. */
static void transport_command(short command)
{
    enum {
        reset_outputs = 4, locate = 5, wind_back = 6, wind_forward = 7, query = 8,
        set_position = 11, start = 12, send_sync = 23, saved_position = 24
    };
    long tick = st_long(st_requested_position_long);
    switch (command) {
    case 0:
    case 3:
        send_two_messages(atari_mem + st_unitor_sysex_11_45_byte, atari_mem + st_sync_sysex_57_byte);
        st_put_word(st_cycle_sent_word, 0);
        if (!command) {
            send_two_messages(atari_mem + st_unitor_sysex_11_12_byte, atari_mem + st_sync_sysex_53_byte);
            st_put_word(st_unitor_cycle_word, 0);
        }
        stop_position();
        break;
    case cancel_position:
        stop_position();
        break;
    case 1:
        if (!song_header_get(cycle_offset)) {
            send_two_messages(atari_mem + st_unitor_sysex_11_15_byte, atari_mem + st_sync_sysex_50_byte);
            break;
        }
        tick = song_header_get(locator_setting);
        position_to_smpte_message(tick - song_header_get(bar_length_offset));
        position_codes(moving_code, sync_play);
        send_two_messages(atari_mem + st_unitor_position_sysex_byte, atari_mem + st_sync_position_sysex_byte);
        break;
    case 2:
        send_two_messages(atari_mem + st_unitor_sysex_11_18_byte, atari_mem + st_sync_sysex_56_byte);
        st_put_word(st_cycle_sent_word, 1);
        break;
    case reset_outputs:
        st_put_long(st_unitor_command_state_long, 0);
        Midiws(a_length, atari_mem + st_unitor_sysex_13_13_a_byte);
        pause_output(reset_pause);
        Midiws(m_length, atari_mem + st_unitor_sysex_13_13_m_byte);
        pause_output(reset_pause);
        break;
    case locate:
    case set_position:
        if (position_to_smpte_message(tick - song_header_get(bar_length_offset))) {
            if (command == locate)
                position_codes(locate_code, sync_locate);
            send_two_messages(atari_mem + st_unitor_position_sysex_byte, atari_mem + st_sync_position_sysex_byte);
        }
        break;
    case wind_back: send_two_messages(atari_mem + st_unitor_sysex_11_1a_byte, atari_mem + st_sync_sysex_52_byte); break;
    case wind_forward: send_two_messages(atari_mem + st_unitor_sysex_11_19_byte, atari_mem + st_sync_sysex_51_byte); break;
    case query: Midiws(short_message, atari_mem + st_unitor_sysex_12_24_byte); break;
    case start: send_two_messages(atari_mem + st_unitor_sysex_11_15_byte, atari_mem + st_sync_sysex_50_byte); break;
    case toggle_position:
        cycle_messages(!st_word(st_tempo_position_sent_word), false);
        st_put_word(st_tempo_position_sent_word, !st_word(st_tempo_position_sent_word));
        st_put_word(st_unitor_cycle_word, 0);
        break;
    case send_sync: Midiws(short_message, atari_mem + st_sync_sysex_7e_byte); break;
    case saved_position:
        position_to_smpte_message((long)(0u - be_read32(st_cell_pointer(st_saved_position_ptr))));
        atari_mem[st_sync_sysex_command_byte] = sync_saved;
        Midiws(position_message, atari_mem + st_sync_position_sysex_byte);
        send_unitor_position();
        break;
    default: select_output(command); break;
    }
}

/* 0x11CF1A send_unitor_command
   With a Unitor active, send command on the click port with the loader's link
   flags forced on, then restore port, flags and output state. Returns 0 when no
   Unitor is in use. */
short send_unitor_command(short command)
{
    if (!st_word(st_unitor_word))
        return 0;
    unsigned char *port = st_pointer((uint32_t)svc_15(3, 1));
    unsigned char saved = *port;
    *port = (unsigned char)((short)be_read16(st_cell_pointer(st_click_port_ptr) + 4) >> port_shift);
    short previous = (short)xbios(extension_call, 2, 2);
    xbios(extension_call, 1, 2, 1);
    unsigned char *link = st_read_pointer(st_cell_pointer(st_loader_f8_ptr)) + link_flags;
    unsigned char flags = *link;
    *link = UINT8_MAX;
    transport_command(command);
    start_wait_timer();
    send_unitor_position();
    xbios(extension_call, 1, 2, previous);
    *link = flags;
    wait_timer_passed(3);
    *port = saved;
    return 1;
}
