"""Writes native/one/gfxtext.h: the text of the Graphics settings tab (title, section, row names and notes).

  python -I native/tools/gen_gfxtext.py native/one/gfxrows.json native/one/gfxtext.h

gfxrows.json = each graphics setting with the label hashes of its row, read from the eboot's own tables (01.002.001:
the member records at 0xab7567b.. in member order, each one's attribute getter at 0x8b15e30..). The names, offsets and
defaults are the public list in HSgod's unlocker, issue 20 (OverkillLabs3), matched record for record by type and
default: all 108 agree - and 107 of them by the record's own name hash, joaat of the name with a small first letter
("record", "member_hash" in the file)."""
import json, re, sys

rows = json.load(open(sys.argv[1]))
ACR = {"Hdr": "HDR", "Taa": "TAA", "Fsr": "FSR", "Bvh": "BVH", "Lod": "LOD", "Rt": "RT", "Ssro": "SSRO", "Vrs": "VRS",
       "Gpu": "GPU", "Fps": "FPS", "Ssr": "SSR", "Msaa": "MSAA", "Pom": "POM", "Sim": "Sim", "Res": "Res"}
OVER = {"pOMQuality": "POM Quality", "DeepsurfaceQuality": "Deep Surface Quality",
        "DirectionalScreenSpaceShadowQuality": "Sun Screen Space Shadow Quality",
        "VolumetricsRaymarchResolutionUnclamped": "Volumetrics Raymarch Res Unclamped",
        "DirectionalShadowQuality": "Sun Shadow Quality", "RtDirectionalShadows": "RT Sun Shadows",
        "Taa": "TAA Quality", "Tessellation": "Tessellation Quality"}


def pretty(n):
    if n in OVER:
        return OVER[n]
    n = re.sub(r"Enabled$", "", n)
    w = re.findall(r"[A-Z]+(?![a-z])|[A-Z][a-z0-9]*|[a-z0-9]+", n.replace("_", " "))
    return " ".join(ACR.get(x.capitalize() if x.isupper() else x, ACR.get(x, x)) for x in w)


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff; h ^= h >> 11; h = (h + (h << 15)) & 0xffffffff
    return h


KIND = {"bool": "on / off", "quality": "quality level", "mode": "scaling ratio", "uint": "number", "int": "number",
        "float": "number"}
out, seen = [], {}


def add(h, text, why):
    assert 0 < len(text) < 100 and all(32 <= ord(c) < 127 for c in text) and '"' not in text and "\\" not in text, text
    assert h not in seen, (hex(h), text, seen.get(h))
    seen[h] = text
    out.append((h, text, why))


TAB = joaat("ps5fg_gfx_tab")
add(TAB, "Graphics Settings", "the tab's title (ours: GX_TAB_TITLE; owner, 2026-12-11: \"Graphics Settings\", not MVFG as on 12-09)")
# the page's three sections, as the Pro showed them top to bottom (2026-12-09): the video settings' struct (order 3),
# the advanced graphics settings' struct (order 2), the graphics settings' rows (order 1)
add(0x28a43c76, "Video", "the section of the video settings' rows (their struct's own attribute, getter 0x8b19230)")
add(0xe195934b, "Advanced Graphics", "the section of the advanced graphics rows (their struct's, getter 0x8b191f0)")
add(0x9a46cdb1, "Graphics", "the section of the fwGraphicsSettings rows")
# the video settings (fwVideoSettingsBase: UiOverlay, UiResolution, AdapterIndex, OutputIndex, RefreshRate,
# ResolutionFullscreen, TripleBuffered, FrameRateLimit, VSync - issue 20's names; adapterIndex and outputIndex are
# confirmed by their records' name hashes, the rest by their order and types): title, note, name, what the note says.
# Only the four a console shows: Refresh Rate (title 0x6bf143e4), Fullscreen Resolution (0xb287b54a) and Frame Rate Limit
# (0xb427dc53) are not rows there, and the text has to fit the game's data padding.
VIDEO = [(0xff7f05de, 0xd56256b3, "Adapter", "AdapterIndex - the graphics adapter (a PC setting)"),
         (0x51b058b3, 0x18ec72d6, "Output", "OutputIndex - the display output (a PC setting)"),
         (0x43998925, 0xd06f3e3c, "Triple Buffered", "TripleBuffered - on / off"),
         (0xfb0e70c2, 0x690e11f7, "VSync", "VSync - 0 to 2")]
