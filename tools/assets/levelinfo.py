# levelinfo.py <what> [filter]: reads levels/i20_city/i20_city.level from the archive (read-only, nothing written) and lists
#   zones        every zone path the level names (12,337), optionally filtered by a regex
#   regions      every overlay/instance region path (1,887)
#   checkpoints  every checkpoint name (CHK_*, 2,177)
#   missions     mission names with their objectives (name, checkpoint, lighting, crimes allowed, character) from the level's mission data
#   triggers     overlay load rules (DuringMissionObjectives, MissionState, MissionComplete, FactionBase ... triggers) with their mission and objectives
# The level's serialized section 0x339C970E holds missions, objectives and overlay triggers; see docs/internals/zones-and-mission-data.md.
import contextlib
import io
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "ALERT"))
sys.path.insert(0, HERE)
import dat1lib            # noqa: E402
import dat1lib.crc64 as crc64   # noqa: E402
import savedump           # noqa: E402

ARCHIVE = os.environ.get("MSMR_ARCHIVE", r"C:\Program Files (x86)\Steam\steamapps\common\Marvel's Spider-Man Remastered\asset_archive")


def level_bytes():
    with contextlib.redirect_stdout(io.StringIO()):
        toc = dat1lib.read(open(os.path.join(ARCHIVE, "toc"), "rb"))
        toc.set_archives_dir(ARCHIVE)
    return toc.extract_asset(toc.get_asset_entries_by_assetid(crc64.hash("levels/i20_city/i20_city.level"))[0])


def serialized_objects(d):
    """Every serialized object of section 0x339C970E (walks the 0x03150044 markers)."""
    dat = d[36:]
    n = struct.unpack_from("<I", dat, 12)[0]
    secs = {t: (o, s) for t, o, s in (struct.unpack_from("<III", dat, 16 + 12 * i) for i in range(n))}
    o, s = secs[0x339C970E]
    blob = dat[o:o + s]
    mk = struct.pack("<I", 0x03150044)
    cont = savedump._File(dat)
    i = 0
    while True:
        i = blob.find(mk, i)
        if i < 0:
            break
        # decode a bounded window so the walk stays linear
        r = savedump.decode(blob[i - 4:i + 0x20000], cont)
        if isinstance(r, dict):
            yield r
        i += 4


def main(what, flt):
    d = level_bytes()
    rx = re.compile(flt, re.I) if flt else None
    keep = (lambda s: rx.search(s)) if rx else (lambda s: True)
    if what in ("zones", "regions"):
        ext = rb"zone" if what == "zones" else rb"region"
        for z in sorted(set(m.decode() for m in re.findall(rb"[A-Za-z0-9_/.\-]+\." + ext, d))):
            if keep(z):
                print(z)
    elif what == "checkpoints":
        for c in sorted(set(m.decode() for m in re.findall(rb"CHK_[A-Za-z0-9_]+", d))):
            if keep(c):
                print(c)
    elif what in ("missions", "triggers"):
        seen = set()
        for r in serialized_objects(d):
            js = json.dumps(r, default=str)
            if js in seen:
                continue
            seen.add(js)
            if what == "missions" and "Objectives" in r:
                objs = r["Objectives"] if isinstance(r["Objectives"], list) else [r["Objectives"]]
                names = []
                for o in objs:
                    if not isinstance(o, dict):
                        continue
                    ob = (o.get("Objective") or {}).get("Obj") or {}
                    if not isinstance(ob, dict):
                        continue
                    names.append("%s [%s]" % (ob.get("ObjectiveName", "?"), ", ".join("%s=%s" % (k, ob[k]) for k in ("Checkpoint", "LightingMode", "AllowCrimes", "HeroCharacter") if k in ob)))
                line = " | ".join(names)
                if keep(line):
                    print(line)
            elif what == "triggers" and ("OverlayTrigger" in r or "Trigger" in r):
                t = r.get("OverlayTrigger", r)
                t = t.get("Trigger", {}) if isinstance(t, dict) else {}
                if not isinstance(t, dict) or not t.get("Type"):
                    continue
                line = "%s %s" % (t.get("Type"), json.dumps(t.get("Obj"), default=str))
                if keep(line) and line not in seen:
                    seen.add(line)
                    print(line)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
