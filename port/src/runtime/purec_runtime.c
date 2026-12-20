/* Pure C operated on 16-bit integers. Its character operations use the
   low byte and ASCII ranges, independent of the Windows locale. */
#include "creator_c.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum {
    ctype_lower = 4,
    ctype_upper = 8,
    high_byte = 0xff00,
    decimal_base = 10
};

static bool is_digit(unsigned char character)
{
    return character >= '0' && character <= '9';
}

char *pc_strcpy(char *destination, const char *source)
{
    return strcpy(destination, source);  // NOLINT(clang-analyzer-security.insecureAPI.strcpy): Pure C supplies no size
}

char *pc_strcat(char *destination, const char *source)
{
    return strcat(destination, source);  // NOLINT(clang-analyzer-security.insecureAPI.strcpy): Pure C supplies no size
}

short pc_atoi(const char *text)
{
    while (*text == ' ' || (*text >= '\t' && *text <= '\r')) {
        ++text;
    }
    const bool negative = *text == '-';
    if (negative || *text == '+') {
        ++text;
    }
    uint16_t value = 0;
    while (is_digit((unsigned char)*text)) {
        value = (uint16_t)(value * decimal_base + (*text++ - '0'));
    }
    return (short)(negative ? -value : value);
}

short pc_isdigit(short character)
{
    return is_digit((unsigned char)character) ? -1 : 0;
}

short pc_islower(short character)
{
    const unsigned char value = (unsigned char)character;
    return value >= 'a' && value <= 'z' ? ctype_lower : 0;
}

short pc_isupper(short character)
{
    const unsigned char value = (unsigned char)character;
    return value >= 'A' && value <= 'Z' ? ctype_upper : 0;
}

/* ASCII a-z to upper case in the low byte; the high byte is kept. */
short pc_char_translate(short character)
{
    unsigned mapped = (unsigned char)character;
    if (pc_islower(character))
        mapped -= 'a' - 'A';
    return (short)((character & high_byte) | mapped);
}

short pc_abs(short value)
{
    return value < 0 ? (short)-value : value;
}

/* Pure C multiplies modulo 2^32. Preserve the port's zero-divisor rule:
   division or remainder by zero gives 0.
   At LONG_MIN / -1 the 68000 magnitude routine returns the high bit set.
   Avoid evaluating the overflowing signed division or remainder in C. */
long pc_lmul(long first, long second)
{
    return (long)((unsigned long)first * (unsigned long)second);
}

unsigned long pc_ulmul(unsigned long first, unsigned long second)
{
    return first * second;
}

long pc_ldiv(long dividend, long divisor)
{
    if (divisor == -1 && dividend == LONG_MIN) {
        return LONG_MIN;
    }
    return divisor == 0 ? 0 : dividend / divisor;
}

long pc_lmod(long dividend, long divisor)
{
    return divisor == 0 || divisor == -1 ? 0 : dividend % divisor;
}

unsigned long pc_uldiv(unsigned long dividend, unsigned long divisor)
{
    return divisor == 0 ? 0 : dividend / divisor;
}

/* Windows releases the heap on exit. The ST program found no 68881. */
void pc_free_all_blocks(void) {}
long pc_fpu_init(void) { return 0; }
void pc_fpu_probe(void) {}
