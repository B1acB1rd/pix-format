/*
 * pix.c — PIX/PIXV lossless image and video format — C implementation
 *
 * Compile without zlib (raw mode only):
 *   gcc -o pix pix.c
 *
 * Compile with zlib (enables compression):
 *   gcc -o pix pix.c -lz -DPIX_USE_ZLIB
 *
 * License: MIT
 */

#include "pix.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifdef PIX_USE_ZLIB
#include <zlib.h>
#endif

/* ─────────────────────────────────────────────────────────────
 * INTERNAL UTILITIES
 * ───────────────────────────────────────────────────────────── */

/* Write a uint32 in big-endian to buf */
static void write_u32_be(uint8_t *buf, uint32_t val) {
    buf[0] = (val >> 24) & 0xFF;
    buf[1] = (val >> 16) & 0xFF;
    buf[2] = (val >>  8) & 0xFF;
    buf[3] = (val >>  0) & 0xFF;
}

/* Read a uint32 in big-endian from buf */
static uint32_t read_u32_be(const uint8_t *buf) {
    return ((uint32_t)buf[0] << 24)
         | ((uint32_t)buf[1] << 16)
         | ((uint32_t)buf[2] <<  8)
         | ((uint32_t)buf[3] <<  0);
}

/* Read entire file into a malloc'd buffer. Caller must free(). */
static uint8_t *read_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (sz <= 0) { fclose(f); return NULL; }

    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }

    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf); fclose(f); return NULL;
    }

    fclose(f);
    *out_size = (size_t)sz;
    return buf;
}

/* Write buffer to file */
static int write_file(const char *path, const uint8_t *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t written = fwrite(data, 1, size, f);
    fclose(f);
    return (written == size) ? 0 : -1;
}

/* ─────────────────────────────────────────────────────────────
 * ERROR STRINGS
 * ───────────────────────────────────────────────────────────── */

const char *pix_strerror(pix_err_t err) {
    switch (err) {
        case PIX_OK:             return "OK";
        case PIX_ERR_NULL:       return "Null pointer";
        case PIX_ERR_MAGIC:      return "Invalid magic bytes (not a PIX/PIXV file)";
        case PIX_ERR_CHANNELS:   return "Unsupported channel count (must be 1, 3, or 4)";
        case PIX_ERR_SIZE:       return "Body size mismatch";
        case PIX_ERR_ALLOC:      return "Memory allocation failed";
        case PIX_ERR_COMPRESS:   return "Compression/decompression error";
        case PIX_ERR_IO:         return "File I/O error";
        case PIX_ERR_UNSUPPORTED:return "Compression not available (rebuild with -DPIX_USE_ZLIB)";
        default:                 return "Unknown error";
    }
}

/* ─────────────────────────────────────────────────────────────
 * COMPRESSION HELPERS
 * ───────────────────────────────────────────────────────────── */

/*
 * compress_zlib — compress src into a new malloc'd buffer
 * Returns PIX_OK and sets *out / *out_size on success.
 */
static pix_err_t compress_zlib(
    const uint8_t *src, size_t src_size,
    uint8_t **out, size_t *out_size)
{
#ifdef PIX_USE_ZLIB
    uLongf bound = compressBound((uLong)src_size);
    uint8_t *buf = (uint8_t *)malloc(bound);
    if (!buf) return PIX_ERR_ALLOC;

    uLongf actual = bound;
    int rc = compress2(buf, &actual, src, (uLong)src_size, Z_BEST_COMPRESSION);
    if (rc != Z_OK) { free(buf); return PIX_ERR_COMPRESS; }

    *out      = buf;
    *out_size = (size_t)actual;
    return PIX_OK;
#else
    (void)src; (void)src_size; (void)out; (void)out_size;
    return PIX_ERR_UNSUPPORTED;
#endif
}

/*
 * decompress_zlib — decompress src into a new malloc'd buffer
 * expected_size: the known decompressed size (from header)
 */
