#include "PluginEditor.h"

namespace
{
const char* const kSegNames[3] = { "A-J", "C-I", "B-H" };

juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3); }

void styleLabel (juce::Label& l, const juce::String& t)
{
    l.setText (t, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, TriColours::dim);
    l.setFont (juce::FontOptions (12.0f));
    l.setJustificationType (juce::Justification::centredLeft);
}

void styleKnob (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 18);
    s.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    s.setMouseDragSensitivity (220);
}

void styleSlider (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
}
} // namespace

//==============================================================================
DropPad::DropPad (TriSystemProcessor& p) : proc (p)
{
    px = p.apvts.getParameter (ParamID::dropX);
    pz = p.apvts.getParameter (ParamID::dropZ);
    startTimerHz (30);
}

juce::Rectangle<float> DropPad::square() const
{
    const auto b = getLocalBounds().toFloat().reduced (4.0f);
    const float s = juce::jmin (b.getWidth(), b.getHeight());
    return b.withSizeKeepingCentre (s, s);
}

juce::Point<float> DropPad::toPad (float x, float z) const
{
    const auto sq = square();
    return { sq.getX() + (x + 100.0f) / 200.0f * sq.getWidth(),
             sq.getY() + (z + 100.0f) / 200.0f * sq.getHeight() };
}

void DropPad::paint (juce::Graphics& g)
{
    const auto sq = square();
    g.setColour (juce::Colours::black);
    g.fillRect (sq);

    // terrain thumbnail from the live physics map
    proc.copyPhysicsMap (map);
    {
        juce::Image::BitmapData bd (thumb, juce::Image::BitmapData::writeOnly);
        for (int r = 0; r < tri::MAP; ++r)
            for (int c = 0; c < tri::MAP; ++c)
            {
                const float h = juce::jlimit (0.0f, 1.0f, map[(size_t) (r * tri::MAP + c)]);
                const auto v = (juce::uint8) juce::roundToInt (std::pow (h, 2.0f) * 200.0f);
                bd.setPixelColour (c, tri::MAP - 1 - r, juce::Colour (v, v, v));
            }
    }
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
    g.drawImage (thumb, sq);

    const auto A = toPad (tri::TA.x, tri::TA.z), B = toPad (tri::TB.x, tri::TB.z), C = toPad (tri::TC.x, tri::TC.z);
    juce::Path triPath;
    triPath.startNewSubPath (A); triPath.lineTo (B); triPath.lineTo (C); triPath.closeSubPath();
    g.setColour (TriColours::text.withAlpha (0.8f));
    g.strokePath (triPath, juce::PathStrokeType (1.2f));

    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("A", juce::Rectangle<float> (A.x - 16, A.y, 14, 14), juce::Justification::centred);
    g.drawText ("B", juce::Rectangle<float> (B.x + 2,  B.y, 14, 14), juce::Justification::centred);
    g.drawText ("C", juce::Rectangle<float> (C.x - 7,  C.y - 15, 14, 14), juce::Justification::centred);

    if (proc.vis.active.load())
    {
        const tri::V2 P { proc.vis.ballX.load(), proc.vis.ballZ.load() };
        const auto geo = tri::TriEngine::geometryFor (P);
        if (geo.valid)
        {
            const int cur = proc.vis.segment.load();
            for (int i = 0; i < 3; ++i)
            {
                g.setColour (TriColours::seg[i].withAlpha (i == cur ? 1.0f : 0.55f));
                g.drawLine ({ toPad (geo.start[i].x, geo.start[i].z), toPad (geo.end[i].x, geo.end[i].z) }, i == cur ? 2.5f : 1.5f);
            }
        }
        const auto b = toPad (P.x, P.z);
        g.setColour (TriColours::ball);
        g.fillEllipse (b.x - 4, b.y - 4, 8, 8);
        const auto o = toPad (proc.vis.orbitX.load(), proc.vis.orbitZ.load());
        g.setColour (TriColours::orbit);
        g.fillEllipse (o.x - 3.5f, o.y - 3.5f, 7, 7);
    }

    // drop target
    const auto d = tri::keepInside ({ px->convertFrom0to1 (px->getValue()), pz->convertFrom0to1 (pz->getValue()) });
    const auto dp = toPad (d.x, d.z);
    g.setColour (juce::Colours::white);
    g.drawEllipse (dp.x - 7, dp.y - 7, 14, 14, 1.5f);
    g.drawLine (dp.x - 11, dp.y, dp.x - 4, dp.y, 1.2f);
    g.drawLine (dp.x + 4, dp.y, dp.x + 11, dp.y, 1.2f);
    g.drawLine (dp.x, dp.y - 11, dp.x, dp.y - 4, 1.2f);
    g.drawLine (dp.x, dp.y + 4, dp.x, dp.y + 11, 1.2f);
}

