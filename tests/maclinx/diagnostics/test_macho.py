"""Contract tests built from independent bytes, never application binaries.

Run on Linux with:
    python3 -m unittest discover -s tests/maclinx/diagnostics -p 'test_macho.py' -v

Fixtures describe Mach-O file metadata only; no instruction stream is generated.
The public format references are recorded in diagnostics/macho.py.
"""

import importlib.util
import json
import os
from pathlib import Path
import random
import struct
import tempfile
import unittest
from unittest import mock


REPO = Path(__file__).resolve().parents[3]
SPEC = importlib.util.spec_from_file_location(
    "maclinx_macho", REPO / "tools/compatibility/diagnostics/macho.py")
macho = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(macho)


def thin(commands=(), payload=b"", bits=64, endian="<", cpu=None, subtype=3,
         flags=0x80, filetype=2):
    if cpu is None:
        cpu = 0x01000007 if bits == 64 else 7
    fields = [0xFEEDFACF if bits == 64 else 0xFEEDFACE, cpu, subtype,
              filetype, len(commands), sum(map(len, commands)), flags]
    if bits == 64:
        fields.append(0)
    return struct.pack(endian + "I" * len(fields), *fields) + b"".join(commands) + payload


def string_command(command, name, endian="<", bits=64):
    value = name.encode() + b"\0"
    fixed = 24 if command in (0xC, 0xD, 0x80000018, 0x8000001F, 0x20, 0x80000023) else 12
    alignment = 8 if bits == 64 else 4
    size = (fixed + len(value) + alignment - 1) // alignment * alignment
    fields = [command, size, fixed]
    if fixed == 24:
        fields.extend([7, 0x020304, 0x010000])
    return struct.pack(endian + "I" * len(fields), *fields) + value + bytes(size - fixed - len(value))


def symbols(entries, commands=(), bits=64, endian="<", **header):
    strings = bytearray(b"\0")
    records = bytearray()

    def append(value):
        index = len(strings)
        strings.extend(value.encode() + b"\0")
        return index

    for name, kind, section, description, value in entries:
        name_index = append(name)
        if isinstance(value, str):
            value = append(value)
        records.extend(struct.pack(endian + ("IBBHQ" if bits == 64 else "IBBHI"),
                                   name_index, kind, section, description, value))
    offset = (32 if bits == 64 else 28) + sum(map(len, commands)) + 24
    table = struct.pack(endian + "6I", 2, 24, offset, len(entries), offset + len(records), len(strings))
    return thin([*commands, table], bytes(records + strings), bits, endian, **header)


def universal(images, bits=32, endian=">"):
    """images contains (cputype, cpusubtype, independently built image) tuples."""
    entry_size = 32 if bits == 64 else 20
    offset = (8 + entry_size * len(images) + 7) // 8 * 8
    table = bytearray()
    payload = bytearray(offset - 8 - entry_size * len(images))
    for cpu, subtype, image in images:
        fields = (cpu, subtype, offset, len(image), 3)
        if bits == 64:
            table.extend(struct.pack(endian + "IIQQII", *fields, 0))
        else:
            table.extend(struct.pack(endian + "5I", *fields))
        payload.extend(image)
        padding = (-len(image)) % 8
        payload.extend(bytes(padding))
        offset += len(image) + padding
    magic = 0xCAFEBABF if bits == 64 else 0xCAFEBABE
    return struct.pack(endian + "II", magic, len(images)) + table + payload


def replace_u32(data, offset, value, endian="<"):
    result = bytearray(data)
    struct.pack_into(endian + "I", result, offset, value)
    return bytes(result)


