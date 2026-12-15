#include "PluginEditor.h"
#include "WorldMap.h"

namespace
{
const char* const kSegNames[3] = { "A-H", "B-I", "C-J" };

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

void DropPad::timerCallback()
{
    // Rebuild the cached terrain layer only while the blended map is changing.
    std::array<float, tri::MAP * tri::MAP> now;
    proc.copyPhysicsMap (now);
    float diff = 0.0f;
    for (size_t i = 0; i < now.size(); ++i) diff = juce::jmax (diff, std::abs (now[i] - map[i]));
    if (diff > 1.0e-4f) { map = now; backgroundDirty = true; }

    const auto& v = proc.vis;
    const std::array<float, 8> dyn { v.ballX.load(), v.ballZ.load(), v.orbitX.load(), v.orbitZ.load(),
                                     px->getValue(), pz->getValue(), (float) v.segment.load(),
                                     v.active.load() ? 1.0f : 0.0f };
    if (backgroundDirty || dyn != lastDynamic)
    {
        lastDynamic = dyn;
        repaint();
    }
}

void DropPad::renderBackground (float scale)
{
    const auto sq = square();
    background = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt (getWidth() * scale)),
                              juce::jmax (1, juce::roundToInt (getHeight() * scale)), true);
    juce::Graphics g (background);
    g.addTransform (juce::AffineTransform::scale (scale));
    g.fillAll (TriColours::bg);
    g.setColour (juce::Colours::black);
    g.fillRect (sq);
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
    backgroundDirty = false;
}

