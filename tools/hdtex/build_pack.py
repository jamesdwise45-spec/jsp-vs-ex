#!/usr/bin/env python3
"""build_pack.py: build the disc-locked HD texture pack (HD textures P3) from a folder of replacement DDS files.

Offline, on the owner's machine. Nothing it writes is ever committed: the volumes and the .sha256 go to --out (a private folder),
and the release step uploads them as release assets.

    python tools/hdtex/build_pack.py --dds DIR --classes classes.csv --region BLUS31519=<disc root> --out DIR [--version 1.0.0]

--dds        folder of <key>.dds files (<hash 16 hex>_<w>x<h>_<fmt 2 hex>.dds, the keys of toolkit patch 7995)
--classes    csv with at least the columns key and class (the hero lane's hero_classes.csv); a DDS file without a row is refused
             unless --default-class is given; rows without a file are skipped (counted)
--region     TITLE=DISC_ROOT, once per supported disc (US only for now: BLUS31519). The disc root holds PS3_GAME.
--volume-max the largest volume in bytes (default 1,900,000,000: under the 2 GB release-asset limit)

Format and key derivation: installer/port/jsp/jsp_hdpak.h (the reader the game and jsp-launcher.exe use). Crypto: the `cryptography`
package (AES-256-GCM, HKDF-SHA256); hashlib/hmac for SHA-256 and the range choice. v1 stores the DDS files uncompressed.
Nonces: blob i uses build_id[0:4] || i (u64 LE), the index build_id[0:4] || 0xFFFFFFFFFFFFFFFF; the CEK is random per build, so no
nonce repeats under one key. The build checks that before it writes anything.
"""
import argparse
import csv
import hashlib
import hmac
import os
import re
import struct
import sys
import time
import zlib

try:
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    from cryptography.hazmat.primitives.kdf.hkdf import HKDF
    from cryptography.hazmat.primitives import hashes
except ImportError:  # pragma: no cover - reported, not a crash
    AESGCM = None

HDR = 512
ENT = 48
MAXVOL = 32
CONTAINER = 1
READER_LEVEL = 1
ALIGN = 4096
RANGE_MAX = 1 << 20          # jsp_hdpak.h JHP_RANGE_MAX
READ_MAX = 64 << 20          # jsp_hdpak.h JHP_READ_MAX: all ranges of one region
KEY_RE = re.compile(r"^([0-9a-f]{16})_(\d+)x(\d+)_([0-9a-f]{2})$")
CLASSES = {"other": 0, "fighter": 1, "stage": 2, "effect": 3, "menu": 4, "hud": 5, "data": 6, "font": 7, "movie": 8, "scene": 9}
DEFAULT_FILES = ("PS3_GAME/USRDIR/data/PS3/partition_op_character_ps3.cpk",
                 "PS3_GAME/USRDIR/data/PS3/partition_op_map_ps3.cpk",
                 "PS3_GAME/USRDIR/data/PS3/partition_op_progress_ps3.cpk")
DXGI_BC = {71: "BC1", 72: "BC1", 74: "BC2", 75: "BC2", 77: "BC3", 78: "BC3", 80: "BC4", 98: "BC7", 99: "BC7"}


def path_ok(rel):
    """The reader's rule (jhp_path_ok): relative, '/'-separated, no '..' segment, no '\\', ':' or control characters."""
    if not rel or rel.startswith("/") or len(rel.encode()) > 400:
        return False
    if any(ord(c) < 0x20 or c in "\\:\x7f" for c in rel):
        return False
    return ".." not in rel.split("/")


def nonce(build_id, i):
    return build_id[:4] + struct.pack("<Q", i)


def parse_key(stem):
    m = KEY_RE.match(stem)
    if not m:
        return None
    return int(m.group(1), 16), int(m.group(2)), int(m.group(3)), int(m.group(4), 16)


def dds_info(b):
    """(w, h, mips, dxgi) of a DDS file, or None. Legacy headers: dxgi 0 (the game's reader works it out)."""
    if len(b) < 128 or b[:4] != b"DDS " or struct.unpack_from("<I", b, 4)[0] != 124:
        return None
    h, w = struct.unpack_from("<II", b, 12)
    mips = max(1, struct.unpack_from("<I", b, 28)[0])
    fourcc = b[84:88]
    dxgi = struct.unpack_from("<I", b, 128)[0] if fourcc == b"DX10" and len(b) >= 148 else 0
    return w, h, mips, dxgi


