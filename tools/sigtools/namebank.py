# namebank.py: one place to turn any hash this game uses back into a name.
#
#   namebank.py build                  collect names from every source below into tools/assets/out/namebank.pkl (game-derived, git-ignored)
#   namebank.py add <file> [...]       add every identifier-like token of any text/JSON/TSV file (zone census, config JSON, logs)
#   namebank.py <hash> [...]           look up 32-bit (8 hex digits) or 64-bit (16 hex digits) hashes
#   namebank.py hash <name> [...]      print every hash of a name
#
# Hash functions covered (all in use in Spider-Man.exe 4.0630.0.0):
#   crc32      Insomniac CRC-32 (init/poly 0xEDB88320, no final xor): type, event, pin, enum, save keys, string ids
#   crc32l     the same of the lower-cased name
#   fnv1       Wwise FNV-1 32 of the lower-cased name: events, states, switches, banks
#   crc64      asset ids: ALERT's dat1lib.crc64 of the normalised path (lower case, backslashes)
# Sources: the exe's strings (fx.py hashdict), recon/*.txt names (save keys, Wwise script names, script nodes, enums, events, DDL types and
# fields), the level asset's strings and zone census TSVs found in the scratch/out folders, extracted config JSON, and anything given to `add`.
import os
import pickle
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(ROOT, "tools", "assets", "out")
BANK = os.path.join(OUT, "namebank.pkl")
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "ALERT"))

TOKEN = re.compile(rb"[A-Za-z_][A-Za-z0-9_\-./\\ ]{1,120}")


def crc32(s):
    import fx
    return fx.crc(s)


def fnv1(s):
    h = 2166136261
    for c in s.lower().encode("utf-8", "ignore"):
        h = (h * 16777619) & 0xFFFFFFFF
        h ^= c
    return h


def crc64(s):
    try:
        import dat1lib.crc64 as c64
        return c64.hash(s)
    except Exception:
        return None


def hashes(name):
    out = {"crc32": crc32(name), "crc32l": crc32(name.lower()), "fnv1": fnv1(name)}
    if "/" in name or "\\" in name or "." in name:
        h = crc64(name.replace("/", "\\").lower())
        if h is not None:
            out["crc64"] = h
    return out


def tokens_of_file(path):
    data = open(path, "rb").read()
    out = set()
    for m in TOKEN.finditer(data):
        t = m.group(0).decode("utf-8", "ignore").strip(" .-/\\")
        if 2 <= len(t) <= 120:
            out.add(t)
            # split compound values (paths, "a=b; c=d")
            for part in re.split(r"[ ;=,|\[\]{}\"']", t):
                if len(part) >= 2:
                    out.add(part)
    return out


def load():
    if os.path.exists(BANK):
        return pickle.load(open(BANK, "rb"))
    return {"names": set(), "index": {}}


def save(bank):
    os.makedirs(OUT, exist_ok=True)
    idx = {}
    for n in bank["names"]:
        for kind, h in hashes(n).items():
            idx.setdefault((kind, h), set()).add(n)
    bank["index"] = idx
    pickle.dump(bank, open(BANK, "wb"))
    print("%d names, %d hash entries -> %s" % (len(bank["names"]), len(idx), BANK))


def build():
    import fx
    bank = {"names": set(), "index": {}}
    img = fx.Img()
    hd = fx.hashdict(img)
    bank["names"].update(v for v in hd.values() if isinstance(v, str))
    rec = os.path.join(ROOT, "recon")
    for fn in os.listdir(rec):
        p = os.path.join(rec, fn)
        if fn.endswith(".txt") and os.path.isfile(p):
            bank["names"].update(tokens_of_file(p))
    # game-derived extras when present locally
    for base in (OUT, os.path.join(ROOT, "tools", "assets")):
        for dirpath, _, files in os.walk(base):
            for fn in files:
                if fn.endswith((".tsv", ".json")) and os.path.getsize(os.path.join(dirpath, fn)) < 200_000_000:
                    try:
                        bank["names"].update(tokens_of_file(os.path.join(dirpath, fn)))
                    except Exception:
                        pass
    save(bank)


def lookup(args):
    bank = load()
    if not bank["index"]:
        sys.exit("no bank yet: run `namebank.py build`")
    for a in args:
        h = int(a, 16)
        kinds = ("crc64",) if len(a) > 8 else ("crc32", "crc32l", "fnv1")
        hits = []
        for k in kinds:
            for n in sorted(bank["index"].get((k, h), ())):
                hits.append("%s:%s" % (k, n))
        print("%s  %s" % (a, "  ".join(hits[:12]) if hits else "?"))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd = sys.argv[1]
    if cmd == "build":
        build()
    elif cmd == "add":
        b = load()
        for f in sys.argv[2:]:
            b["names"].update(tokens_of_file(f))
        save(b)
    elif cmd == "hash":
        for n in sys.argv[2:]:
            print(n, "  ".join("%s=%0*x" % (k, 16 if k == "crc64" else 8, v) for k, v in hashes(n).items()))
    else:
        lookup(sys.argv[1:])
