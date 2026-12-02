"""Inspect synthetic Mach-O metadata without executing or disassembling it.

This independently written parser follows the public format contracts described
by Apple's mach-o, nlist and symtab_command documentation and public format
headers. Run-path expansion follows Apple's Dynamic Library Programming Topics:

* https://developer.apple.com/documentation/kernel/mach-o
* https://developer.apple.com/documentation/kernel/nlist
* https://developer.apple.com/documentation/kernel/symtab_command
* https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/DynamicLibraries/100-Articles/RunpathDependentLibraries.html

Only classic LC_SYMTAB symbols are decoded. Export tries, binding opcodes,
chained fixups and other unparsed metadata are explicitly reported. A symbol's
presence establishes neither successful loading nor implemented API behavior.
Dependency lookup is a direct, explicit-root filesystem check, not dyld emulation.
No environment search paths, host library fallback or shared-cache lookup occurs.
"""

from __future__ import annotations

import os
from pathlib import Path
import stat
import struct
from collections import deque


# Resource limits distinguish unsupported input size from malformed structure.
MAX_FILE_SIZE = 512 * 1024 * 1024
MAX_ARCHITECTURES = 128
MAX_LOAD_COMMANDS = 65536
MAX_SYMBOLS = 1000000

_THIN = {
    b"\xce\xfa\xed\xfe": ("<", 32),
    b"\xfe\xed\xfa\xce": (">", 32),
    b"\xcf\xfa\xed\xfe": ("<", 64),
    b"\xfe\xed\xfa\xcf": (">", 64),
}
_FAT = {
    b"\xca\xfe\xba\xbe": (">", 32),
    b"\xbe\xba\xfe\xca": ("<", 32),
    b"\xca\xfe\xba\xbf": (">", 64),
    b"\xbf\xba\xfe\xca": ("<", 64),
}
_CPU = {7: "i386", 0x1000007: "x86_64", 12: "arm", 0x100000C: "arm64",
        18: "ppc", 0x1000012: "ppc64", 0x200000C: "arm64_32"}
_COMMANDS = {
    1: "LC_SEGMENT", 2: "LC_SYMTAB", 0xB: "LC_DYSYMTAB",
    0xC: "LC_LOAD_DYLIB", 0xD: "LC_ID_DYLIB", 0xE: "LC_LOAD_DYLINKER",
    0xF: "LC_ID_DYLINKER", 0x80000018: "LC_LOAD_WEAK_DYLIB",
    0x19: "LC_SEGMENT_64", 0x1B: "LC_UUID", 0x8000001C: "LC_RPATH",
    0x1D: "LC_CODE_SIGNATURE", 0x1E: "LC_SEGMENT_SPLIT_INFO",
    0x8000001F: "LC_REEXPORT_DYLIB", 0x20: "LC_LAZY_LOAD_DYLIB",
    0x21: "LC_ENCRYPTION_INFO", 0x22: "LC_DYLD_INFO",
    0x80000022: "LC_DYLD_INFO_ONLY", 0x80000023: "LC_LOAD_UPWARD_DYLIB",
    0x24: "LC_VERSION_MIN_MACOSX", 0x25: "LC_VERSION_MIN_IPHONEOS",
    0x26: "LC_FUNCTION_STARTS", 0x80000028: "LC_MAIN", 0x29: "LC_DATA_IN_CODE",
    0x2B: "LC_DYLIB_CODE_SIGN_DRS", 0x2C: "LC_ENCRYPTION_INFO_64",
    0x2E: "LC_LINKER_OPTIMIZATION_HINT", 0x2F: "LC_VERSION_MIN_TVOS",
    0x30: "LC_VERSION_MIN_WATCHOS", 0x32: "LC_BUILD_VERSION",
    0x80000033: "LC_DYLD_EXPORTS_TRIE", 0x80000034: "LC_DYLD_CHAINED_FIXUPS",
}
_DYLIBS = {0xC: "load", 0x80000018: "weak", 0x8000001F: "reexport",
           0x20: "lazy", 0x80000023: "upward"}