void DropPad::setFromMouse (juce::Point<float> m)
{
    const auto sq = square();
    const float x = (m.x - sq.getX()) / sq.getWidth() * 200.0f - 100.0f;
    const float z = (m.y - sq.getY()) / sq.getHeight() * 200.0f - 100.0f;
    const auto q = tri::keepInside ({ x, z });   // only points on the triangle are allowed
    px->setValueNotifyingHost (px->convertTo0to1 (q.x));
    pz->setValueNotifyingHost (pz->convertTo0to1 (q.z));
}

void DropPad::mouseDown (const juce::MouseEvent& e)
{
    px->beginChangeGesture(); pz->beginChangeGesture();
    setFromMouse (e.position);
}

void DropPad::mouseDrag (const juce::MouseEvent& e) { setFromMouse (e.position); }

void DropPad::mouseUp (const juce::MouseEvent&)
{
    px->endChangeGesture(); pz->endChangeGesture();
}

//==============================================================================
TriSystemEditor::TriSystemEditor (TriSystemProcessor& p)
    : AudioProcessorEditor (p), proc (p), view (p), pad (p)
{
    lnf.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
    lnf.setColour (juce::ResizableWindow::backgroundColourId, TriColours::bg);
    lnf.setColour (juce::TextButton::buttonColourId, TriColours::panel);
    lnf.setColour (juce::Slider::thumbColourId, TriColours::orbit);
    lnf.setColour (juce::Slider::trackColourId, TriColours::line.withAlpha (0.6f));
    lnf.setColour (juce::ToggleButton::tickColourId, TriColours::orbit);
    setLookAndFeel (&lnf);

    addAndMakeVisible (view);
    addAndMakeVisible (pad);

    addAndMakeVisible (dropButton);
    dropButton.setColour (juce::TextButton::buttonColourId, TriColours::ball.withAlpha (0.25f));
    dropButton.onClick = [this] { proc.requestDrop(); };
    addAndMakeVisible (dropLabel);
    styleLabel (dropLabel, {});

    for (int i = 0; i < TerrainBank::numCountries; ++i)
    {
        auto& b = countryButtons[(size_t) i];
        b.setButtonText (TerrainBank::name (i));
        addAndMakeVisible (b);
        countryAtts.push_back (std::make_unique<ButtonAtt> (proc.apvts, ParamID::country (i), b));

        auto& cb = variantBoxes[(size_t) i];
        for (int v = 0; v < TerrainBank::numVariants (i); ++v)
            cb.addItem (TerrainBank::variantLabel (i, v), v + 1);
        cb.setEnabled (TerrainBank::numVariants (i) > 1);
        cb.setTooltip ("NM non-musicians / WM musicians (Western) / LM musicians (local) / "
                       "DA dancers / ST students / OL online");
        addAndMakeVisible (cb);
        variantAtts.push_back (std::make_unique<ComboAtt> (proc.apvts, ParamID::variant (i), cb));
    }
    creditLabel.setText ("Terrain: rhythm priors, Fig. 3b of Jacoby et al., Nat. Hum. Behav. 8, 846-877 (2024), CC BY 4.0",
                         juce::dontSendNotification);
    creditLabel.setFont (juce::FontOptions (10.0f));
    creditLabel.setColour (juce::Label::textColourId, TriColours::text.withAlpha (0.55f));
    addAndMakeVisible (creditLabel);

    modeBox.addItemList ({ "Tempo Sync", "Free (sec)" }, 1);
    addAndMakeVisible (modeBox);
    modeAtt = std::make_unique<ComboAtt> (proc.apvts, ParamID::syncMode, modeBox);

    // Dials attached to the host parameters, so they record/follow DAW automation.
    styleKnob (divKnob);     addAndMakeVisible (divKnob);
    styleKnob (secondsKnob); addAndMakeVisible (secondsKnob);
    divAtt = std::make_unique<SliderAtt> (proc.apvts, ParamID::syncDiv, divKnob);
    secondsAtt = std::make_unique<SliderAtt> (proc.apvts, ParamID::seconds, secondsKnob);
    secondsKnob.setTextValueSuffix (" s");
    styleLabel (beatsLabel, "SYNC");   addAndMakeVisible (beatsLabel);
    styleLabel (secondsLabel, "FREE"); addAndMakeVisible (secondsLabel);
    beatsLabel.setJustificationType (juce::Justification::centred);
    secondsLabel.setJustificationType (juce::Justification::centred);

    for (int i = 0; i < 3; ++i)
    {
        auto& sb = slotButtons[(size_t) i];
        sb.setClickingTogglesState (false);
        sb.onClick = [this, i] { selectSlot (i); };
        addAndMakeVisible (sb);

        auto& on = slotOn[(size_t) i];
        on.setButtonText ("on");
        addAndMakeVisible (on);
        slotOnAtts.push_back (std::make_unique<ButtonAtt> (proc.apvts, ParamID::noteOn (i), on));
    }

    styleSlider (velSlider); addAndMakeVisible (velSlider);
    styleSlider (lenSlider); addAndMakeVisible (lenSlider);
    styleSlider (chSlider);  addAndMakeVisible (chSlider);
    velAtt = std::make_unique<SliderAtt> (proc.apvts, ParamID::velocity, velSlider);
    lenAtt = std::make_unique<SliderAtt> (proc.apvts, ParamID::noteLen, lenSlider);
    chAtt  = std::make_unique<SliderAtt> (proc.apvts, ParamID::channel, chSlider);
    lenSlider.setTextValueSuffix (" ms");
    styleLabel (velLabel, "Velocity"); addAndMakeVisible (velLabel);
    styleLabel (lenLabel, "Length");   addAndMakeVisible (lenLabel);
    styleLabel (chLabel, "Channel");   addAndMakeVisible (chLabel);

    styleLabel (statusLabel, {});
    statusLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);

    keyboard.setAvailableRange (24, 107);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setOctaveForMiddleC (3);
    keyboard.onKeyClicked = [this] (int n) { assignNote (n); };
    addAndMakeVisible (keyboard);

    selectSlot (0);

    setResizable (true, true);
    setResizeLimits (1000, 760, 2600, 1800);
    setSize (1200, 860);
    startTimerHz (30);
}

