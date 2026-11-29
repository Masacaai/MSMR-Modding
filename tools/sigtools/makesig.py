# makesig.py: byte signatures that survive small game updates, and a checker that re-finds addresses in a new build.
#
#   makesig.py make <name>=<rva>[:code|:data] ... [-o out.txt]
#       code (default): signature at the function or instruction at <rva>; the pattern starts there (offset field "-").
#       call: like data, but through a call site of the function (for functions whose own bytes are not unique).
#       data: <rva> is a global (static, vtable, string); the tool finds a code instruction that references it rip-relatively and makes a
#             signature at that instruction with the offset of the rel32 field, so the checker can compute the new address.
#   makesig.py natives <natives.cpp> [exe]
#       checks a mod's natives table (common/game/natives.cpp format) against an exe: ok / MOVED / LOST per native.
#   makesig.py emit <patterns.txt>
#       prints the patterns as C++ entries for a natives table (common/game/natives.cpp format), ready to paste.
#   makesig.py check <patterns.txt> [exe]
#       scans the exe (default: the installed one) and prints each name's address, "MOVED" when it differs from the RVA recorded in the
#       comment, "LOST" when the pattern no longer matches once, so a mod's natives table can be fixed after a patch.
#
# Patterns use the format of patterns.txt / sigscan.cpp: "<name> <off|-> <hex bytes with ??>", plus a trailing "# rva=<hex>" note.
# Wildcarded: rel32 of calls/jumps, rip-relative displacements, and 32-bit immediates or displacements that point into the image.
# A signature grows instruction by instruction from the start until it is unique in .text (up to 96 bytes).
import os
import re
import struct
import sys

import capstone

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fx   # noqa: E402

MAXLEN = 96
MINLEN = 16   # shorter unique patterns break too easily after a patch


class Text:
    def __init__(self, img):
        self.img = img
        _, va, vs, raw, rs = img.sec[".text"]
        self.va, self.data = va, img.d[raw:raw + rs]

    def count(self, pat, mask, limit=2):
        """Matches of pat (bytes) with mask (True = must match) in .text, up to limit."""
        # anchor on the longest fixed run, verify the rest
        best, bs, be = b"", 0, 0
        i = 0
        while i < len(pat):
            if mask[i]:
                j = i
                while j < len(pat) and mask[j]:
                    j += 1
                if j - i > len(best):
                    best, bs, be = pat[i:j], i, j
                i = j
            else:
                i += 1
        hits = []
        pos = self.data.find(best)
        while pos >= 0:
            start = pos - bs
            if start >= 0 and start + len(pat) <= len(self.data):
                seg = self.data[start:start + len(pat)]
                if all((not m) or seg[k] == pat[k] for k, m in enumerate(mask)):
                    hits.append(self.va + start)
                    if len(hits) >= limit:
                        break
            pos = self.data.find(best, pos + 1)
        return hits


def _wild(img, ins, base_rva):
    """Mask for one instruction: wildcard rel32 branch targets, rip displacements and image-pointing immediates."""
    b = bytes(ins.bytes)
    mask = [True] * len(b)
    lo, hi = fx.BASE, fx.BASE + 0x8400000
    # relative branches
    if ins.mnemonic.startswith("j") or ins.mnemonic == "call":
        if len(b) >= 5 and ins.op_str.startswith("0x"):
            for k in range(len(b) - 4, len(b)):
                mask[k] = False
        return b, mask
    # rip-relative memory operand: disp32 sits at the end before any immediate; find it by value
    if "rip" in ins.op_str:
        for ofs in range(1, len(b) - 3):
            disp = struct.unpack_from("<i", b, ofs)[0]
            tgt = base_rva + len(b) + disp
            if 0 < tgt < 0x8400000 and ("rip + 0x%x" % abs(disp) in ins.op_str or "rip - 0x%x" % abs(disp) in ins.op_str):
                for k in range(ofs, ofs + 4):
                    mask[k] = False
                break
    # immediates / displacements that look like image addresses (absolute) or large struct offsets that patches tend to move are kept
    for ofs in range(1, len(b) - 3):
        v = struct.unpack_from("<I", b, ofs)[0]
        if lo <= (v | 0x140000000) < hi and v >= 0x40000000:
            for k in range(ofs, ofs + 4):
                mask[k] = False
    return b, mask


