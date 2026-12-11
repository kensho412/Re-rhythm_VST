"""Cut every rhythm-prior triangle out of Fig. 3b of
Jacoby et al. (2024) Nature Human Behaviour 8, 846-877 (CC BY 4.0), PDF page 5 / journal page 850.

The figure's raster (extract with `pdfimages -f 5 -l 5 -j paper.pdf fig`) holds only the 39
triangles on grey panels; labels and red crosses are vector overlays and are not in it.

Each triangle is detected, cropped so it lands exactly on the plugin's physics triangle
(A(-100,73) B(100,73) C(0,-98) in a 200 x 200 world -> apex at 1 % from the top, base at
86.5 %, full width), resampled to 600 x 600 and saved as Resources/terrain/<Country>_<Variant>.jpg.

usage: python extract_terrains.py fig-000.jpg <out dir> [old crops dir for default matching] [catalog header to write]
"""
import sys, os, json
import numpy as np
from PIL import Image
from scipy import ndimage

# Layout of Fig. 3b: (row, column) -> (country, variant label) in reading order.
LAYOUT = {
    (0, 0): ("US", "Boston-WM"), (0, 1): ("US", "NYC-NM"), (0, 2): ("UK", "LM"), (0, 3): ("UK", "ST"),
    (0, 4): ("Sweden", "LM"), (0, 5): ("Japan", "WM"),
    (1, 0): ("US", "Boston-ST"), (1, 1): ("US", "NYC-WM"), (1, 2): ("Bulgaria", "DA"), (1, 3): ("Turkey", "LM"),
    (1, 4): ("Korea", "WM"), (1, 5): ("Japan", "LM"),
    (2, 0): ("US", "OL"), (2, 1): ("US", "NYC-LM"), (2, 2): ("Bulgaria", "LM"), (2, 3): ("Turkey", "ST"),
    (2, 4): ("Korea", "LM"), (2, 5): ("Japan", "ST"),
    (3, 0): ("Bolivia", "San Borja-NM"), (3, 4): ("Korea", "ST"), (3, 5): ("China", "NM"),
    (4, 0): ("Bolivia", "Tsimane-NM"),
    (5, 0): ("Bolivia", "La Paz-NM"), (5, 1): ("Brazil", "LM"), (5, 2): ("Mali", "LM"), (5, 3): ("Mali", "DA"),
    (5, 4): ("Mali", "ST"), (5, 5): ("India", "LM"),
    (6, 0): ("Bolivia", "La Paz-ST"), (6, 1): ("Brazil", "OL"), (6, 3): ("Botswana", "Etsha-LM"),
    (6, 4): ("Botswana", "San-LM"), (6, 5): ("India", "NM"),
    (7, 0): ("Bolivia", "Santa Cruz-NM"), (7, 1): ("Uruguay", "LM"), (7, 2): ("Uruguay", "ST"),
    (7, 3): ("Namibia", "NM"), (7, 4): ("Namibia", "LM"), (7, 5): ("India", "OL"),
}

APEX_V, BASE_V = 0.01, 0.865   # physics triangle in normalised image coords (from top)
OUT = 600


def slug(s):
    return "".join(ch for ch in s if ch.isalnum())


def main(fig, outdir, olddir=None, catalog=None):
    img = np.asarray(Image.open(fig).convert("RGB")).astype(np.float32)
    grey = np.array([221.0, 221.0, 221.0])
    panel = np.median(img.reshape(-1, 3)[np.all(np.abs(img.reshape(-1, 3) - grey) < 8, axis=1)], axis=0)
    diff = np.abs(img - panel).max(axis=2)
    is_page_white = img.min(axis=2) > 250
    mask = diff > 6
    lab, n = ndimage.label(mask)
    objs = ndimage.find_objects(lab)

    tris = []
    for i, sl in enumerate(objs):
        h = sl[0].stop - sl[0].start; w = sl[1].stop - sl[1].start
        if not (150 < w < 400 and 0.7 < h / w < 1.0):
            continue
        comp = lab[sl] == i + 1
        fill = comp.mean()
        if not (0.4 < fill < 0.6):          # a triangle fills ~half its bbox
            continue
        if is_page_white[sl][comp].mean() > 0.5:
            continue
        tris.append((sl, comp))
    print("triangles found:", len(tris))

    # Column / row clustering on centres.
    cx = np.array([(s[1].start + s[1].stop) / 2 for s, _ in tris])
    cy = np.array([(s[0].start + s[0].stop) / 2 for s, _ in tris])
    colw = (cx.max() - cx.min()) / 5.0
    rowh = (cy.max() - cy.min()) / 7.0
    cols = np.rint((cx - cx.min()) / colw).astype(int)
    rows = np.rint((cy - cy.min()) / rowh).astype(int)

    os.makedirs(outdir, exist_ok=True)
    out = []
    seen = set()
    for (sl, comp), r, c in zip(tris, rows, cols):
        key = (int(r), int(c))
        assert key in LAYOUT, f"unexpected triangle at row {r} col {c}"
        assert key not in seen, key
        seen.add(key)
        country, variant = LAYOUT[key]
        y0, y1 = sl[0].start, sl[0].stop
        x0, x1 = sl[1].start, sl[1].stop
        # Map bbox so apex -> APEX_V, base -> BASE_V, sides -> 0 / 1.
        H = (y1 - y0) / (BASE_V - APEX_V)
        top = y0 - APEX_V * H
        box = (x0, top, x1, top + H)
        crop = Image.fromarray(img.astype(np.uint8)).transform(
            (OUT, OUT), Image.Transform.EXTENT, box, resample=Image.Resampling.BICUBIC,
            fill=1, fillcolor=tuple(int(v) for v in panel))
        name = f"{country}_{slug(variant)}.jpg"
        crop.save(os.path.join(outdir, name), quality=95)
        out.append({"country": country, "variant": variant, "file": name, "row": int(r), "col": int(c),
                    "bbox": [int(x0), int(y0), int(x1), int(y1)]})
    missing = set(LAYOUT) - seen
    assert not missing, f"missing {missing}"

    # Pick each country's default variant: the one closest to the user's earlier crop.
    if olddir:
        def tri_vec(path):
            a = np.asarray(Image.open(path).convert("L").resize((96, 96), Image.Resampling.BILINEAR), np.float32)
            yy, xx = np.mgrid[0:96, 0:96] / 95.0
            inside = (yy > 0.05) & (yy < 0.83) & (np.abs(xx - 0.5) < (yy - APEX_V) / (BASE_V - APEX_V) * 0.5 - 0.04)
            v = a[inside]; v = v - v.mean()
            return v / (np.linalg.norm(v) + 1e-9)
        for country in sorted({o["country"] for o in out}):
            old = os.path.join(olddir, country + ".jpg")
            if not os.path.exists(old):
                continue
            ov = tri_vec(old)
            scores = [(float(ov @ tri_vec(os.path.join(outdir, o["file"]))), o) for o in out if o["country"] == country]
            scores.sort(key=lambda t: -t[0])
            for o in out:
                if o["country"] == country:
                    o["default"] = o is scores[0][1]
            print(f"{country:9s} default={scores[0][1]['variant']:14s} " +
                  "  ".join(f"{o['variant']}:{s:.2f}" for s, o in scores))

    with open(os.path.join(outdir, "terrains.json"), "w") as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    if catalog:
        write_catalog(out, catalog)


