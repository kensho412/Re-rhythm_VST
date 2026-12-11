#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "TerrainView.h"

namespace TriColours
{
const juce::Colour bg       { 0xff0b0c0f };
const juce::Colour panel    { 0xff15171c };
const juce::Colour text     { 0xffd8dce4 };
const juce::Colour dim      { 0xff7c8290 };
const juce::Colour ball     { 0xffe9ff00 };   // TD constant1
const juce::Colour orbit    { 0xff00bbff };   // TD constant2
const juce::Colour line     { 0xff7f97ff };   // TD constant3
const juce::Colour seg[3]   { juce::Colour (0xffff9d2e), juce::Colour (0xff38e08f), juce::Colour (0xffff4fa3) };
}

//==============================================================================
// Top-down triangle pad: click/drag to choose where the ball is dropped.
class DropPad : public juce::Component, private juce::Timer
{
public:
    explicit DropPad (TriSystemProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void renderBackground (float scale);
    juce::Rectangle<float> square() const;
    juce::Point<float> toPad (float x, float z) const;
    void setFromMouse (juce::Point<float>);

    TriSystemProcessor& proc;
    juce::RangedAudioParameter* px;
    juce::RangedAudioParameter* pz;
    std::array<float, tri::MAP * tri::MAP> map {};
    juce::Image thumb { juce::Image::RGB, tri::MAP, tri::MAP, true };
    juce::Image background;          // black + terrain thumbnail + triangle, at screen resolution
    bool backgroundDirty = true;
    std::array<float, 8> lastDynamic {};   // ball, orbit, drop, segment, active
};

//==============================================================================
// World map with one marker per country and, next to it, a card listing every participant group
// of that country with a check box. Any number of groups (also of the same country) can be on;
// the selected terrains are mixed with equal weight. Clicking a country name toggles all its groups.
class TerrainMap : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit TerrainMap (TriSystemProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

    // lon/lat window shown: the 15 countries plus sea around them for the group cards.
    static constexpr float lonMin = -175.0f, lonMax = 185.0f, latMin = -50.0f, latMax = 82.0f;

    struct Card { juce::Rectangle<float> bounds, title; int country; };
    struct Chip { juce::Rectangle<float> bounds; int map; };
    const std::vector<Chip>& getChips() const noexcept { return chips; }   // for tests
    const std::vector<Card>& getCards() const noexcept { return cards; }

private:
    void timerCallback() override;
    juce::Point<float> project (float lon, float lat) const;
    int hitTarget (juce::Point<float>) const;   // map index of a group row, 1000 + country for a name, -1
    int selectedIn (int country) const;
    void clearAll();

    TriSystemProcessor& proc;
    juce::Rectangle<float> mapArea;
    juce::Path land;
    std::vector<Card> cards;
    std::vector<Chip> chips;
    TerrainBank::Selection shown = ~(TerrainBank::Selection) 0;
    int hover = -1;
    float markerR = 7.0f, fontH = 11.0f;
    juce::TextButton clearButton { "clear" };
    juce::Label summary;
};

//==============================================================================
// Keyboard that assigns the clicked key to the selected corner instead of playing it.
class CornerKeyboard : public juce::MidiKeyboardComponent
{
public:
    CornerKeyboard (juce::MidiKeyboardState& s) : MidiKeyboardComponent (s, horizontalKeyboard) {}

    std::function<void (int)> onKeyClicked;
    std::array<int, 3> notes { 60, 64, 67 };
    std::array<bool, 3> enabled { true, true, true };
    std::array<float, 3> flash {};

protected:
    bool mouseDownOnKey (int note, const juce::MouseEvent&) override
    {
        if (onKeyClicked) onKeyClicked (note);
        return false;
    }
    bool mouseDraggedToKey (int, const juce::MouseEvent&) override { return false; }

    void drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                        juce::Colour lineColour, juce::Colour textColour) override
    {
        MidiKeyboardComponent::drawWhiteNote (note, g, area, isDown, isOver, lineColour, textColour);
        overlay (note, g, area);
    }

    void drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                        juce::Colour fill) override
    {
        MidiKeyboardComponent::drawBlackNote (note, g, area, isDown, isOver, fill);
        overlay (note, g, area);
    }

private:
    void overlay (int note, juce::Graphics& g, juce::Rectangle<float> area)
    {
        int stack = 0;
        for (int i = 0; i < 3; ++i)
        {
            if (notes[(size_t) i] != note) continue;
            const auto c = TriColours::seg[i].withMultipliedAlpha (enabled[(size_t) i] ? 1.0f : 0.35f);
            g.setColour (c.withAlpha (0.35f + 0.65f * flash[(size_t) i]));
            g.fillRect (area.reduced (1.0f));
            g.setColour (c);
            auto r = area.removeFromBottom (area.getWidth()).reduced (2.0f).translated (0.0f, -stack * area.getWidth());
            g.fillEllipse (r);
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (r.getHeight() * 0.7f, juce::Font::bold));
            g.drawText (juce::String (i + 1), r, juce::Justification::centred);
            ++stack;
        }
    }
};

//==============================================================================
class TriSystemEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TriSystemEditor (TriSystemProcessor&);
    ~TriSystemEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void selectSlot (int);
    void assignNote (int note);

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    TriSystemProcessor& proc;
    juce::LookAndFeel_V4 lnf;

    TerrainView view;
    DropPad pad;
    juce::TextButton dropButton { "DROP" };
    juce::Label dropLabel;

    TerrainMap terrainMap;
    juce::TooltipWindow tooltips { this, 500 };
    juce::Label creditLabel;

    juce::ComboBox modeBox;
    juce::Slider divKnob, secondsKnob;
    juce::Label beatsLabel, secondsLabel;
    std::unique_ptr<ComboAtt> modeAtt;
    std::unique_ptr<SliderAtt> divAtt, secondsAtt;

    std::array<juce::TextButton, 3> slotButtons;
    std::array<juce::ToggleButton, 3> slotOn;
    std::vector<std::unique_ptr<ButtonAtt>> slotOnAtts;
    int selectedSlot = 0;

    juce::Slider velSlider, lenSlider, chSlider;
    juce::Label velLabel, lenLabel, chLabel;
    std::unique_ptr<SliderAtt> velAtt, lenAtt, chAtt;

    juce::Label statusLabel;
    juce::MidiKeyboardState kbState;
    CornerKeyboard keyboard { kbState };

    uint32_t lastEvent = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TriSystemEditor)
};