def choose_ranges(secret, rel, size, n, length):
    """n ranges of `length` bytes (4 KiB aligned), the first always at 0 (the CPK header and TOC)."""
    if size <= length:
        return [(0, size)]
    out = [(0, length)]
    span = size - length
    for i in range(1, n):
        d = hmac.new(secret, rel.encode() + struct.pack("<I", i), hashlib.sha256).digest()
        off = (int.from_bytes(d[:8], "little") % span) // ALIGN * ALIGN
        out.append((off, length))
    return out


def disc_digest(root, title10, files):
    d = hashlib.sha256()
    d.update(b"jsphd disc v1\0")
    d.update(title10)
    for rel, size, ranges in files:
        rb = rel.encode()
        d.update(struct.pack("<H", len(rb)) + rb + struct.pack("<Q", size))
        fh = hashlib.sha256()
        with open(os.path.join(root, *rel.split("/")), "rb") as f:
            for off, ln in ranges:
                f.seek(off)
                chunk = f.read(ln)
                if len(chunk) != ln:
                    raise SystemExit(f"{rel}: short read at {off}")
                fh.update(chunk)
        d.update(fh.digest())
    return d.digest()


def hkdf(ikm, salt, info):
    return HKDF(algorithm=hashes.SHA256(), length=32, salt=salt, info=info).derive(ikm)


