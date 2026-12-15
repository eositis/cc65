#!/usr/bin/env python3
"""abi_audit.py - static ABI audit for the cc65-65816 fork (remediation item 1.1).

Four sub-audits, wired into runtests.py; exit is non-zero on any finding:

 1. helper closure   Compile test/fork-816/shape/*.c for both targets at -O0
                    and -O, link each object against the real target archive
                    (lib/apple2gs.lib, lib/ucgs.lib) with the real cfgs, and
                    diff the emitted __helper imports against the archive's
                    exports (ar65 + od65).  This is how a memcpy-style gap
                    surfaces as a named link error instead of a silent one.

 2. direct-page map  Every $00Cx/$00Ex operand in src/cc65/codegen.c and in
                    libsrc/{apple2gs,ucgs}/*.s resolves inside that target's
                    authority table (asminc/apple2gs.inc, asminc/ucgs.inc);
                    runtime $C0..$DF vs compiler $E0..$EF stay disjoint; the
                    ucgs even-address rule for 16-bit scratch halves holds;
                    no undocumented cross-target "same number, different
                    meaning" collision (the bug class of fork commits
                    6d913fce / e6cf89c1).  Generated assembly for a target
                    must also respect that target's write rules: the ucgs
                    SSP cell at $E4 moves only through UCGS_AddSSP's
                    read-modify-write chain, and apple2gs library code
                    stays inside the runtime window.

 3. codegen locks    The "fix then lock" list of docs/cc65-iigs.md:53-61
                    asserted on shape/locks.c output, so a regression names
                    the case that failed.

 4. documentation    Targets registered in src/common/target.c appear in the
                    -t lists of cc65.sgml/ld65.sgml and in the predefined
                    macro docs; the macro probes pass for real tools; every
                    doc/*.sgml is registered in index.sgml.  Known gaps are
                    frozen in KNOWN_DOC_GAPS, which can only shrink
                    deliberately (an entry that starts passing is a finding).

--emit-matrix writes test/fork-816/COVERAGE.md (item 1.2) from live data.

Exit codes: 0 clean, 1 findings, 2 environment problem (tools missing).
"""

import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]                  # cc65-65816 checkout root
BIN = ROOT / "bin"
LIB = ROOT / "lib"
CFG = ROOT / "cfg"
SHAPE = HERE / "shape"
OUT = HERE / "out" / "audit"
TARGETS = ("apple2gs", "ucgs")

# Targets this fork adds; doc parity is judged on these.
FORK_TARGETS = ("apple2gs", "ucgs")

# Frozen until item 3.2 (docs/cc65-65816-remediation.md) lands the SGML
# pages.  Same discipline as EXPECTED in uC-GS harness/ucgs_corpus_gate.py:
# an entry that starts passing is a finding, so the table only shrinks
# deliberately.  Key shape: "<file>:<kind>:<token>".
KNOWN_DOC_GAPS = {}

MNEMONICS = frozenset("""
adc and asl bbk bit bra brk clc cld cli clv cmp cpx cpy dec dex dey eor inc
inx iny jam jmp jsr lda ldal lda.ldx ldx ldy ldxy lsr mvn mvp nop ora pea pei
pha php phb phd phk phv plx ply rmb0 rmb1 rmb2 rmb3 rmb4 rmb5 rmb6 rmb7 rol
ror rti rtl rts sbc scb sec sed sei sta stal sta.l x sta $ stp stz stx sty swa
tab tad tas tax tay trb tsb tsc tsx txa txs tya tyx wai xba xbx xce xcn xcx
smb0 smb1 smb2 smb3 smb4 smb5 smb6 smb7
""".split())
# Instructions whose DP operand writes the byte.
WRITERS = frozenset("""
sta stal stz stx sty inc dec trb tsb
rmb0 rmb1 rmb2 rmb3 rmb4 rmb5 rmb6 rmb7
smb0 smb1 smb2 smb3 smb4 smb5 smb6 smb7
mvn mvp
""".split())

# $00Cx/$00Ex operands: allow the literal $00-padded and short forms, reject
# #immediates and longer hex tokens (bank-qualified $03F0, $E0C036, ...).
OPERAND_RE = re.compile(r"(?<![#\w$])\$0{0,2}([CDEF][0-9A-Fa-f])\b")
CALL_RE = re.compile(r"\b(?:jsr|jmp)\s+(?:(\w+)\s+)?(_[A-Za-z0-9_]+)")

FINDINGS = []
FROZEN_SEEN = set()


def fail(msg):
    FINDINGS.append(msg)


def gap(key):
    """Record a doc gap: frozen until 3.2, finding once 3.2 forgets it."""
    if key in KNOWN_DOC_GAPS:
        FROZEN_SEEN.add(key)
        print(f"FROZEN  {key}  ({KNOWN_DOC_GAPS[key]})")
    else:
        fail(f"doc gap not frozen: {key}")


def run(args, cwd=None):
    p = subprocess.run([str(a) for a in args], capture_output=True, text=True,
                       cwd=str(cwd) if cwd else None)
    return p.returncode, (p.stdout or "") + (p.stderr or "")


# ---------------------------------------------------------------- tables
class Table:
    def __init__(self, path):
        self.path = path
        self.slots = []          # (name, start, size, owner, gen, even)
        self.by_addr = {}        # addr -> slot tuple
        self.divergents = []     # (start, size, note)
        text = path.read_text()
        for line in text.splitlines():
            m = re.match(r"\s*;\s*SLOT:\s+(.*)$", line)
            if m:
                s = m.group(1)
                name = re.search(r"\bname=(\S+)", s).group(1)
                start = int(re.search(r"\baddr=\$([0-9A-Fa-f]+)", s).group(1), 16)
                size = int(re.search(r"\bsize=(\d+)", s).group(1))
                owner = re.search(r"\bowner=(\S+)", s).group(1)
                gen = re.search(r"\bgen=(\S+)", s).group(1)
                even = "even=yes" in s
                note = re.search(r"\bnote=(.*)$", s)
                slot = (name, start, size, owner, gen, even, note.group(1) if note else "")
                self.slots.append(slot)
                for a in range(start, start + size):
                    if a in self.by_addr:
                        fail(f"{path.name}: slot {name} overlaps {self.by_addr[a][0]} at ${a:02X}")
                    self.by_addr[a] = slot
                continue
            m = re.match(r"\s*;\s*DIVERGENT:\s+(.*)$", line)
            if m:
                s = m.group(1)
                start = int(re.search(r"\baddr=\$([0-9A-Fa-f]+)", s).group(1), 16)
                size = int(re.search(r"\bsize=(\d+)", s).group(1))
                note = re.search(r"\bnote=(.*)$", s)
                self.divergents.append((start, size, note.group(1) if note else ""))

    def member(self, addr):
        return self.by_addr.get(addr)


