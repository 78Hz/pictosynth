// The painting surface. Lives inside a Viewport; size = picture size x zoom.
#pragma once
#include <JuceHeader.h>
#include "Document.h"

class CanvasView : public juce::Component
{
public:
    explicit CanvasView (Document& d);

    void setZoom (float zx, float zy);
    float getZoomX() const { return zoomX; }
    float getZoomY() const { return zoomY; }
    void pictureChanged();                 // rebuild the whole display image
    void setPlayhead (double column, bool visible);

    ps::BrushSettings brush;
    bool selectTool = false;
    bool showBeatLines = true, showOctaveLines = true;

    std::function<void (int x, int y, bool inside)> onHover;
    std::function<void()> onLiveEdit;          // picture modified during a stroke
    std::function<void()> onSelectionChanged;
    std::function<void (float r, float g)> onPickColour;  // eyedropper (alt-click)
    std::function<void (float zx, float zy, juce::Point<int> anchor)> onZoomRequest;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void updateImage (ps::Rect r);
    juce::Point<double> toPicture (juce::Point<float> p) const;
    juce::Rectangle<float> toScreen (const ps::Rect& r) const;

    Document& doc;
    juce::Image image;
    float zoomX = 2.0f, zoomY = 6.0f;
    ps::Painter painter;
    bool painting = false, selecting = false;
    juce::Point<int> selStart;
    double playhead = 0; bool playheadVisible = false;
    juce::Point<int> hoverPixel { -1, -1 };
};
