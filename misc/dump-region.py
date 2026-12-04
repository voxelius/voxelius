#!/usr/bin/env python3

"""
Dump the header and the slot table of a region file.

The container layout is documented in the engine docs; this script mirrors it
byte for byte so a save can be checked without launching the server.

    python misc/dump-region.py build/test-user/save/world/chunk/R000000000000000000000000.zvox
    python misc/dump-region.py build/test-user/save/world/slice/R0000000000000000.zcol --slots
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

HEADER_SIZE = 32
TABLE_ENTRY_SIZE = 32

COMPRESSION_NONE = 0
COMPRESSION_MINIZ = 1

COMPRESSION_NAMES = {
    COMPRESSION_NONE: "none",
    COMPRESSION_MINIZ: "miniz",
}

MAGIC_NAMES = {
    0x584F565A: "ZVOX",
    0x544E455A: "ZENT",
    0x4C4F435A: "ZCOL",
}

SLOT_ALIGNMENT = 4
CRC64_POLYNOMIAL = 0x42F0E1EBA9EA3693
CRC64_MASK = 0xFFFFFFFFFFFFFFFF


def make_crc64_table() -> list[int]:
    table: list[int] = []
    for index in range(256):
        value = index << 56
        for _ in range(8):
            if value & (1 << 63):
                value = ((value << 1) ^ CRC64_POLYNOMIAL) & CRC64_MASK
            else:
                value = (value << 1) & CRC64_MASK
        table.append(value)
    return table


CRC64_TABLE = make_crc64_table()


def crc64(data: bytes, combine: int = 0) -> int:
    for byte in data:
        index = ((combine >> 56) ^ byte) & 0xFF
        combine = CRC64_TABLE[index] ^ ((combine << 8) & CRC64_MASK)
    return combine


def parse_header(data: bytes) -> dict[str, int]:
    fields = struct.unpack_from("<IHHIIIIQ", data, 0)
    return {
        "magic": fields[0],
        "format_version": fields[1],
        "slot_count": fields[2],
        "table_offset": fields[3],
        "used_slots": fields[4],
        "flags": fields[5],
        "reserved": fields[6],
        "checksum": fields[7],
    }


def parse_entry(data: bytes, index: int) -> dict[str, int]:
    offset = HEADER_SIZE + index * TABLE_ENTRY_SIZE
    fields = struct.unpack_from("<IIIIIIQ", data, offset)
    return {
        "slot": fields[0],
        "version": fields[1],
        "offset": fields[2],
        "size": fields[3],
        "uncompressed_size": fields[4],
        "compression": fields[5],
        "checksum": fields[6],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Dump a region file.")
    parser.add_argument("path", type=Path)
    parser.add_argument("--slots", action="store_true", help="list every slot")
    parser.add_argument("--limit", type=int, default=16, help="slots shown without --slots")
    arguments = parser.parse_args()

    data = arguments.path.read_bytes()
    problems: list[str] = []

    if len(data) < HEADER_SIZE:
        print(f"{arguments.path}: {len(data)} bytes, shorter than the header")
        return 1

    header = parse_header(data)
    magic_name = MAGIC_NAMES.get(header["magic"], f"0x{header['magic']:08X}")

    print(f"file: {arguments.path}")
    print(f"size: {len(data)}")
    print(f"magic: {magic_name}")
    print(f"format version: {header['format_version']}")
    print(f"slots: {header['slot_count']}")
    print(f"table offset: {header['table_offset']}")
    print(f"used slots: {header['used_slots']}")

    if header["magic"] not in MAGIC_NAMES:
        problems.append("unknown magic")
    if header["table_offset"] != HEADER_SIZE:
        problems.append(f"table offset is {header['table_offset']}, expected {HEADER_SIZE}")

    header_checksum = crc64(data[: HEADER_SIZE - 8])
    if header_checksum != header["checksum"]:
        problems.append(f"header crc is 0x{header_checksum:016X}, stored 0x{header['checksum']:016X}")
    else:
        print("header crc: ok")

    stored_total = 0
    raw_total = 0
    seen: set[int] = set()

    for index in range(header["used_slots"]):
        entry = parse_entry(data, index)
        slot = entry["slot"]
        end = entry["offset"] + entry["size"]

        if slot >= header["slot_count"]:
            problems.append(f"slot {slot} is out of range")
        if slot in seen:
            problems.append(f"slot {slot} is listed twice")
        if entry["offset"] % SLOT_ALIGNMENT:
            problems.append(f"slot {slot} offset {entry['offset']} is not aligned")
        if end > len(data):
            problems.append(f"slot {slot} ends at {end}, past the file")
        if entry["compression"] not in COMPRESSION_NAMES:
            problems.append(f"slot {slot} uses unknown compression {entry['compression']}")

        seen.add(slot)
        stored_total += entry["size"]
        raw_total += entry["uncompressed_size"]

        slot_checksum = crc64(data[entry["offset"] : end])
        if slot_checksum != entry["checksum"]:
            problems.append(f"slot {slot} crc mismatch")

        show = arguments.slots or index < arguments.limit
        if show:
            print(
                f"slot {slot}: version {entry['version']}, offset {entry['offset']}, "
                f"size {entry['size']}, raw {entry['uncompressed_size']}, "
                f"compression {COMPRESSION_NAMES.get(entry['compression'], '?')}"
            )

    if not arguments.slots and header["used_slots"] > arguments.limit:
        print(f"({header['used_slots'] - arguments.limit} more slots, use --slots)")

    if stored_total:
        ratio = 100.0 * stored_total / raw_total
        print(f"payload: {stored_total} stored, {raw_total} raw ({ratio:.1f}%)")

    for problem in problems:
        print(f"problem: {problem}", file=sys.stderr)

    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
