#!/usr/bin/env python3
"""Append a ReShade32.dll loader entrypoint shim to a 32-bit D3D9 proxy DLL.

This recreates the small .rsh bootstrap found in the user's ReShade-enabled
RE3 3DD DLL. It does not include ReShade binaries; it only loads a sibling
ReShade32.dll during process attach, then jumps to the DLL's previous entrypoint.
"""
from __future__ import annotations
import argparse
import struct
import sys
from pathlib import Path

IMAGE_FILE_DLL = 0x2000
IMAGE_SCN_CNT_CODE = 0x00000020
IMAGE_SCN_MEM_EXECUTE = 0x20000000
IMAGE_SCN_MEM_READ = 0x40000000
SECTION_CHARACTERISTICS = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ


def align(value: int, alignment: int) -> int:
    if alignment <= 0 or alignment & (alignment - 1):
        raise ValueError(f"Invalid PE alignment: {alignment}")
    return (value + alignment - 1) & ~(alignment - 1)


def c_string(blob: bytes, offset: int) -> str:
    end = blob.find(b"\0", offset)
    if end < 0:
        raise ValueError("Unterminated PE string")
    return blob[offset:end].decode("ascii", errors="strict")


def parse_pe(blob: bytes):
    if len(blob) < 0x100 or blob[:2] != b"MZ":
        raise ValueError("Not a valid PE file (missing MZ header)")
    peoff = struct.unpack_from("<I", blob, 0x3C)[0]
    if peoff + 24 > len(blob) or blob[peoff:peoff + 4] != b"PE\0\0":
        raise ValueError("Not a valid PE file (missing PE signature)")
    machine, nsections, _, _, _, opt_size, characteristics = struct.unpack_from("<HHIIIHH", blob, peoff + 4)
    opt = peoff + 24
    magic = struct.unpack_from("<H", blob, opt)[0]
    if machine != 0x14C or magic != 0x10B:
        raise ValueError(f"Expected a 32-bit x86 PE (machine=0x{machine:04x}, magic=0x{magic:04x})")
    if not (characteristics & IMAGE_FILE_DLL):
        raise ValueError("Input is not marked as a DLL")
    entry_rva = struct.unpack_from("<I", blob, opt + 16)[0]
    section_alignment = struct.unpack_from("<I", blob, opt + 32)[0]
    file_alignment = struct.unpack_from("<I", blob, opt + 36)[0]
    size_image = struct.unpack_from("<I", blob, opt + 56)[0]
    size_headers = struct.unpack_from("<I", blob, opt + 60)[0]
    import_rva, import_size = struct.unpack_from("<II", blob, opt + 96 + 8)
    sec_table = opt + opt_size
    sections = []
    for i in range(nsections):
        sh = sec_table + i * 40
        if sh + 40 > len(blob):
            raise ValueError("Truncated section table")
        name = blob[sh:sh + 8].split(b"\0", 1)[0].decode("ascii", errors="replace")
        vsize, va, raw_size, raw_ptr = struct.unpack_from("<IIII", blob, sh + 8)
        chars = struct.unpack_from("<I", blob, sh + 36)[0]
        sections.append({"name": name, "vsize": vsize, "va": va, "raw_size": raw_size,
                         "raw_ptr": raw_ptr, "chars": chars, "header": sh})

    def rva_to_offset(rva: int) -> int:
        if rva < size_headers:
            return rva
        for s in sections:
            span = max(s["vsize"], s["raw_size"])
            if s["va"] <= rva < s["va"] + span:
                delta = rva - s["va"]
                if delta >= s["raw_size"]:
                    raise ValueError(f"RVA 0x{rva:x} is in unbacked section data")
                return s["raw_ptr"] + delta
        raise ValueError(f"Could not map RVA 0x{rva:x} to file offset")

    return {
        "peoff": peoff, "opt": opt, "opt_size": opt_size, "nsections": nsections,
        "characteristics": characteristics, "entry_rva": entry_rva,
        "section_alignment": section_alignment, "file_alignment": file_alignment,
        "size_image": size_image, "size_headers": size_headers,
        "import_rva": import_rva, "import_size": import_size,
        "sec_table": sec_table, "sections": sections, "rva_to_offset": rva_to_offset,
    }


def exported_names(blob: bytes, pe: dict) -> set[str]:
    opt = pe["opt"]
    export_rva, export_size = struct.unpack_from("<II", blob, opt + 96)
    if not export_rva or export_size < 40:
        return set()
    off = pe["rva_to_offset"](export_rva)
    fields = struct.unpack_from("<IIHHIIIIIII", blob, off)
    number_of_names = fields[7]
    names_rva = fields[9]
    names_off = pe["rva_to_offset"](names_rva)
    result = set()
    for i in range(number_of_names):
        name_rva = struct.unpack_from("<I", blob, names_off + i * 4)[0]
        result.add(c_string(blob, pe["rva_to_offset"](name_rva)))
    return result

