/*
 * pix.h — PIX/PIXV lossless image and video format
 * 
 * Single-header-style C library.
 * No dependencies except zlib (optional, for compression).
 *
 * Usage:
 *   #include "pix.h"
 *   // then call pix_encode(), pix_decode(), pixv_encode(), pixv_decode()
 *
 * License: MIT
 */

#ifndef PIX_H
#define PIX_H

#include <stdint.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────────────
 * CONSTANTS
 * ───────────────────────────────────────────────────────────── */

#define PIX_MAGIC       "PIX1"
#define PIXV_MAGIC      "PIXV"
#define PIX_HEADER_SIZE  16
#define PIXV_HEADER_SIZE 32

#define PIX_COMPRESS_NONE 0
#define PIX_COMPRESS_ZLIB 1

#define PIX_CHANNELS_GRAY 1
#define PIX_CHANNELS_RGB  3
#define PIX_CHANNELS_RGBA 4

/* ─────────────────────────────────────────────────────────────
 * ERROR CODES
 * ───────────────────────────────────────────────────────────── */

typedef enum {
    PIX_OK               =  0,
    PIX_ERR_NULL         = -1,   /* null pointer passed */
    PIX_ERR_MAGIC        = -2,   /* wrong magic bytes   */
    PIX_ERR_CHANNELS     = -3,   /* unsupported channel count */
    PIX_ERR_SIZE         = -4,   /* body size mismatch  */
    PIX_ERR_ALLOC        = -5,   /* malloc failed       */
    PIX_ERR_COMPRESS     = -6,   /* zlib error          */
    PIX_ERR_IO           = -7,   /* file I/O error      */
    PIX_ERR_UNSUPPORTED  = -8,   /* compression not available */
} pix_err_t;

const char *pix_strerror(pix_err_t err);

/* ─────────────────────────────────────────────────────────────
 * PIX IMAGE — STRUCTS
 * ───────────────────────────────────────────────────────────── */

/*
 * pix_image_t — holds a decoded image
 *
 * pixels: flat array of channel values, row by row, left to right
 *         size = width * height * channels bytes
 *         caller owns this memory; free with pix_image_free()
 */
typedef struct {
    uint32_t  width;
    uint32_t  height;
    uint8_t   channels;     /* 1, 3, or 4 */
    uint8_t  *pixels;       /* raw pixel data */
    size_t    pixel_count;  /* width * height * channels */
} pix_image_t;

void pix_image_free(pix_image_t *img);

/* ─────────────────────────────────────────────────────────────
 * PIX IMAGE — ENCODE / DECODE
 * ───────────────────────────────────────────────────────────── */

/*
 * pix_encode — encode a pixel array into PIX format bytes
 *
 * pixels:   flat array of pixel values (width * height * channels bytes)
 * width:    image width
 * height:   image height
 * channels: 1, 3, or 4
 * compress: PIX_COMPRESS_NONE or PIX_COMPRESS_ZLIB
 * out_data: set to newly allocated buffer — caller must free()
 * out_size: set to byte length of out_data
 *
 * Returns PIX_OK on success, negative error code on failure.
 */
pix_err_t pix_encode(
    const uint8_t *pixels,
    uint32_t       width,
    uint32_t       height,
    uint8_t        channels,
    uint8_t        compress,
    uint8_t      **out_data,
    size_t        *out_size
);

/*
 * pix_decode — decode PIX format bytes into a pix_image_t
 *
 * data:     pointer to PIX file bytes
 * size:     byte length of data
 * out_img:  filled on success — call pix_image_free() when done
 *
 * Returns PIX_OK on success, negative error code on failure.
 */
pix_err_t pix_decode(
    const uint8_t  *data,
    size_t          size,
    pix_image_t    *out_img
);

/*
 * pix_encode_file / pix_decode_file — convenience file I/O wrappers
 */
pix_err_t pix_encode_file(
    const char    *path,
    const uint8_t *pixels,
    uint32_t       width,
    uint32_t       height,
    uint8_t        channels,
    uint8_t        compress
);

pix_err_t pix_decode_file(
    const char  *path,
    pix_image_t *out_img
);

/* ─────────────────────────────────────────────────────────────
 * PIXV VIDEO — STRUCTS
 * ───────────────────────────────────────────────────────────── */

/*
 * pixv_t — holds a decoded video
 *
 * frames:       array of frame pixel buffers (frame_count entries)
 *               each frame is width * height * channels bytes
 *               caller owns this memory; free with pixv_free()
 */
typedef struct {
    uint32_t  width;
    uint32_t  height;
    uint8_t   channels;
    double    fps;
    uint32_t  frame_count;
    uint8_t **frames;        /* frames[i] = pixel buffer for frame i */
} pixv_t;

void pixv_free(pixv_t *v);

/* ─────────────────────────────────────────────────────────────
 * PIXV VIDEO — ENCODE / DECODE
 * ───────────────────────────────────────────────────────────── */

/*
 * pixv_encode — encode an array of frames into PIXV format bytes
 *
 * frames:      array of frame pixel buffers (each width*height*channels bytes)
 * frame_count: number of frames
 * width:       frame width
 * height:      frame height
 * channels:    1, 3, or 4
 * fps:         frames per second
 * compress:    PIX_COMPRESS_NONE or PIX_COMPRESS_ZLIB
 * out_data:    set to newly allocated buffer — caller must free()
 * out_size:    set to byte length of out_data
 */
pix_err_t pixv_encode(
    uint8_t * const *frames,
    uint32_t         frame_count,
    uint32_t         width,
    uint32_t         height,
    uint8_t          channels,
    double           fps,
    uint8_t          compress,
    uint8_t        **out_data,
    size_t          *out_size
);

/*
 * pixv_decode — decode PIXV format bytes into a pixv_t
 */
pix_err_t pixv_decode(
    const uint8_t *data,
    size_t         size,
    pixv_t        *out_vid
);

/*
 * pixv_encode_file / pixv_decode_file — convenience file I/O wrappers
 */
pix_err_t pixv_encode_file(
    const char      *path,
    uint8_t * const *frames,
    uint32_t         frame_count,
    uint32_t         width,
    uint32_t         height,
    uint8_t          channels,
    double           fps,
    uint8_t          compress
);

pix_err_t pixv_decode_file(
    const char *path,
    pixv_t     *out_vid
);

/* ─────────────────────────────────────────────────────────────
 * CHECKSUM UTILITY
 * ───────────────────────────────────────────────────────────── */

/*
 * pix_sha256 — compute SHA-256 of pixel data
 *
 * out_hex: must point to a buffer of at least 65 bytes
 *          filled with null-terminated hex string of the hash
 */
void pix_sha256(const uint8_t *data, size_t len, char *out_hex);

#endif /* PIX_H */
