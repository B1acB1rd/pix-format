/*
 * example.c — demonstrate PIX and PIXV encode/decode in C
 *
 * Compile (no compression):
 *   gcc -o example example.c ../pix.c
 *
 * Compile (with zlib compression):
 *   gcc -o example example.c ../pix.c -lz -DPIX_USE_ZLIB
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pix.h"

/* ─── helper: print pass/fail ─── */
static void check(int condition, const char *label) {
    printf("  [%s] %s\n", condition ? "✓" : "✗", label);
}

/* ─────────────────────────────────────────────────────────────
 * TEST 1: PIX image roundtrip
 * ───────────────────────────────────────────────────────────── */
static void test_pix_image(void) {
    printf("\n=== PIX Image Roundtrip ===\n");

    /* Create a 4×3 RGB test image */
    uint32_t width = 4, height = 3;
    uint8_t  channels = 3;
    uint8_t  pixels[] = {
        255, 0,   0,    0, 255,   0,    0,   0, 255,  255, 255,   0,  /* row 0 */
        255, 128, 0,  128,   0, 255,    0, 255, 128,   64,  64,  64,  /* row 1 */
         10,  20, 30,  40,  50,  60,   70,  80,  90,  100, 110, 120,  /* row 2 */
    };
    size_t pixel_count = width * height * channels;

    printf("  Input: %ux%u RGB, %zu bytes\n", width, height, pixel_count);

    /* Compute checksum of original pixels */
    char original_hash[65];
    pix_sha256(pixels, pixel_count, original_hash);
    printf("  SHA-256 (original): %.16s...\n", original_hash);

    /* Encode to PIX (raw, no compression) */
    uint8_t *encoded = NULL;
    size_t   enc_size = 0;
    pix_err_t err = pix_encode(pixels, width, height, channels,
                                PIX_COMPRESS_NONE, &encoded, &enc_size);
    check(err == PIX_OK, "pix_encode() returned PIX_OK");
    printf("  Encoded size: %zu bytes (header=%d + body=%zu)\n",
           enc_size, PIX_HEADER_SIZE, enc_size - PIX_HEADER_SIZE);

    /* Verify header bytes manually */
    check(memcmp(encoded, "PIX1", 4) == 0, "Magic bytes are 'PIX1'");
    check(encoded[12] == 3, "Channels field = 3 (RGB)");
    check(encoded[13] == 0, "Compression field = 0 (none)");

    /* Decode back */
    pix_image_t img = {0};
    err = pix_decode(encoded, enc_size, &img);
    check(err == PIX_OK, "pix_decode() returned PIX_OK");
    check(img.width    == width,    "Width restored correctly");
    check(img.height   == height,   "Height restored correctly");
    check(img.channels == channels, "Channels restored correctly");

    /* Verify pixel checksum */
    char recovered_hash[65];
    pix_sha256(img.pixels, img.pixel_count, recovered_hash);
    check(strcmp(original_hash, recovered_hash) == 0,
          "SHA-256 pixel checksum MATCHES — pixel-perfect");

    /* Write to file and read back */
    err = pix_encode_file("test_output.pix", pixels, width, height,
                           channels, PIX_COMPRESS_NONE);
    check(err == PIX_OK, "pix_encode_file() succeeded");

    pix_image_t img2 = {0};
    err = pix_decode_file("test_output.pix", &img2);
    check(err == PIX_OK, "pix_decode_file() succeeded");
    check(img2.width == width && img2.height == height, "File roundtrip dimensions match");

    char file_hash[65];
    pix_sha256(img2.pixels, img2.pixel_count, file_hash);
    check(strcmp(original_hash, file_hash) == 0, "File roundtrip pixel checksum MATCHES");

    pix_image_free(&img);
    pix_image_free(&img2);
    free(encoded);
}

/* ─────────────────────────────────────────────────────────────
 * TEST 2: PIXV video roundtrip
 * ───────────────────────────────────────────────────────────── */
