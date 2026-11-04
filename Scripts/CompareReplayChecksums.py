#!/usr/bin/env python3
"""Builds Tools/ReplayTool with every compiler found and checks that all of them simulate identically.

Each compiler is built at several optimization levels (MSVC, clang-cl, clang++ and g++ where installed; the
sanitizer build on Linux and macOS). Every build records the same seeded games, plays lockstep games between
simulated clients and prints their checksums; the outputs must be byte for byte identical to each other and to
Tools/ReplayTool/golden.txt. Each build also replays a game saved by the first build, so a replay written by one
compiler is verified by all the others.

  python Scripts/CompareReplayChecksums.py                 compare, exit 1 on any difference
  python Scripts/CompareReplayChecksums.py --update-golden rewrite golden.txt (only when the rules changed on purpose)

Run it on every platform you ship on and compare golden.txt: a platform that differs fails.
"""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL_DIR = ROOT / "Tools" / "ReplayTool"
SOURCE = TOOL_DIR / "ReplayTool.cpp"
GOLDEN = TOOL_DIR / "golden.txt"
OUT_DIR = ROOT / "Intermediate" / "ReplayTool"
# The simulation's own sources: everything the modules compile except their tests and their engine module files
SOURCES = [SOURCE] + sorted(
    path
    for module in ("DFSimCore", "DFSimFactory")
    for path in (ROOT / "Source" / module / "Private").rglob("*.cpp")
    if "Tests" not in path.parts and not path.name.endswith("Module.cpp")
)
INCLUDES = [TOOL_DIR / "Stub", ROOT / "Source" / "DFSimCore" / "Public", ROOT / "Source" / "DFSimFactory" / "Public"]

# seed, ticks, checksum interval, players
SCENARIOS = [("1", "20000", "1000", "4"), ("90210", "50000", "2500", "8"), ("18446744073709551615", "7777", "7", "1")]

# seed, ticks, checksum interval, players, input delay [, faulty client, fault tick]: games between clients over a
# simulated network
LOCKSTEP_SCENARIOS = [
    ("3", "20000", "1000", "4", "3"),
    ("77", "30000", "500", "8", "0"),
    ("18446744073709551615", "5000", "10", "2", "9"),
    # the same plus: client, tick at which that client's simulation is broken; every client must find the desync
    ("5", "20000", "500", "4", "3", "2", "7777"),
    ("21", "6000", "25", "8", "1", "0", "1"),
    ("34", "6000", "25", "2", "4", "1", "3000"),
]

# seed, ticks, checksum interval, players, tick of the snapshot: restore the simulation from its snapshot and play on
SNAPSHOT_SCENARIOS = [
    ("1", "20000", "1000", "4", "7500"),
    ("90210", "50000", "2500", "8", "25000"),
    ("18446744073709551615", "7777", "7", "1", "5000"),
    ("4", "3000", "100", "3", "0"),
]

# seed, ticks, checksum interval, players, tick of the snapshot: the same on the factory simulation
FACTORY_SCENARIOS = [
    ("1", "20000", "1000", "4", "7500"),
    ("90210", "30000", "500", "8", "12345"),
    ("18446744073709551615", "7777", "7", "1", "5000"),
]


class Config:
    def __init__(self, label, build):
        self.label = label
        self.build = build  # (output directory) -> executable path


def run(command, **kwargs):
    return subprocess.run(command, capture_output=True, text=True, **kwargs)


def find_vcvars():
    vswhere = Path(os.environ.get("ProgramFiles(x86)", "")) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if not vswhere.exists():
        return None
    result = run([str(vswhere), "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"])
    vcvars = Path(result.stdout.strip()) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
    return vcvars if vcvars.exists() else None


def executable(out_dir):
    return out_dir / ("ReplayTool.exe" if sys.platform == "win32" else "ReplayTool")


def build_msvc(vcvars, opt):
    def build(out_dir):
        includes = " ".join(f'/I"{path}"' for path in INCLUDES)
        sources = " ".join(f'"{path}"' for path in SOURCES)
        script = out_dir / "build.bat"
        script.write_text(
            f'@echo off\r\ncall "{vcvars}" >nul 2>nul || exit /b 1\r\n'
            f'cl /nologo /std:c++20 /permissive- /EHsc /W4 /WX /{opt} {includes} {sources} /Fe:"{executable(out_dir)}" /Fo:"{out_dir}\\\\"\r\n'
        )
        return run(["cmd", "/c", str(script)]), executable(out_dir)

    return build


