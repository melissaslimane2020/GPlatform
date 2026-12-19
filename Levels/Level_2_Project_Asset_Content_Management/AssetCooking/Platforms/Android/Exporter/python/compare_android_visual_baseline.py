#!/usr/bin/env python3
"""Deterministic, dependency-free PNG comparison for Android visual regression gates."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import sys
import zlib
from pathlib import Path
from typing import Any
from gplatform_android_schema import validate_instance

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
MAX_IMAGE_BYTES = 128 * 1024 * 1024
MAX_DIMENSION = 16384
MAX_DECODED_BYTES = 64 * 1024 * 1024


class VisualCompareError(ValueError):
    pass


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def decode_png(path: Path) -> tuple[int, int, bytes]:
    try:
        raw = path.expanduser().resolve().read_bytes()
    except OSError as exc:
        raise VisualCompareError(f"Cannot read PNG {path}: {exc}") from exc
    if len(raw) < 57 or len(raw) > MAX_IMAGE_BYTES or raw[:8] != PNG_SIGNATURE:
        raise VisualCompareError(f"{path} is not a bounded PNG image.")
    offset, width, height, bit_depth, color_type = 8, 0, 0, 0, 0
    compressed = bytearray()
    palette: bytes | None = None
    transparency: bytes | None = None
    seen_header = seen_end = False
    while offset + 12 <= len(raw):
        length = struct.unpack_from(">I", raw, offset)[0]
        kind = raw[offset + 4:offset + 8]
        start, end = offset + 8, offset + 8 + length
        if length > MAX_IMAGE_BYTES or end + 4 > len(raw):
            raise VisualCompareError("PNG contains a truncated or oversized chunk.")
        payload = raw[start:end]
        expected_crc = struct.unpack_from(">I", raw, end)[0]
        if zlib.crc32(kind + payload) & 0xffffffff != expected_crc:
            raise VisualCompareError("PNG chunk CRC validation failed.")
        if kind == b"IHDR":
            if seen_header or length != 13:
                raise VisualCompareError("PNG IHDR is invalid.")
            width, height, bit_depth, color_type, compression, filtering, interlace = struct.unpack(">IIBBBBB", payload)
            if not (1 <= width <= MAX_DIMENSION and 1 <= height <= MAX_DIMENSION):
                raise VisualCompareError("PNG dimensions exceed supported bounds.")
            if bit_depth != 8 or color_type not in (0, 2, 3, 4, 6) or compression or filtering or interlace:
                raise VisualCompareError("Only non-interlaced 8-bit grayscale, RGB, indexed and RGBA PNGs are supported.")
            seen_header = True
        elif kind == b"PLTE":
            palette = payload
        elif kind == b"tRNS":
            transparency = payload
        elif kind == b"IDAT":
            if not seen_header:
                raise VisualCompareError("PNG IDAT precedes IHDR.")
            compressed.extend(payload)
            if len(compressed) > MAX_IMAGE_BYTES:
                raise VisualCompareError("PNG compressed image exceeds supported bounds.")
        elif kind == b"IEND":
            if length != 0:
                raise VisualCompareError("PNG IEND is invalid.")
            seen_end = True
            offset = end + 4
            break
        offset = end + 4
    if not seen_header or not seen_end or offset != len(raw):
        raise VisualCompareError("PNG is incomplete or contains trailing data.")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color_type]
    row_bytes = width * channels
    expected_size = height * (row_bytes + 1)
    if expected_size > MAX_DECODED_BYTES:
        raise VisualCompareError("PNG decoded image exceeds the 64 MiB processing budget.")
    try:
        decoder = zlib.decompressobj()
        decoded = decoder.decompress(bytes(compressed), expected_size + 1)
        if len(decoded) > expected_size or decoder.unconsumed_tail:
            raise VisualCompareError("PNG expands beyond its declared image dimensions.")
        decoded += decoder.flush()
    except zlib.error as exc:
        raise VisualCompareError(f"PNG image decompression failed: {exc}") from exc
    if len(decoded) != expected_size or not decoder.eof or decoder.unused_data:
        raise VisualCompareError("PNG decompressed data length does not match its dimensions.")
    reconstructed = bytearray(height * row_bytes)
    previous = bytearray(row_bytes)
    cursor = 0
    for y in range(height):
        filter_type = decoded[cursor]
        cursor += 1
        scanline = bytearray(decoded[cursor:cursor + row_bytes])
        cursor += row_bytes
        if filter_type > 4:
            raise VisualCompareError("PNG uses an unsupported row filter.")
        for x in range(row_bytes):
            left = scanline[x - channels] if x >= channels else 0
            up = previous[x]
            upper_left = previous[x - channels] if x >= channels else 0
            if filter_type == 1:
                predictor = left
            elif filter_type == 2:
                predictor = up
            elif filter_type == 3:
                predictor = (left + up) // 2
            elif filter_type == 4:
                p = left + up - upper_left
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - upper_left)
                predictor = left if pa <= pb and pa <= pc else (up if pb <= pc else upper_left)
            else:
                predictor = 0
            scanline[x] = (scanline[x] + predictor) & 255
        start = y * row_bytes
        reconstructed[start:start + row_bytes] = scanline
        previous = scanline
    rgba = bytearray(width * height * 4)
    for index in range(width * height):
        source = index * channels
        target = index * 4
        if color_type == 6:
            rgba[target:target + 4] = reconstructed[source:source + 4]
        elif color_type == 2:
            rgb = reconstructed[source:source + 3]
            rgba[target:target + 3] = rgb
            transparent_rgb = (tuple(struct.unpack(">HHH", transparency))
                               if transparency is not None and len(transparency) == 6 else None)
            rgba[target + 3] = 0 if transparent_rgb is not None and tuple(rgb) == transparent_rgb else 255
        elif color_type == 0:
            gray = reconstructed[source]
            transparent_gray = (struct.unpack(">H", transparency)[0]
                                if transparency is not None and len(transparency) == 2 else None)
            alpha = 0 if transparent_gray == gray else 255
            rgba[target:target + 4] = bytes((gray, gray, gray, alpha))
        elif color_type == 4:
            gray, alpha = reconstructed[source:source + 2]
            rgba[target:target + 4] = bytes((gray, gray, gray, alpha))
        else:
            palette_index = reconstructed[source]
            if palette is None or len(palette) % 3 != 0 or palette_index * 3 + 2 >= len(palette):
                raise VisualCompareError("Indexed PNG references a missing or malformed palette entry.")
            rgba[target:target + 3] = palette[palette_index * 3:palette_index * 3 + 3]
            rgba[target + 3] = transparency[palette_index] if transparency and palette_index < len(transparency) else 255
    return width, height, bytes(rgba)


def capture_provenance(path: Path, width: int, height: int) -> dict[str, Any] | None:
    sidecar_path = path.with_name(path.name + ".capture.json")
    if not sidecar_path.is_file():
        return None
    try:
        value = json.loads(sidecar_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise VisualCompareError(f"Cannot read screenshot provenance sidecar {sidecar_path}: {exc}") from exc
    if not isinstance(value, dict):
        raise VisualCompareError(f"Screenshot provenance sidecar must be a JSON object: {sidecar_path}")
    image = value.get("image")
    device = value.get("device")
    display = value.get("display")
    scenario_id = value.get("scenarioId")
    if (value.get("schema") != "gplatform.android-screenshot.v1"
            or not isinstance(image, dict) or not isinstance(device, dict)
            or not isinstance(display, dict) or not isinstance(scenario_id, str)
            or not scenario_id.strip() or len(scenario_id) > 160
            or not isinstance(value.get("serialRef"), str)):
        raise VisualCompareError(f"Screenshot provenance sidecar is invalid: {sidecar_path}")
    if (image.get("path") != path.name or image.get("sha256") != sha256_file(path)
            or image.get("sizeBytes") != path.stat().st_size
            or image.get("width") != width or image.get("height") != height):
        raise VisualCompareError(f"Screenshot provenance does not match its PNG bytes/dimensions: {sidecar_path}")
    required_device = ("manufacturer", "model", "androidRelease", "apiLevel", "abis", "hardware")
    if (not re.fullmatch(r"[a-f0-9]{16}", value["serialRef"])
            or any(key not in device for key in required_device)
            or any(not isinstance(device[key], str) or not device[key].strip()
                   for key in ("manufacturer", "model", "androidRelease", "hardware"))
            or not isinstance(device["apiLevel"], int) or isinstance(device["apiLevel"], bool)
            or device["apiLevel"] < 1
            or not isinstance(device["abis"], list) or not device["abis"]
            or any(not isinstance(abi, str) or not abi.strip() for abi in device["abis"])):
        raise VisualCompareError(f"Screenshot provenance is missing or invalid device identity fields: {sidecar_path}")
    if (any(not isinstance(display.get(key), str) or not display[key].strip()
           for key in ("accelerometerRotation", "wmSize", "wmDensity"))
            or display.get("accelerometerRotation") not in ("0", "1")
            or not isinstance(display.get("rotation"), int) or isinstance(display.get("rotation"), bool)
            or display["rotation"] not in (0, 1, 2, 3)):
        raise VisualCompareError(f"Screenshot provenance has unknown display orientation/density: {sidecar_path}")
    return {"serialRef": value["serialRef"], "scenarioId": scenario_id,
            "device": {key: device[key] for key in required_device}, "display": display}


def compare(baseline: Path, candidate: Path, *, channel_threshold: int = 8,
            max_changed_percent: float = 0.5,
            require_capture_provenance: bool = False) -> dict[str, Any]:
    if not 0 <= channel_threshold <= 255 or not math.isfinite(max_changed_percent) or not 0 <= max_changed_percent <= 100:
        raise VisualCompareError("Comparison thresholds are outside their valid ranges.")
    width_a, height_a, pixels_a = decode_png(baseline)
    width_b, height_b, pixels_b = decode_png(candidate)
    if (width_a, height_a) != (width_b, height_b):
        raise VisualCompareError(f"Image dimensions differ: baseline {width_a}x{height_a}, candidate {width_b}x{height_b}.")
    baseline_capture = capture_provenance(baseline, width_a, height_a)
    candidate_capture = capture_provenance(candidate, width_b, height_b)
    if baseline_capture is None and candidate_capture is None:
        provenance_status = "unavailable"
    elif baseline_capture is None or candidate_capture is None:
        provenance_status = "incomplete"
    else:
        provenance_status = "verified"
        if baseline_capture != candidate_capture:
            raise VisualCompareError("Baseline and candidate screenshots were not captured on the same device identity.")
    if require_capture_provenance and provenance_status != "verified":
        raise VisualCompareError("Both PNGs must have valid device-bound capture sidecars for this comparison.")
    count = width_a * height_a
    changed = 0
    absolute_sum = 0
    max_channel_deltas = bytearray(count)
    for pixel in range(count):
        offset = pixel * 4
        deltas = [abs(pixels_a[offset + channel] - pixels_b[offset + channel]) for channel in range(4)]
        pixel_delta = max(deltas[:3])
        if pixel_delta > channel_threshold or deltas[3] > channel_threshold:
            changed += 1
        absolute_sum += sum(deltas[:3])
        max_channel_deltas[pixel] = pixel_delta
    changed_percent = changed * 100.0 / count
    mean_absolute_error = absolute_sum / (count * 3)
    ordered = sorted(max_channel_deltas)
    p95 = ordered[min(count - 1, math.ceil(count * 0.95) - 1)]
    result = {
        "schema": "gplatform.android-visual-comparison.v1",
        "status": "pass" if changed_percent <= max_changed_percent else "visual-regression",
        "baseline": {"path": str(baseline.resolve()), "sha256": sha256_file(baseline)},
        "candidate": {"path": str(candidate.resolve()), "sha256": sha256_file(candidate)},
        "dimensions": {"width": width_a, "height": height_a},
        "captureProvenance": {"status": provenance_status, "device": baseline_capture["device"] if baseline_capture else None, "serialRef": baseline_capture["serialRef"] if baseline_capture else None, "scenarioId": baseline_capture["scenarioId"] if baseline_capture else None, "display": baseline_capture["display"] if baseline_capture else None},
        "pixelCount": count, "changedPixelCount": changed,
        "changedPixelPercent": round(changed_percent, 6),
        "meanAbsoluteRgbError": round(mean_absolute_error, 6),
        "p95MaximumChannelDelta": p95,
        "thresholds": {"channelDelta": channel_threshold, "maxChangedPixelPercent": max_changed_percent},
    }
    validate_instance(result, "gplatform-android-visual-comparison.v1.schema.json", "Android visual comparison report")
    return result



def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--channel-threshold", type=int, default=8)
    parser.add_argument("--max-changed-percent", type=float, default=0.5)
    parser.add_argument("--require-capture-provenance", action="store_true")
    args = parser.parse_args(argv)
    try:
        result = compare(args.baseline, args.candidate, channel_threshold=args.channel_threshold,
                         max_changed_percent=args.max_changed_percent,
                         require_capture_provenance=args.require_capture_provenance)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        temporary = args.output.with_name(args.output.name + ".tmp")
        temporary.write_text(json.dumps(result, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        temporary.replace(args.output)
        print(json.dumps(result, indent=2, allow_nan=False))
        return 0 if result["status"] == "pass" else 3
    except (OSError, VisualCompareError, ValueError) as exc:
        print(json.dumps({"error": {"code": "VisualComparisonFailed", "message": str(exc)}}), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
