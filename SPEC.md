# PIX Format Specification
**Version 1.0.0**

---

## Overview

PIX is a family of three open, lossless, patent-free image and video encoding formats:

| Format | Extension | Purpose |
|--------|-----------|---------|
| PIX    | `.pix`    | Single lossless image |
| PIXT   | `.pixt`   | Image stored as plain text (compressed) |
| PIXV   | `.pixv`   | Lossless video (sequence of frames) |

All three formats share a common design philosophy:

- **Lossless** — every pixel value is preserved exactly
- **Simple** — the full spec fits on this page
- **Verifiable** — integrity is built in via SHA-256 checksums
- **Universal** — implementable from scratch in any language in under an hour

---

## 1. PIX — Binary Image Format

### 1.1 File Structure

```
[HEADER — 16 bytes, always fixed size]
[BODY   — pixel data, variable size]
```

### 1.2 Header Layout

| Offset | Size | Type      | Field       | Description                          |
|--------|------|-----------|-------------|--------------------------------------|
| 0      | 4    | ASCII     | magic       | Always `PIX1` (0x50 0x49 0x58 0x31) |
| 4      | 4    | uint32 BE | width       | Image width in pixels                |
| 8      | 4    | uint32 BE | height      | Image height in pixels               |
| 12     | 1    | uint8     | channels    | 1 = grayscale, 3 = RGB, 4 = RGBA     |
| 13     | 1    | uint8     | compression | 0 = none (raw), 1 = zlib             |
| 14     | 2    | reserved  | reserved    | Must be 0x00 0x00                    |

**Total header size: 16 bytes**

### 1.3 Body Layout

When `compression = 0` (raw):
```
body = flat array of pixel channel values
     = width × height × channels bytes
     = row 0 left-to-right, then row 1, ..., row height-1
```

When `compression = 1` (zlib):
```
body = zlib-compressed form of the raw body above
```

Pixel byte order (per pixel):
- Grayscale: `[L]`
- RGB:       `[R, G, B]`
- RGBA:      `[R, G, B, A]`

All channel values are unsigned 8-bit integers (0–255).

### 1.4 Example

A 2×2 RGB image:

```
Header: 50 49 58 31  00 00 00 02  00 00 00 02  03  00  00 00
        P  I  X  1   width=2      height=2     ch  raw  pad

Body:   FF 00 00  00 FF 00   ← row 0: red, green
        00 00 FF  FF FF 00   ← row 1: blue, yellow
```

---

## 2. PIXT — Text Image Format

### 2.1 Purpose

PIXT stores an image as plain ASCII text. This allows images to be embedded in JSON, XML, email, SMS, or any system that handles text but not binary.

Compression is applied before text encoding, so a raw 28MB image may reduce to 3–8MB as `.pixt`.

### 2.2 File Structure

```
PIXT1
width=<integer>
height=<integer>
channels=<integer>
original_bytes=<integer>
compressed_bytes=<integer>
---
<Base64-encoded LZMA-compressed pixel data>
```

### 2.3 Rules

- First line must be exactly `PIXT1`
- Header fields appear one per line as `key=value`
- `---` separates the header from the data block
- Data block is standard Base64 (RFC 4648), may span multiple lines
- Pixel data is LZMA-compressed (preset 9) before Base64 encoding
- `original_bytes` = `width × height × channels`
- `compressed_bytes` = length of LZMA-compressed bytes before Base64

### 2.4 Verification

After decoding and decompressing:

```
assert len(raw_bytes) == original_bytes
```

---

## 3. PIXV — Binary Video Format

### 3.1 File Structure

```
[GLOBAL HEADER — 32 bytes]
[FRAME 0 — 4-byte length prefix + pixel data]
[FRAME 1 — 4-byte length prefix + pixel data]
...
[FRAME N — 4-byte length prefix + pixel data]
```

### 3.2 Global Header Layout

| Offset | Size | Type      | Field        | Description                            |
|--------|------|-----------|--------------|----------------------------------------|
| 0      | 4    | ASCII     | magic        | Always `PIXV` (0x50 0x49 0x58 0x56)  |
| 4      | 4    | uint32 BE | width        | Frame width in pixels                  |
| 8      | 4    | uint32 BE | height       | Frame height in pixels                 |
| 12     | 1    | uint8     | channels     | 1 = grayscale, 3 = RGB, 4 = RGBA      |
| 13     | 1    | uint8     | compression  | 0 = none, 1 = zlib per frame          |
| 14     | 4    | uint32 BE | frame_count  | Total number of frames                 |
| 18     | 4    | uint32 BE | fps_milli    | FPS × 1000 (e.g. 29970 = 29.97 fps)  |
| 22     | 10   | reserved  | reserved     | Must be 0x00 × 10                      |

**Total global header size: 32 bytes**

### 3.3 Frame Block Layout

Each frame block:

```
[4 bytes: uint32 BE — byte length of the payload that follows]
[N bytes: pixel data — raw or zlib-compressed]
```

Frame pixel data has the same layout as the PIX body (row by row, left to right).

### 3.4 Frame Count and Timing

- Frames are stored in display order (frame 0 = first frame)
- Timestamp of frame `i` = `i / fps` seconds
- `fps = fps_milli / 1000.0`

---

## 4. Integrity Model

Any implementation **should** compute and verify the SHA-256 hash of the raw pixel bytes (before compression, after decompression).

This checksum may be stored out-of-band (e.g. in a `.sha256` sidecar file or in a database) to allow tamper detection after storage.

**Recommended checksum input:**

```
sha256( raw_pixel_bytes )
```

where `raw_pixel_bytes` is the decompressed, decoded flat array of pixel values in the order defined by the body layout above.

---

## 5. Implementation Requirements

A conforming implementation MUST:

1. Correctly read and write the magic bytes for the relevant format
2. Store and restore all pixel values exactly (lossless)
3. Support at minimum `channels ∈ {1, 3, 4}`
4. Use big-endian byte order for all multi-byte integers

A conforming implementation SHOULD:

5. Support both compression modes (0 and 1)
6. Verify `original_bytes == width × height × channels` after decode
7. Reject files with incorrect magic bytes

---

## 6. Versioning

The magic bytes encode the version:
- `PIX1` = PIX format version 1
- `PIXT1` = PIXT format version 1 (first line of text file)
- `PIXV` = PIXV format version 1

Future versions will change the magic string.

---

## 7. License

This specification is released into the public domain under **CC0 1.0 Universal**.
Anyone may implement, use, modify, or distribute it freely without restriction.
