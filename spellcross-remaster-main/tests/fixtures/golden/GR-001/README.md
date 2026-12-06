# GR-001 — Enhanced Reaction Fire & Unit Death Transformation

Reviewed by the project maintainer on 2026-12-06. The maintainer reported that the Enhanced reaction fire looked correct and requested retaining this scenario for future regression tests.

## Inputs and run instructions

- Save: `golden_test_save_01.scsave` (SSCV v9, map M03_03).
- SHA-256: `00800d03bab670454bdf1df6ea3bb2b96086ae0c9e8c778b9e8211b3196e4061`.
- Baseline: `0fdc4311c08695789ecd7ac237dfa92da606b81e`.
- Candidate at capture: `28f6b75e88938d114d40adb074bcb4780c99db85`.
- Mode: Enhanced; seed 197; require reaction: enabled.
- Use the exact matching retail and baseline AUX data fingerprints in [manifest.json](manifest.json).

The raw save contains local installation paths and embedded retail map state. It is not distributed in this public repository; retain the exact original locally, without editing it. The maintainer has a private copy. Place it next to this README if desired (the local filename is ignored), or select it from any local directory. Do not commit the raw save until its contents, privacy and redistribution rights have been reviewed.

Start `spellcross-remaster-main/tools/golden-replay/Spustit.bat`. Choose the save above, set mode to `enhanced`, enable "Vyžadovat zahájenou reakční palbu", and select [golden-enhanced.txt](golden-enhanced.txt) under "Schválený trace Enhanced". Leave the Original trace empty. Candidate defaults to main. Run the test and retain the output outside the checkout. Expected status: `GOLDEN_MATCH` if all four runs reproduce this exact trace. Never auto-approve a mismatch.

## Evidence and scope

The original capture produced four byte-identical traces, with six actual reaction attack starts and a completed round after 565 ticks. Enemy ID 50 is attacked by defenders 66 and 68; the Wolf riders (type 61) transform to Wolves (type 41) on death and are subsequently eliminated. The trace also records AP expenditure and damage. The checked-in trace preserves the captured CRLF bytes, with SHA-256 `dd17b97b8317b5c892153d1eaae5ee25c6c282f34fd574e53936171f0575ee08`.

The historical comparator status was `EQUIVALENCE_MATCH_NOT_GOLDEN`; a fresh run against the reviewed oracle is still needed. This is a maintainer-reviewed behavioral regression reference for this scenario, not proof of exact original-binary damage parity, general Enhanced behavior, or Original-mode behavior. The manifest retains the original comparison metadata and input fingerprints, without local paths or logs. No new gameplay rules are implied.
