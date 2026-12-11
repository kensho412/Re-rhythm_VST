#pragma once
// Port of TriSystem.toe base2/physics + base2/orbit_engine (TouchDesigner) to plain C++.
// Pure code with no JUCE dependency so it can be unit-tested headless.

#include <cmath>
#include <algorithm>

namespace tri
{
struct V2 { float x = 0.0f, z = 0.0f; };

// Scene constants, identical to the TD project.
constexpr float WORLD   = 200.0f;              // terrain width (Grid SOP size)
constexpr float HS      = 20.0f;               // GLSL  p.y += h * 20
constexpr float R       = 2.0f;                // physics ball radius
constexpr float ORBIT_Y = 20.0f;               // constant height of the orbit ball
constexpr float K          = WORLD / 1926.0f;
constexpr float GRAVITY    = 490.0f * K;
constexpr float ROLL_ACCEL = 5.0f;
constexpr float ROLL_DAMP  = 0.999f;
constexpr float MAX_SPEED  = 2000.0f * K;
constexpr int   MAP        = 64;               // physics height map resolution (res1 TOP)

// Triangle table "tri" of the TD project.
constexpr V2 TA { -100.0f,  73.0f };
constexpr V2 TB {  100.0f,  73.0f };
constexpr V2 TC {    0.0f, -98.0f };

inline float clamp01 (float v) { return std::min (std::max (v, 0.0f), 1.0f); }

// Bilinear sample of a MAP x MAP map, row 0 = bottom (TD numpyArray convention),
// half-texel offset identical to the GLSL texture lookup.
inline float sampleMap (const float* m, float u, float v)
{
    u = clamp01 (u); v = clamp01 (v);
    const float fx = u * MAP - 0.5f, fy = v * MAP - 0.5f;
    int x0 = (int) std::floor (fx), y0 = (int) std::floor (fy);
    x0 = std::min (std::max (x0, 0), MAP - 1);
    y0 = std::min (std::max (y0, 0), MAP - 1);
    const int x1 = std::min (x0 + 1, MAP - 1), y1 = std::min (y0 + 1, MAP - 1);
    const float tx = clamp01 (fx - (float) x0), ty = clamp01 (fy - (float) y0);
    const float a = m[y0 * MAP + x0] * (1 - tx) + m[y0 * MAP + x1] * tx;
    const float b = m[y1 * MAP + x0] * (1 - tx) + m[y1 * MAP + x1] * tx;
    return a * (1 - ty) + b * ty;
}

// World height of the terrain surface: uv = (x, -z)/WORLD + 0.5
inline float terrainY (const float* m, float x, float z)
{
    return sampleMap (m, x / WORLD + 0.5f, -z / WORLD + 0.5f) * HS;
}

inline float edgeFn (V2 a, V2 b, V2 p) { return (p.x - a.x) * (b.z - a.z) - (p.z - a.z) * (b.x - a.x); }

inline bool insideTri (V2 p)
{
    const float e0 = edgeFn (TA, TB, p), e1 = edgeFn (TB, TC, p), e2 = edgeFn (TC, TA, p);
    return (e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0);
}

inline V2 closestOnSeg (V2 p, V2 s0, V2 s1)
{
    const float vx = s1.x - s0.x, vz = s1.z - s0.z, l2 = vx * vx + vz * vz;
    if (l2 <= 1e-12f) return s0;
    float t = ((p.x - s0.x) * vx + (p.z - s0.z) * vz) / l2;
    t = std::min (std::max (t, 0.0f), 1.0f);
    return { s0.x + t * vx, s0.z + t * vz };
}

inline V2 keepInside (V2 p)
{
    if (insideTri (p)) return p;
    const V2 a = closestOnSeg (p, TA, TB), b = closestOnSeg (p, TB, TC), c = closestOnSeg (p, TC, TA);
    auto d = [p] (V2 q) { return (p.x - q.x) * (p.x - q.x) + (p.z - q.z) * (p.z - q.z); };
    const float da = d (a), db = d (b), dc = d (c);
    if (da <= db && da <= dc) return a;
    if (db <= da && db <= dc) return b;
    return c;
}

// Rhythm triangle of Jacoby et al. (2024), Nat. Hum. Behav. 8, 846-877.
// A rhythm with inter-onset intervals (s1, s2, s3) is the point (s1 P1 + s2 P2 + s3 P3) / s (p. 860),
// with P1 = A (bottom left), P2 = B (bottom right), P3 = C (apex).
// The priors in Fig. 3b are drawn only over the inner triangle where every interval is >= 300 ms of a
// 2000 ms cycle (p. 848), i.e. every proportion is >= 0.15. The terrain images fill the physics triangle,
// so a ball at barycentric (b1, b2, b3) stands for the proportions s_i / s = INNER_MIN + INNER_SPAN * b_i.
constexpr float INNER_MIN  = 0.15f;
constexpr float INNER_SPAN = 1.0f - 3.0f * INNER_MIN;   // 0.55

// Barycentric coordinates of p with respect to (A, B, C), clamped to the triangle and normalised.
inline void barycentric (V2 p, float& b1, float& b2, float& b3)
{
    const float den = (TB.z - TC.z) * (TA.x - TC.x) + (TC.x - TB.x) * (TA.z - TC.z);
    b1 = ((TB.z - TC.z) * (p.x - TC.x) + (TC.x - TB.x) * (p.z - TC.z)) / den;
    b2 = ((TC.z - TA.z) * (p.x - TC.x) + (TA.x - TC.x) * (p.z - TC.z)) / den;
    b1 = std::max (b1, 0.0f); b2 = std::max (b2, 0.0f);
    b3 = std::max (1.0f - b1 - b2, 0.0f);
    const float s = b1 + b2 + b3;
    b1 /= s; b2 /= s; b3 /= s;
}

// Orbit for a ball position P (TD construction): lines through P parallel to the triangle's sides cut
// the sides at H (on AB, parallel to BC), I (on BC, parallel to CA) and J (on CA, parallel to AB).
// The orbit runs H->B, I->C, J->A, so each segment ends at a corner; |HB| : |IC| : |JA| = b1 : b2 : b3.
// The note of a corner is sent when the orbit reaches it, i.e. when the next segment starts:
// seg0 (H->B) starts as A is reached, seg1 (I->C) as B is reached, seg2 (J->A) as C is reached.
// Timing follows Jacoby's rhythm triangle: segment i takes the share w[i] = s_i / s of the cycle, so one
// cycle plays A, waits s1, plays B, waits s2, plays C, waits s3. (The drawn lengths are proportional to b,
// the durations to 0.15 + 0.55 b, so the orbit's speed differs slightly between segments.)
struct OrbitGeom
{
    bool valid = false;
    V2 start[3], end[3];   // seg0 = H->B, seg1 = I->C, seg2 = J->A
    float len[3] {};       // drawn lengths (display only)
    float w[3] {};         // interval proportions s1/s, s2/s, s3/s (timing)
    float total = 0.0f;    // sum of w (= 1)
    V2 H, J, I, P;
};

class TriEngine
{
public:
    float pos[3] { 0.0f, HS + R, 0.0f };
    float vx = 0.0f, vz = 0.0f, vy = 0.0f;

