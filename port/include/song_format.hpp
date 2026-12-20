/* The song in memory, as the C-Lab loader lays it out: typed views of events and object headers.
   The song is raw big-endian bytes that the program, the loader services and the play routine all read and
   write; these views are the one place that knows the byte layout, so the code that uses them works with named
   fields instead of offsets (C++ Core Guidelines: keep pointer arithmetic in one small, checked place).

   An event is 6 bytes: long 0 = position (bits 0-19), status in byte 1 bits 4-7, bit 31 set on a continuation
   of the event before; byte 0 data 1 (note), byte 4 data 2 * 2 (velocity), byte 5 channel (bits 0-3) and flags
   (bits 4-7). A list ends with position 0xFFFFF. An object (track, arrange list, settings ...) starts with a
   0x2C-byte header, then its events; the song header has the table of object offsets at 0x400. */
#ifndef SONG_FORMAT_HPP
#define SONG_FORMAT_HPP

#include <compare>
#include <cstddef>
#include <cstdint>
#include <span>

#include "creator.h"

LOADER_VARS *loader_variables();                  /* loader_stub.c */

namespace song {

inline constexpr std::uint32_t first_bar = 0x1E00U;          /* position of bar 1 */
inline constexpr std::uint32_t position_mask = 0xFFFFFU;     /* bits 0-19 of an event's first long */
inline constexpr std::uint32_t list_end = 0xFFFFFU;          /* position of the event that ends a list */
inline constexpr std::uint32_t take_end = 0xFFFFEU;          /* position of a record take's end marker */
inline constexpr std::uint32_t status_bits = 0xFFF00000U;    /* data 1 and status in an event's first long */
inline constexpr std::size_t event_size = 6;
inline constexpr std::size_t object_header_size = 0x2C;
inline constexpr std::size_t object_table_offset = 0x400;    /* song header: long offsets of the objects */
inline constexpr unsigned char continuation_bit = 0x80;      /* in byte 0 */
inline constexpr unsigned status_mask = 0xF0;
inline constexpr unsigned channel_mask = 0x0F;
inline constexpr unsigned data_mask = 0x7F;

/* event status (byte 1, bits 4-7) */
inline constexpr unsigned status_notation = 0x00;
inline constexpr unsigned status_arrange = 0x30;             /* arrange list: a pattern into a column */
inline constexpr unsigned status_marker = 0x40;              /* sub-type 0 with data 1 = 0: loop */
inline constexpr unsigned status_hardware = 0x60;
inline constexpr unsigned status_pseudo = 0x70;              /* P_USER events */
inline constexpr unsigned status_note_off = 0x80;
inline constexpr unsigned status_note_on = 0x90;
inline constexpr unsigned status_poly_pressure = 0xA0;
inline constexpr unsigned status_controller = 0xB0;
inline constexpr unsigned status_program = 0xC0;
inline constexpr unsigned status_pressure = 0xD0;
inline constexpr unsigned status_bend = 0xE0;
inline constexpr unsigned status_sysex = 0xF0;

/* One 6-byte event in song memory (a view; it owns nothing). */
class Event {
public:
    explicit Event(unsigned char *address) : address_(address) { }

    [[nodiscard]] unsigned char *address() const { return address_; }
    [[nodiscard]] bool valid() const { return address_ != nullptr; }
    [[nodiscard]] std::span<unsigned char, event_size> bytes() const { return std::span<unsigned char, event_size>(address_, event_size); }
    [[nodiscard]] unsigned char &byte(std::size_t index) const { return bytes()[index]; }

    /* a byte at an offset from the event's start, also beyond it (SysEx data runs over the following events) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): an offset inside the event list
    [[nodiscard]] unsigned char *data(std::size_t offset) const { return address_ + offset; }

    [[nodiscard]] std::uint32_t raw() const { return be_read32(address_); }          /* the first long */
    void set_raw(std::uint32_t value) const { be_write32(address_, value); }
    [[nodiscard]] std::uint16_t tail() const { return be_read16(&byte(4)); }     /* bytes 4 and 5 */
    void set_tail(std::uint16_t value) const { be_write16(&byte(4), value); }

    [[nodiscard]] std::uint32_t position() const { return raw() & position_mask; }
    [[nodiscard]] bool ends_list() const { return position() >= list_end; }
    [[nodiscard]] bool is_continuation() const { return (byte(0) & continuation_bit) != 0; }
    [[nodiscard]] unsigned char data1() const { return byte(0); }
    [[nodiscard]] unsigned status() const { return byte(1) & status_mask; }
    [[nodiscard]] unsigned sub_status() const { return byte(1) & channel_mask; }  /* position bits 16-19 */
    [[nodiscard]] int data2() const { return byte(4) >> 1; }
    [[nodiscard]] unsigned char &flags() const { return byte(5); }               /* channel and flag bits */
    [[nodiscard]] unsigned channel() const { return byte(5) & channel_mask; }

