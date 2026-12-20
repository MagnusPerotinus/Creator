/* Windows entry point of the Creator port. Runs the program's main (creator_main) after the
   start-up work of the Pure C library. For test runs it logs crashes and hangs to creator-stubs.log:
   native x64 unwind data gives the instruction pointer and callers.
   CREATOR_WATCHDOG sets a time limit in seconds for hidden tests. */
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <thread>

#include "log.hpp"
#include "../win/host/tutorial.hpp"

bool settings_hidden_run();                       /* settings.c: CREATOR_HIDDEN=1 */
void startup_init_globals();
void screen_window_start();
void system_timers_start();
void port_texts_apply_to_program();       /* port_texts.c: the copyright year shown as 2026 */
short startup_call_main();

namespace {

HANDLE &main_thread()
{
    static HANDLE handle = nullptr;
    return handle;
}

using Address = std::uintptr_t;

Address address_of(const void *pointer)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): native code or stack address
    return reinterpret_cast<Address>(pointer);
}

std::optional<Address> read_address(Address address)
{
    Address value{};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): diagnostic read
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address),
                          &value, sizeof value, nullptr))
        return value;
    return std::nullopt;
}

/* Frame pointers alone do not describe the x64 ABI. Leaf functions
   without unwind records have their caller directly on the stack.
   Steps `context` to its caller; false when the chain ends or the stack does not move up. */
bool caller(CONTEXT &context)
{
    if (!context.Rip || !read_address(context.Rsp))
        return false;
    DWORD64 base{};
    auto *function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
    const auto previous = context.Rsp;
    if (function) {
        DWORD64 frame{};
        void *handler = nullptr;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler, &frame, nullptr);
    } else {
        context.Rip = read_address(context.Rsp).value_or(0);
        context.Rsp += sizeof(Address);
    }
    return context.Rip && context.Rsp > previous;
}

/* Function trace for test runs: app code built with -finstrument-functions (tools\first-run.ps1) records
   every entry and exit here; a crash report lists the last ones, which also works when the stack is
   destroyed and the return chain is empty. */
constexpr std::size_t trace_size = 32;

struct TraceEntry {
    void *function = nullptr;
    void *caller = nullptr;
    int depth = 0;                                 /* > 0 entry, < 0 exit */
};

struct Trace {
    std::array<TraceEntry, trace_size> entries{};
    unsigned next = 0;
    int depth = 0;
};

__attribute__((no_instrument_function)) Trace &trace()
{
    static Trace state;
    return state;
}

void log_trace()
{
    const Trace &trace_data = trace();
    for (unsigned index = trace_data.next > trace_size ? trace_data.next - trace_size : 0; index < trace_data.next; index++) {
        const TraceEntry &entry = trace_data.entries.at(index % trace_size);
        log_note("TRACE {} depth {}: 0x{:08X} from 0x{:08X}", entry.depth > 0 ? "enter" : "exit ", std::abs(entry.depth),
                 address_of(entry.function), address_of(entry.caller));
    }
}

void log_chain(const std::string &what, CONTEXT context)
{
    constexpr int chain_depth = 16;
    std::string line = std::format("{} at 0x{:016X}; return chain:", what, context.Rip);
    for (int depth = 0; depth < chain_depth && caller(context); ++depth)
        line += std::format(" 0x{:016X}", context.Rip);
    log_line(line);
}

LONG WINAPI on_crash(EXCEPTION_POINTERS *info)
{
    log_chain(std::format("CRASH: exception 0x{:08X}", info->ExceptionRecord->ExceptionCode), *info->ContextRecord);
    log_trace();
    ExitProcess(3);
}

/* Script command "watch offset": a hardware write watchpoint (debug register DR0, one byte) on song
   memory. Every write logs "WATCH" with the writing code's return chain (names: tools\first-run.ps1 /
   addr2line) and the program goes on. The main thread's debug registers can only be set from another
   thread while it is suspended. */
LONG WINAPI on_watch(EXCEPTION_POINTERS *info)
{
    constexpr int reports_limit = 20;
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || (info->ContextRecord->Dr6 & 1) == 0) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    static int reports = 0;
    if (reports++ < reports_limit) {
        const auto value = read_address(info->ContextRecord->Dr0);
        log_chain(std::format("WATCH write, byte now 0x{:02X},", value ? (*value & std::uint32_t{UINT8_MAX}) : 0U),
                  *info->ContextRecord);
    }
    info->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* runs on a helper thread: the main thread is suspended while its DR0 / DR7 are changed */
void set_watch(void *address)
{
    constexpr DWORD dr0_bits = 0x000F0003U;          /* L0 enable and the R/W0, LEN0 fields */
    constexpr DWORD dr0_write_one_byte = 1U | (1U << 16);   /* L0, write, 1 byte */
    SuspendThread(main_thread());
    CONTEXT context{};
    context.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    GetThreadContext(main_thread(), &context);
    context.Dr0 = address_of(address);
    context.Dr7 = (context.Dr7 & ~dr0_bits) | dr0_write_one_byte;
    SetThreadContext(main_thread(), &context);
    ResumeThread(main_thread());
}

DWORD environment_number(const char *name, DWORD otherwise)
{
    const char *text = std::getenv(name);           // NOLINT(concurrency-mt-unsafe): read at start-up
    constexpr int decimal_base = 10;
    return text != nullptr ? static_cast<DWORD>(std::strtoul(text, nullptr, decimal_base)) : otherwise;
}

void watchdog()
{
    constexpr DWORD default_seconds = 20;
    constexpr DWORD milliseconds_per_second = 1000;
    const DWORD seconds = environment_number("CREATOR_WATCHDOG", default_seconds);
    Sleep(seconds * milliseconds_per_second);
    SuspendThread(main_thread());
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    GetThreadContext(main_thread(), &context);
    log_chain(std::format("HANG: time limit of {} s reached (test run)", seconds), context);
    log_trace();
    ExitProcess(4);
}