_LINKEDIT = {0x1D, 0x1E, 0x26, 0x29, 0x2B, 0x2E, 0x80000033, 0x80000034}


class MachOError(ValueError):
    """A deterministic inspection error, with a file offset where applicable."""

    def __init__(self, code, message, offset=None):
        super().__init__(message)
        self.code = code
        self.message = message
        self.offset = offset

    def to_dict(self):
        result = {"code": self.code, "message": self.message}
        if self.offset is not None:
            result["offset"] = self.offset
        return result


def _architecture(cpu, subtype):
    base = _CPU.get(cpu, "cpu_0x%08x" % cpu)
    subtype &= 0xFFFFFF
    if base == "x86_64" and subtype == 8:
        return "x86_64h"
    if base == "x86_64" and subtype != 3:
        return "x86_64_subtype_%d" % subtype
    if base == "arm64" and subtype == 2:
        return "arm64e"
    return base


def _version(value):
    return "%d.%d.%d" % (value >> 16, (value >> 8) & 255, value & 255)


class _Slice:
    def __init__(self, data, offset, size):
        self.data, self.offset, self.size = data, offset, size
        self.endian = "<"

    def bounds(self, offset, size, what):
        if offset < 0 or size < 0 or offset > self.size or size > self.size - offset:
            raise MachOError("out_of_bounds", "%s exceeds its Mach-O slice" % what,
                             self.offset + offset)

    def unpack(self, fmt, offset, what):
        self.bounds(offset, struct.calcsize(self.endian + fmt), what)
        return struct.unpack_from(self.endian + fmt, self.data, self.offset + offset)

    def string(self, offset, end, what):
        self.bounds(offset, end - offset, what)
        start = self.offset + offset
        stop = self.data.find(b"\0", start, self.offset + end)
        if stop < 0:
            raise MachOError("unterminated_string", "%s is not NUL-terminated" % what, start)
        # Preserve non-UTF-8 filesystem/symbol bytes; json.dumps escapes surrogates.
        return self.data[start:stop].decode("utf-8", "surrogateescape")

    def header(self):
        self.bounds(0, 4, "magic")
        encoding = _THIN.get(self.data[self.offset:self.offset + 4])
        if encoding is None:
            raise MachOError("unsupported_format", "Slice is not a thin Mach-O image", self.offset)
        self.endian, bits = encoding
        values = self.unpack("8I" if bits == 64 else "7I", 0, "Mach-O header")
        _, cpu, subtype, filetype, ncmds, sizeofcmds, flags = values[:7]
        if bits == 64 and values[7] != 0:
            raise MachOError("invalid_reserved_field", "mach_header_64 reserved field is nonzero", self.offset + 28)
        header_size = 32 if bits == 64 else 28
        self.bounds(header_size, sizeofcmds, "load-command region")
        if ncmds > MAX_LOAD_COMMANDS:
            raise MachOError("resource_limit", "Too many load commands", self.offset + 16)
        if ncmds > sizeofcmds // 8:
            raise MachOError("invalid_command_count", "Load-command count cannot fit sizeofcmds",
                             self.offset + 16)
        return {"bits": bits, "byte_order": "little" if self.endian == "<" else "big",
                "cputype": cpu, "cpusubtype": subtype, "architecture": _architecture(cpu, subtype),
                "filetype": filetype, "ncmds": ncmds, "sizeofcmds": sizeofcmds,
                "flags": flags, "header_size": header_size}


