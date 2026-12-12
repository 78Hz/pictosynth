// Tuning spaces ("frequency maps"): how a pixel row maps to a frequency.
//
// Row 0 is the BOTTOM row of the picture. The reference ("master") pitch
// defaults to A2 = 220 Hz (C3 = middle C naming, as in the original manual).
//
// Convention (the reference manual only states this for the Major Scale map):
// the bottom row sounds `octaveOffset` octaves relative to the master pitch,
// default -2, i.e. two octaves below. For the Exponential map the bottom row
// is the 1:1 fundamental and row n is ratio (n+1):1.
#pragma once
#include <string>
#include <vector>

namespace ps {

enum class TuningType
{
    Semitones = 0, WholeTones, Quartertones,
    Micro8, Micro12, Micro16, Micro32, Micro50,
    MajorScale, MinorHarmonic, MinorMelodic, NaturalMinor, Pentatonic,
    Pythagorean, JustMajor, Harmonic16, Harmonic32,
    Exponential, Custom,
    NumTypes
};

struct Scale
{
    std::string name;
    std::vector<double> ratios { 1.0 }; // steps within one period, ratios[0] == 1
    double period = 2.0;                // usually the octave
    int size() const { return (int) ratios.size(); }
};

class Tuning
{
public:
    Tuning();

    void setType (TuningType t);
    TuningType getType() const { return type; }
    void setCustomScale (const Scale& s);
    const Scale& getScale() const { return scale; }

    double masterHz = 220.0;
    int octaveOffset = -2;

    double baseFrequency() const;            // frequency of row 0
    double frequencyForRow (int row) const;  // row 0 = bottom
    int rowForFrequency (double hz) const;   // nearest row (may be < 0)
    int stepsPerOctave() const;              // 0 for Exponential
    bool isRegular() const { return type != TuningType::Exponential; }

    // Rows whose pitch class equals the master pitch class (for octave grid lines).
    bool isOctaveRow (int row) const;

    static const char* typeName (TuningType t);
    static Scale builtInScale (TuningType t);

    // Scala (.scl) support. Returns false with an error message on failure.
    static bool parseScl (const std::string& text, Scale& out, std::string& error);
    static std::string toScl (const Scale& s);

    // Helpers for display
    static std::string noteName (double hz, double* centsOff = nullptr); // C3 = MIDI 60
    static double noteNameToHz (int midiNote) ;                         // A2 (57) = 220
private:
    TuningType type = TuningType::Semitones;
    Scale scale;
};

} // namespace ps
