#!/usr/bin/env python3
"""Validate the Gemini tool declarations in src/net/gemini_tools.cpp.

Checks:
  * every kDecl* string is valid JSON
  * every declaration is referenced by exactly one kTools[] row
  * the row name matches the JSON "name" field
  * tool names are unique

Run from the project root or anywhere:
    python3 tools/validate_tool_declarations.py
"""

from __future__ import annotations

import ast
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src" / "net" / "gemini_tools.cpp"


def cpp_literals_to_text(body: str) -> str:
    """Join adjacent C++ string literals and decode their escapes."""
    literals = re.findall(r'"((?:\\.|[^"\\])*)"', body)
    return "".join(ast.literal_eval('"' + lit + '"') for lit in literals)


def main() -> int:
    text = SOURCE.read_text(encoding="utf-8")
    errors: list[str] = []

    declarations: dict[str, str] = {}
    raw_declarations: list[str] = []
    for const_name, body in re.findall(
        r"const char (kDecl\w+)\[\] =(.*?);\n", text, re.S
    ):
        raw = cpp_literals_to_text(body)
        raw_declarations.append(raw)
        try:
            obj = json.loads(raw)
        except json.JSONDecodeError as exc:
            errors.append(f"{const_name}: invalid JSON: {exc}")
            continue
        name = obj.get("name")
        if not name:
            errors.append(f"{const_name}: missing JSON 'name'")
            continue
        if "parameters" not in obj:
            errors.append(f"{const_name}: missing JSON 'parameters'")
        if name in declarations.values():
            errors.append(f"{const_name}: duplicate tool name '{name}'")
        declarations[const_name] = name

    table_match = re.search(
        r"const ToolDef kTools\[\] = \{(.*?)\n\};", text, re.S
    )
    if not table_match:
        errors.append("kTools[] table not found")
        return report(errors)

    rows = re.findall(
        r'\{\s*"([a-z_]+)"\s*,\s*(kDecl\w+)\s*,\s*(handle\w+)\s*\}',
        table_match.group(1),
        re.S,
    )
    used: set[str] = set()
    seen_names: set[str] = set()
    for row_name, const_name, handler in rows:
        if const_name not in declarations:
            errors.append(f"{row_name}: unknown declaration {const_name}")
            continue
        if declarations[const_name] != row_name:
            errors.append(
                f"{row_name}: declaration {const_name} is named "
                f"'{declarations[const_name]}'"
            )
        if row_name in seen_names:
            errors.append(f"{row_name}: duplicate table row")
        seen_names.add(row_name)
        used.add(const_name)

    for const_name in declarations:
        if const_name not in used:
            errors.append(f"{const_name}: not referenced by kTools[]")

    # Gemini expects setup.tools = [{"functionDeclarations":[...]}].
    # Validate that wrapper here because a missing wrapper only fails on-device.
    wrapped = (
        '{"tools":[{"functionDeclarations":['
        + ",".join(raw_declarations)
        + "]}]}"
    )
    try:
        json.loads(wrapped)
    except json.JSONDecodeError as exc:
        errors.append(f"wrapped tools payload is invalid JSON: {exc}")

    live_source = (ROOT / "src" / "net" / "gemini_live.cpp").read_text(
        encoding="utf-8"
    )
    if '\\"tools\\":[{\\"functionDeclarations\\":[' not in live_source:
        errors.append(
            "gemini_live.cpp is missing the tools/functionDeclarations wrapper"
        )

    print(
        f"Validated {len(declarations)} declarations and {len(rows)} table rows."
    )
    return report(errors)


def report(errors: list[str]) -> int:
    if not errors:
        print("OK")
        return 0
    for error in errors:
        print(f"ERROR: {error}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
