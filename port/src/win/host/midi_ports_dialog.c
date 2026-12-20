/* Desk > MIDI Ports...: the port's dialog that assigns Windows MIDI devices to the ports A-F.

   On the ST the ports were fixed sockets (A = the ST's own MIDI port, B-F = C-Lab's Export / Unitor
   interfaces). Here each port can send to one Windows output device and receive from one input device. The
   dialog lists the devices Windows has now; OK uses the choice at once (midi_devices.c, midi_use_devices)
   and saves it by name in creator.ini (midi_out / midi_in), so a device keeps its port when Windows numbers
   the devices differently. A saved device that is not plugged in is shown as "(not connected)" and kept.

   The dialog is built in memory (no resource file): a DLGTEMPLATE with a static label and two combo boxes
   per port, and OK / Cancel. It opens modal in the window's thread (screen_window.c); the program's thread
   goes on meanwhile, so a song that plays keeps playing. Tests create it hidden (midi_ports_dialog_create). */
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>
#include <mmsystem.h>

#include "stubs.h"

std::string midi_ports_dialog_list(HWND dialog, bool input);

namespace {

constexpr int port_count = 6;
constexpr int output_first_id = 100;              /* combo boxes: output of port A = 100, ... */
constexpr int input_first_id = 200;
constexpr LRESULT none_data = -1;                 /* item data: no device */
constexpr LRESULT kept_data = -2;                 /* item data: the saved device, not plugged in now */
constexpr std::string_view none_text = "(none)";
constexpr std::string_view missing_suffix = " (not connected)";

/* dialog units */
constexpr short dialog_width = 300;
constexpr short margin = 7;
constexpr short label_width = 22;
constexpr short combo_width = 128;
constexpr short output_left = margin + label_width;
constexpr short column_gap = 8;
constexpr short label_indent = 4;
constexpr short label_drop = 2;                   /* labels sit a little lower than the combo boxes */
constexpr short input_left = output_left + combo_width + column_gap;
constexpr short header_top = 7;
constexpr short first_row = 20;
constexpr short row_height = 16;
constexpr short combo_list_height = 120;          /* the opened list */
constexpr short text_height = 9;
constexpr short note_top = first_row + port_count * row_height + label_drop;
constexpr short note_height = 18;
constexpr short button_gap = 6;
constexpr short button_top = note_top + note_height + button_gap;
constexpr short button_width = 50;
constexpr short button_height = 14;
constexpr short dialog_height = button_top + button_height + margin;
constexpr short font_points = 9;

/* window classes by atom, for DLGITEMTEMPLATE */
constexpr WORD button_class = 0x0080;
constexpr WORD static_class = 0x0082;
constexpr WORD combo_class = 0x0085;

constexpr WORD word_mask = 0xFFFF;
constexpr unsigned word_bits = 16;

/* a control's place in dialog units */
struct Place {
    int left;
    int top;
    int width;
    int height;
};

/* a dialog template in memory: words, DWORD-aligned where Windows wants it */
class TemplateWriter {
public:
    void add_word(WORD value) { words_.push_back(value); }
    void add_dword(DWORD value)
    {
        add_word(static_cast<WORD>(value & word_mask));
        add_word(static_cast<WORD>(value >> word_bits));
    }
    void add_text(std::wstring_view text)
    {
        for (const wchar_t character : text) {
            add_word(static_cast<WORD>(character));
        }
        add_word(0);
    }
    void align() { if (words_.size() % 2 != 0) { add_word(0); } }

    void dialog(DWORD style, WORD items, short width, short height, std::wstring_view title)
    {
        add_dword(style);
        add_dword(0);                             /* extended style */
        add_word(items);
        add_word(0);                              /* x, y: DS_CENTER places it */
        add_word(0);
        add_word(static_cast<WORD>(width));
        add_word(static_cast<WORD>(height));
        add_word(0);                              /* no menu */
        add_word(0);                              /* the standard dialog class */
        add_text(title);
        add_word(static_cast<WORD>(font_points)); /* DS_SETFONT */
        add_text(L"MS Shell Dlg");
    }