static pix_err_t decompress_zlib(
    const uint8_t *src, size_t src_size,
    size_t expected_size,
    uint8_t **out)
{
#ifdef PIX_USE_ZLIB
    uint8_t *buf = (uint8_t *)malloc(expected_size);
    if (!buf) return PIX_ERR_ALLOC;

    uLongf actual = (uLongf)expected_size;
    int rc = uncompress(buf, &actual, src, (uLong)src_size);
    if (rc != Z_OK || actual != (uLongf)expected_size) {
        free(buf); return PIX_ERR_COMPRESS;
    }

    *out = buf;
    return PIX_OK;
#else
    (void)src; (void)src_size; (void)expected_size; (void)out;
    return PIX_ERR_UNSUPPORTED;
#endif
}

/* ─────────────────────────────────────────────────────────────
 * PIX IMAGE — FREE
 * ───────────────────────────────────────────────────────────── */

void pix_image_free(pix_image_t *img) {
    if (img && img->pixels) {
        free(img->pixels);
        img->pixels = NULL;
    }
}

/* ─────────────────────────────────────────────────────────────
 * PIX IMAGE — ENCODE
 * ───────────────────────────────────────────────────────────── */

pix_err_t pix_encode(
    const uint8_t *pixels,
    uint32_t       width,
    uint32_t       height,
    uint8_t        channels,
    uint8_t        compress,
    uint8_t      **out_data,
    size_t        *out_size)
{
    if (!pixels || !out_data || !out_size) return PIX_ERR_NULL;
    if (channels != 1 && channels != 3 && channels != 4)
        return PIX_ERR_CHANNELS;

    size_t raw_size = (size_t)width * height * channels;

    /* ── prepare body (compressed or raw) ── */
    const uint8_t *body     = pixels;
    size_t         body_size = raw_size;
    uint8_t       *compressed_buf = NULL;
    uint8_t        compression_flag = PIX_COMPRESS_NONE;

    if (compress == PIX_COMPRESS_ZLIB) {
        pix_err_t err = compress_zlib(pixels, raw_size,
                                      &compressed_buf, &body_size);
        if (err != PIX_OK) return err;
        body = compressed_buf;
        compression_flag = PIX_COMPRESS_ZLIB;
    }

    /* ── allocate output: header + body ── */
    size_t total = PIX_HEADER_SIZE + body_size;
    uint8_t *out = (uint8_t *)malloc(total);
    if (!out) {
        free(compressed_buf);
        return PIX_ERR_ALLOC;
    }

    /* ── write header ── */
    memcpy(out + 0, PIX_MAGIC, 4);          /* magic: PIX1            */
    write_u32_be(out + 4,  width);           /* width                  */
    write_u32_be(out + 8,  height);          /* height                 */
    out[12] = channels;                      /* channels               */
    out[13] = compression_flag;              /* compression            */
    out[14] = 0x00;                          /* reserved               */
    out[15] = 0x00;                          /* reserved               */

    /* ── write body ── */
    memcpy(out + PIX_HEADER_SIZE, body, body_size);

    free(compressed_buf);

    *out_data = out;
    *out_size = total;
    return PIX_OK;
}

/* ─────────────────────────────────────────────────────────────
 * PIX IMAGE — DECODE
 * ───────────────────────────────────────────────────────────── */

