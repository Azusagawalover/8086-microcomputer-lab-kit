"""Build the 32-bit Notepad++ plugin and its Assembly completion list."""

import argparse
import json
import re
import struct
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path


HERE = Path(__file__).resolve().parent


def load_hints(path):
    hints = {}
    for line_number, row in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        name, separator, note = row.partition("\t")
        if not re.fullmatch(r"[A-Z][A-Z0-9_]*", name) or not separator or not note or name in hints:
            raise ValueError(f"Invalid hint at {path.name}:{line_number}")
        hints[name] = note
    if not hints:
        raise ValueError("No assembly completion hints found")
    return dict(sorted(hints.items()))


def write_completion_xml(hints, path):
    root = ET.Element("NotepadPlus")
    autocomplete = ET.SubElement(root, "AutoComplete", language="Assembly")
    ET.SubElement(autocomplete, "Environment", ignoreCase="yes")
    for name in hints:
        ET.SubElement(autocomplete, "KeyWord", name=name)
    tree = ET.ElementTree(root)
    ET.indent(tree, space="    ")
    tree.write(path, encoding="utf-8", xml_declaration=True)


def build_plugin(hints, tcc, output):
    lines = [
        f"    {{{json.dumps(name)}, {json.dumps(note, ensure_ascii=False)}}},"
        for name, note in hints.items()
    ]
    (output / "hints.inc").write_text("\n".join(lines) + "\n", encoding="utf-8")
    dll = output / "AsmCompletionHints.dll"
    subprocess.run(
        [tcc, "-m32", "-std=c89", "-Wall", "-Werror", "-shared", "-I", output,
         "-o", dll, HERE / "asm_hints.c", "-luser32", "-lgdi32"],
        check=True,
    )
    image = dll.read_bytes()
    pe_offset = struct.unpack_from("<I", image, 0x3C)[0]
    if image[:2] != b"MZ" or struct.unpack_from("<4sH", image, pe_offset) != (b"PE\0\0", 0x014C):
        dll.unlink()
        raise SystemExit("Expected an x86 Windows DLL. Use an x86-capable TinyCC.")
    return dll


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tcc", default="tcc", help="path to an x86-capable Windows TinyCC")
    parser.add_argument("--xml-only", action="store_true", help="generate asm.xml without a compiler")
    args = parser.parse_args()
    hints = load_hints(HERE / "asm-hints.tsv")
    output = HERE / "build"
    output.mkdir(exist_ok=True)
    write_completion_xml(hints, output / "asm.xml")
    print(f"{len(hints)} completion keywords: {output / 'asm.xml'}", flush=True)
    if not args.xml_only:
        print(f"x86 plugin: {build_plugin(hints, args.tcc, output)}")


if __name__ == "__main__":
    main()
