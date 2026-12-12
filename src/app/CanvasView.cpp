#include "CanvasView.h"

CanvasView::CanvasView (Document& d) : doc (d)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
    pictureChanged();
}

void CanvasView::setZoom (float zx, float zy)
{
    zoomX = juce::jlimit (0.125f, 32.0f, zx);
    zoomY = juce::jlimit (0.25f, 64.0f, zy);
    setSize (juce::roundToInt (doc.canvas.width() * zoomX), juce::roundToInt (doc.canvas.height() * zoomY));
    repaint();
}

void CanvasView::pictureChanged()
{
    const int w = doc.canvas.width(), h = doc.canvas.height();
    if (! image.isValid() || image.getWidth() != w || image.getHeight() != h)
        image = juce::Image (juce::Image::RGB, w, h, false);
    updateImage ({ 0, 0, w, h });
    setSize (juce::roundToInt (w * zoomX), juce::roundToInt (h * zoomY));
    repaint();
}

void CanvasView::updateImage (ps::Rect r)
{
    r = r.clippedTo (doc.canvas.width(), doc.canvas.height());
    if (r.isEmpty()) return;
    juce::Image::BitmapData bd (image, r.x0, r.y0, r.width(), r.height(), juce::Image::BitmapData::writeOnly);
    const bool stereo = doc.canvas.isStereo();
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x)
        {
            float R = 0, G = 0;
            for (auto& L : doc.canvas.layers)
                if (L.visible) { R = std::max (R, L.r.at (x, y)); G = std::max (G, L.g.at (x, y)); }
            float B = doc.canvas.grid.at (x, y);
            juce::Colour c = stereo ? juce::Colour::fromFloatRGBA (R, G, B, 1.0f)
                                    : juce::Colour::fromFloatRGBA (std::max (R, B * 0.25f), std::max (R, B * 0.25f), std::max (R, B), 1.0f);
            bd.setPixelColour (x - r.x0, y - r.y0, c);
        }
}

void CanvasView::setPlayhead (double column, bool visible)
{
    auto oldX = (float) (playhead * zoomX);
    playhead = column; playheadVisible = visible;
    auto newX = (float) (playhead * zoomX);
    repaint (juce::Rectangle<float> (std::min (oldX, newX) - 2, 0, std::fabs (newX - oldX) + 4, (float) getHeight()).toNearestInt());
}

juce::Point<double> CanvasView::toPicture (juce::Point<float> p) const
{
    return { p.x / zoomX, p.y / zoomY };
}

juce::Rectangle<float> CanvasView::toScreen (const ps::Rect& r) const
{
    return { r.x0 * zoomX, r.y0 * zoomY, r.width() * zoomX, r.height() * zoomY };
}

void CanvasView::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (image, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);

    const auto clip = g.getClipBounds();
    const int W = doc.canvas.width(), H = doc.canvas.height();

    // Beat / measure lines
    if (showBeatLines && zoomX * doc.timeBase.pixelsPerBeat >= 6)
    {
        const int ppb = std::max (1, doc.timeBase.pixelsPerBeat);
        const int ppm = ppb * std::max (1, doc.timeBase.beatsPerMeasure);
        for (int x = (int) (clip.getX() / zoomX) / ppb * ppb; x <= W && x * zoomX <= clip.getRight(); x += ppb)
        {
            g.setColour (juce::Colours::white.withAlpha (x % ppm == 0 ? 0.22f : 0.08f));
            g.drawVerticalLine (juce::roundToInt (x * zoomX), (float) clip.getY(), (float) clip.getBottom());
        }
    }
    // Octave lines with note labels at the visible left edge
    if (showOctaveLines)
    {
        g.setFont (juce::FontOptions (11.0f));
        for (int row = 0; row < H; ++row)
        {
            if (! doc.tuning.isOctaveRow (row)) continue;
            float y = (doc.canvas.rowToY (row) + 1) * zoomY;
            if (y < clip.getY() - 12 || y > clip.getBottom() + 12) continue;
            g.setColour (juce::Colours::lightblue.withAlpha (0.25f));
            g.drawHorizontalLine (juce::roundToInt (y), (float) clip.getX(), (float) clip.getRight());
            if (zoomY >= 2)
            {
                double hz = doc.tuning.frequencyForRow (row);
                g.setColour (juce::Colours::lightblue.withAlpha (0.8f));
                g.drawText (juce::String (ps::Tuning::noteName (hz)), clip.getX() + 3, juce::roundToInt (y) - 13, 60, 12,
                            juce::Justification::left);
            }
        }
    }
    // Hover pixel outline
    if (hoverPixel.x >= 0 && zoomX >= 3 && zoomY >= 3)
    {
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.drawRect (juce::Rectangle<float> (hoverPixel.x * zoomX, hoverPixel.y * zoomY, zoomX, zoomY), 1.0f);
    }
    // Selection
    if (! doc.selection.isEmpty())
    {
        auto r = toScreen (doc.selection);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (r);
        juce::Path p; p.addRectangle (r);
        juce::PathStrokeType st (1.0f);
        const float dashes[] = { 4.0f, 3.0f };
        juce::Path dashed; st.createDashedStroke (dashed, p, dashes, 2);
        g.setColour (juce::Colours::white);
        g.fillPath (dashed);
    }
    if (playheadVisible)
    {
        g.setColour (juce::Colours::orange);
        g.drawVerticalLine (juce::roundToInt (playhead * zoomX), (float) clip.getY(), (float) clip.getBottom());
    }
}

