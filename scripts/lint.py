#!/usr/bin/env python3
"""Run clang-format and clang-tidy over the IdaRtti sources.

lint.py                 format files, then run clang-tidy
lint.py --check         change nothing, fail if anything is wrong
lint.py --fix           also apply clang-tidy fixes
lint.py -p build/linux  pick the folder holding compile_commands.json
"""
import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

SOURCE_EXTS = {".c", ".cc", ".cpp", ".cxx"}
HEADER_EXTS = {".h", ".hh", ".hpp", ".hxx", ".inl"}


def log(message: str) -> None:
    print(message, file=sys.stderr, flush=True)


def find_root() -> Path:
    for folder in Path(__file__).resolve().parents:
        if (folder / ".clang-tidy").is_file():
            return folder
    sys.exit("No .clang-tidy found above this script")


def find_build(root: Path, chosen: str | None) -> Path:
    if chosen:
        build = Path(chosen).resolve()
    else:
        found = sorted((path
                        for folder in root.glob("build*")
                        for path in folder.rglob("compile_commands.json")),
                       key=lambda p: p.stat().st_mtime)
        build = found[-1].parent if found else root / "build"
    if not (build / "compile_commands.json").is_file():
        sys.exit("No compile_commands.json. Configure CMake with "
                 "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON first.")
    return build


def without_pch(arguments: list[str]) -> list[str]:
    kept = []
    index = 0
    while index < len(arguments):
        if arguments[index:index + 2] == ["-Xclang", "-include-pch"]:
            index += 4
            continue
        kept.append(arguments[index])
        index += 1
    return kept


def write_database(entries: list[dict], folder: Path) -> None:
    for entry in entries:
        arguments = entry.pop("arguments", None) or shlex.split(entry.pop("command"))
        entry["arguments"] = without_pch(arguments)
    (folder / "compile_commands.json").write_text(json.dumps(entries))


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run clang-format and clang-tidy")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="change nothing")
    mode.add_argument("--fix", action="store_true",
                      help="apply clang-tidy fixes")
    parser.add_argument("-p", "--build", help="build folder")
    args = parser.parse_args()

    for tool in ("clang-format", "clang-tidy"):
        if not shutil.which(tool):
            sys.exit(f"{tool} is not on PATH")

    started = time.monotonic()
    mode_name = "check" if args.check else "fix" if args.fix else "format"
    root = find_root()
    log(f"lint: mode={mode_name}, root={root}")

    files = sorted(
        path
        for path in (root / "IdaRtti").rglob("*")
        if path.suffix.lower() in SOURCE_EXTS | HEADER_EXTS
    )
    if not files:
        sys.exit("No source files found")

    log(f"found {len(files)} files under IdaRtti")

    build = find_build(root, args.build)
    log(f"using compile database {build / 'compile_commands.json'}")

    entries = json.loads((build / "compile_commands.json").read_text())
    compiled = {Path(e["directory"], e["file"]).resolve() for e in entries}
    sources = [f for f in files if f.suffix.lower() in SOURCE_EXTS]
    for skipped in (f for f in sources if f not in compiled):
        log(f"skipping {skipped.relative_to(root)}: not in the build")
    sources = [f for f in sources if f in compiled]

    database = tempfile.TemporaryDirectory(prefix="ida-rtti-lint-")
    write_database(entries, Path(database.name))
    log(f"wrote PCH-free compile database to {database.name}")

    def tidy(path: Path) -> tuple[Path, subprocess.CompletedProcess, float]:
        tidy_started = time.monotonic()
        command = ["clang-tidy", "--experimental-custom-checks",
                   "-p", database.name, "--quiet"]
        if args.check:
            command.append("--warnings-as-errors=*")
        if args.fix:
            command.append("--fix")
        command.append(str(path))
        result = subprocess.run(command, cwd=root, capture_output=True, text=True)
        return path, result, time.monotonic() - tidy_started

    def run_format() -> int:
        format_started = time.monotonic()
        action = "checking" if args.check else "formatting"
        log(f"clang-format: {action} {len(files)} files")

        before = {f: f.read_bytes() for f in files}
        command = ["clang-format", "--style=file"]
        command += ["--dry-run", "--Werror"] if args.check else ["-i"]
        returncode = subprocess.run(command + [str(f) for f in files],
                                    cwd=root).returncode

        changed = [f for f in files if f.read_bytes() != before[f]]
        for path in changed:
            log(f"clang-format: reformatted {path.relative_to(root)}")
        status = "ok" if returncode == 0 else f"failed ({returncode})"
        log(f"clang-format: {status}, {len(changed)} files changed, "
            f"{time.monotonic() - format_started:.1f}s")
        return returncode

    failed = False if args.fix else run_format() != 0

    jobs = 1 if args.fix else os.cpu_count() or 1
    log(f"clang-tidy: {len(sources)} sources on {jobs} jobs")

    tidy_started = time.monotonic()
    flagged = []
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        pending = [pool.submit(tidy, source) for source in sources]
        for done, future in enumerate(as_completed(pending), 1):
            path, result, seconds = future.result()
            status = "ok" if result.returncode == 0 else "FAILED"
            log(f"[{done}/{len(sources)}] {path.relative_to(root)} "
                f"{status} ({seconds:.1f}s)")
            print(result.stdout, end="", flush=True)
            if result.returncode != 0:
                print(result.stderr, end="", file=sys.stderr, flush=True)
                flagged.append(path)
                failed = True

    log(f"clang-tidy: {len(sources) - len(flagged)}/{len(sources)} passed, "
        f"{time.monotonic() - tidy_started:.1f}s")
    for path in flagged:
        log(f"clang-tidy: failed {path.relative_to(root)}")

    if args.fix:
        failed = run_format() != 0 or failed

    log(f"lint: {'FAILED' if failed else 'passed'} in "
        f"{time.monotonic() - started:.1f}s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
