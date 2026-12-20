/* Menu lists in the ST image contain big-endian GEM item numbers. */
#include "editor_session.h"

/* 0x12FC0A object_set_disabled */
void object_set_disabled(short item, void *tree)
{
    object_set_state_bits(item, disabled_bit, tree);
}

/* 0x12FC12 object_clear_disabled */
void object_clear_disabled(short item, void *tree)
{
    object_clear_state_bits(item, disabled_bit, tree);
}

static void change_items(void *tree, const unsigned char *items, void (*change)(short, void *))
{
    for (; be_read16(items) != UINT16_MAX; items += 2)
        change((short)be_read16(items), tree);
}

/* 0x12FC1A object_list_set_disabled */
void object_list_set_disabled(void *tree, void *items)
{
    change_items(tree, items, object_set_disabled);
}

/* 0x12FC4C object_list_clear_disabled */
void object_list_clear_disabled(void *tree, void *items)
{
    change_items(tree, items, object_clear_disabled);
}
