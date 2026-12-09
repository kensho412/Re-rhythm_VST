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

// Geometry of the orbit path for a ball position P: the three segments AJ, CI, BH
// cut by lines through P parallel to the triangle's sides.
struct OrbitGeom
{
    bool valid = false;
    V2 start[3], end[3];   // seg0 = A->J, seg1 = C->I, seg2 = B->H
    float len[3] {};
    float total = 0.0f;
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
        V2 H, J, I;
        const bool ok = pickRay (P, { TC.x - TB.x, TC.z - TB.z }, TA, TB, H)
                     && pickRay (P, { TA.x - TB.x, TA.z - TB.z }, TC, TA, J)
                     && pickRay (P, { TC.x - TA.x, TC.z - TA.z }, TB, TC, I);
        if (! ok) return g;
        g.H = H; g.J = J; g.I = I;
        g.start[0] = TA; g.end[0] = J;
        g.start[1] = TC; g.end[1] = I;
        g.start[2] = TB; g.end[2] = H;
        g.total = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            g.len[i] = std::hypot (g.end[i].x - g.start[i].x, g.end[i].z - g.start[i].z);
            g.total += g.len[i];
        }
        g.valid = g.total > 1e-6f;
        return g;
    }

    // Constant-speed position along AJ -> CI -> BH for phase in [0,1). Returns segment index.
    static int segmentAt (const OrbitGeom& g, double phase, V2* out)
    {
        const float d = (float) phase * g.total;
        int seg; float num, den;
        if (d <= g.len[0])                  { seg = 0; num = d;                         den = g.len[0]; }
        else if (d <= g.len[0] + g.len[1])  { seg = 1; num = d - g.len[0];              den = g.len[1]; }
        else                                { seg = 2; num = d - g.len[0] - g.len[1];   den = g.len[2]; }
        const float t = den > 1e-6f ? num / den : 0.0f;
        if (out != nullptr)
            *out = { g.start[seg].x + (g.end[seg].x - g.start[seg].x) * t,
                     g.start[seg].z + (g.end[seg].z - g.start[seg].z) * t };
        return seg;
    }

private:
    static float cross2 (float ax, float ay, float bx, float by) { return ax * by - ay * bx; }

    static bool raySeg (V2 P, V2 d, V2 s0, V2 s1, V2& out)
    {
        const float sx = s1.x - s0.x, sz = s1.z - s0.z;
        const float den = cross2 (d.x, d.z, sx, sz);
        if (std::abs (den) < 1e-6f) return false;
        const float qx = s0.x - P.x, qz = s0.z - P.z;
        const float t = cross2 (qx, qz, sx, sz) / den;
        const float u = cross2 (qx, qz, d.x, d.z) / den;
        if (t >= 0 && u >= 0 && u <= 1) { out = { P.x + t * d.x, P.z + t * d.z }; return true; }
        return false;
    }

    static bool pickRay (V2 P, V2 d, V2 s0, V2 s1, V2& out)
    {
        V2 p1, p2;
        const bool h1 = raySeg (P, d, s0, s1, p1);
        const bool h2 = raySeg (P, { -d.x, -d.z }, s0, s1, p2);
        if (h1 && h2)
        {
            const float d1 = (p1.x - P.x) * (p1.x - P.x) + (p1.z - P.z) * (p1.z - P.z);
            const float d2 = (p2.x - P.x) * (p2.x - P.x) + (p2.z - P.z) * (p2.z - P.z);
            out = d1 <= d2 ? p1 : p2;
            return true;
        }
        if (h1) { out = p1; return true; }
        if (h2) { out = p2; return true; }
        return false;
    }
};
} // namespace tri
