/* The ST's sound chip (YM2149, 0xFF8800) as far as the loader uses it: the click of the metronome
   and of tempo following. The loader sets it up once (FUN_000439F4, sound_chip_setup: tone A on, its volume
   from the envelope, envelope period 0x180, shape 3 = one fall and silence) and then clicks by writing the
   tone period (register 0) and the envelope shape 0 (register 13), which starts the envelope again: a short tone that
   dies away in about 49 ms. Periods: 0x3B metronome (2.1 kHz), 0x2B tempo following (2.9 kHz), 0x1B note
   steps (4.6 kHz).

   Here the registers are kept and a write to register 13 plays the tone with its envelope through the Windows
   wave output (a new click cuts the one before, as on the chip). Setting "sound" (CREATOR_SOUND or
   creator.ini): 0 = silent; hidden test runs are silent unless CREATOR_SOUND=1. */
#include <array>
#include <cmath>
#include <cstddef>

#include <windows.h>
#include <mmsystem.h>

#include "creator.h"
#include "stubs.h"

void sound_chip_write(int reg, unsigned char value);

namespace {

constexpr double chip_clock = 2000000.0;          /* the ST's YM2149 clock, Hz */
constexpr int sample_rate = 44100;
constexpr std::size_t max_samples = sample_rate / 4;   /* longest click buffer: 0.25 s */
constexpr std::size_t register_count = 16;
constexpr std::size_t buffer_count = 2;

/* the chip's registers */
constexpr int tone_a_fine = 0;
constexpr int tone_a_coarse = 1;
constexpr int mixer = 7;
constexpr int volume_a = 8;
constexpr int envelope_fine = 11;
constexpr int envelope_coarse = 12;
constexpr int envelope_shape = 13;

/* the loader's set-up (FUN_000439F4) */
constexpr unsigned char setup_period = 0x3B;      /* the metronome's tone */
constexpr unsigned char setup_mixer = 0xFE;       /* only tone A on */
constexpr unsigned char setup_volume = 0x10;      /* from the envelope */
constexpr unsigned char setup_envelope_fine = 0x80;    /* envelope period 0x180 */
constexpr unsigned char setup_envelope_coarse = 0x01;
constexpr unsigned char setup_shape = 0x03;       /* one fall, then silence */

constexpr unsigned coarse_mask = 0x0F;
constexpr unsigned coarse_shift = 8;
constexpr unsigned tone_a_off_bit = 0x01;         /* mixer */
constexpr unsigned envelope_bit = 0x10;           /* volume register: the level comes from the envelope */
constexpr unsigned shape_mask = 0x0F;
constexpr double tone_divider = 16.0;             /* tone frequency = clock / (16 * period) */
constexpr double envelope_divider = 256.0;        /* one fall = 256 * period / clock seconds */
constexpr int envelope_levels = 16;
constexpr int top_level = 15;
constexpr double decibels_per_level = 3.0;
constexpr double decibels_per_decade = 20.0;
constexpr double decade = 10.0;
constexpr double amplitude = 8000.0;              /* of the 16-bit samples */
constexpr double half = 0.5;

enum class Sound { undecided, on, off };

struct ChipState {
    /* (the loader's set-up values from the start: on the ST the first stop or metronome test set them, a click
       before that would depend on what TOS left in the chip) */
    std::array<unsigned char, register_count> registers{setup_period, 0, 0, 0, 0, 0, 0, setup_mixer, setup_volume, 0, 0,
                                                        setup_envelope_fine, setup_envelope_coarse, setup_shape, 0, 0};
    HWAVEOUT wave_out = nullptr;
    std::array<WAVEHDR, buffer_count> headers{};
    std::array<std::array<short, max_samples>, buffer_count> buffers{};
    std::size_t next_buffer = 0;
    Sound sound = Sound::undecided;
    long clicks = 0;

