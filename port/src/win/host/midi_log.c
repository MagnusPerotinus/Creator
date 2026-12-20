/* Keep disk writes out of Timer A. A producer copies the message and
   timestamp into one batch while the writer formats the previous batch.
   Both input and output take the same short lock to preserve their order. */
#include "midi_log.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <mmsystem.h>
#include <process.h>

/* batch_capacity: bytes per buffer (records and payloads); once one fills up, logging stops (overflow).
   preview_bytes: an untimed log shows only this many bytes of a longer message.
   batch_ms: how long the writer waits to collect a burst before writing it. */
enum { batch_capacity = 1024 * 1024, preview_bytes = 16, batch_ms = 20, first_status = 0x80 };

struct record {
    DWORD time;
    unsigned length;
    int port;
    bool input;
};

struct batch {
    size_t used;
    unsigned char data[batch_capacity];
};

struct writer {
    FILE *file;
    HANDLE thread;
    struct batch buffers[2];
    struct batch *pending;
    uint64_t queued;
    uint64_t written;
    bool stopping;
    bool flush_requested;
    bool overflow;
    bool write_error;

    /* Only the file thread reads or changes the formatting state. */
    bool timed;
    bool input_open;
    int input_port;
    bool started;
    DWORD first_time;
};

/* The stream is optional and opened once before any device is used.
   The lock and conditions outlive the stream, including at quick exit. */
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static SRWLOCK gate = SRWLOCK_INIT;
static CONDITION_VARIABLE ready = CONDITION_VARIABLE_INIT;
static CONDITION_VARIABLE drained = CONDITION_VARIABLE_INIT;
static struct writer *active;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

static void write_record(struct writer *log, const struct record *item, const unsigned char *bytes)
{
    FILE *file = log->file;
    int letter = 'A' + item->port;
    if (item->input) {
        /* Output (including a clock) or another port can interrupt a
           message. Label its continuation without inventing a status. */
        if (!log->input_open || log->input_port != item->port || *bytes >= first_status) {
            fprintf(file, "%sin %c", log->input_open ? "\n" : "", letter);
            log->input_open = true;
            log->input_port = item->port;
        }
        fprintf(file, " %02X", (unsigned)*bytes);
        return;
    }
    if (log->input_open) {
        fputc('\n', file);
        log->input_open = false;
    }
    if (log->timed) {
        if (!log->started) {
            log->first_time = item->time;
            log->started = true;
        }
        fprintf(file, "%7lu ", item->time - log->first_time);
    }
    fprintf(file, "out %c", letter);
    unsigned shown = log->timed || item->length <= preview_bytes ? item->length : preview_bytes;
    for (unsigned index = 0; index < shown; ++index)
        fprintf(file, " %02X", (unsigned)bytes[index]);
    if (shown < item->length)
        fprintf(file, " ... (%u bytes)", item->length);
    fputc('\n', file);
}

static bool write_batch(struct writer *log, const struct batch *batch)
{
    size_t position = 0;
    while (position < batch->used) {
        struct record item;
        /* A variable-length MIDI payload can leave the next header unaligned. */
        memcpy(&item, batch->data + position, sizeof item);
        position += sizeof item;
        write_record(log, &item, batch->data + position);
        position += item.length;
    }
    return fflush(log->file) == 0 && !ferror(log->file);
}