def find_loadlibrarya_iat(blob: bytes, pe: dict) -> int:
    if not pe["import_rva"]:
        raise ValueError("PE has no import directory")
    base = pe["rva_to_offset"](pe["import_rva"])
    max_desc = min(pe["import_size"] // 20 + 1, 4096)
    for i in range(max_desc):
        off = base + i * 20
        if off + 20 > len(blob):
            break
        oft, timestamp, chain, name_rva, first_thunk = struct.unpack_from("<IIIII", blob, off)
        if not (oft or timestamp or chain or name_rva or first_thunk):
            break
        dll_name = c_string(blob, pe["rva_to_offset"](name_rva)) if name_rva else ""
        lookup_rva = oft or first_thunk
        lookup_off = pe["rva_to_offset"](lookup_rva)
        index = 0
        while lookup_off + 4 * (index + 1) <= len(blob):
            thunk = struct.unpack_from("<I", blob, lookup_off + 4 * index)[0]
            if thunk == 0:
                break
            if not (thunk & 0x80000000):
                name_off = pe["rva_to_offset"](thunk)
                imported_name = c_string(blob, name_off + 2)
                if imported_name == "LoadLibraryA" and dll_name.lower() in ("kernel32.dll", "kernelbase.dll"):
                    return first_thunk + index * 4
            index += 1
    raise ValueError("Could not find LoadLibraryA in KERNEL32/KERNELBASE import table")


def add_shim(path: Path) -> None:
    original = path.read_bytes()
    pe = parse_pe(original)
    if b"ReShade32.dll\0" in original or any(s["name"] == ".rsh" for s in pe["sections"]):
        raise ValueError("A ReShade32 loader shim is already present; refusing to add a duplicate")
    if "Direct3DCreate9" not in exported_names(original, pe):
        raise ValueError("Input does not export Direct3DCreate9; refusing to patch a non-D3D9 proxy")
    load_iat_rva = find_loadlibrarya_iat(original, pe)
    new_section_va = align(max(s["va"] + max(s["vsize"], s["raw_size"]) for s in pe["sections"]), pe["section_alignment"])
    raw_ptr = align(len(original), pe["file_alignment"])
    virtual_size = 0x100
    raw_size = align(virtual_size, pe["file_alignment"])
    old_entry = pe["entry_rva"]

    # Position-independent bootstrap:
    #   if DLL_PROCESS_ATTACH: LoadLibraryA("ReShade32.dll")
    #   jump to the original DLL entrypoint.
    # call/pop obtains this stub's VA; subtracting (stub RVA + 0x0D) recovers
    # the module base, so the IAT call remains ASLR-safe.
    code = bytearray.fromhex("83 7C 24 08 01 75 1D 60 E8 00 00 00 00 5B 8D 83 1C 00 00 00 50 89 D9 81 E9")
    code += struct.pack("<I", new_section_va + 0x0D)
    code += b"\xFF\x91" + struct.pack("<I", load_iat_rva)
    code += b"\x61\xE9"
    code += struct.pack("<i", old_entry - (new_section_va + 0x29))
    if len(code) != 0x29:
        raise AssertionError(f"Unexpected bootstrap length: {len(code)}")
    code += b"ReShade32.dll\0"
    if len(code) > virtual_size:
        raise AssertionError("Bootstrap does not fit in the planned section")
    section_bytes = code + bytes(raw_size - len(code))

    sec_header = pe["sec_table"] + pe["nsections"] * 40
    if sec_header + 40 > pe["size_headers"] or sec_header + 40 > raw_ptr:
        raise ValueError("No room for an additional PE section header")
    if raw_ptr < len(original):
        raise AssertionError("Raw section pointer overlaps existing file data")

    out = bytearray(original)
    out.extend(bytes(raw_ptr - len(out)))
    out.extend(section_bytes)
    # Add .rsh section header.
    out[sec_header:sec_header + 8] = b".rsh\0\0\0\0"
    struct.pack_into("<IIIIIIHHI", out, sec_header + 8,
                     virtual_size, new_section_va, raw_size, raw_ptr,
                     0, 0, 0, 0, SECTION_CHARACTERISTICS)
    # Increase section count and set new entrypoint / image size.
    struct.pack_into("<H", out, pe["peoff"] + 6, pe["nsections"] + 1)
    struct.pack_into("<I", out, pe["opt"] + 16, new_section_va)
    struct.pack_into("<I", out, pe["opt"] + 56, align(new_section_va + virtual_size, pe["section_alignment"]))

    # Re-open and independently validate the emitted PE and bootstrap references.
    check = parse_pe(bytes(out))
    rsh = [s for s in check["sections"] if s["name"] == ".rsh"]
    if len(rsh) != 1 or check["entry_rva"] != new_section_va:
        raise ValueError("Post-build PE section/entrypoint validation failed")
    rsh_off = rsh[0]["raw_ptr"]
    stub = bytes(out[rsh_off:rsh_off + len(code)])
    if b"ReShade32.dll\0" not in stub or struct.unpack_from("<I", stub, 0x19)[0] != new_section_va + 0x0D:
        raise ValueError("Post-build ReShade loader validation failed")
    if struct.unpack_from("<I", stub, 0x1F)[0] != load_iat_rva:
        raise ValueError("Post-build LoadLibraryA IAT validation failed")
    jump_disp = struct.unpack_from("<i", stub, 0x25)[0]
    jump_target = new_section_va + 0x29 + jump_disp
    if jump_target != old_entry:
        raise ValueError("Post-build original-entrypoint jump validation failed")

    path.write_bytes(out)
    print(f"Added .rsh ReShade32.dll loader: IAT RVA=0x{load_iat_rva:x}, old entry=0x{old_entry:x}, new entry=0x{new_section_va:x}")
    print(f"Verified PE32 x86, {len(check['sections'])} sections, .rsh bootstrap and original entrypoint chain.")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("dll", type=Path)
    args = parser.parse_args()
    try:
        add_shim(args.dll)
    except Exception as exc:
        print(f"ReShade shim error: {exc}", file=sys.stderr)
        return 1
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