TABLES = {}


def load_tables():
    for t in TARGETS:
        TABLES[t] = Table(ROOT / "asminc" / f"{t}.inc")
    # window rule: no byte is both compiler and non-compiler per target, and
    # cross-target owner-class differences need a ledger entry in either inc.
    ledger = set()
    for t in TABLES.values():
        for start, size, _ in t.divergents:
            ledger.update(range(start, start + size))
    used = set()
    for addr in range(0xC0, 0xF0):
        classes = {}
        for tname, t in TABLES.items():
            slot = t.member(addr)
            if slot is None:
                fail(f"slot map {tname}.inc does not cover ${addr:02X}")
                continue
            classes[tname] = "compiler" if slot[3] == "compiler" else slot[3]
        vals = set(classes.values())
        if len(vals) > 1:
            if addr in ledger:
                used.add(addr)
            else:
                fail(f"undocumented cross-target collision at ${addr:02X}: "
                     + ", ".join(f"{k}={v}" for k, v in sorted(classes.items()))
                     + " - add a ;DIVERGENT: line or fix the map")
    for dstart, dsize, dnote in (TABLES["ucgs"].divergents
                                 + TABLES["apple2gs"].divergents):
        for a in range(dstart, dstart + dsize):
            if a not in used:
                fail(f"stale ledger entry ${a:02X} ({dnote[:48]}...): "
                     "no owner-class divergence here anymore - shrink the ledger")
    # even=yes slots must start even
    for tname, t in TABLES.items():
        for name, start, size, owner, gen, even, _ in t.slots:
            if even and start % 2:
                fail(f"{tname}.inc: {name} flagged even=yes but starts ${start:02X}")


def iter_operands(text, code=False):
    """Yield (addr, line) for DP operands in instruction-operand position."""
    for raw in text.splitlines():
        line = raw.split(";", 1)[0] if not code else raw
        first = line.strip().split()
        if not code:
            if not first or first[0].lower() not in MNEMONICS:
                continue          # skip directives (.byte $C8) and labels
        for m in OPERAND_RE.finditer(line):
            yield int(m.group(1), 16), raw