void DropPad::paint (juce::Graphics& g)
{
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (backgroundDirty || background.getWidth() != juce::roundToInt (getWidth() * scale)
                        || background.getHeight() != juce::roundToInt (getHeight() * scale))
        renderBackground (scale);
    g.drawImage (background, getLocalBounds().toFloat());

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
namespace
{
// Top-left corner (lon, lat) of each country's group card, placed over the sea (or empty land)
// near the country so that no two cards overlap; a leader line joins card and marker.
// Index = TerrainCatalog country order.
struct CardPos { float lon, lat; };
constexpr CardPos kCardPos[TerrainBank::numCountries] = {
    { -128.0f,   8.0f },   // Bolivia   (Pacific)
    {   42.0f, -30.0f },   // Botswana  (Indian Ocean)
    {  -36.0f,   6.0f },   // Brazil    (Atlantic)
    {   20.0f,  80.0f },   // Bulgaria  (Arctic)
    {   78.0f,  72.0f },   // China     (Siberia)
    {   84.0f,  12.0f },   // India     (Bay of Bengal)
    {  150.0f,  44.0f },   // Japan     (Pacific)
    {  112.0f,  72.0f },   // Korea     (Siberia)
    {  -42.0f,  38.0f },   // Mali      (Atlantic)
    {  -14.0f, -24.0f },   // Namibia   (South Atlantic)
    {  -12.0f,  80.0f },   // Sweden    (Arctic)
    {   48.0f,  80.0f },   // Turkey    (Arctic)
    {  -50.0f,  80.0f },   // UK        (Greenland)
    { -172.0f,  50.0f },   // US        (Pacific)
    {  -52.0f, -30.0f },   // Uruguay   (South Atlantic)
};
} // namespace

TerrainMap::TerrainMap (TriSystemProcessor& p) : proc (p)
{
    clearButton.setTooltip ("Switch every group off (stops the system)");
    clearButton.onClick = [this] { clearAll(); };
    addAndMakeVisible (clearButton);
    summary.setFont (juce::FontOptions (11.0f));
    summary.setColour (juce::Label::textColourId, TriColours::dim);
    summary.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (summary);
    startTimerHz (15);
}

juce::Point<float> TerrainMap::project (float lon, float lat) const
{
    return { mapArea.getX() + (lon - lonMin) / (lonMax - lonMin) * mapArea.getWidth(),
             mapArea.getY() + (latMax - lat) / (latMax - latMin) * mapArea.getHeight() };
}

void TerrainMap::resized()
{
    auto r = getLocalBounds().toFloat();
    auto bottom = getLocalBounds().removeFromBottom (20);
    clearButton.setBounds (bottom.removeFromRight (52).reduced (0, 1));
    summary.setBounds (bottom);
    r.removeFromBottom (22);

    // Equirectangular, aspect kept, centred.
    const float aspect = (lonMax - lonMin) / (latMax - latMin);
    const float w = juce::jmin (r.getWidth(), r.getHeight() * aspect);
    mapArea = r.withSizeKeepingCentre (w, w / aspect);
    markerR = juce::jlimit (5.0f, 10.0f, mapArea.getHeight() * 0.03f);
    fontH = juce::jlimit (10.0f, 15.0f, mapArea.getHeight() * 0.046f);

    land.clear();
    for (int poly = 0; poly < WorldMap::numPolys; ++poly)
    {
        // Pieces lying wholly west of the window (east tip of Siberia) are drawn past the east edge.
        float maxLon = -1000.0f;
        for (int i = WorldMap::polyStart[poly]; i < WorldMap::polyStart[poly + 1]; ++i)
            maxLon = juce::jmax (maxLon, WorldMap::points[2 * i] * 0.1f);
        const float shift = maxLon < lonMin ? 360.0f : 0.0f;

        for (int i = WorldMap::polyStart[poly]; i < WorldMap::polyStart[poly + 1]; ++i)
        {
            const float lon = WorldMap::points[2 * i] * 0.1f + shift;
            const float lat = WorldMap::points[2 * i + 1] * 0.1f;
            const auto pt = project (lon, lat);
            if (i == WorldMap::polyStart[poly]) land.startNewSubPath (pt); else land.lineTo (pt);
        }
        land.closeSubPath();
    }

    // Cards: country name, then one check row per group.
    const juce::Font titleFont (juce::FontOptions (fontH, juce::Font::bold));
    const juce::Font rowFont (juce::FontOptions (fontH * 0.92f));
    const float rowH = std::round (fontH * 1.35f), pad = 3.0f, box = std::round (fontH * 0.85f);
    cards.clear();
    chips.clear();
    for (int c = 0; c < TerrainBank::numCountries; ++c)
    {
        const auto& cc = TerrainCatalog::countries[c];
        float wMax = juce::GlyphArrangement::getStringWidth (titleFont, cc.name);
        for (int v = 0; v < cc.numVariants; ++v)
            wMax = juce::jmax (wMax, box + 4.0f + juce::GlyphArrangement::getStringWidth (rowFont, TerrainBank::groupLabel (cc.firstMap + v)));
        const auto tl = project (kCardPos[c].lon, kCardPos[c].lat);
        Card card;
        card.country = c;
        card.bounds = { tl.x, tl.y, wMax + 2.0f * pad + 2.0f, rowH * (float) (cc.numVariants + 1) + pad };
        card.title = { tl.x + pad, tl.y + 1.0f, card.bounds.getWidth() - 2.0f * pad, rowH };
        cards.push_back (card);
        for (int v = 0; v < cc.numVariants; ++v)
            chips.push_back ({ { tl.x + pad, tl.y + 1.0f + rowH * (float) (v + 1), card.bounds.getWidth() - 2.0f * pad, rowH },
                               cc.firstMap + v });
    }
    repaint();
}

int TerrainMap::selectedIn (int country) const
{
    const auto& c = TerrainCatalog::countries[country];
    return TerrainBank::count ((shown >> c.firstMap) & ((TerrainBank::Selection (1) << c.numVariants) - 1));
}

int TerrainMap::hitTarget (juce::Point<float> pos) const
{
    for (const auto& ch : chips)
        if (ch.bounds.contains (pos)) return ch.map;
    for (const auto& cd : cards)
        if (cd.title.contains (pos)) return 1000 + cd.country;
    return -1;
}

void TerrainMap::timerCallback()
{
    const auto sel = proc.readTerrainSelection();
    if (sel == shown)
        return;
    shown = sel;

    juce::StringArray names;
    for (int m = 0; m < TerrainBank::numMaps; ++m)
        if (sel >> m & 1)
            names.add (juce::String (TerrainBank::name (TerrainBank::countryOf (m))) + " " + TerrainBank::groupLabel (m));
    const int n = names.size();
    summary.setText (n == 0 ? juce::String ("no group selected - system stopped")
                            : (n == 1 ? juce::String ("1 group: ") : juce::String (n) + " groups mixed (equal weight): ") + names.joinIntoString (", "),
                     juce::dontSendNotification);
    summary.setTooltip (names.joinIntoString ("\n"));
    repaint();
}

void TerrainMap::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff10141b));
    g.fillRoundedRectangle (mapArea.expanded (4.0f), 4.0f);

    g.saveState();
    g.reduceClipRegion (mapArea.expanded (4.0f).toNearestInt());
    g.setColour (juce::Colour (0xff222833));
    g.fillPath (land);
    g.setColour (juce::Colour (0xff3a4250));
    g.strokePath (land, juce::PathStrokeType (0.8f));
    g.restoreState();

    // leader lines + markers
    for (const auto& cd : cards)
    {
        const auto& cc = TerrainCatalog::countries[cd.country];
        const auto p = project (cc.lon, cc.lat);
        const int n = selectedIn (cd.country);
        const auto q = cd.bounds.getConstrainedPoint (p);
        g.setColour ((n > 0 ? TriColours::ball : TriColours::dim).withAlpha (0.55f));
        g.drawLine ({ p, q }, 1.0f);

        const auto dot = juce::Rectangle<float> (markerR * 2.0f, markerR * 2.0f).withCentre (p);
        if (n > 0)
        {
            g.setColour (TriColours::ball);
            g.fillEllipse (dot);
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (markerR * 1.4f, juce::Font::bold));
            g.drawText (juce::String (n), dot, juce::Justification::centred);
        }
        else
        {
            g.setColour (TriColours::panel);
            g.fillEllipse (dot);
            g.setColour (TriColours::dim);
            g.drawEllipse (dot.reduced (0.5f), 1.2f);
        }
    }

    // cards
    const float box = std::round (fontH * 0.85f);
    for (const auto& cd : cards)
    {
        const int n = selectedIn (cd.country);
        g.setColour (TriColours::panel.withAlpha (0.92f));
        g.fillRoundedRectangle (cd.bounds, 3.0f);
        g.setColour (n > 0 ? TriColours::ball.withAlpha (0.8f) : TriColours::dim.withAlpha (0.5f));
        g.drawRoundedRectangle (cd.bounds.reduced (0.5f), 3.0f, 1.0f);

        const bool hotTitle = hover == 1000 + cd.country;
        g.setColour (n > 0 ? TriColours::ball : (hotTitle ? juce::Colours::white : TriColours::text));
        g.setFont (juce::FontOptions (fontH, juce::Font::bold));
        g.drawText (TerrainBank::name (cd.country), cd.title, juce::Justification::centredLeft);
    }
    g.setFont (juce::FontOptions (fontH * 0.92f));
    for (const auto& ch : chips)
    {
        const bool on = (shown >> ch.map & 1) != 0;
        const bool hot = hover == ch.map;
        if (hot)
        {
            g.setColour (TriColours::orbit.withAlpha (0.18f));
            g.fillRect (ch.bounds);
        }
        const auto b = juce::Rectangle<float> (box, box).withCentre ({ ch.bounds.getX() + box * 0.5f + 1.0f, ch.bounds.getCentreY() });
        if (on)
        {
            g.setColour (TriColours::ball);
            g.fillRoundedRectangle (b, 2.0f);
            juce::Path tick;
            tick.startNewSubPath (b.getX() + b.getWidth() * 0.2f, b.getCentreY());
            tick.lineTo (b.getX() + b.getWidth() * 0.42f, b.getBottom() - b.getHeight() * 0.22f);
            tick.lineTo (b.getRight() - b.getWidth() * 0.18f, b.getY() + b.getHeight() * 0.22f);
            g.setColour (juce::Colours::black);
            g.strokePath (tick, juce::PathStrokeType (1.6f));
        }
        else
        {
            g.setColour (hot ? TriColours::text : TriColours::dim);
            g.drawRoundedRectangle (b.reduced (0.5f), 2.0f, 1.0f);
        }
        g.setColour (on ? TriColours::ball : (hot ? juce::Colours::white : TriColours::text.withAlpha (0.8f)));
        g.drawText (TerrainBank::groupLabel (ch.map), ch.bounds.withTrimmedLeft (box + 5.0f), juce::Justification::centredLeft);
    }
}

