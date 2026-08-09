#!/usr/bin/env python3
"""Reference-model tests for NightShiftUnlocker v2.2.4.

These tests model the compatibility constraints intentionally mirrored from
Lilu 1.2.0. They do not execute the KEXT or replace a real Xcode/macOS build.
"""

UINT64_MAX = (1 << 64) - 1
INT64_MAX = (1 << 63) - 1
LILU_X86_64_PAGE_SIZE = 4096
S_REGULAR = 0x0
S_ZEROFILL = 0x1
MH_MAGIC_64 = 0xFEEDFACF
FAT_MAGIC = 0xCAFEBABE
FAT_CIGAM = 0xBEBAFECA


def safe_add_u64(a, b):
    if a < 0 or b < 0 or a > UINT64_MAX or b > UINT64_MAX - a:
        return None
    return a + b


def supported_lilu_120_magic(magic):
    """Mirror the end-to-end formats usable by Lilu 1.2.0 UserPatcher."""
    return magic in (MH_MAGIC_64, FAT_CIGAM)


def lilu_patch_window_supported(section_addr, section_size, symbol_vm,
                                required_bytes, page_size=LILU_X86_64_PAGE_SIZE):
    if required_bytes <= 0 or symbol_vm < section_addr:
        return False

    delta = symbol_vm - section_addr
    if delta >= section_size:
        return False

    remaining = section_size - delta

    # Lilu 1.2.0 uses start < (section_size - patch_size), so the exact final
    # legal start is not searched.
    if required_bytes >= remaining:
        return False

    last_vm = safe_add_u64(symbol_vm, required_bytes - 1)
    if last_vm is None:
        return False

    return symbol_vm // page_size == last_vm // page_size


