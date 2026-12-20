/* One optional diagnostic stream for Creator's six MIDI ports. */
#ifndef CREATOR_MIDI_LOG_H
#define CREATOR_MIDI_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

bool midi_log_open(const char *path, bool timed);
/* On success the writer owns the stream through midi_log_close. */
bool midi_log_attach(FILE *stream, bool timed);
void midi_log_output(int port, const unsigned char *data, size_t length);
void midi_log_input(int port, unsigned char byte);

/* Only tests and shutdown may wait for file I/O. */
bool midi_log_flush(void);
void midi_log_close(void);

#ifdef __cplusplus
}
#endif
#endif
