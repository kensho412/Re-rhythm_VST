// Terrain selection / mixing test (v0.4.0):
//  1. every group prior has its own on/off parameter; groups of the same country can be on together,
//  2. the physics map converges to the equal-weight average of the selected groups,
//  3. v0.1-v0.3 saved states (countryN + variantN) load as the matching single groups,
//  4. a v0.4 state round-trips.
#include "../Source/PluginProcessor.h"
#include <cstdio>
#include <cmath>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; }

void setGroups (TriSystemProcessor& p, std::initializer_list<int> on)
{
    for (int m = 0; m < TerrainBank::numMaps; ++m)
        p.apvts.getParameter (ParamID::group (m))->setValueNotifyingHost (0.0f);
    for (int m : on)
        p.apvts.getParameter (ParamID::group (m))->setValueNotifyingHost (1.0f);
}

TerrainBank::Selection mask (std::initializer_list<int> on)
{
    TerrainBank::Selection s = 0;
    for (int m : on) s |= (TerrainBank::Selection) 1 << m;
    return s;
}

void run (TriSystemProcessor& p, double seconds)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < (int) (seconds * 48000.0 / 512); ++i) p.processBlock (buf, midi);
}

// Max abs difference between the processor's physics map and the equal-weight average of `maps`.
float mixError (TriSystemProcessor& p, std::initializer_list<int> maps)
{
    std::array<float, tri::MAP * tri::MAP> got;
    p.copyPhysicsMap (got);
    float err = 0.0f;
    for (size_t k = 0; k < got.size(); ++k)
    {
        float want = 0.0f;
        for (int m : maps) want += p.bank->lo (m)[k];
        want /= (float) maps.size();
        err = std::max (err, std::abs (got[k] - want));
    }
    return err;
}

std::unique_ptr<juce::XmlElement> stateOf (TriSystemProcessor& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    return juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
}

void load (TriSystemProcessor& p, const juce::XmlElement& xml)
{
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (xml, mb);
    p.setStateInformation (mb.getData(), (int) mb.getSize());
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    TriSystemProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    while (! proc.bank->isReady()) juce::Thread::sleep (10);

    // catalog indices
    const int jpWM = 15, jpLM = 16, jpST = 17, usNYCNM = 32, boliviaTsimane = 1, chinaNM = 11, usBostonST = 33;
    check (juce::String (TerrainBank::groupLabel (jpLM)) == "LM" && TerrainBank::countryOf (jpLM) == 6, "catalog: Japan LM");
    check (ParamID::group (usNYCNM) == "grp_US_NYCNM", "param id grp_US_NYCNM");

    int ids = 0;
    for (int m = 0; m < TerrainBank::numMaps; ++m) ids += proc.apvts.getParameter (ParamID::group (m)) != nullptr;
    check (ids == TerrainBank::numMaps, "39 group parameters");
    check (proc.readTerrainSelection() == mask ({ jpWM }), "default = Japan WM");

    // Default terrain after the first frames equals Japan WM exactly.
    run (proc, 0.2);
    check (mixError (proc, { jpWM }) < 1e-5f, "initial map = Japan WM");

    // Three groups of the same country + one other country.
    setGroups (proc, { jpWM, jpLM, jpST, usNYCNM });
    check (proc.readTerrainSelection() == mask ({ jpWM, jpLM, jpST, usNYCNM }), "selection mask, same-country groups together");
    run (proc, 0.55);   // ~ one time constant: not there yet
    const float early = mixError (proc, { jpWM, jpLM, jpST, usNYCNM });
    run (proc, 8.0);
    const float late = mixError (proc, { jpWM, jpLM, jpST, usNYCNM });
    std::printf ("      mix error after 0.55 s %.4f, after 8.55 s %.6f\n", early, late);
    check (early > 1e-3f && late < 1e-4f, "map glides to the equal-weight average of 4 groups");

    // All off -> system stops (no MIDI, inactive).
    setGroups (proc, {});
    run (proc, 0.1);
    check (! proc.vis.active.load(), "no group -> system stopped");

    // v0.3 state: Bolivia on with variant 1 (Tsimane-NM), China on (no variant param),
    // US on with variant 2 (Boston-ST), Japan off with variant 1.
    {
        juce::XmlElement legacy ("TriSystem");
        auto add = [&legacy] (const juce::String& id, double v) {
            auto* e = legacy.createNewChildElement ("PARAM"); e->setAttribute ("id", id); e->setAttribute ("value", v);
        };
        for (int c = 0; c < TerrainBank::numCountries; ++c) add (ParamID::legacyCountry (c), (c == 0 || c == 4 || c == 13) ? 1.0 : 0.0);
        add (ParamID::legacyVariant (0), 1.0);
        add (ParamID::legacyVariant (13), 2.0);
        add (ParamID::legacyVariant (6), 1.0);
        add (ParamID::syncDiv, 5.0);
        load (proc, legacy);
        check (proc.readTerrainSelection() == mask ({ boliviaTsimane, chinaNM, usBostonST }), "v0.3 state migrates to Bolivia Tsimane-NM + China NM + US Boston-ST");
        check (juce::roundToInt (proc.apvts.getRawParameterValue (ParamID::syncDiv)->load()) == 5, "other parameters of the old state kept");
        const auto st = stateOf (proc);
        check (st->getChildByAttribute ("id", "country0") == nullptr, "old ids not written back");
    }

    // v0.4 round trip with two groups of one country.
    {
        setGroups (proc, { jpLM, jpST });
        const auto st = stateOf (proc);
        setGroups (proc, { chinaNM });
        load (proc, *st);
        check (proc.readTerrainSelection() == mask ({ jpLM, jpST }), "v0.4 state round trip");
    }

    // Garbage / empty states must not crash.
    proc.setStateInformation ("xyz", 3);
    { juce::XmlElement empty ("TriSystem"); load (proc, empty); }
    std::printf ("      empty state -> selection %llx\n", (unsigned long long) proc.readTerrainSelection());
    check (true, "garbage / empty state loads without crashing");

    std::printf ("fails=%d\n", fails);
    return fails ? 1 : 0;
}
