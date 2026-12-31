"""Stage Russian text and Cyrillic fonts for Battlestations: Midway (44F57A0A)."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zlib

LAN = "lockit/english.lan"
PACK = "mpak/Skel_Init.mpak"
ORIGINALS = {
    LAN: "f98e386dc719d6a94230ff772c84d75050bb88d64601f518a3213aaced9936f3",
    PACK: "722669ae667d79655a84347fce56cff4a3f2b87bea7e894d4fdf12b68aae64ef",
}
END = b"\0\n\0\r"
TOKENS = re.compile(r"#[A-Za-z0-9._]+#|%[0-9.]*[sdif]")


def read_lan(data):
    entries = {}
    for line in data.split(END):
        if line:
            group, key, value = line.split(b" ", 2)
            name = (group + b" " + key).decode("latin1")
            if name in entries:
                raise ValueError(f"Duplicate language key: {name}")
            entries[name] = value.decode("utf-16le")
    return entries


def translate(original, english, russian, overrides):
    if not isinstance(overrides, dict) or overrides.keys() - original.keys():
        raise ValueError("Overrides must be an object keyed by existing console string IDs.")
    by_text = {}
    for key, text in english.items():
        if key in russian:
            by_text.setdefault(text.lower(), set()).add(russian[key])
    result = {}
    fallback = []
    for key, text in original.items():
        candidates = by_text.get(text.lower(), set())
        if key == "FE main_legal":
            value = text
        elif key in overrides:
            value = overrides[key]
        elif key in russian:
            value = russian[key]
        elif len(candidates) == 1:
            value = next(iter(candidates))
        else:
            fallback.append(key)
            value = text
        if not isinstance(value, str) or TOKENS.findall(text) != TOKENS.findall(value):
            raise ValueError(f"Invalid translation or mismatched placeholders: {key}")
        # The PC font used here lacks the two dotted forms of Cyrillic e.
        result[key] = value.replace("ё", "е").replace("Ё", "Е")
    return result, fallback


def replace_fonts(pack, fonts):
    # The caller verifies the exact original pack before using its block layout.
    table, padding, count = struct.unpack_from("<IIH", pack, 4)
    start = 16 + table + padding
    output = bytearray(pack[:start + 4])
    blocks = []
    entry = 20
    for _ in range(count):
        size, _, compressed, length = struct.unpack_from("<IIBB", pack, entry + 2)
        name = pack[entry + 12:entry + 12 + length].decode("latin1")
        tail = entry + 13 + length
        copies, = struct.unpack_from("<H", pack, tail)
        for pos in range(tail + 2, tail + 2 + 4 * copies, 4):
            offset, = struct.unpack_from("<I", pack, pos)
            blocks.append((offset, pos, entry, name, size, compressed))
        entry = tail + 2 + 4 * copies

    expected = 4
    for offset, pos, entry, name, size, compressed in sorted(blocks):
        if offset != expected:
            raise ValueError("Unexpected MPAK block layout")
        expected += size
        blob = pack[start + offset:start + expected]
        if name in fonts:
            if compressed != 1:
                raise ValueError("Unexpected font compression")
            raw = fonts[name]
            encoder = zlib.compressobj(9, zlib.DEFLATED, -15)
            blob = encoder.compress(raw) + encoder.flush()
            struct.pack_into("<II", output, entry + 2, len(blob), len(raw))
        struct.pack_into("<I", output, pos, len(output) - start)
        output.extend(blob)
    if start + expected != len(pack):
        raise ValueError("Incomplete MPAK block table")
    return output


def missing_glyphs(original, values, glyphs):
    # The console text already uses some non-ASCII characters absent from its own font.
    required = {ord(c) for key, text in values.items() for c in text
                if c != " " and (c.isascii() or c not in original[key])}
    return required - glyphs


def stage(game, pc, output, overrides):
    source = {}
    for name, digest in ORIGINALS.items():
        source[name] = (game / name).read_bytes()
        if hashlib.sha256(source[name]).hexdigest() != digest:
            raise ValueError(f"Expected an unmodified {name} from disc 44F57A0A.")
    original = read_lan(source[LAN])
    values, fallback = translate(original, read_lan((pc / LAN).read_bytes()),
                                 read_lan((pc / "lockit/russian.lan").read_bytes()), overrides)
    if not any(re.search("[А-Яа-я]", text) for text in values.values()):
        raise ValueError("No Russian text found")
    lan = b"".join(k.encode("latin1") + b" " + v.encode("utf-16le") + END for k, v in values.items())
    if read_lan(lan) != values:
        raise ValueError("Invalid language file")
    fonts = {"fonts/" + name: (pc / "Fonts/Russian" / name).read_bytes()
             for name in ("batang2_24.dat", "batang2_24.tga")}
    dat = fonts["fonts/batang2_24.dat"]
    glyphs = {struct.unpack_from("<I", dat, i)[0] for i in range(6, len(dat) - 23, 24)}
    missing = missing_glyphs(original, values, glyphs)
    if missing or not fonts["fonts/batang2_24.tga"]:
        raise ValueError(f"Check the PC font files. Missing glyphs: {sorted(missing)}")
    pack = replace_fonts(source[PACK], fonts)
    output.mkdir()
    for name, data in ((LAN, lan), (PACK, pack)):
        file = output / name
        file.parent.mkdir()
        file.write_bytes(data)
    return fallback


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="Local copy of switch/midway-nx/game")
    parser.add_argument("pc", type=Path, help="Russian PC data folder containing lockit and Fonts")
    parser.add_argument("output", type=Path, help="New folder for the two files")
    parser.add_argument("--overrides", type=Path, help="UTF-8 JSON with your console translations")
    args = parser.parse_args()
    try:
        extra = json.loads(args.overrides.read_text(encoding="utf-8-sig")) if args.overrides else {}
        fallback = stage(args.game, args.pc, args.output, extra)
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))
    print(f"Files ready. {len(fallback)} unmatched keys kept in English.")
    for key in fallback:
        print(key)
