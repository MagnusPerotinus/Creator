/* Operation bits in the original dialog frame command word. */
#ifndef CREATOR_DIALOG_FRAME_H
#define CREATOR_DIALOG_FRAME_H

#include "editor_session.h"

enum frame_operation {
    frame_start = 1, frame_grow = 2, frame_draw = 4, frame_shrink = 8,
    frame_finish = 16, frame_center = 32, frame_subtree = 64, frame_restore = 128
};

#endif
