// Four possible pixel values in a monochrome Windows cursor.
// Dot is transparent, o is white, # is black and x inverts the screen.
consteval Form pointer_form(int x, int y, const char (&grid)[side * side + 1])
{
    Form result{x, y};
    for (int i = 0; i < side * side; ++i) {
        const auto bit = 0x8000u >> (i % side);
        if (grid[i] == '#' || grid[i] == 'o')
            result.mask[i / side] |= bit;
        if (grid[i] == '#' || grid[i] == 'x')
            result.data[i / side] |= bit;
    }
    return result;
}

constexpr std::array<Form, form_count> pointers{{
    pointer_form(0, 0, // Arrow
        "oo.............."
        "o#o............."
        "o##o............"
        "o###o..........."
        "o####o.........."
        "o#####o........."
        "o######o........"
        "o#######o......."
        "o########o......"
        "o#####ooooo....."
        "o##o##o........."
        "o#o.o##o........"
        "oo..o##o........"
        "o....o##o......."
        ".....o##o......."
        "......ooo......."),
    pointer_form(7, 7, // Text
        ".o####o..o####o."
        ".oooo##oo##oooo."
        ".....o####o....."
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        "......o##o......"
        ".....o####o....."
        ".oooo##oo##oooo."
        ".o####o..o####o."),
    pointer_form(8, 8, // Busy
        "...o#o...oooooo."
        "...o#o..oo####oo"
        "...ooo..o##ooo#o"
        "ooo.o##o##oooo#o"
        "##ooo##o#oooo#oo"
        "ooo##oo##ooo#o#o"
        "..o##o##o#o#o#o."
        "..ooo##o###ooo.."
        ".oo###o#o#o##oo."
        "oo##oo########o."
        "o##oooo#o##ooooo"
        "o#oooo#o##o####o"
        "o#ooo#oo##o##ooo"
        "o#oo#o#oo#o#o##o"
        "oo##o#o.ooo#o#oo"
        ".ooooo....ooooo."),
    pointer_form(0, 0, // Point
        "..##............"
        ".#oo##.........."
        ".##ooo#........."
        "...##oo##......."
        "....##ooo#......"
        "..##oo#o#####..."
        "..#o#oo#ooooo#.."
        ".##oo##ooo#oo#.."
        "#oo#oo####oooo#."
        "##oo####o#oooo#."
        ".#####ooo#oooo##"
        "..#ooooooo#oooo#"
        "...#ooooooooooo#"
        "....##ooo#ooooo#"
        "......###ooooooo"
        "........##oooooo"),
    pointer_form(8, 8, // Hand
        "......##........"
        "...###oo#.##...."
        "..#oo#ooo#oo#..."
        "..#ooo#ooo#oo#.."
        ".###ooo#ooo#oo#."
        "#oo##ooo#ooooo#."
        "#oooo#oooooooo#."
        ".#oooo#oooooooo#"
        ".###ooooooooooo#"
        "#oo##oooooooooo#"
        "#oooo#ooooooooo#"
        ".#oooooooooooooo"
        "..##oooooooooooo"
        "....###ooooooooo"
        ".......###oooooo"
        "..........##oooo"),
    pointer_form(7, 7, // Thin cross
        "......ooo......."
        "......o#o......."
        "......o#o......."
        "......o#o......."
        "......oxo......."
        "......oxo......."
        "oooooooxooooooo."
        "o###xxxxxxx###o."
        "oooooooxooooooo."
        "......oxo......."
        "......oxo......."
        "......o#o......."
        "......o#o......."
        "......o#o......."
        "......ooo......."
        "................"),
    pointer_form(7, 7, // Thick cross
        ".....ooooo......"
        ".....o###o......"
        ".....o###o......"
        ".....o###o......"
        ".....o###o......"
        "oooooo###oooooo."
        "o#############o."
        "o#############o."
        "o#############o."
        "oooooo###oooooo."
        ".....o###o......"
        ".....o###o......"
        ".....o###o......"
        ".....o###o......"
        ".....ooooo......"
        "................"),
    pointer_form(7, 7, // Outline cross
        ".....ooooo......"
        ".....o###o......"
        ".....o#.#o......"
        ".....o#.#o......"
        ".....o#.#o......"
        "oooooo#.#oooooo."
        "o######.######o."
        "o#...........#o."
        "o######.######o."
        "oooooo#.#oooooo."
        ".....o#.#o......"
        ".....o#.#o......"
        ".....o#.#o......"
        ".....o###o......"
        ".....ooooo......"
        "................"),
}};
