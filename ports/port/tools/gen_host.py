"""Write the C a host build needs for what the game's objects (the first OBJDIR) use and no object defines.

usage: gen_host.py DECOMP NM OBJCOPY OUTDIR OBJDIR... [--program=arcade|test|dc] [--prefix=NAME] [--underscore]
                   [--ram-base=ADDRESS | --ram-symbol=NAME] [--pointers=FILE] [--sources=FILE] [--places=FILE]

An OBJDIR may be @FILE, a list of objects one to a line: the build's own list, which leaves out the objects
of modules the decomp no longer has.

- the program's data, or a fixed RAM buffer: its address (host_defsyms.rsp). The program image is loaded
  there, and its words that point at the C's routines or data are relocated (--pointers, else the decomp's
  pointers.tsv or build/pointers.tsv);
- a name the decomp gives a routine or data that the C defines under another name: an alias of it
  (host_alias.rsp, for the relocatable's link);
- a routine: a stub that says once that it was called. A stub whose value the game uses stops the build unless
  port/data/stub_values.tsv says why its 0 is right (the C read for that: --sources, a list of files, else src/*.c).
The Dreamcast's addresses are masked to the RAM's. With --ram-base (the host's place of the RAM, by default
0x0C000000) every address in the RAM moves with it, and so does every address word in the data that the pointers
list and that stays a RAM address.
A word of the image's data may point at a static of the C (a routine of a character's table, say): the static
is found by its row in symbols.txt, or, for a routine with none, by its place among the module's routines
between two that have one (the C's routines are in the ROM's order), and is made global under a name of its
own in a copy of its object (OUTDIR/obj), so that the word can be moved to it. game_objects.rsp lists the
game's objects, copies or not. With --prefix the program's kept names take the prefix (host_rename.txt).
The C's data named in --places (a name, and its address where no row gives one) is listed by its address in the
program (host_place), a static made global as above.
No game data is written.
"""
import bisect
import re
import subprocess
import sys
from pathlib import Path


class Program:
    """a program's files in the decomp, and its ranges: its code (P and PSG), its initialised data (C, CSG, D and
    DSG), and the span of its data, from the RAM's start (the Dreamcast's: the program's) to the end of the
    stack or of the uninitialised data"""
    def __init__(self, name, symbols, pointers, sub, functions, code, data, start, end):
        self.name, self.symbols, self.pointers, self.sub, self.functions = name, symbols, pointers, sub, functions
        self.code, self.data, self.start, self.end = code, data, start, end


PROGRAMS = {
    "arcade": Program("arcade", "symbols.txt", "pointers.tsv", "cvs2.sub", "functions.tsv",
                      [(0x0C021000, 0x0C168720)], [(0x0C168720, 0x0C1AC5AC)], 0x0C000000, 0x0C47C000),
    # the US disc's (GDL-0008): its Capcom code 0xC60 longer, its data and B further on (B to 0C2B6108)
    "us": Program("us", "symbols_us.txt", "pointers_us.tsv", "cvs2us.sub", "functions_us.tsv",
                  [(0x0C021000, 0x0C169380)], [(0x0C169380, 0x0C1AD2CC)], 0x0C000000, 0x0C47C000),
    "test": Program("test", "symbols_test.txt", "pointers_test.tsv", "cvs2test.sub", "functions_test.tsv",
                    [(0x0C020000, 0x0C04D760)], [(0x0C04D760, 0x0C056550)], 0x0C000000, 0x0C800000),
    # strt1's head, P, C and D, PSG, CSG and DSG; up to BSG's end
    "dc": Program("Dreamcast", "symbols_dc.txt", "pointers_dc.tsv", "cvs2dc.sub", "functions_dc.tsv",
                  [(0x8C010080, 0x8C192DA0), (0x8C1F3300, 0x8C24FCB8)],
                  [(0x8C010000, 0x8C010080), (0x8C192DA0, 0x8C1F3300), (0x8C24FCB8, 0x8C256D40)],
                  0x8C010000, 0x8C402BB8),
}
CODE, DATA = PROGRAMS["arcade"].code, PROGRAMS["arcade"].data
START, END = PROGRAMS["arcade"].start, PROGRAMS["arcade"].end
RAM_MASK = 0x1FFFFFFF      # any of the SH-4's mirrors of main RAM
SH4_RAM = 0x0C000000
# the host's C library has these
LIBC = {"memset", "memcpy", "memmove", "memcmp", "strcpy", "strncpy", "strlen", "strcmp", "strncmp", "strcat",
        "sprintf", "vsprintf", "printf", "sqrtf", "sinf", "cosf", "fabsf", "sqrt", "sin", "cos", "atan2f",
        "rand", "srand", "abs", "atoi", "strchr", "memchr", "floorf", "powf", "strcspn", "strstr"}


