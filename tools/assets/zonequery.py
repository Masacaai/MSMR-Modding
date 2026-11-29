# zonequery.py [--class REGEX] [--zone REGEX] [--text REGEX] [--count] [--tsv census.tsv ...]: search the zone script census.
#
# The census is made by zonecensus.py (one row per script node of every zone: zone, node, class, data JSON, values, outputs). Build it once:
#   python zonecensus.py "overlay/|instance/" ../assets/out/zone_census.tsv
#   python zonecensus.py "openArea/|debug/|^levels/[Ii]20_[Cc]ity/[^/]*\.zone" ../assets/out/zone_census_open.tsv
# Then, for example:
#   zonequery.py --class SpawnerScriptAction --zone GP_A2_PRISON          the prison's spawners with their settings
#   zonequery.py --text "HELP_GEN_LEAVING_MISSION" --count                which node classes use a loc tag, and how often
#   zonequery.py --class WwiseGameSyncAction --text PRISON                the prison's music state changes
# --count prints counts per class and per mission folder instead of rows.
import argparse
import collections
import csv
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
csv.field_size_limit(10 ** 9)


def folder(z):
    p = z.replace("\\", "/").split("/")
    return p[4] if len(p) > 5 else p[-2]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--class", dest="cls")
    ap.add_argument("--zone")
    ap.add_argument("--text")
    ap.add_argument("--count", action="store_true")
    ap.add_argument("--tsv", nargs="*")
    ap.add_argument("--max", type=int, default=200)
    a = ap.parse_args()
    files = a.tsv or sorted(glob.glob(os.path.join(HERE, "out", "zone_census*.tsv")))
    if not files:
        sys.exit("no census: build it with zonecensus.py (see this file's header)")
    rc = re.compile(a.cls, re.I) if a.cls else None
    rz = re.compile(a.zone, re.I) if a.zone else None
    rt = re.compile(a.text, re.I) if a.text else None
    by_cls, by_dir, shown = collections.Counter(), collections.Counter(), 0
    for f in files:
        for r in csv.reader(open(f, encoding="utf-8"), delimiter="\t"):
            if len(r) < 6 or r[0] == "zone":
                continue
            if rc and not rc.search(r[2]):
                continue
            if rz and not rz.search(r[0]):
                continue
            if rt and not rt.search(r[3] + " " + r[4] + " " + r[5]):
                continue
            if a.count:
                by_cls[r[2]] += 1
                by_dir[folder(r[0])] += 1
            elif shown < a.max:
                print("%s #%s %s\n    data: %s\n    values: %s\n    out: %s" % (r[0].split("/")[-1], r[1], r[2], r[3][:300], r[4][:300], r[5][:300]))
                shown += 1
    if a.count:
        print("classes:", ", ".join("%s %d" % kv for kv in by_cls.most_common(30)))
        print("folders:", ", ".join("%s %d" % kv for kv in by_dir.most_common(30)))


if __name__ == "__main__":
    main()
