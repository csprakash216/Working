/*
 * white2black.c
 *
 * Convert the WHITE pixels of a PNG logo to BLACK using libpng.
 *   - Width and height are NOT changed (no resize / no crop).
 *   - Transparency (alpha) is kept exactly as it is, so the
 *     anti-aliased edges of the logo stay smooth.
 *   - Any non-white colour in the image is left untouched.
 *
 * Every input PNG type is accepted (palette, gray, gray+alpha, RGB,
 * RGBA, 1/2/4/8/16-bit, interlaced, tRNS). Output is 8-bit RGBA PNG.
 *
 * Build : gcc -O2 -Wall -Wextra -o white2black white2black.c -lpng
 * Usage : ./white2black <in.png> <out.png> [threshold]
 *
 *   threshold (0-255, default 200): a pixel is treated as "white"
 *   when its R, G and B are all >= threshold. Lower it (e.g. 150)
 *   if a light-gray fringe remains around the logo; use 255 to
 *   change only pure white (255,255,255).
 */

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    png_uint_32 width;
    png_uint_32 height;
    png_bytep   data;   /* RGBA8, width * height * 4 bytes, one block */
    png_bytepp  rows;   /* row pointers into data                     */
} image_t;

static void image_free(image_t *img)
{
    free(img->rows);
    free(img->data);
    img->rows = NULL;
    img->data = NULL;
}

/* ---------------------------------------------------------------- */
/* Read any PNG and normalise it to 8-bit RGBA                       */
/* ---------------------------------------------------------------- */
static int read_png(const char *path, image_t *img)
{
    png_structp png  = NULL;
    png_infop   info = NULL;
    png_byte    sig[8];
    FILE       *fp;

    img->data = NULL;
    img->rows = NULL;

    fp = fopen(path, "rb");
    if (!fp) {
        perror(path);
        return -1;
    }

    if (fread(sig, 1, sizeof sig, fp) != sizeof sig ||
        png_sig_cmp(sig, 0, sizeof sig) != 0) {
        fprintf(stderr, "%s: not a PNG file\n", path);
        fclose(fp);
        return -1;
    }

    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png)
        info = png_create_info_struct(png);
    if (!png || !info) {
        fprintf(stderr, "libpng: out of memory\n");
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return -1;
    }

    if (setjmp(png_jmpbuf(png))) {          /* libpng error lands here */
        fprintf(stderr, "%s: error while decoding PNG\n", path);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        image_free(img);
        return -1;
    }

    png_init_io(png, fp);
    png_set_sig_bytes(png, sizeof sig);
    png_read_info(png, info);

    img->width  = png_get_image_width(png, info);
    img->height = png_get_image_height(png, info);

    int color = png_get_color_type(png, info);
    int depth = png_get_bit_depth(png, info);

    /* --- normalise every format to 8-bit RGBA --- */
    if (depth == 16)
        png_set_strip_16(png);
    if (color == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
    if (color == PNG_COLOR_TYPE_GRAY && depth < 8)
        png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);
    if (color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);
    if (color == PNG_COLOR_TYPE_RGB  || color == PNG_COLOR_TYPE_GRAY ||
        color == PNG_COLOR_TYPE_PALETTE)
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);   /* opaque alpha */

    png_set_interlace_handling(png);
    png_read_update_info(png, info);

    size_t rowbytes = png_get_rowbytes(png, info);
    if (rowbytes != (size_t)img->width * 4) {
        fprintf(stderr, "%s: unexpected row size after conversion\n", path);
        longjmp(png_jmpbuf(png), 1);
    }

    /* One contiguous buffer: cache friendly, single malloc */
    img->data = malloc(rowbytes * img->height);
    img->rows = malloc(sizeof(png_bytep) * img->height);
    if (!img->data || !img->rows) {
        fprintf(stderr, "out of memory (%ux%u)\n", img->width, img->height);
        longjmp(png_jmpbuf(png), 1);
    }
    for (png_uint_32 y = 0; y < img->height; y++)
        img->rows[y] = img->data + (size_t)y * rowbytes;

    png_read_image(png, img->rows);
    png_read_end(png, NULL);

    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);
    return 0;
}

/* ---------------------------------------------------------------- */
/* White -> Black (single pass, in place, alpha untouched)          */
/* ---------------------------------------------------------------- */
static size_t white_to_black(image_t *img, unsigned threshold)
{
    png_bytep p   = img->data;
    png_bytep end = p + (size_t)img->width * img->height * 4;
    size_t changed = 0;

    for (; p < end; p += 4) {
        /* p[0]=R p[1]=G p[2]=B p[3]=A */
        if (p[0] >= threshold && p[1] >= threshold && p[2] >= threshold) {
            p[0] = p[1] = p[2] = 0;      /* black, keep p[3] (alpha) */
            changed++;
        }
    }
    return changed;
}

/* ---------------------------------------------------------------- */
/* Write 8-bit RGBA PNG with the SAME width and height              */
/* ---------------------------------------------------------------- */
static int write_png(const char *path, const image_t *img)
{
    png_structp png  = NULL;
    png_infop   info = NULL;
    FILE       *fp;

    fp = fopen(path, "wb");
    if (!fp) {
        perror(path);
        return -1;
    }

    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png)
        info = png_create_info_struct(png);
    if (!png || !info) {
        fprintf(stderr, "libpng: out of memory\n");
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return -1;
    }

    if (setjmp(png_jmpbuf(png))) {
        fprintf(stderr, "%s: error while encoding PNG\n", path);
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return -1;
    }

    png_init_io(png, fp);
    png_set_IHDR(png, info, img->width, img->height, 8,
                 PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    png_write_image(png, img->rows);
    png_write_end(png, NULL);

    png_destroy_write_struct(&png, &info);
    if (fclose(fp) != 0) {
        perror(path);
        return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------- */
int main(int argc, char **argv)
{
    image_t  img;
    unsigned threshold = 200;

    if (argc < 3 || argc > 4) {
        fprintf(stderr, "Usage: %s <in.png> <out.png> [threshold 0-255]\n",
                argv[0]);
        return 1;
    }
    if (argc == 4) {
        char *endp;
        long t = strtol(argv[3], &endp, 10);
        if (*endp != '\0' || t < 0 || t > 255) {
            fprintf(stderr, "threshold must be 0-255\n");
            return 1;
        }
        threshold = (unsigned)t;
    }

    if (read_png(argv[1], &img) != 0)
        return 1;

    size_t changed = white_to_black(&img, threshold);

    int rc = write_png(argv[2], &img);
    if (rc == 0)
        printf("%s -> %s : %ux%u, %zu white pixels -> black (threshold %u)\n",
               argv[1], argv[2], img.width, img.height, changed, threshold);

    image_free(&img);
    return rc == 0 ? 0 : 1;
}
