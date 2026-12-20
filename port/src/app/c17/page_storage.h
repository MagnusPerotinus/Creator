/* Layout shared by the editor's page backup and nested GEM dialogs. */
#ifndef CREATOR_PAGE_STORAGE_H
#define CREATOR_PAGE_STORAGE_H

enum {
    /* Screen bytes above the page area (19 lines of 80 bytes, the menu bar); screen copies skip them. */
    menu_bytes = 0x5f0,
    menu_longs = menu_bytes / 4,
    page_state_bytes = 76   /* block copied by copy_page_state (0x1007E8) */
};

#endif
