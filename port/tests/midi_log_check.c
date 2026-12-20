/* Force a slow log sink without a MIDI device, a slow disk or a load generator.
   Until the test starts its reader, a 4 KiB pipe cannot hold this SysEx. */
#include "midi_log.h"

#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <process.h>

enum { pipe_bytes = 4096, message_size = 65536, pulse_count = 1024, deadline_ms = 5000 };

struct capture {
    HANDLE source;
    size_t length;
    char text[4 * message_size];
};

static unsigned __stdcall drain(void *context)
{
    struct capture *capture = context;
    DWORD count = 0;
    while (ReadFile(capture->source, capture->text + capture->length, pipe_bytes, &count, NULL)) {
        capture->length += count;
        if (!count || capture->length + pipe_bytes > sizeof capture->text)
            return 1;
    }
    return GetLastError() == ERROR_BROKEN_PIPE ? 0 : 1;
}

static int wait_for_writer(HANDLE pipe)
{
    ULONGLONG start = GetTickCount64();
    do {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, NULL, 0, NULL, &available, NULL))
            return 0;
        if (available)
            return 1;
        Sleep(1);
    } while (GetTickCount64() - start < deadline_ms);
    return 0;
}

static int check_trace(const char *text)
{
    /* The log owns a copy, including the end of the large message. */
    const char prefix[] = "      0 out B F0";
    if (strncmp(text, prefix, sizeof prefix - 1))
        return 0;
    text += sizeof prefix - 1;
    for (unsigned index = 1; index < message_size - 1; ++index) {
        if (strncmp(text, " 41", 3))
            return 0;
        text += 3;
    }
    const char tail[] = " F7\nin C 90 40 7F\n";
    if (strncmp(text, tail, sizeof tail - 1))
        return 0;
    text += sizeof tail - 1;
    unsigned long previous = 0;
    for (unsigned index = 0; index < pulse_count; ++index) {
        char *end = NULL;
        unsigned long time = strtoul(text, &end, 10);
        if (time < previous || end != text + 7 || strncmp(end, " out A F8\n", 10))
            return 0;
        previous = time;
        text = end + 10;
    }
    return !*text;
}

static HANDLE start_capture(bool timed)
{
    HANDLE read_end = NULL;
    HANDLE write_end = NULL;
    if (!CreatePipe(&read_end, &write_end, NULL, pipe_bytes))
        return NULL;
    int descriptor = _open_osfhandle((intptr_t)write_end, _O_BINARY | _O_WRONLY);
    if (descriptor < 0) {
        CloseHandle(write_end);
    } else {
        FILE *stream = _fdopen(descriptor, "wb");
        if (stream && midi_log_attach(stream, timed))
            return read_end;
        if (stream)
            fclose(stream);
        else
            _close(descriptor);
    }
    CloseHandle(read_end);
    return NULL;
}

static int check_interleaved_input(void)
{
    /* A clock can arrive between any two bytes. Preserve stream order and
       the source of each fragment even when the status is on an earlier line. */
    const unsigned char clock = 0xF8;
    const unsigned char off[] = {0x80, 0x3C, 0x40};
    const char expected[] = "in A 80\nout A F8\nin A 3C 40\nout A 80 3C 40\n"
                            "in B 90 43\nin A 3C\nin B 60\nout A F8\n";
    struct capture capture = {.source = start_capture(false)};
    if (!capture.source)
        return 0;
    midi_log_input(0, 0x80);
    midi_log_output(0, &clock, 1);
    midi_log_input(0, 0x3C);
    midi_log_input(0, 0x40);
    midi_log_output(0, off, sizeof off);
    midi_log_input(1, 0x90);
    midi_log_input(1, 0x43);
    midi_log_input(0, 0x3C);
    midi_log_input(1, 0x60);
    midi_log_output(0, &clock, 1);
    midi_log_close();
    unsigned result = drain(&capture);
    CloseHandle(capture.source);
    return !result && !strcmp(capture.text, expected);
}

static int check_overflow(void)
{
    /* A record larger than either batch gives a deterministic overflow.
       The compact SysEx preview must survive, and the next pulse must not
       be recorded after a gap. The trace is short enough to fit the pipe. */
    static const unsigned char oversized[1024 * 1024] = {0xF0};
    const unsigned char sysex[] = {0xF0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0xF7};
    const unsigned char clock = 0xF8;
    const char expected[] = "out F F0 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F ... (17 bytes)\n"
                            "\nERROR: MIDI log buffer full\n";
    struct capture capture = {.source = start_capture(false)};
    if (!capture.source)
        return 0;
    midi_log_output(5, sysex, sizeof sysex);
    midi_log_output(5, oversized, sizeof oversized);
    midi_log_output(5, &clock, 1);
    bool complete = midi_log_flush();
    midi_log_close();
    unsigned result = drain(&capture);
    CloseHandle(capture.source);
    return !complete && !result && !strcmp(capture.text, expected);
}

int main(void)
{
    HANDLE read_end = start_capture(true);
    if (!read_end)
        return 1;

    unsigned char sysex[message_size];
    memset(sysex, 0x41, sizeof sysex);
    sysex[0] = 0xF0;
    sysex[message_size - 1] = 0xF7;
    midi_log_output(1, sysex, sizeof sysex);
    memset(sysex, 0, sizeof sysex);
    if (!wait_for_writer(read_end))
        return 1;

    /* With file I/O under the producer lock this would deadlock. */
    midi_log_input(2, 0x90);
    midi_log_input(2, 0x40);
    midi_log_input(2, 0x7F);
    const unsigned char clock = 0xF8;
    for (unsigned index = 0; index < pulse_count; ++index)
        midi_log_output(0, &clock, 1);

    struct capture capture = {.source = read_end};
    HANDLE reader = (HANDLE)_beginthreadex(NULL, 0, drain, &capture, 0, NULL);
    if (!reader)
        return 1;
    midi_log_close(); /* must drain both batches, even without an explicit flush */
    DWORD result = 1;
    if (WaitForSingleObject(reader, deadline_ms) != WAIT_OBJECT_0 || !GetExitCodeThread(reader, &result))
        return 1;
    CloseHandle(reader);
    CloseHandle(read_end);
    if (result || !check_trace(capture.text) || !check_overflow() || !check_interleaved_input())
        return 1;
    puts("midi_log_check: blocked writer, interleaved input, full SysEx, 1024 clocks and overflow passed");
    return 0;
}
