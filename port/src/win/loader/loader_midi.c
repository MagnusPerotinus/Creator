/* MIDI output routines of the C-Lab loader (step 44), translated from the loader's 68000 code (CREATOR.PRG;
   disassembly in Git 97c9a05:creator-work/logs/step44-midi-asm.txt and step44-send-asm.txt).

   The loader writes MIDI bytes through one entry (FUN_00041B06) that jumps to the routine of the current
   port; the jump address at 0x41B0A is patched to select a port. The six routines (0x41B0E A, 0x41B42 B,
   0x41B76 C, 0x41BE2 D, 0x41C46 E, 0x41C7A F; table 0x419D0, entries 6 and 7 are A again) put the byte into
   a 512-byte ring buffer that Timer C / Timer D interrupts empty to the ACIA (port A) and the Unitor/Export
   ports. Here the byte goes straight to midi_out_byte (midi_devices.c), so the buffers are always empty.
   The play routine calls these; the program reaches MIDI out through Midiws (bios_xbios.c). */
#include <atomic>
#include <cstdint>

#include <span>
#include "creator.h"
#include "loader_addresses.hpp"
#include "song_format.hpp"
#include "stubs.h"

void midi_out_byte(int port, unsigned char byte);   /* midi_devices.c */
void midi_set_input_routine(void (*routine)(int port, unsigned char byte));   /* midi_devices.c */
void recorder_receive(int port, unsigned char byte);   /* recorder.c */

void loader_send_byte(unsigned char byte);
void loader_select_port(int index);
void loader_send_on_port(int index, unsigned char byte);
void loader_send_all_ports(unsigned char byte);

namespace {

namespace var = loader_var;

constexpr int port_count = 6;                     /* MIDI ports A-F */
constexpr int input_port_count = 3;               /* only A-C have receive routines */
constexpr unsigned table_mask = 7;                /* port_table has 8 entries */
constexpr int channel_count = 16;
constexpr unsigned char list_end = 0xFF;          /* ends a byte list */
constexpr unsigned char first_status = 0x80;
constexpr unsigned char first_system_status = 0xF0;
constexpr unsigned char midi_active_sensing = 0xFE;
constexpr unsigned channel_nibble = 0x0F;
constexpr std::size_t stop_options_offset = 0x375;   /* song header byte: bit 3 = no active sensing */
constexpr unsigned stop_without_sensing = 0x08;
constexpr std::int16_t status_input_busy = 5;     /* status_word: a byte came while another was handled */
constexpr std::uintptr_t no_driver_routine = 0x47038;   /* the loader's "no driver" routine */

/* index into port_table of the current port (0x41B0A holds its routine's address) */
std::atomic<int> &current_port()
{
    static std::atomic<int> port{0};
    return port;
}

std::uint32_t port_address(int index)
{
    return loader_long(var::port_table + 4 * (static_cast<unsigned>(index) & table_mask));
}

int port_of(int index)                            /* entries 6 and 7 are port A again */
{
    const std::uint32_t address = port_address(index);
    for (int port = 0; port < port_count; port++) {
        if (port_address(port) == address) {
            return port;
        }
    }
    return 0;
}

/* FUN_0004897E: a byte list (0xFF ends) on all ports; channel messages get `channel` added. */
void send_list_all_ports(std::uint32_t list, int channel)
{
    for (std::uint32_t address = list;; address++) {
        unsigned char byte = loader_byte(address);
        if (byte == list_end) {
            return;
        }
        if (byte >= first_status && byte < first_system_status) {
            byte = static_cast<unsigned char>(byte + channel);
        }
        loader_send_all_ports(byte);
        loader_byte(var::running_status) = 0;
    }
}

/* ---- MIDI input (step 46) ---- */

/* The loader's receive interrupts: 0x48162 (ACIA, port A), 0x47D10 (Unitor port B), 0x47F2E (port C). Each
   first sets bit 0 of 0x4A030 (already set: status 5 and the byte is dropped) and clears it at the end.
   In between they are the recorder: they collect the message, write it as an event behind events_end at the
   song position, report notes for step input (FUN_0004814A), follow MIDI clock (0x48850) and real-time
   bytes (0x489A6) - recorder.c. */
void midi_input(int port, unsigned char byte)
{
    if (port >= input_port_count) {
        return;
    }
    if (loader_has_bits(var::clock_hold, 1)) {
        loader_word(var::status_word) = status_input_busy;
        return;
    }
    loader_set_bits(var::clock_hold, 1);
    recorder_receive(port, byte);
    loader_clear_bits(var::clock_hold, 1);
}

}  // namespace