    void drop (V2 p)
    {
        const V2 q = keepInside (p);
        pos[0] = q.x; pos[1] = HS + R + 30.0f; pos[2] = q.z;   // DROP_H
        vx = vz = vy = 0.0f;
    }

    // One physics frame (TD runs it once per frame, dt clamped to [1/240, 1/20]).
    void step (float dt, const float* map)
    {
        dt = std::min (std::max (dt, 1.0f / 240.0f), 1.0f / 20.0f);

        auto slope = [map] (float x, float z, float& sx, float& sz)
        {
            const float e = WORLD / MAP;
            sx = (terrainY (map, x + e, z) - terrainY (map, x - e, z)) / (2 * e);
            sz = (terrainY (map, x, z + e) - terrainY (map, x, z - e)) / (2 * e);
        };

        const float groundY = terrainY (map, pos[0], pos[2]) + R;
        const bool onGround = pos[1] <= groundY + 0.5f;

        if (onGround)
        {
            float sx, sz;
            slope (pos[0], pos[2], sx, sz);
            vx += -sx * ROLL_ACCEL * dt;
            vz += -sz * ROLL_ACCEL * dt;
            vx *= ROLL_DAMP; vz *= ROLL_DAMP;
            const float sp = std::hypot (vx, vz);
            if (sp > MAX_SPEED) { vx *= MAX_SPEED / sp; vz *= MAX_SPEED / sp; }
            pos[1] = groundY; vy = 0.0f;
        }
        else
        {
            vx *= 0.999f; vz *= 0.999f;
            vy -= GRAVITY * dt;
        }

        pos[0] += vx * dt; pos[2] += vz * dt; pos[1] += vy * dt;

        const float g2 = terrainY (map, pos[0], pos[2]) + R;
        if (pos[1] < g2) { pos[1] = g2; vy = 0.0f; }

        const V2 P = keepInside ({ pos[0], pos[2] });
        if ((P.x - pos[0]) * (P.x - pos[0]) + (P.z - pos[2]) * (P.z - pos[2]) > 1e-8f)
        {
            pos[0] = P.x; pos[2] = P.z; vx *= 0.5f; vz *= 0.5f;
        }
    }