void TerrainMap::mouseMove (const juce::MouseEvent& e)
{
    const int h = hitTarget (e.position);
    if (h != hover)
    {
        hover = h;
        setMouseCursor (h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (h >= 0 && h < 1000)
        {
            const auto kind = TerrainBank::groupKind (h);
            setTooltip (juce::String (TerrainBank::name (TerrainBank::countryOf (h))) + " " + TerrainBank::groupLabel (h)
                        + ": " + TerrainBank::groupKindDescription (kind));
        }
        else
            setTooltip (h >= 1000 ? "click: switch all groups of this country on / off" : juce::String());
        repaint();
    }
}

void TerrainMap::mouseExit (const juce::MouseEvent&)
{
    if (hover >= 0) { hover = -1; repaint(); }
}

void TerrainMap::mouseDown (const juce::MouseEvent& e)
{
    const int h = hitTarget (e.position);
    auto set = [this] (int m, bool on) {
        auto* prm = proc.apvts.getParameter (ParamID::group (m));
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (on ? 1.0f : 0.0f);
        prm->endChangeGesture();
    };
    if (h >= 0 && h < 1000)
        set (h, (proc.readTerrainSelection() >> h & 1) == 0);
    else if (h >= 1000)
    {
        // Country name: all of its groups on, or all off if they already are all on.
        const auto& cc = TerrainCatalog::countries[h - 1000];
        const bool allOn = selectedIn (h - 1000) == cc.numVariants;
        for (int v = 0; v < cc.numVariants; ++v)
            set (cc.firstMap + v, ! allOn);
    }
    timerCallback();
}

void TerrainMap::clearAll()

{
    for (int m = 0; m < TerrainBank::numMaps; ++m)
    {
        auto* prm = proc.apvts.getParameter (ParamID::group (m));
        if (prm->getValue() < 0.5f) continue;
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (0.0f);
        prm->endChangeGesture();
    }
}

//==============================================================================
TriSystemEditor::TriSystemEditor (TriSystemProcessor& p)
    : AudioProcessorEditor (p), proc (p), view (p), pad (p), terrainMap (p)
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

    addAndMakeVisible (terrainMap);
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

    focusSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    focusSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    focusSlider.setColour (juce::Slider::thumbColourId, TriColours::ball);
    // bipolar: no fill from the left end; a centre tick is drawn in paint()
    focusSlider.setColour (juce::Slider::trackColourId, TriColours::line.withAlpha (0.25f));
    focusSlider.setColour (juce::Slider::backgroundColourId, TriColours::line.withAlpha (0.25f));
    focusSlider.setTooltip ("Mix shaping. Left: keep only the rhythms every selected group shares. "
                            "Right: keep only what sets the groups apart. Centre: plain average. "
                            "Needs 2+ groups. Double-click to centre.");
    addAndMakeVisible (focusSlider);
    focusAtt = std::make_unique<SliderAtt> (proc.apvts, ParamID::mixFocus, focusSlider);
    focusSlider.setDoubleClickReturnValue (true, 0.0);
    styleLabel (commonLabel, "COMMON"); addAndMakeVisible (commonLabel);
    styleLabel (uniqueLabel, "UNIQUE"); addAndMakeVisible (uniqueLabel);
    commonLabel.setJustificationType (juce::Justification::centredRight);
    uniqueLabel.setJustificationType (juce::Justification::centredLeft);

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
    setResizeLimits (1180, 860, 2600, 1800);
    setSize (1320, 980);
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

    // Flashes only touch their own key, so repaint just that key (the whole keyboard is costly).
    std::array<bool, 3> flashDirty {};
    const auto ec = proc.vis.eventCount.load();
    if (ec != lastEvent)
    {
        lastEvent = ec;
        const int s = proc.vis.lastEventSeg.load();
        if (s >= 0 && s < 3) { keyboard.flash[(size_t) s] = 1.0f; flashDirty[(size_t) s] = true; }
    }
    for (size_t i = 0; i < 3; ++i)
    {
        auto& f = keyboard.flash[i];
        if (f > 0.0f) { f = f < 0.02f ? 0.0f : f * 0.82f; flashDirty[i] = true; }
    }
    if (kbDirty)
        keyboard.repaint();
    else
        for (size_t i = 0; i < 3; ++i)
            if (flashDirty[i])
                keyboard.repaint (keyboard.getRectangleForKey (keyboard.notes[i]).getSmallestIntegerContainer());

    const bool mixing = TerrainBank::count (proc.readTerrainSelection()) >= 2;   // focus needs 2+ groups
    focusSlider.setAlpha (mixing ? 1.0f : 0.4f);
    commonLabel.setAlpha (mixing ? 1.0f : 0.4f);
    uniqueLabel.setAlpha (mixing ? 1.0f : 0.4f);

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
    header ({ terrainMap.getX(), top, 80, 18 }, "TERRAIN");
    g.setColour (TriColours::dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("NM non-musicians   WM musicians (Western)   LM musicians (local)   DA dancers   ST students   OL online",
                juce::Rectangle<int> (terrainMap.getX() + 70, top, terrainMap.getWidth() - 70, 18), juce::Justification::centredLeft, true);
    header ({ terrainMap.getX(), modeBox.getY() - 22, 200, 18 }, "ORBIT");

    // centre (plain average) mark of the common/unique fader
    const auto fb = focusSlider.getBounds().toFloat();
    g.setColour (TriColours::dim);
    g.fillRect (juce::Rectangle<float> (fb.getCentreX() - 0.75f, fb.getCentreY() - 8.0f, 1.5f, 16.0f));
    header ({ slotButtons[0].getX(), top, 300, 18 }, "MIDI OUT  -  select a corner, then click a key");
}

void TriSystemEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    const int kbH = 78;
    const int panelH = juce::jlimit (400, 640, (int) (getHeight() * 0.45f));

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
    auto tc = panel.removeFromLeft (juce::jmax (300, panel.getWidth() - 360));
    {
        auto orbit = tc.removeFromBottom (100);
        tc.removeFromBottom (24);   // ORBIT header
        auto focusRow = tc.removeFromBottom (26);
        tc.removeFromBottom (4);
        terrainMap.setBounds (tc);
        commonLabel.setBounds (focusRow.removeFromLeft (64));
        uniqueLabel.setBounds (focusRow.removeFromRight (64));
        focusSlider.setBounds (focusRow.reduced (6, 0));
        auto left = orbit.removeFromLeft (170);
        modeBox.setBounds (left.removeFromTop (26).removeFromLeft (160));
        auto k1 = orbit.removeFromLeft (100);
        auto k2 = orbit.removeFromLeft (100);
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
