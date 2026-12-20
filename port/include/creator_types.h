/* Data types of the Creator main program, generated from Ghidra (/Creator) by ExportTypes.java.
   Do not edit: change the types in Ghidra (CreateTypes.java) and run the script again. */
#ifndef CREATOR_TYPES_H
#define CREATOR_TYPES_H

typedef long loader_entry(ANY_ARGS);   /* loader routine called directly; arguments not yet known */
typedef short hook_fn(ANY_ARGS);   /* callback slot; the stored functions take register arguments */

#pragma pack(push, 2)   /* 68000 layout: 2-byte alignment */

typedef struct EVENT EVENT, *PEVENT;

struct EVENT {
    /* C-Lab event, 6 bytes. head: bit31 = extension/marker flag, bits 0-19 = position (0xFFFFF = end of object,
       0x7FFFFFFF ends a list), status/channel and note in bits 20-30; data: velocity and further fields packed in
       bits (see svc_1B) */
    be<ulong> head; /* position (bits 0-19) + status/channel/note bits */
    be<ushort> data; /* velocity / extra bits */
};

typedef struct LOADER_VARS LOADER_VARS, *PLOADER_VARS;

struct LOADER_VARS {
    /* variable block of the loader at 0x4A154, address returned by trap #8 service 0x0E; field 0x00 = song memory
       base, field 0x2C = pointer to the hidden dongle routine */
    be<void *> song_base; /* song memory base (loader 0x4A154) */
    be<void *> mem_limit; /* limit of the event area (insert/delete check, 0x4A158) */
    be<void *> mem_end; /* end of song memory (0x4A15C) */
    be<ulong> fld_0C;
    be<ulong> song_position; /* current song position, set by service 0x27 (0x4A164) */
    be<void *> note_table; /* note-tracking table; protection sabotage points it into code (0x4A168) */
    be<ulong> fld_18;
    be<ulong> event_position; /* position of the decoded event (0x4A170) */
    be<void *> event_cursor; /* event cursor (0x4A174) */
    be<ulong> fld_24;
    be<ulong> fld_28;
    be<void *> dongle_routine; /* pointer to dongle_query in the loader (0x4A180) */
    be<ulong> fld_30;
    be<ulong> fld_34;
    be<ulong> fld_38;
    be<ulong> fld_3C;
    be<ulong> fld_40;
    be<ulong> fld_44;
    be<ulong> fld_48;
    be<ulong> fld_4C;
    be<ulong> fld_50;
    be<ulong> fld_54;
    be<ulong> fld_58;
    be<ulong> fld_5C;
    be<ulong> fld_60;
    be<ulong> fld_64;
    be<ulong> fld_68;
    be<ulong> fld_6C;
    be<ulong> fld_70;
    be<ulong> fld_74;
    be<ulong> fld_78;
    be<void *> midi_filter_table; /* 64-entry bit table, service 0x38 (0x4A1D0) */
    be<void *> midi_out_routine; /* output routine called by service 0x35 (0x4A1D4) */
    be<ulong> fld_84;
    be<ulong> fld_88;
    be<void *> events_end; /* end of the event lists (0x4A1E0) */
    be<ulong> fld_90;
    be<ulong> fld_94;
    be<ulong> fld_98;
    be<ulong> fld_9C;
    be<ulong> fld_A0;
    be<ulong> fld_A4;
    be<ulong> fld_A8;
    be<ulong> fld_AC;
    be<ulong> fld_B0;
    be<ulong> fld_B4;
    be<ulong> fld_B8;
    be<ulong> fld_BC;
    be<ulong> fld_C0;
    be<ulong> fld_C4;
    be<ulong> fld_C8;
    be<ulong> fld_CC;
    be<ulong> fld_D0;
    be<ulong> fld_D4;
    be<ulong> fld_D8;
    be<ulong> fld_DC;
    be<ulong> fld_E0;
    be<ulong> fld_E4;
    be<ulong> fld_E8;
    be<ulong> fld_EC;
    be<ulong> fld_F0;
    be<ulong> fld_F4;
    be<ulong> fld_F8;
    be<ulong> fld_FC;
    be<ulong> fld_100;
    be<ulong> fld_104;
    be<ulong> fld_108;
    be<ulong> fld_10C;
    be<ulong> fld_110;
    be<ulong> fld_114;
    be<ulong> fld_118;
    be<ulong> fld_11C;
    be<ulong> fld_120;
    be<ulong> fld_124;
    be<ulong> fld_128;
    be<ulong> fld_12C;
    be<ulong> fld_130;
    be<ulong> fld_134;
    be<ulong> fld_138;
    be<ulong> fld_13C;
    be<ulong> fld_140;
    be<ulong> fld_144;
    be<ulong> fld_148;
    be<ulong> fld_14C;
};

typedef struct MFDB MFDB, *PMFDB;

struct MFDB { /* VDI memory form definition block (20 bytes) */
    be<void *> fd_addr;
    be<short> fd_w;
    be<short> fd_h;
    be<short> fd_wdwidth;
    be<short> fd_stand;
    be<short> fd_nplanes;
    be<short> fd_r1;
    be<short> fd_r2;
    be<short> fd_r3;
};

typedef struct OBJECT OBJECT, *POBJECT;

struct OBJECT { /* GEM object tree entry (24 bytes) */
    be<short> ob_next;
    be<short> ob_head;
    be<short> ob_tail;
    be<ushort> ob_type;
    be<ushort> ob_flags;
    be<ushort> ob_state;
    be<void *> ob_spec; /* string, TEDINFO, BITBLK or box colour, depending on ob_type */
    be<short> ob_x;
    be<short> ob_y;
    be<short> ob_width;
    be<short> ob_height;
};

typedef struct TEDINFO TEDINFO, *PTEDINFO;

struct TEDINFO { /* GEM formatted text (28 bytes) */
    be<char *> te_ptext;
    be<char *> te_ptmplt;
    be<char *> te_pvalid;
    be<short> te_font;
    be<short> te_fontid;
    be<short> te_just;
    be<short> te_color;
    be<short> te_fontsize;
    be<short> te_thickness;
    be<short> te_txtlen;
    be<short> te_tmplen;
};


#pragma pack(pop)

_Static_assert(sizeof(EVENT) == 6, "EVENT size");
_Static_assert(sizeof(LOADER_VARS) == 336, "LOADER_VARS size");
_Static_assert(sizeof(MFDB) == 20, "MFDB size");
_Static_assert(sizeof(OBJECT) == 24, "OBJECT size");
_Static_assert(sizeof(TEDINFO) == 28, "TEDINFO size");

#endif