/* CREATOR_PROFILE=ms: samples the main thread every ms milliseconds and logs, at exit, the most frequent
   return chains (address of the code and 8 callers; tools\profile-names.ps1 turns them into function names).
   Shows which loop the program sits in, for example while a mouse button is held. */
constexpr std::size_t profile_slots = 512;
constexpr std::size_t profile_depth = 9;
using Chain = std::array<Address, profile_depth>;

struct ProfileSlot {
    Chain chain{};
    unsigned count = 0;
};

struct Profile {
    std::array<ProfileSlot, profile_slots> slots{};
    unsigned total = 0;
};

Profile &profile()
{
    static Profile state;
    return state;
}

void profile_write()
{
    constexpr int chains_shown = 25;
    Profile &samples = profile();
    log_note("PROFILE {} samples", samples.total);
    for (int shown = 0; shown < chains_shown; shown++) {
        const auto best = std::max_element(samples.slots.begin(), samples.slots.end(),
                                           [](const ProfileSlot &first_item,
                                              const ProfileSlot &second_item) { return first_item.count < second_item.count; });
        if (best == samples.slots.end() || best->count == 0) {
            break;
        }
        std::string line = std::format("PROFILE {:5}:", best->count);
        for (const Address address : best->chain) {
            line += std::format(" 0x{:08X}", address);
        }
        log_line(line);
        best->count = 0;
    }
}

Chain sample_chain(CONTEXT context)
{
    Chain chain{};
    chain.front() = context.Rip;
    for (std::size_t depth = 1; depth < profile_depth && caller(context); ++depth)
        chain.at(depth) = context.Rip;
    return chain;
}

/* counts one sample in a hash table with linear probing; when the table is full the sample is only counted in total */
void record_sample(const Chain &chain)
{
    constexpr unsigned hash_factor_1 = 31;
    constexpr unsigned hash_factor_2 = 17;
    Profile &samples = profile();
    std::size_t slot = (chain.at(0) ^ chain.at(1) * hash_factor_1 ^ chain.at(2) * hash_factor_2) % profile_slots;
    for (std::size_t probe = 0; probe < profile_slots; probe++, slot = (slot + 1) % profile_slots) {
        ProfileSlot &entry = samples.slots.at(slot);
        if (entry.count == 0 || entry.chain == chain) {
            entry.chain = chain;
            entry.count++;
            break;
        }
    }
    samples.total++;
}

void profiler(DWORD period)
{
    static_cast<void>(std::atexit(profile_write));
    static_cast<void>(std::at_quick_exit(profile_write));
    for (;;) {
        Sleep(period);
        if (SuspendThread(main_thread()) == static_cast<DWORD>(-1)) {
            continue;
        }
        CONTEXT context{};
        context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(main_thread(), &context) != 0) {
            record_sample(sample_chain(context));
        }
        ResumeThread(main_thread());
    }
}

}  // namespace

extern "C" __attribute__((no_instrument_function)) void __cyg_profile_func_enter(void *function, void *caller)
{
    Trace &trace_data = trace();
    trace_data.entries.at(trace_data.next++ % trace_size) = { function, caller, ++trace_data.depth };
}

extern "C" __attribute__((no_instrument_function)) void __cyg_profile_func_exit(void *function, void *caller)
{
    Trace &trace_data = trace();
    trace_data.entries.at(trace_data.next++ % trace_size) = { function, caller, -(trace_data.depth--) };
}

constexpr UINT exit_stack_smash = 5;              /* the exit code of a run that overwrote a stack frame */

/* tools\first-run.ps1 -StackCheck builds with -fstack-protector-all: a function that overwrote its own
   stack frame ends here, before it returns, with the chain of its callers intact. */
extern "C" __attribute__((noreturn, no_instrument_function)) void __stack_chk_fail()
{
    CONTEXT context{};
    RtlCaptureContext(&context);
    log_chain("STACK SMASH: frame overwritten", context);
    ExitProcess(exit_stack_smash);
}

void startup_watch_writes(void *address)
{
    static bool handler_added = false;
    if (!handler_added) {
        AddVectoredExceptionHandler(1, on_watch);
        handler_added = true;
    }
    std::thread(set_watch, address).join();
    log_note("WATCH set on 0x{:08X}", address_of(address));
}

int main(int argc, char **argv)
{
    // Reading the guide does not initialize the sequencer or open MIDI devices.
    if (argc == 2 && std::strcmp(argv[1], "--export-tutorial") == 0)
        return tutorial_export();
    if (argc == 2 && std::strcmp(argv[1], "--tutorial") == 0) {
        return tutorial_main();
    }
    SetUnhandledExceptionFilter(on_crash);
    log_note("Creator x64 image base 0x{:016X}", address_of(GetModuleHandle(nullptr)));
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_thread(), 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    /* the watchdog is a time limit for test runs only: in a normal run with a window its 20 s default would
       end the session */
    if (settings_hidden_run() || std::getenv("CREATOR_WATCHDOG") != nullptr) {   // NOLINT(concurrency-mt-unsafe): start-up
        std::thread(watchdog).detach();
    }
    if (const DWORD period = environment_number("CREATOR_PROFILE", 0); period != 0) {
        std::thread(profiler, period).detach();
    }
    screen_window_start();                    /* screen_window.c (CREATOR_HIDDEN=1: no window) */
    startup_init_globals();
    port_texts_apply_to_program();
    system_timers_start();                    /* clock.c: _hz_200 and the VBL counters */
    const short result = startup_call_main();
    log_note("creator_main returned {}", result);
    return result;
}