pix_err_t pix_decode(
    const uint8_t *data,
    size_t         size,
    pix_image_t   *out_img)
{
    if (!data || !out_img) return PIX_ERR_NULL;
    if (size < PIX_HEADER_SIZE) return PIX_ERR_SIZE;

    /* ── validate magic ── */
    if (memcmp(data, PIX_MAGIC, 4) != 0) return PIX_ERR_MAGIC;

    /* ── parse header ── */
    uint32_t width    = read_u32_be(data + 4);
    uint32_t height   = read_u32_be(data + 8);
    uint8_t  channels = data[12];
    uint8_t  compress = data[13];

    if (channels != 1 && channels != 3 && channels != 4)
        return PIX_ERR_CHANNELS;

    size_t raw_size  = (size_t)width * height * channels;
    size_t body_size = size - PIX_HEADER_SIZE;
    const uint8_t *body = data + PIX_HEADER_SIZE;

    /* ── decode body ── */
    uint8_t *pixels = NULL;

    if (compress == PIX_COMPRESS_NONE) {
        if (body_size != raw_size) return PIX_ERR_SIZE;
        pixels = (uint8_t *)malloc(raw_size);
        if (!pixels) return PIX_ERR_ALLOC;
        memcpy(pixels, body, raw_size);

    } else if (compress == PIX_COMPRESS_ZLIB) {
        pix_err_t err = decompress_zlib(body, body_size, raw_size, &pixels);
        if (err != PIX_OK) return err;

    } else {
        return PIX_ERR_UNSUPPORTED;
    }

    /* ── fill output struct ── */
    out_img->width       = width;
    out_img->height      = height;
    out_img->channels    = channels;
    out_img->pixels      = pixels;
    out_img->pixel_count = raw_size;

    return PIX_OK;
}

/* ─────────────────────────────────────────────────────────────
 * PIX IMAGE — FILE I/O
 * ───────────────────────────────────────────────────────────── */

pix_err_t pix_encode_file(
    const char    *path,
    const uint8_t *pixels,
    uint32_t       width,
    uint32_t       height,
    uint8_t        channels,
    uint8_t        compress)
{
    uint8_t *data = NULL;
    size_t   size = 0;

    pix_err_t err = pix_encode(pixels, width, height, channels, compress,
                                &data, &size);
    if (err != PIX_OK) return err;

    if (write_file(path, data, size) != 0) {
        free(data);
        return PIX_ERR_IO;
    }

    free(data);
    return PIX_OK;
}

pix_err_t pix_decode_file(const char *path, pix_image_t *out_img) {
    size_t   size = 0;
    uint8_t *data = read_file(path, &size);
    if (!data) return PIX_ERR_IO;

    pix_err_t err = pix_decode(data, size, out_img);
    free(data);
    return err;
}

/* ─────────────────────────────────────────────────────────────
 * PIXV VIDEO — FREE
 * ───────────────────────────────────────────────────────────── */

void pixv_free(pixv_t *v) {
    if (!v) return;
    if (v->frames) {
        for (uint32_t i = 0; i < v->frame_count; i++) {
            free(v->frames[i]);
        }
        free(v->frames);
        v->frames = NULL;
    }
}

/* ─────────────────────────────────────────────────────────────
 * PIXV VIDEO — ENCODE
 * ───────────────────────────────────────────────────────────── */

