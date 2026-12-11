/* ps2vk-fontc: bakes a TrueType font at fixed pixel sizes into a .pvf file for the GUI library. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define PVF_MAGIC   0x464B5650u /* "PVKF" */
#define PVF_VERSION 1u
#define MAX_SIZES   8
#define MAX_GLYPHS  191 /* 0x20..0x7E and 0xA0..0xFF */
#define MAX_ATLAS   1024
#define FALLBACK    0x3F

typedef struct Glyph {
    uint32_t codepoint;
    float    advance, bearingX, bearingY;
    int      width, height;
    int      x, y;           /* place in the atlas */
    unsigned char *coverage; /* width * height bytes, 0..255 */
} Glyph;

typedef struct Kerning {
    uint32_t left, right;
    float    advance;
} Kerning;

typedef struct Size {
    float    pixelSize, ascent, descent, lineHeight;
    Glyph    glyphs[MAX_GLYPHS];
    uint32_t glyphCount;
    Kerning *kerning;
    uint32_t kerningCount;
} Size;

static Size sizes[MAX_SIZES];
static uint32_t sizeCount;

static void put_u32(FILE *f, uint32_t v)
{
    unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
    fwrite(b, 1, 4, f);
}

static void put_f32(FILE *f, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, 4);
    put_u32(f, bits);
}

/* The 360 engine's bake, with coverage bitmaps in place of its SDF. */
static int bake(const stbtt_fontinfo *info, Size *s, float pixelSize)
{
    const float scale = stbtt_ScaleForPixelHeight(info, pixelSize);
    int ascent, descent, lineGap;
    uint32_t cp, a, b;

    for (cp = 0x20; cp <= 0xFF; cp++) {
        Glyph *g;
        int advance, leftBearing, xoff = 0, yoff = 0;

        if ((cp > 0x7E && cp < 0xA0) || stbtt_FindGlyphIndex(info, (int)cp) == 0)
            continue;
        g = &s->glyphs[s->glyphCount++];
        stbtt_GetCodepointHMetrics(info, (int)cp, &advance, &leftBearing);
        g->codepoint = cp;
        g->advance   = (float)advance * scale;
        g->coverage  = stbtt_GetCodepointBitmap(info, scale, scale, (int)cp, &g->width, &g->height, &xoff, &yoff);
        if (!g->coverage || g->width <= 0 || g->height <= 0) {
            g->width = g->height = 0;
            continue;
        }
        g->bearingX = (float)xoff;
        g->bearingY = (float)-yoff;
    }
    s->kerning = malloc(sizeof(Kerning) * s->glyphCount * s->glyphCount);
    if (!s->kerning)
        return 0;
    for (a = 0; a < s->glyphCount; a++)
        for (b = 0; b < s->glyphCount; b++) {
            int amount = stbtt_GetCodepointKernAdvance(info, (int)s->glyphs[a].codepoint, (int)s->glyphs[b].codepoint);
            if (amount != 0) {
                Kerning *k = &s->kerning[s->kerningCount++];
                k->left    = s->glyphs[a].codepoint;
                k->right   = s->glyphs[b].codepoint;
                k->advance = (float)amount * scale;
            }
        }
    stbtt_GetFontVMetrics(info, &ascent, &descent, &lineGap);
    s->pixelSize  = pixelSize;
    s->ascent     = (float)ascent * scale;
    s->descent    = (float)descent * scale;
    s->lineHeight = (float)(ascent - descent + lineGap) * scale;
    return 1;
}

/* Rows of glyphs, left to right, one texel apart. Returns 0 when the atlas is too small. */
static int pack(int width, int height)
{
    int x = 1, y = 1, rowHeight = 0;
    uint32_t s, i;

    for (s = 0; s < sizeCount; s++)
        for (i = 0; i < sizes[s].glyphCount; i++) {
            Glyph *g = &sizes[s].glyphs[i];
            if (!g->width)
                continue;
            if (x + g->width + 1 > width) {
                x = 1;
                y += rowHeight + 1;
                rowHeight = 0;
            }
            if (g->width + 2 > width || y + g->height + 1 > height)
                return 0;
            g->x = x;
            g->y = y;
            x += g->width + 1;
            if (g->height > rowHeight)
                rowHeight = g->height;
        }
    return 1;
}