def make_at(img, text, rva, data_ref=None):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    code = img.bytes(rva, 160)
    pat, mask = b"", []
    off = None
    for ins in md.disasm(code, rva):
        b, m = _wild(img, ins, ins.address)
        if data_ref is not None and off is None:
            # locate the rel32 that points at data_ref in the first instruction
            for o in range(1, len(b) - 3):
                if ins.address + len(b) + struct.unpack_from("<i", b, o)[0] == data_ref:
                    off = len(pat) + o
                    break
        pat += b
        mask += m
        if len(pat) >= MINLEN and sum(mask) >= 8:
            hits = text.count(pat, mask)
            if len(hits) == 1 and hits[0] == rva:
                return pat, mask, off
        if len(pat) >= MAXLEN:
            break
    return None, None, None


def fmt(pat, mask):
    return " ".join("%02X" % c if m else "??" for c, m in zip(pat, mask))


def code_refs_to(img, target, limit=40, calls=False):
    """Start addresses of instructions that reference target rip-relatively (fx.xrefs gives the displacement field's address)."""
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    out = []
    for x in img.xrefs(target):
        disp_at, kind, slack = x
        if slack != 0 or (kind in ("call", "jmp", "jcc")) != calls:
            continue
        f = img.func_start(disp_at) or (disp_at - 16)
        start = max(f, disp_at - 15)
        # walk from the function start so instruction boundaries are right
        code = img.bytes(f, disp_at - f + 16)
        for ins in md.disasm(code, f):
            if ins.address <= disp_at < ins.address + ins.size:
                out.append(ins.address)
                break
            if ins.address > disp_at:
                break
        if len(out) >= limit:
            break
    return out


def cmd_make(args):
    img = fx.Img()
    text = Text(img)
    out = None
    if "-o" in args:
        out = open(args[args.index("-o") + 1], "a", encoding="utf-8")
        args = args[:args.index("-o")]
    for a in args:
        name, spec = a.split("=", 1)
        kind = "code"
        if ":" in spec:
            spec, kind = spec.split(":", 1)
        rva = int(spec, 16)
        line = None
        if kind == "code":
            pat, mask, _ = make_at(img, text, rva)
            if pat:
                line = "%s - %s  # rva=%x" % (name, fmt(pat, mask), rva)
            else:   # fall back to a call site
                for ref in code_refs_to(img, rva, calls=True):
                    pat, mask, off = make_at(img, text, ref, data_ref=rva)
                    if pat and off is not None:
                        line = "%s %d %s  # rva=%x via=%x" % (name, off, fmt(pat, mask), rva, ref)
                        break
        else:
            for ref in code_refs_to(img, rva, calls=(kind == "call")):
                pat, mask, off = make_at(img, text, ref, data_ref=rva)
                if pat and off is not None:
                    line = "%s %d %s  # rva=%x via=%x" % (name, off, fmt(pat, mask), rva, ref)
                    break
        if line is None:
            line = "# %s rva=%x: no unique signature found" % (name, rva)
        print(line)
        if out:
            out.write(line + "\n")


def parse(line):
    line = line.strip()
    if not line or line.startswith("#"):
        return None
    note = ""
    if "#" in line:
        line, note = line.split("#", 1)
    parts = line.split()
    name, off, toks = parts[0], parts[1], parts[2:]
    pat = bytes(0 if t == "??" else int(t, 16) for t in toks)
    mask = [t != "??" for t in toks]
    m = re.search(r"rva=([0-9a-f]+)", note)
    return name, (None if off == "-" else int(off)), pat, mask, (int(m.group(1), 16) if m else None)


