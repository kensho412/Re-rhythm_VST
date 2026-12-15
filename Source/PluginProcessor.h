#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "TerrainBank.h"
#include "TriEngine.h"
#include <array>
#include <atomic>

namespace ParamID
{
// One on/off parameter per group prior (map index 0..38), e.g. "grp_Japan_WM", "grp_US_NYCNM".
// Derived from the embedded resource name, so it stays stable if the catalog order changes.
inline juce::String group (int map)
{
    return "grp_" + juce::String (TerrainCatalog::variants[map].resource).upToLastOccurrenceOf ("_jpg", false, false);
}
// v0.1-v0.3 (one group per country): read only to migrate old saved states.
inline juce::String legacyCountry (int i) { return "country" + juce::String (i); }
inline juce::String legacyVariant (int i) { return "variant" + juce::String (i); }
inline juce::String note (int i)    { return "note" + juce::String (i); }
inline juce::String noteOn (int i)  { return "on" + juce::String (i); }
static const juce::String dropX    = "dropX";
static const juce::String dropZ    = "dropZ";
static const juce::String drop     = "drop";
static const juce::String syncMode = "syncMode";
static const juce::String syncDiv  = "syncDiv";
static const juce::String seconds  = "seconds";
static const juce::String velocity = "velocity";
static const juce::String noteLen  = "noteLen";
static const juce::String channel  = "channel";
static const juce::String mixFocus = "mixFocus";   // v0.5.0: -1 common .. 0 mean .. +1 unique
}

// Tempo-sync length of one orbit lap, in Ableton-style notation (T = triplet, D = dotted; beats = quarter notes, 4/4).
namespace SyncDiv
{
struct Div { const char* name; double beats; };
inline const std::array<Div, 18> table { {
    { "1/32", 0.125 }, { "1/16T", 1.0 / 6.0 }, { "1/16", 0.25 }, { "1/16D", 0.375 },
    { "1/8T", 1.0 / 3.0 }, { "1/8", 0.5 }, { "1/8D", 0.75 },
    { "1/4T", 2.0 / 3.0 }, { "1/4", 1.0 }, { "1/4D", 1.5 },
    { "1/2T", 4.0 / 3.0 }, { "1/2", 2.0 }, { "1/2D", 3.0 },
    { "1 bar", 4.0 }, { "2 bars", 8.0 }, { "4 bars", 16.0 }, { "8 bars", 32.0 }, { "16 bars", 64.0 } } };
constexpr int defaultIndex = 13;   // 1 bar (= the old default of 4 beats)
inline juce::StringArray names() { juce::StringArray a; for (auto& d : table) a.add (d.name); return a; }
}

// Lock-free snapshot of the simulation for the editor / GL thread.
struct VisualState
{
    std::atomic<float> ballX { 0 }, ballY { tri::HS + tri::R }, ballZ { 0 };
    std::atomic<float> orbitX { 0 }, orbitZ { 0 };
    std::atomic<int>   segment { -1 };
    std::atomic<bool>  active { false };
    std::atomic<float> phase { 0 };
    std::atomic<uint32_t> eventCount { 0 };   // increments on every corner event
    std::atomic<int>   lastEventSeg { -1 };
    std::atomic<uint32_t> midiCount { 0 };    // increments when a note was actually sent
};

class TriSystemProcessor : public juce::AudioProcessor
{
public:
    TriSystemProcessor();
    ~TriSystemProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override
    {
       #if JucePlugin_IsMidiEffect
        return true;
       #else
        return false;
       #endif
    }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // GUI API
    void requestDrop() noexcept { dropRequest.store (true); }
    void copyPhysicsMap (std::array<float, tri::MAP * tri::MAP>& dst) const;

    float readMixFocus() const noexcept { return mixFocusParam->load(); }

    // Bit m set <=> group prior m is on. Any number of groups, also several of one country,
    // are mixed with equal weight.
    TerrainBank::Selection readTerrainSelection() const noexcept;

    // Converts a v0.1-v0.3 state (countryN on/off + variantN group) to per-group parameters.
    // Returns true if the tree was changed. Public for the tests.
    static bool migrateLegacyState (juce::XmlElement& state);

    juce::AudioProcessorValueTreeState apvts;
    VisualState vis;
    juce::SharedResourcePointer<TerrainBank> bank;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static BusesProperties makeBuses();

    void stepTerrain (float dt);
    void fireCorner (int seg, int sampleOffset, bool midiEnabled, juce::MidiBuffer& midi);
    void flushNoteOffs (juce::MidiBuffer& midi, int sampleOffset);

    tri::TriEngine engine;
    std::array<float, tri::MAP * tri::MAP> curMap {}, targetMap {}, meanMap {}, ceilMap {};
    float lastFocus = 0.0f;
    std::array<float, tri::MAP * tri::MAP> guiMap {};
    mutable juce::SpinLock guiMapLock;
    TerrainBank::Selection lastKey = ~(TerrainBank::Selection) 0;
    bool terrainInitialised = false;
    bool droppedOnce = false;

    std::array<std::atomic<float>*, TerrainBank::numMaps> groupParams {};
    std::array<std::atomic<float>*, 3> noteParams {}, noteOnParams {};
    std::atomic<float>* dropXParam = nullptr;
    std::atomic<float>* dropZParam = nullptr;
    std::atomic<float>* dropParam = nullptr;
    std::atomic<float>* syncParam = nullptr;
    std::atomic<float>* syncDivParam = nullptr;
    std::atomic<float>* secondsParam = nullptr;
    std::atomic<float>* velocityParam = nullptr;
    std::atomic<float>* noteLenParam = nullptr;
    std::atomic<float>* channelParam = nullptr;
    std::atomic<float>* mixFocusParam = nullptr;

    std::atomic<bool> dropRequest { false };
    bool lastDropParam = false;

    double sr = 44100.0;
    double physAcc = 0.0;
    double freePhase = 0.0;
    double lastBpm = 120.0;
    bool wasPlaying = false;
    int lastSeg = -1;

    struct PendingOff { int note, channel; int64_t samplesLeft; };
    std::array<PendingOff, 64> pending {};
    int numPending = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TriSystemProcessor)
};