def is_code(a):
    return any(lo <= a < hi for lo, hi in CODE)


def is_data(a):
    return any(lo <= a < hi for lo, hi in DATA)


def read_symbols(path):
    """({name: address}, {address: [names]}, every address a symbol starts at, statics too,
    {(module, name): address} of the statics)."""
    out, names, starts, statics = {}, {}, set(), {}
    for line in open(path):
        p = line.split()
        if len(p) >= 2 and re.fullmatch(r"[0-9A-Fa-f]{8}", p[0]):
            a = int(p[0], 16)
            starts.add(a)
            if len(p) == 2:  # a third column names the module of a static
                out.setdefault(p[1], a)
                names.setdefault(a, []).append(p[1])
            else:
                statics.setdefault((p[2], p[1]), a)
    return out, names, starts, statics


def read_defines(path):
    """{name: address} of the link's define _name(ADDRESS)."""
    return {m[1]: int(m[2], 16) for m in re.finditer(r"^define _(\w+)\(([0-9A-Fa-f]+)\)", open(path).read(), re.M)}


def built(decomp, name):
    """the decomp's build/NAME, or the NAME an exported tree has at its root"""
    return decomp / "build" / name if (decomp / "build" / name).is_file() else decomp / name


def read_routines(path):
    """the routine finder's starts (functions.tsv: the decompilation's build folder's, or the public tree's)"""
    return sorted(int(line.split()[0], 16) for line in open(path) if line.strip() and not line.startswith("#"))


def read_renamed(path):
    """{name: address} of the unk_, func_ and loc_ names tools/rename.py renamed (tools/renames.txt) that no
    row of the symbols gives: their old names held the address"""
    out = {}
    if not path.is_file():
        return out
    for line in open(path):
        p = line.split("#")[0].split()
        if len(p) == 3 and p[0] == "name":
            m = re.fullmatch(r"(?:unk|func|loc)_([0-9A-F]{8})", p[1])
            a = int(m[1], 16) if m else out.get(p[1])
            if a is not None:
                out[p[2]] = a
    return out


def address_of(name, syms):
    if name in syms:
        return syms[name]
    m = re.fullmatch(r"(?:unk|func|loc)_([0-9A-F]{8})", name)
    return int(m[1], 16) if m else None


def module_of(obj):
    return Path(obj).name.split(".")[0]


def objects_in(dirs):
    objs = []
    for d in dirs:
        if d.startswith("@"):
            objs += [Path(line.strip()) for line in open(d[1:]) if line.strip()]
        else:
            objs += [p for p in Path(d).rglob("*") if p.suffix in (".o", ".obj")]
    # by file name, then path: the link's order (game_objects.rsp) the same wherever the trees are
    return sorted((p.as_posix() for p in objs), key=lambda p: (Path(p).name, p))


def run_nm(nm, objs, out, tag, *flags):
    """nm, the objects in a response file: their paths can pass a command line's length"""
    rsp = out / f"nm_{tag}.rsp"
    rsp.write_text("".join('"%s"\n' % o.replace("\\", "\\\\").replace('"', '\\"') for o in objs), newline="\n")
    return subprocess.run([nm, *flags, "@" + str(rsp)], capture_output=True, text=True, check=True).stdout.splitlines()


