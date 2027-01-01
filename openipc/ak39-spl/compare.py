#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0+
"""Compare the EV330 first stage with the vendor's, in an emulated AK391xEV330.

  compare.py <u-boot-ak39..ev33x-nor.bin> [<directory for the test builds>]

Both stages run from the image's own header and read its U-Boot. For every
outcome of the DDR check they must make the same register accesses in the
same order and print the same text, and load the same bytes. Registers the
header does not set start with random values, the same for both stages and
inverted in every other outcome, so that each bit is seen set and clear. The
vendor's stage is read from the git history (commit 6abbf75f), so this needs a clone
that reaches it. Broken builds of ours must be told apart, and builds with a
short timeout must report a DDR, SPI or DMA that never finishes.

Needs unicorn (pip install unicorn) and the cross compiler.
"""

import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

from unicorn import (UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ,
                     UC_HOOK_MEM_WRITE, UC_MEM_WRITE, UC_MODE_ARM, Uc,
                     UcError)
from unicorn.arm_const import UC_ARM_REG_SP, UC_CPU_ARM_926

HERE = os.path.dirname(os.path.abspath(__file__))
VENDOR = "6abbf75f:openipc/ak39ev330-boot.bin"

L2, L2_LEN = 0x48000000, 0x2000
DDR, DDR_LEN = 0x80000000, 0x4000000
SYS, DDRC = 0x08000000, 0x21000000
SPI, UART, L2C = 0x20120000, 0x20130000, 0x20140000
UART_TX = 0x48001000
BUSY_READS = 3
STEPS = 8000000


def rom_writes(header):
    off = 0x2C
    while True:
        addr, value = struct.unpack_from("<II", header, off)
        if addr == 0x88888888:
            return
        if addr == 0x66668881:
            off += 12
            continue
        if addr != 0x66668888:
            yield addr, value
        off += 8


def reset_value(addr):
    return random.Random(addr).getrandbits(32)