TriSystemEditor::~TriSystemEditor()
{
    setLookAndFeel (nullptr);
}

void TriSystemEditor::selectSlot (int s)
{
    selectedSlot = s;
    for (int i = 0; i < 3; ++i)
    {
        auto& b = slotButtons[(size_t) i];
        const bool sel = i == s;
        b.setColour (juce::TextButton::buttonColourId, sel ? TriColours::seg[i].withAlpha (0.45f) : TriColours::panel);
        b.setColour (juce::TextButton::textColourOffId, sel ? juce::Colours::white : TriColours::seg[i]);
    }
}

void TriSystemEditor::assignNote (int note)
{
    auto* prm = proc.apvts.getParameter (ParamID::note (selectedSlot));
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (prm->convertTo0to1 ((float) note));
    prm->endChangeGesture();
    selectSlot ((selectedSlot + 1) % 3);   // step to the next corner for quick entry
}

void TriSystemEditor::timerCallback()
{
    bool kbDirty = false;
    for (int i = 0; i < 3; ++i)
    {
        const int n = (int) proc.apvts.getRawParameterValue (ParamID::note (i))->load();
        const bool on = proc.apvts.getRawParameterValue (ParamID::noteOn (i))->load() > 0.5f;
        if (keyboard.notes[(size_t) i] != n || keyboard.enabled[(size_t) i] != on) kbDirty = true;
        keyboard.notes[(size_t) i] = n;
        keyboard.enabled[(size_t) i] = on;
        slotButtons[(size_t) i].setButtonText (juce::String (i + 1) + "  " + kSegNames[i] + "   " + noteName (n));
    }

    const auto ec = proc.vis.eventCount.load();
    if (ec != lastEvent)
    {
        lastEvent = ec;
        const int s = proc.vis.lastEventSeg.load();
        if (s >= 0 && s < 3) keyboard.flash[(size_t) s] = 1.0f;
        kbDirty = true;
    }
    for (auto& f : keyboard.flash)
        if (f > 0.0f) { f = f < 0.02f ? 0.0f : f * 0.82f; kbDirty = true; }
    if (kbDirty) keyboard.repaint();

    const bool sync = proc.apvts.getRawParameterValue (ParamID::syncMode)->load() < 0.5f;
    divKnob.setEnabled (sync);   beatsLabel.setEnabled (sync);
    secondsKnob.setEnabled (! sync); secondsLabel.setEnabled (! sync);

    const float dx = proc.apvts.getRawParameterValue (ParamID::dropX)->load();
    const float dz = proc.apvts.getRawParameterValue (ParamID::dropZ)->load();
    dropLabel.setText ("drop  x " + juce::String (dx, 1) + "   z " + juce::String (dz, 1), juce::dontSendNotification);

    juce::String st;
    if (! proc.bank->isReady())            st = "loading terrains...";
    else if (! proc.vis.active.load())     st = "no terrain selected - system stopped";
    else
    {
        const int seg = proc.vis.segment.load();
        st = "segment " + juce::String (seg >= 0 ? kSegNames[seg] : "-")
           + "   phase " + juce::String (proc.vis.phase.load(), 2);
    }
    statusLabel.setText (st, juce::dontSendNotification);
}

