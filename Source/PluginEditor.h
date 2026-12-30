#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include "PluginProcessor.h"
#include "VintageUI.h"
#include "RatingUI.h"
#include "BlindTest.h"
#include "NamData.h"
#include "BoxFit.h"
#include "MicView.h"
#include "Tidy.h"
#include "SwapPanel.h"

namespace atlas
{
using EntryPtr = std::shared_ptr<const IrEntry>;
const juce::Colour colourA { 0xffff7a5c }, colourB { 0xff9ddc62 }, colourMix { 0xfff6ead0 }, colourHover { 0xff8fc7e8 }, colourSong { 0xff5f9ec4 }, colourOld { 0xffc79be0 };

//==============================================================================
// Das große Sichtfenster: Kurve (mit ziehbaren EQ-Punkten), Impuls oder Karte aller IRs
class Display : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum Mode { curve = 0, impulse, map, microphone };

    Display (AtlasAudioProcessor& p, VintageLookAndFeel& l) : proc (p), lnf (l) {}

    void setMode (Mode m) { mode = m; hoverHandle = dragHandle = -1; hoverDot = nullptr; repaint(); }
    Mode getMode() const { return mode; }
    void setView (AtlasAudioProcessor::View v) { view = std::move (v); repaint(); }
    void setEntries (std::vector<EntryPtr> e);
    // Beim Ordnen nach „Passt in den Mix“: Spektrum des Songs und der Gitarre mit dieser Box, im selben Maßstab
    void setMix (std::optional<irtools::Curve> song, std::optional<irtools::Curve> guitar) { mixCurve = song; guitarCurve = guitar; repaint(); }
    void setPreview (EntryPtr e) { if (e != preview) { preview = e; repaint(); } }
    std::function<void (EntryPtr)> onPick;
    std::function<juce::Colour (const IrEntry&)> dotColour;          // gesetzt = Punkte danach färben („Passt zum Amp“)

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Point<float> dotPosition (float bright, float body) const;
    juce::Point<float> handlePosition (int h) const;    // 0–3 EQ-Punkte, 4 Low Cut, 5 High Cut

private:
    static constexpr int numHandles = 6;
    static constexpr float topDb = 18.0f, bottomDb = -42.0f;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (10.0f).withTrimmedLeft (28.0f).withTrimmedBottom (18.0f); }
    float xFor (double f) const { const auto r = plot(); return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }
    double freqAt (float x) const { const auto r = plot(); return 20.0 * std::pow (1000.0, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth())); }
    float yFor (float db) const { const auto r = plot(); return r.getY() + r.getHeight() * (topDb - db) / (topDb - bottomDb); }
    float dbAt (float y) const { const auto r = plot(); return topDb - (y - r.getY()) / r.getHeight() * (topDb - bottomDb); }
    float xForMs (float ms) const { const auto r = plot(); return r.getX() + r.getWidth() * std::sqrt (juce::jlimit (0.0f, 1.0f, ms / 500.0f)); }

    juce::Path curvePath (const irtools::Curve&) const;
    void paintCurve (juce::Graphics&);
    void paintImpulse (juce::Graphics&);
    void paintMap (juce::Graphics&);
    int handleAt (juce::Point<float>) const;
    EntryPtr dotAt (juce::Point<float>) const;
    juce::RangedAudioParameter* param (const juce::String& id) const { return proc.apvts.getParameter (id); }
    static void setParam (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); }
    std::vector<juce::RangedAudioParameter*> dragParams (int handle) const;
    bool editOn() const { return proc.value ("edit") > 0.5f; }

    AtlasAudioProcessor& proc;
    VintageLookAndFeel& lnf;
    Mode mode = curve;
    AtlasAudioProcessor::View view;
    std::vector<EntryPtr> entries;
    EntryPtr preview, hoverDot;
    std::optional<irtools::Curve> mixCurve, guitarCurve;
    float minX = -10, maxX = 10, minY = -10, maxY = 10;
    int hoverHandle = -1, dragHandle = -1;
};
} // namespace atlas

