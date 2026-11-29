# zonegraph.py <extracted .zone> [--json out.json]: prints the script graph embedded in a zone (MSMR has no .nodegraph assets; zones carry the nodes).
# Layout worked out on 2026-11-29 from the prison zones (docs/internals/zones-and-mission-data.md). A zone is a 36-byte header then a DAT1; sections used:
#   0x5E54ACCF nodes, 40 bytes each: u64 node id, u64 id, u32 (u16 input count, u16 first output link), u32 (u16 output link count, u16 first value link),
#              u32 (u16 value link count, u16 ?), u32 class hash (CRC-32 of the node class), u32 data offset, u32 data size (into 0x2300D240)
#   0xBEAB52E7 links, 12 bytes each: u32 pin hash on this node, u32 index of the other node (outputs: a node; values: a value entry), u32 pin hash there
#   0xD86A7934 value entries, 32 bytes: u16 kind (1..5), u16, u16 index (kind 4: string pool, kind 5: actor name list), u16, u64 id, 16 bytes payload
#   0x2300D240 node data: each node's <Class>Prius fields as one serialized-JSON object (ALERT's format) at its data offset (4-byte prefix)
#   0xEF8637D5 string pool (offsets into the DAT1 string area), 0xDC625B3D actor names, 0x78684035 actor asset ids and paths,
#   0x70682CB8 actors (32 bytes: u32 name index, u32 asset index, u32 transform offset, u32 parent, u32, u32, u64 actor id), 0x06ABCAB2 transforms.
#   A kind-5 value's index is an index into the actor table; with no actor, its second u16 is some other index (not
#   the node table; 0xffff = not set).
# Names: pin and class hashes through tools/sigtools/fx.py's hash dictionary. Value kinds: 2 float, 3 vector, 4 string, 5 actor; kind 1 is shown raw.
import io
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "sigtools"))
sys.path.insert(0, os.path.join(HERE, "..", "ALERT"))
sys.path.insert(0, HERE)
import fx          # noqa: E402

FULL_PATHS = False   # zonecensus.py sets this to print actor asset paths in full
import savedump    # noqa: E402  (its _Section / _File decode one serialized object)


def load(path_or_bytes):
    d = path_or_bytes if isinstance(path_or_bytes, (bytes, bytearray)) else open(path_or_bytes, "rb").read()
    dat = d[36:]
    n = struct.unpack_from("<I", dat, 12)[0]
    secs = {t: (o, s) for t, o, s in (struct.unpack_from("<III", dat, 16 + 12 * i) for i in range(n))}
    first = min(o for o, s in secs.values()) if secs else len(dat)

    def cstr(o):
        e = dat.find(b"\x00", o)
        return dat[o:e].decode("utf-8", "replace") if 0 <= o < first and e > 0 else None

    def table(tag, size, fmt):
        o, s = secs.get(tag, (0, 0))
        return [struct.unpack_from(fmt, dat, o + size * i) for i in range(s // size)]

    strings = [cstr(w[0]) for w in table(0xEF8637D5, 4, "<I")]
    names = []
    o, s = secs.get(0xDC625B3D, (0, 0))
    if s:
        # ALERT: u32 offsets into the string area
        names = [cstr(w) for w in struct.unpack_from("<%dI" % (s // 4), dat, o)]
    acts = table(0x70682CB8, 32, "<6IQ")   # u32 name index, u32 asset index, u32 transform offset, u32 parent (-1), u32, u32, u64 actor id
    o, s = secs.get(0x78684035, (0, 0))     # actor assets: n x u64 asset id, then n x u32 path offsets
    na = s // 12
    paths = [cstr(w) for w in struct.unpack_from("<%dI" % na, dat, o + 8 * na)] if na else []
    actors = []
    for a in acts:
        nm = names[a[0]] if a[0] < len(names) else "?"
        ap = paths[a[1]] if a[1] < len(paths) else "?"
        ap = (ap or "?").replace("\\", "/")
        actors.append("%s [%s]" % (nm, ap if FULL_PATHS else ap.split("/")[-1]))
    names = actors
    nodes = table(0x5E54ACCF, 40, "<QQIIIIII")
    links = table(0xBEAB52E7, 12, "<III")
    values = table(0xD86A7934, 32, "<HHHHQ16s")
    data = secs.get(0x2300D240, (0, 0))
    return dat, strings, names, nodes, links, values, data


def main():
    path = sys.argv[1]
    img = fx.Img()
    hd = fx.hashdict(img)
    dat, strings, names, nodes, links, values, (doff, dsz) = load(path)
    hd.setdefault(0x6A84A393, "In")
    hn = lambda h: hd.get(h, "%08x" % h)
    cont = savedump._File(dat)

    def value_text(i):
        if i >= len(values):
            return "?%d" % i
        kind, a, idx, b, vid, payload = values[i]
        if kind == 4 and idx < len(strings):
            return repr(strings[idx])
        if kind == 5 and idx < len(names):
            return "actor %s" % names[idx]
        if kind == 2:
            return "%g" % struct.unpack_from("<f", payload, 0)[0]
        if kind == 3:
            return "(%g, %g, %g)" % struct.unpack_from("<3f", payload, 0)
        if kind == 5:
            aid = struct.unpack_from("<Q", payload, 0)[0]
            if aid:
                return "actor id %016x" % aid
            return "ref %d (meaning not known)" % a if a != 0xFFFF else "(not set)"
        return "kind%d %s" % (kind, payload.rstrip(b"\x00").hex() or "0")

    out = []
    for k, (nid, nid2, a, b, c, cls, do, ds) in enumerate(nodes):
        nin, ostart, nout, vstart, nval = a & 0xFFFF, a >> 16, b & 0xFFFF, b >> 16, c & 0xFFFF
        node = {"index": k, "class": hn(cls), "id": "%016x" % nid}
        if ds:
            blob = dat[doff + do:doff + do + ds]
            node["data"] = savedump.decode(blob, cont)
        node["out"] = ["%s -> #%d %s.%s" % (hn(p), t, hn(nodes[t][5]) if t < len(nodes) else "?", hn(q)) for p, t, q in links[ostart:ostart + nout]] if nout else []
        node["values"] = ["%s <- %s" % (hn(p), value_text(t)) for p, t, q in links[vstart:vstart + nval]] if nval else []
        out.append(node)
    if "--json" in sys.argv:
        json.dump(out, open(sys.argv[sys.argv.index("--json") + 1], "w", encoding="utf-8"), indent=1, default=str)
    for n in out:
        print("#%d %s%s" % (n["index"], n["class"], ("  " + json.dumps(n["data"], default=str)) if n.get("data") else ""))
        for v in n["values"]:
            print("    value", v)
        for o in n["out"]:
            print("    out  ", o)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__ or "usage: zonegraph.py <zone>")
    main()