pix_err_t pixv_encode(
    uint8_t * const *frames,
    uint32_t         frame_count,
    uint32_t         width,
    uint32_t         height,
    uint8_t          channels,
    double           fps,
    uint8_t          compress,
    uint8_t        **out_data,
    size_t          *out_size)
{
    if (!frames || !out_data || !out_size) return PIX_ERR_NULL;
    if (channels != 1 && channels != 3 && channels != 4)
        return PIX_ERR_CHANNELS;

    size_t frame_raw_size = (size_t)width * height * channels;
    uint32_t fps_milli    = (uint32_t)(fps * 1000.0 + 0.5);

    /*
     * ── First pass: compress all frames, compute total size ──
     * We do this before allocating the output so we know the exact size.
     */
    uint8_t **payloads   = (uint8_t **)calloc(frame_count, sizeof(uint8_t *));
    size_t   *pay_sizes  = (size_t   *)calloc(frame_count, sizeof(size_t));
    if (!payloads || !pay_sizes) {
        free(payloads); free(pay_sizes);
        return PIX_ERR_ALLOC;
    }

    size_t total_body = 0;

    for (uint32_t i = 0; i < frame_count; i++) {
        if (compress == PIX_COMPRESS_ZLIB) {
            pix_err_t err = compress_zlib(frames[i], frame_raw_size,
                                          &payloads[i], &pay_sizes[i]);
            if (err != PIX_OK) {
                for (uint32_t j = 0; j < i; j++) free(payloads[j]);
                free(payloads); free(pay_sizes);
                return err;
            }
        } else {
            payloads[i]  = (uint8_t *)malloc(frame_raw_size);
            if (!payloads[i]) {
                for (uint32_t j = 0; j < i; j++) free(payloads[j]);
                free(payloads); free(pay_sizes);
                return PIX_ERR_ALLOC;
            }
            memcpy(payloads[i], frames[i], frame_raw_size);
            pay_sizes[i] = frame_raw_size;
        }
        total_body += 4 + pay_sizes[i];   /* 4-byte length prefix */
    }

    /* ── Allocate output buffer ── */
    size_t total = PIXV_HEADER_SIZE + total_body;
    uint8_t *out = (uint8_t *)malloc(total);
    if (!out) {
        for (uint32_t i = 0; i < frame_count; i++) free(payloads[i]);
        free(payloads); free(pay_sizes);
        return PIX_ERR_ALLOC;
    }

    /* ── Write global header ── */
    memcpy(out + 0,  PIXV_MAGIC, 4);          /* PIXV              */
    write_u32_be(out + 4,  width);             /* width             */
    write_u32_be(out + 8,  height);            /* height            */
    out[12] = channels;                        /* channels          */
    out[13] = compress;                        /* compression flag  */
    write_u32_be(out + 14, frame_count);       /* frame count       */
    write_u32_be(out + 18, fps_milli);         /* fps * 1000        */
    memset(out + 22, 0, 10);                   /* reserved (10 bytes) */

    /* ── Write frame blocks ── */
    size_t offset = PIXV_HEADER_SIZE;
    for (uint32_t i = 0; i < frame_count; i++) {
        write_u32_be(out + offset, (uint32_t)pay_sizes[i]);
        offset += 4;
        memcpy(out + offset, payloads[i], pay_sizes[i]);
        offset += pay_sizes[i];
        free(payloads[i]);
    }

    free(payloads);
    free(pay_sizes);

    *out_data = out;
    *out_size = total;
    return PIX_OK;
}

/* ─────────────────────────────────────────────────────────────
 * PIXV VIDEO — DECODE
 * ───────────────────────────────────────────────────────────── */

