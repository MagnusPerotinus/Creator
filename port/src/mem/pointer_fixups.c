/* Publish data pointers in the host's address map before starting the application. */
#include "creator.h"
#include "pointer_slots.h"

void atari_mem_fix_pointers(void)
{
    for (const auto &entry : pointer_fixups)
        be_write32(atari_mem + entry.slot, st_address(atari_mem + entry.target));
}
