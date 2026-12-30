#pragma once

// Frontplatte im Kopf, zwei Hälften: links „Box tauschen“, rechts „Passt in den Mix“

#include "PluginProcessor.h"
#include "HeaderPlate.h"

namespace atlas
{
class SwapPanel : public HeaderPlate, private juce::Timer
{
public:
    SwapPanel (AtlasAudioProcessor&, VintageLookAndFeel&);
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool isMixSide (juce::Point<int> p) const { return p.x > getWidth() / 2; }
    std::function<void()> onSortByMix;                               // Liste nach „Passt in den Mix“ ordnen
    std::function<void()> onChange;
    std::function<irtools::Buf (int slot, double& rate, juce::String& name)> getSlotIr;
    juce::TextButton hearBtn, hearMixBtn, fileBtn;                   // öffentlich für Tests

private:
    void timerCallback() override;
    void paintPlate (juce::Graphics&) override;
    void oldMenu();
    void mixMenu();
    void chooseMix();
    juce::String oldText (juce::String& below) const, mixText (juce::String& below) const;
    void press (AtlasAudioProcessor::Hearing);

    AtlasAudioProcessor& proc;
    juce::ToggleButton onSwitch;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attach;
    juce::Rectangle<int> oldStrip, mixStrip;
    std::unique_ptr<juce::FileChooser> chooser;
    int lastVersion = -1;
    bool busy = false;
    float shown = 0;
};
} // namespace atlas