/* The file thread: swaps the pending batch with the spare one under the lock, then writes it without the lock. */
static unsigned __stdcall write_messages(void *context)
{
    struct writer *log = context;
    struct batch *spare = &log->buffers[1];
    AcquireSRWLockExclusive(&gate);
    for (;;) {
        while (!log->pending->used && !log->stopping)
            SleepConditionVariableSRW(&ready, &gate, INFINITE, 0);
        if (!log->pending->used)
            break;

        /* Coalesce a short burst. A test barrier or shutdown wakes us early. */
        if (!log->stopping && !log->flush_requested)
            SleepConditionVariableSRW(&ready, &gate, batch_ms, 0);
        log->flush_requested = false;
        struct batch *batch = log->pending;
        log->pending = spare;
        uint64_t through = log->queued;
        ReleaseSRWLockExclusive(&gate);
        bool success = write_batch(log, batch);
        batch->used = 0;
        spare = batch;
        AcquireSRWLockExclusive(&gate);
        log->written = through;
        log->write_error |= !success;
        WakeAllConditionVariable(&drained);
        if (!success)
            break;
    }
    ReleaseSRWLockExclusive(&gate);
    return 0;
}

bool midi_log_open(const char *path, bool timed)
{
    if (!path || !*path)
        return false;
    FILE *file = fopen(path, "w");
    if (!file)
        return false;
    if (midi_log_attach(file, timed))
        return true;
    fclose(file);
    return false;
}

bool midi_log_attach(FILE *stream, bool timed)
{
    if (!stream)
        return false;
    struct writer *log = calloc(1, sizeof *log);
    if (!log)
        return false;
    log->file = stream;
    log->pending = &log->buffers[0];
    log->timed = timed;
    AcquireSRWLockExclusive(&gate);
    if (!active)
        log->thread = (HANDLE)_beginthreadex(NULL, 0, write_messages, log, 0, NULL);
    if (log->thread)
        active = log;
    bool started = log->thread != NULL;
    ReleaseSRWLockExclusive(&gate);
    if (!started)
        free(log);
    return started;
}

static void enqueue(int port, const unsigned char *bytes, size_t length, bool input)
{
    AcquireSRWLockExclusive(&gate);
    struct writer *log = active;
    if (log && !log->overflow && !log->write_error) {
        struct batch *batch = log->pending;
        size_t space = sizeof batch->data - batch->used;
        if (space < sizeof(struct record) || length > space - sizeof(struct record)) {
            /* Preserve a valid prefix. Never wait for disk space on the clock thread. */
            log->overflow = true;
        } else {
            struct record item = {timeGetTime(), (unsigned)length, port, input};
            bool first = !batch->used;
            memcpy(batch->data + batch->used, &item, sizeof item);
            batch->used += sizeof item;
            memcpy(batch->data + batch->used, bytes, length);
            batch->used += length;
            ++log->queued;
            if (first)
                WakeConditionVariable(&ready);
        }
    }
    ReleaseSRWLockExclusive(&gate);
}

void midi_log_output(int port, const unsigned char *data, size_t length)
{
    if (length)
        enqueue(port, data, length, false);
}

void midi_log_input(int port, unsigned char byte)
{
    enqueue(port, &byte, 1, true);
}

bool midi_log_flush(void)
{
    AcquireSRWLockExclusive(&gate);
    struct writer *log = active;
    uint64_t target = log ? log->queued : 0;
    if (log && log->pending->used) {
        log->flush_requested = true;
        WakeConditionVariable(&ready);
    }
    while (log && log == active && !log->write_error && log->written < target)
        SleepConditionVariableSRW(&drained, &gate, INFINITE, 0);
    bool success = log && log == active && !log->overflow && !log->write_error;
    ReleaseSRWLockExclusive(&gate);
    return success;
}

void midi_log_close(void)
{
    AcquireSRWLockExclusive(&gate);
    struct writer *log = active;
    if (log) {
        active = NULL;
        log->stopping = true;
        WakeConditionVariable(&ready);
        WakeAllConditionVariable(&drained);
    }
    ReleaseSRWLockExclusive(&gate);
    if (!log)
        return;

    WaitForSingleObject(log->thread, INFINITE);
    CloseHandle(log->thread);
    if (log->overflow)
        fputs("\nERROR: MIDI log buffer full\n", log->file);
    if (fclose(log->file) || log->overflow || log->write_error)
        fputs("Creator MIDI log incomplete\n", stderr);
    free(log);
}
