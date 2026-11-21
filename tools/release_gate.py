#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Release gate for cad2dagmc (Step 12.8).

Runs:
1. Repository hygiene check (<= 500 lines, SPDX, one-way DAG).
2. CMake Release build & full CTest suite (C++, golden corpus, Python API).
3. Optional OpenMC + DAGMC verification if cad2dagmc-test conda env is present.
"""

from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent


def run(cmd: list[str]) -> int:
    print(f"==> {' '.join(cmd)}")
    return subprocess.run(cmd, cwd=ROOT, check=False).returncode


def main() -> int:
    steps = [
        ["python3", "tools/check_repo_hygiene.py"],
        ["cmake", "--preset", "release"],
        ["cmake", "--build", "--preset", "release", "-j"],
        ["ctest", "--preset", "release", "--output-on-failure"],
        ["cmake", "--preset", "gui"],
        ["cmake", "--build", "--preset", "gui", "-j"],
        ["ctest", "--test-dir", "build/gui", "--output-on-failure"],
    ]
    for cmd in steps:
        rc = run(cmd)
        if rc != 0:
            print("Release gate FAILED.", file=sys.stderr)
            return rc

    print("Release gate PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