    OrbitGeom geometry() const { return geometryFor ({ pos[0], pos[2] }); }

    static OrbitGeom geometryFor (V2 P)
    {
        OrbitGeom g;
        g.P = P;
        float b[3];
        barycentric (P, b[0], b[1], b[2]);
        const V2 corner[3] { TA, TB, TC };
        auto mix = [] (V2 a, V2 c, float t) { return V2 { a.x * t + c.x * (1.0f - t), a.z * t + c.z * (1.0f - t) }; };
        g.H = mix (TA, TB, b[0]);   // on AB, same b1 as P
        g.I = mix (TB, TC, b[1]);   // on BC, same b2 as P
        g.J = mix (TC, TA, b[2]);   // on CA, same b3 as P
        const V2 cut[3] { g.H, g.I, g.J };
        for (int i = 0; i < 3; ++i)
        {
            g.w[i] = INNER_MIN + INNER_SPAN * b[i];
            g.start[i] = cut[i];
            g.end[i] = corner[(i + 1) % 3];
            g.len[i] = std::hypot (g.end[i].x - g.start[i].x, g.end[i].z - g.start[i].z);
            g.total += g.w[i];
        }
        g.valid = g.total > 1e-6f;
        return g;
    }

    // Position along H->B, I->C, J->A for phase in [0,1); each segment takes the share w[i] of the cycle.
    // The returned index is also the corner just reached (0 = A, 1 = B, 2 = C).
    static int segmentAt (const OrbitGeom& g, double phase, V2* out)
    {
        const float d = (float) phase * g.total;
        int seg; float num, den;
        if (d <= g.w[0])                { seg = 0; num = d;                   den = g.w[0]; }
        else if (d <= g.w[0] + g.w[1])  { seg = 1; num = d - g.w[0];          den = g.w[1]; }
        else                            { seg = 2; num = d - g.w[0] - g.w[1]; den = g.w[2]; }
        const float t = den > 1e-6f ? num / den : 0.0f;
        if (out != nullptr)
            *out = { g.start[seg].x + (g.end[seg].x - g.start[seg].x) * t,
                     g.start[seg].z + (g.end[seg].z - g.start[seg].z) * t };
        return seg;
    }
};
} // namespace tri
