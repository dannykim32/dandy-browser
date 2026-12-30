# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
"""Cross-build offline Windows checks for Dandy's standalone C++ code."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
TARGETS = {"x64": "x86_64", "arm64": "aarch64"}
SUITES = {
    "profile_directory": (),
    "windows_desktop": (),
    "organization_model": ("organization_model", "organization_drop"),
    "organization_undo": ("organization_model", "organization_undo"),
    "site_protection_list": ("site_protection_list", "site_protection_policy",
                             "site_protection_store"),
}


def build(toolchain, arch, output):
    compiler = toolchain / "bin" / f"{TARGETS[arch]}-w64-mingw32-clang++"
    flags = [compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", ROOT]
    output.mkdir(parents=True, exist_ok=True)
    # Never mix objects from two toolchain versions or target architectures.
    with tempfile.TemporaryDirectory(dir=output) as temp:
        objects = {}
        for suite, sources in SUITES.items():
            for name in sources:
                if name in objects:
                    continue
                obj = Path(temp) / f"{name}.o"
                subprocess.run([*flags, "-c", ROOT / f"personal/{name}.cc",
                                "-o", obj], check=True)
                objects[name] = obj
            binary = Path(temp) / f"{suite}_test.exe"
            subprocess.run([*flags, "-static", ROOT / f"tests/{suite}_test.cc",
                            *(objects[name] for name in sources), "-o", binary], check=True)
        for suite in SUITES:
            name = f"{suite}_test.exe"
            (Path(temp) / name).replace(output / name)
    print(f"Built {len(SUITES)} {arch} test programs in {output}. Run on Windows to test.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm-mingw", required=True, type=Path)
    parser.add_argument("--arch", choices=TARGETS, required=True)
    parser.add_argument("--out", type=Path, default=ROOT / ".build/windows")
    args = parser.parse_args()
    build(args.llvm_mingw, args.arch, args.out / args.arch)


if __name__ == "__main__":
    main()