def region_recipe(title, root, files, secret, nranges, rlen):
    t10 = title.encode()[:10].ljust(10, b"\0")
    recipe = []
    for rel in files:
        p = os.path.join(root, *rel.split("/"))
        if not os.path.isfile(p):
            raise SystemExit(f"region {title}: {p} is missing (an unlocked disc folder of that region is needed)")
        size = os.path.getsize(p)
        recipe.append((rel, size, choose_ranges(secret, rel, size, nranges, rlen)))
    return t10, recipe


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--dds", required=True)
    ap.add_argument("--classes", required=True)
    ap.add_argument("--region", action="append", required=True, help="TITLE=DISC_ROOT")
    ap.add_argument("--out", required=True)
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("--name", default=None, help="file name stem (default jsphd-<version>)")
    ap.add_argument("--volume-max", type=int, default=1_900_000_000)
    ap.add_argument("--ranges", type=int, default=16)
    ap.add_argument("--range-len", type=int, default=1 << 20)
    ap.add_argument("--files", default=",".join(DEFAULT_FILES), help="comma-separated disc files the key comes from")
    ap.add_argument("--default-class", default=None, help="class for DDS files without a csv row (default: refuse them)")
    ap.add_argument("--app-ver", default="01.00")
    ap.add_argument("--seed", default=None, help="TEST ONLY (needs JSP_HDPAK_TEST=1): derive build id, CEK, salts and ranges from "
                    "this text. Two packs from one seed would reuse (key, nonce), so a real pack never uses it")
    a = ap.parse_args(argv)
    if AESGCM is None:
        raise SystemExit("build_pack.py needs the Python package `cryptography` (AES-GCM, HKDF)")
    if a.seed is not None and os.environ.get("JSP_HDPAK_TEST") != "1":
        raise SystemExit("--seed is for the host test only (set JSP_HDPAK_TEST=1): a seeded CEK repeats (key, nonce) between packs")
    if not 1 <= a.ranges <= 255:
        raise SystemExit("--ranges must be 1..255")
    if not ALIGN <= a.range_len <= RANGE_MAX or a.range_len % ALIGN:
        raise SystemExit(f"--range-len must be a multiple of {ALIGN} from {ALIGN} to {RANGE_MAX} (the reader's limit)")
    ver = tuple(int(x) for x in a.version.split("."))
    if len(ver) != 3 or any(not 0 <= v < 65536 for v in ver):
        raise SystemExit("--version must be N.N.N")
    name = a.name or f"jsphd-{a.version}"
    files = [f.strip() for f in a.files.split(",") if f.strip()]
    if not 1 <= len(files) <= 255 or any(not path_ok(f) for f in files):
        raise SystemExit("--files: 1..255 relative '/'-separated paths under the disc root (no '..', '\\', ':')")
    if len(files) * a.ranges * a.range_len > READ_MAX:
        raise SystemExit(f"--files x --ranges x --range-len reads over {READ_MAX >> 20} MiB at every start (the reader refuses that)")

    def rnd(label, n):
        if a.seed is None:
            return os.urandom(n)
        return hashlib.sha256(f"{a.seed}/{label}".encode()).digest()[:n]

    build_id = rnd("build_id", 16)
    cek = rnd("cek", 32)
    secret = rnd("range_secret", 32)

    # ---- entries
    classes = {}
    with open(a.classes, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            k = (row.get("key") or "").strip()
            if k:
                classes[k] = (row.get("class") or "other").strip().lower()
    entries, refused, no_file = [], [], 0
    seen = set()
    for fn in sorted(os.listdir(a.dds)):
        if not fn.lower().endswith(".dds"):
            continue
        stem = fn[:-4]
        key = parse_key(stem)
        if not key:
            refused.append(f"{fn}: not a key name")
            continue
        cls = classes.get(stem, a.default_class)
        if cls is None:
            refused.append(f"{fn}: no row in {os.path.basename(a.classes)}")
            continue
        path = os.path.join(a.dds, fn)
        with open(path, "rb") as f:
            head = f.read(148)
        info = dds_info(head)
        if not info:
            refused.append(f"{fn}: not a DDS file")
            continue
        size = os.path.getsize(path)
        if size > (256 << 20) - 16:
            refused.append(f"{fn}: over 256 MB")
            continue
        seen.add(stem)
        entries.append({"key": key, "stem": stem, "path": path, "cls": CLASSES.get(cls, 0), "cls_name": cls,
                        "raw": size, "info": info})
    no_file = sum(1 for k in classes if k not in seen)
    if refused:
        for r in refused:
            print("refused:", r, file=sys.stderr)
        raise SystemExit(f"{len(refused)} DDS file(s) refused")
    if not entries:
        raise SystemExit("no DDS files")
    entries.sort(key=lambda e: e["key"])

    # ---- regions
    regions = []
    for spec in a.region:
        if "=" not in spec:
            raise SystemExit("--region TITLE=DISC_ROOT")
        title, root = spec.split("=", 1)
        t10, recipe = region_recipe(title.strip(), root, files, secret, a.ranges, a.range_len)
        regions.append((t10, recipe, root))
    reg_static = []  # the parts that do not depend on the header
    for t10, recipe, root in regions:
        salt = rnd("salt/" + t10.decode(errors="replace"), 32)
        wn = rnd("wrap_nonce/" + t10.decode(errors="replace"), 12)
        body = bytearray()
        body += struct.pack("<B", len(recipe))
        for rel, size, ranges in recipe:
            rb = rel.encode()
            body += struct.pack("<H", len(rb)) + rb + struct.pack("<QB", size, len(ranges))
            for off, ln in ranges:
                body += struct.pack("<QI", off, ln)
        reg_static.append((t10, salt, wn, bytes(body), disc_digest(root, t10, recipe)))
    rlen = sum(10 + 6 + 32 + 12 + 32 + 16 + len(b) for _, _, _, b, _ in reg_static)

    # ---- layout: volume 0 = header, region table, index, then blobs; 4 KiB aligned blobs
    n = len(entries)
    ilen = n * ENT + 16
    roff = HDR
    ioff = roff + rlen
    first = -(-(ioff + ilen) // ALIGN) * ALIGN
    if first > a.volume_max:
        raise SystemExit("--volume-max is smaller than the header and index")
    cur_vol, pos, ends = 0, first, {0: ioff + ilen}
    for e in entries:
        sl = e["raw"] + 16
        if sl > a.volume_max:
            raise SystemExit(f"{e['stem']}: larger than --volume-max")
        if pos + sl > a.volume_max and pos > (first if cur_vol == 0 else 0):
            cur_vol, pos = cur_vol + 1, 0
        e["vol"], e["off"], e["sl"] = cur_vol, pos, sl
        ends[cur_vol] = pos + sl            # a volume ends right after its last blob
        pos = -(-(pos + sl) // ALIGN) * ALIGN
    vol_sizes = [ends[v] for v in range(cur_vol + 1)]
    if len(vol_sizes) > MAXVOL:
        raise SystemExit(f"{len(vol_sizes)} volumes: at most {MAXVOL}")

    # ---- nonces: never twice under the CEK
    nonces = [nonce(build_id, i) for i in range(n)] + [nonce(build_id, 0xFFFFFFFFFFFFFFFF)]
    if len(set(nonces)) != len(nonces):
        raise SystemExit("internal error: a GCM nonce repeats")

    # ---- header
    flags = 0
    for e in entries:
        w, h = e["key"][1], e["key"][2]
        rw = e["info"][0]
        if w and rw >= 4 * w:
            flags |= 2
        elif w and rw > w:
            flags |= 1
    hdr = bytearray(HDR)
    hdr[0:8] = b"JSPHDTX\0"
    struct.pack_into("<HH3HHHH", hdr, 8, CONTAINER, READER_LEVEL, *ver, len(regions), len(vol_sizes), flags)
    hdr[24:40] = build_id
    struct.pack_into("<QQIIQI", hdr, 40, int(time.time()) if a.seed is None else 0, roff, rlen, n, ioff, ilen)
    hdr[76:88] = nonce(build_id, 0xFFFFFFFFFFFFFFFF)
    for i, s in enumerate(vol_sizes):
        struct.pack_into("<Q", hdr, 88 + 8 * i, s)
    struct.pack_into("<I", hdr, 508, zlib.crc32(bytes(hdr[:508])) & 0xFFFFFFFF)
    hdr = bytes(hdr)

    # ---- region table (the CEK wrapped under each region's KEK)
    rt = bytearray()
    for t10, salt, wn, body, dd in reg_static:
        kek = hkdf(dd, salt, b"jsphd v1 " + t10 + build_id)
        wrapped = AESGCM(kek).encrypt(wn, cek, hdr + t10)
        rt += t10 + a.app_ver.encode()[:6].ljust(6, b"\0") + salt + wn + wrapped[:32] + wrapped[32:] + body
    assert len(rt) == rlen

    # ---- index
    ix = bytearray()
    for e in entries:
        hsh, w, h, fmt = e["key"]
        rw, rh, mips, dxgi = e["info"]
        ix += struct.pack("<QHHBBHHBBHHQIIII", hsh, w, h, fmt, e["cls"], 0, e["vol"], 0, min(mips, 255),
                          min(rw, 65535), min(rh, 65535), e["off"], e["sl"], e["raw"], dxgi, 0)
    assert len(ix) == n * ENT
    aes = AESGCM(cek)
    index_ct = aes.encrypt(nonce(build_id, 0xFFFFFFFFFFFFFFFF), bytes(ix), hdr)

    # ---- write
    os.makedirs(a.out, exist_ok=True)
    paths = [os.path.join(a.out, f"{name}.pak.{v:03d}") for v in range(len(vol_sizes))]
    fhs = [open(p + ".part", "wb") for p in paths]
    try:
        fhs[0].write(hdr)
        fhs[0].write(rt)
        fhs[0].write(index_ct)
        for i, e in enumerate(entries):
            with open(e["path"], "rb") as f:
                raw = f.read()
            ct = aes.encrypt(nonce(build_id, i), raw, bytes(ix[i * ENT:(i + 1) * ENT]))
            fh = fhs[e["vol"]]
            here = fh.tell()
            if here > e["off"]:
                raise SystemExit("internal error: layout overlap")
            fh.write(b"\0" * (e["off"] - here))
            fh.write(ct)
    finally:
        for fh in fhs:
            fh.close()
    for p, s in zip(paths, vol_sizes):
        if os.path.getsize(p + ".part") != s:
            raise SystemExit(f"internal error: {p} size")
        os.replace(p + ".part", p)
    # the download check: one <volume>.sha256 per volume (each its own release asset) and <name>.sha256 listing them all
    sums = []
    for p in paths:
        h = hashlib.sha256()
        with open(p, "rb") as g:
            for chunk in iter(lambda: g.read(1 << 22), b""):
                h.update(chunk)
        sums.append(f"{h.hexdigest()}  {os.path.basename(p)}\n")
        with open(p + ".sha256", "w", newline="\n") as f:
            f.write(sums[-1])
    with open(os.path.join(a.out, f"{name}.sha256"), "w", newline="\n") as f:
        f.writelines(sums)
    by_cls = {}
    for e in entries:
        by_cls[e["cls_name"]] = by_cls.get(e["cls_name"], 0) + 1
    total = sum(vol_sizes)
    print(f"pack {name}: {n} textures ({', '.join(f'{k} {v}' for k, v in sorted(by_cls.items()))}), "
          f"{len(vol_sizes)} volume(s), {total:,} bytes, regions {', '.join(t.rstrip(chr(0).encode()).decode() for t, *_ in reg_static)}"
          + (f"; {no_file} csv row(s) without a file" if no_file else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
