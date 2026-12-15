#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr int    kChunk  = 32;            // sub-block resolution for corner events (samples)
constexpr double kPhysDt = 1.0 / 60.0;    // TD runs physics once per 60 fps frame

double frac (double v) { return v - std::floor (v); }
}

juce::AudioProcessorValueTreeState::ParameterLayout TriSystemProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    // One switch per group prior. Several groups, also of the same country, can be on at once.
    for (int m = 0; m < TerrainBank::numMaps; ++m)
    {
        const int c = TerrainBank::countryOf (m);
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamID::group (m), 1 },
                                                          String ("Terrain ") + TerrainBank::name (c) + " " + TerrainBank::groupLabel (m),
                                                          m == TerrainBank::defaultMap()));
    }

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::mixFocus, 1 }, "Terrain Common/Unique",
                                                       NormalisableRange<float> (-1.0f, 1.0f, 0.001f), 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dropX, 1 }, "Drop X",
                                                       NormalisableRange<float> (-100.0f, 100.0f), 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::dropZ, 1 }, "Drop Z",
                                                       NormalisableRange<float> (-100.0f, 100.0f), 0.0f));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamID::drop, 1 }, "Drop", false));

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::syncMode, 1 }, "Period Mode",
                                                        StringArray { "Tempo Sync", "Free (sec)" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::syncDiv, 1 }, "Cycle (sync)",
                                                        SyncDiv::names(), SyncDiv::defaultIndex));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::seconds, 1 }, "Cycle (sec)",
                                                       NormalisableRange<float> (0.1f, 60.0f, 0.01f, 0.4f), 4.0f));

    const int defaultNotes[3] = { 60, 64, 67 };
    for (int i = 0; i < 3; ++i)
    {
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamID::note (i), 1 },
                                                         "Corner " + String (i + 1) + " Note", 0, 127, defaultNotes[i]));
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamID::noteOn (i), 1 },
                                                          "Corner " + String (i + 1) + " On", true));
    }
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamID::velocity, 1 }, "Velocity", 1, 127, 100));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::noteLen, 1 }, "Note Length (ms)",
                                                       NormalisableRange<float> (5.0f, 2000.0f, 1.0f, 0.4f), 100.0f));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamID::channel, 1 }, "MIDI Channel", 1, 16, 1));
    return layout;
}

juce::AudioProcessor::BusesProperties TriSystemProcessor::makeBuses()
{
   #if JucePlugin_IsMidiEffect
    return {};
   #else
    return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
   #endif
}

TriSystemProcessor::TriSystemProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "TriSystem", createLayout())
{
    for (int m = 0; m < TerrainBank::numMaps; ++m)
        groupParams[(size_t) m] = apvts.getRawParameterValue (ParamID::group (m));
    for (int i = 0; i < 3; ++i)
    {
        noteParams[(size_t) i]   = apvts.getRawParameterValue (ParamID::note (i));
        noteOnParams[(size_t) i] = apvts.getRawParameterValue (ParamID::noteOn (i));
    }
    dropXParam    = apvts.getRawParameterValue (ParamID::dropX);
    dropZParam    = apvts.getRawParameterValue (ParamID::dropZ);
    dropParam     = apvts.getRawParameterValue (ParamID::drop);
    syncParam     = apvts.getRawParameterValue (ParamID::syncMode);
    syncDivParam  = apvts.getRawParameterValue (ParamID::syncDiv);
    secondsParam  = apvts.getRawParameterValue (ParamID::seconds);
    velocityParam = apvts.getRawParameterValue (ParamID::velocity);
    noteLenParam  = apvts.getRawParameterValue (ParamID::noteLen);
    channelParam  = apvts.getRawParameterValue (ParamID::channel);
    mixFocusParam = apvts.getRawParameterValue (ParamID::mixFocus);
}

bool TriSystemProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
   #if JucePlugin_IsMidiEffect
    return layouts.inputBuses.isEmpty() && layouts.outputBuses.isEmpty();
   #else
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
   #endif
}

void TriSystemProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0 ? sampleRate : 44100.0;
}

void TriSystemProcessor::copyPhysicsMap (std::array<float, tri::MAP * tri::MAP>& dst) const
{
    const juce::SpinLock::ScopedLockType sl (guiMapLock);
    dst = guiMap;
}

TerrainBank::Selection TriSystemProcessor::readTerrainSelection() const noexcept
{
    TerrainBank::Selection sel = 0;
    for (int m = 0; m < TerrainBank::numMaps; ++m)
        if (groupParams[(size_t) m]->load() > 0.5f)
            sel |= (TerrainBank::Selection) 1 << m;
    return sel;
}