//==============================================================================
class AtlasAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  public juce::FileDragAndDropTarget,
                                  private juce::ListBoxModel,
                                  private juce::Timer
{
public:
    explicit AtlasAudioProcessorEditor (AtlasAudioProcessor&);
    ~AtlasAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    void setMode (atlas::Display::Mode);
    void refresh();                       // auch für Tests
    int getNumRows() override { return (int) rows.size(); }

    void setFilter (kb::RatingFilter);               // auch für Tests
    kb::BlindTest& getBlindTest() { return blind; }
private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    struct Knob { juce::Slider slider; juce::String name; std::unique_ptr<SliderAttachment> attachment; };

    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override { pick (row); }
    juce::String getNameForRow (int r) override { return juce::isPositiveAndBelow (r, (int) rows.size()) ? rows[(size_t) r]->name : juce::String(); }

    void addKnob (const juce::String& id, const juce::String& name);
    void setupSwitch (juce::ToggleButton&, const juce::String& id, const juce::String& on, const juce::String& off);
    void setupButton (juce::TextButton&, const juce::String& text, std::function<void()>);
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void timerCallback() override;
    void rate (int row);
    void setupBlindTest();
    void rowMenu (int row);
    kb::BlindItem blindItem (const atlas::EntryPtr&) const;
    void updateBlindButton();
    void updateRows();
    void updateMixView();
    bool findAmp();                       // Messwerte des zuletzt in Duo, Kompass oder Kanalzug geladenen Amps holen
    void pick (int row);
    void pick (atlas::EntryPtr);
    void step (int delta);
    void setTarget (int slot);
    void chooseFolder();
    void setFolder (const juce::File&);
    void exportIr();
    void addStation();
    void findSeries();
    void saveSeries();
    void openSeries (const juce::File&);
    void say (const juce::String&);
    void resetEdits();
    void renderTextures();
    void drawEngraved (juce::Graphics&, const juce::String&, juce::Rectangle<float>, juce::Font, juce::Justification);
    void drawPlate (juce::Graphics&, int slot);

    AtlasAudioProcessor& proc;
    VintageLookAndFeel lnf;
    AtlasAudioProcessor::View view;
    std::vector<atlas::EntryPtr> all, rows;
    juce::File amp;
    irtools::Curve ampCurve {};
    std::unique_ptr<mixfit::Judge> judge;   // gesetzt, solange nach dem Mix geordnet wird
    bool ampHasCab = false;
    int target = 0, libVersion = -1, viewVersion = -1, lastDone = -1;
    bool wasScanning = false;
    juce::String status;
    int statusTicks = 0;

    juce::TextButton folderBtn, favBtn, prevBtn, nextBtn, exportBtn, resetBtn;
    juce::TextButton tidyBtn, blindBtn;
    std::array<juce::TextButton, 4> modeBtns;
    std::array<juce::TextButton, 2> clearBtns;
    juce::TextEditor search;
    juce::ComboBox sortBox;
    kb::RatingFilter filter;
    kb::RatingPopup ratingPopup { lnf };
    juce::ListBox list { {}, this };
    atlas::Display display;
    atlas::MicView micView { proc, lnf };
    atlas::SwapPanel swapPanel { proc, lnf };
    kb::Tidy tidy { lnf };
    kb::BlindTest blind { lnf };
    std::array<juce::File, 2> blindBefore;                           // was vor dem Blindtest in den Fächern lag
    int blindMode = 0;
    std::vector<atlas::EntryPtr> tidyList;
    int hiddenCount = 0;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::ToggleButton editSwitch, minSwitch, phaseSwitch;
    std::vector<std::unique_ptr<ButtonAttachment>> attachments;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };
    VuMeter vuLeft { lnf, "L" }, vuRight { lnf, "R" };

    juce::Rectangle<int> faceplate, libArea, workArea, countArea, infoArea;
    std::array<juce::Rectangle<int>, 2> plates;
    juce::Image tolexImage, faceplateImage;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AtlasAudioProcessorEditor)
};