for t, d, name, note in VIDEO:
    add(t, name, "Video." + note.split(" ")[0])
    add(d, note, "its note")
OWN = {"LensFlaresScreenResDivExponent": "Lens Flares Res Div Exponent"}
n = 0
titles = []  # the rows whose setting has no title label of its own: (the member's data = its record - 0x18, our label)
for r in rows:
    shown = (r["struct"] == "fwGraphicsSettings" and r["page"] == "7a62ca2d") or (r["struct"] != "fwGraphicsSettings" and r["page"] == "-")
    if not shown:
        continue
    short = "Graphics" if r["struct"] == "fwGraphicsSettings" else "AdvancedGraphics"
    if r["title"] == "-":
        if r["name"] == "ImposterQuality":  # not a row on the Pro (2026-12-09: Tree Tessellation, then Vehicle LOD Bias)
            continue
        h = joaat("ps5fg_gfx_" + r["name"])
        add(h, OWN.get(r["name"], pretty(r["name"])), "%s.%s (+%#x): no title label of its own, ours (GX_TITLE)" % (short, r["name"], r["off"]))
        titles.append((int(r["record"], 16) - 0x18, h, r["name"]))
        n += 1
        continue
    add(int(r["title"], 16), pretty(r["name"]), "%s.%s (+%#x)" % (short, r["name"], r["off"]))
    if r["desc"] != "-":
        add(int(r["desc"], 16), "%s - %s, default %s" % (r["name"], KIND[r["type"]], r["default"]), "its note")
    n += 1
L = ["/* gfxtext.h - GENERATED by native/tools/gen_gfxtext.py from native/one/gfxrows.json (not run by the build).",
     " * The text of the Graphics settings tab (gfxtab.inc): the console's text files hold none of these labels, so the tab's",
     " * rows came up without names. Each line: the label's hash as the game asks for it, the text, what it is. The row names",
     " * are the game's own names for its settings, spaced; a row's note names the setting, its kind and the default its",
     " * definition holds. %d rows. */" % n,
     "#define GX_TAB_TITLE 0x%08xu /* joaat(\"ps5fg_gfx_tab\"): a label of ours, the tab's title */" % TAB,
     "static const struct gx_text {", "    uint32_t hash;", "    const char *text;", "} GX_TEXT[] = {"]
for h, t, why in out:
    L.append("    {0x%08xu, \"%s\"}, /* %s */" % (h, t, why))
L.append("};")
L.append("#define GX_NTEXT (sizeof(GX_TEXT) / sizeof(GX_TEXT[0]))")
L += ["/* the rows whose setting has no title label in the game's definitions: the member's data (its record - 0x18, what a",
      " * row's member object points at) and the label of ours it gets (gfxtab_build.h: the title fallback) */",
      "static const struct gx_title {", "    uint32_t member;", "    uint32_t hash;", "} GX_TITLE[] = {"]
for m, h, name in titles:
    L.append("    {0x%08xu, 0x%08xu}, /* %s */" % (m, h, name))
L.append("};")
L.append("#define GX_NTITLE (sizeof(GX_TITLE) / sizeof(GX_TITLE[0]))")
open(sys.argv[2], "w", encoding="utf-8", newline="\n").write("\n".join(L) + "\n")
print(n, "rows,", len(out), "labels,", sum(len(t) + 1 for _, t, _ in out), "bytes of text; tab title hash %08x" % TAB)
for h, t, why in out[:3] + [o for o in out if "its note" not in o[2]][3:]:
    print("  %08x %-36s %s" % (h, t, why))
