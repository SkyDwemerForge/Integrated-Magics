"""Convert an Integrated Magic strings file (key=value text) to a language file (JSON), or check a translation.

Spec 023, contracts/language-file.md "Conversion script".

    python tools/strings_to_language_json.py <in.txt> <out.json> --name <self-name> [--font <file>]
    python tools/strings_to_language_json.py --check <ref.json> <lang.json>

The text is parsed like the old loader (src/UI/Strings.cpp before spec 023): lines whose first non-blank character is
'#' are comments, a line is split at its first '=', key and value are trimmed, the escapes \\n, \\t and \\\\ become
characters, and a later duplicate wins.

--check reports keys missing from or extra in <lang.json>, and values whose '{}' count or '##' suffix differs from
<ref.json>. Exit code 1 when a placeholder or '##' mismatch is found; missing or extra keys alone exit 0.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

_ASCII_SPACE = " \t\n\r\f\v"


def _unescape(value: str) -> str:
    out: list[str] = []
    i = 0
    n = len(value)
    while i < n:
        c = value[i]
        if c == "\\" and i + 1 < n:
            nxt = value[i + 1]
            if nxt == "n":
                out.append("\n")
                i += 2
                continue
            if nxt == "t":
                out.append("\t")
                i += 2
                continue
            if nxt == "\\":
                out.append("\\")
                i += 2
                continue
        out.append(c)
        i += 1
    return "".join(out)


def parse_strings_text(text: str) -> dict[str, str]:
    strings: dict[str, str] = {}
    for raw in text.splitlines():
        line = raw.lstrip(_ASCII_SPACE)
        if line.startswith("#"):
            continue
        line = line.strip(_ASCII_SPACE)
        if not line:
            continue
        eq = line.find("=")
        if eq < 0:
            continue
        key = line[:eq].strip(_ASCII_SPACE)
        value = line[eq + 1 :].strip(_ASCII_SPACE)
        if not key:
            continue
        strings[key] = _unescape(value)
    return strings


def write_language_file(path: Path, name: str, font: str, strings: dict[str, str]) -> None:
    doc = {"formatVersion": 1, "language": name, "font": font, "strings": strings}
    text = json.dumps(doc, ensure_ascii=False, indent=2) + "\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def _read_json(path: Path) -> dict:
    with open(path, "r", encoding="utf-8-sig") as f:
        return json.load(f)


def _id_suffix(value: str) -> str:
    pos = value.find("##")
    return value[pos:] if pos >= 0 else ""


def check(ref_path: Path, lang_path: Path) -> int:
    ref = _read_json(ref_path).get("strings", {})
    lang = _read_json(lang_path).get("strings", {})
    missing = [k for k in ref if k not in lang]
    extra = [k for k in lang if k not in ref]
    mismatches: list[str] = []
    for key, ref_value in ref.items():
        if key not in lang or not isinstance(lang[key], str) or not isinstance(ref_value, str):
            continue
        value = lang[key]
        if value.count("{}") != ref_value.count("{}"):
            mismatches.append(f"  {key}: '{{}}' count {value.count('{}')} != {ref_value.count('{}')}")
        if _id_suffix(value) != _id_suffix(ref_value):
            mismatches.append(f"  {key}: '##' suffix '{_id_suffix(value)}' != '{_id_suffix(ref_value)}'")

    print(f"{lang_path.name}: {len(lang)} key(s), reference {ref_path.name}: {len(ref)} key(s)")
    print(f"missing: {len(missing)}")
    for k in missing:
        print(f"  {k}")
    print(f"extra: {len(extra)}")
    for k in extra:
        print(f"  {k}")
    print(f"mismatches: {len(mismatches)}")
    for line in mismatches:
        print(line)
    return 1 if mismatches else 0


def main(argv: list[str]) -> int:
    if argv and argv[0] == "--check":
        if len(argv) != 3:
            print("usage: strings_to_language_json.py --check <ref.json> <lang.json>", file=sys.stderr)
            return 2
        return check(Path(argv[1]), Path(argv[2]))

    parser = argparse.ArgumentParser(description="Convert a key=value strings file to a language JSON file.")
    parser.add_argument("input", type=Path, help="the strings text file")
    parser.add_argument("output", type=Path, help="the language JSON file to write")
    parser.add_argument("--name", required=True, help="the language's own name, e.g. 'Português'")
    parser.add_argument("--font", default="", help="optional font file name, e.g. NotoSansSC-Regular.ttf")
    args = parser.parse_args(argv)

    text = args.input.read_text(encoding="utf-8-sig")
    strings = parse_strings_text(text)
    write_language_file(args.output, args.name, args.font, strings)
    print(f"{args.output}: {len(strings)} key(s)")
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main(sys.argv[1:]))