void loader_send_byte(unsigned char byte)         /* FUN_00041B06 */
{
    midi_out_byte(port_of(current_port()), byte);
}

void loader_select_port(int index)                /* FUN_00041A38.. (one per port) */
{
    current_port() = static_cast<int>(static_cast<unsigned>(index) & table_mask);
}

void loader_send_on_port(int index, unsigned char byte)   /* FUN_00041A38/46/54/62/70/7E */
{
    loader_select_port(index);
    loader_send_byte(byte);
}

/* FUN_000419A0: a status byte; `port_channel` holds the port (bits 4-6) and the channel (bits 0-3). */
void loader_send_status(unsigned char status, unsigned char port_channel)
{
    constexpr unsigned port_field = 0x70;
    constexpr unsigned port_shift = 4;
    loader_select_port(static_cast<int>((port_channel & port_field) >> port_shift));
    loader_send_byte(static_cast<unsigned char>(status | (port_channel & channel_nibble)));
}

void loader_select_port_code(unsigned char code)  /* FUN_000419C2: code bits 2-4 = port */
{
    constexpr unsigned port_field = 0x1C;
    constexpr unsigned port_shift = 2;
    loader_select_port(static_cast<int>((code & port_field) >> port_shift));
}

/* FUN_00047C8E: the port of an event (status bits 5-7) for `track`; a port change clears running status. */
void loader_set_track_port(unsigned short port_bits, unsigned short track)
{
    constexpr unsigned port_field = 0xE0;
    constexpr unsigned port_shift = 5;
    const int index = static_cast<int>((port_bits & port_field) >> port_shift);
    if (port_address(index) != port_address(current_port())) {
        current_port() = index;
        loader_byte(var::running_status) = 0;
    }
    loader_long(var::track_ports + std::uint32_t{4} * track) = port_address(index);
}

void loader_send_control(unsigned char byte)      /* FUN_00047CC2: to the control port, if one is set */
{
    if (loader_word(var::control_port_on) == 0) {
        return;
    }
    loader_select_port_code(loader_byte(var::click_velocity));   /* (0x4A07C: the control port's code) */
    loader_byte(var::running_status) = 0;         /* FUN_00047CD8 */
    loader_send_byte(byte);
}

void loader_send_port_a_now(unsigned char byte)   /* FUN_00047CE8 / FUN_00047CFA: ACIA, interrupts off */
{
    midi_out_byte(0, byte);
}

void loader_send_all_ports(unsigned char byte)    /* FUN_00041A8A: the byte on ports A-F, port kept */
{
    const int kept = current_port();
    for (int port = 0; port < port_count; port++) {
        loader_send_on_port(port, byte);
    }
    current_port() = kept;
}

/* FUN_00048966: a list on 16 channels (FUN_0004891E 0x48D2D omni off + poly, FUN_00048924 0x48D34 omni on,
   FUN_0004892A 0x48D38 volume 127); the loader waits a little between the channels */
void midi_send_list(uint32_t list)
{
    for (int channel = 0; channel < channel_count; channel++) {
        send_list_all_ports(list, channel);
    }
}

void midi_send_list_at(const unsigned char *list) /* FUN_0004897E with channel 0, a list anywhere */
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): a 0xFF-ended byte list the program set up
    for (; list != nullptr && *list != list_end; list++) {
        loader_send_all_ports(*list);
        loader_byte(var::running_status) = 0;
    }
}

