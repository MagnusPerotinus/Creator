/* Creator's event-field byte code. Each bank holds five ST pointers to
   32-bit registers. Instructions start with an opcode and one operand. */
#include "creator_c.h"
#include "editor_services.h"
#include "st_memory.h"
#include <string.h>

/* The interpreter block: the input bank at 0, the output bank at output_bank, pointers to the flag
   words and to the program at flags_slot and program_slot. bit_program is the ST address of the
   program's built-in byte code that the run_bits opcode runs. Opcodes 0x4F-0x69 are reserved. */
enum {
    output_bank = 0x14, flags_slot = 0x28, program_slot = 0x2c,
    bit_program = 0x346ca, flag_bytes = 12, carry_bytes = 64,
    bit_count = 32, shift_mask = 63, byte_bits = 8, escape = 10, high_bit = 0x80,
    zero_output = 0x02, zero_flags = 0x04, flag_and_many = 0x05,
    test_input = 0x06, test_clear = 0x09, invert_range = 0x0b, flag_and_one = 0x0d,
    copy_input = 0x0f, sum_registers = 0x10, and_flags = 0x11, clear_range = 0x13,
    emit_one = 0x15, emit_clear = 0x19, multiply = 0x27, subtract = 0x2f,
    run_bits = 0x30, add = 0x37, add_alt = 0x38, emit_set = 0x3b, halt = 0x40,
    emit_many = 0x44, literal = 0x4a, subtract_alt = 0x4e,
    first_reserved = 0x4f, last_reserved = 0x69, copy_alt = 0x6a,
    read_event = 0x70, copy_output = 0x8b, set_output = 0x98,
    shift_right = 0xbd, sum_bits = 0xcf, add_word = 0xd1, shift_left = 0xec
};

static unsigned char *bit_register(unsigned char *bank, unsigned char bit)
{
    return st_read_pointer(bank + 4 * (bit / bit_count));
}

static void emit(unsigned char *output, unsigned char bit)
{
    set_long_bit((char)bit, bit_register(output, bit));
}

/* The four AND variants differ in whether they also write a flag and
   whether a count byte precedes the output bit numbers. */
static const unsigned char *emit_if(int opcode, int first, const unsigned char *code,
                                    unsigned char *flags, unsigned char *output)
{
    int second = *code++;
    int match = test_word_bit((short)first, flags) && test_word_bit((short)second, flags);
    if (opcode == flag_and_one || opcode == flag_and_many || opcode == and_flags) {
        if (match)
            set_word_bit(*code, flags);
        ++code;
    }
    if (opcode == and_flags)
        return code;
    int count = opcode == flag_and_many || opcode == emit_many ? *code++ : 1;
    if (match) {
        for (int item = 0; item < count; ++item)
            emit(output, code[item]);
    }
    return code + count;
}

static uint32_t calculate(int opcode, uint32_t value, unsigned amount)
{
    switch (opcode) {
    case multiply:
        return value * amount;
    case subtract:
    case subtract_alt:
        return value - amount;
    case shift_right:
        amount &= shift_mask;
        if (amount >= bit_count)
            amount = bit_count - 1;
        return (uint32_t)((int32_t)value >> amount);
    case shift_left:
        amount &= shift_mask;
        return amount < bit_count ? value << amount : 0;
    default:
        return value + amount;
    }
}

static long add_registers(long first, long second, unsigned char extra)
{
    unsigned char sum[4], carries[carry_bytes], valid[carry_bytes] = {0};
    combine_bit_registers(0, bit_count - 1, first, sum, carries, (long)st_address(valid), second, extra);
    return (long)be_read32(sum);
}

static void execute(unsigned char *input, unsigned char *flags, const unsigned char *code)
{
    unsigned char *output = input + output_bank;
    unsigned char local_flags[flag_bytes];
    for (;;) {
        int opcode = *code++;
        if (opcode == halt)
            return;
        unsigned char arg = *code++;
        switch (opcode) {
        case zero_output:
            store_register(arg, 0, output);
            break;
        case zero_flags:
            memset(flags, 0, 2u * arg);
            break;
        case set_output:
            emit(output, arg);
            break;
        case test_input:
        case test_clear:
        case emit_set:
        case emit_clear: {
            int set = test_long_bit((char)arg, bit_register(input, arg));
            if (set != (opcode == test_clear || opcode == emit_clear)) {
                if (opcode == test_input || opcode == test_clear)
                    set_word_bit(*code, flags);
                else
                    emit(output, *code);
            }
            ++code;
            break;
        }
        case and_flags:
        case flag_and_one:
        case flag_and_many:
        case emit_one:
        case emit_many:
            code = emit_if(opcode, arg, code, flags, output);
            break;
        case literal:
            store_register(*code++, arg, output);
            break;
        case copy_input:
        case copy_alt:
            store_register(*code++, load_register(arg, input), output);
            break;
        case copy_output:
            store_register(*code++, load_register(arg, output), input);
            break;
        case sum_bits:
        case sum_registers: {
            long first = load_register(arg, input);
            long second = load_register(code[0], input);
            long result = opcode == sum_bits ? add_registers(first, second, code[1])
                                              : (long)((uint32_t)first + (uint32_t)second + code[1]);
            store_register(code[2], result, output);
            code += 3;
            break;
        }
        case add:
        case add_alt:
        case add_word:
        case subtract:
        case subtract_alt:
        case multiply:
        case shift_left:
        case shift_right: {
            unsigned amount = *code++;
            if (opcode == add_word)
                amount = (amount << byte_bits) | *code++;
            uint32_t value = (uint32_t)load_register(arg, input);
            store_register(*code++, (long)calculate(opcode, value, amount), output);
            break;
        }
        case clear_range:
        case invert_range: {
            long value = load_register(arg, input);
            long result = opcode == clear_range ? clear_bit_range(value, code[0], code[1])
                                                 : invert_bit_range(value, code[0], code[1]);
            store_register(code[2], result, output);
            code += 3;
            break;
        }
        case read_event:
            store_register(*code++, event_field_as_long(arg), input);
            break;
        case run_bits:
            /* The embedded program clears six words at 2(SP). Keep them
               live in this invocation without exporting a stack address. */
            flags = local_flags;
            execute(input, flags, atari_mem + bit_program);
            break;
        default:
            if (opcode >= first_reserved && opcode <= last_reserved)
                form_alert(1, (const char *)atari_mem + st_bad_opcode_text);
            break;
        }
    }
}

/* 0x1243D6 interpret_byte_code */
void interpret_byte_code(void)
{
    unsigned char *input = st_cell_pointer(st_interpreter_ptr);
    execute(input, st_read_pointer(input + flags_slot), st_read_pointer(input + program_slot));
}

/* 0x124CF6 encode_text_codes: map characters above 127 through the event character table; one that
   stays above 127 is written as an escape byte (10) and its low seven bits. */
void encode_text_codes(void *source, void *destination)
{
    const unsigned char *text = source;
    unsigned char *out = destination;
    if (text == out) {
        /* Allow the string to expand in place, one escape per unmapped
           high character. Move the original out of the writer's path. */
        size_t length = strlen(source);
        size_t extra = 0;
        for (size_t index = 0; index < length; ++index) {
            if ((text[index] & high_bit) && (encode_event_character(text[index]) & high_bit))
                ++extra;
        }
        memmove(out + extra, text, length + 1);
        text += extra;
    }
    while (*text) {
        unsigned char value = *text++;
        if (value & high_bit)
            value = (unsigned char)encode_event_character(value);
        if (value & high_bit)
            *out++ = escape;
        *out++ = value & (high_bit - 1);
    }
    *out = 0;
}
