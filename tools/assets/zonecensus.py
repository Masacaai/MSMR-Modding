# zonecensus.py <level zone-list regex> <out.tsv>: reads every zone named by levels/i20_city/i20_city.level whose path matches the regex, straight from the
# archive (nothing written to disk except the report), and writes one row per script node: zone, node index, class, data JSON, values (name=value), outputs.
# Uses zonegraph.load() for the layout. Example: python zonecensus.py "overlay/StoryMission" storymission_nodes.tsv
import contextlib
import io
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "ALERT"))
sys.path.insert(0, os.path.join(HERE, "..", "sigtools"))
sys.path.insert(0, HERE)
import dat1lib          # noqa: E402
import dat1lib.crc64 as crc64   # noqa: E402
import fx               # noqa: E402
import savedump         # noqa: E402
import zonegraph        # noqa: E402

zonegraph.FULL_PATHS = True

ARCHIVE = os.environ.get("MSMR_ARCHIVE", r"C:\Program Files (x86)\Steam\steamapps\common\Marvel's Spider-Man Remastered\asset_archive")


def main():
    rx = re.compile(sys.argv[1], re.I)
    with contextlib.redirect_stdout(io.StringIO()):
        toc = dat1lib.read(open(os.path.join(ARCHIVE, "toc"), "rb"))
        toc.set_archives_dir(ARCHIVE)
    lvl = toc.extract_asset(toc.get_asset_entries_by_assetid(crc64.hash("levels/i20_city/i20_city.level"))[0])
    zones = sorted(set(m.decode() for m in re.findall(rb"[A-Za-z0-9_/.\-]+\.zone", lvl)))
    zones = [z for z in zones if rx.search(z)]
    img = fx.Img()
    hd = fx.hashdict(img)
    hd.setdefault(0x6A84A393, "In")
    hn = lambda h: hd.get(h, "%08x" % h)
    out = open(sys.argv[2], "w", encoding="utf-8")
    out.write("zone\tnode\tclass\tdata\tvalues\toutputs\n")
    total = 0
    for z in zones:
        ent = toc.get_asset_entries_by_assetid(crc64.hash(z))
        if not ent:
            continue
        try:
            d = toc.extract_asset(ent[0])
            dat, strings, names, nodes, links, values, (doff, dsz) = zonegraph.load(d)
        except Exception as e:
            print("skip", z, e)
            continue
        cont = savedump._File(dat)
        for k, (nid, nid2, a, b, c, cls, do, ds) in enumerate(nodes):
            ostart, nout, vstart, nval = a >> 16, b & 0xFFFF, b >> 16, c & 0xFFFF
            data = savedump.decode(dat[doff + do:doff + do + ds], cont) if ds else None
            vals = []
            for p, t, q in (links[vstart:vstart + nval] if nval else []):
                if t < len(values):
                    kind, va, idx, vb, vid, payload = values[t]
                    if kind == 4 and idx < len(strings):
                        v = strings[idx]
                    elif kind == 5 and idx < len(names):
                        v = names[idx]
                    elif kind == 2:
                        v = "%g" % struct.unpack_from("<f", payload, 0)[0]
                    elif kind == 3:
                        v = "(%g,%g,%g)" % struct.unpack_from("<3f", payload, 0)
                    else:
                        v = "k%d" % kind
                    vals.append("%s=%s" % (hn(p), v))
            outs = ["%s>%s.%s" % (hn(p), hn(nodes[t][5]) if t < len(nodes) else "?", hn(q)) for p, t, q in (links[ostart:ostart + nout] if nout else [])]
            out.write("%s\t%d\t%s\t%s\t%s\t%s\n" % (z, k, hn(cls), json.dumps(data, default=str) if data else "", "; ".join(vals), "; ".join(outs)))
            total += 1
    print("%d zones, %d nodes -> %s" % (len(zones), total, sys.argv[2]))


if __name__ == "__main__":
    main()
