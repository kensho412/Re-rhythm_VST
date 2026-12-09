// Runs the ported engine on a synthetic height map and prints a trajectory CSV.
// Tests/reference_td.py runs the original TD Python code on the same map; compare_engine.sh diffs them.
#include "TriEngine.h"
#include <cstdio>
#include <vector>

int main()
{
    std::vector<float> map (tri::MAP * tri::MAP);
    for (int y = 0; y < tri::MAP; ++y)
        for (int x = 0; x < tri::MAP; ++x)
            map[(size_t) (y * tri::MAP + x)] = 0.5f + 0.25f * std::sin (x * 0.21f) * std::cos (y * 0.17f) + 0.004f * (float) x;

    tri::TriEngine e;
    e.drop ({ -40.0f, 30.0f });
    const double period = 2.0, dt = 1.0 / 60.0;
    double phase = 0.0;
    int lastSeg = -1, events = 0;
    std::printf ("frame,x,y,z,seg,event\n");
    for (int f = 0; f < 1200; ++f)
    {
        e.step ((float) dt, map.data());
        phase = std::fmod (phase + dt / period, 1.0);
        const auto g = e.geometry();
        int seg = -1, ev = 0;
        if (g.valid)
        {
            seg = tri::TriEngine::segmentAt (g, phase, nullptr);
            if (seg != lastSeg) { lastSeg = seg; ev = 1; ++events; }
        }
        std::printf ("%d,%.4f,%.4f,%.4f,%d,%d\n", f, e.pos[0], e.pos[1], e.pos[2], seg, ev);
    }
    std::fprintf (stderr, "events=%d\n", events);
    return 0;
}
