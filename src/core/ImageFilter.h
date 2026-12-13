// Image Filter: a picture used as a time-varying stereo graphic equaliser.
//
// - The picture is stretched over the whole sound: column x covers time
//   x/w .. (x+1)/w of the sound's length (there is no tempo).
// - Each row is a band at the row's frequency in the picture's tuning space;
//   frequencies between rows are interpolated, frequencies below the bottom row /
//   above the top row use those rows.
// - Brightness b sets the band gain: 0.5 = 0 dB (unchanged), 1 = +12 dB, 0 = removed.
//   gain = (2b)^2.  Red = left channel gain, green = right channel gain.
// - FFT overlap-add (Hann^0.5 analysis and synthesis windows, 75 % overlap);
//   the output fades in over the first 25 ms.
#pragma once
#include "Canvas.h"
#include "Tuning.h"
#include <memory>
#include <vector>
#include <complex>

namespace ps {

struct FilterPicture
{
    int w = 0, h = 0;
    std::vector<float> gainL, gainR;   // column-major [x * h + row], linear gain
    std::vector<double> freqs;         // per row

    static std::shared_ptr<FilterPicture> build (const Canvas&, const Tuning&);
    static float brightnessToGain (float b) { b = b < 0 ? 0 : (b > 1 ? 1 : b); return 4.0f * b * b; }
};

class StreamingImageFilter
{
public:
    static constexpr int fftSize = 4096;
    static constexpr int hop = fftSize / 4;

    // source: the whole sound (right may be null for mono); length in frames
    void setSource (const float* left, const float* right, int length, double sampleRate);
    void setPicture (std::shared_ptr<const FilterPicture> p);
    void seek (int sampleIndex);                 // next output sample
    int position() const { return outPos; }
    bool finished() const { return outPos >= length; }

    // Produce n output samples (silence past the end).
    void process (float* outL, float* outR, int n);

private:
    void prepareBins();
    void step (bool emit);
    float gainAt (const std::vector<float>& g, double col, int k) const;

    const float* srcL = nullptr; const float* srcR = nullptr;
    int length = 0;
    double sr = 44100.0;
    std::shared_ptr<const FilterPicture> pic;
    std::vector<int> binRow;  std::vector<float> binFrac;   // per bin: lower row and fraction
    std::vector<float> window;
    std::vector<float> accL, accR, readyL, readyR;
    std::vector<std::complex<double>> bufL, bufR;
    int base = 0;           // first sample of acc
    int outPos = 0;         // next sample to output
    int readyCount = 0, readyRead = 0;
    bool binsValid = false;
};

// Offline: filter a whole sound. Output has the same length as the input.
void renderImageFilter (std::shared_ptr<const FilterPicture> pic, const float* left, const float* right,
                        int length, double sampleRate, std::vector<float>& outL, std::vector<float>& outR);

} // namespace ps
