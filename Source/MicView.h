#pragma once

#include "PluginProcessor.h"
#include "VintageUI.h"

namespace atlas
{
// Mikrofonfahrt bauen und anhören: Stationen auf einer Strecke, dazwischen wandert der Klang stufenlos
class MicView : public juce::Component, private juce::Timer
{
public:
    MicView (AtlasAudioProcessor&, VintageLookAndFeel&);
    ~MicView() override { stopTimer(); }

    std::function<void()> onAdd, onFind, onSave;                     // jetzigen Klang als Station, Reihe suchen, sichern
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void visibilityChanged() override { if (isVisible()) { refresh(); startTimerHz (30); } else stopTimer(); }

private:
    void timerCallback() override;
    void setPosition (float x);
    void stationMenu (int);
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (12.0f).withTrimmedTop (42.0f).withTrimmedBottom (112.0f).withTrimmedLeft (26.0f); }
    juce::Rectangle<float> track() const { return getLocalBounds().toFloat().reduced (70.0f, 12.0f).removeFromBottom (74.0f); }
    float stationX (int i) const { const auto t = track(); const int n = (int) series.stations.size(); return n < 2 ? t.getCentreX() : t.getX() + t.getWidth() * (float) i / (float) (n - 1); }

    AtlasAudioProcessor& proc;
    VintageLookAndFeel& lnf;
    mic::Series series;
    std::vector<irtools::Curve> curves;
    irtools::Curve now {};
    juce::TextButton addBtn, findBtn, clearBtn, saveBtn;
    int seen = -1;
    float shown = -1;
    bool dragging = false;
};
} // namespace atlas
