// Preset libraries: folders of .pxs projects. A preset stores the whole sound
// picture: image, instrument (with samples), tuning, tempo and amplitude map.
//
//   <user settings>/Pictosynth/Presets/<Library>/<Preset>.pxs
//   macOS:   ~/Library/Application Support/Pictosynth/Presets
//   Windows: %APPDATA%\Pictosynth\Presets
//   Linux:   ~/.config/Pictosynth/Presets
#pragma once
#include <JuceHeader.h>
#include "Document.h"

class PresetLibrary
{
public:
    explicit PresetLibrary (juce::File root = defaultRoot());
    static juce::File defaultRoot();

    juce::File getRoot() const { return root; }
    juce::StringArray getLibraries() const;
    juce::String getLibrary() const { return library; }
    void setLibrary (const juce::String& name);                 // created if missing
    juce::File libraryFolder() const { return root.getChildFile (library); }

    juce::Array<juce::File> getPresets() const;                 // sorted by name
    int indexOf (const juce::File& f) const;
    juce::File neighbour (const juce::File& current, int delta) const;   // wraps around

    juce::File addPreset (Document& doc, const juce::String& name, juce::String& error);  // unique file name
    bool savePreset (Document& doc, const juce::File& f, juce::String& error);
    bool deletePreset (const juce::File& f);

    static constexpr const char* factoryName = "Factory";
    int installFactoryPresets (bool overwrite);                  // returns number written
    static int numFactoryPresets();
    static juce::String buildFactoryPreset (int index, Document& doc);   // fills doc, returns the name

private:
    juce::File root;
    juce::String library { factoryName };
};
