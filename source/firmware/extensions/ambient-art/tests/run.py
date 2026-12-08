#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run host ASan/UBSan tests for ambient-art."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    cc = os.environ.get("CC", "cc")
    with tempfile.TemporaryDirectory(prefix="ambient-art-tests-") as tmp:
        exe = Path(tmp) / "test_ambient"
        cmd = [
            cc,
            "-std=c11",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            f"-I{ROOT}",
            str(ROOT / "ambient.c"),
            str(ROOT / "tests" / "test_ambient.c"),
            "-o",
            str(exe),
        ]
        subprocess.run(cmd, check=True)
        subprocess.run([str(exe)], check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
