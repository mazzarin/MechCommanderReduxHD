"""Port-only (the personal build): runs clang-tidy on MCCore with src/lib/MCCore/.clang-tidy and reports the findings
in Redux HD's own files, those upstream's main doesn't have. Upstream's files are left to upstream: their findings are
counted, not reported, unless --upstream. A file that doesn't parse is reported wherever its error is: it went
unchecked.

Usage:
    python scripts/ci/tidy.py -p <build dir>              # the .cpp files changed against --base (and the .cpp beside
                                                          # each changed header); exit 1 on a finding
    python scripts/ci/tidy.py -p <build dir> --all        # every MCCore .cpp in the compile database
    python scripts/ci/tidy.py -p <build dir> main/MCUpdater.cpp update/   # only these (relative to src/lib/MCCore, or
                                                                          # the repo)
    python scripts/ci/tidy.py -p <build dir> --all --export-fixes <dir>   # clang-tidy's fixes, one YAML per file

Not run by CI (the fork's macOS runners seldom start): run it before a landing. <build dir> holds
compile_commands.json: `cmake -S src/mac -B <dir> -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON` (configuring is enough; nothing need be built). Uses the clang-tidy named by
$CLANG_TIDY, or Homebrew's LLVM, or the one on PATH. On macOS it passes the SDK's sysroot, which Homebrew's clang
doesn't find itself.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CORE = os.path.join(REPO, "src", "lib", "MCCore")
CONFIG = os.path.join(CORE, ".clang-tidy")
# MCCore's precompiled header, which every MCCore file is built with (CMake's target_precompile_headers, MSBuild's
# /Yu): given as a forced include, since the compile database is made without precompiled headers, so each file is
# read as the build reads it (some headers lean on what it brings, as MCPort.h does on <algorithm>).
PRECOMPILED = os.path.join(CORE, "stdafx.h")
SOURCE_EXTENSIONS = (".cpp",)
HEADER_EXTENSIONS = (".h", ".hpp", ".inl")
HOMEBREW_CLANG_TIDY = ["/opt/homebrew/opt/llvm/bin/clang-tidy", "/usr/local/opt/llvm/bin/clang-tidy"]
DEFAULT_BASE = "personal"
# Upstream's branch, whose files are upstream's: the fork's mirror of it, or upstream's own remote.
UPSTREAM_REFS = ["main", "mazzarin/main", "origin/main"]
# Translation units that aren't built as they stand (the shaders' generated headers come from the build).
SKIP = {os.path.join(CORE, "platform", "MCVulkanShaders.cpp")}
# path:line:col: warning: message [check]
FINDING = re.compile(
    r"^(?P<path>.+?):(?P<line>\d+):(?P<col>\d+): (?P<kind>warning|error): (?P<msg>.*?)(?: \[(?P<check>[^\]]+)\])?$"
)


def find_clang_tidy():
    for candidate in [os.environ.get("CLANG_TIDY"), *HOMEBREW_CLANG_TIDY, shutil.which("clang-tidy")]:
        if candidate and os.path.isfile(candidate):
            return candidate
    sys.exit("tidy: clang-tidy not found: install LLVM (brew install llvm) or set CLANG_TIDY")


def git(*args):
    result = subprocess.run(["git", "-C", REPO, *args], capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f"tidy: git {' '.join(args)} failed: {result.stderr.strip()}")
    return result.stdout


def upstream_files():
    """The repo-relative paths on upstream's main, or None if no ref of it is here."""
    for ref in UPSTREAM_REFS:
        found = subprocess.run(["git", "-C", REPO, "rev-parse", "--verify", "--quiet", ref], capture_output=True)
        if found.returncode == 0:
            return set(git("ls-tree", "-r", "--name-only", ref, "--", "src/lib/MCCore").splitlines())
    return None


def database_files(build_dir):
    path = os.path.join(build_dir, "compile_commands.json")
    try:
        with open(path, encoding="utf-8") as f:
            entries = json.load(f)
    except (OSError, json.JSONDecodeError) as e:
        sys.exit(f"tidy: can't read the compile database {path}: {e}")
    if not isinstance(entries, list):
        sys.exit(f"tidy: {path} isn't a list of compile commands")
    files = set()
    for entry in entries:
        if not isinstance(entry, dict) or not isinstance(entry.get("file"), str):
            continue
        file = os.path.normpath(os.path.join(entry.get("directory", ""), entry["file"]))
        if file.startswith(CORE + os.sep) and file.endswith(SOURCE_EXTENSIONS) and file not in SKIP:
            files.add(os.path.realpath(file))
    if not files:
        sys.exit(f"tidy: {path} lists no MCCore source")
    return files


def changed_files(base, in_database):
    """The changed .cpp files in the database, and the one beside each changed header (same folder and name)."""
    merge_base = git("merge-base", base, "HEAD").strip()
    names = git("diff", "--name-only", "--diff-filter=ACMR", merge_base, "--", "src/lib/MCCore").splitlines()
    names += git("diff", "--name-only", "--diff-filter=ACMR", "--", "src/lib/MCCore").splitlines()
    files = set()
    for name in names:
        path = os.path.realpath(os.path.join(REPO, name))
        stem, extension = os.path.splitext(path)
        if extension in HEADER_EXTENSIONS:
            path = stem + ".cpp"
        if path in in_database:
            files.add(path)
    return files


