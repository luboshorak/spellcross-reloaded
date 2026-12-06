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

"""Run a private baseline/candidate comparison with the real Windows game.

No retail assets or saves are uploaded. An exact reviewed --expected trace
is required for GOLDEN MATCH; otherwise this is equivalence evidence only.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys


DATA_FILES = ("COMMON.FS", "T11.FS", "PUST.FS", "DEVAST.FS",
              "UNITS.FSU", "TEXTS.FS")


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def fingerprints(args):
    result = {
        "baseline_exe": sha256(args.baseline),
        "candidate_exe": sha256(args.candidate),
        "save": sha256(args.save),
    }
    for role, exe in (("baseline", args.baseline), ("candidate", args.candidate)):
        for path in sorted(exe.parent.glob("*.dll")):
            result[f"{role}_dll/{path.name}"] = sha256(path)
    for name in DATA_FILES:
        result[f"data/{name}"] = sha256(args.data / name)
    result["cd/INFO.FS"] = sha256(args.cd / "INFO.FS")
    for path in sorted(args.aux.rglob("*")):
        if path.is_file():
            result["aux/" + path.relative_to(args.aux).as_posix()] = sha256(path)
    if args.expected:
        result["reviewed_oracle"] = sha256(args.expected)
    return result


def reaction_delta(lines):
    counts = [int(match.group(1)) for line in lines
              if (match := re.search(r"\breaction_started=(\d+)\b", line))]
    if not counts or any(b < a for a, b in zip(counts, counts[1:])):
        raise ValueError("missing or nonmonotonic reaction counter")
    return counts[-1] - counts[0]


def validate_trace(lines, require_reaction=False):
    if (not lines or not lines[0].startswith("format=1 ")
            or "before" not in lines
            or not any(line.startswith("unit ") for line in lines)
            or not any(line.startswith("tick=") for line in lines)
            or not lines[-1].startswith(("result=round_complete ", "result=mission_end "))
            or any(line.startswith("error=") for line in lines)):
        raise ValueError("incomplete or empty engine trace")
    delta = reaction_delta(lines)
    if require_reaction and delta <= 0:
        raise ValueError("reaction scenario did not start a reaction attack")
    return delta


def run_one(args, exe, name, expected=None):
    scratch = args.scratch / name
    runner = Path(__file__).with_name("run_tactical_replay.py")
    command = [sys.executable, str(runner), str(exe), str(args.save),
               str(args.data), str(args.cd), str(args.aux), str(scratch),
               "--seed", str(args.seed), "--mode", args.mode,
               "--max-ticks", str(args.max_ticks), "--timeout", str(args.timeout)]
    if expected is not None:
        command += ["--expected", str(expected)]
    subprocess.run(command, check=True, timeout=args.timeout + 30)
    report = scratch / "replay.txt"
    delta = validate_trace(report.read_text(encoding="utf-8").splitlines(),
                           args.require_reaction)
    return report, delta


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "candidate", "save", "data", "cd", "aux", "scratch"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--baseline-commit", required=True)
    parser.add_argument("--candidate-commit", required=True)
    parser.add_argument("--seed", type=int, default=197)
    parser.add_argument("--mode", choices=("original", "enhanced"), default="enhanced")
    parser.add_argument("--max-ticks", type=int, default=100000)
    parser.add_argument("--timeout", type=int, default=300)
    parser.add_argument("--expected", type=Path, help="Independent reviewed trace; never auto-generated")
    parser.add_argument("--require-reaction", action="store_true")
    args = parser.parse_args()
    for name in ("baseline", "candidate", "save", "data", "cd", "aux", "scratch", "expected"):
        value = getattr(args, name)
        if value is not None:
            setattr(args, name, value.resolve())
    if not all(path.is_file() for path in (args.baseline, args.candidate, args.save)):
        parser.error("missing executable or tactical save")
    if not all(path.is_dir() for path in (args.data, args.cd, args.aux)):
        parser.error("missing retail or auxiliary data directory")
    if args.expected and not args.expected.is_file():
        parser.error("reviewed oracle does not exist")
    if args.scratch.exists() or not args.scratch.parent.is_dir():
        parser.error("scratch must be a new directory under an existing parent")
    # Keep outputs separate from every hashed input tree.
    if any(args.scratch == p or p in args.scratch.parents
           for p in (args.data, args.cd, args.aux, args.baseline.parent, args.candidate.parent)):
        parser.error("scratch must be outside executable and asset directories")
    if not 0 <= args.seed <= 0xffffffff or not 1 <= args.max_ticks <= 1000000 or args.timeout <= 0:
        parser.error("invalid seed, tick budget or timeout")
    try:
        inputs = fingerprints(args)
    except OSError as error:
        parser.error(str(error))
    if inputs["baseline_exe"] == inputs["candidate_exe"]:
        parser.error("baseline and candidate executables must be distinct binaries")

    args.scratch.mkdir()
    manifest = {
        "status": "FAILED_OR_INCOMPLETE",
        "baseline_commit": args.baseline_commit,
        "candidate_commit": args.candidate_commit,
        "seed": args.seed, "mode": args.mode, "max_ticks": args.max_ticks,
        "require_reaction": args.require_reaction,
        "inputs_sha256": inputs, "runs": {},
    }
    manifest_path = args.scratch / "comparison.json"

    def persist():
        manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n",
                                 encoding="utf-8")

    persist()
    try:
        reference = args.expected
        for name, exe in (("baseline-a", args.baseline), ("baseline-b", args.baseline),
                          ("candidate-a", args.candidate), ("candidate-b", args.candidate)):
            report, delta = run_one(args, exe, name, reference)
            manifest["runs"][name] = {
                "report_sha256": sha256(report), "reaction_started_delta": delta,
            }
            persist()
            if reference is None:
                reference = report
        if fingerprints(args) != inputs:
            raise ValueError("an executable, fixture or resource changed during comparison")
        manifest["status"] = "GOLDEN_MATCH" if args.expected else "EQUIVALENCE_MATCH_NOT_GOLDEN"
        persist()
        print(manifest["status"] + ": " + str(manifest_path))
        return 0
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        manifest["error"] = str(error)
        persist()
        print("REPLAY COMPARISON FAILED: " + str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