def read_nm(lines, underscore):
    """({defined name: kind}, undefined names), without the i686 leading underscore."""
    defined, undefined = {}, set()
    for line in lines:
        p = line.split()
        if len(p) < 2:
            continue
        kind, name = p[-2], p[-1]
        if underscore and name.startswith("_"):
            name = name[1:]
        if kind == "U":
            undefined.add(name)
        elif kind.isupper():  # not a static
            defined.setdefault(name, kind)
    return defined, undefined - set(defined)


def read_locals(lines, underscore):
    """{object: [(kind, name)]} in the order of their addresses, statics too"""
    res, cur = {}, None
    for line in lines:
        if line.endswith(":") and not line.startswith(" "):
            cur = line[:-1]
            res[cur] = []
            continue
        p = line.split()
        if cur is None or len(p) != 3 or p[2].startswith(".") or "$" in p[2]:
            continue
        name = p[2][1:] if underscore and p[2].startswith("_") else p[2]
        res[cur].append((p[1], name))
    return res


def place_statics(objs, glob_syms, statics, known, routines):
    """{program address: (object, local name)} for the C's statics, and {program address: name} for its global
    routines with no row: by their rows, and a routine with no row by its place between two routines that have
    one, when the routine finder sees as many starts there"""
    by_addr = {a: set() for a in known}
    for n, a in glob_syms.items():
        by_addr[a].add(n)
    for (m, n), a in statics.items():
        by_addr[a].add(n)
    kaddrs = sorted(by_addr)
    starts = sorted(set(routines) | set(kaddrs))
    placed, glob_placed, lost = {}, {}, 0
    for obj, syms in objs.items():
        mod = module_of(obj)
        fs = []
        for kind, n in syms:
            if kind in "tT":
                a = glob_syms.get(n) if kind == "T" else statics.get((mod, n), glob_syms.get(n))
                fs.append([kind, n, a])
            elif kind in "dbr" and (mod, n) in statics:
                placed[statics[(mod, n)]] = (obj, n)
        for kind, n, a in fs:
            if kind == "t" and a is not None:
                placed[a] = (obj, n)
        idx = [i for i, f in enumerate(fs) if f[2] is not None]
        if not idx:
            continue
        # the module ends where the next routine or name of another module starts
        names = {f[1] for f in fs}
        k = bisect.bisect_right(kaddrs, fs[idx[-1]][2])
        while k < len(kaddrs) and by_addr[kaddrs[k]] & names:
            k += 1
        fs.append(["T", None, kaddrs[k] if k < len(kaddrs) else max(hi for _, hi in CODE)])
        idx.append(len(fs) - 1)
        for i, j in zip(idx, idx[1:]):
            if j - i == 1:
                continue
            lo, hi = fs[i][2], fs[j][2]
            between = starts[bisect.bisect_right(starts, lo):bisect.bisect_left(starts, hi)]
            if len(between) != j - i - 1:
                lost += j - i - 1
                continue
            for f, a in zip(fs[i + 1:j], between):
                if f[0] == "t":
                    placed[a] = (obj, f[1])
                else:
                    glob_placed[a] = f[1]
    return placed, glob_placed, lost


def values_used(srcs):
    """{routine: its first use} for the routines whose value some caller takes: assigns, tests, returns or
    passes on."""
    pat = re.compile(r"(?:[=(!,?:]|&&|\|\||\breturn)\s*(\w+)\s*\(")
    used = {}
    for src in srcs:
        for i, line in enumerate(open(src, errors="replace"), 1):
            for n in pat.findall(line):
                used.setdefault(n, "%s:%d" % (Path(src).name, i))
    return used


