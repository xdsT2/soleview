"""Prune unused ICU 78 data in a Windows staging directory, never in the SDK.

Keep converters, calendar/time-zone data, collation, Unicode properties and all
locale roots. Refuse a different dependency graph or a failed comparison.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

DLL = "libicudt78.dll"
DAT = "icudt78l.dat"
# These resources serve ICU APIs not imported by this Qt build. No language filter.
UNUSED = {"brkitr", "curr", "lang", "rbnf", "region", "translit", "unit"}
ALLOWED = re.compile(
    r"(?:ucal_\w+|ucol_\w+|ucnv_\w+|uenum_\w+|u_strTo(?:Lower|Upper)"
    r"|UCNV_(?:FROM|TO)_U_CALLBACK_SUBSTITUTE)_78"
)


def check(ok, why):
    if not ok:
        raise ValueError(why)


def run(*cmd, cwd=None, env=None):
    result = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, timeout=90)
    if result.returncode:
        detail = result.stderr.decode(errors="replace")[-450:]
        raise ValueError(f"{Path(cmd[0]).name} exited {result.returncode}: {detail}")
    return result.stdout


def check_imports(stage):
    # Only QtCore may call ICU. Fail closed if a future plugin adds more consumers.
    clients = set()
    for file in stage.rglob("*"):
        if file.suffix.lower() not in (".exe", ".dll") or not file.is_file():
            continue
        if file.name.lower() in (DLL, "libicuuc78.dll", "libicuin78.dll"):
            continue
        if b"libicu" not in file.read_bytes().lower():
            continue
        text = run("objdump", "-p", file).decode(errors="replace").replace("\r\n", "\n")
        for group in text.split("DLL Name: ")[1:]:
            lines = group.strip().splitlines()
            library = lines[0].lower()
            if not library.startswith("libicu"):
                continue
            check(file.name == "Qt6Core.dll" and library in {"libicuuc78.dll", "libicuin78.dll"},
                  f"unexpected ICU user {file.name} -> {library}")
            clients.add(library)
            block = group.split("\n\n", 1)[0].strip().splitlines()
            check(len(block) > 2 and "Member-Name" in block[1], "unknown import table")
            for line in block[2:]:
                symbol = line.split()[-1]
                check(ALLOWED.fullmatch(symbol), f"unexpected ICU symbol {symbol}")
    check(len(clients) == 2, "unexpected Qt ICU imports")


def probe(stage, work, new):
    # Use the same Qt DLLs for both runs. The loader must pick the data DLL next
    # to the probe, verified in C++ even if the SDK also appears in PATH.
    src = Path(__file__).resolve().parents[1] / "tests/packaging/icu_probe.cpp"
    flags = run("pkg-config", "--cflags", "--libs", "Qt6Core").decode().split()
    run("g++", "-std=c++17", "-s", src, "-o", "check.exe", *flags, cwd=work)
    shutil.copyfile(stage / DLL, work / DLL)
    shutil.copyfile(work / "check.exe", new / "check.exe")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([str(stage), str(Path(os.environ["SystemRoot"]) / "System32")])
    reference = run(work / "check.exe", DLL, cwd=work, env=env)
    candidate = run(new / "check.exe", DLL, cwd=new, env=env)
    check(reference and candidate == reference, "Qt behavior changed")
    return len(reference.splitlines())


def compact(stage):
    original = stage / DLL
    check(stage.name.startswith("soleview-") and stage.name.endswith("-win64")
          and (stage / "soleview.exe").is_file(), "expected a SoleView win64 staging directory")
    check(original.is_file() and not original.is_symlink(), "ICU 78 data DLL unavailable")
    tool = shutil.which("icupkg")
    check(tool, "missing icupkg")
    sdk = Path(tool).resolve().parents[1]
    check(not original.samefile(sdk / "bin" / DLL), "refusing to change the SDK")
    licenses = list((sdk / "share/icu").glob("78.*/LICENSE"))
    check(len(licenses) == 1, "missing or ambiguous ICU license")
    check_imports(stage)
    with tempfile.TemporaryDirectory(prefix="icu-", dir=stage.parent) as temp:
        work = Path(temp)
        new = work / "filtered"
        new.mkdir()
        run("objcopy", "-O", "binary", "-j", ".rodata", original, DAT, cwd=work)
        with (work / DAT).open("rb") as data:
            check(data.read(16)[12:] == b"CmnD", "unexpected ICU package format")
        items = set(run("icupkg", "-l", DAT, cwd=work).decode("ascii").splitlines())
        remove = {s for s in items if s.split("/", 1)[0] in UNUSED}
        check(remove and items - remove, "no applicable ICU data")
        (work / "remove.txt").write_text("\n".join(sorted(remove)) + "\n", encoding="ascii")
        # Keep the name (and hence the TOC prefix) and enforce ICU dependency checks.
        run("icupkg", "-r", "remove.txt", "-w", DAT, new / DAT, cwd=work)
        retained = set(run("icupkg", "-l", DAT, cwd=new).decode("ascii").splitlines())
        check(retained == items - remove, "unexpected ICU resource list")

        # MSYS2 MinGW data-only DLL: one aligned read-only export, no entry point.
        (new / "data.s").write_text('.section .rdata,"dr"\n.balign 16\n.globl icudt78_dat\n'
                                    'icudt78_dat:\n.incbin "icudt78l.dat"\n', encoding="ascii")
        (new / "data.def").write_text("LIBRARY libicudt78.dll\nEXPORTS\n icudt78_dat DATA\n",
                                      encoding="ascii")
        run("gcc", "-shared", "-nostdlib", "-s", "-Wl,--no-insert-timestamp,--entry,0",
            "-o", DLL, "data.s", "data.def", cwd=new)
        before, after = original.stat().st_size, (new / DLL).stat().st_size
        check(after < before, "no size saving")
        checks = probe(stage, work, new)
        shutil.copyfile(licenses[0], stage / "LICENSE-ICU.txt")
        os.replace(new / DLL, original)
        print(f"ICU data: {before} -> {after} bytes, {len(retained)} resources, {checks} Qt checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path)
    parser.add_argument("--required", action="store_true")
    options = parser.parse_args()
    try:
        compact(options.stage.resolve(strict=True))
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        print(f"ICU data compaction skipped: {exc}", file=sys.stderr)
        sys.exit(1 if options.required else 0)
