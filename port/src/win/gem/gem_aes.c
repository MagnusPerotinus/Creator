/* The small AES calls (step 13): the application's start and end, messages to other GEM programs, and the
   system font's sizes of an ST in high resolution. Resources, objects, menu bar and alerts are in
   gem_objects.c; windows, graf_* and fsel_input in gem_windows.c; evnt_multi, menus and form_do in
   gem_events.c. The signatures are those of the ST library (functions.h). */
#include "creator.h"
#include "stubs.h"

namespace {

/* the system font in ST high resolution */
constexpr short char_width = 8;
constexpr short char_height = 16;
constexpr short box_width = 10;
constexpr short box_height = 19;

}  // namespace

short appl_init()
{
    stub_once("appl_init");
    return 0;
}

/* Messages to other GEM programs (step 56): the program looks for C-Lab's sampler program "LYNEX" (draw_matrix_note_bar)
   and writes it messages; no other GEM program runs here, so it is never found. */
short appl_find(char * /*name*/)
{
    return -1;
}

short appl_write(short /*ap_id*/, short /*length*/, void * /*buf*/)
{
    return 1;                                     /* (only reached when appl_find found the program) */
}

short appl_exit()                                 /* at the end of the program: nothing to give back */
{
    return 1;
}

/* The two raw trap bindings of the library: every call in the program goes through the named bindings, which
   the port implements, so these are not used. */
short _aes_call(short /*opcode*/)
{
    return 0;
}

short _vdi_call(short /*handle*/, short /*opcode*/, be<short> * /*contrl*/)
{
    return 0;
}

short graf_handle(be<short> *wchar, be<short> *hchar, be<short> *wbox, be<short> *hbox)
{
    stub_once("graf_handle");
    *wchar = char_width;
    *hchar = char_height;
    *wbox = box_width;
    *hbox = box_height;
    return 1;                                     /* physical workstation handle */
}
