// Single-cycle wavetable (2048 samples) with band-limited mip levels.
#pragma once
#include <vector>
#include <string>
#include <memory>

namespace ps {

class Wavetable
{
public:
    static constexpr int N = 2048;

    Wavetable();                                 // sine
    explicit Wavetable (const std::vector<float>& cycle);

    void setCycle (const std::vector<float>& cycle);   // resampled to N, normalised, mips rebuilt
    const std::vector<float>& cycle() const { return base; }

    // Table whose highest harmonic stays below `nyquist` for a note at `hz`.
    const float* tableFor (double hz, double sampleRate) const;

    // Generators
    static std::vector<float> fromHarmonics (const std::vector<float>& amps);
    enum class Preset { Sine, Triangle, Saw, Square, Organ, Bell, Hollow, Pulse25, NumPresets };
    static const char* presetName (Preset p);
    static std::vector<float> preset (Preset p);

    // Edit helpers (mirroring the wavetable editor's Edit popup)
    static void normalise (std::vector<float>& c);
    static void removeDC (std::vector<float>& c);
    static void reverse (std::vector<float>& c);
    static void lowPass (std::vector<float>& c);   // halves the harmonic content
    static void highPass (std::vector<float>& c);
    static void smoothJoin (std::vector<float>& c); // crossfade the loop point

private:
    void buildMips();
    std::vector<float> base;
    std::vector<std::vector<float>> mips;  // mips[k] keeps harmonics <= 2^(10-k)... see .cpp
    std::vector<int> mipMaxHarmonic;
};

} // namespace ps