def resolve_text_reference(slice_offset,
                           segment_vmaddr, segment_vmsize,
                           segment_fileoff, segment_filesize,
                           section_addr, section_size, section_offset,
                           symbol_vm, required_bytes,
                           section_type=S_REGULAR,
                           page_size=LILU_X86_64_PAGE_SIZE):
    if section_type != S_REGULAR:
        return None

    if not lilu_patch_window_supported(section_addr, section_size, symbol_vm,
                                       required_bytes, page_size):
        return None

    delta = symbol_vm - section_addr

    seg_file_end = safe_add_u64(segment_fileoff, segment_filesize)
    seg_vm_end = safe_add_u64(segment_vmaddr, segment_vmsize)
    sec_file_end = safe_add_u64(section_offset, section_size)
    sec_vm_end = safe_add_u64(section_addr, section_size)
    if None in (seg_file_end, seg_vm_end, sec_file_end, sec_vm_end):
        return None

    if (section_offset < segment_fileoff or sec_file_end > seg_file_end or
            section_addr < segment_vmaddr or sec_vm_end > seg_vm_end):
        return None

    # The regular file-backed section must map the same relative bytes in VM
    # and file space, matching how Lilu derives segOff from VM addresses.
    if section_addr - segment_vmaddr != section_offset - segment_fileoff:
        return None

    # Lilu snapshots a complete 4 KiB page from sectionptr + pageOff.
    page_vm_start = (symbol_vm // page_size) * page_size
    page_vm_end = safe_add_u64(page_vm_start, page_size)
    if page_vm_end is None or page_vm_start < segment_vmaddr or page_vm_end > seg_vm_end:
        return None

    page_delta_from_segment = page_vm_start - segment_vmaddr
    page_file_start = safe_add_u64(segment_fileoff, page_delta_from_segment)
    if page_file_start is None:
        return None
    page_file_end = safe_add_u64(page_file_start, page_size)
    if page_file_end is None or page_file_end > seg_file_end:
        return None

    absolute_page = safe_add_u64(slice_offset, page_file_start)
    if absolute_page is None or absolute_page > INT64_MAX:
        return None
    if page_size - 1 > INT64_MAX - absolute_page:
        return None

    text = safe_add_u64(slice_offset, section_offset)
    if text is None:
        return None
    symbol = safe_add_u64(text, delta)
    if symbol is None or text > INT64_MAX or symbol > INT64_MAX:
        return None

    return text, symbol, section_size


def count_reference_lilu(data, pattern, chunk_size=4096):
    """Count only candidate starts that Lilu 1.2.0 itself searches."""
    if not pattern:
        raise ValueError("empty pattern")

    if len(data) <= len(pattern):
        return 0

    # The strict `start < end` loop means the final byte of the section cannot
    # be part of any candidate match. Scanning data[:-1] gives identical starts.
    searchable = data[:-1]
    count = 0
    overlap = b""
    processed = 0

    while processed < len(searchable) and count < 2:
        chunk = searchable[processed:processed + chunk_size]
        combined = overlap + chunk
        last_start = len(combined) - len(pattern)
        if last_start >= 0:
            for i in range(last_start + 1):
                if combined[i:i + len(pattern)] == pattern:
                    count += 1
                    if count >= 2:
                        break
        if count >= 2:
            break
        overlap = combined[-(len(pattern) - 1):] if len(pattern) > 1 else b""
        processed += len(chunk)

    return count


def test_supported_mach_o_magic_matches_lilu_user_patcher():
    assert supported_lilu_120_magic(MH_MAGIC_64)
    assert supported_lilu_120_magic(FAT_CIGAM)
    assert not supported_lilu_120_magic(FAT_MAGIC)


def test_valid_thin():
    result = resolve_text_reference(
        0,
        0x100000000, 0x4000,
        0, 0x4000,
        0x100001000, 0x2000, 0x1000,
        0x100001120, 32)
    assert result == (0x1000, 0x1120, 0x2000)


def test_valid_fat_slice():
    result = resolve_text_reference(
        0x8000,
        0x1000, 0x4000,
        0, 0x4000,
        0x2000, 0x2000, 0x1000,
        0x2100, 32)
    assert result == (0x9000, 0x9100, 0x2000)


def test_patch_ending_at_page_boundary_is_allowed():
    # Offset 4064 + 32 bytes ends at 4095, entirely inside one 4 KiB page.
    assert lilu_patch_window_supported(0x1000, 0x3000, 0x1FE0, 32)


def test_patch_crossing_page_boundary_is_rejected():
    assert not lilu_patch_window_supported(0x1000, 0x3000, 0x1FE1, 32)


def test_lilu_final_section_start_is_rejected():
    assert not lilu_patch_window_supported(0x1000, 0x1000, 0x1FE0, 32)


def test_one_byte_before_final_start_is_allowed():
    assert lilu_patch_window_supported(0x1000, 0x1000, 0x1FDF, 32)


def test_patch_window_overrun_rejected():
    assert resolve_text_reference(
        0,
        0x1000, 0x3000,
        0, 0x3000,
        0x1100, 0x100, 0x100,
        0x11F0, 32) is None


def test_non_regular_text_section_rejected():
    assert resolve_text_reference(
        0,
        0x1000, 0x3000,
        0, 0x3000,
        0x1100, 0x1000, 0x100,
        0x1200, 32, S_ZEROFILL) is None


def test_section_file_bounds_rejected():
    assert resolve_text_reference(
        0,
        0x1000, 0x3000,
        0x1000, 0x1000,
        0x1800, 0x1000, 0x800,
        0x1900, 32) is None


def test_section_vm_bounds_rejected():
    assert resolve_text_reference(
        0,
        0x1000, 0x1000,
        0, 0x3000,
        0x1800, 0x1000, 0x800,
        0x1900, 32) is None


def test_incoherent_vm_file_mapping_rejected():
    assert resolve_text_reference(
        0,
        0x1000, 0x4000,
        0, 0x4000,
        0x2000, 0x1000, 0x800,
        0x2100, 32) is None


def test_full_lilu_page_must_be_file_backed():
    # The section and signature are file-backed, but the containing VM page
    # reaches beyond segment.filesize. Lilu would copy a full 4 KiB page.
    assert resolve_text_reference(
        0,
        0x1000, 0x3000,
        0, 0x1800,
        0x2000, 0x700, 0x1000,
        0x2100, 32) is None


def test_full_lilu_page_can_start_before_text_section():
    # __text starts at +0x180 inside the page. The page itself is still fully
    # backed by __TEXT and is therefore a valid Lilu snapshot source.
    result = resolve_text_reference(
        0,
        0x1000, 0x4000,
        0, 0x4000,
        0x1180, 0x1800, 0x180,
        0x1200, 32)
    assert result == (0x180, 0x200, 0x1800)


def test_offset_overflow_rejected():
    assert resolve_text_reference(
        INT64_MAX - 4,
        0x1000, 0x4000,
        0, 0x4000,
        0x1100, 0x1000, 0x100,
        0x1200, 32) is None


def test_unique_pattern():
    pattern = bytes(range(32))
    data = b"A" * 100 + pattern + b"B" * 100
    assert count_reference_lilu(data, pattern, 64) == 1


def test_pattern_crosses_chunk_boundary():
    pattern = bytes(range(32))
    data = b"A" * 50 + pattern + b"Z" * 50
    assert count_reference_lilu(data, pattern, 64) == 1


def test_duplicate_pattern_stops_at_two():
    pattern = bytes(range(32))
    data = pattern + b"x" * 17 + pattern + b"tail"
    assert count_reference_lilu(data, pattern, 16) == 2


def test_duplicate_only_at_lilu_invisible_final_start_is_ignored():
    pattern = bytes(range(32))
    data = bytearray(b"x" * 220)
    data[40:40 + len(pattern)] = pattern
    final_start = len(data) - len(pattern)
    data[final_start:] = pattern
    assert count_reference_lilu(bytes(data), pattern, 64) == 1


def test_pattern_only_at_lilu_invisible_final_start_is_zero():
    pattern = bytes(range(32))
    data = b"x" * 100 + pattern
    assert count_reference_lilu(data, pattern, 64) == 0


def main():
    tests = [value for name, value in sorted(globals().items())
             if name.startswith("test_") and callable(value)]
    for test in tests:
        test()
        print(f"[PASS] {test.__name__}")
    print(f"{len(tests)} reference-model tests passed")


if __name__ == "__main__":
    main()