def _slices(data):
    whole = _Slice(data, 0, len(data))
    whole.bounds(0, 4, "magic")
    magic = data[:4]
    if magic in _THIN:
        header = whole.header()
        return "thin", [{"offset": 0, "size": len(data), "alignment": None,
                         "cputype": header["cputype"], "cpusubtype": header["cpusubtype"],
                         "architecture": header["architecture"]}]
    if magic not in _FAT:
        raise MachOError("unsupported_format", "Not a supported Mach-O or universal image", 0)
    whole.endian, bits = _FAT[magic]
    count = whole.unpack("I", 4, "universal header")[0]
    if count == 0:
        raise MachOError("invalid_architecture_count", "Universal image contains no slices", 4)
    if count > MAX_ARCHITECTURES:
        raise MachOError("resource_limit", "Too many universal slices", 4)
    entry_size = 32 if bits == 64 else 20
    table_end = 8 + count * entry_size
    whole.bounds(8, count * entry_size, "universal architecture table")
    slices = []
    seen = set()
    for index in range(count):
        at = 8 + index * entry_size
        fields = whole.unpack("IIQQII" if bits == 64 else "5I", at, "universal slice")
        cpu, subtype, offset, size, alignment = fields[:5]
        if bits == 64 and fields[5] != 0:
            raise MachOError("invalid_reserved_field", "fat_arch_64 reserved field is nonzero", at + 28)
        if alignment >= bits or offset % (1 << alignment):
            raise MachOError("invalid_slice_alignment", "Universal slice alignment is invalid", at)
        if size < 4 or offset < table_end:
            raise MachOError("invalid_slice_range", "Universal slice overlaps headers or is empty", at)
        whole.bounds(offset, size, "universal slice")
        if (cpu, subtype) in seen:
            raise MachOError("duplicate_architecture", "Universal architecture appears twice", at)
        seen.add((cpu, subtype))
        header = _Slice(data, offset, size).header()
        if (cpu != header["cputype"] or
                (subtype & 0xFFFFFF) != (header["cpusubtype"] & 0xFFFFFF)):
            raise MachOError("architecture_mismatch", "Slice header disagrees with universal table", offset)
        slices.append({"offset": offset, "size": size, "alignment": alignment,
                       "cputype": cpu, "cpusubtype": subtype,
                       "architecture": _architecture(cpu, subtype)})
    ordered = sorted(slices, key=lambda item: item["offset"])
    for left, right in zip(ordered, ordered[1:]):
        if left["offset"] + left["size"] > right["offset"]:
            raise MachOError("overlapping_slices", "Universal slices overlap", right["offset"])
    return "fat%d" % bits, slices


def _command_size(reader, position, actual, minimum, exact=False):
    if actual < minimum or (exact and actual != minimum):
        raise MachOError("invalid_command_size", "Unexpected size for load command",
                         reader.offset + position)


def _segment(reader, position, command_size, is64):
    base, section_size = (72, 80) if is64 else (56, 68)
    _command_size(reader, position, command_size, base)
    fields = reader.unpack("II16sQQQQiiII" if is64 else "II16sIIIIiiII", position, "segment")
    _, _, name, address, vm_size, file_offset, file_size, _, _, count, flags = fields
    if base + count * section_size != command_size:
        raise MachOError("invalid_section_count", "Sections do not fit their segment command",
                         reader.offset + position)
    reader.bounds(file_offset, file_size, "segment file region")
    sections = []
    for index in range(count):
        at = position + base + index * section_size
        values = reader.unpack("16s16sQQ8I" if is64 else "16s16s9I", at, "section")
        section_name, segment_name, section_address, size, offset, alignment, reloc, nreloc, sflags = values[:9]
        if alignment >= (64 if is64 else 32):
            raise MachOError("invalid_section_alignment", "Section alignment exponent is invalid", reader.offset + at)
        # Zerofill sections occupy VM space but have no stored file bytes.
        if (sflags & 255) not in (1, 0xC, 0x12):
            reader.bounds(offset, size, "section data")
        reader.bounds(reloc, nreloc * 8, "section relocations")
        sections.append({"name": section_name.split(b"\0", 1)[0].decode("utf-8", "surrogateescape"),
                         "segment": segment_name.split(b"\0", 1)[0].decode("utf-8", "surrogateescape"),
                         "address": section_address, "size": size, "file_offset": offset,
                         "flags": sflags, "relocation_count": nreloc})
    return {"name": name.split(b"\0", 1)[0].decode("utf-8", "surrogateescape"),
            "address": address, "vm_size": vm_size, "file_offset": file_offset,
            "file_size": file_size, "flags": flags, "sections": sections}