class Camera:
    """ddr: the outcome of each DDR training, the ROM's first: "ok", "error"
    (the controller says so), "bad" (the data reads back wrong) or "stuck"."""

    def __init__(self, header, stage, flash, ddr, stuck=None):
        self.flash, self.ddr, self.stuck = flash, list(ddr), stuck
        self.regs, self.trace, self.text = {}, [], ""
        self.sent, self.pos, self.busy = [], 0, {}
        self.entry = self.fault = None
        self.invert = 0xFFFFFFFF if len(ddr) % 2 else 0
        self.train = self.ddr.pop(0)

        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        uc.ctl_set_cpu_model(UC_CPU_ARM_926)
        uc.mem_map(L2, L2_LEN)
        uc.mem_map(DDR, DDR_LEN)
        for base in (SYS, DDRC, SPI, UART, L2C):
            uc.mmio_map(base, 0x1000, self.read, base, self.write, base)
        self.regs.update({SYS + 0x1C: 0x1FFFE, SYS + 0x20: 0x280})
        self.regs.update(rom_writes(header))
        uc.mem_write(L2, stage)
        uc.reg_write(UC_ARM_REG_SP, L2 + L2_LEN - 16)
        uc.hook_add(UC_HOOK_MEM_WRITE, self.memory, begin=UART_TX,
                    end=UART_TX + 0x3F)
        uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self.memory,
                    begin=DDR, end=DDR + 3)
        uc.hook_add(UC_HOOK_CODE, self.start, begin=DDR,
                    end=DDR + DDR_LEN - 1)

    def start(self, uc, addr, size, data):
        self.entry = addr
        uc.emu_stop()

    def memory(self, uc, access, addr, size, value, data):
        if access == UC_MEM_WRITE:
            self.trace.append(("w", addr, value, size))
        else:
            if self.train == "bad":
                uc.mem_write(addr, struct.pack("<I", 0xDEADBEEF))
            self.trace.append(("r", addr, size))

    def pending(self, what):
        left = self.busy.get(what, 0)
        self.busy[what] = max(left - 1, 0)
        return left > 0 or self.stuck == what

    def read(self, uc, offset, size, base):
        addr = base + offset
        value = self.regs.setdefault(addr,
                                     reset_value(addr) ^ self.invert)
        if addr == DDRC + 0x24:
            value &= ~6
            if self.train != "stuck" and not self.pending("ddr"):
                value |= 6 if self.train == "error" else 2
        elif addr == SPI + 4:
            value = 0 if self.pending("spi") else 0x100
        elif addr == UART + 8:
            value = 5 if self.pending("uart") else 0
        elif addr == L2C + 0x80 and not self.pending("dma"):
            value = self.regs[addr] = value & ~(1 << 24)
        self.trace.append(("r", addr, size))
        return value

    def write(self, uc, offset, size, value, base):
        addr = base + offset
        self.trace.append(("w", addr, value, size))
        old = self.regs.get(addr, 0)
        self.regs[addr] = value
        if addr == DDRC + 0x24 and value & 1:
            self.train = self.ddr.pop(0) if self.ddr else "error"
            self.busy["ddr"] = BUSY_READS
        elif addr == UART + 4 and value & 1 << 16:
            self.text += chr(uc.mem_read(UART_TX, 1)[0])
            self.busy["uart"] = BUSY_READS
        elif addr == SPI and value & 0x20 and not old & 0x20:
            self.sent = []
        elif addr == SPI + 0x18:
            self.sent.append(value)
            self.busy["spi"] = BUSY_READS
        elif addr == L2C + 0x80 and value & 1 << 24:
            self.dma(uc)
            self.busy["dma"] = self.busy["spi"] = BUSY_READS

    def dma(self, uc):
        con, count = self.regs[SPI], self.regs[L2C + 0x40] * 64
        if (self.sent[:1] != [0x3B] or len(self.sent) != 5 or
                con & 0x30023 != 0x10021 or self.regs[SPI + 0x0C] != count):
            self.fault = f"bad flash read: {self.sent} {con:#x}"
            return uc.emu_stop()
        uc.mem_write(L2, b"\xff" * 0x200)
        if not self.stuck:
            at = int.from_bytes(bytes(self.sent[1:4]), "big") + self.pos
            self.pos += count
            uc.mem_write(self.regs[L2C],
                         self.flash[at:at + count].ljust(count, b"\xff"))

    def run(self):
        try:
            self.uc.emu_start(L2, 0, count=STEPS)
        except UcError as e:
            self.fault = str(e)
        self.ram = bytes(self.uc.mem_read(DDR, 0x1000000))
        return self

    def result(self):
        return (self.trace, self.text, self.ram, self.entry, self.fault)


OUTCOMES = {"passes at once": ["ok"]}
for _n in range(9):
    OUTCOMES[f"error, passes on retry {_n + 1}"] = ["error"] * (_n + 1) + ["ok"]
    OUTCOMES[f"bad data, passes on retry {_n + 1}"] = (
        ["error"] + ["bad"] * _n + ["ok"])
OUTCOMES["always an error"] = ["error"] * 10
OUTCOMES["always bad data"] = ["error"] + ["bad"] * 9

BROKEN = {
    "retry delay 4": ("ddr_retry(sel[i], 5)", "ddr_retry(sel[i], 4)"),
    "retry order 0, 1, 2": ("{ 1, 0, 2 }", "{ 0, 1, 2 }"),
    "no readback": ("if (v == PATTERN)", "if (1)"),
    "flash offset 0x1204": ("UBOOT_FLASH\t0x1200", "UBOOT_FLASH\t0x1204"),
    "no wait for the DMA": ("R(L2_DMA_REQ) & 1 << 24; n++", "0; n++"),
    "UART pin mask": ("R(SYS_PINMUX1) &= ~0xc", "R(SYS_PINMUX1) &= ~0x4"),
    "L2 source field": ("~(7 << 21)", "~(7 << 18)"),
    "one block short": ("to + len;", "to + len - BLOCK;"),
}