    void item(DWORD style, Place place, WORD identifier, WORD class_atom, std::wstring_view text)
    {
        align();
        add_dword(style | WS_CHILD | WS_VISIBLE);
        add_dword(0);
        add_word(static_cast<WORD>(place.left));
        add_word(static_cast<WORD>(place.top));
        add_word(static_cast<WORD>(place.width));
        add_word(static_cast<WORD>(place.height));
        add_word(identifier);
        add_word(word_mask);                       /* a class atom follows */
        add_word(class_atom);
        add_text(text);
        add_word(0);                              /* no creation data */
    }

    [[nodiscard]] const DLGTEMPLATE *get() const
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the template is a run of WORDs
        return reinterpret_cast<const DLGTEMPLATE *>(words_.data());
    }

private:
    std::vector<WORD> words_;
};

Place box(int left, int top, int width, int height) { return Place{left, top, width, height}; }

/* the template; `writer` keeps the memory */
const DLGTEMPLATE *build_template(TemplateWriter &writer)
{
    constexpr WORD fixed_items = 6;                /* three headers, the note, OK, Cancel */
    constexpr WORD items_per_port = 3;             /* the letter and two combo boxes */
    constexpr WORD items = fixed_items + port_count * items_per_port;
    writer.dialog(DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU, items, dialog_width,
                  dialog_height, L"MIDI Ports");
    constexpr WORD no_id = word_mask;             /* (static texts) */
    writer.item(SS_LEFT, box(margin, header_top, label_width, text_height), no_id, static_class, L"Port");
    writer.item(SS_LEFT, box(output_left, header_top, combo_width, text_height), no_id, static_class, L"Windows output device");
    writer.item(SS_LEFT, box(input_left, header_top, combo_width, text_height), no_id, static_class, L"Windows input device");
    constexpr std::array<std::wstring_view, port_count> letters{L"A", L"B", L"C", L"D", L"E", L"F"};
    for (int port = 0; port < port_count; port++) {
        const int top = first_row + port * row_height;
        writer.item(SS_LEFT, box(margin + label_indent, top + label_drop, label_width - label_indent, text_height), no_id, static_class,
                    letters.at(static_cast<std::size_t>(port)));
        writer.item(CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, box(output_left, top, combo_width, combo_list_height),
                    static_cast<WORD>(output_first_id + port), combo_class, L"");
        writer.item(CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, box(input_left, top, combo_width, combo_list_height),
                    static_cast<WORD>(input_first_id + port), combo_class, L"");
    }
    writer.item(SS_LEFT, box(margin, note_top, dialog_width - 2 * margin, note_height), no_id, static_class,
                L"Port A was the Atari's MIDI socket, B-F C-Lab's Export / Unitor sockets. OK uses the devices "
                L"at once and keeps them for the next start.");
    writer.item(BS_DEFPUSHBUTTON | WS_TABSTOP,
                box(dialog_width - margin - 2 * button_width - label_indent, button_top, button_width, button_height),
                IDOK, button_class, L"OK");
    writer.item(BS_PUSHBUTTON | WS_TABSTOP, box(dialog_width - margin - button_width, button_top, button_width, button_height),
                IDCANCEL, button_class, L"Cancel");
    return writer.get();
}

HWND combo_of(HWND dialog, bool input, int port)
{
    return GetDlgItem(dialog, (input ? input_first_id : output_first_id) + port);
}

void add_entry(HWND combo, const std::string &text, LRESULT data)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): message parameter
    const LRESULT index = SendMessageA(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageA(combo, CB_SETITEMDATA, static_cast<WPARAM>(index), data);
}

