#include <cmath>
// Drives TriSystemProcessor like a DAW (120 BPM, 512-sample blocks, transport playing)
// and checks the MIDI it emits.
#include "../Source/PluginProcessor.h"
#include <cstdio>
#include <map>
#include <cstdlib>

struct FakePlayHead : juce::AudioPlayHead
{
    double ppq = 0.0, bpm = 120.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        return p;
    }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    TriSystemProcessor proc;

    // Every parameter must report finite normalised values (hosts such as Live abort on NaN).
    int badParams = 0;
    for (auto* prm : proc.getParameters())
    {
        const float vals[] = { prm->getValue(), prm->getDefaultValue(), prm->getValueForText (prm->getText (0.5f, 64)) };
        for (float v : vals)
            if (! std::isfinite (v) || v < 0.0f || v > 1.0f) { ++badParams; std::printf ("bad param %s\n", prm->getName (64).toRawUTF8()); break; }
    }
    std::printf ("params=%d badParams=%d\n", proc.getParameters().size(), badParams);
    if (badParams) return 2;
    const int divIdx = argc > 1 ? std::atoi (argv[1]) : SyncDiv::defaultIndex;
    auto* div = proc.apvts.getParameter (ParamID::syncDiv);
    div->setValueNotifyingHost (div->convertTo0to1 ((float) divIdx));
    const double cycle = SyncDiv::table[(size_t) divIdx].beats;
    std::printf ("division %s = %.4f beats\n", SyncDiv::table[(size_t) divIdx].name, cycle);
    FakePlayHead head;
    proc.setPlayHead (&head);

    const double sr = 48000.0; const int bs = 512;
    proc.prepareToPlay (sr, bs);
    while (! proc.bank->isReady()) juce::Thread::sleep (10);

    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    std::map<int, int64_t> onTime;
    int ons = 0, offs = 0, badLen = 0, seg0OffGrid = 0, wrongNote = 0, overlap = 0;
    int64_t t = 0;
    const int blocks = (int) (20.0 * sr / bs);   // 20 s at 120 BPM

    for (int b = 0; b < blocks; ++b)
    {
        head.ppq = (double) t / sr * head.bpm / 60.0;
        if (b == blocks - 40) head.playing = false;   // stop near the end
        midi.clear();
        proc.processBlock (buf, midi);
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            const int64_t at = t + m.samplePosition;
            if (msg.isNoteOn())
            {
                ++ons;
                const int n = msg.getNoteNumber();
                if (n != 60 && n != 64 && n != 67) ++wrongNote;
                if (onTime.count (n)) ++overlap;
                onTime[n] = at;
                if (n == 60)
                {
                    // segment 0 starts at phase 0 = on every cycle boundary
                    const double beat = (double) at / sr * 2.0;
                    const double err = std::abs (beat / cycle - std::round (beat / cycle)) * cycle;
                    if (ons > 1 && err > 32.0 / sr * 2.0 + 1e-9) ++seg0OffGrid;
                }
                std::printf ("on  %d at %.4fs (beat %.3f)\n", n, at / sr, at / sr * 2.0);
            }
            else if (msg.isNoteOff())
            {
                ++offs;
                const int n = msg.getNoteNumber();
                if (onTime.count (n))
                {
                    const double ms = (at - onTime[n]) / sr * 1000.0;
                    if (std::abs (ms - 100.0) > 0.05 && head.playing) ++badLen;
                    onTime.erase (n);
                }
            }
        }
        t += bs;
    }
    std::printf ("ons=%d offs=%d wrongNote=%d badLen=%d seg0OffGrid=%d overlap=%d hanging=%zu\n",
                 ons, offs, wrongNote, badLen, seg0OffGrid, overlap, onTime.size());
    proc.setPlayHead (nullptr);
    return (wrongNote || badLen || seg0OffGrid || overlap || ! onTime.empty() || ons == 0) ? 1 : 0;
}
