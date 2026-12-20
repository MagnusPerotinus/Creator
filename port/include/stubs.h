/* The port's layer for everything outside the Creator main program (TOS, GEM, the C-Lab loader): shared pieces.
   Logging is in log.hpp, the loader's memory in loader_memory.hpp. */
#ifndef STUBS_H
#define STUBS_H

#include <string>

#include "loader_memory.hpp"
#include "log.hpp"

void stub_first_call(const char *name);       /* stub_log.c: as stub_once (for C-style callers) */

/* Folder that stands for the Atari disk root (CREATOR_DATA, else the current folder). */
const char *stub_data_folder();
const char *setting(const char *name);        /* settings.c: CREATOR_<NAME> or creator.ini [settings] */
const char *settings_file();                  /* settings.c: %APPDATA%\CreatorPort\creator.ini */
bool settings_hidden_run();                   /* settings.c: CREATOR_HIDDEN=1 */
bool settings_write(const char *name, const char *value);   /* settings.c: [settings] entry (not in hidden runs) */

/* midi_devices.c: the Windows devices of the MIDI ports A-F (0-5) */
void midi_use_devices(const char *out_list, const char *in_list);   /* "name,-,2": applied at once */
int midi_port_device(bool input, int port);   /* device number, -1 none (or a device that is not there) */
std::string midi_port_item(bool input, int port);   /* the port's entry in the list: a name, a number or "-" */

#endif