def build_driver(compiler, flags):
    def build(out_dir):
        includes = [f"-I{path}" for path in INCLUDES]
        command = [compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", *flags, *includes, *map(str, SOURCES), "-o", str(executable(out_dir))]
        return run(command), executable(out_dir)

    return build


def build_clang_cl(opt):
    def build(out_dir):
        includes = [f"/I{path}" for path in INCLUDES]
        command = ["clang-cl", "/nologo", "/std:c++20", "/EHsc", "/W4", "/WX", f"/{opt}", *includes, *map(str, SOURCES), f"/Fe:{executable(out_dir)}", f"/Fo:{out_dir}\\"]
        return run(command), executable(out_dir)

    return build


def find_configs():
    configs = []
    if sys.platform == "win32":
        vcvars = find_vcvars()
        if vcvars:
            configs += [Config(f"msvc-{opt}", build_msvc(vcvars, opt)) for opt in ("Od", "O2")]
        if shutil.which("clang-cl"):
            configs += [Config(f"clang-cl-{opt}", build_clang_cl(opt)) for opt in ("Od", "O2")]
    for compiler in ("clang++", "g++"):
        if shutil.which(compiler):
            configs += [Config(f"{compiler}-{flag.lstrip('-')}", build_driver(compiler, [flag])) for flag in ("-O0", "-O2")]
            if sys.platform != "win32":
                configs.append(Config(f"{compiler}-O1-ubsan", build_driver(compiler, ["-O1", "-fsanitize=undefined", "-fno-sanitize-recover=undefined"])))
    return configs


def record_all(exe, save_to=None):
    output = ""
    for index, scenario in enumerate(SCENARIOS):
        command = [str(exe), "record", *scenario]
        if save_to and index == 0:
            command.append(str(save_to))
        result = run(command)
        if result.returncode != 0:
            raise RuntimeError(f"{' '.join(command)} failed:\n{result.stdout}{result.stderr}")
        output += result.stdout.replace("\r\n", "\n")
    for scenario in LOCKSTEP_SCENARIOS:
        command = [str(exe), "lockstep", *scenario]
        result = run(command)
        if result.returncode != 0:
            raise RuntimeError(f"{' '.join(command)} failed:\n{result.stdout}{result.stderr}")
        output += result.stdout.replace("\r\n", "\n")
    for scenario in SNAPSHOT_SCENARIOS:
        command = [str(exe), "snapshot", *scenario]
        result = run(command)
        if result.returncode != 0:
            raise RuntimeError(f"{' '.join(command)} failed:\n{result.stdout}{result.stderr}")
        output += result.stdout.replace("\r\n", "\n")
    for scenario in FACTORY_SCENARIOS:
        command = [str(exe), "factory", *scenario]
        result = run(command)
        if result.returncode != 0:
            raise RuntimeError(f"{' '.join(command)} failed:\n{result.stdout}{result.stderr}")
        output += result.stdout.replace("\r\n", "\n")
    return output


def first_difference(a, b):
    a_lines, b_lines = a.splitlines(), b.splitlines()
    for number, (x, y) in enumerate(zip(a_lines, b_lines), 1):
        if x != y:
            return f"line {number}: '{x}' vs '{y}'"
    return f"length differs ({len(a_lines)} vs {len(b_lines)} lines)"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--update-golden", action="store_true", help="rewrite golden.txt from the first build")
    args = parser.parse_args()

    configs = find_configs()
    if not configs:
        print("no compiler found (looked for MSVC, clang-cl, clang++ and g++)")
        return 2

    results = []  # (label, output)
    failed = False
    replay_file = OUT_DIR / "saved.dfreplay"
    for config in configs:
        out_dir = OUT_DIR / config.label
        out_dir.mkdir(parents=True, exist_ok=True)
        build_result, exe = config.build(out_dir)
        if build_result.returncode != 0:
            print(f"[{config.label}] BUILD FAILED\n{build_result.stdout}{build_result.stderr}")
            failed = True
            continue
        try:
            output = record_all(exe, save_to=replay_file if not results else None)
            if results:
                verified = run([str(exe), "run", str(replay_file)])
                if verified.returncode != 0:
                    print(f"[{config.label}] could not verify the replay saved by {results[0][0]}:\n{verified.stdout}{verified.stderr}")
                    failed = True
        except RuntimeError as error:
            print(f"[{config.label}] RUN FAILED\n{error}")
            failed = True
            continue
        results.append((config.label, output))
        print(f"[{config.label}] ok")

    if not results:
        return 1

    if args.update_golden:
        GOLDEN.write_text(results[0][1], newline="\r\n")
        print(f"wrote {GOLDEN}")
    expected = GOLDEN.read_text().replace("\r\n", "\n") if GOLDEN.exists() else results[0][1]
    if not GOLDEN.exists():
        print("no golden.txt yet: comparing the builds with each other only")

    for label, output in results:
        if output != expected:
            print(f"[{label}] DIFFERS from {'golden.txt' if GOLDEN.exists() else results[0][0]}: {first_difference(expected, output)}")
            failed = True

    print("FAILED" if failed else f"all {len(results)} builds are identical" + (" and match golden.txt" if GOLDEN.exists() else ""))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