static void test_pixv_video(void) {
    printf("\n=== PIXV Video Roundtrip ===\n");

    uint32_t width = 8, height = 6, frame_count = 5;
    uint8_t  channels = 3;
    double   fps = 24.0;
    size_t   frame_size = width * height * channels;

    printf("  Input: %u frames, %ux%u RGB, %.1f fps\n",
           frame_count, width, height, fps);

    /* Create test frames (each frame is a different solid color) */
    uint8_t *frames_buf = (uint8_t *)calloc(frame_count, frame_size);
    uint8_t **frames    = (uint8_t **)malloc(frame_count * sizeof(uint8_t *));

    for (uint32_t i = 0; i < frame_count; i++) {
        frames[i] = frames_buf + i * frame_size;
        /* frame i: R increases, B decreases */
        for (size_t p = 0; p < frame_size; p += 3) {
            frames[i][p+0] = (uint8_t)(i * 50);         /* R */
            frames[i][p+1] = 128;                        /* G */
            frames[i][p+2] = (uint8_t)(255 - i * 50);   /* B */
        }
    }

    /* Compute checksums for all original frames */
    char orig_hashes[5][65];
    for (uint32_t i = 0; i < frame_count; i++)
        pix_sha256(frames[i], frame_size, orig_hashes[i]);

    /* Encode to PIXV */
    uint8_t *encoded = NULL;
    size_t   enc_size = 0;
    pix_err_t err = pixv_encode(
        (uint8_t * const *)frames, frame_count,
        width, height, channels, fps,
        PIX_COMPRESS_NONE, &encoded, &enc_size
    );
    check(err == PIX_OK, "pixv_encode() returned PIX_OK");
    printf("  Encoded size: %zu bytes\n", enc_size);

    /* Verify header */
    check(memcmp(encoded, "PIXV", 4) == 0, "Magic bytes are 'PIXV'");

    /* Decode back */
    pixv_t vid = {0};
    err = pixv_decode(encoded, enc_size, &vid);
    check(err == PIX_OK, "pixv_decode() returned PIX_OK");
    check(vid.frame_count == frame_count, "Frame count restored");
    check(vid.fps == fps, "FPS restored exactly");
    check(vid.width == width && vid.height == height, "Dimensions restored");

    /* Verify every frame pixel-perfect */
    int all_match = 1;
    for (uint32_t i = 0; i < frame_count; i++) {
        char rec_hash[65];
        pix_sha256(vid.frames[i], frame_size, rec_hash);
        if (strcmp(orig_hashes[i], rec_hash) != 0) {
            printf("  [✗] Frame %u checksum MISMATCH\n", i);
            all_match = 0;
        }
    }
    check(all_match, "All frame SHA-256 checksums MATCH — pixel-perfect");

    /* File roundtrip */
    err = pixv_encode_file("test_output.pixv",
                            (uint8_t * const *)frames, frame_count,
                            width, height, channels, fps, PIX_COMPRESS_NONE);
    check(err == PIX_OK, "pixv_encode_file() succeeded");

    pixv_t vid2 = {0};
    err = pixv_decode_file("test_output.pixv", &vid2);
    check(err == PIX_OK, "pixv_decode_file() succeeded");
    check(vid2.frame_count == frame_count, "File roundtrip frame count matches");

    pixv_free(&vid);
    pixv_free(&vid2);
    free(encoded);
    free(frames);
    free(frames_buf);
}

/* ─────────────────────────────────────────────────────────────
 * TEST 3: Error handling
 * ───────────────────────────────────────────────────────────── */
static void test_errors(void) {
    printf("\n=== Error Handling ===\n");

    pix_image_t img = {0};
    pix_err_t err;

    /* Wrong magic */
    uint8_t bad_magic[] = "JPEG\x00\x00\x00\x04\x00\x00\x00\x03\x03\x00\x00\x00";
    err = pix_decode(bad_magic, 16, &img);
    check(err == PIX_ERR_MAGIC, "Rejects wrong magic bytes");
    printf("  Error message: \"%s\"\n", pix_strerror(err));

    /* Null pointer */
    err = pix_decode(NULL, 0, &img);
    check(err == PIX_ERR_NULL, "Rejects NULL pointer");

    /* Too short */
    uint8_t short_buf[] = "PIX1";
    err = pix_decode(short_buf, 4, &img);
    check(err == PIX_ERR_SIZE, "Rejects truncated file");
}

/* ─────────────────────────────────────────────────────────────
 * MAIN
 * ───────────────────────────────────────────────────────────── */
int main(void) {
    printf("PIX Format — C Implementation Test\n");
    printf("====================================\n");

    test_pix_image();
    test_pixv_video();
    test_errors();

    printf("\nDone.\n");
    return 0;
}
