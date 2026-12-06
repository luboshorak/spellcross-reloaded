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

"""Strict source guards; not a C++ parser or runtime evidence.

Each lookup resolves exactly one definition in a project-registered file.
This deliberately supports the existing unindented definition/closing-brace
style, with nested braces counted outside comments and string/character literals.
Unsupported formatting fails instead of widening assertion scope.
"""
from pathlib import Path
import re

# Tokenize comments and literals before counting structural braces. Raw C++
# strings may contain arbitrary braces; match their exact custom delimiter.
_CPP_TOKEN = re.compile(r'''//[^\n]*|/\*[\s\S]*?\*/|R"([^\s()\\]{0,16})\([\s\S]*?\)\1"|"(?:\\[\s\S]|[^"\\])*"|'(?:\\[\s\S]|[^'\\])*'|[{}]''')
import xml.etree.ElementTree as ET

SOURCE = Path(__file__).resolve().parents[1] / "source"


def _registered_sources(root, primary, pattern):
    project = ET.parse(root / "spellcross_map_editor.vcxproj")
    paths = []
    for node in project.getroot().iter():
        if node.tag.rsplit("}", 1)[-1] != "ClCompile":
            continue
        rel = node.get("Include", "").replace("\\", "/")
        if rel == primary or re.fullmatch(pattern, rel):
            paths.append(root / rel)
    if len(paths) != len(set(paths)) or root / primary not in paths:
        raise AssertionError(f"Invalid project entries for {primary}")
    return paths


def tactical_sources(root=SOURCE):
    """Only native project entries owned by SpellMap; no arbitrary glob."""
    return _registered_sources(root, "map.cpp", r"tactical/map_[A-Za-z0-9_]+\.cpp")


def main_sources(root=SOURCE):
    """Only registered application/MainFrame implementation units."""
    return _registered_sources(root, "main.cpp", r"application/main_[A-Za-z0-9_]+\.cpp")


def strategic_sources(root=SOURCE):
    """Only registered StrategicLevelFrame implementation units."""
    return _registered_sources(root, "forms/form_level.cpp",
                               r"forms/strategic/level_[A-Za-z0-9_]+\.cpp")


def definition(signature, paths=None):
    """Return one whole, unindented function definition, including signature."""
    if paths is None:
        paths = tactical_sources()
    matches = []
    pattern = re.compile(r"(?m)^" + re.escape(signature))
    for path in paths:
        code = path.read_text(encoding="utf-8-sig")
        for match in pattern.finditer(code):
            # Reject declarations and unsupported signature layout. Count
            # nested braces rather than relying on closing-brace indentation.
            opening = re.search(r"(?m)^\{[ \t]*$", code[match.end():])
            if not opening:
                raise AssertionError(f"{path}: no opening brace for {signature}")
            prefix = code[match.end():match.end() + opening.start()]
            if ";" in prefix or "}" in prefix or "{" in prefix:
                raise AssertionError(f"{path}: unsupported signature/body for {signature}")
            body_start = match.end() + opening.end()
            depth = 1
            for token in _CPP_TOKEN.finditer(code, body_start):
                if token.group() == "{":
                    depth += 1
                elif token.group() == "}":
                    depth -= 1
                    if depth == 0:
                        matches.append((path, code[match.start():token.end()]))
                        break
            else:
                raise AssertionError(f"{path}: no matching closing brace for {signature}")
    if len(matches) != 1:
        raise AssertionError(f"Expected one definition of {signature}; found {len(matches)}")
    return matches[0][1]
