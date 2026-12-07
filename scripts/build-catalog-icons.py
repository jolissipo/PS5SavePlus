#!/usr/bin/env python3
"""Build Payload Manager icon metadata from the existing notification artwork."""
import base64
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
pathlib.Path(sys.argv[1]).write_text(json.dumps({"icons": {"ps5saveplus": uri}}, indent=2) + "\n", encoding="utf-8")
print(f"Verified PS5Save+ logo: {dimensions[0]}x{dimensions[1]}, {len(uri)} data URI characters")
