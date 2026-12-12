// Brush engine for painting sound pictures.
#pragma once
#include "Canvas.h"
#include "Tuning.h"
#include "Processes.h"
#include <random>

namespace ps {

enum class BrushType
{
    Pen = 0, Air, Filter, Harmonics, Attack, Smooth, Spray, Decay, Note, Line,
    Smear, SmearBrighter, Clone, Eraser, NumBrushes
};
const char* brushName (BrushType b);

enum class BrushMode { Dot = 0, Line, Repeat };

struct BrushSettings
{
    BrushType type = BrushType::Pen;
    BrushMode mode = BrushMode::Line;
    int width = 4, height = 1;         // pixels
    float red = 1.0f, green = 1.0f;    // brush colour (pan): red = left, green = right
    float intensity = 1.0f;            // brightness multiplier
    TransferMode transfer = TransferMode::Maximum;
    bool snapToGrid = false;           // "Tool Grid"
    int gridX = 8, gridY = 1;
    int repeatInterval = 32;           // Repeat mode / Note length source
    float filterGain = 0.5f;           // Filter brush: 0..2, 1 = unchanged
};

class Painter
{
public:
    void begin (Canvas& canvas, int layerIndex, const Tuning& tuning, const BrushSettings& s, double x, double y);
    void drag (double x, double y);
    void end();
    bool isActive() const { return canvas != nullptr; }

    Rect takeDirty();      // area changed since last call

private:
    Plane& planeR();
    Plane& planeG();
    void stampAt (double cx, double cy);
    void stampOne (double cx, double cy);
    void put (int x, int y, float m, float srcR, float srcG);
    void mark (int x0, int y0, int x1, int y1);
    double snapX (double x) const;
    double snapY (double y) const;

    Canvas* canvas = nullptr;
    int layer = 0;
    const Tuning* tuning = nullptr;
    BrushSettings st;
    double lastX = 0, lastY = 0;
    int lastNoteCell = -1;
    Rect dirty { 0, 0, 0, 0 };
    Layer clonePatch;
    std::mt19937 rng { 99 };
};

} // namespace ps
