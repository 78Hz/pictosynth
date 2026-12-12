#include "Tuning.h"
#include <cmath>
#include <sstream>
#include <algorithm>
#include <cstdio>

namespace ps {

static Scale fromCents (const std::string& name, std::initializer_list<double> cents)
{
    Scale s; s.name = name; s.ratios.clear();
    for (double c : cents) s.ratios.push_back (std::pow (2.0, c / 1200.0));
    return s;
}

static Scale equalDivision (const std::string& name, int n)
{
    Scale s; s.name = name; s.ratios.clear();
    for (int i = 0; i < n; ++i) s.ratios.push_back (std::pow (2.0, (double) i / n));
    return s;
}

static Scale harmonicSeries (const std::string& name, int n)
{
    // Steps n/n, (n+1)/n ... (2n-1)/n : the octave divided along the harmonic series.
    Scale s; s.name = name; s.ratios.clear();
    for (int i = n; i < 2 * n; ++i) s.ratios.push_back ((double) i / n);
    return s;
}

Tuning::Tuning() { setType (TuningType::Semitones); }

const char* Tuning::typeName (TuningType t)
{
    switch (t)
    {
        case TuningType::Semitones:     return "Semitones";
        case TuningType::WholeTones:    return "Whole Tones";
        case TuningType::Quartertones:  return "Quartertones";
        case TuningType::Micro8:        return "Micro 8 (25 c)";
        case TuningType::Micro12:       return "Micro 12 (16.67 c)";
        case TuningType::Micro16:       return "Micro 16 (12.5 c)";
        case TuningType::Micro32:       return "Micro 32 (6.25 c)";
        case TuningType::Micro50:       return "Micro 50 (4 c)";
        case TuningType::MajorScale:    return "Major Scale";
        case TuningType::MinorHarmonic: return "Minor Harmonic";
        case TuningType::MinorMelodic:  return "Minor Melodic";
        case TuningType::NaturalMinor:  return "Natural Minor";
        case TuningType::Pentatonic:    return "Pentatonic";
        case TuningType::Pythagorean:   return "Pythagorean";
        case TuningType::JustMajor:     return "Just Major";
        case TuningType::Harmonic16:    return "Harmonic 16";
        case TuningType::Harmonic32:    return "Harmonic 32";
        case TuningType::Exponential:   return "Exponential (harmonic n:1)";
        case TuningType::Custom:        return "Custom (.scl)";
        default: break;
    }
    return "?";
}

Scale Tuning::builtInScale (TuningType t)
{
    switch (t)
    {
        case TuningType::Semitones:     return equalDivision ("Semitones", 12);
        case TuningType::WholeTones:    return equalDivision ("Whole Tones", 6);
        case TuningType::Quartertones:  return equalDivision ("Quartertones", 24);
        case TuningType::Micro8:        return equalDivision ("Micro 8", 48);
        case TuningType::Micro12:       return equalDivision ("Micro 12", 72);
        case TuningType::Micro16:       return equalDivision ("Micro 16", 96);
        case TuningType::Micro32:       return equalDivision ("Micro 32", 192);
        case TuningType::Micro50:       return equalDivision ("Micro 50", 300);
        case TuningType::MajorScale:    return fromCents ("Major", { 0, 200, 400, 500, 700, 900, 1100 });
        case TuningType::MinorHarmonic: return fromCents ("Minor Harmonic", { 0, 200, 300, 500, 700, 800, 1100 });
        case TuningType::MinorMelodic:  return fromCents ("Minor Melodic", { 0, 200, 300, 500, 700, 900, 1100 });
        case TuningType::NaturalMinor:  return fromCents ("Natural Minor", { 0, 200, 300, 500, 700, 800, 1000 });
        case TuningType::Pentatonic:    return fromCents ("Pentatonic", { 0, 200, 400, 700, 900 });
        case TuningType::Pythagorean:
        {
            Scale s; s.name = "Pythagorean";
            s.ratios = { 1.0, 9.0/8, 81.0/64, 729.0/512, 3.0/2, 27.0/16, 243.0/128 };
            return s;
        }
        case TuningType::JustMajor:
        {
            Scale s; s.name = "Just Major";
            s.ratios = { 1.0, 9.0/8, 5.0/4, 4.0/3, 3.0/2, 5.0/3, 15.0/8 };
            return s;
        }
        case TuningType::Harmonic16:    return harmonicSeries ("Harmonic 16", 16);
        case TuningType::Harmonic32:    return harmonicSeries ("Harmonic 32", 32);
        default: break;
    }
    return equalDivision ("Semitones", 12);
}

void Tuning::setType (TuningType t)
{
    type = t;
    if (t != TuningType::Custom && t != TuningType::Exponential)
        scale = builtInScale (t);
}

void Tuning::setCustomScale (const Scale& s)
{
    type = TuningType::Custom;
    scale = s;
    if (scale.ratios.empty()) scale.ratios = { 1.0 };
}

double Tuning::baseFrequency() const
{
    return masterHz * std::pow (2.0, (double) octaveOffset);
}

int Tuning::stepsPerOctave() const
{
    return type == TuningType::Exponential ? 0 : scale.size();
}

double Tuning::frequencyForRow (int row) const
{
    const double base = baseFrequency();
    if (type == TuningType::Exponential)
        return base * (double) (row + 1);

    const int n = scale.size();
    int period = row >= 0 ? row / n : -((-row + n - 1) / n);
    int step = row - period * n;
    return base * std::pow (scale.period, (double) period) * scale.ratios[(size_t) step];
}

int Tuning::rowForFrequency (double hz) const
{
    if (hz <= 0) return -1;
    const double base = baseFrequency();
    if (type == TuningType::Exponential)
        return (int) std::lround (hz / base) - 1;

    // Estimate then search locally (scales are monotonic).
    const int n = scale.size();
    double periods = std::log (hz / base) / std::log (scale.period);
    int guess = (int) std::floor (periods * n);
    int best = guess; double bestErr = 1e300;
    for (int r = guess - n - 1; r <= guess + n + 1; ++r)
    {
        double err = std::fabs (std::log (frequencyForRow (r) / hz));
        if (err < bestErr) { bestErr = err; best = r; }
    }
    return best;
}

bool Tuning::isOctaveRow (int row) const
{
    if (type == TuningType::Exponential)
    {
        int k = row + 1;
        return (k & (k - 1)) == 0;  // powers of two of the fundamental
    }
    const int n = scale.size();
    int step = ((row % n) + n) % n;
    // master pitch is the root of the scale (octaveOffset is whole octaves)
    return step == 0;
}

// ---------------------------------------------------------------- Scala ----
static std::string trim (const std::string& s)
{
    size_t a = s.find_first_not_of (" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of (" \t\r\n");
    return s.substr (a, b - a + 1);
}

bool Tuning::parseScl (const std::string& text, Scale& out, std::string& error)
{
    std::istringstream in (text);
    std::string line;
    std::vector<std::string> lines;
    while (std::getline (in, line))
    {
        std::string t = trim (line);
        if (! t.empty() && t[0] == '!') continue;
        lines.push_back (t);
    }
    if (lines.size() < 2) { error = "File too short"; return false; }

    Scale s; s.name = lines[0];
    int count = 0;
    try { count = std::stoi (lines[1]); } catch (...) { error = "Bad note count"; return false; }
    if (count < 1 || count > 1024) { error = "Note count must be 1..1024"; return false; }

    std::vector<double> values;
    for (size_t i = 2; i < lines.size() && (int) values.size() < count; ++i)
    {
        std::string tok = lines[i];
        if (tok.empty()) continue;
        std::istringstream ts (tok); ts >> tok;
        double r = 0;
        try
        {
            if (tok.find ('.') != std::string::npos)
                r = std::pow (2.0, std::stod (tok) / 1200.0);
            else if (auto slash = tok.find ('/'); slash != std::string::npos)
                r = std::stod (tok.substr (0, slash)) / std::stod (tok.substr (slash + 1));
            else
                r = std::stod (tok);
        }
        catch (...) { error = "Bad pitch value: " + tok; return false; }
        if (r <= 0) { error = "Non-positive ratio: " + tok; return false; }
        values.push_back (r);
    }
    if ((int) values.size() != count) { error = "Expected " + std::to_string (count) + " pitches"; return false; }

    s.period = values.back();
    if (s.period <= 1.0) { error = "Last pitch (period) must be > 1/1"; return false; }
    s.ratios = { 1.0 };
    for (int i = 0; i < count - 1; ++i) s.ratios.push_back (values[(size_t) i]);
    std::sort (s.ratios.begin(), s.ratios.end());
    out = s;
    return true;
}

std::string Tuning::toScl (const Scale& s)
{
    std::ostringstream o;
    o << "! " << s.name << ".scl\n!\n" << s.name << "\n " << s.size() << "\n!\n";
    char buf[64];
    for (size_t i = 1; i < s.ratios.size(); ++i)
    {
        std::snprintf (buf, sizeof buf, " %.6f\n", 1200.0 * std::log2 (s.ratios[i]));
        o << buf;
    }
    std::snprintf (buf, sizeof buf, " %.6f\n", 1200.0 * std::log2 (s.period));
    o << buf;
    return o.str();
}

std::string Tuning::noteName (double hz, double* centsOff)
{
    static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    if (hz <= 0) return "-";
    double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
    int n = (int) std::lround (midi);
    if (centsOff) *centsOff = (midi - n) * 100.0;
    int pc = ((n % 12) + 12) % 12;
    int octave = (int) std::floor (n / 12.0) - 2; // C3 = middle C (MIDI 60)
    return std::string (names[pc]) + std::to_string (octave);
}

double Tuning::noteNameToHz (int midiNote)
{
    return 440.0 * std::pow (2.0, (midiNote - 69) / 12.0);
}

} // namespace ps
