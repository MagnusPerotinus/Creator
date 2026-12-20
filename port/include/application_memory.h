/* Shared storage sizes for ISO C17 and the Windows host. */
#ifndef CREATOR_APPLICATION_MEMORY_H
#define CREATOR_APPLICATION_MEMORY_H

#define ATARI_BASE      0x100000u
#define ATARI_MEM_SIZE  0x3BDF4u
#define ATARI_SYSVARS_SIZE 0x1000u
extern unsigned char atari_mem[ATARI_MEM_SIZE];
extern unsigned char atari_sysvars[ATARI_SYSVARS_SIZE];

#endif
