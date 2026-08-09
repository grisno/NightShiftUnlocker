#!/usr/bin/env python3
"""Reference-model tests for the edge cases enforced by kern_start.cpp.

These tests intentionally do not execute the KEXT. They model the same
boundary, page, overflow and signature rules used by the maintained source.
"""

UINT64_MAX = (1 << 64) - 1
INT64_MAX = (1 << 63) - 1
LILU_X86_64_PAGE_SIZE = 4096
S_REGULAR = 0x0
S_ZEROFILL = 0x1


def safe_add_u64(a, b):
    if a < 0 or b < 0 or a > UINT64_MAX or b > UINT64_MAX - a:
        return None
    return a + b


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


def resolve_text_reference(slice_offset, segment_fileoff, segment_filesize,
                           section_addr, section_size, section_offset,
                           symbol_vm, required_bytes, section_type=S_REGULAR):
    if section_type != S_REGULAR:
        return None

    if not lilu_patch_window_supported(section_addr, section_size, symbol_vm,
                                       required_bytes):
        return None

    delta = symbol_vm - section_addr

    seg_end = safe_add_u64(segment_fileoff, segment_filesize)
    sec_end = safe_add_u64(section_offset, section_size)
    if seg_end is None or sec_end is None:
        return None
    if section_offset < segment_fileoff or sec_end > seg_end:
        return None

    text = safe_add_u64(slice_offset, section_offset)
    if text is None:
        return None
    symbol = safe_add_u64(text, delta)
    if symbol is None or text > INT64_MAX or symbol > INT64_MAX:
        return None
    return text, symbol, section_size


def count_reference(data, pattern, chunk_size=4096):
    if not pattern:
        raise ValueError("empty pattern")
    count = 0
    overlap = b""
    processed = 0
    while processed < len(data) and count < 2:
        chunk = data[processed:processed + chunk_size]
        combined = overlap + chunk
        for i in range(0, max(0, len(combined) - len(pattern) + 1)):
            if combined[i:i + len(pattern)] == pattern:
                count += 1
                if count >= 2:
                    break
        if count >= 2:
            break
        overlap = combined[-(len(pattern) - 1):] if len(pattern) > 1 else b""
        processed += len(chunk)
    return count


def test_valid_thin():
    result = resolve_text_reference(0, 0, 0x4000, 0x100000000, 0x3000, 0x1000,
                                    0x100000120, 32)
    assert result == (0x1000, 0x1120, 0x3000)


def test_valid_fat_slice():
    result = resolve_text_reference(0x8000, 0, 0x4000, 0x1000, 0x3000, 0x1000,
                                    0x1100, 32)
    assert result == (0x9000, 0x9100, 0x3000)


def test_patch_ending_at_page_boundary_is_allowed():
    # Offset 4064 + 32 bytes ends at 4095, entirely inside one 4 KiB page.
    assert lilu_patch_window_supported(0x1000, 0x2000, 0x1FE0, 32)


def test_patch_crossing_page_boundary_is_rejected():
    # Offset 4065 + 32 bytes crosses from page 0x1000 to page 0x2000.
    assert not lilu_patch_window_supported(0x1000, 0x2000, 0x1FE1, 32)


def test_lilu_final_section_start_is_rejected():
    # 32 bytes fit exactly, but Lilu 1.2.0's strict '< end' loop never checks
    # this last legal start position.
    assert not lilu_patch_window_supported(0x1000, 0x1000, 0x1FE0, 32)


def test_one_byte_before_final_start_is_allowed():
    assert lilu_patch_window_supported(0x1000, 0x1000, 0x1FDF, 32)


def test_patch_window_overrun_rejected():
    assert resolve_text_reference(0, 0, 0x1000, 0x1000, 0x100, 0x100,
                                  0x10F0, 32) is None


def test_non_regular_text_section_rejected():
    assert resolve_text_reference(0, 0, 0x2000, 0x1000, 0x1000, 0x1000,
                                  0x1100, 32, S_ZEROFILL) is None


def test_section_outside_segment_rejected():
    assert resolve_text_reference(0, 0x1000, 0x1000, 0x1000, 0x1000, 0x800,
                                  0x1100, 32) is None


def test_offset_overflow_rejected():
    assert resolve_text_reference(INT64_MAX - 4, 0, 0x1000, 0x1000, 0x100, 8,
                                  0x1008, 32) is None


def test_unique_pattern():
    pattern = bytes(range(32))
    data = b"A" * 100 + pattern + b"B" * 100
    assert count_reference(data, pattern, 64) == 1


def test_pattern_crosses_chunk_boundary():
    pattern = bytes(range(32))
    data = b"A" * 50 + pattern + b"Z" * 50
    assert count_reference(data, pattern, 64) == 1


def test_duplicate_pattern_stops_at_two():
    pattern = bytes(range(32))
    data = pattern + b"x" * 17 + pattern
    assert count_reference(data, pattern, 16) == 2


def main():
    tests = [value for name, value in sorted(globals().items())
             if name.startswith("test_") and callable(value)]
    for test in tests:
        test()
        print(f"[PASS] {test.__name__}")
    print(f"{len(tests)} reference-model tests passed")


if __name__ == "__main__":
    main()