def named_files(items, in_database):
    files = set()
    for item in items:
        candidates = [item] if os.path.isabs(item) else [os.path.join(CORE, item), os.path.join(REPO, item)]
        path = next((os.path.realpath(c) for c in candidates if os.path.exists(c)), None)
        if path is None:
            sys.exit(f"tidy: no such file: {item}")
        if os.path.isdir(path):
            files |= {f for f in in_database if f.startswith(path + os.sep)}
        elif path in in_database:
            files.add(path)
        else:
            sys.exit(f"tidy: {item} isn't an MCCore source in the compile database")
    return files


def extra_args():
    args = [f"--extra-arg=-include{PRECOMPILED}"]
    if sys.platform != "darwin":
        return args
    sdk = subprocess.run(["xcrun", "--show-sdk-path"], capture_output=True, text=True).stdout.strip()
    if not sdk:
        sys.exit("tidy: xcrun found no macOS SDK (install Xcode's command line tools)")
    return [*args, f"--extra-arg=-isysroot{sdk}", "--extra-arg=-Wno-incompatible-sysroot"]


def run_one(clang_tidy, build_dir, args, fixes_dir, file):
    command = [clang_tidy, "--quiet", f"--config-file={CONFIG}", "-p", build_dir, *args]
    if fixes_dir:
        name = relative(file).replace("/", "_") + ".yaml"
        command.append(f"--export-fixes={os.path.join(fixes_dir, name)}")
    command.append(file)
    result = subprocess.run(command, capture_output=True, text=True, errors="replace")
    return file, result.returncode, result.stdout


def relative(path):
    real = os.path.realpath(path)
    return os.path.relpath(real, REPO).replace(os.sep, "/") if real.startswith(REPO + os.sep) else real


def main():
    parser = argparse.ArgumentParser(description="clang-tidy over MCCore; reports Redux HD's own files")
    parser.add_argument("-p", dest="build_dir", required=True, help="the folder holding compile_commands.json")
    parser.add_argument("--base", default=DEFAULT_BASE, help=f"the ref changes are taken from (default {DEFAULT_BASE})")
    parser.add_argument("--all", action="store_true", help="every MCCore .cpp in the compile database")
    parser.add_argument("--upstream", action="store_true", help="report upstream's files' findings too")
    parser.add_argument("--export-fixes", metavar="DIR",
                        help="write clang-tidy's fixes there, one YAML per file (apply our files' with "
                        "clang-apply-replacements: --fix would change upstream's headers too)")
    parser.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("files", nargs="*")
    options = parser.parse_args()

    build_dir = os.path.abspath(options.build_dir)
    in_database = database_files(build_dir)
    if options.files:
        files = named_files(options.files, in_database)
    elif options.all:
        files = in_database
    else:
        files = changed_files(options.base, in_database)
    if not files:
        print(f"tidy: no MCCore source changed against {options.base}")
        return 0

    upstream = None if options.upstream else upstream_files()
    if upstream is None and not options.upstream:
        # Every file is then reported: a checkout without upstream's main (fetch-depth 0 brings it).
        print(f"tidy: no upstream ref ({', '.join(UPSTREAM_REFS)}) here: every file counts as ours", file=sys.stderr)

    def ours(path):
        return upstream is None or relative(path) not in upstream

    clang_tidy = find_clang_tidy()
    args = extra_args()
    jobs = max(1, options.jobs)
    fixes_dir = os.path.abspath(options.export_fixes) if options.export_fixes else None
    if fixes_dir:
        os.makedirs(fixes_dir, exist_ok=True)

    findings = {}
    failed = []
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        runs = pool.map(lambda f: run_one(clang_tidy, build_dir, args, fixes_dir, f), sorted(files))
        for file, code, output in runs:
            errors = 0
            for line in output.splitlines():
                match = FINDING.match(line)
                if not match:
                    continue
                check = match["check"] or "clang-diagnostic-error"
                errors += match["kind"] == "error"
                key = (relative(match["path"]), int(match["line"]), int(match["col"]), check)
                findings.setdefault(key, (match["kind"], match["msg"], match["path"]))
            if code != 0 and errors == 0:
                failed.append((relative(file), code))

    # Only MCCore's own findings: a header reached as MCCore/../<library> passes the config's header filter. A parse
    # error is reported wherever it is (an upstream header too): the file it stopped went unchecked.
    findings = {k: v for k, v in findings.items() if os.path.realpath(v[2]).startswith(CORE + os.sep)}
    reported = {k: v for k, v in findings.items() if ours(v[2]) or v[0] == "error"}
    for (path, line, col, check), (kind, msg, _) in sorted(reported.items()):
        print(f"{path}:{line}:{col}: {kind}: {msg} [{check}]")
    for path, code in failed:
        print(f"{path}: clang-tidy exited {code} with no finding or error to show")

    left = len(findings) - len(reported)
    print(f"tidy: {len(reported)} finding(s) in our files, {len(files)} file(s) checked"
          + (f"; {left} in upstream's files, not reported (--upstream)" if left else ""))
    return 1 if reported or failed else 0


if __name__ == "__main__":
    sys.exit(main())
