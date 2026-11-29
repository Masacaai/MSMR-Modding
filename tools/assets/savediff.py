# savediff.py <old.save> <new.save> [--only Section,Section]: what changed between two saves (read-only). Decodes both with savedump.py and prints, per section,
# the keys that were added, removed or changed (GlobalSaveTable flags, mission states, challenge scores, inventory item counts...).
# Use: copy a save before an action in game, copy it again after, diff the two to learn which flags and states the action touches.
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import savedump   # noqa: E402


def decode_all(path):
    import contextlib
    import io
    import struct
    d = open(path, "rb").read()
    n = struct.unpack_from("<I", d, 12)[0]
    out = {}
    for k in range(n):
        tag, off, sz = struct.unpack_from("<III", d, 16 + k * 12)
        name = savedump.NAMES.get(tag, "%08X" % tag)
        blob = d[off:off + sz]
        with contextlib.redirect_stdout(io.StringIO()):
            root = savedump.decode_hero(blob) if name == "HeroSystem" else (savedump.decode_custom(name, blob) or savedump.decode(blob, savedump._File(d)))
        out[name] = root if root is not None else {"_raw_size": sz, "_raw_hash": hash(blob)}
    return out


def flatten(o, prefix=""):
    """Dict of path -> scalar; lists of named records are keyed by their name/ItemGuid so reordering is not a change."""
    out = {}
    if isinstance(o, dict):
        for k, v in o.items():
            out.update(flatten(v, "%s.%s" % (prefix, k) if prefix else str(k)))
    elif isinstance(o, list):
        for i, v in enumerate(o):
            key = i
            if isinstance(v, dict):
                key = v.get("name") or v.get("ItemGuid") or v.get("hash") or i
            out.update(flatten(v, "%s[%s]" % (prefix, key)))
    else:
        out[prefix] = o
    return out


def main(a, b, only=None):
    A, B = flatten(decode_all(a)), flatten(decode_all(b))
    per = {}
    for k in sorted(set(A) | set(B)):
        sec = k.split(".")[0].split("[")[0]
        if A.get(k, "<absent>") != B.get(k, "<absent>"):
            per[sec] = per.get(sec, 0) + 1
            if only is None or sec in only:
                print("%-90s %s -> %s" % (k, json.dumps(A.get(k, "<absent>"), default=str), json.dumps(B.get(k, "<absent>"), default=str)))
    print("changed values per section:", ", ".join("%s %d" % kv for kv in sorted(per.items(), key=lambda x: -x[1])))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    only = sys.argv[sys.argv.index("--only") + 1].split(",") if "--only" in sys.argv else None
    main(sys.argv[1], sys.argv[2], only)