void TriSystemProcessor::stepTerrain (float dt)
{
    if (! bank->isReady())
        return;

    const auto key = readTerrainSelection();
    const float focus = readMixFocus();
    if (key != lastKey)
        bank->statsLo (key, meanMap.data(), ceilMap.data());   // average + per-pixel max of the selected groups
    if (key != lastKey || focus != lastFocus)
    {
        TerrainBank::shape (meanMap.data(), ceilMap.data(), focus, targetMap.data(), targetMap.size());
        lastKey = key;
        lastFocus = focus;
    }

    if (! terrainInitialised)
    {
        curMap = targetMap;
        terrainInitialised = true;
    }
    else
    {
        // TD: Cross TOP 0.03 against a feedback loop, once per 60 fps frame.
        const float k = (float) std::pow (0.97, dt * 60.0);
        for (size_t i = 0; i < curMap.size(); ++i)
            curMap[i] = curMap[i] * k + targetMap[i] * (1.0f - k);
    }

    const juce::SpinLock::ScopedTryLockType tl (guiMapLock);
    if (tl.isLocked())
        guiMap = curMap;
}

void TriSystemProcessor::flushNoteOffs (juce::MidiBuffer& midi, int sampleOffset)
{
    for (int i = 0; i < numPending; ++i)
        midi.addEvent (juce::MidiMessage::noteOff (pending[(size_t) i].channel, pending[(size_t) i].note), sampleOffset);
    numPending = 0;
}

void TriSystemProcessor::fireCorner (int seg, int s, bool midiEnabled, juce::MidiBuffer& midi)
{
    vis.lastEventSeg.store (seg);
    vis.eventCount.fetch_add (1);

    if (! midiEnabled || noteOnParams[(size_t) seg]->load() < 0.5f)
        return;

    const int note = juce::jlimit (0, 127, (int) noteParams[(size_t) seg]->load());
    const int ch   = juce::jlimit (1, 16, (int) channelParam->load());
    const auto vel = (juce::uint8) juce::jlimit (1, 127, (int) velocityParam->load());
    const auto len = (int64_t) juce::jmax (1.0, noteLenParam->load() * 0.001 * sr);

    // Retrigger: close a still-sounding instance of the same note first.
    for (int i = 0; i < numPending; ++i)
    {
        if (pending[(size_t) i].note == note && pending[(size_t) i].channel == ch)
        {
            midi.addEvent (juce::MidiMessage::noteOff (ch, note), s);
            pending[(size_t) i] = pending[(size_t) --numPending];
            break;
        }
    }

    midi.addEvent (juce::MidiMessage::noteOn (ch, note, vel), s);
    if (numPending < (int) pending.size())
        pending[(size_t) numPending++] = { note, ch, (int64_t) s + len };
    vis.midiCount.fetch_add (1);
}

void TriSystemProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    midi.clear();   // incoming MIDI is not passed through

    const int n = buffer.getNumSamples();
    if (n <= 0) return;

    // ---- transport -------------------------------------------------------
    bool hostPlaying = false, hasPpq = false;
    double ppq = 0.0, bpm = lastBpm;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            hostPlaying = pos->getIsPlaying();
            if (auto b = pos->getBpm()) if (*b > 1.0) bpm = *b;
            if (auto p = pos->getPpqPosition()) { ppq = *p; hasPpq = true; }
        }
    }
    lastBpm = bpm;

    // MIDI is sent only while the host plays (Standalone has no transport: always on).
    const bool midiEnabled = wrapperType == wrapperType_Standalone || hostPlaying;
    if (wasPlaying && ! midiEnabled) flushNoteOffs (midi, 0);
    if (! wasPlaying && midiEnabled) lastSeg = -1;   // fire the current corner at play start
    wasPlaying = midiEnabled;

    // ---- drop (GUI button or automation rising edge) ---------------------
    const tri::V2 dropPos { dropXParam->load(), dropZParam->load() };
    const bool dp = dropParam->load() > 0.5f;
    if ((dp && ! lastDropParam) | dropRequest.exchange (false))
        engine.drop (dropPos);
    lastDropParam = dp;

    const bool anyTerrain = readTerrainSelection() != 0;
    const bool active = bank->isReady() && anyTerrain;   // TD: no terrain -> system stops

    if (active && ! droppedOnce) { engine.drop (dropPos); droppedOnce = true; }

    const bool sync = syncParam->load() < 0.5f;
    const int divIdx = juce::jlimit (0, (int) SyncDiv::table.size() - 1, juce::roundToInt (syncDivParam->load()));
    const double beats = SyncDiv::table[(size_t) divIdx].beats;
    const double period = sync ? beats * 60.0 / bpm : juce::jmax (0.01, (double) secondsParam->load());

    // ---- simulation in sub-blocks ----------------------------------------
    tri::V2 orbit { vis.orbitX.load(), vis.orbitZ.load() };
    double ph = freePhase;
    for (int s = 0; s < n; s += kChunk)
    {
        const int len = juce::jmin (kChunk, n - s);
        const double dt = len / sr;

        physAcc += dt;
        while (physAcc >= kPhysDt)
        {
            stepTerrain ((float) kPhysDt);
            if (active) engine.step ((float) kPhysDt, curMap.data());
            physAcc -= kPhysDt;
        }

        if (sync && hostPlaying && hasPpq)
            ph = frac ((ppq + s * bpm / 60.0 / sr) / beats);
        else
            ph = freePhase;
        freePhase = frac (ph + dt / period);

        if (active)
        {
            const auto g = engine.geometry();
            if (g.valid)
            {
                const int seg = tri::TriEngine::segmentAt (g, ph, &orbit);
                if (seg != lastSeg)
                {
                    lastSeg = seg;
                    fireCorner (seg, s, midiEnabled, midi);
                }
            }
        }
    }

    // ---- scheduled note-offs ---------------------------------------------
    for (int i = 0; i < numPending;)
    {
        auto& p = pending[(size_t) i];
        if (p.samplesLeft < n)
        {
            midi.addEvent (juce::MidiMessage::noteOff (p.channel, p.note), (int) juce::jmax ((int64_t) 0, p.samplesLeft));
            p = pending[(size_t) --numPending];
        }
        else
        {
            p.samplesLeft -= n;
            ++i;
        }
    }

    // ---- publish visual state --------------------------------------------
    vis.ballX.store (engine.pos[0]); vis.ballY.store (engine.pos[1]); vis.ballZ.store (engine.pos[2]);
    vis.orbitX.store (orbit.x); vis.orbitZ.store (orbit.z);
    vis.segment.store (lastSeg);
    vis.phase.store ((float) ph);
    vis.active.store (active);
}

void TriSystemProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

bool TriSystemProcessor::migrateLegacyState (juce::XmlElement& state)
{
    // v0.1-v0.3 stored <PARAM id="countryN" value="0|1"/> and <PARAM id="variantN" value="index"/>
    // (no variant PARAM for single-group countries). Map each "on" country to its chosen group.
    std::array<float, TerrainBank::numCountries> on {}, var {};
    bool legacy = false;
    std::vector<juce::XmlElement*> drop;
    for (auto* e : state.getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id");
        for (int c = 0; c < TerrainBank::numCountries; ++c)
        {
            if (id == ParamID::legacyCountry (c)) { on[(size_t) c] = (float) e->getDoubleAttribute ("value"); legacy = true; drop.push_back (e); }
            else if (id == ParamID::legacyVariant (c)) { var[(size_t) c] = (float) e->getDoubleAttribute ("value"); drop.push_back (e); }
        }
    }
    if (! legacy)
        return false;

    std::array<bool, TerrainBank::numMaps> sel {};
    for (int c = 0; c < TerrainBank::numCountries; ++c)
        if (on[(size_t) c] > 0.5f && std::isfinite (var[(size_t) c]))
            sel[(size_t) TerrainBank::mapIndex (c, juce::roundToInt (var[(size_t) c]))] = true;

    for (auto* e : drop)
        state.removeChildElement (e, true);
    for (int m = 0; m < TerrainBank::numMaps; ++m)
    {
        const auto id = ParamID::group (m);
        auto* e = state.getChildByAttribute ("id", id);
        if (e == nullptr)
        {
            e = state.createNewChildElement ("PARAM");
            e->setAttribute ("id", id);
        }
        e->setAttribute ("value", sel[(size_t) m] ? 1.0 : 0.0);
    }
    return true;
}

void TriSystemProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (! xml->hasTagName (apvts.state.getType()))
            return;
        migrateLegacyState (*xml);
        // If the state has terrain switches, a group missing from it (e.g. one added in a later
        // catalog) is switched off, so the loaded project sounds the way it was saved.
        bool hasGroups = false;
        for (int m = 0; m < TerrainBank::numMaps && ! hasGroups; ++m)
            hasGroups = xml->getChildByAttribute ("id", ParamID::group (m)) != nullptr;
        for (int m = 0; m < TerrainBank::numMaps && hasGroups; ++m)
            if (xml->getChildByAttribute ("id", ParamID::group (m)) == nullptr)
            {
                auto* e = xml->createNewChildElement ("PARAM");
                e->setAttribute ("id", ParamID::group (m));
                e->setAttribute ("value", 0.0);
            }
        // Pre-0.5 states have no common/unique focus: load them as the plain average.
        if (xml->getChildByAttribute ("id", ParamID::mixFocus) == nullptr)
        {
            auto* e = xml->createNewChildElement ("PARAM");
            e->setAttribute ("id", ParamID::mixFocus);
            e->setAttribute ("value", 0.0);
        }
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
    }
}

juce::AudioProcessorEditor* TriSystemProcessor::createEditor()
{
    return new TriSystemEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TriSystemProcessor();
}
