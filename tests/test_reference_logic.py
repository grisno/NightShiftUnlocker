#!/usr/bin/env python3
"""Reference-model tests for the edge cases enforced by kern_start.cpp.

These tests intentionally do not claim to execute the KEXT. They exercise the
same boundary/overflow/signature rules with deterministic synthetic data.
"""

UINT64_MAX = (1 << 64) - 1
INT64_MAX = (1 << 63) - 1


def safe_add_u64(a, b):
    if a < 0 or b < 0 or a > UINT64_MAX or b > UINT64_MAX - a:
        return None
    return a + b


def resolve_text_reference(slice_offset, segment_fileoff, segment_filesize,
                           section_addr, section_size, section_offset,
                           symbol_vm, required_bytes):
    if symbol_vm < section_addr:
        return None
    delta = symbol_vm - section_addr
    if delta > section_size or required_bytes > section_size - delta:
        return None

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
    result = resolve_text_reference(0, 0, 0x3000, 0x100000000, 0x2000, 0x1000,
                                    0x100000120, 32)
    assert result == (0x1000, 0x1120, 0x2000)


def test_valid_fat_slice():
    result = resolve_text_reference(0x8000, 0, 0x4000, 0x1000, 0x3000, 0x1000,
                                    0x1100, 32)
    assert result == (0x9000, 0x9100, 0x3000)


def test_patch_window_overrun_rejected():
    assert resolve_text_reference(0, 0, 0x1000, 0x1000, 0x100, 0x100,
                                  0x10F0, 32) is None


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
    tests = [value for name, value in sorted(globals().items()) if name.startswith("test_") and callable(value)]
    for test in tests:
        test()
        print(f"[PASS] {test.__name__}")
    print(f"{len(tests)} reference-model tests passed")


if __name__ == "__main__":
    main()
