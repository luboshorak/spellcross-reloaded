#=============================================================================
# Spellcross Reloaded
# https://github.com/luboshorak/spellcross-reloaded
# CPAL-1.0 applies only to designated project-owned contributions.
# Previously granted MIT and third-party rights remain in force.
#=============================================================================
# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

"""Local native replay launcher; requires licensed original game resources."""
import argparse
from pathlib import Path
import subprocess
import sys
import difflib


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "save", "data", "cd", "aux", "scratch"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--seed", type=int, default=197)
    parser.add_argument("--max-ticks", type=int, default=100000)
    parser.add_argument("--timeout", type=int, default=300)
    parser.add_argument("--mode", choices=("original", "enhanced"), default="enhanced")
    parser.add_argument("--expected", type=Path, help="Reviewed expected trace, never generated automatically")
    args = parser.parse_args()
    paths = [getattr(args, name).resolve() for name in ("exe", "save", "data", "cd", "aux", "scratch")]
    exe, save, data, cd, aux, scratch = paths
    if not exe.is_file() or not save.is_file() or not all(p.is_dir() for p in (data, cd, aux)):
        parser.error("missing executable, save or resource directory")
    if scratch.exists() or not scratch.parent.is_dir():
        parser.error("scratch must be a new directory under an existing parent")
    if not 0 <= args.seed <= 0xffffffff or not 1 <= args.max_ticks <= 1000000 or args.timeout <= 0:
        parser.error("invalid seed, tick budget or timeout")
    try:
        result = subprocess.run(
            [str(exe), "--tactical-replay", *map(str, paths[1:]),
             str(args.seed), str(args.max_ticks), args.mode],
            timeout=args.timeout, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        print(f"REPLAY FAILED: {error}", file=sys.stderr)
        return 1
    trace = scratch / "replay.txt"
    if result.returncode or not trace.is_file():
        print(f"REPLAY FAILED: exit={result.returncode}; report={trace}", file=sys.stderr)
        return 1
    actual = trace.read_text(encoding="utf-8").splitlines()
    if not actual or not actual[-1].startswith(("result=round_complete ", "result=mission_end ")):
        print(f"REPLAY FAILED: no completed result in {trace}", file=sys.stderr)
        return 1
    if args.expected:
        expected = args.expected.read_text(encoding="utf-8").splitlines()
        if actual != expected:
            for line in list(difflib.unified_diff(expected, actual, fromfile="expected", tofile="actual", n=2))[:100]:
                print(line)
            return 1
        print(f"REPLAY MATCH: {trace}")
    else:
        print(f"CAPTURE ONLY (no approved oracle): {trace}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
