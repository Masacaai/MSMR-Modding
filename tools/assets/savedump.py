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


def decode_inventory(b):
    """'INVT', u32 count, then {u32 DDL type hash, u32 size, DDL blob} per item (ItemInventory load exe+1f56af0); blobs via ddlblob.py."""
    import ddlblob
    if b[:4] != b"TVNI":
        return None
    n = struct.unpack_from("<I", b, 4)[0]
    p, items = 8, []
    for _ in range(n):
        th, ln = struct.unpack_from("<II", b, p)
        p += 8
        try:
            items.append(ddlblob.decode(th, b[p:p + ln])[0])
        except Exception as e:
            items.append({"_type": "%08x" % th, "error": str(e)})
        p += ln
    return {"items": items, "trailing_bytes": len(b.rstrip(b"\x00")) - p}


def decode_hero(blob):
    """HeroSystem (load exe+841290): named chunks {u32 crc32(inventory class), u32 size, 'INVT'...}, then u32 version (3),
    the HeroCharacterManager block (exe+9179e0: u32 version, u32 count, {u32 character hash, u64 actor asset id}, bool if version >= 2),
    then a 'CHCH' chunk (version 1: bool HeroReplenishOnRespawn)."""
    names = {crc(n): n for n in ("GameGeneralInventory", "SunsetMissionInventory", "GameEquipInventory", "SunsetVanityInventory",
                                 "SunsetVanityEquippedInventory")}
    chars = {crc(n): n for n in ("Spider-Man", "PeterParker", "MaryJane", "MilesMorales", "YuriWatanabe", "Drone")}
    out, p = {}, 0
    while p + 12 <= len(blob) and blob[p + 8:p + 12] == b"TVNI":
        h, sz = struct.unpack_from("<II", blob, p)
        out[names.get(h, "%08x" % h)] = decode_inventory(blob[p + 8:p + 8 + sz])
        p += 8 + sz
    if p + 12 <= len(blob):
        ver, cver, n = struct.unpack_from("<III", blob, p)
        p += 12
        slots = {}
        for _ in range(min(n, 64)):
            h, a = struct.unpack_from("<IQ", blob, p)
            slots[chars.get(h, "%08x" % h)] = "%016x" % a
            p += 12
        out["version"], out["character_actors"] = ver, slots
    return out


_KEYNAMES = None


def keyname(h):
    """Name of a save key hash from recon/save_key_names_4.0630.txt (zone script strings), else the hex hash."""
    global _KEYNAMES
    if _KEYNAMES is None:
        _KEYNAMES = {}
        p = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "recon", "save_key_names_4.0630.txt")
        if os.path.exists(p):
            for line in open(p, encoding="utf-8"):
                line = line.strip()
                if line and not line.startswith("#"):
                    _KEYNAMES[crc(line)] = line
    return _KEYNAMES.get(h, "%08x" % h)


def decode_custom(name, b):
    """Small hand-written sections (each system's vtable slot 8 = load, slot 7 = save)."""
    if name == "ChallengeSystem":   # exe+5f1be0: u16 1, u16 0, u32 n, {u32 challenge hash, u32 best score, u8 medal tier}
        v, z, n = struct.unpack_from("<HHI", b, 0)
        rows = [struct.unpack_from("<IIB", b, 8 + 9 * i) for i in range(n)]
        return {"version": v, "challenges": [{"name": keyname(h), "score": s, "tier": t} for h, s, t in rows]}
    if name in ("NewspaperSystem", "JJJVOSystem", "JJJVOSystem_DLC1", "JJJVOSystem_DLC2", "JJJVOSystem_DLC3"):
        # exe+cb57b0 / exe+6619d0: u16 version, u16, u32 n (max 256), u32 hash[n], u8 state[n] (JJJVO version >= 2 then has more)
        v, z, n = struct.unpack_from("<HHI", b, 0)
        hs = struct.unpack_from("<%dI" % n, b, 8)
        st = b[8 + 4 * n:8 + 5 * n]
        return {"version": v, "entries": [{"name": keyname(h), "state": s} for h, s in zip(hs, st)], "rest": b[8 + 5 * n:].rstrip(b"\x00").hex()}
    if name == "GlobalSaveTable":   # u32 version 1, u32 n, {u32 key hash, float value}; keys named via recon/save_key_names_4.0630.txt
        v, n = struct.unpack_from("<II", b, 0)
        return {"version": v, "keys": {keyname(h): f for h, f in (struct.unpack_from("<If", b, 8 + 8 * i) for i in range(n))}}
    if name == "MissionSystem":   # "MSFX", u32 version (35); then MissionSystem base (exe+1fa9a20): u8 8, u32 n, n x {u32 mission hash, u32 MissionStates, u32 bits (objectives/flags, [I]), u8 completed count [I], u8}; more data follows (not decoded)
        if b[:4] != b"XFSM":
            return None
        ver = struct.unpack_from("<I", b, 4)[0]
        q = b[8:]
        n = struct.unpack_from("<I", q, 1)[0]
        rows = [struct.unpack_from("<IIBIB", q, 5 + 14 * i) for i in range(n)]
        states = ["kInactive", "kAvailable", "kActive", "kCompleteCleaning", "kCompleteFinished", "kFailed"]   # enum MissionStates
        rows = [struct.unpack_from("<IIIBB", q, 5 + 14 * i) for i in range(n)]
        return {"version": ver, "base_version": q[0], "missions": [{"name": keyname(h), "state": states[st] if st < 6 else st, "bits": "0x%x" % x,
                                                                   "completed": c, "last": z} for h, st, x, c, z in rows],
                "rest_bytes": len(q) - (5 + 14 * n)}
    if name == "UnlockSystem":   # save exe+e37c40: u8 version 4, u32 value, u8 flag (the load, exe+e37c80, only reads version 1)
        return {"version": b[0], "value": struct.unpack_from("<I", b, 1)[0], "flag": b[5] if len(b) > 5 else None}
    return None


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
        blob = d[off:off + sz]
        root = decode_hero(blob) if name == "HeroSystem" else (decode_custom(name, blob) or decode(blob, _File(d)))
        out[name] = root
        print("%08X %-24s offset %6x size %6x %s" % (tag, name, off, sz, "decoded" if root is not None else "not decoded"))
    if len(sys.argv) > 3:
        json.dump(out, open(sys.argv[3], "w", encoding="utf-8"), indent=1, default=str)
        print("written", sys.argv[3])
    elif want:
        print(json.dumps(out, indent=1, default=str)[:6000])


if __name__ == "__main__":
    main()