def _symbols(reader, header, table, dependencies, section_count, commands_end, unsupported):
    result = {"source": "LC_SYMTAB", "present": table is not None, "count": 0,
              "imports": [], "exports": [], "common": [], "debug_symbols_skipped": 0,
              "local_symbols_skipped": 0, "private_symbols_skipped": 0, "complete": False,
              "limitations": ["Symbol presence does not establish API behavior or runtime resolution."]}
    if table is None:
        result["limitations"].append("No classic symbol table is present.")
        return result
    symoff, nsyms, stroff, strsize = table
    if nsyms > MAX_SYMBOLS:
        raise MachOError("resource_limit", "Too many classic symbols", reader.offset + symoff)
    entry_size = 16 if header["bits"] == 64 else 12
    reader.bounds(symoff, nsyms * entry_size, "symbol table")
    reader.bounds(stroff, strsize, "string table")
    if (nsyms and symoff < commands_end) or (strsize and stroff < commands_end):
        raise MachOError("overlapping_tables", "Symbol data overlaps the header/load commands", reader.offset + symoff)
    if nsyms and strsize and max(symoff, stroff) < min(symoff + nsyms * entry_size, stroff + strsize):
        raise MachOError("overlapping_tables", "Symbol and string tables overlap", reader.offset + symoff)

    def symbol_name(index):
        if index == 0:
            return ""
        if index >= strsize:
            raise MachOError("invalid_string_index", "Symbol name is outside the string table", reader.offset + stroff)
        return reader.string(stroff + index, stroff + strsize, "symbol name")

    for index in range(nsyms):
        at = symoff + index * entry_size
        string_index, kind, section, desc, value = reader.unpack(
            "IBBHQ" if header["bits"] == 64 else "IBBHI", at, "symbol")
        name = symbol_name(string_index)
        if kind & 0xE0:  # Debug/stab entries have a different interpretation.
            result["debug_symbols_skipped"] += 1
            continue
        symbol_type = kind & 0xE
        if symbol_type == 0xE and (section == 0 or section > section_count):
            raise MachOError("invalid_section_index", "Symbol references an absent section", reader.offset + at)
        if not kind & 1:
            result["local_symbols_skipped"] += 1
            continue
        item = {"name": name, "index": index, "type": symbol_type, "section": section,
                "value": value, "description": desc, "private_external": bool(kind & 0x10)}
        if symbol_type == 0 and value:
            item["size"] = value
            result["common"].append(item)
        elif symbol_type in (0, 0xC):
            ordinal = (desc >> 8) & 255 if header["flags"] & 0x80 else None
            library = None
            weak_library = False
            if ordinal is not None:
                special = {0: "self", 0xFE: "dynamic_lookup", 0xFF: "main_executable"}
                if ordinal in special:
                    library = special[ordinal]
                elif ordinal > len(dependencies):
                    raise MachOError("invalid_library_ordinal", "Symbol library ordinal exceeds dependencies", reader.offset + at)
                else:
                    library = dependencies[ordinal - 1]["name"]
                    weak_library = dependencies[ordinal - 1]["weak"]
            item.update(weak=bool(desc & 0x40), weak_library=weak_library,
                        library_ordinal=ordinal, library=library, prebound=symbol_type == 0xC)
            result["imports"].append(item)
        elif symbol_type in (2, 0xE, 0xA) and not kind & 0x10:
            item["weak_definition"] = bool(desc & 0x80)
            if symbol_type == 0xA:
                item["alias_of"] = symbol_name(value)
            result["exports"].append(item)
        elif symbol_type not in (2, 0xE, 0xA):
            unsupported.append({"feature": "symbol_type", "value": symbol_type, "symbol_index": index})
        else:
            result["private_symbols_skipped"] += 1
    result["count"] = nsyms
    result["complete"] = not unsupported and not (header["flags"] & 0x04000000)
    if unsupported:
        result["limitations"].append("Other metadata is not decoded; classic tables may not describe all runtime imports/exports.")
    if header["flags"] & 0x04000000:
        result["limitations"].append("MH_NLIST_OUTOFSYNC_WITH_DYLDINFO says the classic table is not authoritative.")
    return result


