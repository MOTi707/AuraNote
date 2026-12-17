#pragma once
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sound {

namespace detail {

template <typename SampleFn>
inline std::vector<uint8_t> buildPcmWav(double durationSec, SampleFn&& sampleAt) {
    constexpr uint32_t sampleRate = 44100;
    const uint32_t numSamples = static_cast<uint32_t>(sampleRate * durationSec);
    const uint32_t dataBytes = numSamples * 2;
    const uint32_t fileBytes = 36 + dataBytes;

    std::vector<uint8_t> wav(44 + dataBytes, 0);
    auto writeU32 = [&](size_t off, uint32_t v) {
        wav[off] = static_cast<uint8_t>(v & 0xFF);
        wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        wav[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        wav[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    };
    auto writeU16 = [&](size_t off, uint16_t v) {
        wav[off] = static_cast<uint8_t>(v & 0xFF);
        wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    };

    wav[0] = 'R'; wav[1] = 'I'; wav[2] = 'F'; wav[3] = 'F';
    writeU32(4, fileBytes);
    wav[8] = 'W'; wav[9] = 'A'; wav[10] = 'V'; wav[11] = 'E';
    wav[12] = 'f'; wav[13] = 'm'; wav[14] = 't'; wav[15] = ' ';
    writeU32(16, 16);
    writeU16(20, 1);
    writeU16(22, 1);
    writeU32(24, sampleRate);
    writeU32(28, sampleRate * 2);
    writeU16(32, 2);
    writeU16(34, 16);
    wav[36] = 'd'; wav[37] = 'a'; wav[38] = 't'; wav[39] = 'a';
    writeU32(40, dataBytes);

    for (uint32_t i = 0; i < numSamples; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        double s = sampleAt(t);
        if (t > durationSec - 0.05) {
            s *= std::max(0.0, (durationSec - t) / 0.05);
        }
        int32_t pcm = static_cast<int32_t>(std::lround(std::clamp(s, -0.95, 0.95) * 32767.0));
        writeU16(44 + i * 2, static_cast<uint16_t>(static_cast<int16_t>(pcm)));
    }
    return wav;
}

inline double bellTone(double t, double onset, double freq, double attackRate, double decayRate, double bright = 0.14) {
    double dt = t - onset;
    if (dt <= 0.0) return 0.0;
    constexpr double twoPi = 6.283185307179586;
    double env = (1.0 - std::exp(-dt * attackRate)) * std::exp(-dt * decayRate);
    return env * ((1.0 - bright - 0.04) * std::sin(twoPi * freq * dt) +
                  bright * std::sin(twoPi * (freq * 2.0) * dt) * std::exp(-dt * 8.0) +
                  0.04 * std::sin(twoPi * (freq * 3.0) * dt) * std::exp(-dt * 14.0));
}

} // namespace detail

// Soothing, warm Apple-like two-note chime for scheduled reminders
inline void playReminderChime() {
    static const std::vector<uint8_t> wav = detail::buildPcmWav(1.05, [](double t) {
        double s = detail::bellTone(t, 0.00, 659.25, 120.0, 4.8, 0.14) * 0.55 +
                   detail::bellTone(t, 0.16, 830.61, 120.0, 3.6, 0.14) * 0.65;
        return s * 0.28;
    });
    PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// Crisp, uplifting Apple-like chime when marking a todo completed
inline void playCompleteChime() {
    static const std::vector<uint8_t> wav = detail::buildPcmWav(0.46, [](double t) {
        // Quick bright ascending major fourth/octave pop: G5 (784Hz) -> C6 (1046.5Hz)
        double s = detail::bellTone(t, 0.00, 783.99, 260.0, 14.0, 0.20) * 0.52 +
                   detail::bellTone(t, 0.065, 1046.50, 280.0, 9.5, 0.24) * 0.72;
        return s * 0.25;
    });
    PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

} // namespace sound