void midi_all_notes_off()                         /* FUN_00048952: controller 123 on 16 channels */
{
    midi_send_list(var::notes_off_table);
}

void midi_reset_channels()                        /* FUN_00048930: controllers, bend, pressure, notes off */
{
    midi_send_list(var::reset_table);             /* (FUN_00048966 waits a little between channels) */
    if ((*song::at(stop_options_offset) & stop_without_sensing) == 0) {
        loader_send_all_ports(midi_active_sensing);
    }
    loader_byte(var::running_status) = 0;
}

void loader_wait_port_a_sent()                    /* FUN_000421C6: waits for port A's buffer - always empty */
{
}

long svc_0F()                                     /* 0x464B4: start the real-time system */
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): a 68000 address the program reads
    loader_variables()->midi_out_routine = reinterpret_cast<void *>(no_driver_routine);   /* LOADER_VARS 0x80 */
    /* 0x414D4 initializes 64 flags/value pairs before MIDI input starts. */
    constexpr unsigned control_count = 64;
    constexpr unsigned short initial_flags = 0x300;
    if (auto *table = static_cast<unsigned char *>(static_cast<void *>(loader_variables()->midi_filter_table))) {
        const std::span entries{table, 2 * (control_count + 1)};
        for (unsigned number = 1; number <= control_count; ++number)
            be_write16(entries.subspan(2 * number).data(), initial_flags);
    }
    midi_set_input_routine(midi_input);           /* Kbdvbase.midivec and the Unitor interrupts */
    stub_once("svc_0F: VBL routine, Timer C, mouse vector and trap #2/#13/#14 hooks (steps 45-48)");
    return 0;
}

/* svc 0x36 (0x41BAA): the address of the loader's MIDI byte hook (0x41BCC, called by FUN_00041BD2 for each
   byte when a program installs a routine there); the program stores a 68000 routine address, which the port
   never calls - the port's output does not go through that hook. */
long svc_36()
{
    return st_number<long>(loader_address(var::midi_byte_hook));
}

/* svc 0x2E (0x48F8E): a message to the score task. NOTATOR.FTN (step 58) is a 68000 program (C compiled,
   56 KB, clefs and note drawing) that the program runs with Pexec 0 at start-up: it puts its registers into the
   task block at 0x4AAFA (svc 0x2D), its message routine into 0x4AAFA + 0x40 and its data pointers into
   + 0x44..0x8C, notes the end of its memory in + 0x90 (the program keeps its Mallocs above it), and ends with
   Pterm, leaving its code in memory. svc 0x2E puts the message (the edit window's message numbers, which
   notify_editors also sends to the other editors; 0x13 then 1 at start-up, 0x0E after events moved) into
   + 0x72, loads the task's registers and calls + 0x40. Without the task (+ 0x40 is still 0x10) the loader
   only flips 16 pixels at (0x4AE80 = Physbase) + 0xC. The port does not run 68000 code, so the score part of
   the edit window stays empty; the message is kept. */
long svc_2E(short task)
{
    loader_word(var::score_task_message) = task;
    return 0;
}

/* svc 0x35 (0x49024): hook of an external driver. The loader calls the routine in LOADER_VARS 0x80 (0x47038
   by default: no driver, nothing happens) with the program's command (1-7, from driver_command; 2 = delay
   settings 150/800, 1000/1) and keeps the Timer A vector in 0x4A248. The driver is PAR.TAB (step 58): a
   resident 68000 program (Pexec 3 + 4, Ptermres) that asks svc 0x0E for LOADER_VARS, puts its command
   dispatcher into LOADER_VARS 0x80 and its end into LOADER_VARS 0x38, and drives the hardware directly: the
   sound chip's I/O ports (printer port data and strobe), the blitter and the cartridge port 0xFA8020-0xFA803B
   (C-Lab's Export/Unitor interfaces). The port has none of that hardware (MIDI ports go through
   midi_devices.c), so the default "no driver" routine stays. */
long svc_35(short /*command*/, short /*value*/, short /*extra*/)
{
    return 0;
}
