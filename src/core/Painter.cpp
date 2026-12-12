#include "Painter.h"
#include <cmath>
#include <algorithm>

namespace ps {

const char* brushName (BrushType b)
{
    switch (b)
    {
        case BrushType::Pen: return "Pen";
        case BrushType::Air: return "Air";
        case BrushType::Filter: return "Filter";
        case BrushType::Harmonics: return "Harmonics";
        case BrushType::Attack: return "Attack";
        case BrushType::Smooth: return "Smooth";
        case BrushType::Spray: return "Spray";
        case BrushType::Decay: return "Decay";
        case BrushType::Note: return "Note";
        case BrushType::Line: return "Line (full width)";
        case BrushType::Smear: return "Smear";
        case BrushType::SmearBrighter: return "Smear Brighter";
        case BrushType::Clone: return "Clone";
        case BrushType::Eraser: return "Eraser";
        default: return "?";
    }
}

// The grid layer is a single plane: when it is active both "channels" write to it.
Plane& Painter::planeR() { return layer < 0 ? canvas->grid : canvas->layers[(size_t) layer].r; }
Plane& Painter::planeG() { return layer < 0 ? canvas->grid : canvas->layers[(size_t) layer].g; }

double Painter::snapX (double x) const
{
    if (! st.snapToGrid || st.gridX <= 1) return x;
    return std::floor (x / st.gridX) * st.gridX + 0.5 * std::min (st.width, st.gridX);
}
double Painter::snapY (double y) const
{
    if (! st.snapToGrid || st.gridY <= 1) return y;
    return std::floor (y / st.gridY) * st.gridY + 0.5;
}

void Painter::mark (int x0, int y0, int x1, int y1)
{
    if (dirty.isEmpty()) dirty = { x0, y0, x1, y1 };
    else dirty = { std::min (dirty.x0, x0), std::min (dirty.y0, y0), std::max (dirty.x1, x1), std::max (dirty.y1, y1) };
}

Rect Painter::takeDirty()
{
    Rect d = canvas ? dirty.clippedTo (canvas->width(), canvas->height()) : dirty;
    dirty = { 0, 0, 0, 0 };
    return d;
}

void Painter::put (int x, int y, float m, float sr, float sg)
{
    Plane& R = planeR();
    if (x < 0 || y < 0 || x >= R.w || y >= R.h || m <= 0) return;
    Plane& G = planeG();
    TransferMode tm = st.type == BrushType::Eraser ? TransferMode::Erase : st.transfer;
    if (layer < 0)
        R.at (x, y) = transfer (R.at (x, y), std::max (sr, sg), m, tm);
    else
    {
        R.at (x, y) = transfer (R.at (x, y), sr, m, tm);
        G.at (x, y) = canvas->isStereo() ? transfer (G.at (x, y), sg, m, tm) : R.at (x, y);
    }
    mark (x, y, x + 1, y + 1);
}

void Painter::begin (Canvas& c, int layerIndex, const Tuning& t, const BrushSettings& s, double x, double y)
{
    canvas = &c; layer = layerIndex; tuning = &t; st = s;
    st.width = std::max (1, st.width); st.height = std::max (1, st.height);
    lastNoteCell = -1;
    x = snapX (x); y = snapY (y);
    lastX = x; lastY = y;

    if (st.type == BrushType::Clone && layer >= 0)
    {
        clonePatch.resize (st.width, st.height);
        int x0 = (int) std::floor (x - st.width / 2.0), y0 = (int) std::floor (y - st.height / 2.0);
        for (int j = 0; j < st.height; ++j)
            for (int i = 0; i < st.width; ++i)
            {
                clonePatch.r.at (i, j) = planeR().get (x0 + i, y0 + j);
                clonePatch.g.at (i, j) = planeG().get (x0 + i, y0 + j);
            }
        return;  // painting starts when dragging away
    }
    stampAt (x, y);
}

void Painter::drag (double x, double y)
{
    if (! canvas) return;
    x = snapX (x); y = snapY (y);
    const bool interpolate = st.mode != BrushMode::Dot
                             && st.type != BrushType::Note && st.type != BrushType::Line
                             && st.type != BrushType::Smear && st.type != BrushType::SmearBrighter;
    if (interpolate)
    {
        double dx = x - lastX, dy = y - lastY;
        int steps = (int) std::ceil (std::max (std::fabs (dx), std::fabs (dy)));
        for (int i = 1; i <= steps; ++i)
            stampAt (lastX + dx * i / steps, lastY + dy * i / steps);
    }
    else
        stampAt (x, y);
    lastX = x; lastY = y;
}

void Painter::end() { canvas = nullptr; }

void Painter::stampAt (double cx, double cy)
{
    if (st.mode == BrushMode::Repeat && st.repeatInterval > 0 && st.type != BrushType::Line)
    {
        const int W = canvas->width();
        double base = std::fmod (cx, (double) st.repeatInterval);
        for (double x = base; x < W + st.width; x += st.repeatInterval) stampOne (x, cy);
    }
    else
        stampOne (cx, cy);
}

void Painter::stampOne (double cx, double cy)
{
    const float sr = std::clamp (st.red * st.intensity, 0.0f, 1.0f);
    const float sg = std::clamp (st.green * st.intensity, 0.0f, 1.0f);
    const int H = canvas->height(), W = canvas->width();
    const double hw = st.width / 2.0, hh = st.height / 2.0;

    // Anti-aliased rectangle coverage
    auto rectStamp = [&] (double ccx, double ccy, float gain)
    {
        double x0 = ccx - hw, x1 = ccx + hw, y0 = ccy - hh, y1 = ccy + hh;
        for (int y = (int) std::floor (y0); y < (int) std::ceil (y1); ++y)
            for (int x = (int) std::floor (x0); x < (int) std::ceil (x1); ++x)
            {
                double cxv = std::max (0.0, std::min (x + 1.0, x1) - std::max ((double) x, x0));
                double cyv = std::max (0.0, std::min (y + 1.0, y1) - std::max ((double) y, y0));
                put (x, y, (float) (cxv * cyv) * gain, sr, sg);
            }
    };

    switch (st.type)
    {
        case BrushType::Pen:
        case BrushType::Eraser:
            rectStamp (cx, cy, 1.0f);
            break;

        case BrushType::Air:
        {
            double rx = std::max (0.5, hw), ry = std::max (0.5, hh);
            for (int y = (int) std::floor (cy - ry); y <= (int) std::ceil (cy + ry); ++y)
                for (int x = (int) std::floor (cx - rx); x <= (int) std::ceil (cx + rx); ++x)
                {
                    double dx = (x + 0.5 - cx) / rx, dy = (y + 0.5 - cy) / ry;
                    double d2 = dx * dx + dy * dy;
                    if (d2 > 1.0) continue;
                    put (x, y, (float) (std::exp (-3.0 * d2) * 0.35), sr, sg);  // translucent
                }
            break;
        }

        case BrushType::Filter:
        {
            if (layer < 0) break;
            const float factor = std::clamp (st.filterGain, 0.0f, 2.0f);
            for (int y = (int) std::floor (cy - hh); y < (int) std::ceil (cy + hh); ++y)
                for (int x = (int) std::floor (cx - hw); x < (int) std::ceil (cx + hw); ++x)
                {
                    if (x < 0 || y < 0 || x >= W || y >= H) continue;
                    planeR().at (x, y) = std::min (1.0f, planeR().at (x, y) * factor);
                    if (canvas->isStereo()) planeG().at (x, y) = std::min (1.0f, planeG().at (x, y) * factor);
                    else planeG().at (x, y) = planeR().at (x, y);
                    mark (x, y, x + 1, y + 1);
                }
            break;
        }

        case BrushType::Harmonics:
        {
            static const float gains[] = { 1.0f, 0.6f, 0.45f, 0.35f, 0.28f, 0.22f };
            const int row = H - 1 - (int) std::floor (cy);
            const double f = tuning->frequencyForRow (row);
            for (int k = 1; k <= 6; ++k)
            {
                int tr = tuning->rowForFrequency (f * k);
                double ty = (H - 1 - tr) + 0.5;
                rectStamp (cx, ty, gains[k - 1]);
            }
            break;
        }

        case BrushType::Attack:
        {
            const int len = st.width * 6;
            for (int y = (int) std::floor (cy - hh); y < (int) std::ceil (cy + hh); ++y)
            {
                double rowFrac = H > 1 ? (double) (H - 1 - y) / (H - 1) : 0;
                double tau = std::max (1.0, st.width * 1.5 * (1.0 - 0.7 * rowFrac));   // upper pixels fade faster
                for (int i = 0; i < len; ++i)
                    put ((int) std::floor (cx) + i, y, (float) std::exp (-i / tau), sr, sg);
            }
            break;
        }

        case BrushType::Smooth:
        {
            if (layer < 0) break;
            Layer& L = canvas->layers[(size_t) layer];
            Rect r { (int) std::floor (cx - hw) , (int) std::floor (cy - hh - 1), (int) std::ceil (cx + hw), (int) std::ceil (cy + hh + 1) };
            ProcessContext ctx;
            applyProcess (L, r, Process::Blur, ctx);
            mark (r.x0, r.y0, r.x1, r.y1);
            break;
        }

        case BrushType::Spray:
        {
            std::uniform_real_distribution<double> u (-1.0, 1.0), a (0.2, 1.0);
            int n = std::max (1, st.width * st.height / 6);
            for (int i = 0; i < n; ++i)
            {
                double dx = u (rng), dy = u (rng);
                if (dx * dx + dy * dy > 1) continue;
                put ((int) std::floor (cx + dx * hw), (int) std::floor (cy + dy * hh), (float) a (rng), sr, sg);
            }
            break;
        }

        case BrushType::Decay:
        {
            if (layer < 0) break;
            const int len = st.width * 6;
            for (int y = (int) std::floor (cy - hh); y < (int) std::ceil (cy + hh); ++y)
            {
                int x0 = (int) std::floor (cx);
                if (y < 0 || y >= H || x0 < 0 || x0 >= W) continue;
                float vr = planeR().at (x0, y), vg = planeG().at (x0, y);
                for (int i = 1; i < len && x0 + i < W; ++i)
                {
                    float k = (float) std::exp (-3.0 * i / len);
                    planeR().at (x0 + i, y) = std::max (planeR().at (x0 + i, y), vr * k);
                    planeG().at (x0 + i, y) = std::max (planeG().at (x0 + i, y), vg * k);
                }
                mark (x0, y, std::min (W, x0 + len), y + 1);
            }
            break;
        }

        case BrushType::Note:
        {
            const int gx = std::max (1, st.gridX);
            int cell = (int) std::floor (cx / gx);
            int rowY = (int) std::floor (cy);
            int key = cell * 100000 + rowY;
            if (key == lastNoteCell) break;
            lastNoteCell = key;
            for (int x = cell * gx; x < cell * gx + gx; ++x)
                for (int y = rowY - (st.height - 1) / 2; y <= rowY + st.height / 2; ++y)
                    put (x, y, 1.0f, sr, sg);
            break;
        }

        case BrushType::Line:
            for (int y = (int) std::floor (cy - hh); y < (int) std::ceil (cy + hh); ++y)
                for (int x = 0; x < W; ++x) put (x, y, 1.0f, sr, sg);
            break;

        case BrushType::Smear:
        case BrushType::SmearBrighter:
        {
            int dx = (int) std::lround (cx - lastX), dy = (int) std::lround (cy - lastY);
            if (dx == 0 && dy == 0) break;
            const bool brighter = st.type == BrushType::SmearBrighter;
            const int bx0 = (int) std::floor (cx - hw), by0 = (int) std::floor (cy - hh);
            const int bw = (int) std::ceil (cx + hw) - bx0, bh = (int) std::ceil (cy + hh) - by0;
            std::vector<float> sa ((size_t) (bw * bh)), sb ((size_t) (bw * bh));
            for (int j = 0; j < bh; ++j) for (int i = 0; i < bw; ++i)
            {
                sa[(size_t) (j * bw + i)] = planeR().get (bx0 + i - dx, by0 + j - dy);
                sb[(size_t) (j * bw + i)] = planeG().get (bx0 + i - dx, by0 + j - dy);
            }
            for (int j = 0; j < bh; ++j)
                for (int i = 0; i < bw; ++i)
                {
                    int x = bx0 + i, y = by0 + j;
                    if (x < 0 || y < 0 || x >= W || y >= H) continue;
                    float a = sa[(size_t) (j * bw + i)], b = sb[(size_t) (j * bw + i)];
                    float& R = planeR().at (x, y); float& G = planeG().at (x, y);
                    if (brighter) { R = std::max (R, a); G = std::max (G, b); }
                    else { R = 0.5f * (R + a); G = 0.5f * (G + b); }
                    if (! canvas->isStereo()) G = R;
                    mark (x, y, x + 1, y + 1);
                }
            break;
        }

        case BrushType::Clone:
        {
            int x0 = (int) std::floor (cx - hw), y0 = (int) std::floor (cy - hh);
            for (int j = 0; j < clonePatch.height(); ++j)
                for (int i = 0; i < clonePatch.width(); ++i)
                    put (x0 + i, y0 + j, 1.0f, clonePatch.r.at (i, j), clonePatch.g.at (i, j));
            break;
        }

        default: break;
    }
}

} // namespace ps