def _inspect_slice(data, selected):
    reader = _Slice(data, selected["offset"], selected["size"])
    header = reader.header()
    result = {"header": header, "load_commands": [], "dependencies": [], "rpaths": [],
              "install_name": None, "segments": [], "unsupported": [], "warnings": []}
    table = dynamic_table = None
    position = header["header_size"]
    end = position + header["sizeofcmds"]
    for index in range(header["ncmds"]):
        if position + 8 > end:
            raise MachOError("invalid_command_count", "Load command extends beyond sizeofcmds", reader.offset + position)
        command, size = reader.unpack("II", position, "load command")
        if size < 8 or size % (8 if header["bits"] == 64 else 4) or size > end - position:
            raise MachOError("invalid_command_size", "Load command size or alignment is invalid", reader.offset + position)
        name = _COMMANDS.get(command, "LC_0x%08x" % command)
        record = {"command": name, "value": command, "size": size,
                  "offset": reader.offset + position, "required_by_dyld": bool(command & 0x80000000)}
        result["load_commands"].append(record)
        if command in _DYLIBS or command == 0xD:
            _command_size(reader, position, size, 24)
            string_offset, timestamp, current, compatibility = reader.unpack("4I", position + 8, "dylib command")
            if string_offset < 24 or string_offset >= size:
                raise MachOError("invalid_string_offset", "Dylib name overlaps fixed fields or lies outside command", reader.offset + position)
            library = reader.string(position + string_offset, position + size, "dylib name")
            if not library:
                raise MachOError("invalid_dylib_name", "Dylib install name is empty", reader.offset + position)
            record["name"] = library
            if command == 0xD:
                if result["install_name"] is not None:
                    raise MachOError("duplicate_command", "More than one LC_ID_DYLIB", reader.offset + position)
                result["install_name"] = library
            else:
                result["dependencies"].append({"name": library, "command": name, "kind": _DYLIBS[command],
                    "ordinal": len(result["dependencies"]) + 1, "weak": command == 0x80000018,
                    "reexport": command == 0x8000001F, "timestamp": timestamp,
                    "current_version": _version(current), "compatibility_version": _version(compatibility)})
        elif command in (0x8000001C, 0xE, 0xF):
            _command_size(reader, position, size, 12)
            string_offset = reader.unpack("I", position + 8, "string command")[0]
            if string_offset < 12 or string_offset >= size:
                raise MachOError("invalid_string_offset", "Load-command string offset is invalid", reader.offset + position)
            value = reader.string(position + string_offset, position + size, "load-command string")
            record["path"] = value
            if command == 0x8000001C:
                result["rpaths"].append(value)
        elif command == 2:
            _command_size(reader, position, size, 24, exact=True)
            if table is not None:
                raise MachOError("duplicate_command", "More than one LC_SYMTAB", reader.offset + position)
            table = reader.unpack("4I", position + 8, "symbol table command")
        elif command == 0xB:
            _command_size(reader, position, size, 80, exact=True)
            if dynamic_table is not None:
                raise MachOError("duplicate_command", "More than one LC_DYSYMTAB", reader.offset + position)
            dynamic_table = reader.unpack("18I", position + 8, "dynamic symbol table command")
            # Validate stored auxiliary tables even though their contents are not interpreted.
            for pair, width in zip(range(6, 18, 2), (8, 56 if header["bits"] == 64 else 52, 4, 4, 8, 8)):
                offset, count = dynamic_table[pair:pair + 2]
                reader.bounds(offset, count * width, "dynamic symbol auxiliary table")
                if count:
                    result["unsupported"].append({"feature": "dynamic_symbol_auxiliary_table", "table_index": pair // 2,
                                                  "offset": offset, "count": count})
        elif command in (1, 0x19):
            if (command == 0x19) != (header["bits"] == 64):
                raise MachOError("invalid_segment_width", "Segment command does not match header width", reader.offset + position)
            segment = _segment(reader, position, size, command == 0x19)
            result["segments"].append(segment)
            if any(section["relocation_count"] for section in segment["sections"]):
                result["unsupported"].append({"feature": "section_relocations", "command": name})
        elif command in (0x22, 0x80000022):
            _command_size(reader, position, size, 48, exact=True)
            fields = reader.unpack("10I", position + 8, "dyld info")
            for pair, feature in enumerate(("dyld_rebase_opcodes", "dyld_bind_opcodes", "dyld_weak_bind_opcodes",
                                            "dyld_lazy_bind_opcodes", "export_trie")):
                offset, length = fields[pair * 2:pair * 2 + 2]
                reader.bounds(offset, length, feature)
                if length:
                    result["unsupported"].append({"feature": feature, "command": name, "offset": offset, "size": length})
        elif command in _LINKEDIT:
            _command_size(reader, position, size, 16, exact=True)
            offset, length = reader.unpack("II", position + 8, "linkedit data")
            reader.bounds(offset, length, name)
            record.update(data_offset=offset, data_size=length)
            result["unsupported"].append({"feature": name, "offset": offset, "size": length})
        elif command == 0x1B:
            _command_size(reader, position, size, 24, exact=True)
            record["uuid"] = data[reader.offset + position + 8:reader.offset + position + 24].hex()
        elif command == 0x80000028:
            _command_size(reader, position, size, 24, exact=True)
            entry, stack = reader.unpack("QQ", position + 8, "entry point")
            reader.bounds(entry, 0, "entry point offset")
            record.update(entry_offset=entry, stack_size=stack)
        elif command in (0x24, 0x25, 0x2F, 0x30):
            _command_size(reader, position, size, 16, exact=True)
            minimum, sdk = reader.unpack("II", position + 8, "minimum OS")
            record.update(minimum_os=_version(minimum), sdk=_version(sdk))
        elif command == 0x32:
            _command_size(reader, position, size, 24)
            platform, minimum, sdk, count = reader.unpack("4I", position + 8, "build version")
            if 24 + count * 8 != size:
                raise MachOError("invalid_command_size", "Build tool records do not fit command", reader.offset + position)
            record.update(platform=platform, minimum_os=_version(minimum), sdk=_version(sdk), tools=[])
            for tool in range(count):
                tool_id, version = reader.unpack("II", position + 24 + tool * 8, "build tool")
                record["tools"].append({"tool": tool_id, "version": _version(version)})
        elif command in (0x21, 0x2C):
            _command_size(reader, position, size, 24 if command == 0x2C else 20, exact=True)
            offset, length, crypt_id = reader.unpack("3I", position + 8, "encryption metadata")
            reader.bounds(offset, length, "encrypted data")
            record.update(data_offset=offset, data_size=length, crypt_id=crypt_id)
            if crypt_id:
                result["unsupported"].append({"feature": "encrypted_payload", "command": name})
        else:
            result["unsupported"].append({"feature": "load_command", "command": name,
                                          "required_by_dyld": record["required_by_dyld"]})
        position += size
    if position != end:
        raise MachOError("invalid_command_count", "sizeofcmds contains bytes outside the declared commands", reader.offset + position)
    if dynamic_table is not None:
        if table is None:
            raise MachOError("missing_symbol_table", "LC_DYSYMTAB has no LC_SYMTAB")
        for pair in range(0, 6, 2):
            first, count = dynamic_table[pair:pair + 2]
            if first > table[1] or count > table[1] - first:
                raise MachOError("invalid_symbol_range", "Dynamic symbol range exceeds LC_SYMTAB")
    result["symbols"] = _symbols(reader, header, table, result["dependencies"],
                                  sum(len(seg["sections"]) for seg in result["segments"]), end,
                                  result["unsupported"])
    return result


