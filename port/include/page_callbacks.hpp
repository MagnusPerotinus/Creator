/* Function types for the code pointers Creator keeps in ST memory: the page and
   field hooks (hook_138170.. in globals.h), the arrange row callback, and the
   loader's svc 0x33 entries (see loader_entries.hpp). The cells hold be<T *>. */
#pragma once

/* Pure C passes these arguments in registers before using the stack. Each
   hook has a fixed signature in the port, even when stored as four ST bytes. */
typedef void field_change_hook(long value, short field, void *descriptor, void *data, long context);
typedef short frame_hook(int count, int challenge);
typedef void field_value_hook(long value);
typedef short page_update_hook(void);
typedef short page_click_hook(short item);
typedef void page_layout_hook(void);
typedef void arrange_row_hook(short column, short row, short width, void *entry,
                              short last_row, short length, short start);
typedef long cursor_entry(void);
typedef long task_entry(short message);
typedef long position_entry(long position);
typedef long transform_entry(const void *settings);