def value_stubs(srcs, funcs):
    """The stubs whose value the program's C uses that port/data/stub_values.tsv does not account for."""
    known = {l.split("\t")[0] for l in open(Path(__file__).resolve().parent.parent / "data" / "stub_values.tsv")
             if l.strip()}
    used = values_used(srcs)
    return [(n, used[n]) for n in funcs if n in used and n not in known]


def main():
    global CODE, DATA, START, END
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    decomp, nm, objcopy, out, dirs = Path(args[0]), args[1], args[2], Path(args[3]), args[4:]
    opts = dict(a[2:].split("=", 1) for a in sys.argv[1:] if a.startswith("--") and "=" in a)
    prog = PROGRAMS[opts.get("program", "arcade")]
    CODE, DATA, START, END = prog.code, prog.data, prog.start, prog.end
    # --ram-symbol=NAME: the RAM is the host's array NAME, wherever its loader puts it (the Vita), so every address
    # in it is written as NAME plus its offset, never as a number
    ram_symbol = opts.get("ram-symbol")
    if ram_symbol:
        shift = -SH4_RAM    # ram() gives the offset into the RAM, and every RAM word is moved
    else:
        shift = int(opts.get("ram-base", hex(SH4_RAM)), 0) - SH4_RAM

    def ram(a):
        """where the host has the RAM address a (with --ram-symbol, its offset in the RAM)"""
        return (a & RAM_MASK) + shift

    def ram_c(x):
        """ram()'s value as a C pointer expression"""
        if ram_symbol:
            return f"( {ram_symbol} + {x:#x} )" if x >= 0 else f"( {ram_symbol} - {-x:#x} )"
        return f"(char *){x:#010x}"

    def ram_ld(x):
        """ram()'s value as the linker's expression"""
        if ram_symbol:
            return f"{pre}{ram_symbol}+{x:#x}" if x >= 0 else f"{pre}{ram_symbol}-{-x:#x}"
        return f"{x:#x}"
    underscore = "--underscore" in sys.argv
    pre = "_" if underscore else ""
    out.mkdir(parents=True, exist_ok=True)
    syms, names, starts, static_rows = read_symbols(decomp / prog.symbols)
    renamed = {n: a for n, a in read_renamed(decomp / "tools" / "renames.txt").items()
               if START <= a < END and n not in syms}
    defines = read_defines(decomp / prog.sub)
    game_objs = objects_in(dirs[:1])
    defined, missing = read_nm(run_nm(nm, objects_in(dirs), out, "all"), underscore)
    game_lines = run_nm(nm, game_objs, out, "game", "-n")
    _, game_missing = read_nm(game_lines, underscore)
    missing &= game_missing
    static_at, glob_at, lost = place_statics(read_locals(game_lines, underscore), syms, static_rows, starts,
                                    read_routines(built(decomp, prog.functions)))

    # the host's symbols, by the program's address
    data, funcs, fixed, alias = {}, [], {}, {}
    for n in sorted(missing):
        a = defines.get(n, address_of(n, syms) if n not in renamed else renamed[n])
        if n.startswith("host_") or n.startswith("__") or n in LIBC:   # __: the compiler's helpers
            continue
        other = [m for m in names.get(a, []) if m != n and m in defined] if a is not None else []
        if other:
            alias[n] = other[0]
        elif a is None or n.startswith("func_") or is_code(a) and not n.startswith("unk_"):  # unk_ is data
            funcs.append(n)
        elif not START <= a < END:
            fixed[n] = a
        else:
            data[n] = a

    # the words of the program's data that point at what the host defines; those into data left in place stay
    owners = sorted((a, n) for n, a in syms.items())
    owners += [(a, None) for a in starts if a not in syms.values()]   # statics
    owners += [(a, None) for a in static_at if a not in starts]       # statics placed among their module's
    owners += [(a, n) for n, a in data.items() if n not in syms]      # data left in place, by its unk_ name
    owners += [(a, n) for a, n in glob_at.items() if a not in starts]  # routines placed among their module's
    owners.sort(key=lambda x: (x[0], x[1] is None))
    okeys = [a for a, _ in owners]

    def target(v):
        """(host symbol, offset) for the program's address v, ("static", (object, name) or None, offset), or
        None when it stays."""
        if not (is_code(v) or is_data(v)):
            return None
        i = bisect.bisect_right(okeys, v) - 1
        if i < 0:
            return None
        a, n = owners[i]
        if is_code(v) and v != a:
            return "static", None, 0       # a routine nothing places: never the inside of another
        if n is not None:
            n = alias.get(n, n)
            if n in defined or n in funcs:
                return n, v - a
            for m in names.get(a, []):     # another name for the same place, which the C defines
                if m in defined:
                    return m, v - a
        if a in static_at:
            return "static", static_at[a], v - a
        if is_code(v):
            return "static", None, 0
        return None

    def c_owns(at):
        """the word lies in data the C defines: the image's copy of it is never read"""
        i = bisect.bisect_right(okeys, at) - 1
        if i < 0:
            return False
        a, n = owners[i]
        return n in defined or any(m in defined for m in names.get(a, [])) or a in static_at

    relocs, extern, statics, made, unplaced, masked = [], set(), 0, {}, [], 0
    pointers = Path(opts["pointers"]) if "pointers" in opts else decomp / prog.pointers
    for line in open(pointers if pointers.is_file() else decomp / "build" / prog.pointers):
        p = line.split()
        if len(p) != 2:
            continue
        at, v = int(p[0], 16), int(p[1], 16)
        if not is_data(at) or c_owns(at):
            continue
        t = target(v & RAM_MASK | START & ~RAM_MASK)   # in the region the program's own addresses have
        if t is not None and t[0] == "static" and t[1] is not None:
            obj, local = t[1]
            g = made.setdefault((obj, local), f"port_static_{module_of(obj)}_{local}".replace(".", "_"))
            t = (g, t[2])
        if t is None or t[0] == "static":
            if t is not None:
                statics += 1
                unplaced.append(f"{at:08X} {v:08X}\n")
            # the word stays, masked to the RAM's address all the same, and moved with it
            if v & RAM_MASK != v or shift:
                relocs.append((ram(at), None, ram(v)))
                masked += 1
            continue
        relocs.append((ram(at), t[0], t[1]))
        extern.add(t[0])

    # --places: the C's data the host finds by its address in the program (port/dc/dc_eng.c's), by the name its
    # row gives or the address the list gives, global or static (made global as above)
    places = []
    if "places" in opts:
        local = read_locals(game_lines, underscore)
        for line in open(opts["places"]):
            p = line.split("#")[0].split()
            if not p:
                continue
            n = p[0]
            a = int(p[1], 16) if len(p) > 1 else syms.get(n, next((a for (_, s), a in static_rows.items() if s == n), None))
            if a is None:
                sys.exit(f"gen_host: {n} in {opts['places']} has no address")
            if n in defined:
                g = n
            else:
                objs = [o for o, ls in local.items() if any(k in "dbr" and s == n for k, s in ls)]
                if len(objs) != 1:
                    sys.exit(f"gen_host: {n} in {opts['places']} is in {len(objs)} objects")
                g = made.setdefault((objs[0], n), f"port_static_{module_of(objs[0])}_{n}".replace(".", "_"))
            places.append((a, g))
            extern.add(g)

    # the statics the data points at, made global in copies of their objects
    (out / "obj").mkdir(exist_ok=True)
    by_obj = {}
    for (obj, local), g in made.items():
        by_obj.setdefault(obj, []).append((local, g))
    objects = []
    for obj in game_objs:
        if obj not in by_obj:
            objects.append(obj)
            continue
        copy = out / "obj" / Path(obj).name
        ren = out / "obj" / (Path(obj).name + ".ren")
        ren.write_text("".join(f"{pre}{l} {pre}{g}\n" for l, g in by_obj[obj]), newline="\n")
        cmd = [objcopy, f"--redefine-syms={ren}"] + [f"--globalize-symbol={pre}{g}" for _, g in by_obj[obj]]
        subprocess.run(cmd + [obj, str(copy)], check=True)
        objects.append(copy.as_posix())
    (out / "host_unplaced.txt").write_text("".join(unplaced), newline="\n")
    (out / "game_objects.rsp").write_text("".join('"%s"\n' % o for o in objects), newline="\n")

    c = [f"/* generated by port/tools/gen_host.py: the address words in the {prog.name} program's data that point at",
         "   what the host defines itself */", '#include "naomi_host.h"', ""]
    for n in sorted(extern):
        c.append(f"extern char {n}[];")
    if ram_symbol and ram_symbol not in extern:
        c.append(f"extern char {ram_symbol}[];")
    c += ["", "const HOST_RELOC host_reloc[] = {"]
    for at, t, toff in sorted(relocs, key=lambda r: r[0]):
        if t is None:
            c.append(f"    {{ {ram_c(at)}, {ram_c(toff)} }},")
        else:
            c.append(f"    {{ {ram_c(at)}, {t} + {toff:#x} }},")
    c += ["    { 0, 0 }", "};", "", "const HOST_PLACE host_place[] = {"]
    for a, g in sorted(places):
        c.append(f"    {{ {a:#010x}u, {g} }},")
    c += ["    { 0, 0 }", "};", ""]
    (out / "host_data.c").write_text("\n".join(c), newline="\n")

    if "sources" in opts:
        srcs = [l.strip() for l in open(opts["sources"]) if l.strip()]
    else:
        srcs = sorted((decomp / "src").glob("*.c"))
    unchecked = value_stubs(srcs, funcs)
    if unchecked:
        sys.exit("gen_host: the game uses the value of these stubs, which return 0; implement them, or say in "
                 "port/data/stub_values.tsv why 0 is right:\n" + "\n".join("  %s  (%s)" % u for u in unchecked))

    s = ["/* generated by port/tools/gen_host.py: library routines the port does not implement yet */",
         '#include "naomi_host.h"', ""]
    for n in funcs:
        s.append(f"int {n}( void ) {{ host_stub( \"{n}\" ) ; return 0 ; }}")
    (out / "host_stubs.c").write_text("\n".join(s) + "\n", newline="\n")

    (out / "host_alias.rsp").write_text("".join(f"-Wl,--defsym,{pre}{n}={pre}{m}\n" for n, m in sorted(alias.items())),
                                        newline="\n")

    prefix = opts["prefix"] + "." if "prefix" in opts else ""
    places = sorted({**data, **fixed}.items())
    if ram_symbol:
        # a --defsym is an absolute symbol, whose relocations vita-elf-create drops: the names are put in the RAM's own
        # output section instead (port/vita/ram.ld INCLUDEs host_ram.ld), so they are relative to it
        d = []
        (out / "host_ram.ld").write_text("".join(f'    "{pre}{prefix}{n}" = {ram_ld(ram(a))} ;\n' for n, a in places),
                                         newline="\n")
    else:
        d = [f"-Wl,--defsym,{pre}{prefix}{n}={ram_ld(ram(a))}" for n, a in places]
    (out / "host_defsyms.rsp").write_text("\n".join(d) + "\n", newline="\n")
    (out / "host_rename.txt").write_text("".join(f"{pre}{n} {pre}{prefix}{n}\n" for n, _ in places), newline="\n")
    (out / "host_stubs.txt").write_text("".join(f"{n}\n" for n in funcs), newline="\n")
    print(f"gen_host: {len(data)} data symbols in place, {len(relocs)} relocations ({len(made)} statics made "
          f"global, {statics} words to statics left, {lost} routines not placed), {len(fixed)} fixed buffers, "
          f"{len(alias)} aliases, {len(funcs)} stubbed routines"
          + (f", {masked} words {'moved' if shift else 'masked'} to the RAM" if masked else ""))


if __name__ == "__main__":
    main()
