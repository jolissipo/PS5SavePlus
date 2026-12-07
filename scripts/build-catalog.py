#!/usr/bin/env python3
"""Generate the unified public PS5Save+ catalog from the built ELF and embedded logo."""
import base64
import datetime
import hashlib
import json
import pathlib
import re
import struct
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
header = (ROOT / "notification_icon.h").read_text(encoding="utf-8")
match = re.search(r"notification_icon_png\[\]\s*=\s*\{([^}]+)\}", header)
if not match:
    raise ValueError("Embedded PS5Save+ logo is missing")
png = bytes(int(value, 16) for value in re.findall(r"0x([0-9a-fA-F]{2})\b", match[1]))
if png[:8] != b"\x89PNG\r\n\x1a\n":
    raise ValueError("Invalid PNG signature")
pos = 8
dimensions = None
ended = False
while pos + 12 <= len(png):
    size = int.from_bytes(png[pos:pos+4], "big")
    end = pos + 12 + size
    if end > len(png):
        raise ValueError("Incomplete PNG chunk")
    chunk = png[pos+4:end-4]
    if zlib.crc32(chunk) != int.from_bytes(png[end-4:end], "big"):
        raise ValueError("Invalid PNG chunk checksum")
    if pos == 8:
        if chunk[:4] != b"IHDR" or size != 13:
            raise ValueError("Missing PNG dimensions")
        dimensions = struct.unpack(">II", chunk[4:12])
    pos = end
    if chunk[:4] == b"IEND":
        ended = True
        break
if not ended or pos != len(png) or not dimensions or dimensions[0] != dimensions[1]:
    raise ValueError("Logo must be a complete square PNG")
uri = "data:image/png;base64," + base64.b64encode(png).decode("ascii")
if len(uri) > 12288:
    raise ValueError("Logo exceeds PLDMGR icon data URI size limit")
tag, elf_path, output = sys.argv[1:]
elf = pathlib.Path(elf_path)
if not re.fullmatch(r"v(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)(?:\.[1-9][0-9]*)?b", tag):
    raise ValueError("Invalid beta tag")
if elf.name != f"ps5saveplus_{tag}.elf":
    raise ValueError("ELF filename does not match release tag")
data = elf.read_bytes()
if not 64 <= len(data) <= 16 * 1024 * 1024:
    raise ValueError("ELF size exceeds update bounds")
repo = "https://github.com/jolissipo/PS5SavePlus/releases"
entry = {
    "id": "ps5saveplus", "name": "PS5Save+", "icon_key": "ps5saveplus",
    "filename": elf.name, "url": f"{repo}/download/{tag}/{elf.name}",
    "source": repo, "description": "Automatic save backups with a web dashboard",
    "version": tag, "size": len(data), "checksum": hashlib.sha256(data).hexdigest(),
    "last_update": datetime.date.today().isoformat(),
    "category": "Files & Saves", "author": "jolissipo",
    "details_url": "https://raw.githubusercontent.com/jolissipo/PS5SavePlus/main/README.md"
}
catalog = {
    "name": "PS5Save+ Repository",
    "icons_url": f"{repo}/latest/download/ps5saveplus.json",
    "payloads": [entry], "icons": {"ps5saveplus": uri}
}
pathlib.Path(output).write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
print(f"Verified PS5Save+ logo: {dimensions[0]}x{dimensions[1]}, {len(uri)} data URI characters")
