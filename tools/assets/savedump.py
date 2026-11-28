# savedump.py <slotN-s.save> [section name or tag] [out.json]: decodes a Spider-Man Remastered save file (read-only).
# A save is an uncompressed DAT1: header {"1TAD", u32 8, u32 size, u32 section count}, then 12-byte section entries {u32 tag, u32 offset, u32 size}.
# One section per game system; the tag is the Insomniac CRC-32 of the system's name (HeroSystem, MissionSystem, RandomCrimeSystem, GlobalSaveTable...).
# Each section is a 4-byte prefix, then the serialized-JSON encoding configs use (ALERT's SerializedSection). Never write saves with this tool.
import io
import json
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "ALERT"))
import dat1lib.types.sections as sections   # noqa: E402

SYSTEMS = ["JJJVOSystem_DLC1", "JJJVOSystem_DLC2", "JJJVOSystem_DLC3", "DevstatsSegmentSystem", "Checkpoint", "MissionSystem", "RandomCrimeSystem",
           "VignetteSystem", "CollectiblePrefabSystem", "UnlockSystem", "ActorSaveSystem", "HeroSystem", "GlobalSaveTable", "EmergentVOSystem", "Progression",
           "Intel Towers", "ItemSpawner", "ChallengeSystem", "JJJVOSystem", "NewspaperSystem", "TwitterSystem", "Help System", "LandmarkSystem",
           "CombatChallengeSystem", "BenchmarkSystem", "TrophySystem", "DevCommentarySystem", "UISettingsMenuSystem", "Save"]


def crc(name):
    t = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0xEDB88320 if c & 1 else c >> 1
        t.append(c)
    v = 0xEDB88320
    for ch in name.encode():
        v = (v >> 8) ^ t[(v ^ ch) & 0xFF]
    return v


NAMES = {crc(n): n for n in SYSTEMS}


class _Section(sections.SerializedSection):
    """Root object only: a save section ends in padding that ALERT's loop would read as more objects."""
    TAG = 0
    TYPE = "save"

    def __init__(self, data, container):
        sections.Section.__init__(self, data, container)
        f = io.BytesIO(data)
        self._debug_depth = 0
        self.root = self._deserialize(f)
        self.extras = []


class _File:
    """What ALERT's serialized reader needs from its container: a version and key names by offset into the file's string area."""
    version = 202200   # dat1lib.VERSION_MSMR

    def __init__(self, data):
        self.data = data

    def get_string(self, offset):
        e = self.data.find(b"\x00", offset)
        return self.data[offset:e].decode("utf-8", "replace") if 0 <= offset < len(self.data) and e > 0 else "?%x" % offset


def decode(blob, container):
    import contextlib
    for skip in (4, 0, 8):
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                s = _Section(blob[skip:], container)
            return s.root
        except Exception:
            continue
    return None


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    d = open(sys.argv[1], "rb").read()
    magic, unk, size, n = struct.unpack_from("<4sIII", d, 0)
    if magic != b"1TAD":
        sys.exit("not a DAT1 save")
    want = sys.argv[2] if len(sys.argv) > 2 else None
    out = {}
    for k in range(n):
        tag, off, sz = struct.unpack_from("<III", d, 16 + k * 12)
        name = NAMES.get(tag, "%08X" % tag)
        if want and want not in (name, "%08X" % tag, "%08x" % tag):
            continue
        root = decode(d[off:off + sz], _File(d))
        out[name] = root
        print("%08X %-24s offset %6x size %6x %s" % (tag, name, off, sz, "decoded" if root is not None else "not decoded"))
    if len(sys.argv) > 3:
        json.dump(out, open(sys.argv[3], "w", encoding="utf-8"), indent=1, default=str)
        print("written", sys.argv[3])
    elif want:
        print(json.dumps(out, indent=1, default=str)[:6000])


if __name__ == "__main__":
    main()