void TriSystemEditor::paint (juce::Graphics& g)
{
    g.fillAll (TriColours::bg);

    auto header = [&g] (juce::Rectangle<int> r, const juce::String& t) {
        g.setColour (TriColours::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (t, r, juce::Justification::centredLeft);
    };

    const int top = view.getBottom() + 8;
    header ({ pad.getX(), top, 200, 18 }, "DROP POSITION");
    header ({ countryButtons[0].getX(), top, 200, 18 }, "TERRAIN");
    header ({ countryButtons[0].getX(), modeBox.getY() - 22, 200, 18 }, "ORBIT");
    header ({ slotButtons[0].getX(), top, 300, 18 }, "MIDI OUT  -  select a corner, then click a key");
}

void TriSystemEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    const int kbH = 78;
    const int panelH = 300;

    creditLabel.setBounds (r.removeFromBottom (14));
    auto kb = r.removeFromBottom (kbH);
    r.removeFromBottom (8);
    auto panel = r.removeFromBottom (panelH);
    r.removeFromBottom (4);
    view.setBounds (r);

    // keyboard: fit all white keys
    keyboard.setBounds (kb);
    const int whiteKeys = 49; // 24..107
    keyboard.setKeyWidth ((float) kb.getWidth() / (float) whiteKeys);

    panel.removeFromTop (22);   // headers

    // --- drop column
    auto dropCol = panel.removeFromLeft (250);
    auto dropBtnRow = dropCol.removeFromBottom (28);
    auto dropInfo = dropCol.removeFromBottom (20);
    pad.setBounds (dropCol);
    dropLabel.setBounds (dropInfo);
    dropButton.setBounds (dropBtnRow);
    panel.removeFromLeft (20);

    // --- terrain + orbit column
    auto tc = panel.removeFromLeft (juce::jmin (620, panel.getWidth() * 3 / 5));
    {
        auto grid = tc.removeFromTop (5 * 26);
        const int cw = grid.getWidth() / 3;
        for (int i = 0; i < TerrainBank::numCountries; ++i)
        {
            juce::Rectangle<int> cell (grid.getX() + (i % 3) * cw, grid.getY() + (i / 3) * 26, cw - 6, 26);
            countryButtons[(size_t) i].setBounds (cell.removeFromLeft (92));
            variantBoxes[(size_t) i].setBounds (cell.reduced (0, 2));
        }
        tc.removeFromTop (24);
        auto left = tc.removeFromLeft (170);
        modeBox.setBounds (left.removeFromTop (26).removeFromLeft (160));
        auto knobs = tc.withHeight (juce::jmin (tc.getHeight(), 118));
        auto k1 = knobs.removeFromLeft (100);
        auto k2 = knobs.removeFromLeft (100);
        beatsLabel.setBounds (k1.removeFromTop (16));
        divKnob.setBounds (k1);
        secondsLabel.setBounds (k2.removeFromTop (16));
        secondsKnob.setBounds (k2);
    }
    panel.removeFromLeft (24);

    // --- MIDI column
    auto mc = panel;
    for (int i = 0; i < 3; ++i)
    {
        auto row = mc.removeFromTop (30);
        slotOn[(size_t) i].setBounds (row.removeFromRight (56));
        slotButtons[(size_t) i].setBounds (row.reduced (0, 2));
        mc.removeFromTop (4);
    }
    mc.removeFromTop (10);
    auto row = mc.removeFromTop (26); velLabel.setBounds (row.removeFromLeft (70)); velSlider.setBounds (row);
    mc.removeFromTop (4);
    row = mc.removeFromTop (26); lenLabel.setBounds (row.removeFromLeft (70)); lenSlider.setBounds (row);
    mc.removeFromTop (4);
    row = mc.removeFromTop (26); chLabel.setBounds (row.removeFromLeft (70)); chSlider.setBounds (row);
    mc.removeFromTop (8);
    statusLabel.setBounds (mc.removeFromTop (22));
}