ORDER = ["Bolivia", "Botswana", "Brazil", "Bulgaria", "China", "India", "Japan", "Korea",
         "Mali", "Namibia", "Sweden", "Turkey", "UK", "US", "Uruguay"]
CODES = ["bl", "bt", "br", "bg", "ch", "id", "jp", "kr", "ml", "nm", "sw", "tk", "uk", "us", "ur"]
# Approximate marker position (lat, lon) on the world-map picker. Country interiors, nudged apart where
# neighbours would overlap (Namibia/Botswana, Bulgaria/Turkey, Korea/Japan); not the exact study sites.
LATLON = {"Bolivia": (-16.5, -64.5), "Botswana": (-22.5, 25.5), "Brazil": (-10.0, -51.0),
          "Bulgaria": (43.5, 24.0), "China": (34.0, 103.0), "India": (22.0, 79.0),
          "Japan": (37.0, 139.5), "Korea": (36.5, 127.5), "Mali": (17.0, -3.5),
          "Namibia": (-20.5, 16.0), "Sweden": (62.0, 15.5), "Turkey": (39.0, 35.5),
          "UK": (53.5, -2.0), "US": (39.5, -98.0), "Uruguay": (-32.8, -56.0)}


def write_catalog(items, path):
    items = sorted(items, key=lambda o: (ORDER.index(o["country"]), o["row"], o["col"]))
    vlines, clines, idx = [], [], 0
    for ci, c in enumerate(ORDER):
        vs = [o for o in items if o["country"] == c]
        d = [i for i, o in enumerate(vs) if o.get("default")]
        la, lo = LATLON[c]
        clines.append(f'    {{ "{c}", "{CODES[ci]}", {idx}, {len(vs)}, {d[0] if d else 0}, {la:.1f}f, {lo:.1f}f }},')
        for o in vs:
            res = o["file"].replace(".", "_").replace("-", "_")
            vlines.append(f'    {{ "{o["variant"]}", "{res}" }},   // {c} {o["variant"]} (Fig. 3b row {o["row"] + 1}, col {o["col"] + 1})')
            idx += 1
    maxv = max(sum(1 for o in items if o["country"] == c) for c in ORDER)
    nl = "\n"
    src = f"""#pragma once
// Generated by packaging/extract_terrains.py from Fig. 3b of
// Jacoby, N. et al. Commonality and variation in mental representations of music revealed by a
// cross-cultural comparison of rhythm priors in 15 countries. Nat. Hum. Behav. 8, 846-877 (2024).
// https://doi.org/10.1038/s41562-023-01800-9  (CC BY 4.0)
//
// Groups: NM non-musicians, WM musicians (Western), LM musicians (local), DA dancers,
//         ST students (non-musicians), OL online.

namespace TerrainCatalog
{{
struct Variant {{ const char* label; const char* resource; }};
// lat/lon: approximate marker position on the world-map picker (degrees).
struct Country {{ const char* name; const char* code; int firstMap; int numVariants; int defaultVariant; float lat, lon; }};

constexpr int numCountries = {len(ORDER)};
constexpr int numMaps = {idx};
constexpr int maxVariants = {maxv};

inline constexpr Variant variants[numMaps] = {{
{nl.join(vlines)}
}};

// Index order matches the parameter IDs country0..country14 of v0.1-v0.3 (used to migrate old states).
inline constexpr Country countries[numCountries] = {{
{nl.join(clines)}
}};
}} // namespace TerrainCatalog
"""
    with open(path, "w") as f:
        f.write(src)


if __name__ == "__main__":
    main(*sys.argv[1:])
