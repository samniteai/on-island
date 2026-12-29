// A silent test signal goes in. A snapshot of eight virtual lights comes out.
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>
#include "BoothPattern.h"

int main()
{
    constexpr int rate = 44100, beats = 64, framesPerBeat = rate / 2;
    constexpr int frames = beats * framesPerBeat;
    std::vector<std::int16_t> mono(frames);
    std::vector<double> seconds;
    std::vector<std::uint8_t> position;

    // A 55 Hz pulse marks each beat at 120 BPM. Alternate between a burst
    // of noise 125 ms later and an 80 Hz pulse 250 ms later.
    std::uint32_t state = 7;
    for (int b = 0; b < beats; ++b)
    {
        seconds.push_back(b * 0.5);
        position.push_back(1 + b % 4);
        for (int sample = 0; sample < framesPerBeat; ++sample)
        {
            const double t = double(sample) / rate;
            const double pulse = std::sin(6.28318530718 * 55 * t) * std::exp(-23 * t);
            const double u = t - 0.25;
            const double low = u < 0 ? 0 : std::sin(6.28318530718 * 80 * u) * std::exp(-12 * u);
            state = state * 1664525u + 1013904223u;
            const double noise = (double(state) / 2147483648.0 - 1) * (t < 0.125 ? 0 : std::exp(-35 * (t - 0.125)));
            mono[b * framesPerBeat + sample] = std::int16_t(16000 * (pulse + (b % 2 ? low : noise)));
        }
    }

    // Analyse once. Both stages receive the same decoded samples and beat grid.
    const auto slices = BoothArc::Slices(mono.data(), frames, 1, rate, seconds);
    const auto arc = BoothArc::Find(slices, position.front(), {});
    auto ear = BoothPattern::Listen(mono.data(), frames, 1, rate, seconds);
    const auto pattern = BoothPattern::Find(ear, position, arc);
    const auto& cues = pattern.Accents;
    if (cues.Bass.empty() || cues.Snare.empty())
    {
        std::cerr << "Expected both low and high accents.\n";
        return 1;
    }

    // Sample two bars, 40 ms after each test event. Start each frame dark.
    std::cout << "seconds   bass       snare\n";
    const auto level = [](float x) {
        return x > 0.5f ? '#' : x > 0.05f ? '+' : '.';
    };
    for (int b = 8; b < 16; ++b)
    {
        const double t = seconds[b] + (b % 2 ? 0.25 : 0.125) + 0.04;
        FBoothAccents lights;
        // Play at normal speed, with both gains at unity and calm mode off.
        cues.Read(lights, t, 1.f, 1.f, 1.f, false);
        std::cout << std::fixed << std::setprecision(3) << t << "     ";
        for (auto lamp : lights.Bank)
            std::cout << level(lamp.Bass);
        std::cout << "   ";
        for (auto lamp : lights.Bank)
            std::cout << level(lamp.Snare);
        std::cout << '\n';
    }
}