def inspect_macho(path, arch="x86_64"):
    """Return JSON-safe metadata, raising MachOError for invalid/unsupported input.

    An explicit architecture must be present. ``auto`` or None prefers a generic
    x86_64 slice and otherwise selects the first slice. Other universal slices
    receive header/bounds checks only. No file contents are executed.
    """
    path = Path(path)
    try:
        # Nonblocking open lets us reject FIFOs/devices without waiting for a
        # producer. It does not change reads from the regular files accepted here.
        with os.fdopen(os.open(path, os.O_RDONLY | os.O_NONBLOCK), "rb") as handle:
            info = os.fstat(handle.fileno())
            if not stat.S_ISREG(info.st_mode):
                raise MachOError("unsupported_input", "Inspection requires a regular file")
            if info.st_size > MAX_FILE_SIZE:
                raise MachOError("resource_limit", "Mach-O input exceeds the file-size limit")
            data = handle.read(MAX_FILE_SIZE + 1)
    except OSError as error:
        raise MachOError("io_error", str(error)) from error
    if len(data) > MAX_FILE_SIZE:
        raise MachOError("resource_limit", "Mach-O input exceeds the file-size limit")
    container, slices = _slices(data)
    if arch is None or arch == "auto":
        selected = next((item for item in slices if item["architecture"] == "x86_64"), slices[0])
    else:
        selected = next((item for item in slices if item["architecture"] == arch), None)
        if selected is None:
            raise MachOError("architecture_unavailable", "Requested architecture %r is absent; available: %s" %
                             (arch, ", ".join(item["architecture"] for item in slices)))
    result = _inspect_slice(data, selected)
    result.update(format="Mach-O", container=container, path=str(path), file_size=len(data),
                  architectures=slices, selected_slice=dict(selected),
                  unselected_slices_validation="headers_and_bounds_only")
    return result


