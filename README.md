# PIX Format

**Open, lossless, patent-free image and video encoding.**  
Simple enough to implement from scratch in any language. Built-in integrity verification.

---

## What is PIX?

PIX is a family of three file formats:

| Format | Extension | Description |
|--------|-----------|-------------|
| **PIX**  | `.pix`  | Single lossless image — binary |
| **PIXT** | `.pixt` | Single lossless image — plain text (compress + Base64) |
| **PIXV** | `.pixv` | Lossless video — sequence of frames with timing |

**Every format guarantees:**
- Zero pixel loss — exact values in, exact values out
- Built-in SHA-256 checksum for tamper detection
- A spec simple enough to fit on one page
- No patents, no licensing, no fees — public domain

---

## Why?

**PNG takes 150 pages of spec to implement. PIX takes one.**

Existing formats were designed for compression ratios and browser compatibility.  
PIX is designed for **simplicity, verifiability, and portability**.

Real use cases:
- Medical and legal records that need provable integrity
- ML/AI pipelines that work with raw pixel arrays
- Embedded systems and IoT cameras that can't run a full PNG encoder
- Transmitting images over text-only channels (SMS, JSON APIs) using `.pixt`
- Any system where you need to prove an image was never modified

---

## Quick Start

### Python

```bash
pip install pillow numpy
```

```python
from python.pix import encode, decode, save, load, from_pil, to_pil
from PIL import Image

# Convert any image to .pix
img = Image.open("photo.jpg")
pixels = from_pil(img)
save(pixels, "photo.pix")

# Convert back to viewable image
result = load("photo.pix")
recovered = to_pil(result)
recovered.save("photo_recovered.png")
```

```python
from python.pixt import pil_to_pixt, pixt_to_pil

# Store image as plain text (compressed)
pil_to_pixt(img, "photo.pixt")   # opens in any text editor

# Recover it
recovered = pixt_to_pil("photo.pixt")
```

```python
from python.pixv import save as pixv_save, load as pixv_load
from PIL import Image

frames = [Image.open(f"frame_{i:03d}.png") for i in range(30)]
pixv_save(frames, fps=30.0, path="video.pixv")

result = pixv_load("video.pixv")
print(f"{result['frame_count']} frames at {result['fps']} fps")
```

**To view .pix files on your computer:**
```bash
python python/viewer.py photo.pix          # → photo.png (open normally)
python python/viewer.py video.pixv         # → video.mp4
python python/viewer.py photo.jpg out.pix  # → convert to .pix
```

---

### C

```bash
# Without compression
gcc -o myapp myapp.c pix.c

# With zlib compression
gcc -o myapp myapp.c pix.c -lz -DPIX_USE_ZLIB
```

```c
#include "pix.h"

// Encode a pixel buffer
uint8_t *out_data;
size_t   out_size;

pix_err_t err = pix_encode(
    pixels, width, height, channels,
    PIX_COMPRESS_ZLIB,
    &out_data, &out_size
);

// Decode it back
pix_image_t img;
err = pix_decode(out_data, out_size, &img);

// Verify integrity
char hash[65];
pix_sha256(img.pixels, img.pixel_count, hash);
printf("Checksum: %s\n", hash);

pix_image_free(&img);
free(out_data);
```

```c
// Video encode/decode
pix_err_t err = pixv_encode_file(
    "output.pixv", frames, frame_count,
    width, height, channels, 29.97,
    PIX_COMPRESS_ZLIB
);

pixv_t video;
err = pixv_decode_file("output.pixv", &video);
printf("%u frames at %.2f fps\n", video.frame_count, video.fps);
pixv_free(&video);
```

**Build and run tests:**
```bash
make test
```

---

## File Format Summary

### PIX (image)
```
Bytes  0-3:  "PIX1"         ← magic
Bytes  4-7:  width          ← uint32, big-endian
Bytes  8-11: height         ← uint32, big-endian
Byte   12:   channels       ← 1=gray, 3=RGB, 4=RGBA
Byte   13:   compression    ← 0=none, 1=zlib
Bytes 14-15: reserved       ← 0x00 0x00
Bytes 16+:   pixel data     ← row by row, left to right
```

### PIXV (video)
```
Bytes  0-3:  "PIXV"         ← magic
Bytes  4-7:  width
Bytes  8-11: height
Byte   12:   channels
Byte   13:   compression
Bytes 14-17: frame_count
Bytes 18-21: fps * 1000     ← e.g. 29970 = 29.97 fps
Bytes 22-31: reserved
[frame 0: 4-byte length + pixel data]
[frame 1: 4-byte length + pixel data]
...
```

Full specification: **[SPEC.md](SPEC.md)**

---

## Project Structure

```
pix-format/
├── SPEC.md          ← full formal specification
├── README.md
├── LICENSE
├── Makefile
├── c/
│   ├── pix.h        ← C header (include this)
│   ├── pix.c        ← C implementation
│   └── examples/
│       └── example.c
└── python/
    ├── pix.py       ← .pix encoder/decoder
    ├── pixt.py      ← .pixt text encoder/decoder
    ├── pixv.py      ← .pixv video encoder/decoder
    └── viewer.py    ← convert to/from standard formats
```

---

## Implementing PIX in Your Language

The spec is intentionally minimal. To implement a basic PIX encoder:

1. Write the 4 magic bytes `PIX1`
2. Write width as 4 bytes, big-endian
3. Write height as 4 bytes, big-endian
4. Write channels (1 byte) and compression (1 byte)
5. Write 2 reserved bytes (0x00)
6. Write pixel values, row by row, left to right

That's it. A decoder just reads these fields back in the same order.

**Implementations welcome in any language.** Open a PR.

---

## Integrity Model

Every implementation should compute and store the SHA-256 of the raw pixel bytes:

```
checksum = sha256( raw_pixel_bytes )
```

This can be stored in a sidecar `.sha256` file or in a database alongside the `.pix` file. On decode, recompute the checksum and compare — if they differ, the file was modified.

The C implementation includes a built-in SHA-256 with zero external dependencies.

---

## License

- **Specification (SPEC.md):** CC0 1.0 — public domain
- **Implementations (C, Python):** MIT License

You can implement, use, embed, or sell this freely.