std::string device_name(bool input, UINT number)
{
    if (input) {
        MIDIINCAPSA caps = {};
        return midiInGetDevCapsA(number, &caps, sizeof caps) == MMSYSERR_NOERROR ? std::string(&caps.szPname[0]) : std::string();
    }
    MIDIOUTCAPSA caps = {};
    return midiOutGetDevCapsA(number, &caps, sizeof caps) == MMSYSERR_NOERROR ? std::string(&caps.szPname[0]) : std::string();
}

/* "(none)", the devices Windows has, and a saved device that is not there; selects the port's device */
void fill_combo(HWND dialog, bool input, int port)
{
    HWND combo = combo_of(dialog, input, port);
    add_entry(combo, std::string(none_text), none_data);
    const UINT count = input ? midiInGetNumDevs() : midiOutGetNumDevs();
    for (UINT number = 0; number < count; number++) {
        add_entry(combo, device_name(input, number), static_cast<LRESULT>(number));
    }
    const int current = midi_port_device(input, port);
    WPARAM selected = 0;
    if (current >= 0) {
        selected = static_cast<WPARAM>(current) + 1;   /* item 0 is "(none)" */
    } else if (const std::string item = midi_port_item(input, port); item != "-") {
        const bool is_number = item.find_first_not_of("0123456789") == std::string::npos;
        add_entry(combo, (is_number ? "device " + item : item) + std::string(missing_suffix), kept_data);
        selected = static_cast<WPARAM>(count) + 1;
    }
    SendMessageA(combo, CB_SETCURSEL, selected, 0);
}

void fill(HWND dialog)
{
    for (int port = 0; port < port_count; port++) {
        fill_combo(dialog, false, port);
        fill_combo(dialog, true, port);
    }
}

/* the chosen device of one combo box as a list item: its name, the kept name, or "-" */
std::string chosen_item(HWND dialog, bool input, int port)
{
    HWND combo = combo_of(dialog, input, port);
    const LRESULT index = SendMessageA(combo, CB_GETCURSEL, 0, 0);
    if (index == CB_ERR) {
        return "-";
    }
    const LRESULT data = SendMessageA(combo, CB_GETITEMDATA, static_cast<WPARAM>(index), 0);
    if (data == kept_data) {
        return midi_port_item(input, port);
    }
    return data == none_data ? std::string("-") : device_name(input, static_cast<UINT>(data));
}

INT_PTR CALLBACK dialog_procedure(HWND dialog, UINT message, WPARAM wparam, LPARAM /*lparam*/)
{
    switch (message) {
    case WM_INITDIALOG:
        fill(dialog);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wparam) == IDOK) {
            const std::string outputs = midi_ports_dialog_list(dialog, false);
            const std::string inputs = midi_ports_dialog_list(dialog, true);
            midi_use_devices(outputs.c_str(), inputs.c_str());
            settings_write("midi_out", outputs.c_str());
            settings_write("midi_in", inputs.c_str());
            EndDialog(dialog, IDOK);
            return TRUE;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        break;
    default:
        break;
    }
    return FALSE;
}

}  // namespace

/* the dialog's choice for the outputs or inputs as a list "name,-,name,..." (setting midi_out / midi_in) */
std::string midi_ports_dialog_list(HWND dialog, bool input)
{
    std::string list;
    for (int port = 0; port < port_count; port++) {
        if (port != 0) {
            list += ',';
        }
        list += chosen_item(dialog, input, port);
    }
    return list;
}

/* modal, owned by the screen window */
void midi_ports_dialog(HWND owner)
{
    TemplateWriter writer;
    DialogBoxIndirectParamA(GetModuleHandle(nullptr), build_template(writer), owner, dialog_procedure, 0);
}

/* tests: the dialog filled but never shown (destroy it with DestroyWindow) */
HWND midi_ports_dialog_create()
{
    TemplateWriter writer;
    return CreateDialogIndirectParamA(GetModuleHandle(nullptr), build_template(writer), nullptr, dialog_procedure, 0);
}