    /* the next 6 bytes / the 6 bytes before */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): events lie one after another in the list
    [[nodiscard]] Event next() const { return Event(address_ + event_size); }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): events lie one after another in the list
    [[nodiscard]] Event previous() const { return Event(address_ - event_size); }
    /* the next event that is not a continuation */
    [[nodiscard]] Event next_event() const
    {
        Event event = next();
        while (event.is_continuation())
            event = event.next();
        return event;
    }

    /* the event before: back over its continuations to its first record */
    [[nodiscard]] Event previous_event() const
    {
        Event event = previous();
        while (event.is_continuation())
            event = event.previous();
        return event;
    }

    friend bool operator==(const Event &first_item, const Event &second_item)
    {
        return first_item.address_ == second_item.address_;
    }
    /* events of one list compare by their place in it */
    friend auto operator<=>(const Event &first_item, const Event &second_item)
    {
        return std::compare_three_way()(first_item.address_, second_item.address_);
    }

private:
    unsigned char *address_;
};

/* The 0x2C-byte header of an object (a view). */
class ObjectHeader {
public:
    explicit ObjectHeader(unsigned char *address) : address_(address) { }

    [[nodiscard]] unsigned char *address() const { return address_; }
    [[nodiscard]] std::span<unsigned char, object_header_size> bytes() const
    {
        return std::span<unsigned char, object_header_size>(address_, object_header_size);
    }
    [[nodiscard]] unsigned char &byte(std::size_t index) const { return bytes()[index]; }

    [[nodiscard]] bool muted() const { return (byte(0) & 1) != 0; }
    [[nodiscard]] bool channel_filter() const { return (byte(0) & 2) != 0; }      /* only the track's channel plays */
    [[nodiscard]] bool filters(unsigned bit) const { return (byte(1) & bit) != 0; }
    [[nodiscard]] unsigned char port_channel() const { return byte(3); }          /* port bits 5-7, channel bits 0-4 */
    [[nodiscard]] int track_channel() const { return byte(3) & 0x1F; }            /* 0 = the event's own */
    [[nodiscard]] unsigned port_index() const { return (static_cast<unsigned>(byte(3)) >> 1) & 0x70U; }   /* port * 16 */
    [[nodiscard]] int transpose() const { return static_cast<signed char>(byte(5)); }
    [[nodiscard]] unsigned char transpose_byte() const { return byte(5); }
    [[nodiscard]] int velocity() const { return static_cast<signed char>(byte(6)); }
    [[nodiscard]] int compression() const { return static_cast<signed char>(byte(7)); }
    [[nodiscard]] unsigned char lowest_note() const { return byte(9); }
    [[nodiscard]] unsigned char highest_note() const { return byte(10); }
    [[nodiscard]] int delay() const { return static_cast<std::int16_t>(be_read16(&byte(0x10))); }
    [[nodiscard]] unsigned loop() const { return be_read16(&byte(0x12)); }
    [[nodiscard]] unsigned ghost_of() const { return be_read16(&byte(0x14)); }
    /* a byte of the object at an offset from its start (header or body) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): an offset inside the object
    [[nodiscard]] unsigned char *data(std::size_t offset) const { return address_ + offset; }
    /* the first event (behind the header) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the events follow the header
    [[nodiscard]] Event events() const { return Event(address_ + object_header_size); }

    friend bool operator==(const ObjectHeader &first_item, const ObjectHeader &second_item)
    {
        return first_item.address_ == second_item.address_;
    }

private:
    unsigned char *address_;
};

/* filter bits of ObjectHeader::filters (header byte 1) */
inline constexpr unsigned filter_notes = 0x02;
inline constexpr unsigned filter_poly_pressure = 0x04;
inline constexpr unsigned filter_controllers = 0x08;
inline constexpr unsigned filter_programs = 0x10;
inline constexpr unsigned filter_pressure = 0x20;
inline constexpr unsigned filter_bend = 0x40;
inline constexpr unsigned filter_sysex = 0x80;

/* the song header (start of song memory); nullptr before the program set it up */
inline unsigned char *base() { return static_cast<unsigned char *>(static_cast<void *>(loader_variables()->song_base)); }

/* a byte of the song at an offset from its start */
// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): an offset inside song memory
inline unsigned char *at(std::size_t offset) { return base() + offset; }

/* object `number` through the object table */
inline ObjectHeader object(unsigned number)
{
    return ObjectHeader(at(be_read32(at(object_table_offset + std::size_t{4} * number))));
}

}  // namespace song

#endif
