#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
Flash tables of SigmaStar's NRIF/SNIF dies (Ifado, Iford, Ifliegen) from text.

  sigmastar-flash-table.py TABLE.txt OUT.bin    the records, 1 KiB each
  sigmastar-flash-table.py --dump IN.bin        a flash list as such a text

The first word of the text is the kind, nor or nand. "default" and a list of
field=value set what the chips below have in common; a chip is its name and
its own fields, on one line or more, the further ones indented; "-" is none.
A command is

  CC[@ADDRESS][/ADDRESS BYTES][+DUMMY][:VALUE[*DATA BYTES]]

with CC, ADDRESS and VALUE in hex; ":VALUE" alone is one data byte.
"""
import re
import struct
import sys
import zlib

RECORD, ROM = 0x400, 0x100
CRC_END = {"nor": 0x40, "nand": 0x80}
CMD = struct.Struct("<BxxxIBBHHxx")

NOR = [("vendor", 0x118, "s16"), ("id", 0x08, "id"), ("clock", 0x18, "B"),
       ("phase", 0x19, "B"), ("page", 0x1A, "H"), ("sector", 0x1C, "H"),
       ("block", 0x20, "I"), ("size", 0x24, "I"), ("busy_us", 0x28, "I"),
       ("no_dma", 0x2C, "B"), ("read", 0xF8, "c"), ("program", 0x108, "c"),
       ("quad_status", 0xD8, "c"), ("quad_on", 0xE8, "c")]
NOR += [(what + "_" + name, at + 16 * i, "c")
        for what, at in (("status", 0x34), ("unlock", 0x84))
        for i, name in enumerate(("cmp", "tb", "bp", "srp0", "srp1"))]

NAND = [("vendor", 0x1D4, "s16"), ("id", 0x08, "id"), ("spare", 0x18, "H"),
        ("page", 0x1A, "H"), ("block_pages", 0x1C, "H"), ("blocks", 0x1E, "H"),
        ("sector", 0x20, "H"), ("planes", 0x22, "B"), ("wrap", 0x23, "B"),
        ("riu_read", 0x24, "B"), ("clock", 0x25, "B"), ("uboot_block", 0x26, "B"),
        ("ipl_block", 0x27, "B"), ("ipl_copy", 0x28, "B"), ("ipl_blocks", 0x29, "B"),
        ("backups", 0x2A, "B"), ("backup_step", 0x2B, "B"), ("boot_id", 0x2F, "B"),
        ("has_phase", 0x30, "B"), ("phase", 0x31, "B"), ("info_end", 0x47, "B"),
        ("flags", 0x48, "H"), ("busy_us", 0x4C, "I"), ("ecc_on", 0x50, "c"),
        ("otp_lock", 0x60, "c"), ("otp_on", 0x70, "c"), ("die_size", 0x80, "I"),
        ("die_select", 0x84, "c"), ("unlock_cmp", 0x94, "c"), ("unlock_tb", 0xA4, "c"),
        ("unlock_bp", 0xB4, "c"), ("unlock_srp0", 0xC4, "c"), ("unlock_srp1", 0xD4, "c"),
        ("quad_on", 0xE4, "c"), ("read", 0xF4, "c"), ("program", 0x104, "c"),
        ("random", 0x114, "c"), ("cache_read", 0x124, "B"), ("cache_next", 0x128, "c"),
        ("cache_last", 0x138, "c"), ("cache_busy", 0x148, "c"), ("cache_check", 0x158, "B"),
        ("ecc", 0x15C, "B"), ("ecc_type", 0x15D, "B"), ("ecc_mask", 0x15E, "B"),
        ("ecc_failed", 0x15F, "B"), ("ecc_reserved", 0x160, "B"), ("bitflips", 0x161, "B"),
        ("ecc_mode", 0x162, "B"), ("ecc_status", 0x184, "c"), ("ecc_threshold", 0x194, "c"),
        ("read_id", 0x1A4, "c"), ("init", 0x1B4, "x6"),
        ("otp", 0x1F4, "B"), ("otp_read", 0x220, "c"), ("otp_program", 0x230, "c")]
NAND += [("rom_" + name, at - ROM, kind) for name, at, kind in (
    ("flags", 0x08, "I"), ("clock", 0x0C, "B"), ("dma", 0x0D, "B"), ("phase", 0x0E, "B"),
    ("polarity", 0x0F, "B"), ("delay", 0x10, "B"), ("drive", 0x11, "x6"),
    ("id", 0x2C, "id"), ("spare", 0x34, "H"), ("page", 0x36, "H"), ("sector", 0x38, "H"),
    ("block_pages", 0x3A, "H"), ("blocks", 0x3C, "H"), ("ipl_block", 0x3F, "B"),
    ("ipl_copy", 0x40, "B"), ("ipl_blocks", 0x41, "B"), ("backups", 0x42, "B"),
    ("backup_step", 0x43, "B"), ("read", 0x70, "x12"), ("quad", 0x7C, "x4"))]

KINDS = {"nor": (b"NRIB", b"NRIF", 0x128, 32, NOR),
         "nand": (b"SNIB", b"SNIF", 0x1E4, 16, NAND)}
QUAD, QUAD_ON = 0xD4, "quad_on"


def command(text):
    m = re.fullmatch(r"([0-9a-f]{2})(?:@([0-9a-f]+))?(?:/(\d+))?(?:\+(\d+))?"
                     r"(?::([0-9a-f]+)(?:\*(\d+))?)?", text)
    if not m:
        raise ValueError("no command: " + text)
    size = 0 if m[5] is None else int(m[6] or 1)
    return CMD.pack(int(m[1], 16), int(m[2] or "0", 16), int(m[3] or 0),
                    int(m[4] or 0), size, int(m[5] or "0", 16))


def command_text(raw):
    cc, addr, addr_len, dummy, size, value = CMD.unpack(raw)
    text = "%02x" % cc + (addr and "@%x" % addr or "") + \
        (addr_len and "/%d" % addr_len or "") + (dummy and "+%d" % dummy or "")
    if size or value:
        text += ":%x" % value + ("" if size == 1 else "*%d" % size)
    return text


def encode(kind, text):
    if kind == "c":
        return command(text)
    if kind == "id":
        raw = bytes.fromhex(text)
        return bytes([len(raw)]) + raw
    if kind[0] == "s":
        return text.replace("_", " ").encode()
    if kind[0] == "x":
        return bytes.fromhex(text)
    return struct.pack("<" + kind, int(text, 0))


def decode(kind, rec, at):
    if kind == "c":
        raw = rec[at:at + 16]
        return command_text(raw) if any(raw) else None
    if kind == "id":
        return bytes(rec[at + 1:at + 1 + rec[at]]).hex()
    if kind[0] == "s":
        return rec[at:at + int(kind[1:])].strip(b"\0").decode().replace(" ", "_") or None
    if kind[0] == "x":
        raw = bytes(rec[at:at + int(kind[1:])])
        return raw.hex() if any(raw) else None
    n = struct.unpack_from("<" + kind, rec, at)[0]
    return n and ("0x%x" % n if n >= 0x1000 and not n & 0xFFF else "%d" % n)


def bdma_crc32(buf, crc=0xFFFFFFFF, poly=0xEDB88320):
    for b in buf:
        for i in range(8):
            bit = (crc >> 31 ^ b >> i) & 1
            crc = crc << 1 & 0xFFFFFFFF
            if bit:
                crc = (crc >> 1 ^ poly >> 1) << 1 & 0xFFFFFFFF | 1
    return crc


def record(kind, name, fields):
    rom, magic, part, part_len, layout = KINDS[kind]
    fields = dict(fields)
    has_rom = fields.pop("rom", "1") != "0"
    r = bytearray(RECORD)
    for field, at, how in layout:
        text = fields.pop(field, "-")
        if text == "-":
            continue
        raw = encode(how, text)
        room = {"s16": 16, "id": 16 if at > 0 else 8}.get(how, len(raw))
        if len(raw) > room:
            raise ValueError("%s: %s is too long" % (name, field))
        r[ROM + at:ROM + at + len(raw)] = raw
        if kind == "nor" and field == QUAD_ON:
            r[ROM + QUAD] = 1
    if fields or len(name) > part_len:
        raise ValueError("%s: %s" % (name, ", ".join(fields) or "the name is too long"))
    r[ROM + part:ROM + part + len(name)] = name.encode()
    r[ROM:ROM + 4] = magic
    struct.pack_into("<I", r, ROM + 4, zlib.crc32(r[ROM + 8:]))
    if has_rom:
        r[0:4] = rom
        struct.pack_into("<I", r, 4, bdma_crc32(r[8:CRC_END[kind]]))
    return bytes(r)


def parse(text):
    lines = text.splitlines()
    kind, common, chips = lines[0].strip(), {}, []
    for line in lines[1:]:
        words = line.split()
        if not words:
            continue
        if line[0] != " ":
            name = words.pop(0)
            if name == "default":
                target = common
            else:
                target = dict(common)
                chips.append((name, target))
        for word in words:
            field, value = word.split("=", 1)
            target[field] = value
    return kind, chips


def build(text):
    kind, chips = parse(text)
    return b"".join(record(kind, *chip) for chip in chips)


def dump(data):
    kind = "nor" if data[ROM:ROM + 4] == b"NRIF" else "nand"
    rom, magic, part, part_len, layout = KINDS[kind]
    chips = []
    for at in range(0, len(data) - RECORD + 1, RECORD):
        r = data[at:at + RECORD]
        if r[ROM:ROM + 4] != magic:
            break
        fields = {} if r[:4] == rom else {"rom": "0"}
        for field, where, how in layout:
            fields[field] = decode(how, r, ROM + where) or None
        chips.append((r[ROM + part:ROM + part + part_len].rstrip(b"\0").decode(), fields))
    common = {}
    for field, _, _ in layout:
        values = [f[field] for _, f in chips]
        best = max(set(values), key=lambda v: (values.count(v), str(v)))
        if best and values.count(best) > len(values) // 2:
            common[field] = best
    out = [kind, wrap("default", common)]
    for name, fields in chips:
        out.append(wrap(name, {k: v or "-" for k, v in fields.items() if common.get(k) != v}))
    return "\n".join(out) + "\n"


def wrap(name, fields):
    lines = [name]
    for k, v in fields.items():
        word = "%s=%s" % (k, v)
        if len(lines[-1]) + len(word) > 98:
            lines.append(" ")
        lines[-1] += " " + word
    return "\n".join(lines)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    if sys.argv[1] == "--dump":
        with open(sys.argv[2], "rb") as f:
            sys.stdout.write(dump(f.read()))
        return
    with open(sys.argv[1]) as f:
        data = build(f.read())
    with open(sys.argv[2], "wb") as f:
        f.write(data)


if __name__ == "__main__":
    main()