    [[nodiscard]] unsigned reg(int number) const { return registers.at(static_cast<std::size_t>(number)); }
};

ChipState &chip()
{
    static ChipState state;
    return state;
}

bool sound_on()
{
    ChipState &state = chip();
    if (state.sound == Sound::undecided) {
        const char *value = setting("sound");
        const bool enabled = value != nullptr ? *value != '0' : !settings_hidden_run();
        state.sound = enabled ? Sound::on : Sound::off;
        if (enabled) {
            constexpr WORD bits_per_sample = 16;
            constexpr WORD bytes_per_sample = 2;
            WAVEFORMATEX format = {};
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.nChannels = 1;
            format.nSamplesPerSec = sample_rate;
            format.wBitsPerSample = bits_per_sample;
            format.nBlockAlign = bytes_per_sample;
            format.nAvgBytesPerSec = sample_rate * bytes_per_sample;
            if (waveOutOpen(&state.wave_out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
                log_note("sound chip: no wave output, clicks are silent");
                state.sound = Sound::off;
            }
        }
    }
    return state.sound == Sound::on;
}

/* volume of envelope level 0-15 (the chip's steps are about 3 dB apart) */
double level_volume(int level)
{
    return level <= 0 ? 0.0 : std::pow(decade, (level - top_level) * decibels_per_level / decibels_per_decade);
}

/* the envelope shapes that fall from the top level */
bool shape_falls(unsigned shape)
{
    constexpr unsigned last_single_fall = 3;      /* shapes 0-3: one fall, then silence */
    constexpr unsigned first_repeating = 8;       /* shapes 8-11 start with a fall */
    constexpr unsigned last_repeating = 11;
    return shape <= last_single_fall || (shape >= first_repeating && shape <= last_repeating);
}

/* tone A (registers 0/1) with the envelope (period registers 11/12, shape 13) or the fixed volume (8) */
void play_tone_a()
{
    ChipState &state = chip();
    unsigned period = state.reg(tone_a_fine) | (state.reg(tone_a_coarse) & coarse_mask) << coarse_shift;
    if (period == 0) {
        period = 1;
    }
    const double frequency = chip_clock / (tone_divider * period);
    unsigned envelope_period = state.reg(envelope_fine) | state.reg(envelope_coarse) << coarse_shift;
    if (envelope_period == 0) {
        envelope_period = 1;
    }
    const double fall = envelope_divider * envelope_period / chip_clock;   /* seconds for the 16 steps of one fall */
    const bool tone_on = (state.reg(mixer) & tone_a_off_bit) == 0;
    const bool from_envelope = (state.reg(volume_a) & envelope_bit) != 0;
    if (!tone_on || !from_envelope || !shape_falls(state.reg(envelope_shape) & shape_mask)) {
        return;                                   /* (only the falling click is used by the loader) */
    }
    auto samples = static_cast<std::size_t>(fall * sample_rate);
    if (samples > max_samples) {
        samples = max_samples;
    }
    if (samples < 2) {
        return;
    }
    auto &buffer = state.buffers.at(state.next_buffer);
    for (std::size_t index = 0; index < samples; index++) {
        const double seconds = static_cast<double>(index) / sample_rate;
        const int level = top_level - static_cast<int>(seconds / fall * envelope_levels);
        const double square = std::fmod(seconds * frequency, 1.0) < half ? 1.0 : -1.0;
        buffer.at(index) = static_cast<short>(square * level_volume(level) * amplitude);
    }
    waveOutReset(state.wave_out);                 /* the chip starts the envelope again: the old click ends */
    for (WAVEHDR &header : state.headers) {
        if ((header.dwFlags & WHDR_PREPARED) != 0) {
            waveOutUnprepareHeader(state.wave_out, &header, sizeof header);
        }
    }
    WAVEHDR &header = state.headers.at(state.next_buffer);
    header = {};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the wave API takes the samples as bytes
    header.lpData = reinterpret_cast<LPSTR>(buffer.data());
    header.dwBufferLength = static_cast<DWORD>(samples * sizeof(short));
    if (waveOutPrepareHeader(state.wave_out, &header, sizeof header) == MMSYSERR_NOERROR) {
        waveOutWrite(state.wave_out, &header, sizeof header);
    }
    state.next_buffer ^= 1U;
}

}  // namespace

void sound_chip_write(int reg, unsigned char value)   /* "movep.w Dn,(0,A)" to 0xFF8800: select, then write */
{
    if (reg < 0 || static_cast<std::size_t>(reg) >= register_count) {
        return;
    }
    ChipState &state = chip();
    state.registers.at(static_cast<std::size_t>(reg)) = value;
    if (reg != envelope_shape) {
        return;
    }
    // Timer A sends the MIDI clock immediately after the metronome.
    // Count envelope starts in memory. Logging here flushes a file on every click.
    state.clicks++;
    if (sound_on()) {
        play_tone_a();
    }
}

void sound_chip_click(unsigned char period)       /* register 0 = period, register 13 = 0 */
{
    sound_chip_write(tone_a_fine, period);
    sound_chip_write(envelope_shape, 0);
}

/* FUN_000439F4 (at every stop and for the metronome test, request 3): the loader writes registers 0, 1, 7,
   8, 13 (shape 3), 11, 12 - the write to 13 starts the envelope, so the chip clicks once. Here 11 and 12 come
   first so the click already has its length. */
void sound_chip_setup()
{
    sound_chip_write(tone_a_fine, setup_period);
    sound_chip_write(tone_a_coarse, 0);
    sound_chip_write(mixer, setup_mixer);
    sound_chip_write(volume_a, setup_volume);
    sound_chip_write(envelope_fine, setup_envelope_fine);
    sound_chip_write(envelope_coarse, setup_envelope_coarse);
    sound_chip_write(envelope_shape, setup_shape);
}

long sound_chip_clicks() { return chip().clicks; }