def cmd_check(args):
    exe = args[1] if len(args) > 1 else fx.EXE
    img = fx.Img(exe)
    text = Text(img)
    moved = lost = ok = 0
    for line in open(args[0], encoding="utf-8"):
        p = parse(line)
        if not p:
            continue
        name, off, pat, mask, old = p
        hits = text.count(pat, mask, limit=3)
        if len(hits) != 1:
            print("LOST   %-40s %d matches" % (name, len(hits)))
            lost += 1
            continue
        a = hits[0]
        if off is not None:
            rel = struct.unpack_from("<i", img.bytes(a + off, 4), 0)[0]
            a = a + off + 4 + rel
        if old is not None and a != old:
            print("MOVED  %-40s %x -> %x" % (name, old, a))
            moved += 1
        else:
            print("ok     %-40s %x" % (name, a))
            ok += 1
    print("%d ok, %d moved, %d lost" % (ok, moved, lost))


def cmd_natives(args):
    """Check a mod's natives table (common/game/natives.cpp style: { Id, "Name", "pattern", rel32_off | kDirect, 0xRVA [, ..., adjust] })."""
    src = open(args[0], encoding="utf-8").read()
    exe = args[1] if len(args) > 1 else fx.EXE
    img = fx.Img(exe)
    text = Text(img)
    ent = re.findall(r'\{\s*\w+,\s*"(\w+)",\s*"([0-9A-Fa-f? ]+)",\s*(kDirect|-?\d+),\s*0x([0-9a-fA-F]+)(?:\s*,\s*[^,}]+\s*,\s*[^,}]+\s*,\s*(-?0x[0-9a-fA-F]+|-?\d+))?', src)
    bad = 0
    for name, pat, off, rva, adj in ent:
        toks = pat.split()
        b = bytes(0 if t == "??" else int(t, 16) for t in toks)
        m = [t != "??" for t in toks]
        hits = text.count(b, m, limit=64)
        want = int(rva, 16)
        if not hits:
            print("LOST   %-28s no match (recorded %x)" % (name, want)); bad += 1; continue

        def resolve(h):
            if off == "kDirect":
                return h + (int(adj, 0) if adj else 0)
            o = int(off)   # signed: the rel32 sits at match + o (common/scan.cpp Rel32Target)
            return h + o + 4 + struct.unpack_from("<i", img.bytes(h + o, 4), 0)[0]
        res = [resolve(h) for h in hits]
        a = want if want in res else res[0]
        tag = "ok     " if a == want else "MOVED  "
        note = "" if len(hits) == 1 else "  (%d matches; %s)" % (len(hits), "one resolves to the recorded RVA" if want in res else "first match used")
        print(tag + "%-28s %x%s%s" % (name, a, "" if a == want else " (recorded %x)" % want, note))
        bad += a != want
    print("%d entries, %d need attention" % (len(ent), bad))


def cmd_emit(args):
    """Print C++ table entries in common/game/natives.cpp format ({ Id, "Name", "pattern", rel32_off | kDirect, 0xRVA }) for a patterns file."""
    nl = chr(10)
    ids, rows = [], []
    for line in open(args[0], encoding="utf-8"):
        p = parse(line)
        if not p:
            continue
        name, off, pat, mask, rva = p
        ids.append(name)
        rows.append('        { %s, "%s",' % (name, name) + nl + '          "%s",' % fmt(pat, mask) + nl +
                    '          %s, 0x%x },' % ("kDirect" if off is None else str(off), rva or 0))
    print("    // enum Id additions:" + nl + "    " + ", ".join(ids) + "," + nl)
    print(nl.join(rows))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    {"make": cmd_make, "check": cmd_check, "natives": cmd_natives, "emit": cmd_emit}[sys.argv[1]](sys.argv[2:])
