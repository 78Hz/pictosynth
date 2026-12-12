#include "Canvas.h"
#include <cmath>

namespace ps {

Canvas::Canvas (int W, int H, bool st) : w (W), h (H), stereo (st)
{
    layers.resize (1);
    layers[0].name = "Layer 1";
    layers[0].resize (w, h);
    grid.resize (w, h);
}

void Canvas::setStereo (bool s)
{
    if (s == stereo) return;
    stereo = s;
    if (! stereo)
        for (auto& L : layers)
            for (size_t i = 0; i < L.r.d.size(); ++i)
            {
                float m = std::max (L.r.d[i], L.g.d[i]);
                L.r.d[i] = L.g.d[i] = m;
            }
}

static Plane resizePlane (const Plane& src, int W, int H, bool scale)
{
    Plane out; out.resize (W, H);
    if (src.w == 0 || src.h == 0) return out;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            if (scale)
            {
                // bilinear sample, aligned so pixel centres map to pixel centres
                double sx = ((x + 0.5) * src.w / W) - 0.5;
                double sy = ((y + 0.5) * src.h / H) - 0.5;
                int ix = (int) std::floor (sx), iy = (int) std::floor (sy);
                double fx = sx - ix, fy = sy - iy;
                auto px = [&] (int a, int b)
                {
                    a = std::clamp (a, 0, src.w - 1); b = std::clamp (b, 0, src.h - 1);
                    return (double) src.at (a, b);
                };
                double v = px (ix, iy) * (1 - fx) * (1 - fy) + px (ix + 1, iy) * fx * (1 - fy)
                         + px (ix, iy + 1) * (1 - fx) * fy + px (ix + 1, iy + 1) * fx * fy;
                out.at (x, y) = (float) v;
            }
            else
            {
                // keep pitch rows anchored to the bottom, time anchored to the left
                int sy = y - (H - src.h);
                if (x < src.w && sy >= 0 && sy < src.h) out.at (x, y) = src.at (x, sy);
            }
        }
    return out;
}

void Canvas::resize (int newW, int newH, bool scaleContents)
{
    newW = std::max (1, newW); newH = std::max (1, newH);
    for (auto& L : layers)
    {
        L.r = resizePlane (L.r, newW, newH, scaleContents);
        L.g = resizePlane (L.g, newW, newH, scaleContents);
    }
    grid = resizePlane (grid, newW, newH, scaleContents);
    w = newW; h = newH;
}

void Canvas::compositeColumns (std::vector<float>& left, std::vector<float>& right) const
{
    left.assign ((size_t) w * h, 0.0f);
    right.assign ((size_t) w * h, 0.0f);
    for (auto& L : layers)
    {
        if (! L.visible) continue;
        for (int y = 0; y < h; ++y)
        {
            const int row = h - 1 - y;
            const float* rp = &L.r.d[(size_t) y * w];
            const float* gp = &L.g.d[(size_t) y * w];
            for (int x = 0; x < w; ++x)
            {
                size_t i = (size_t) x * h + row;
                float lv = std::clamp (rp[x], 0.0f, 1.0f);
                float rv = stereo ? std::clamp (gp[x], 0.0f, 1.0f) : lv;
                left[i]  = std::max (left[i], lv);
                right[i] = std::max (right[i], rv);
            }
        }
    }
}

void Canvas::compositeImage (Plane& r, Plane& g) const
{
    r.resize (w, h); g.resize (w, h);
    for (auto& L : layers)
    {
        if (! L.visible) continue;
        for (size_t i = 0; i < r.d.size(); ++i)
        {
            r.d[i] = std::max (r.d[i], L.r.d[i]);
            g.d[i] = std::max (g.d[i], stereo ? L.g.d[i] : L.r.d[i]);
        }
    }
}

int Canvas::addLayer (const std::string& name)
{
    Layer L; L.name = name; L.resize (w, h);
    layers.push_back (std::move (L));
    activeLayer = (int) layers.size() - 1;
    return activeLayer;
}

int Canvas::duplicateLayer (int index)
{
    if (index < 0 || index >= (int) layers.size()) return activeLayer;
    Layer L = layers[(size_t) index];
    L.name += " copy";
    layers.insert (layers.begin() + index + 1, std::move (L));
    activeLayer = index + 1;
    return activeLayer;
}

void Canvas::deleteLayer (int index)
{
    if (layers.size() <= 1 || index < 0 || index >= (int) layers.size()) return;
    layers.erase (layers.begin() + index);
    activeLayer = std::min (activeLayer, (int) layers.size() - 1);
}

void Canvas::mergeDown (int index)
{
    if (index <= 0 || index >= (int) layers.size()) return;
    auto& lower = layers[(size_t) index - 1];
    auto& upper = layers[(size_t) index];
    for (size_t i = 0; i < lower.r.d.size(); ++i)
    {
        lower.r.d[i] = std::max (lower.r.d[i], upper.r.d[i]);
        lower.g.d[i] = std::max (lower.g.d[i], upper.g.d[i]);
    }
    deleteLayer (index);
    activeLayer = index - 1;
}

} // namespace ps