void CanvasView::mouseDown (const juce::MouseEvent& e)
{
    auto p = toPicture (e.position);
    const int px = (int) std::floor (p.x), py = (int) std::floor (p.y);

    if (e.mods.isAltDown() && ! selectTool)   // eyedropper
    {
        if (auto* L = doc.activeLayerPtr())
            if (px >= 0 && py >= 0 && px < doc.canvas.width() && py < doc.canvas.height() && onPickColour)
                onPickColour (L->r.at (px, py), L->g.at (px, py));
        return;
    }

    if (selectTool || e.mods.isRightButtonDown())
    {
        selecting = true;
        selStart = { juce::jlimit (0, doc.canvas.width(), px), juce::jlimit (0, doc.canvas.height(), py) };
        doc.selection = {};
        repaint();
        return;
    }

    doc.pushUndo();
    painting = true;
    auto b = brush;
    // Shift = constrain horizontally (handled in drag); the tool grid can also be forced on with Cmd/Ctrl.
    if (e.mods.isCommandDown()) b.snapToGrid = true;
    painter.begin (doc.canvas, doc.canvas.activeLayer, doc.tuning, b, p.x, p.y);
    updateImage (painter.takeDirty());
    repaint();
    if (onLiveEdit) onLiveEdit();
}

void CanvasView::mouseDrag (const juce::MouseEvent& e)
{
    auto p = toPicture (e.position);
    if (selecting)
    {
        int px = juce::jlimit (0, doc.canvas.width(), (int) std::round (p.x));
        int py = juce::jlimit (0, doc.canvas.height(), (int) std::round (p.y));
        doc.selection = { std::min (selStart.x, px), std::min (selStart.y, py), std::max (selStart.x, px), std::max (selStart.y, py) };
        if (doc.selection.width() > 0 && doc.selection.height() == 0) doc.selection.y1 = doc.selection.y0 + 1;
        repaint();
        if (onSelectionChanged) onSelectionChanged();
        return;
    }
    if (! painting) return;
    if (e.mods.isShiftDown())   // constrain horizontally: keep the pitch row of the mouse-down
        p.y = toPicture (e.mouseDownPosition).y;
    painter.drag (p.x, p.y);
    auto d = painter.takeDirty();
    updateImage (d);
    repaint (toScreen (d).expanded (2).toNearestInt());
    if (onLiveEdit) onLiveEdit();
    mouseMove (e);
}

void CanvasView::mouseUp (const juce::MouseEvent&)
{
    if (selecting)
    {
        selecting = false;
        if (doc.selection.width() < 1) doc.selection = {};
        repaint();
        if (onSelectionChanged) onSelectionChanged();
        return;
    }
    if (painting)
    {
        painting = false;
        painter.end();
        doc.changed();
    }
}

void CanvasView::mouseMove (const juce::MouseEvent& e)
{
    auto p = toPicture (e.position);
    juce::Point<int> px ((int) std::floor (p.x), (int) std::floor (p.y));
    bool inside = px.x >= 0 && px.y >= 0 && px.x < doc.canvas.width() && px.y < doc.canvas.height();
    if (px != hoverPixel)
    {
        auto old = hoverPixel;
        hoverPixel = inside ? px : juce::Point<int> (-1, -1);
        repaint (juce::Rectangle<float> (old.x * zoomX - 1, old.y * zoomY - 1, zoomX + 2, zoomY + 2).toNearestInt());
        repaint (juce::Rectangle<float> (px.x * zoomX - 1, px.y * zoomY - 1, zoomX + 2, zoomY + 2).toNearestInt());
    }
    if (onHover) onHover (px.x, px.y, inside);
}

void CanvasView::mouseExit (const juce::MouseEvent&)
{
    hoverPixel = { -1, -1 };
    repaint();
    if (onHover) onHover (-1, -1, false);
}

void CanvasView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        float f = w.deltaY > 0 ? 1.25f : 0.8f;
        if (onZoomRequest)
        {
            if (e.mods.isShiftDown()) onZoomRequest (zoomX, zoomY * f, e.getPosition());
            else onZoomRequest (zoomX * f, e.mods.isAltDown() ? zoomY : zoomY * f, e.getPosition());
        }
        return;
    }
    Component::mouseWheelMove (e, w);   // let the viewport scroll
}
