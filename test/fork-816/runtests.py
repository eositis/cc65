#!/usr/bin/env python3
"""fork-816 unit tests: assembler encodings and compiler shape goldens.

No emulator here, only ca65 listings for instruction widths, expected
rejections, and emitted .s shape checks for the 65816 codegen fixes.
Run with: make -C test/fork-816
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

import abi_audit

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CA65 = ROOT / "bin" / "ca65"
CC65 = ROOT / "bin" / "cc65"
OUT = HERE / "out"
TARGET = "apple2gs"

fails: list[str] = []


def fail(msg: str) -> None:
    fails.append(msg)
    print(f"  FAIL {msg}")


def run(cmd: list) -> subprocess.CompletedProcess:
    return subprocess.run([str(c) for c in cmd], capture_output=True, text=True)


LST_LINE = re.compile(r"^\s*[0-9A-Fa-f]{6}\S*\s+\d+\s+((?:[0-9A-F]{2} )+)\s*(\S.*)$")


def enc_widths(name: str) -> dict[str, int]:
    res = run([CA65, "-l", OUT / f"{name}.lst", "-o", OUT / f"{name}.o",
               HERE / "enc" / f"{name}.s"])
    if res.returncode != 0:
        fail(f"enc/{name}.s: ca65 failed: {res.stderr.strip()}")
        return {}
    widths: dict[str, int] = {}
    for line in (OUT / f"{name}.lst").read_text().splitlines():
        m = LST_LINE.match(line)
        if not m:
            continue
        src = m.group(2).split(";")[0].strip()
        src = re.sub(r"^\S+:\s+", "", src)  # strip label prefix
        src = re.sub(r"\s+", " ", src)
        if src:
            widths[src] = len(m.group(1).split())
    return widths


def check_pos1() -> None:
    # Instruction widths the fork's 65816 codegen relies on.
    expect = {
        "adc $01,s": 2, "sbc $01,s": 2, "and $01,s": 2,
        "ora $01,s": 2, "eor $01,s": 2, "cmp $01,s": 2,
        "adc $01,s": 2, "lda ($01,s),y": 2,
        # ca65 assembles ,s offsets as signed direct page bytes (range
        # -128..127), so all ,s forms are the two byte direct encoding;
        # a stack frame must therefore stay within one direct page.
        "sta $01,s": 2,
        "ldx #$0001": 3, "ldy #$0001": 3,
        "rep #$30": 2, "sep #$20": 2, "pea $1234": 3,
        "phb": 1, "pha": 1, "ply": 1, "tsc": 1, "tcs": 1, "xba": 1,
        "bra lskip": 2, "beq lskip": 2, "jmp ($00E0)": 3,
    }
    got = enc_widths("pos1")
    for src, want in expect.items():
        if got.get(src) != want:
            fail(f"enc/pos1: '{src}' width {got.get(src)} want {want}")


def check_negative(name: str) -> None:
    res = run([CA65, "-o", OUT / f"{name}.o", HERE / "enc" / f"{name}.s"])
    if res.returncode == 0:
        fail(f"enc/{name}.s: ca65 accepted an illegal addressing mode")
    elif "ddressing mode" not in res.stderr:
        fail(f"enc/{name}.s: unexpected rejection: {res.stderr.strip()}")


def compile_shape(name: str) -> str:
    res = run([CC65, "-t", TARGET, "-o", OUT / f"{name}.s",
               HERE / "shape" / f"{name}.c"])
    if res.returncode != 0:
        fail(f"shape/{name}.c: cc65 failed: {res.stderr.strip()}")
        return ""
    return (OUT / f"{name}.s").read_text()


def code_lines(text: str) -> list[str]:
    return [ln.strip() for ln in text.splitlines()
            if ln.strip() and not ln.strip().startswith((".", ";", "/*", "**"))]


def check_callind() -> None:
    text = compile_shape("callind")
    if not text:
        return
    lines = code_lines(text)
    try:
        i = next(n for n, ln in enumerate(lines) if "jsr" in ln and "__callind" in ln)
    except StopIteration:
        fail("shape/callind: no jsr __callind")
        return
    seq = [re.sub(r"\s+", " ", s) for s in lines[max(0, i - 4):i]]
    want = [r"pha", r"lda \$[0-9a-fA-F]+,s", r"sta \$00E0", r"pla"]
    if len(seq) != 4 or not all(re.fullmatch(w, s) for w, s in zip(want, seq)):
        fail(f"shape/callind: caller sequence {seq} want pha/lda N,s/sta $00E0/pla")


def check_shapes() -> None:
    # callind checked separately; here simple contains checks.
    checks = {
        "charslot": [(r"\bpha\b", True), (r"\bphb\b", False)],
        "imm16": [(r"lda\s+#\$0000", True), (r"\bstz\b", False)],
        "longword": [(r"st[ax]\s+_L\+2", True), (r"st[ax]\s+_L\+1\b", False)],
        "stackargs": [(r"lda\s+\$05,s", True), (r"lda\s+\$03,s", True)],
    }
    for name, pats in checks.items():
        text = compile_shape(name)
        if not text:
            continue
        for pat, want in pats:
            hit = re.search(pat, text) is not None
            if hit != want:
                fail(f"shape/{name}: /{pat}/ present={hit} want={want}")


def main() -> int:
    for tool in (CA65, CC65):
        if not tool.exists():
            print(f"missing {tool}: run make -C src first", file=sys.stderr)
            return 2
    OUT.mkdir(exist_ok=True)
    check_pos1()
    check_negative("neg1")
    check_negative("neg2")
    check_callind()
    check_shapes()
    audit_rc = abi_audit.main([])          # static ABI audits, plan item 1.1
    if audit_rc == 2:
        print("abi_audit: missing tools", file=sys.stderr)
        return 2
    if audit_rc != 0:
        fail("abi_audit reported findings (FINDING lines above)")
    if fails:
        print(f"fork-816: {len(fails)} failure(s)")
        return 1
    print("fork-816: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