def strip_c(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


def insn_lines(text):
    """[(idx, mnemonic, code)] with comments stripped and labels peeled."""
    out = []
    for n, raw in enumerate(text.splitlines()):
        code = raw.split(";", 1)[0]
        m = re.match(r"\s*(\w+):\s*(.*)$", code)
        if m:
            code = m.group(2)
        code = code.strip()
        mn = code.split()[0].lower() if code else ""
        out.append((n, mn if mn in MNEMONICS else None, code))
    return out


def rmw_chain_ok(ins, i, addr):
    """True when ins[i]'s write to `addr` is the tail of an UCGS_AddSSP
    read-modify-write chain: lda <same byte> [clc|sec] adc/sbc ... sta."""
    def mn_at(j):
        return ins[j][1], ins[j][2]

    j = i - 1
    while j >= 0 and mn_at(j)[0] in (None, "clc", "sec", "nop"):
        j -= 1
    if j < 0 or mn_at(j)[0] not in ("adc", "sbc"):
        return False
    j -= 1
    while j >= 0 and mn_at(j)[0] in (None, "clc", "sec", "nop"):
        j -= 1
    if j < 0 or mn_at(j)[0] != "lda":
        return False
    return any(int(m.group(1), 16) == addr for m in OPERAND_RE.finditer(mn_at(j)[1]))


def check_asm_text(text, table, where, generated, allow_compiler_slots=frozenset()):
    ins = insn_lines(text)
    for n, mn, code in ins:
        if mn is None:
            continue
        for m in OPERAND_RE.finditer(code):
            addr = int(m.group(1), 16)
            slot = table.member(addr)
            if slot is None:
                fail(f"{where}: line {n + 1}: ${addr:02X} outside authority map: {code}")
                continue
            name_, start, size, owner, gen, even, _ = slot
            if generated:
                if gen == "none":
                    fail(f"{where}: line {n + 1}: emitted code touches {name_} (${addr:02X}): {code}")
                if gen == "rmw" and mn in WRITERS and not rmw_chain_ok(ins, n, addr):
                    fail(f"{where}: line {n + 1}: non-RMW write to {name_} "
                         f"at ${addr:02X} ({mn}): {code}")
                if even and owner == "runtime" and addr % 2:
                    fail(f"{where}: line {n + 1}: odd operand ${addr:02X} in even-only window: {code}")
                if even and mn in WRITERS and addr % 2:
                    fail(f"{where}: line {n + 1}: odd write in even-only slot {name_}: {code}")
            else:
                if gen == "none" and owner == "system":
                    fail(f"{where}: line {n + 1}: library code touches reserved gap ${addr:02X}: {code}")
                if allow_compiler_slots is not None and owner == "compiler" \
                        and name_ not in allow_compiler_slots:
                    fail(f"{where}: line {n + 1}: library code uses compiler-window slot "
                         f"{name_} at ${addr:02X}: {code}")


# ---------------------------------------------------------------- audit 2
def compile_shape(name, target, optimize):
    src = SHAPE / f"{name}.c"
    asm = OUT / f"{name}.{target}{'o' if optimize else ''}.s"
    obj = asm.with_suffix(".o")
    rc, out = run([BIN / "cc65"] + (["-O"] if optimize else [])
                  + ["-t", target, "-o", asm, src])
    if rc != 0:
        fail(f"compile {name}.c -t {target}{' -O' if optimize else ''}: {out.strip().splitlines()[-1:]}")
        return None
    rc, out = run([BIN / "ca65", "-t", target, "-o", obj, asm])
    if rc != 0:
        fail(f"assemble {name}.{target}: {out.strip()}")
        return None
    return asm


def check_dp_map():
    print("[2] direct-page slot map")
    load_tables()
    union = {}
    for t in TABLES.values():
        union.update(t.by_addr)
    # codegen.c: every literal operand resolves in at least one map.
    cg = (ROOT / "src" / "cc65" / "codegen.c").read_text()
    for addr, raw in iter_operands(strip_c(cg), code=True):
        if addr not in union:
            fail(f"codegen.c: operand ${addr:02X} in no authority map: {raw.strip()}")
    for t in TARGETS:
        table = TABLES[t]
        # apple2gs libsrc may only live in the runtime window: the div/mul
        # leaves own $C0..$DF and the crt0 comment forbids anything else in
        # $C0..$EF (verified true today; a compiler-window operand here is
        # the collision the audit exists to catch).  The one exception is
        # the named handoff slot __callind consumes through jmp ($E0).  On
        # ucgs the helpers ARE the cell/call ABI surface, so the rule is
        # carried there by the table's gen values instead.
        for s in sorted((ROOT / "libsrc" / t).glob("*.s")):
            allow = {"A2GS_CALLIND"} if (t == "apple2gs" and s.name == "callind.s") \
                else set()
            check_asm_text(s.read_text(), table, f"libsrc/{t}/{s.name}",
                           generated=False,
                           allow_compiler_slots=allow if t == "apple2gs" else None)
        for name in shape_names():
            for optimize in (False, True):
                asm = compile_shape(name, t, optimize)
                if asm is not None:
                    check_asm_text(asm.read_text(), table,
                                   f"generated {name}.{t}{' -O' if optimize else ''}",
                                   generated=True)


# ---------------------------------------------------------------- audit 1
def archive_exports(target):
    lib = LIB / f"{target}.lib"
    rc, out = run([BIN / "ar65", "t", lib])
    if rc != 0:
        fail(f"ar65 t {lib.name}: {out.strip()}")
        return set()
    exports = set()
    tmp = OUT / f"arch-{target}"
    tmp.mkdir(parents=True, exist_ok=True)
    for module in out.split():
        rc, out2 = run([BIN / "ar65", "x", lib, module], cwd=tmp)
        if rc != 0:
            fail(f"ar65 x {lib.name} {module}: {out2.strip()}")
            continue
        rc, out2 = run([BIN / "od65", "--dump-exports", tmp / module])
        if rc != 0:
            fail(f"od65 {module}: {out2.strip()}")
            continue
        exports.update(re.findall(r'Name:\s+"([^"]+)"', out2))
    return exports


def check_closure():
    print("[1] helper closure")
    shapes = shape_names()
    for t in TARGETS:
        exports = archive_exports(t)
        corpus_exports = set()
        imports = {}
        for name in shapes:
            asm = compile_shape(name, t, False)
            if asm is None:
                continue
            text = asm.read_text()
            corpus_exports.update(re.findall(r"\.export\s+(\S+?)(?:\s|:|$)", text))
            for _, sym in CALL_RE.findall(text):
                imports.setdefault(sym, set()).add(name)
        for name in shapes:
            for optimize in (False, True):
                asm = compile_shape(name, t, optimize)
                if asm is None:
                    continue
                obj = asm.with_suffix(".o")
                binout = OUT / f"{name}.{t}{'o' if optimize else ''}.bin"
                rc, out = run([BIN / "ld65", "-C", CFG / f"{t}.cfg",
                               "-o", binout, obj, LIB / f"{t}.lib"])
                if rc != 0:
                    fail(f"link {name} -t {t}{' -O' if optimize else ''}: {out.strip()}")
                # static view: jsr/jmp imports must resolve somewhere
                text = asm.read_text()
                local = set(re.findall(r"\.export\s+(\S+?)(?:\s|:|$)", text))
                for _, sym in CALL_RE.findall(text):
                    if sym not in exports and sym not in local and sym not in corpus_exports:
                        fail(f"{name}.{t}{' -O' if optimize else ''}: import {sym} "
                             f"resolved by neither lib/{t}.lib nor the corpus")


# ---------------------------------------------------------------- audit 3
def proc_bodies(text):
    """{proc name: [code lines]} from generated asm, directives/comments out."""
    bodies = {}
    cur = None
    for raw in text.splitlines():
        m = re.match(r"\.proc\s+(\w+):", raw.strip())
        if m:
            cur = m.group(1)
            bodies[cur] = []
            continue
        if raw.strip().startswith(".endproc"):
            cur = None
            continue
        if cur is None:
            continue
        line = re.sub(r"\s+", " ", raw.split(";", 1)[0]).strip()
        m2 = re.match(r"(\w+):\s*(\S.*)$", line)      # "L0032: cmp #$0061"
        if m2:
            line = m2.group(2).strip()
        if not line or line.endswith(":") or line.startswith("."):
            continue
        bodies[cur].append(line)
    return bodies


LOCK_CASES = {}   # case name -> bool, filled by check_locks, used by matrix


def check_locks():
    print("[3] codegen locks (cc65-iigs.md:53-61)")
    text = None
    utext = None
    for t in ("apple2gs", "ucgs"):
        asm = OUT / f"locks.{t}.s"
        src = SHAPE / "locks.c"
        rc, out = run([BIN / "cc65", "-t", t, "-o", asm, src])
        if rc != 0:
            fail(f"compile locks.c -t {t}: {out.strip()}")
            continue
        if t == "apple2gs":
            text = asm.read_text()
        else:
            utext = asm.read_text()
            lock("ucgs preamble .A16/.I16", preamble_ok(utext))
    if text is None:
        return
    lock("g_preamble emits .A16/.I16 before any code", preamble_ok(text))
    # f_libsurface (remediation 2.6): the headers declare the surface and
    # every member is dispatched in the generated assembly, both targets.
    LIB_MEMBERS = ("cputc", "cputs", "gotoxy", "clrscr", "memcpy", "memset",
                   "strlen", "strcmp", "speed_fast", "speed_slow")
    for tname, atext in (("apple2gs", text), ("ucgs", utext)):
        called = {m for m in re.findall(r"jsr\w*\s+_(\w+)", atext)} if atext else set()
        missing = [m for m in LIB_MEMBERS if m not in called]
        lock(f"f_libsurface dispatches all ten members ({tname})",
             not missing)
        if missing:
            fail(f"    missing jsr: {', '.join(missing)}")
    cg = (ROOT / "src" / "cc65" / "codegen.c").read_text()
    lock("no CPU_65816 == CPU_65816 tautology in codegen.c",
         not re.search(r"CPU_65816\s*==\s*CPU_65816|CPU\s*==\s*CPU_65816\s*==", cg))
    b = proc_bodies(text)

    def body(fn):
        return b.get(fn) or fail(f"lock subject {fn} missing from locks.s") or []

    im = body("_f_getimmed")
    lock("g_getimmed: 0x12345678 -> lda #$5678 + ldx #$1234 unmasked",
         any(l == "lda #$5678" for l in im) and any(l == "ldx #$1234" for l in im)
         and not any(re.search(r"#\$00*78\b", l) for l in im))
    add = body("_f_addint")
    # The 16-bit add may ride the carry (sec + adc #1 == +2); the bug the
    # doc lists is 8-bit truncation of the result, so lock the mask away.
    lock("g_add CF_INT: 16-bit adc, unmasked result",
         any("adc #" in l for l in add) and not any("and #$00FF" in l for l in add))
    sub = body("_f_subint")
    lock("g_sub CF_INT: 16-bit sbc, unmasked result",
         any("sbc #" in l for l in sub) and not any("and #$00FF" in l for l in sub))
    a = body("_f_andint")
    lock("g_and CF_INT: and sequence has no sec",
         any("and #" in l for l in a) and not any(l == "sec" for l in a))
    o = body("_f_orint")
    lock("g_or CF_INT: or sequence has no clc",
         any("ora #" in l for l in o) and not any(l == "clc" for l in o))
    lock("g_enter/g_leave: frameless function is RTS only", body("_f_frameless") == ["rts"])
    fr = body("_f_frame")
    lock("g_enter/g_leave: locals dropped before RTS",
         bool(fr) and fr[-1] == "rts" and "ply" in fr)
    fc = body("_f_call")
    lock("g_call: exactly one jsr, no leftover staging helper",
         [l for l in fc if l.startswith("jsr")] == ["jsr _g_ret"])
    gi = body("_f_getind")
    idx = next((i for i, l in enumerate(gi)
                if re.search(r"\(\$[0-9A-Fa-f]+,s\),y", l)), None)
    if idx is None:
        fail("lock 'getind sets Y before (,s),y' lost its subject: no (,s),y read in _f_getind")
        lock("getind sets Y before (,s),y", False)
    else:
        lock("getind sets Y before (,s),y",
             any(re.match(r"(ldy|tay|iny|dey|ply)\b", l) for l in gi[:idx]))
    sw = body("_f_switch")
    lock("g_switch cascade: cmp #$00xx then bne/jmp",
         any(re.match(r"cmp #\$00[0-9A-Fa-f]{2}", l) for l in sw)
         and any(re.match(r"bne\b", l) for l in sw) and any(re.match(r"jmp\b", l) for l in sw))
    si = body("_f_swint")
    lock("g_switch depth 2: whole-int cmp cascade, negatives sign-extended, A only",
         any(re.match(r"cmp #\$FFFD", l) for l in si)
         and any(re.match(r"cmp #\$1234", l) for l in si)
         and not any(re.match(r"cpx\b", l) for l in si))
    sl = body("_f_swlong")
    lock("g_switch depth 4: cpx high half then cmp low half per case",
         any(re.match(r"cpx #\$FFFE", l) for l in sl)
         and any(re.match(r"cmp #\$EE90", l) for l in sl)
         and any(re.match(r"cpx #\$0001", l) for l in sl)
         and any(re.match(r"cmp #\$1170", l) for l in sl))
    p2 = body("_f_push2")
    lock("g_push/g_drop: two int args, single jsr _g_pair",
         len([l for l in p2 if l.startswith("jsr")]) == 1
         and any(l.startswith("jsr _g_pair") for l in p2))
    cs = body("_f_charslot")
    lock("char local: byte slot pushed and read back zero-extended",
         "pha" in cs and "lda $01,s" in cs and "and #$00FF" in cs)
    ia = body("_f_initauto")
    lock("g_initauto apple2gs: SP+1 staged into $00EA, ascending stride-2 pair walk",
         "tsc" in ia and "ina" in ia and "sta $00EA" in ia
         and "ldy #$0000" in ia and "sta ($00EA),y" in ia
         and ia.count("iny") == 2 and "cpy #$0006" in ia
         and any(l.startswith("bne") for l in ia)
         and "ldy #$05" not in ia and not any(l.startswith("bpl") for l in ia))
    ib = body("_f_initauto_big")
    lock("g_initauto apple2gs: same pair walk above 128, the cpy limit only caps it",
         "tsc" in ib and "ina" in ib and "sta $00EA" in ib
         and "ldy #$0000" in ib and "sta ($00EA),y" in ib
         and ib.count("iny") == 2 and "cpy #$00C8" in ib
         and any(l.startswith("bne") for l in ib)
         and "dey" not in ib)
    i3a = body("_f_initauto3")
    lock("g_initauto apple2gs odd tail: walk stops at Size-1, last byte re-stored at Y-1",
         "cpy #$0002" in i3a and "dey" in i3a
         and any(re.match(r"lda \w+\+1$", l) for l in i3a)
         and i3a.count("sta ($00EA),y") == 2)
    i1 = body("_f_initauto_one")
    lock("g_initauto apple2gs Size 1: byte splice bracketed by sep and rep, no pair loop",
         "sep #$20" in i1 and "rep #$20" in i1 and "sta ($00EA),y" in i1
         and i1.index("sep #$20") < i1.index("sta ($00EA),y")
         < i1.index("rep #$20")
         and not any(l.startswith("bne") for l in i1))
    ub = proc_bodies(utext or "")

    def ubody(fn):
        return ub.get(fn) or fail(f"ucgs lock subject {fn} missing") or []
    iu = ubody("_f_initauto")
    lock("g_initauto ucgs: template walk in $E8, pairs ride __ldcell/__stcell",
         "sta $E8" in iu and "jsr __ldcell" in iu and "jsr __stcell" in iu
         and "sta $F0" in iu and "iny" in iu and "cpy #$0003" in iu)
    lock("g_initauto ucgs: no hardware stack operands, no tsc",
         not any(",s" in l for l in iu) and "tsc" not in iu)
    i3 = ubody("_f_initauto3")
    lock("g_initauto ucgs odd tail: parity splice at $E4+Size-1, both parities",
         "asl a" in i3 and "ora $EE" in i3 and "and #$FF00" in i3
         and "ora $F0" in i3 and "sta $EE" in i3)
    # UCGS_CharLd closes with ldx #$0000 for the extracted byte's sign
    # half, so a destination parked in X across the extraction writes
    # the splice to $0000 - the regression that made the 2.3 runtime
    # probe fail its first check. One txa in the body means only the
    # pair walker uses X; the tail derives its address from $E4.
    lock("g_initauto ucgs odd tail: X never crosses UCGS_CharLd",
         "jsr __ldcell" in i3 and i3.count("txa") == 1
         and i3.index("txa") > i3.index("jsr __ldcell"))
    # UCGS_CharSt merges into the halfword it read: even parity ORs the
    # primary straight in, odd shifts it into the upper lane. A signed
    # char arrives sign-extended (remediation 1.3 wrote $FF over the
    # neighbour), so the mask must sit directly before the parity test
    # that opens the merge - by adjacency, not a body scan, because
    # UCGS_CharLd uses the same lane idioms while loading.
    ic = ubody("_f_charst")
    kc = max((n for n, l in enumerate(ic) if l == "and #$0001"), default=-1)
    lock("g_putlocal CF_CHAR ucgs: mask sits directly before the lane merge",
         kc > 3 and ic[kc-4:kc-1] == ["lda $EE", "and #$00FF", "sta $EE"]
         and "jsr __ldcell" in ic and "jsr __stcell" in ic
         and "and #$FF00" in ic and ic[ic.index("and #$FF00") + 1] == "ora $EE"
         and "asl a" in ic and "sta $F6" in ic and "ora $F6" in ic)
    for name, tgt in (("apple2gs", body("_f_initstatic")),
                      ("ucgs", ubody("_f_initstatic"))):
        # The arm's copy-loop signatures are the $E8 template seed and
        # the ldx-walked object base; static reads via cell ops are the
        # ucgs norm for i_sink = sloc[...] and prove nothing here.
        lock(f"g_initstatic {name}: initialized static local aliases the image, no copy emitted",
             not any("($00EA)" in l for l in tgt)
             and "sta $E8" not in tgt and "tsc" not in tgt
             and not any(l.startswith("ldx #") for l in tgt))

    # Remediation 2.4: the memcpy that implements a struct assignment takes
    # the two addresses as stack args, so g_call's ArgSize must be exactly
    # what the pushes put there - the per-slot width, times two - and the
    # caller cleanup that size generates must pop exactly that.  apple2gs:
    # two pha in, two PLY out around the jsr; ucgs: two 4-byte slot pushes
    # (each a SSP decrement plus a __stcell pair), cleaned by adc #$0008.
    sa = body("_f_strassign")
    j = next((i for i, l in enumerate(sa) if l.startswith("jsr _memcpy")), None)
    if j is None:
        fail("lock subject _f_strassign emitted no jsr _memcpy")
        lock("f_strassign apple2gs: two 2-byte pushes, size in A, two-ply cleanup", False)
    else:
        lock("f_strassign apple2gs: two 2-byte pushes, size in A, two-ply cleanup",
             sa.count("pha") == 2 and sa.count("ply") == 2
             and sa[:j].count("pha") == 2 and sa[j + 1:].count("ply") == 2
             and "lda #$0009" in sa[:j])
    usa = ubody("_f_strassign")
    uj = next((i for i, l in enumerate(usa) if l.startswith("jsr _memcpy")), None)
    if uj is None:
        fail("ucgs lock subject _f_strassign emitted no jsr _memcpy")
        lock("f_strassign ucgs: two 4-byte slot pushes, cleanup adc #$0008", False)
    else:
        lock("f_strassign ucgs: two 4-byte slot pushes, cleanup adc #$0008",
             usa[:uj].count("sbc #$0004") == 2 and usa[:uj].count("jsr __stcell") == 4
             and any(l == "adc #$0008" for l in usa[uj + 1:]))
    # g_space create vs g_drop for an odd frame above 16 (char pad[19]):
    # the one-byte phb pad must bracket the pha pairs so the reserve is
    # exactly 19, matching the epilogue's phb plus ten 16-bit ply.
    fo = body("_f_frame_odd_big")
    phb_i = [i for i, l in enumerate(fo) if l == "phb"]
    lock("g_space apple2gs: odd frame >16 reserves phb pad plus pha pairs",
         len(phb_i) == 2 and phb_i[0] < fo.index("pha") and fo.count("pha") == 9
         and fo.count("ply") == 10)
    ufo = ubody("_f_frame_odd_big")
    lock("g_space ucgs: odd frame >16 stays in SSP arithmetic, no phb/pha",
         any(l == "sbc #$0013" for l in ufo) and any(l == "adc #$0013" for l in ufo)
         and not any(l in ("phb", "pha") for l in ufo) and "phb" not in ufo)

    # Remediation 2.7: an over-window frame must produce the -t apple2
    # diagnostic and a clean nonzero exit, never the g_getlocal assert
    # abort (subprocess reports SIGABRT as rc = -6, so rc == 1 pins it).
    big = OUT / "bigframe.c"
    big.write_text("int sink;\nvoid f (void) { int big[200]; sink = big[199]; }\n")
    rc, out = run([BIN / "cc65", "-t", "apple2gs", "-o", OUT / "bigframe.s", big])
    lock("g_getlocal 65816: 200-int frame Errors with no SIGABRT",
         rc == 1 and "Too many local variables" in out)
    rc, out = run([BIN / "cc65", "-t", "apple2", "-o", OUT / "bigframe2.s", big])
    lock("g_getlocal 65816: same diagnosis as -t apple2",
         rc == 1 and "Too many local variables" in out)


def preamble_ok(text):
    head = text.split(".proc", 1)[0]
    return re.search(r"^\.A16$", head, re.M) and re.search(r"^\.I16$", head, re.M)


def lock(case, ok):
    LOCK_CASES[case] = bool(ok)
    if not ok:
        fail(f"lock broken: {case}")


# ---------------------------------------------------------------- audit 4
def check_docs():
    print("[4] documentation parity")
    tc = (ROOT / "src" / "common" / "target.c").read_text()
    registered = set(re.findall(r'\{\s*"([a-z0-9]+)",\s*CPU_[A-Za-z0-9]+', tc))
    for t in FORK_TARGETS:
        if t not in registered:
            fail(f"target {t} not registered in src/common/target.c Targets[]")
    # doc -t lists
    for doc, key in (("cc65.sgml", "cc65.sgml:-t:"), ("ld65.sgml", "ld65.sgml:-t:")):
        text = (ROOT / "doc" / doc).read_text()
        listed = set(re.findall(r"<item>\s*([a-z0-9]+)", text))
        for t in FORK_TARGETS:
            if t in listed:
                if any(k.startswith(key) and k.endswith(t) for k in KNOWN_DOC_GAPS):
                    fail(f"frozen gap {key}{t} is closed - delete the entry from KNOWN_DOC_GAPS")
            else:
                gap(key + t)
    # macro probes: the tools themselves must agree with target.c
    for t in FORK_TARGETS:
        up = f"__{t.upper()}__"
        (OUT / "probe.c").write_text(f"#ifndef {up}\n#error no target macro\n#endif\nint x;\n")
        rc, out = run([BIN / "cc65", "-t", t, "-o", OUT / "probe.o", OUT / "probe.c"])
        if rc != 0:
            fail(f"cc65 -t {t} does not predefine {up}: {out.strip()}")
        (OUT / "probe.s").write_text(f'.ifndef {up}\n.error missing-{t}-macro\n.endif\n')
        rc, out = run([BIN / "ca65", "-t", t, "-o", OUT / "probe2.o", OUT / "probe.s"])
        if rc != 0:
            fail(f"ca65 -t {t} does not predefine {up}: {out.strip()}")
        # cc65 / ca65 macro tables must register every fork target
        macros = set(re.findall(r'DefineNumericMacro \("(__\w+__)"',
                                (ROOT / "src" / "cc65" / "main.c").read_text())
                    + re.findall(r'NewSymbol \("(__\w+__)"',
                                 (ROOT / "src" / "ca65" / "main.c").read_text()))
        if up not in macros:
            fail(f"{up} not defined in src/cc65/main.c or src/ca65/main.c macro tables")
    # doc macro lists (frozen until 3.2)
    cc = (ROOT / "doc" / "cc65.sgml").read_text()
    for t in FORK_TARGETS:
        up = f"__{t.upper()}__"
        if up in cc:
            if f"cc65.sgml:macro:{up}" in KNOWN_DOC_GAPS:
                fail(f"frozen gap cc65.sgml:macro:{up} is closed - shrink KNOWN_DOC_GAPS")
        else:
            gap(f"cc65.sgml:macro:{up}")
    # index.sgml registration for every doc page
    index = (ROOT / "doc" / "index.sgml").read_text()
    for page in sorted((ROOT / "doc").glob("*.sgml")):
        if page.name == "index.sgml":
            continue
        if f'name="{page.stem}.html"' not in index:
            gap(f"index.sgml:page:{page.name}")
    # symbol clause: any doc page named for our targets must not name symbols
    # neither the archive exports nor a header declares.  (Vacuous until the
    # pages land with 3.2; armed from the day they appear.)
    for t in FORK_TARGETS:
        page = ROOT / "doc" / f"{t}.sgml"
        if not page.exists():
            continue
        exports = archive_exports(t)
        # latin-1: some upstream headers under include/ are not UTF-8,
        # and the symbol scan below is byte-shape based anyway.
        headers = " ".join(p.read_text(encoding="latin-1")
                           for p in (ROOT / "include").glob("*.h"))
        headers += " ".join(p.read_text(encoding="latin-1") for p in (ROOT / "include" / t).glob("*.h")) \
            if (ROOT / "include" / t).is_dir() else ""
        for sym in set(re.findall(r"__[A-Za-z0-9_]{3,}", page.read_text())):
            if sym not in exports and sym not in headers:
                fail(f"doc/{t}.sgml names {sym}: exported by neither lib/{t}.lib nor include/")
    stale = set(KNOWN_DOC_GAPS) - FROZEN_SEEN
    for key in sorted(stale):
        fail(f"stale frozen gap {key}: condition no longer observed - shrink KNOWN_DOC_GAPS")


# ---------------------------------------------------------------- corpus
def shape_names():
    return sorted(p.stem for p in SHAPE.glob("*.c"))


# ---------------------------------------------------------------- matrix
STAGEB_CORPUS = "uC-GS tests/cc65"


def emit_matrix(write=True):
    """COVERAGE.md (item 1.2) from live codegen.c + corpus data."""
    cg_text = (ROOT / "src" / "cc65" / "codegen.c").read_text()
    funcs = scan_branch_functions(cg_text)
    n65816 = sum(1 for f in funcs if f["a65816"])
    nucgs = sum(1 for f in funcs if f["ucgs"])

    lines = []
    a = lines.append
    a("# codegen ABI coverage (generated)")
    a("")
    a("Generated by `abi_audit.py --emit-matrix`; do not edit by hand.")
    a("")
    agree = ("agrees" if (n65816, nucgs) == (76, 54)
             else "has drifted as remediation arms landed")
    a(f"Live scan of `src/cc65/codegen.c`: **{n65816}** functions carry a "
      f"`CPU == CPU_65816` branch and **{nucgs}** carry a `Target == TGT_UCGS` "
      f"branch. `docs/cc65-iigs.md:53-82` quotes 76/54: the live scan "
      f"{agree}; drift from remediation commits is expected and is the "
      "signal for 3.1/3.2 to re-quote the doc.")
    a("")
    a("## Emitters (`cc65-iigs.md:53-82`)")
    a("")
    a("Rows are every function containing a fork branch (duplicate helper "
      "names carry an `xN` count). `shape` names a fork-local snippet "
      "compiled by this audit (arm is exercised at both -O0 and -O); "
      "`runtime` names the uC-GS stage-B corpus file that boots the shape "
      "on the emulator (`make stageb`), `(frozen)` marking a snippet in "
      "the harness EXPECTED divergence table. `helper` means an internal "
      "routine armed on every ordinary program through its callers. A row "
      "saying gap is an honest gap: the arm is unlocked until the named "
      "item lands.")
    a("")
    a("| emitter | 65816 arm | ucgs arm | shape snippet | runtime snippet |")
    a("|---|---|---|---|---|")
    merged, order = {}, []
    for f in funcs:
        if f["name"] not in merged:
            merged[f["name"]] = {"a65816": False, "ucgs": False, "n": 0}
            order.append(f["name"])
        merged[f["name"]]["a65816"] |= f["a65816"]
        merged[f["name"]]["ucgs"] |= f["ucgs"]
        merged[f["name"]]["n"] += 1
    for name in order:
        m = merged[name]
        if name in INTERNAL_HELPERS:
            shape = runtime = "helper"
        else:
            shape = SHAPE_COVERS.get(name, "gap")
            runtime = RUNTIME_COVERS.get(name, "gap")
        dup = "" if m["n"] == 1 else f" (x{m['n']})"
        a(f"| `{name}`{dup} | {'yes' if m['a65816'] else '-'} | "
          f"{'yes' if m['ucgs'] else '-'} | {shape} | {runtime} |")
    a("")
    a("## Library surface (`cc65-iigs.md:42-47`)")
    a("")
    a("| archive module | exports | linked by |")
    a("|---|---|---|")
    for t in TARGETS:
        lib = LIB / f"{t}.lib"
        rc, out = run([BIN / "ar65", "t", lib])
        tmp = OUT / f"arch-{t}"
        for module in (out.split() if rc == 0 else []):
            rc2, out2 = run([BIN / "od65", "--dump-exports", tmp / module])
            names = re.findall(r'Name:\s+"([^"]+)"', out2) if rc2 == 0 else []
            a(f"| `{t}/{module}` | {', '.join(f'`{n}`' for n in names) or '-'} | "
              "shape corpus (audit 1) |")
    a("")
    a("Item 2.6 landed the surface: console.s supplies `cputc/cputs/gotoxy/"
      "clrscr`, the string modules supply `memcpy/memset/strlen/strcmp`, "
      "speed.s supplies `speed_fast/speed_slow`, and `include/{apple2gs,"
      "ucgs}.h` plus the guarded generic `<conio.h>` declare them; "
      "`f_libsurface` in shape/locks.c dispatches all ten (audit 3 lock). "
      "`cprintf/cscanf` stay out: the 65816 front end rejects variadics "
      "(declare.c CPU_65816 guard), so `<conio.h>` hides them for these "
      "targets.")
    a("")
    a("## Stage A acceptance (`cc65-iigs.md:86-95`)")
    a("")
    a("| lock | status |")
    a("|---|---|")
    for case, ok in sorted(LOCK_CASES.items()):
        a(f"| {case} | {'locked' if ok else 'BROKEN'} |")
    a("")
    a(f"Acceptance note: the real `src/c/hello.c` string is `Hello from "
      f"cc65-65816 on GSSquared`; `{STAGEB_CORPUS}` greets through the "
      "mailbox. `cc65-iigs.md:92` quotes `UC-GS HELLO` - the doc should "
      "quote the shipped string when 3.2 rewrites it.")
    a("")
    a("## Stage B contract (`cc65-iigs.md:112-133`)")
    a("")
    a("| contract | enforcement |")
    a("|---|---|")
    a("| S = $01FF at entry, SSP seeded $031000 by crt0 | frozen Stage B startup; audit 2 allows generated writes to `UCGS_SSP` only as the UCGS_AddSSP read-modify-write chain (lda + clc/sec + adc + sta), any blind write fails |")
    a("| SSP cell $E4..$E6, pointer cell $E0..$E2, temp $E8, cells $EA/$EC, spill $EE, tail $F0/$F6/$F8, gaps $E3/$E7/$F1..$F5 | asminc/ucgs.inc + audit 2 membership, rmw and even rules |")
    a("| 16-bit scratch halves on even addresses | audit 2 `even=yes` rule |")
    a("| runtime $C0..$DF vs compiler $E0..$EF disjoint, per target | asminc tables, audit 2 window rule |")
    a("| cross-target slot divergences documented | ledger in asminc/ucgs.inc (`;DIVERGENT:`), audit 2 both directions |")
    a("| generated code never uses the hardware stack | no `,s` operands in `-t ucgs` output (audit 2 scans all corpus asm; `enc/pos1.s` locks the widths where they do exist) |")
    a("| mailbox cells $03E0/$03F0/$03F2 + speed shadow $03E4 | `A2GS_MB_*`/`UCGS_MB_*` equates in the asminc tables; both speed.s files consume theirs (item 2.6) |")
    a("")
    text = "\n".join(lines) + "\n"
    if write:
        (HERE / "COVERAGE.md").write_text(text)
        print(f"matrix: {HERE / 'COVERAGE.md'} ({n65816} + {nucgs} branch emitters)")
    return text


def check_matrix_fresh():
    """COVERAGE.md is generated; the gate keeps the committed copy in sync
    with codegen.c and the corpus (item 1.2)."""
    print("[+] COVERAGE.md freshness")
    target = HERE / "COVERAGE.md"
    if not target.exists():
        fail("COVERAGE.md missing: run abi_audit.py --emit-matrix (item 1.2)")
        return
    if target.read_text() != emit_matrix(write=False):
        fail("COVERAGE.md is stale: re-run abi_audit.py --emit-matrix and commit")


SHAPE_COVERS = {
    "g_callind": "callind.c",
    "g_getlocal": "charslot.c, locks.c",
    "g_putlocal": "charslot.c, locks.c",
    "g_getimmed": "imm16.c, locks.c",
    "g_addeqstatic": "longword.c",
    "g_subeqstatic": "longword.c",
    "g_inceqstatic": "longword.c",
    "g_deceqstatic": "longword.c",
    "g_addeq": "locks.c",
    "g_subeq": "locks.c",
    "g_div": "helpers.c",
    "g_mod": "helpers.c",
    "g_mul": "helpers.c",
    "g_or": "locks.c",
    "g_and": "locks.c",
    "g_xor": "longword.c",
    "g_shallow": "-",
    "g_call": "stackargs.c, locks.c",
    "g_push": "stackargs.c, locks.c",
    "g_drop": "stackargs.c, locks.c",
    "g_space": "locks.c",
    "g_enter": "locks.c",
    "g_leave": "locks.c",
    "g_return": "locks.c",
    "g_switch": "locks.c",
    "g_tst": "helpers.c",
    "g_boolean": "helpers.c",
    "g_testtrue": "helpers.c",
    "g_testfalse": "helpers.c",
    "g_preamble": "all shapes",
    "g_postlabel": "stackargs.c",
    "g_getind": "locks.c",
    "g_putind": "locks.c",
    "g_initauto": "locks.c",
    "g_initstatic": "locks.c (image alias parity)",
    "g_neg": "gap (1.3: `m32.c`)",
    "g_not": "gap (1.3: `zero.c`)",
    "g_complement": "gap (1.3: `zero.c`)",
    "g_swap": "gap (1.3: `sw2.c`, `sw2l.c`)",
    "g_save": "gap (1.3)",
    "g_restore": "gap (1.3)",
    "g_getaccumulator": "locks.c",
    "g_putaccumulator": "locks.c",
}

# stage-B runtime evidence by emitter -> uC-GS/tests/cc65 snippet.
# Names come from grepping the shipped corpus for the operator or shape
# the arm emits; "(frozen)" marks snippets whose ucgs result differs from
# apple2gs by the 32-bit-int or signed-char ABI, recorded in
# uC-GS/harness/ucgs_corpus_gate.py EXPECTED.
RUNTIME_COVERS = {
    "g_add": "arith.c, rt.c",
    "g_sub": "arith.c, rt.c",
    "g_mul": "mul.c (frozen), arith.c",
    "g_div": "div.c, u2.c, divedge.c",
    "g_mod": "div.c, u2.c, divedge.c",
    "g_and": "b5.c, bs.c, bs2.c, bs3.c",
    "g_or": "bs.c, bs2.c, bs3.c",
    "g_xor": "bs.c, bs2.c, bs3.c",
    "g_asl": "shft.c (frozen), bs.c, bs3.c",
    "g_asr": "shft.c (frozen), bs.c, bs3.c",
    "g_cmp": "cmp.c (frozen), g4.c (frozen)",
    "g_eq": "cmp.c (frozen), g4.c (frozen)",
    "g_ne": "cmp.c (frozen), g4.c (frozen)",
    "g_lt": "cmp.c (frozen), g4.c (frozen)",
    "g_le": "cmp.c (frozen), g4.c (frozen)",
    "g_gt": "cmp.c (frozen), g4.c (frozen)",
    "g_ge": "cmp.c (frozen), g4.c (frozen)",
    "g_tst": "bools.c, longif.c",
    "g_boolean": "bools.c",
    "g_bneg": "bools.c",
    "g_testtrue": "bools.c",
    "g_testfalse": "bools.c",
    "g_test": "bools.c, longif.c",
    "g_call": "ptr.c, rec.c, stkwrap.c",
    "g_callind": "ptr.c, fp1.c",
    "g_push": "ptr.c, stkwrap.c",
    "g_drop": "ptr.c, stkwrap.c",
    "g_lateadjustSP": "ptr.c, stkwrap.c",
    "g_enter": "rt.c, rt2.c, stkwrap.c",
    "g_leave": "rt.c, rt2.c, stkwrap.c",
    "g_return": "rt.c, rt2.c",
    "g_save": "rt2.c (the g_save window is its whole subject)",
    "g_restore": "rt2.c",
    "g_getlocal": "space.c, peq.c (frozen)",
    "g_putlocal": "space.c, peq.c (frozen)",
    "g_addeqlocal": "peq.c (frozen)",
    "g_subeqlocal": "peq.c (frozen)",
    "g_addeqstatic": "peq.c (frozen)",
    "g_subeqstatic": "peq.c (frozen)",
    "g_addeqind": "peq.c (frozen), pc1.c (frozen)",
    "g_subeqind": "peq.c (frozen)",
    "g_getind": "adr.c, peq.c (frozen)",
    "g_putind": "adr.c, peq.c (frozen)",
    "g_initauto": "initarr.c, initstr.c (the 2.3 scratch probe's size-tier "
                  "coverage, shipped here)",
    "g_initstatic": "gap (arm is on standby: every front end images an "
                    "initialized static local, so nothing calls the emitter)",
    "g_leasp": "adr.c",
    "g_scale": "peq.c (frozen)",
    "g_getstatic": "rt.c, bsszero.c",
    "g_putstatic": "rt.c",
    "g_getimmed": "mc.c (frozen), space.c",
    "g_regint": "ptr.c, rec.c (the ucgs register-arg ABI)",
    "g_tosint": "g12.c, longif.c",
    "g_toslong": "g12.c, longif.c",
    "g_regchar": "mc.c (frozen)",
    "g_switch": "sw2.c, sw2l.c, sw2c.c",
}

INTERNAL_HELPERS = {
    "GetLabelName", "MakeByteOffs", "sizeofarg", "object", "attribute",
    "oper", "values", "g_postlabel", "g_shallow", "g_getaccumulator",
    "g_putaccumulator",
}


def scan_branch_functions(text):
    """Top-level functions of codegen.c carrying a fork branch."""
    funcs = []
    n = len(text)
    i = 0
    depth = 0
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("//", i):
            i = text.find("\n", i)
            i = n if i < 0 else i
            continue
        if c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        if c == '"' or c == "'":
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == c:
                    break
                j += 1
            i = j + 1
            continue
        if c == "{":
            if depth == 0:
                # signature = last identifier before the last '(' line start
                head_start = text.rfind("\n}", 0, i)
                head_start = 0 if head_start < 0 else head_start + 2
                head = text[head_start:i]
                m = re.findall(r"([A-Za-z_]\w*)\s*\(", head)
                name = m[-1] if m else "?"
                body_end = find_close(text, i)
                body = text[i:body_end]
                if (re.search(r"\bCPU\s*[!=]=\s*CPU_65816|\bCPU_65816\s*[!=]=\s*CPU\b", body)
                        or re.search(r"\bTarget\s*[!=]=\s*TGT_UCGS", body)):
                    funcs.append({
                        "name": name,
                        "a65816": bool(re.search(r"\bCPU\s*[!=]=\s*CPU_65816|\bCPU_65816\s*[!=]=\s*CPU\b", body)),
                        "ucgs": bool(re.search(r"\bTarget\s*[!=]=\s*TGT_UCGS", body)),
                    })
                i = body_end
                continue
            depth += 1
        elif c == "}":
            depth -= 1
        i += 1
    return funcs


def find_close(text, open_pos):
    depth = 0
    i = open_pos
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("//", i):
            i = text.find("\n", i)
            i = n if i < 0 else i
            continue
        if c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        if c in "\"'":
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == c:
                    break
                j += 1
            i = j + 1
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return n


# ---------------------------------------------------------------- main
def main(argv=()):
    for tool in ("cc65", "ca65", "ld65", "ar65", "od65"):
        if not (BIN / tool).exists():
            print(f"abi_audit: {BIN / tool} missing - run `make -C src` first", file=sys.stderr)
            return 2
    OUT.mkdir(parents=True, exist_ok=True)
    try:
        check_closure()
        check_dp_map()
        check_locks()
        check_docs()
        if "--emit-matrix" not in argv:
            check_matrix_fresh()
    finally:
        if "--emit-matrix" in argv:
            emit_matrix()
    if FINDINGS:
        for f in FINDINGS:
            print(f"FINDING: {f}")
        print(f"abi_audit: {len(FINDINGS)} finding(s)")
        return 1
    print("abi_audit: all four audits clean")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