int main(int argc, char **argv)
{
    const char *in = NULL, *out = NULL;
    float want[MAX_SIZES];
    unsigned char *ttf, *atlas;
    stbtt_fontinfo info;
    int width = 0, height = 0, offset, i, area, w, h;
    uint32_t s, k;
    long length;
    FILE *f;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc)
            out = argv[++i];
        else if (!in)
            in = argv[i];
        else if (sizeCount < MAX_SIZES && atof(argv[i]) >= 4.0 && atof(argv[i]) <= 256.0)
            want[sizeCount++] = (float)atof(argv[i]);
        else {
            fprintf(stderr, "fontc: bad argument %s (at most %d sizes, each 4 to 256)\n", argv[i], MAX_SIZES);
            return 1;
        }
    }
    if (!in || !out || !sizeCount) {
        fprintf(stderr, "usage: fontc font.ttf -o font.pvf size [size ...]\n");
        return 1;
    }
    /* Ascending, so the library's search for the nearest size is a walk. */
    for (s = 0; s < sizeCount; s++)
        for (k = s + 1; k < sizeCount; k++)
            if (want[k] < want[s]) {
                float t = want[s];
                want[s] = want[k];
                want[k] = t;
            }

    f = fopen(in, "rb");
    if (!f) {
        fprintf(stderr, "fontc: cannot open %s\n", in);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    length = ftell(f);
    fseek(f, 0, SEEK_SET);
    ttf = malloc((size_t)length);
    if (!ttf || fread(ttf, 1, (size_t)length, f) != (size_t)length) {
        fprintf(stderr, "fontc: cannot read %s\n", in);
        return 1;
    }
    fclose(f);
    offset = stbtt_GetFontOffsetForIndex(ttf, 0);
    if (offset < 0 || !stbtt_InitFont(&info, ttf, offset) || stbtt_FindGlyphIndex(&info, FALLBACK) == 0) {
        fprintf(stderr, "fontc: %s is not a font with a '?' glyph\n", in);
        return 1;
    }
    for (s = 0; s < sizeCount; s++)
        if (!bake(&info, &sizes[s], want[s])) {
            fprintf(stderr, "fontc: out of memory\n");
            return 1;
        }

    /* The smallest power-of-two atlas the glyphs fit, the wider one of two equal areas. */
    for (area = 64 * 64; area <= MAX_ATLAS * MAX_ATLAS && !width; area *= 2)
        for (w = MAX_ATLAS; w >= 8 && !width; w /= 2) {
            h = area / w;
            if (h < 8 || h > MAX_ATLAS || h > w)
                continue;
            if (pack(w, h)) {
                width  = w;
                height = h;
            }
        }
    if (!width) {
        fprintf(stderr, "fontc: the glyphs do not fit a %dx%d atlas; bake fewer or smaller sizes\n", MAX_ATLAS, MAX_ATLAS);
        return 1;
    }

    /* PSMT4: 4 bits a texel, the texel with the lower x in the low 4 bits of a byte. */
    atlas = calloc(1, (size_t)width * height / 2);
    if (!atlas) {
        fprintf(stderr, "fontc: out of memory\n");
        return 1;
    }
    for (s = 0; s < sizeCount; s++)
        for (k = 0; k < sizes[s].glyphCount; k++) {
            const Glyph *g = &sizes[s].glyphs[k];
            int x, y;
            for (y = 0; y < g->height; y++)
                for (x = 0; x < g->width; x++) {
                    int level = (g->coverage[y * g->width + x] * 15 + 127) / 255;
                    size_t texel = (size_t)(g->y + y) * width + (g->x + x);
                    atlas[texel / 2] |= (unsigned char)(level << ((texel & 1) * 4));
                }
        }

    f = fopen(out, "wb");
    if (!f) {
        fprintf(stderr, "fontc: cannot write %s\n", out);
        return 1;
    }
    put_u32(f, PVF_MAGIC);
    put_u32(f, PVF_VERSION);
    put_u32(f, (uint32_t)width);
    put_u32(f, (uint32_t)height);
    put_u32(f, sizeCount);
    for (s = 0; s < sizeCount; s++) {
        const Size *z = &sizes[s];
        put_f32(f, z->pixelSize);
        put_f32(f, z->ascent);
        put_f32(f, z->descent);
        put_f32(f, z->lineHeight);
        put_u32(f, z->glyphCount);
        put_u32(f, z->kerningCount);
        for (k = 0; k < z->glyphCount; k++) {
            const Glyph *g = &z->glyphs[k];
            put_u32(f, g->codepoint);
            put_f32(f, g->advance);
            put_f32(f, g->bearingX);
            put_f32(f, g->bearingY);
            put_f32(f, (float)g->width);
            put_f32(f, (float)g->height);
            put_f32(f, (float)g->x);
            put_f32(f, (float)g->y);
            put_f32(f, (float)(g->x + g->width));
            put_f32(f, (float)(g->y + g->height));
        }
        for (k = 0; k < z->kerningCount; k++) {
            put_u32(f, z->kerning[k].left);
            put_u32(f, z->kerning[k].right);
            put_f32(f, z->kerning[k].advance);
        }
    }
    fwrite(atlas, 1, (size_t)width * height / 2, f);
    fclose(f);
    return 0;
}
