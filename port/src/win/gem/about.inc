/* Object links are relative to the tree. Coordinates are pixels at 640x400.
   next, head, tail, kind, flags, state, left, top, width, height, contents */
constexpr Widget about[] = {
    // 0. Frame
    { -1,  -1,  -1, wBox,      0x20, 0x10,   8,   0, 319, 130, box(0x00010171)},
    // 1. Logo
    { -1,   1,   1, wBox,      0x00, 0x00,   0,   0,  80,  47, box(0x00001100)},
    {  0,  -1,  -1, wImage,    0x20, 0x00,   0,   0,  80,  47, picture(0)},
    // 2. Title
    { -1,   1,   8, wBox,      0x00, 0x10,   0,   0, 346, 315, box(0x00010171)},
    {  2,  -1,  -1, wImage,    0x00, 0x00, 126,  12,  64,  13, picture(1)},
    {  8,   3,   7, wBox,      0x00, 0x00,  18,  49, 308, 127, box(0x00FE0171)},
    {  4,  -1,  -1, wImage,    0x00, 0x01,  45,  35,  32,  21, picture(2)},
    {  5,  -1,  -1, wBoxText,  0x00, 0x00,  54,  95, 187,  16, field("(c) 1986-1992 Lengeling", 3, 0, 0x1071, -1, 24)},
    {  6,  -1,  -1, wImage,    0x00, 0x01,  77,  16,  80,  47, picture(3)},
    {  7,  -1,  -1, wBoxText,  0x00, 0x00,  88,  66, 123,  23, field("MIDI SEQUENCE SYSTEM", 5, 0, 0x1071, 255, 21)},
    {  2,  -1,  -1, wImage,    0x00, 0x01, 157,  16,  96,  47, picture(4)},
    {  0,   9,  11, wBox,      0x00, 0x00,  17, 194, 310, 102, box(0x00FE0171)},
    { 10,  -1,  -1, wBoxText,  0x00, 0x00,  34,  46, 240,  18, field("SMPTE/EBU SYNCHRONIZER & MIDI EXPANDER", 5, 0, 0x1071, -1, 39)},
    { 11,  -1,  -1, wBoxText,  0x00, 0x00,  31,  71, 240,  16, field("(c) 1989-1992 Schupp/Lengeling", 3, 0, 0x1071, -1, 31)},
    {  8,  -1,  -1, wImage,    0x20, 0x00, 116,   6,  64,  24, picture(5)},
    // 3. About Creator
    { -1,   1,  11, wBox,      0x04, 0x10,   0,   0, 293, 262, box(0x00010171)},
    {  2,  -1,  -1, wIcon,     0x00, 0x01, 105,  33,  64,  17, picture(0)},
    {  3,  -1,  -1, wImage,    0x00, 0x01,  68,  65,  80,  47, picture(6)},
    {  4,  -1,  -1, wImage,    0x00, 0x01, 148,  65,  96,  47, picture(7)},
    {  5,  -1,  -1, wIcon,     0x00, 0x00,  36,  84,  32,  21, picture(1)},
    {  6,  -1,  -1, wBoxText,  0x00, 0x00,  80, 128, 123,  23, field("MIDI SEQUENCE SYSTEM", 5, 0, 0x1071, 255, 21)},
    {  7,  -1,  -1, wBoxText,  0x00, 0x00,  40, 160, 248,  16, field("(c) 1986-1992 Lengeling", 3, 0, 0x1071, -1, 24)},
    {  9,   8,   8, wBoxText,  0x00, 0x00,  43, 195, 124,  16, field("Ser.-No:           ", 3, 0, 0x0071, 255, 20)},
    {  7,  -1,  -1, wBoxText,  0x00, 0x00,  75,   0,  40,  16, field("     ", 3, 0, 0x0071, 0, 6)},
    { 10,  -1,  -1, wBoxText,  0x07, 0x00, 112, 224,  80,  18, field("    OK    ", 3, 2, 0x0071, 253, 11)},
    { 11,  -1,  -1, wImage,    0x00, 0x00, 176, 176,  96,  32, picture(8)},
    {  0,  -1,  -1, wImage,    0x20, 0x00, 216,  16,  32,  16, picture(9)},
};