def _guest_path(value):
    if not isinstance(value, str) or not value.startswith("/") or "\0" in value:
        raise MachOError("invalid_dependency_path", "A guest path must be absolute and contain no NUL")
    components = []
    for part in value.split("/"):
        if not part or part == ".":
            continue
        if part == "..":
            if not components:
                raise MachOError("dependency_path_escape", "Path traverses above the explicit guest root")
            components.pop()
        else:
            components.append(part)
    # Retain the conservative lexical escape check, but do not discard parents:
    # a preceding symlink must be followed before interpreting its next '..'.
    # https://docs.python.org/3/library/os.path.html#os.path.normpath
    return value


def _expand_path(name, loader, executable):
    for token, origin in (("@loader_path", loader), ("@executable_path", executable)):
        if name == token or name.startswith(token + "/"):
            directory = origin.rsplit("/", 1)[0] or "/"
            return _guest_path(directory + "/" + name[len(token):].lstrip("/"))
    if name.startswith("/"):
        return _guest_path(name)
    raise MachOError("unsupported_install_name", "Relative or unrecognized install name needs additional loader context")


def _probe_in_root(root, guest):
    """Follow guest symlinks via directory descriptors, never host-root links."""
    try:
        root_fd = os.open(root, os.O_RDONLY | os.O_DIRECTORY)
    except OSError as error:
        return {"status": "blocked", "reason": "filesystem_error", "errno": error.errno}
    directories = [root_fd]
    pending = deque(guest.lstrip("/").split("/"))
    names = []
    links = 0
    try:
        while pending:
            part = pending.popleft()
            if not part or part == ".":
                continue
            if part == "..":
                if len(directories) == 1:
                    raise MachOError("dependency_path_escape", "Path traverses above the explicit guest root")
                os.close(directories.pop())
                names.pop()
                continue
            item = os.stat(part, dir_fd=directories[-1], follow_symlinks=False)
            if stat.S_ISLNK(item.st_mode):
                links += 1
                if links > 40:
                    return {"status": "blocked", "reason": "symlink_limit"}
                target = os.readlink(part, dir_fd=directories[-1])
                if target.startswith("/"):
                    while len(directories) > 1:
                        os.close(directories.pop())
                    names.clear()
                # Expand in lookup order, including any links before '..'.
                # Parents use saved guest descriptors, never host '..' lookup.
                pending.extendleft(reversed(target.split("/")))
                continue
            names.append(part)
            if pending:
                if not stat.S_ISDIR(item.st_mode):
                    return {"status": "missing", "reason": "not_a_directory"}
                next_fd = os.open(part, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW,
                                  dir_fd=directories[-1])
                directories.append(next_fd)
            elif stat.S_ISREG(item.st_mode):
                return {"status": "resolved", "resolved_path": str(root.joinpath(*names)),
                        "resolved_guest_path": "/" + "/".join(names)}
        return {"status": "missing", "reason": "not_a_regular_file"}
    except FileNotFoundError:
        return {"status": "missing", "reason": "not_found"}
    except MachOError as error:
        return {"status": "blocked", "reason": error.code}
    except OSError as error:
        return {"status": "blocked", "reason": "filesystem_error", "errno": error.errno}
    finally:
        for descriptor in reversed(directories):
            os.close(descriptor)