pix_err_t pixv_decode(
    const uint8_t *data,
    size_t         size,
    pixv_t        *out_vid)
{
    if (!data || !out_vid) return PIX_ERR_NULL;
    if (size < PIXV_HEADER_SIZE) return PIX_ERR_SIZE;

    /* ── Validate magic ── */
    if (memcmp(data, PIXV_MAGIC, 4) != 0) return PIX_ERR_MAGIC;

    /* ── Parse global header ── */
    uint32_t width       = read_u32_be(data + 4);
    uint32_t height      = read_u32_be(data + 8);
    uint8_t  channels    = data[12];
    uint8_t  compress    = data[13];
    uint32_t frame_count = read_u32_be(data + 14);
    uint32_t fps_milli   = read_u32_be(data + 18);

    if (channels != 1 && channels != 3 && channels != 4)
        return PIX_ERR_CHANNELS;

    size_t frame_raw_size = (size_t)width * height * channels;
    double fps = fps_milli / 1000.0;

    /* ── Allocate frames array ── */
    uint8_t **frames = (uint8_t **)calloc(frame_count, sizeof(uint8_t *));
    if (!frames) return PIX_ERR_ALLOC;

    size_t offset = PIXV_HEADER_SIZE;

    for (uint32_t i = 0; i < frame_count; i++) {
        if (offset + 4 > size) {
            /* truncated file */
            for (uint32_t j = 0; j < i; j++) free(frames[j]);
            free(frames);
            return PIX_ERR_SIZE;
        }

        uint32_t payload_len = read_u32_be(data + offset);
        offset += 4;

        if (offset + payload_len > size) {
            for (uint32_t j = 0; j < i; j++) free(frames[j]);
            free(frames);
            return PIX_ERR_SIZE;
        }

        const uint8_t *payload = data + offset;
        offset += payload_len;

        if (compress == PIX_COMPRESS_ZLIB) {
            pix_err_t err = decompress_zlib(payload, payload_len,
                                            frame_raw_size, &frames[i]);
            if (err != PIX_OK) {
                for (uint32_t j = 0; j < i; j++) free(frames[j]);
                free(frames);
                return err;
            }
        } else {
            if (payload_len != frame_raw_size) {
                for (uint32_t j = 0; j < i; j++) free(frames[j]);
                free(frames);
                return PIX_ERR_SIZE;
            }
            frames[i] = (uint8_t *)malloc(frame_raw_size);
            if (!frames[i]) {
                for (uint32_t j = 0; j < i; j++) free(frames[j]);
                free(frames);
                return PIX_ERR_ALLOC;
            }
            memcpy(frames[i], payload, frame_raw_size);
        }
    }

    /* ── Fill output struct ── */
    out_vid->width       = width;
    out_vid->height      = height;
    out_vid->channels    = channels;
    out_vid->fps         = fps;
    out_vid->frame_count = frame_count;
    out_vid->frames      = frames;

    return PIX_OK;
}

/* ─────────────────────────────────────────────────────────────
 * PIXV VIDEO — FILE I/O
 * ───────────────────────────────────────────────────────────── */

pix_err_t pixv_encode_file(
    const char      *path,
    uint8_t * const *frames,
    uint32_t         frame_count,
    uint32_t         width,
    uint32_t         height,
    uint8_t          channels,
    double           fps,
    uint8_t          compress)
{
    uint8_t *data = NULL;
    size_t   size = 0;

    pix_err_t err = pixv_encode(frames, frame_count, width, height,
                                 channels, fps, compress, &data, &size);
    if (err != PIX_OK) return err;

    if (write_file(path, data, size) != 0) {
        free(data); return PIX_ERR_IO;
    }
    free(data);
    return PIX_OK;
}

pix_err_t pixv_decode_file(const char *path, pixv_t *out_vid) {
    size_t   size = 0;
    uint8_t *data = read_file(path, &size);
    if (!data) return PIX_ERR_IO;

    pix_err_t err = pixv_decode(data, size, out_vid);
    free(data);
    return err;
}

/* ─────────────────────────────────────────────────────────────
 * SHA-256 — minimal self-contained implementation
 * Based on public domain implementation by Brad Conte.
 * ───────────────────────────────────────────────────────────── */

typedef struct {
    uint8_t  data[64];
    uint32_t datalen;
    uint64_t bitlen;
    uint32_t state[8];
} sha256_ctx;

static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
    0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
    0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
    0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
    0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
    0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

#define ROTRIGHT(a,b) (((a) >> (b)) | ((a) << (32-(b))))
#define CH(x,y,z) (((x)&(y))^(~(x)&(z)))
#define MAJ(x,y,z) (((x)&(y))^((x)&(z))^((y)&(z)))
#define EP0(x) (ROTRIGHT(x,2)^ROTRIGHT(x,13)^ROTRIGHT(x,22))
#define EP1(x) (ROTRIGHT(x,6)^ROTRIGHT(x,11)^ROTRIGHT(x,25))
#define SIG0(x) (ROTRIGHT(x,7)^ROTRIGHT(x,18)^((x)>>3))
#define SIG1(x) (ROTRIGHT(x,17)^ROTRIGHT(x,19)^((x)>>10))

