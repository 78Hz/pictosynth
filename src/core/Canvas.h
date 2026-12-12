// The sound picture: image layers (red = left, green = right) plus a grid layer.
// Storage is top-down image order (y = 0 is the top row, the HIGHEST pitch).
// Pitch row for synthesis = height - 1 - y.
#pragma once
#include <vector>
#include <string>
#include <algorithm>

namespace ps {

struct Rect
{
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // half-open [x0,x1) x [y0,y1)
    bool isEmpty() const { return x1 <= x0 || y1 <= y0; }
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
    Rect clippedTo (int w, int h) const
    {
        return { std::max (0, x0), std::max (0, y0), std::min (w, x1), std::min (h, y1) };
    }
};

struct Plane
{
    int w = 0, h = 0;
    std::vector<float> d;
    void resize (int W, int H) { w = W; h = H; d.assign ((size_t) W * (size_t) H, 0.0f); }
    float& at (int x, int y)       { return d[(size_t) y * (size_t) w + (size_t) x]; }
    float  at (int x, int y) const { return d[(size_t) y * (size_t) w + (size_t) x]; }
    float get (int x, int y) const { return (x < 0 || y < 0 || x >= w || y >= h) ? 0.0f : at (x, y); }
    void clear() { std::fill (d.begin(), d.end(), 0.0f); }
};

struct Layer
{
    std::string name = "Layer";
    bool visible = true;
    Plane r, g;   // r = left amplitude, g = right amplitude (mono pictures keep r == g)
    void resize (int w, int h) { r.resize (w, h); g.resize (w, h); }
    int width() const { return r.w; }
    int height() const { return r.h; }
};

class Canvas
{
public:
    Canvas (int w = 512, int h = 96, bool stereo = true);

    int width() const  { return w; }
    int height() const { return h; }
    bool isStereo() const { return stereo; }
    void setStereo (bool s);             // converting to mono merges channels (max)

    // Resize with optional scaling (nearest/bilinear) or crop/extend.
    void resize (int newW, int newH, bool scaleContents);

    std::vector<Layer> layers;
    Plane grid;                          // shown in blue, never sounds
    int activeLayer = 0;                 // -1 = grid layer

    Layer& active() { return layers[(size_t) std::max (0, activeLayer)]; }

    // Composite of visible layers (maximum), column-major for synthesis:
    // out[x * h + row] where row 0 = bottom.
    void compositeColumns (std::vector<float>& left, std::vector<float>& right) const;
    // Composite in image order (for display).
    void compositeImage (Plane& r, Plane& g) const;

    int addLayer (const std::string& name);
    int duplicateLayer (int index);
    void deleteLayer (int index);
    void mergeDown (int index);          // merge into the next lower layer (maximum)

    int rowToY (int row) const { return h - 1 - row; }
    int yToRow (int y) const   { return h - 1 - y; }

private:
    int w, h;
    bool stereo;
};

} // namespace ps