def resolve_dependency(name, *, root, loader_path, executable_path, rpaths=()):
    """Resolve one install name inside root using guest absolute context paths.

    Returned candidates are evidence of file presence only. Absolute symlink
    targets are interpreted inside the guest root; relative symlink traversal
    above that root is refused. Run-path order is preserved. This helper does
    not infer inherited run paths, DYLD overrides, closures or shared caches.
    """
    if not isinstance(name, str) or not name or "\0" in name:
        raise MachOError("invalid_dependency_path", "Install name must be a nonempty string without NUL")
    try:
        root = Path(root).resolve()
        if not root.is_dir():
            raise MachOError("invalid_root", "Dependency root is not a directory")
    except (OSError, RuntimeError) as error:
        raise MachOError("invalid_root", "Dependency root cannot be resolved") from error
    loader, executable = _guest_path(loader_path), _guest_path(executable_path)
    if rpaths is None or isinstance(rpaths, (str, bytes)):
        raise MachOError("invalid_rpaths", "rpaths must be a sequence of path strings")
    rpaths = list(rpaths)
    if any(not isinstance(item, str) for item in rpaths):
        raise MachOError("invalid_rpaths", "Run paths must be strings")
    paths = []
    errors = []
    if name.startswith("@rpath/"):
        for rpath in rpaths:
            try:
                base = _expand_path(rpath, loader, executable)
                paths.append(_guest_path(base + "/" + name[len("@rpath/"):]))
            except MachOError as error:
                errors.append({"rpath": rpath, "reason": error.code})
    else:
        try:
            paths.append(_expand_path(name, loader, executable))
        except MachOError as error:
            errors.append({"reason": error.code})
    result = {"name": name, "status": "unresolved", "resolved_path": None,
              "candidates": [], "expansion_errors": errors,
              "limitations": ["Direct filesystem lookup only; file presence does not prove loadability or API behavior.",
                              "No inherited run-path stack, environment overrides or shared-cache lookup."]}
    for guest in dict.fromkeys(paths):
        candidate = {"guest_path": guest, "host_path": str(root / guest.lstrip("/"))}
        candidate.update(_probe_in_root(root, guest))
        result["candidates"].append(candidate)
        if candidate["status"] == "resolved":
            result.update(status="resolved", resolved_path=candidate["resolved_path"],
                          resolved_guest_path=candidate["resolved_guest_path"])
            return result
    if any(candidate["status"] == "blocked" for candidate in result["candidates"]):
        result["status"] = "blocked"
    elif paths:
        result["status"] = "missing"
    elif errors:
        result["status"] = "unsupported"
    else:
        result["reason"] = "no_run_paths"
    return result


def resolve_dependencies(report, *, root, loader_path, executable_path):
    """Resolve the selected slice's direct dependencies, retaining weak status."""
    results = []
    for dependency in report.get("dependencies", []):
        item = resolve_dependency(dependency["name"], root=root, loader_path=loader_path,
                                  executable_path=executable_path, rpaths=report.get("rpaths", []))
        item.update(weak=dependency["weak"], required=not dependency["weak"],
                    reexport=dependency.get("reexport", False))
        results.append(item)
    return results