class MachOInspection(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.directory = Path(self.temporary.name)
        self.addCleanup(self.temporary.cleanup)

    def inspect(self, data, arch="x86_64"):
        path = self.directory / "synthetic.macho"
        path.write_bytes(data)
        result = macho.inspect_macho(path, arch)
        # A report must be serializable before a CLI or CI reporter can consume it.
        json.dumps(result)
        return result

    def error(self, data, code, arch="x86_64"):
        with self.assertRaises(macho.MachOError) as caught:
            self.inspect(data, arch)
        self.assertEqual(caught.exception.code, code)
        json.dumps(caught.exception.to_dict())

    def test_thin_widths_and_byte_orders(self):
        for bits, endian, cpu, arch in ((32, "<", 7, "i386"), (32, ">", 18, "ppc"),
                                        (64, "<", 0x1000007, "x86_64"),
                                        (64, ">", 0x1000012, "ppc64")):
            with self.subTest(bits=bits, endian=endian):
                report = self.inspect(thin(bits=bits, endian=endian, cpu=cpu), arch)
                self.assertEqual(report["header"]["bits"], bits)
                self.assertEqual(report["header"]["byte_order"], "little" if endian == "<" else "big")
                self.assertFalse(report["symbols"]["complete"])

    def test_fat32_and_fat64_selection_in_both_orders(self):
        first = thin(bits=32)
        second = symbols([("_chosen", 3, 0, 0, 55)])
        for bits in (32, 64):
            for endian in ("<", ">"):
                with self.subTest(bits=bits, endian=endian):
                    data = universal([(7, 3, first), (0x1000007, 3, second)], bits, endian)
                    report = self.inspect(data)
                    self.assertEqual(report["container"], "fat%d" % bits)
                    self.assertEqual(report["selected_slice"]["architecture"], "x86_64")
                    self.assertEqual(report["symbols"]["exports"][0]["name"], "_chosen")
                    self.assertEqual(self.inspect(data, "i386")["header"]["bits"], 32)
                    self.assertEqual(self.inspect(data, "auto")["header"]["architecture"], "x86_64")

    def test_explicit_architecture_never_falls_back(self):
        self.error(thin(bits=32), "architecture_unavailable")
        report = self.inspect(thin(bits=32), "auto")
        self.assertEqual(report["selected_slice"]["architecture"], "i386")

    def test_x86_64h_is_not_silently_generic_x86_64(self):
        self.error(thin(subtype=8), "architecture_unavailable")
        self.assertEqual(self.inspect(thin(subtype=8), "x86_64h")["header"]["architecture"], "x86_64h")

    def test_dependencies_versions_install_name_and_runpaths(self):
        commands = [string_command(0xD, "@rpath/My.dylib"),
                    string_command(0xC, "/usr/lib/required.dylib"),
                    string_command(0x80000018, "@rpath/optional.dylib"),
                    string_command(0x8000001F, "@loader_path/reexport.dylib"),
                    string_command(0x20, "/usr/lib/lazy.dylib"),
                    string_command(0x80000023, "/usr/lib/upward.dylib"),
                    string_command(0x8000001C, "@executable_path/../Frameworks")]
        report = self.inspect(thin(commands))
        self.assertEqual(report["install_name"], "@rpath/My.dylib")
        self.assertEqual(len(report["dependencies"]), 5)
        self.assertEqual([d["ordinal"] for d in report["dependencies"]], [1, 2, 3, 4, 5])
        self.assertTrue(report["dependencies"][1]["weak"])
        self.assertTrue(report["dependencies"][2]["reexport"])
        self.assertEqual(report["dependencies"][0]["current_version"], "2.3.4")
        self.assertEqual(report["rpaths"], ["@executable_path/../Frameworks"])

    def test_classic_symbols_weak_imports_aliases_common_and_private(self):
        commands = [string_command(0xC, "/usr/lib/base.dylib"),
                    string_command(0x80000018, "/usr/lib/optional.dylib")]
        data = symbols([("_strong", 1, 0, 0x100, 0), ("_weak", 1, 0, 0x140, 0),
                        ("_optional_library", 1, 0, 0x200, 0), ("_export", 3, 0, 0x80, 42),
                        ("_private", 0x13, 0, 0, 7), ("_local", 2, 0, 0, 8),
                        ("_debug", 0xE0, 0, 0, 9), ("_common", 1, 0, 0, 16),
                        ("_alias", 0xB, 0, 0, "_target")], commands, filetype=1)
        table = self.inspect(data)["symbols"]
        self.assertEqual([s["name"] for s in table["imports"]], ["_strong", "_weak", "_optional_library"])
        self.assertFalse(table["imports"][0]["weak"])
        self.assertTrue(table["imports"][1]["weak"])
        self.assertTrue(table["imports"][2]["weak_library"])
        self.assertEqual(table["imports"][0]["library"], "/usr/lib/base.dylib")
        self.assertEqual([s["name"] for s in table["exports"]], ["_export", "_alias"])
        self.assertTrue(table["exports"][0]["weak_definition"])
        self.assertEqual(table["exports"][1]["alias_of"], "_target")
        self.assertEqual(table["common"][0]["size"], 16)
        self.assertEqual(table["debug_symbols_skipped"], 1)
        self.assertEqual(table["local_symbols_skipped"], 1)
        self.assertEqual(table["private_symbols_skipped"], 1)
        self.assertTrue(table["complete"])

    def test_big_endian_32_bit_symbol_table(self):
        data = symbols([("_public", 3, 0, 0, 0x12345678), ("_missing", 1, 0, 0x40, 0)],
                       bits=32, endian=">", cpu=18)
        table = self.inspect(data, "ppc")["symbols"]
        self.assertEqual(table["exports"][0]["value"], 0x12345678)
        self.assertTrue(table["imports"][0]["weak"])

    def test_special_and_flat_namespace_ordinals(self):
        data = symbols([("_main", 1, 0, 0xFF00, 0), ("_dynamic", 1, 0, 0xFE00, 0)])
        imports = self.inspect(data)["symbols"]["imports"]
        self.assertEqual([s["library"] for s in imports], ["main_executable", "dynamic_lookup"])
        flat = self.inspect(symbols([("_flat", 1, 0, 0x900, 0)], flags=0))["symbols"]["imports"]
        self.assertIsNone(flat[0]["library_ordinal"])

    def test_zerofill_section_has_no_file_payload(self):
        segment = struct.pack("<II16sQQQQiiII", 0x19, 152, b"__DATA", 4096, 16, 0, 0, 3, 3, 1, 0)
        section = struct.pack("<16s16sQQ8I", b"__bss", b"__DATA", 4096, 16, 0, 3, 0, 0, 1, 0, 0, 0)
        report = self.inspect(symbols([("_bss", 0xF, 1, 0, 4096)], [segment + section]))
        self.assertEqual(report["symbols"]["exports"][0]["section"], 1)
        self.assertEqual(report["segments"][0]["sections"][0]["name"], "__bss")

    def test_modern_payloads_are_explicitly_unsupported(self):
        for command in (0x80000033, 0x80000034):
            with self.subTest(command=command):
                payload = struct.pack("<4I", command, 16, 48, 1)
                report = self.inspect(thin([payload], b"\0"))
                self.assertFalse(report["symbols"]["complete"])
                self.assertEqual(report["unsupported"][0]["offset"], 48)

    def test_bind_stream_marks_existing_classic_table_incomplete(self):
        # The bind stream is one metadata byte after the ordinary symbol table.
        command = struct.pack("<12I", 0x80000022, 48, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0)
        data = symbols([("_classic", 3, 0, 0, 1)], [command])
        data = replace_u32(data, 32 + 16, len(data)) + b"\0"
        report = self.inspect(data)
        self.assertEqual(report["symbols"]["exports"][0]["name"], "_classic")
        self.assertFalse(report["symbols"]["complete"])
        self.assertEqual(report["unsupported"][0]["feature"], "dyld_bind_opcodes")

    def test_unknown_required_command_is_not_hidden(self):
        report = self.inspect(thin([struct.pack("<II", 0x80007777, 8)]))
        self.assertTrue(report["unsupported"][0]["required_by_dyld"])

    def test_out_of_sync_nlist_is_not_authoritative(self):
        table = self.inspect(symbols([("_partial", 3, 0, 0, 1)], flags=0x04000080))["symbols"]
        self.assertFalse(table["complete"])
        self.assertTrue(any("OUTOFSYNC" in text for text in table["limitations"]))

    def test_truncated_headers_and_unknown_magic(self):
        for data in (b"", b"\xcf\xfa\xed\xfe", thin()[:20]):
            with self.subTest(length=len(data)):
                self.error(data, "out_of_bounds")
        self.error(b"FAKE" + bytes(28), "unsupported_format")

    def test_invalid_command_count_size_alignment_and_region(self):
        self.error(replace_u32(thin(), 16, 1), "invalid_command_count")
        self.error(thin([struct.pack("<II", 1, 0)]), "invalid_command_size")
        self.error(thin([struct.pack("<III", 1, 12, 0)]), "invalid_command_size")
        self.error(thin([struct.pack("<II", 1, 4096)]), "invalid_command_size")
        self.error(replace_u32(thin([struct.pack("<II", 0x7777, 8)]), 16, 0), "invalid_command_count")

    def test_dylib_name_bounds_and_termination(self):
        command = string_command(0xC, "test")
        self.error(thin([replace_u32(command, 8, 8)]), "invalid_string_offset")
        self.error(thin([replace_u32(command, 8, len(command))]), "invalid_string_offset")
        self.error(thin([command[:24] + b"xxxxxxxx"]), "unterminated_string")

    def test_duplicate_symbol_command(self):
        command = struct.pack("<6I", 2, 24, 0, 0, 0, 0)
        self.error(thin([command, command]), "duplicate_command")

    def test_symbol_tables_and_names_cannot_escape_the_slice(self):
        data = symbols([("_one", 3, 0, 0, 1)])
        self.error(replace_u32(data, 40, len(data)), "out_of_bounds")
        self.error(replace_u32(data, 48, len(data)), "out_of_bounds")
        self.error(replace_u32(data, 56, 999), "invalid_string_index")
        self.error(data[:-1] + b"x", "unterminated_string")
        self.error(replace_u32(data, 40, 0), "overlapping_tables")
        self.error(replace_u32(data, 48, 56), "overlapping_tables")

    def test_invalid_symbol_ordinal_and_section_are_rejected(self):
        self.error(symbols([("_bad", 1, 0, 0x100, 0)]), "invalid_library_ordinal")
        self.error(symbols([("_bad", 0xF, 1, 0, 0)]), "invalid_section_index")

    def test_dynamic_symbol_ranges_are_bounded(self):
        fields = [0, 0, 0, 0, 1, 1] + [0] * 12
        command = struct.pack("<20I", 0xB, 80, *fields)
        self.error(symbols([("_one", 3, 0, 0, 1)], [command]), "invalid_symbol_range")

    def test_fat_tables_and_slice_sizes_are_bounded(self):
        self.error(struct.pack(">II", 0xCAFEBABE, 2), "out_of_bounds")
        self.error(struct.pack(">II", 0xCAFEBABE, 0), "invalid_architecture_count")
        data = universal([(0x1000007, 3, thin())])
        self.error(replace_u32(data, 16, 0, ">"), "invalid_slice_range")
        self.error(replace_u32(data, 20, 0xFFFFFFFF, ">"), "out_of_bounds")
        self.error(replace_u32(data, 24, 32, ">"), "invalid_slice_alignment")
        self.error(replace_u32(data, 8, 7, ">"), "architecture_mismatch")

    def test_symbol_offsets_are_slice_relative_and_cannot_reach_next_slice(self):
        selected = symbols([("_one", 3, 0, 0, 1)])
        selected = replace_u32(selected, 40, len(selected) + 16)
        data = universal([(0x1000007, 3, selected), (7, 3, thin(bits=32, payload=bytes(256)))])
        self.error(data, "out_of_bounds")

    def test_segment_data_ranges_are_bounded(self):
        command = struct.pack("<II16sQQQQiiII", 0x19, 72, b"__TEXT", 4096, 1, 999, 1, 5, 5, 0, 0)
        self.error(thin([command]), "out_of_bounds")

    def test_overlapping_universal_slices(self):
        data = universal([(7, 3, thin(bits=32)), (0x1000007, 3, thin())])
        first_offset = struct.unpack_from(">I", data, 16)[0]
        self.error(replace_u32(data, 20, len(data) - first_offset, ">"), "overlapping_slices")

    def test_resource_limits_and_missing_file(self):
        with mock.patch.object(macho, "MAX_FILE_SIZE", 16):
            self.error(thin(), "resource_limit")
        with self.assertRaises(macho.MachOError) as caught:
            macho.inspect_macho(self.directory / "absent")
        self.assertEqual(caught.exception.code, "io_error")

    def test_fifo_is_rejected_without_blocking(self):
        path = self.directory / "pipe"
        os.mkfifo(path)
        with self.assertRaises(macho.MachOError) as caught:
            macho.inspect_macho(path)
        self.assertEqual(caught.exception.code, "unsupported_input")

    def test_reserved_fields_and_unknown_x86_subtypes(self):
        self.error(replace_u32(thin(), 28, 1), "invalid_reserved_field")
        self.error(thin(subtype=42), "architecture_unavailable")
        report = self.inspect(thin(subtype=42), "auto")
        self.assertEqual(report["header"]["architecture"], "x86_64_subtype_42")

    def test_seeded_corruption_is_reported_without_unexpected_exceptions(self):
        source = symbols([("_external", 1, 0, 0x140, 0), ("_public", 3, 0, 0, 7)],
                         [string_command(0xC, "/usr/lib/synthetic.dylib")])
        generator = random.Random(29173)
        for _ in range(300):
            changed = bytearray(source)
            for _ in range(generator.randrange(1, 5)):
                changed[generator.randrange(len(changed))] = generator.randrange(256)
            try:
                self.inspect(bytes(changed), "auto")
            except macho.MachOError:
                pass


class DependencyResolution(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name) / "guest"
        self.root.mkdir()
        self.addCleanup(self.temporary.cleanup)
        self.context = dict(root=self.root, loader_path="/App/PlugIns/Plugin",
                            executable_path="/App/MacOS/Main")

    def file(self, guest):
        path = self.root / guest.lstrip("/")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"presence fixture; no loadability claim")
        return path

    def resolve(self, name, **arguments):
        result = macho.resolve_dependency(name, **self.context, **arguments)
        json.dumps(result)
        return result

    def test_absolute_path_is_rooted_and_never_host_fallback(self):
        path = self.file("/usr/lib/synthetic.dylib")
        result = self.resolve("/usr/lib/synthetic.dylib")
        self.assertEqual(result["resolved_path"], str(path))
        self.assertEqual(self.resolve("/etc/passwd")["status"], "missing")

    def test_loader_and_executable_paths_use_distinct_origins(self):
        plugin = self.file("/App/PlugIns/Local.dylib")
        main = self.file("/App/MacOS/Local.dylib")
        self.assertEqual(self.resolve("@loader_path/Local.dylib")["resolved_path"], str(plugin))
        self.assertEqual(self.resolve("@executable_path/Local.dylib")["resolved_path"], str(main))

    def test_rpath_search_is_ordered_and_supports_framework_layout(self):
        self.file("/App/Frameworks/F.framework/Versions/A/F")
        preferred = self.file("/Preferred/F.framework/Versions/A/F")
        result = self.resolve("@rpath/F.framework/Versions/A/F",
                              rpaths=["/Absent", "/Preferred", "@executable_path/../Frameworks"])
        self.assertEqual(result["resolved_path"], str(preferred))
        self.assertEqual([c["status"] for c in result["candidates"]], ["missing", "resolved"])

    def test_no_implicit_search_for_relative_and_rpath_names(self):
        self.file("/usr/lib/missing.dylib")
        self.assertEqual(self.resolve("missing.dylib")["status"], "unsupported")
        empty = self.resolve("@rpath/missing.dylib")
        self.assertEqual(empty["status"], "unresolved")
        self.assertEqual(empty["reason"], "no_run_paths")

    def test_absolute_symlink_target_is_guest_absolute(self):
        target = self.file("/usr/lib/real.dylib")
        (self.root / "alias.dylib").symlink_to("/usr/lib/real.dylib")
        self.assertEqual(self.resolve("/alias.dylib")["resolved_path"], str(target))

    def test_relative_framework_symlinks_stay_within_root(self):
        target = self.file("/Frameworks/F.framework/Versions/A/F")
        framework = self.root / "Frameworks/F.framework"
        (framework / "Versions/Current").symlink_to("A")
        (framework / "F").symlink_to("Versions/Current/F")
        self.assertEqual(self.resolve("/Frameworks/F.framework/F")["resolved_path"], str(target))

    def test_parent_after_symlink_uses_target_directory(self):
        # Independent filesystem fixture: lexical normalization changes the
        # meaning of paths containing symlinks (Python os.path.normpath docs).
        # https://docs.python.org/3/library/os.path.html#os.path.normpath
        target = self.file("/usr/elsewhere/actual.dylib")
        self.file("/usr/lib/actual.dylib")
        (self.root / "usr/elsewhere/sub").mkdir()
        (self.root / "usr/lib/alias").symlink_to("../elsewhere/sub")
        entry = self.root / "usr/lib/entry.dylib"
        entry.symlink_to("alias/../actual.dylib")
        self.assertEqual(entry.resolve(strict=True), target)
        for name in ("/usr/lib/entry.dylib", "/usr/lib/alias/../actual.dylib"):
            with self.subTest(name=name):
                result = self.resolve(name)
                self.assertEqual(result["resolved_path"], str(target))
                self.assertEqual(result["resolved_guest_path"], "/usr/elsewhere/actual.dylib")

    def test_absolute_directory_symlink_keeps_remaining_parent_components(self):
        target = self.file("/usr/elsewhere/actual.dylib")
        self.file("/usr/lib/actual.dylib")
        (self.root / "usr/elsewhere/sub").mkdir()
        (self.root / "usr/lib/alias").symlink_to("/usr/elsewhere/sub")
        (self.root / "entry.dylib").symlink_to("/usr/lib/alias/../actual.dylib")
        result = self.resolve("/entry.dylib")
        self.assertEqual(result["resolved_path"], str(target))

    def test_missing_or_nondirectory_before_parent_is_not_collapsed(self):
        self.file("/usr/lib/actual.dylib")
        self.file("/usr/lib/plain")
        for preceding, reason in (("absent", "not_found"), ("plain", "not_a_directory")):
            with self.subTest(preceding=preceding):
                entry = self.root / ("usr/lib/" + preceding + ".dylib")
                entry.symlink_to(preceding + "/../actual.dylib")
                result = self.resolve("/usr/lib/" + preceding + ".dylib")
                self.assertEqual(result["status"], "missing")
                self.assertEqual(result["candidates"][0]["reason"], reason)

    def test_parent_after_symlink_cannot_escape_guest_root(self):
        self.file("/usr/lib/actual.dylib")
        (self.root / "usr/lib/alias").symlink_to("/")
        (self.root / "usr/lib/entry.dylib").symlink_to("alias/../actual.dylib")
        result = self.resolve("/usr/lib/entry.dylib")
        self.assertEqual(result["status"], "blocked")
        self.assertEqual(result["candidates"][0]["reason"], "dependency_path_escape")

    def test_dangling_symlink_and_cycle_before_parent_are_reported(self):
        self.file("/usr/lib/actual.dylib")
        (self.root / "usr/lib/dangling").symlink_to("absent")
        self.assertEqual(self.resolve("/usr/lib/dangling")["status"], "missing")
        (self.root / "usr/lib/loop").symlink_to("loop")
        (self.root / "usr/lib/entry.dylib").symlink_to("loop/../actual.dylib")
        result = self.resolve("/usr/lib/entry.dylib")
        self.assertEqual(result["status"], "blocked")
        self.assertEqual(result["candidates"][0]["reason"], "symlink_limit")

    def test_symlink_escape_and_cycle_are_reported(self):
        (self.root / "escape").symlink_to("../outside")
        self.assertEqual(self.resolve("/escape")["status"], "blocked")
        (self.root / "a").symlink_to("b")
        (self.root / "b").symlink_to("a")
        result = self.resolve("/a")
        self.assertEqual(result["status"], "blocked")
        self.assertEqual(result["candidates"][0]["reason"], "symlink_limit")

    def test_path_escape_and_bad_context_are_not_guessed(self):
        self.assertEqual(self.resolve("/../../outside")["status"], "unsupported")
        with self.assertRaises(macho.MachOError):
            macho.resolve_dependency("/lib", root=self.root, loader_path="relative", executable_path="/Main")
        with self.assertRaises(macho.MachOError):
            self.resolve("\0bad")
        with self.assertRaises(macho.MachOError):
            self.resolve("@rpath/lib", rpaths=[b"/bytes"])

    def test_missing_weak_library_remains_visible(self):
        report = {"dependencies": [{"name": "/weak.dylib", "weak": True}], "rpaths": []}
        result = macho.resolve_dependencies(report, **self.context)
        self.assertEqual(result[0]["status"], "missing")
        self.assertFalse(result[0]["required"])
        self.assertTrue(result[0]["weak"])


if __name__ == "__main__":
    unittest.main()