STUCK = {
    "DDR": (["error"] + ["stuck"] * 9, None, "F1_  FL"),
    "DDR from the start": (["stuck"] * 10, None, "F1_  FL"),
    "SPI": (["ok"], "spi", "15A \nF3_ FL"),
    "DMA": (["ok"], "dma", "15A \nF4_ FL"),
}


def build(work, name, change=None, flags=""):
    src, out = os.path.join(work, name), os.path.join(work, name, "out")
    shutil.rmtree(src, ignore_errors=True)
    shutil.copytree(HERE, src)
    path = os.path.join(src, "stage.c")
    with open(path) as f:
        text = f.read()
    if change:
        if text.count(change[0]) != 1:
            sys.exit(f"{name}: stage.c has changed, update BROKEN")
        text = text.replace(*change)
    with open(path, "w") as f:
        f.write(flags + text)
    subprocess.run(["make", "-s", "-C", src, f"O={out}"], check=True)
    with open(os.path.join(out, "stage.bin"), "rb") as f:
        return f.read()


def check(image, work):
    try:
        vendor = subprocess.run(["git", "-C", HERE, "show", VENDOR],
                                check=True, stdout=subprocess.PIPE).stdout
    except subprocess.CalledProcessError:
        sys.exit(f"no {VENDOR} here: fetch the branch's full history")
    with open(image, "rb") as f:
        flash = f.read()
    header, ours = flash[:0x200], flash[0x200:0x1200]
    failed = 0

    def report(ok, what):
        nonlocal failed
        failed += not ok
        print("ok  " if ok else "FAIL", what)

    report(header == vendor[:0x200], "the header is the vendor's")
    source = build(work, "source")
    report(ours == source.ljust(0x1000, b"\0"), "the stage is this source's")

    def run(stage, ddr, stuck=None, data=flash):
        return Camera(header, stage, data, ddr, stuck).run()

    want = {k: run(vendor[0x200:], v) for k, v in OUTCOMES.items()}
    loaded = flash[0x1200:0x41200]
    for name, ddr in OUTCOMES.items():
        v, o = want[name], run(ours, ddr)
        good = v.entry is None
        if ddr[-1] == "ok":
            good = (v.entry == 0x80E01000 and v.fault is None and
                    v.ram[0xE01000:][:len(loaded)] == loaded)
        report(good and v.result() == o.result(),
               f"DDR {name}: {len(v.trace)} accesses, {v.text!r}")

    for name, data in {"blank": b"", "zeroed": bytes(0x41200),
                       "cut short": flash[:0x9000]}.items():
        v = run(vendor[0x200:], ["ok"], data=data)
        o = run(ours, ["ok"], data=data)
        report(v.entry == 0x80E01000 and v.result() == o.result(),
               f"U-Boot {name} in flash: {v.text!r}, started all the same")

    for i, (name, change) in enumerate(BROKEN.items()):
        stage = build(work, f"broken{i}", change)
        seen = sum(run(stage, ddr).result() != want[k].result()
                   for k, ddr in OUTCOMES.items())
        report(seen > 0, f"broken, {name}: differs in {seen} of "
                         f"{len(OUTCOMES)} outcomes")

    stage = build(work, "short", flags="#define WAIT_READS 64\n")
    for name, (ddr, stuck, text) in STUCK.items():
        o = run(stage, ddr, stuck)
        report(o.entry is None and o.text == text,
               f"{name} never finishes: {o.text!r}")
    return failed


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    if len(sys.argv) == 3:
        failed = check(sys.argv[1], os.path.abspath(sys.argv[2]))
    else:
        with tempfile.TemporaryDirectory() as work:
            failed = check(sys.argv[1], work)
    sys.exit(f"{failed} failed" if failed else 0)


if __name__ == "__main__":
    main()
