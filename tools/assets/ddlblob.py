# ddlblob.py: decodes the game's binary DDL encoding (the one save files use for inventory items and other reflected objects).
# Read from exe+1bf77d0 (object) / exe+1bf74e0 (fields) / exe+1bf79f0 (one value) in Spider-Man.exe 4.0630.0.0:
#   object  = presence bitmask (one bit per field, in field-index order, ceil(fieldCount/8) bytes, read 64 bits at a time, bit 0 = LSB
#             of the first byte), then the present fields in index order.
#   scalars = BIG-endian: u8/i8/bool 1 byte, u16/i16 2, u32/i32/float 4, u64/i64/double/assetid 8 (as two big-endian u32, high first).
#   enum    = value index in ceil(bsr((count + 1) | 1) / 8) bytes, big-endian (an index >= count reads as -1).
#   flags   = ceil(flagCount / 8) bytes, big-endian.
#   string  = u16 big-endian byte length, then that many bytes (NUL-terminated inside).
#   struct  = embedded: a nested object (bitmask + fields); a pointer field (non-null descriptor slot) is a little-endian u32 type hash, then the object.
#   array   = fixed: the field's count of values; dynamic: count in 1 byte, or 2 bytes when the first has bit 7 set (15 bits), then the values.
# A field with a codec id in the descriptor's +0xa8 table goes through that codec instead (exe+1c7f0d0 looks it up); the one seen in saves,
# 0xf7544201 on ItemCount, writes the raw little-endian value, and this tool assumes that for every codec field. Uses tools/sigtools/fx.py's descriptor tables (needs the exe).
#
# As a library: decode(type_hash_or_name, data) -> (dict, bytes used).   As a tool: ddlblob.py <TypeName|hash> <hex bytes>
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sigtools"))
import fx   # noqa: E402

_IMG = None
_BYNAME = None
_BYHASH = None
_ENUMS = None


def _init():
    global _IMG, _BYNAME, _BYHASH, _ENUMS
    if _IMG is None:
        _IMG = fx.Img()
        _BYNAME = fx.ddl_types(_IMG)
        _BYHASH = {t[1]: (n, t) for n, t in _BYNAME.items()}
        _ENUMS = {e[0]: e for e in fx.enums(_IMG)}   # by descriptor rva


class _R:
    def __init__(self, d):
        self.d, self.p = d, 0

    def take(self, n):
        b = self.d[self.p:self.p + n]
        self.p += n
        if len(b) < n:
            b = b + b"\x00" * (n - len(b))
        return b

    def be(self, n):
        return int.from_bytes(self.take(n), "big") if n else 0


def _enum_bytes(cnt):
    v = (cnt + 1) | 1
    return (v.bit_length() - 1 + 7) >> 3


def _field_desc_ptr(desc_rva, k):
    arr = _IMG.u64(desc_rva + 0x40)
    return _IMG.u64(arr - fx.BASE + k * 8) if arr else 0


def _container(desc_rva, k):
    arr = _IMG.u64(desc_rva + 0x60)
    return _IMG.bytes(arr - fx.BASE, 0x2000)[k] if arr else 0


_LE = {0: 1, 4: 1, 0xF: 1, 1: 2, 5: 2, 2: 4, 6: 4, 8: 4, 3: 8, 7: 8, 9: 8, 0x11: 8, 0x14: 8}


def _codec(desc_rva, k):
    arr = _IMG.u64(desc_rva + 0xa8)
    return _IMG.u32(arr - fx.BASE + k * 4) if arr else 0


def _value(r, desc_rva, k, kind, th, depth):
    if kind in _LE and _codec(desc_rva, k):
        v = int.from_bytes(r.take(_LE[kind]), "little")
        return struct.unpack("<f", v.to_bytes(4, "little"))[0] if kind == 8 else v
    if kind in (0, 4, 0xF):
        v = r.be(1)
        return bool(v) if kind == 0xF else (v - 256 if kind == 4 and v > 127 else v)
    if kind in (1, 5):
        v = r.be(2)
        return v - 0x10000 if kind == 5 and v > 0x7FFF else v
    if kind in (2, 6):
        v = r.be(4)
        return v - (1 << 32) if kind == 6 and v > 0x7FFFFFFF else v
    if kind == 8:
        return struct.unpack(">f", r.take(4))[0]
    if kind in (3, 7, 0x11, 0x14):
        v = r.be(8)
        return ("%016x" % v) if kind in (0x11, 0x14) else (v - (1 << 64) if kind == 7 and v >> 63 else v)
    if kind == 9:
        return struct.unpack(">d", r.take(8))[0]
    if kind in (0xA, 0x10):
        n = r.be(2)
        return r.take(n).split(b"\x00")[0].decode("utf-8", "replace")
    if kind == 0xB:
        p = _field_desc_ptr(desc_rva, k)
        cnt = _IMG.u32(p - fx.BASE + 4) if p else 0
        idx = r.be(_enum_bytes(cnt))
        e = _ENUMS.get(p - fx.BASE) if p else None
        if e and idx < len(e[3]):
            return e[3][idx][1]
        return idx
    if kind == 0xC:
        p = _field_desc_ptr(desc_rva, k)
        n = _IMG.u32(p - fx.BASE) if p else 32
        return "0x%x" % r.be((n + 7) >> 3)
    if kind == 0xD:
        if _field_desc_ptr(desc_rva, k):
            th = struct.unpack("<I", r.take(4))[0]
        return _object(r, th, depth + 1)
    return "<kind %x not decoded>" % kind


def _object(r, type_hash, depth=0):
    if type_hash not in _BYHASH or depth > 32:
        raise ValueError("unknown type %08x" % type_hash)
    name, (desc_rva, h, base_h, size, fields) = _BYHASH[type_hash]
    n = len(fields)
    mask = 0
    left, chunk = n, 0
    while left > 0:   # 64 bits per chunk, bytes in order, LSB first within each chunk
        bits = min(64, left)
        nb = (bits + 7) >> 3
        mask |= int.from_bytes(r.take(nb), "little") << (64 * chunk)
        left -= bits
        chunk += 1
    out = {"_type": name}
    for k, (fname, kind, ofs, th, cnt) in enumerate(fields):
        if not (mask >> k) & 1:
            continue
        cont = _container(desc_rva, k)
        if cont == 0:
            out[fname] = _value(r, desc_rva, k, kind, th, depth)
        else:
            if cont == 2:
                c = r.be(1)
                if c & 0x80:
                    c = ((c & 0x7F) << 8) | r.be(1)
            else:
                c = cnt
            out[fname] = [_value(r, desc_rva, k, kind, th, depth) for _ in range(c)]
    return out


def decode(type_, data):
    _init()
    th = type_ if isinstance(type_, int) else _BYNAME[type_][1]
    r = _R(data)
    return _object(r, th), r.p


def type_name(th):
    _init()
    return _BYHASH[th][0] if th in _BYHASH else "%08x" % th


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__ or "usage: ddlblob.py <TypeName|hash> <hex>")
    t = sys.argv[1]
    t = int(t, 16) if all(c in "0123456789abcdefABCDEF" for c in t) and len(t) == 8 else t
    print(decode(t, bytes.fromhex(sys.argv[2])))
