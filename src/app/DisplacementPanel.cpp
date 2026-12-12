#include "DisplacementPanel.h"

namespace { const int gridId = 100, fileId = 101; }

DisplacementPanel::DisplacementPanel (Document& d) : doc (d)
{
    for (int i = 0; i < (int) ps::DisplacementMap::NumMaps; ++i)
        source.addItem (ps::displacementMapName ((ps::DisplacementMap) i), i + 1);
    source.addSeparator();
    source.addItem ("Grid layer (blue)", gridId);
    source.addItem ("Image file", fileId);
    source.setSelectedId (1, juce::dontSendNotification);
    source.onChange = [this] { updateMap(); };

    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Displacement map image (grey = no movement)", juce::File(), "*.png;*.jpg;*.jpeg;*.gif");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto img = juce::ImageFileFormat::loadFrom (fc.getResult());
            if (! img.isValid()) return;
            fileMap.resize (img.getWidth(), img.getHeight());
            for (int y = 0; y < img.getHeight(); ++y)
                for (int x = 0; x < img.getWidth(); ++x)
                    fileMap.at (x, y) = img.getPixelAt (x, y).getPerceivedBrightness();
            source.setSelectedId (fileId);
            updateMap();
        });
    };

    amountX.slider.setValue (0.0, juce::dontSendNotification);
    amountY.slider.setValue (3.0, juce::dontSendNotification);
    antiAlias.setToggleState (true, juce::dontSendNotification);
    applyBtn.onClick = [this]
    {
        updateMap();
        if (map.w > 0)
            doc.applyDisplacement (map, (float) amountX.slider.getValue(), (float) amountY.slider.getValue(), antiAlias.getToggleState());
    };
    help.setText ("Grey = no movement. White moves notes up / later, black down / earlier. "
                  "Applies to the selection (or the whole layer). Undo with Cmd/Ctrl+Z.", juce::dontSendNotification);
    help.setFont (juce::FontOptions (12.0f));
    help.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    help.setJustificationType (juce::Justification::topLeft);

    for (juce::Component* c : std::initializer_list<juce::Component*> { &source, &loadBtn, &applyBtn, &amountX, &amountY, &antiAlias, &help })
        addAndMakeVisible (c);
    updateMap();
    setSize (420, 330);
}

void DisplacementPanel::updateMap()
{
    const int id = source.getSelectedId();
    if (id == gridId) map = doc.canvas.grid;
    else if (id == fileId) map = fileMap;
    else map = ps::makeDisplacementMap ((ps::DisplacementMap) (id - 1));

    preview = {};
    if (map.w > 0 && map.h > 0)
    {
        preview = juce::Image (juce::Image::RGB, map.w, map.h, false);
        for (int y = 0; y < map.h; ++y)
            for (int x = 0; x < map.w; ++x)
                preview.setPixelAt (x, y, juce::Colour::greyLevel (juce::jlimit (0.0f, 1.0f, map.at (x, y))));
    }
    applyBtn.setEnabled (map.w > 0);
    repaint();
}

void DisplacementPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff202328));
    g.setColour (juce::Colour (0xff111316)); g.fillRect (previewArea);
    if (preview.isValid()) g.drawImage (preview, previewArea.toFloat(), juce::RectanglePlacement::stretchToFit);
    else { g.setColour (juce::Colours::grey); g.drawText ("load an image", previewArea, juce::Justification::centred); }
    g.setColour (juce::Colours::grey); g.drawRect (previewArea);
}

void DisplacementPanel::resized()
{
    auto b = getLocalBounds().reduced (10);
    auto row = b.removeFromTop (24);
    loadBtn.setBounds (row.removeFromRight (100)); row.removeFromRight (6);
    source.setBounds (row);
    b.removeFromTop (8);
    previewArea = b.removeFromTop (110);
    b.removeFromTop (8);
    amountX.setBounds (b.removeFromTop (24));
    amountY.setBounds (b.removeFromTop (24));
    antiAlias.setBounds (b.removeFromTop (24));
    b.removeFromTop (4);
    applyBtn.setBounds (b.removeFromBottom (26).removeFromRight (110));
    help.setBounds (b);
}