static void sha256_transform(sha256_ctx *ctx, const uint8_t data[]) {
    uint32_t a,b,c,d,e,f,g,h,i,j,t1,t2,m[64];
    for (i=0,j=0; i<16; ++i,j+=4)
        m[i] = ((uint32_t)data[j]<<24)|((uint32_t)data[j+1]<<16)
              |((uint32_t)data[j+2]<<8)|((uint32_t)data[j+3]);
    for (; i<64; ++i)
        m[i] = SIG1(m[i-2])+m[i-7]+SIG0(m[i-15])+m[i-16];
    a=ctx->state[0]; b=ctx->state[1]; c=ctx->state[2]; d=ctx->state[3];
    e=ctx->state[4]; f=ctx->state[5]; g=ctx->state[6]; h=ctx->state[7];
    for (i=0; i<64; ++i) {
        t1=h+EP1(e)+CH(e,f,g)+K[i]+m[i];
        t2=EP0(a)+MAJ(a,b,c);
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    ctx->state[0]+=a; ctx->state[1]+=b; ctx->state[2]+=c; ctx->state[3]+=d;
    ctx->state[4]+=e; ctx->state[5]+=f; ctx->state[6]+=g; ctx->state[7]+=h;
}

static void sha256_init(sha256_ctx *ctx) {
    ctx->datalen = 0; ctx->bitlen  = 0;
    ctx->state[0]=0x6a09e667; ctx->state[1]=0xbb67ae85;
    ctx->state[2]=0x3c6ef372; ctx->state[3]=0xa54ff53a;
    ctx->state[4]=0x510e527f; ctx->state[5]=0x9b05688c;
    ctx->state[6]=0x1f83d9ab; ctx->state[7]=0x5be0cd19;
}

static void sha256_update(sha256_ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final(sha256_ctx *ctx, uint8_t hash[32]) {
    uint32_t i = ctx->datalen;
    ctx->data[i++] = 0x80;
    if (ctx->datalen < 56) {
        while (i < 56) ctx->data[i++] = 0x00;
    } else {
        while (i < 64) ctx->data[i++] = 0x00;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }
    ctx->bitlen += ctx->datalen * 8;
    ctx->data[63] = (uint8_t)(ctx->bitlen);
    ctx->data[62] = (uint8_t)(ctx->bitlen >> 8);
    ctx->data[61] = (uint8_t)(ctx->bitlen >> 16);
    ctx->data[60] = (uint8_t)(ctx->bitlen >> 24);
    ctx->data[59] = (uint8_t)(ctx->bitlen >> 32);
    ctx->data[58] = (uint8_t)(ctx->bitlen >> 40);
    ctx->data[57] = (uint8_t)(ctx->bitlen >> 48);
    ctx->data[56] = (uint8_t)(ctx->bitlen >> 56);
    sha256_transform(ctx, ctx->data);
    for (i = 0; i < 4; ++i) {
        hash[i]    = (ctx->state[0] >> (24-i*8)) & 0xFF;
        hash[i+4]  = (ctx->state[1] >> (24-i*8)) & 0xFF;
        hash[i+8]  = (ctx->state[2] >> (24-i*8)) & 0xFF;
        hash[i+12] = (ctx->state[3] >> (24-i*8)) & 0xFF;
        hash[i+16] = (ctx->state[4] >> (24-i*8)) & 0xFF;
        hash[i+20] = (ctx->state[5] >> (24-i*8)) & 0xFF;
        hash[i+24] = (ctx->state[6] >> (24-i*8)) & 0xFF;
        hash[i+28] = (ctx->state[7] >> (24-i*8)) & 0xFF;
    }
}

void pix_sha256(const uint8_t *data, size_t len, char *out_hex) {
    sha256_ctx ctx;
    uint8_t hash[32];
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, hash);
    for (int i = 0; i < 32; i++)
        sprintf(out_hex + i*2, "%02x", hash[i]);
    out_hex[64] = '\0';
}
