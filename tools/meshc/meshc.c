/* ps2vk-meshc: glTF 2.0 (.gltf, .glb) to a ps2vk model file (PvklModelHeader in ps2vk.h). Runs on the PC. */
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <png.h>

#define CGLTF_IMPLEMENTATION
#include "cgltf.h"

#include "ps2vk.h"
#include "ps2vk_vu1_layout.h"

/* The file is these structures as the PC lays them out: 4-byte members only. */
typedef char mesh_size_check[sizeof(PvklMesh) == 356 ? 1 : -1];
typedef char node_size_check[sizeof(PvklNode) == 76 ? 1 : -1];
typedef char header_size_check[sizeof(PvklModelHeader) == 80 ? 1 : -1];

static void die(const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "meshc: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    exit(1);
}

static void warn(const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "meshc: warning: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
}

static void *xalloc(size_t n)
{
    void *p = calloc(n ? n : 1, 1);

    if (!p)
        die("out of memory");
    return p;
}

/* ---------------------------------------------------------------- growing byte buffers */

typedef struct Buf {
    uint8_t *p;
    size_t   n, cap;
} Buf;

/* Appends n zero bytes and returns their offset. */
static uint32_t buf_reserve(Buf *b, size_t n)
{
    size_t at = b->n;

    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2 + 1024;
        b->p = realloc(b->p, b->cap);
        if (!b->p)
            die("out of memory");
    }
    memset(b->p + at, 0, n);
    b->n += n;
    return (uint32_t)at;
}

static uint32_t buf_add(Buf *b, const void *src, size_t n)
{
    uint32_t at = buf_reserve(b, n);

    memcpy(b->p + at, src, n);
    return at;
}

static void buf_align(Buf *b, size_t a)
{
    if (b->n % a)
        buf_reserve(b, a - b->n % a);
}

/* ---------------------------------------------------------------- formats */

enum { KIND_FLOAT, KIND_SNORM, KIND_UNORM, KIND_USCALED };

typedef struct Fmt {
    const char *name;
    PvkFormat   format;
    int         comps, compBytes, kind;
} Fmt;

static const Fmt vertexFormats[] = {
    { "R32G32B32A32_SFLOAT",  PVK_FORMAT_R32G32B32A32_SFLOAT,  4, 4, KIND_FLOAT },
    { "R32G32B32_SFLOAT",     PVK_FORMAT_R32G32B32_SFLOAT,     3, 4, KIND_FLOAT },
    { "R32G32_SFLOAT",        PVK_FORMAT_R32G32_SFLOAT,        2, 4, KIND_FLOAT },
    { "R16G16B16A16_UNORM",   PVK_FORMAT_R16G16B16A16_UNORM,   4, 2, KIND_UNORM },
    { "R16G16B16A16_USCALED", PVK_FORMAT_R16G16B16A16_USCALED, 4, 2, KIND_USCALED },
    { "R16G16B16A16_SNORM",   PVK_FORMAT_R16G16B16A16_SNORM,   4, 2, KIND_SNORM },
    { "R8G8B8A8_SNORM",       PVK_FORMAT_R8G8B8A8_SNORM,       4, 1, KIND_SNORM },
    { "R16G16B16_SNORM",      PVK_FORMAT_R16G16B16_SNORM,      3, 2, KIND_SNORM },
    { "R16G16B16_UNORM",      PVK_FORMAT_R16G16B16_UNORM,      3, 2, KIND_UNORM },
    { "R16G16_UNORM",         PVK_FORMAT_R16G16_UNORM,         2, 2, KIND_UNORM },
    { "R16G16_SNORM",         PVK_FORMAT_R16G16_SNORM,         2, 2, KIND_SNORM },
    { "R8G8B8A8_UNORM",       PVK_FORMAT_R8G8B8A8_UNORM,       4, 1, KIND_UNORM },
    { "R8G8B8A8_USCALED",     PVK_FORMAT_R8G8B8A8_USCALED,     4, 1, KIND_USCALED },
    { "R8G8B8_SNORM",         PVK_FORMAT_R8G8B8_SNORM,         3, 1, KIND_SNORM },
    { "R8G8B8_UNORM",         PVK_FORMAT_R8G8B8_UNORM,         3, 1, KIND_UNORM },
    { "R8G8_UNORM",           PVK_FORMAT_R8G8_UNORM,           2, 1, KIND_UNORM },
    { "R8G8_SNORM",           PVK_FORMAT_R8G8_SNORM,           2, 1, KIND_SNORM },
};

/* The formats each attribute's option takes, in PvklAttribute order; the first is the default. */
static const struct {
    const char *option, *gltfName;
    const char *formats[6];
} attributeInfo[PVKL_MAX_MESH_ATTRIBUTES] = {
    { "--position", "POSITION",   { "R32G32B32_SFLOAT", "R16G16B16_SNORM", "R16G16B16_UNORM", "R8G8B8_SNORM", "R8G8B8_UNORM" } },
    { "--normal",   "NORMAL",     { "R32G32B32_SFLOAT", "R16G16B16_SNORM", "R8G8B8_SNORM" } },
    { "--texcoord", "TEXCOORD_0", { "R32G32_SFLOAT", "R16G16_UNORM", "R16G16_SNORM", "R8G8_UNORM", "R8G8_SNORM" } },
    { "--color",    "COLOR_0",    { "R32G32B32A32_SFLOAT", "R16G16B16A16_UNORM", "R8G8B8A8_UNORM" } },
    { "--joints",   "JOINTS_0",   { "R16G16B16A16_USCALED", "R8G8B8A8_USCALED" } },
    { "--weights",  "WEIGHTS_0",  { "R32G32B32A32_SFLOAT", "R16G16B16A16_UNORM", "R8G8B8A8_UNORM" } },
    /* No option: tangents are R8G8B8A8_SNORM, and the material's textures at each vertex R32G32B32_SFLOAT. */
    { NULL,         "TANGENT",    { "R8G8B8A8_SNORM" } },
    { NULL, "the occlusion and metallic-roughness textures", { "R32G32B32_SFLOAT" } },
    { NULL, "the normal texture", { "R32G32B32_SFLOAT" } },
};

static const Fmt *attributeFormat[PVKL_MAX_MESH_ATTRIBUTES];
static PvkFormat imageFormat = PVK_FORMAT_UNDEFINED, colorTableFormat = PVK_FORMAT_UNDEFINED;

/* A format name with or without PVK_FORMAT_ in front. */
static const char *bare(const char *name)
{
    return strncmp(name, "PVK_FORMAT_", 11) ? name : name + 11;
}

static const Fmt *parse_vertex_format(int attribute, const char *name)
{
    char list[256] = "";
    size_t i;
    int k;

    for (k = 0; k < 6 && attributeInfo[attribute].formats[k]; k++) {
        if (!strcmp(bare(name), attributeInfo[attribute].formats[k])) {
            for (i = 0; i < sizeof(vertexFormats) / sizeof(vertexFormats[0]); i++)
                if (!strcmp(vertexFormats[i].name, bare(name)))
                    return &vertexFormats[i];
        }
        strcat(list, k ? ", " : "");
        strcat(list, attributeInfo[attribute].formats[k]);
    }
    die("%s %s: the formats of %s are %s", attributeInfo[attribute].option, name, attributeInfo[attribute].option, list);
    return NULL;
}

static PvkFormat parse_image_format(const char *option, const char *name, int table)
{
    static const struct { const char *name; PvkFormat format; int table; } formats[] = {
        { "CT32", PVK_FORMAT_CT32, 1 }, { "CT24", PVK_FORMAT_CT24, 0 }, { "CT16", PVK_FORMAT_CT16, 1 },
        { "T8", PVK_FORMAT_T8, 0 }, { "T4", PVK_FORMAT_T4, 0 },
    };
    size_t i;

    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); i++)
        if (!strcmp(bare(name), formats[i].name) && (!table || formats[i].table))
            return formats[i].format;
    die("%s %s: the formats of %s are %s", option, name, option, table ? "CT32, CT16" : "CT32, CT24, CT16, T8, T4");
    return PVK_FORMAT_UNDEFINED;
}

/* One attribute value of the format's components to its bytes. */
static void encode(uint8_t *dst, const Fmt *f, const float *v)
{
    int c;

    for (c = 0; c < f->comps; c++, dst += f->compBytes) {
        float x = v[c];

        switch (f->kind) {
        case KIND_FLOAT:
            memcpy(dst, &x, 4);
            break;
        case KIND_SNORM: {
            long q = lrintf((x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x) * (f->compBytes == 2 ? 32767.0f : 127.0f));
            if (f->compBytes == 2) { int16_t s = (int16_t)q; memcpy(dst, &s, 2); } else *dst = (uint8_t)(int8_t)q;
            break;
        }
        case KIND_UNORM: {
            long q = lrintf((x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x) * (f->compBytes == 2 ? 65535.0f : 255.0f));
            if (f->compBytes == 2) { uint16_t s = (uint16_t)q; memcpy(dst, &s, 2); } else *dst = (uint8_t)q;
            break;
        }
        default: { /* KIND_USCALED */
            unsigned long q = (unsigned long)x;
            if (f->compBytes == 2) { uint16_t s = (uint16_t)q; memcpy(dst, &s, 2); } else *dst = (uint8_t)q;
            break;
        }
        }
    }
}

/* ---------------------------------------------------------------- textures */

typedef struct Tex {
    const cgltf_image *image;
    PvklModelTexture   rec;
    uint8_t           *texels;
    uint8_t           *rgba; /* width x height texels of 8-bit red, green, blue, alpha */
    uint8_t            table[1024];
} Tex;

static Tex     *textures;
static uint32_t textureCount;
static char     inputDir[1024];

/* 8-bit alpha to the GS's: 255 becomes 0x80. */
static uint32_t gs_alpha(uint32_t a)
{
    return (a + 1) >> 1;
}

/* 8-bit color to a CT16 texel: 5 bits each, the alpha bit set from alpha 128 up. */
static uint16_t ct16(uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
    return (uint16_t)((a >= 128 ? 0x8000 : 0) | (b >> 3) << 10 | (g >> 3) << 5 | (r >> 3));
}

typedef struct Mem {
    const uint8_t *p;
    size_t         n, at;
} Mem;

static void mem_read(png_structp png, png_bytep out, png_size_t n)
{
    Mem *m = png_get_io_ptr(png);

    if (m->at + n > m->n)
        png_error(png, "the PNG ends early");
    memcpy(out, m->p + m->at, n);
    m->at += n;
}

/* A PNG in memory to 8-bit red, green, blue, alpha. */
static uint8_t *decode_png(const char *name, const uint8_t *data, size_t size, uint32_t *w, uint32_t *h)
{
    Mem mem = { data, size, 0 };
    png_structp png;
    png_infop info;
    png_bytep *volatile rows = NULL;
    uint8_t *volatile pixels = NULL;
    int colorType, depth;
    uint32_t y;

    if (size < 8 || png_sig_cmp((png_const_bytep)data, 0, 8))
        die("image %s is not a PNG; a JPEG texture is not converted", name);
    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    info = png ? png_create_info_struct(png) : NULL;
    if (!info)
        die("out of memory");
    if (setjmp(png_jmpbuf(png)))
        die("image %s is not a PNG libpng can read", name);
    png_set_read_fn(png, &mem, mem_read);
    png_read_info(png, info);
    *w = png_get_image_width(png, info);
    *h = png_get_image_height(png, info);
    colorType = png_get_color_type(png, info);
    depth = png_get_bit_depth(png, info);
    if (depth == 16)
        png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        if (depth < 8)
            png_set_expand_gray_1_2_4_to_8(png);
        png_set_gray_to_rgb(png);
    }
    if (png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);
    else if (!(colorType & PNG_COLOR_MASK_ALPHA))
        png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);
    png_set_interlace_handling(png);
    png_read_update_info(png, info);
    pixels = xalloc((size_t)*w * *h * 4);
    rows = xalloc(*h * sizeof(png_bytep));
    for (y = 0; y < *h; y++)
        rows[y] = pixels + (size_t)y * *w * 4;
    png_read_image(png, rows);
    png_destroy_read_struct(&png, &info, NULL);
    free(rows);
    return pixels;
}

/* The bytes of a glTF image: a file beside the glTF file, a data: URI or a buffer view. */
static uint8_t *image_bytes(const cgltf_image *image, const char *name, size_t *size)
{
    uint8_t *data;

    if (image->buffer_view) {
        *size = image->buffer_view->size;
        data = xalloc(*size);
        memcpy(data, cgltf_buffer_view_data(image->buffer_view), *size);
        return data;
    }
    if (!image->uri)
        die("image %s has no data", name);
    if (!strncmp(image->uri, "data:", 5)) {
        const char *b64 = strchr(image->uri, ',');
        cgltf_options options = { 0 };
        void *out = NULL;
        size_t len;

        if (!b64)
            die("image %s has a data URI without data", name);
        b64++;
        len = strlen(b64);
        *size = len / 4 * 3;
        while (len && b64[len - 1] == '=') {
            (*size)--;
            len--;
        }
        if (cgltf_load_buffer_base64(&options, *size, b64, &out) != cgltf_result_success)
            die("image %s has a data URI that is not base64", name);
        return out;
    } else {
        char path[2048], uri[1024];
        FILE *f;
        long n;

        snprintf(uri, sizeof(uri), "%s", image->uri);
        cgltf_decode_uri(uri);
        snprintf(path, sizeof(path), "%s%s", inputDir, uri);
        f = fopen(path, "rb");
        if (!f)
            die("cannot open %s", path);
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        data = xalloc((size_t)n);
        if (fread(data, 1, (size_t)n, f) != (size_t)n)
            die("cannot read %s", path);
        fclose(f);
        *size = (size_t)n;
        return data;
    }
}

/* A color of the image after the color table format's rounding, and how many texels have the color. */
typedef struct Color {
    uint8_t  c[4];
    uint32_t key, count, index;
} Color;

static int sortChannel;

static int by_channel(const void *a, const void *b)
{
    return (int)((const Color *)a)->c[sortChannel] - (int)((const Color *)b)->c[sortChannel];
}

static int by_key(const void *a, const void *b)
{
    uint32_t x = ((const Color *)a)->key, y = ((const Color *)b)->key;

    return x < y ? -1 : x > y;
}

static int by_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

    return x < y ? -1 : x > y;
}

/* Median cut: the image's colors to at most `entries` colors. Returns each texel's color number. */
static uint8_t *reduce_colors(const uint8_t *rgba, size_t n, uint32_t entries, uint8_t palette[256][4])
{
    uint32_t *keys = xalloc(n * 4), *sorted = xalloc(n * 4);
    struct { uint32_t first, n; } boxes[256];
    uint32_t colorCount = 0, boxCount = 1, b, k;
    uint8_t *indices = xalloc(n);
    Color *colors;
    size_t i;

    /* Each texel as the color table format keeps the color, so two texels the table cannot tell apart are one color. */
    for (i = 0; i < n; i++) {
        uint32_t r = rgba[i * 4], g = rgba[i * 4 + 1], bl = rgba[i * 4 + 2], a = rgba[i * 4 + 3];

        if (colorTableFormat == PVK_FORMAT_CT16) {
            r &= ~7u; g &= ~7u; bl &= ~7u;
            a = a >= 128 ? 255 : 0;
        } else {
            a = gs_alpha(a) * 2;
            a = a > 255 ? 255 : a;
        }
        keys[i] = r | g << 8 | bl << 16 | a << 24;
    }
    memcpy(sorted, keys, n * 4);
    qsort(sorted, n, 4, by_u32);
    for (i = 0; i < n; i++)
        if (!i || sorted[i] != sorted[i - 1])
            colorCount++;
    colors = xalloc(colorCount * sizeof(Color));
    for (i = 0, k = 0; i < n; i++) {
        if (i && sorted[i] == sorted[i - 1]) {
            colors[k - 1].count++;
            continue;
        }
        colors[k].key = sorted[i];
        colors[k].count = 1;
        colors[k].c[0] = (uint8_t)sorted[i]; colors[k].c[1] = (uint8_t)(sorted[i] >> 8);
        colors[k].c[2] = (uint8_t)(sorted[i] >> 16); colors[k].c[3] = (uint8_t)(sorted[i] >> 24);
        k++;
    }
    free(sorted);

    boxes[0].first = 0;
    boxes[0].n = colorCount;
    while (boxCount < entries) {
        uint32_t best = ~0u, bestRange = 0, bestChannel = 0, total = 0, half = 0, split;

        /* The box whose colors lie furthest apart on one channel is cut across that channel. */
        for (b = 0; b < boxCount; b++) {
            int c;
            if (boxes[b].n < 2)
                continue;
            for (c = 0; c < 4; c++) {
                uint32_t lo = 255, hi = 0;
                for (k = boxes[b].first; k < boxes[b].first + boxes[b].n; k++) {
                    lo = colors[k].c[c] < lo ? colors[k].c[c] : lo;
                    hi = colors[k].c[c] > hi ? colors[k].c[c] : hi;
                }
                if (best == ~0u || hi - lo > bestRange) {
                    best = b; bestRange = hi - lo; bestChannel = (uint32_t)c;
                }
            }
        }
        if (best == ~0u)
            break;
        sortChannel = (int)bestChannel;
        qsort(colors + boxes[best].first, boxes[best].n, sizeof(Color), by_channel);
        for (k = 0; k < boxes[best].n; k++)
            total += colors[boxes[best].first + k].count;
        for (split = 0; split < boxes[best].n - 1; split++) {
            half += colors[boxes[best].first + split].count;
            if (half * 2 >= total)
                break;
        }
        split++; /* colors of the first half; both halves keep at least one */
        if (split >= boxes[best].n)
            split = boxes[best].n - 1;
        boxes[boxCount].first = boxes[best].first + split;
        boxes[boxCount].n = boxes[best].n - split;
        boxes[best].n = split;
        boxCount++;
    }
    memset(palette, 0, 256 * 4);
    for (b = 0; b < boxCount; b++) {
        uint64_t sum[4] = { 0, 0, 0, 0 }, total = 0;
        int c;
        for (k = boxes[b].first; k < boxes[b].first + boxes[b].n; k++) {
            for (c = 0; c < 4; c++)
                sum[c] += (uint64_t)colors[k].c[c] * colors[k].count;
            total += colors[k].count;
        }
        for (c = 0; c < 4; c++)
            palette[b][c] = (uint8_t)((sum[c] + total / 2) / total);
    }
    for (k = 0; k < colorCount; k++) {
        uint32_t bestDist = ~0u;
        for (b = 0; b < boxCount; b++) {
            uint32_t dist = 0;
            int c;
            for (c = 0; c < 4; c++) {
                int d = (int)colors[k].c[c] - (int)palette[b][c];
                dist += (uint32_t)(d * d);
            }
            if (dist < bestDist) {
                bestDist = dist;
                colors[k].index = b;
            }
        }
    }
    qsort(colors, colorCount, sizeof(Color), by_key);
    for (i = 0; i < n; i++) {
        Color want, *found;
        want.key = keys[i];
        found = bsearch(&want, colors, colorCount, sizeof(Color), by_key);
        indices[i] = (uint8_t)found->index;
    }
    free(colors);
    free(keys);
    return indices;
}

/* The texture of a glTF image, converted the first time a material names the image. */
/* The base color image whose texels take the relief of reliefNormal, times reliefScale. */
static const cgltf_image *reliefBase, *reliefComposite, *reliefNormal;
static float reliefScale;

/* How much a texel is darkened in a groove and brightened on a ridge, per unit the slope changes across the texel. */
#define RELIEF 1.4f

/* The gray a ridge gains per unit of spread, of 255: a ridge catches light on a dark base color too. */
#define RELIEF_HIGHLIGHT 110.0f

/* Shades the base color's texels by how the normal texture's slopes close in (a groove) or spread (a ridge). */
static void bake_relief(const cgltf_data *data, uint8_t *rgba, uint32_t W, uint32_t H, uint32_t w, uint32_t h)
{
    char name[300];
    uint32_t nw, nh, x, y;
    size_t size;
    uint8_t *bytes, *src;
    float *gx, *gy;
    int c;

    snprintf(name, sizeof(name), "%u (the normal texture)", (unsigned)(reliefNormal - data->images));
    bytes = image_bytes(reliefNormal, name, &size);
    src = decode_png(name, bytes, size, &nw, &nh);
    free(bytes);
    gx = xalloc((size_t)nw * nh * sizeof(float));
    gy = xalloc((size_t)nw * nh * sizeof(float));
    for (y = 0; y < nh; y++)
        for (x = 0; x < nw; x++) {
            const uint8_t *t = src + ((size_t)y * nw + x) * 4;
            float nz = (float)t[2] / 255.0f * 2.0f - 1.0f;

            if (nz < 0.2f)
                nz = 0.2f;
            gx[(size_t)y * nw + x] = -((float)t[0] / 255.0f * 2.0f - 1.0f) * reliefScale / nz;
            gy[(size_t)y * nw + x] = -((float)t[1] / 255.0f * 2.0f - 1.0f) * reliefScale / nz;
        }
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            uint32_t sx = (x < w ? x : w - 1) * nw / w, sy = (y < h ? y : h - 1) * nh / h;
            uint32_t l = (sx + nw - 1) % nw, r = (sx + 1) % nw, u = (sy + nh - 1) % nh, d = (sy + 1) % nh;
            float spread = (gx[(size_t)sy * nw + r] - gx[(size_t)sy * nw + l] + gy[(size_t)d * nw + sx] - gy[(size_t)u * nw + sx]) * 0.5f;
            float shade = 1.0f - RELIEF * spread, highlight = spread < 0.0f ? -spread * RELIEF_HIGHLIGHT : 0.0f;
            uint8_t *t = rgba + ((size_t)y * W + x) * 4;

            shade = shade < 0.4f ? 0.4f : shade > 1.6f ? 1.6f : shade;
            highlight = highlight > 70.0f ? 70.0f : highlight;
            for (c = 0; c < 3; c++) {
                float v = (float)t[c] * shade + highlight + 0.5f;
                t[c] = (uint8_t)(v > 255.0f ? 255.0f : v);
            }
        }
    free(gx);
    free(gy);
    free(src);
}

/* The base color image of an opaque material, whose texels take the occlusion and the diffuse share. */
static const cgltf_image *shareBase;
static const cgltf_material *shareMaterial;
static int shareKeepAlpha; /* 1: the material's alpha mode uses the alpha, so only the occlusion is written */

/* The base color and emissive images of a material with alpha mode MASK, whose alpha takes the cut. */
static const cgltf_image *maskBase, *maskEmissive;
static const cgltf_material *maskMaterial;

/* Four images per material: white stand-ins for a missing base color and a missing emissive
 * image, and the composite and the metal color a MASK or BLEND material is drawn with. */
#define MADE 4
enum { SLOT_BASE_COLOR, SLOT_METALLIC_ROUGHNESS, SLOT_NORMAL, SLOT_OCCLUSION, SLOT_EMISSIVE, SLOTS };
static cgltf_image *madeImages;
static const cgltf_data *madeData;

/* A primitive without a material gets glTF's default one, numbered after the file's materials. */
static cgltf_material defaultMaterial;
static int defaultUsed;

static uint32_t material_number(const cgltf_material *m)
{
    return m == &defaultMaterial ? (uint32_t)madeData->materials_count : (uint32_t)(m - madeData->materials);
}

static const cgltf_material *numbered_material(uint32_t i)
{
    return i == madeData->materials_count ? &defaultMaterial : &madeData->materials[i];
}

static int is_made(const cgltf_image *image)
{
    return madeImages && image >= madeImages && image < madeImages + (madeData->materials_count + 1) * MADE;
}

static uint8_t *decode_slot(const cgltf_data *data, const cgltf_image *image, uint32_t *w, uint32_t *h);
static const cgltf_image *slot_image(const cgltf_material *m, int slot);
static uint8_t *composite_pixels(const cgltf_data *data, const cgltf_material *mat, int metal, uint32_t *w, uint32_t *h);

/* The texels of a stand-in: white, as large as the material's first other texture, or 8x8. */
static uint8_t *made_pixels(const cgltf_data *data, const cgltf_image *image, uint32_t *w, uint32_t *h)
{
    const cgltf_material *mat = numbered_material((uint32_t)((image - madeImages) / MADE));
    const cgltf_texture *others[3] = {
        mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.metallic_roughness_texture.texture : NULL,
        mat->occlusion_texture.texture, mat->normal_texture.texture,
    };
    uint8_t *out;
    int k;

    if ((image - madeImages) % MADE >= 2)
        return composite_pixels(data, mat, (image - madeImages) % MADE == 3, w, h);
    *w = *h = 8;
    for (k = 0; k < 3; k++)
        if (others[k] && others[k]->image) {
            free(decode_slot(data, others[k]->image, w, h));
            break;
        }
    out = xalloc((size_t)*w * *h * 4);
    memset(out, 255, (size_t)*w * *h * 4);
    return out;
}

/* A decoded image of a material, or NULL: its size in *w, *h. */
static uint8_t *decode_slot(const cgltf_data *data, const cgltf_image *image, uint32_t *w, uint32_t *h)
{
    char name[300];
    size_t size;
    uint8_t *bytes, *out;

    if (!image)
        return NULL;
    if (is_made(image))
        return made_pixels(data, image, w, h);
    snprintf(name, sizeof(name), "%u", (unsigned)(image - data->images));
    bytes = image_bytes(image, name, &size);
    out = decode_png(name, bytes, size, w, h);
    free(bytes);
    return out;
}

/* Per texel: red, green, blue times the occlusion, and alpha = 1 - metallic * (1 - roughness), the diffuse share. */
static void bake_share(const cgltf_data *data, uint8_t *rgba, uint32_t W, uint32_t H, uint32_t w, uint32_t h)
{
    const cgltf_material *mat = shareMaterial;
    const cgltf_texture *mrTex = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.metallic_roughness_texture.texture : NULL;
    const cgltf_texture *ocTex = mat->occlusion_texture.texture;
    float metallicFactor = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.metallic_factor : 1.0f;
    float roughnessFactor = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.roughness_factor : 1.0f;
    float strength = ocTex ? mat->occlusion_texture.scale : 0.0f;
    uint32_t mw = 0, mh = 0, ow = 0, oh = 0, x, y;
    uint8_t *mr = decode_slot(data, mrTex ? mrTex->image : NULL, &mw, &mh);
    uint8_t *oc = decode_slot(data, ocTex ? ocTex->image : NULL, &ow, &oh);
    int c;

    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            uint32_t sx = x < w ? x : w - 1, sy = y < h ? y : h - 1;
            uint8_t *t = rgba + ((size_t)y * W + x) * 4;
            float roughness = roughnessFactor, metallic = metallicFactor, occlusion = 1.0f, share;

            if (mr) {
                const uint8_t *s = mr + ((size_t)(sy * mh / h) * mw + sx * mw / w) * 4;
                roughness *= (float)s[1] / 255.0f;
                metallic  *= (float)s[2] / 255.0f;
            }
            if (oc)
                occlusion = 1.0f + strength * ((float)oc[((size_t)(sy * oh / h) * ow + sx * ow / w) * 4] / 255.0f - 1.0f);
            share = 1.0f - metallic * (1.0f - roughness);
            for (c = 0; c < 3; c++)
                t[c] = (uint8_t)((float)t[c] * occlusion + 0.5f);
            if (!shareKeepAlpha)
                t[3] = (uint8_t)(share * 255.0f + 0.5f);
        }
    free(mr);
    free(oc);
}

/* The composite of a MASK or BLEND material, as large as the base color image. The mirror weight is
 * metallic * (1 - roughness), at least what a dielectric mirrors.
 * MASK:  rgb = base color * occlusion * diffuse share; alpha = the mirror weight, at least 16, or 0 where cut.
 * BLEND: rgb = base color * occlusion * diffuse share * alpha; alpha = the base color's alpha * the mirror weight. */
static uint8_t *composite_pixels(const cgltf_data *data, const cgltf_material *mat, int metal, uint32_t *w, uint32_t *h)
{
    const cgltf_texture *mrTex = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.metallic_roughness_texture.texture : NULL;
    const cgltf_texture *ocTex = mat->occlusion_texture.texture;
    float metallicFactor = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.metallic_factor : 1.0f;
    float roughnessFactor = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.roughness_factor : 1.0f;
    float alphaFactor = mat->has_pbr_metallic_roughness ? mat->pbr_metallic_roughness.base_color_factor[3] : 1.0f;
    float strength = ocTex ? mat->occlusion_texture.scale : 0.0f;
    uint32_t mw = 0, mh = 0, ow = 0, oh = 0, x, y;
    uint8_t *out = decode_slot(data, slot_image(mat, SLOT_BASE_COLOR), w, h);
    uint8_t *mr = decode_slot(data, mrTex ? mrTex->image : NULL, &mw, &mh);
    uint8_t *oc = decode_slot(data, ocTex ? ocTex->image : NULL, &ow, &oh);
    int c;

    for (y = 0; y < *h; y++)
        for (x = 0; x < *w; x++) {
            uint8_t *t = out + ((size_t)y * *w + x) * 4;
            float roughness = roughnessFactor, metallic = metallicFactor, occlusion = 1.0f, alpha = (float)t[3] / 255.0f;
            float mirror, scale;

            if (mr) {
                const uint8_t *s = mr + ((size_t)(y * mh / *h) * mw + x * mw / *w) * 4;
                roughness *= (float)s[1] / 255.0f;
                metallic  *= (float)s[2] / 255.0f;
            }
            if (oc)
                occlusion = 1.0f + strength * ((float)oc[((size_t)(y * oh / *h) * ow + x * ow / *w) * 4] / 255.0f - 1.0f);
            mirror = metallic * (1.0f - roughness);
            scale  = occlusion * (1.0f - mirror);
            if (mat->alpha_mode == cgltf_alpha_mode_mask)
                t[3] = alpha * alphaFactor >= mat->alpha_cutoff ? 255 : 0;
            if (metal) {
                /* The metal color: what the surface mirrors, a dielectric 0.04, a metal its base color. */
                for (c = 0; c < 3; c++) {
                    float f0 = 0.04f * 255.0f * (1.0f - metallic) + (float)t[c] * metallic;
                    f0 *= (1.0f - roughness) * (mat->alpha_mode == cgltf_alpha_mode_mask ? 1.0f : alpha);
                    t[c] = (uint8_t)(f0 + 0.5f);
                }
                if (mat->alpha_mode != cgltf_alpha_mode_mask)
                    t[3] = 255;
                continue;
            }
            for (c = 0; c < 3; c++)
                t[c] = (uint8_t)((float)t[c] * scale + 0.5f);
        }
    free(mr);
    free(oc);
    return out;
}

/* Alpha 255 where the base color's alpha times the factor's reaches the cutoff, 0 elsewhere. */
static void bake_mask(const cgltf_data *data, uint8_t *rgba, uint32_t W, uint32_t H, uint32_t w, uint32_t h, int emissive)
{
    float factor = maskMaterial->has_pbr_metallic_roughness ? maskMaterial->pbr_metallic_roughness.base_color_factor[3] : 1.0f;
    uint32_t bw = 0, bh = 0, x, y;
    uint8_t *base = emissive ? decode_slot(data, maskBase, &bw, &bh) : NULL;

    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            uint32_t sx = x < w ? x : w - 1, sy = y < h ? y : h - 1;
            uint8_t *t = rgba + ((size_t)y * W + x) * 4;
            float alpha = base ? (float)base[((size_t)(sy * bh / h) * bw + sx * bw / w) * 4 + 3] : emissive ? 255.0f : (float)t[3];

            t[3] = alpha / 255.0f * factor >= maskMaterial->alpha_cutoff ? 255 : 0;
        }
    free(base);
}

static uint32_t get_texture(const cgltf_data *data, const cgltf_image *image)
{
    char name[300];
    uint8_t *bytes, *src, *rgba, *t;
    uint32_t i, w, h, W = 8, H = 8, x, y;
    size_t size, n;
    Tex *tex;

    for (i = 0; i < textureCount; i++)
        if (textures[i].image == image)
            return i;
    if (is_made(image)) {
        snprintf(name, sizeof(name), "made for material %u", (unsigned)((image - madeImages) / MADE));
        src = made_pixels(data, image, &w, &h);
    } else {
        snprintf(name, sizeof(name), "%u (%s)", (unsigned)(image - data->images),
                 image->name ? image->name : image->uri && strncmp(image->uri, "data:", 5) ? image->uri : "no name");
        bytes = image_bytes(image, name, &size);
        src = decode_png(name, bytes, size, &w, &h);
        free(bytes);
    }
    if (w > 1024 || h > 1024)
        die("image %s is %ux%u; a GS texture is at most 1024 texels wide and high", name, (unsigned)w, (unsigned)h);
    while (W < w) W *= 2;
    while (H < h) H *= 2;
    /* Widen to powers of two: the added texels repeat the last column and row. */
    n = (size_t)W * H;
    rgba = xalloc(n * 4);
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            memcpy(rgba + ((size_t)y * W + x) * 4, src + ((size_t)(y < h ? y : h - 1) * w + (x < w ? x : w - 1)) * 4, 4);
    free(src);
    if ((image == reliefBase || image == reliefComposite) && reliefNormal)
        bake_relief(data, rgba, W, H, w, h);
    if (image == shareBase)
        bake_share(data, rgba, W, H, w, h);
    if (image == maskBase || image == maskEmissive)
        bake_mask(data, rgba, W, H, w, h, image != maskBase);

    textures = realloc(textures, (textureCount + 1) * sizeof(Tex));
    if (!textures)
        die("out of memory");
    tex = &textures[textureCount];
    memset(tex, 0, sizeof(*tex));
    tex->image = image;
    tex->rec.width = W; tex->rec.height = H;
    tex->rec.sourceWidth = w; tex->rec.sourceHeight = h;
    tex->rec.format = imageFormat;
    tex->rec.colorTableFormat = PVK_FORMAT_UNDEFINED;
    t = tex->texels = xalloc(n * 4);
    switch (imageFormat) {
    case PVK_FORMAT_T8:
    case PVK_FORMAT_T4: {
        uint32_t entries = imageFormat == PVK_FORMAT_T4 ? 16 : 256;
        uint8_t palette[256][4];
        uint8_t *indices = reduce_colors(rgba, n, entries, palette);
        size_t k;

        for (i = 0; i < entries; i++) {
            if (colorTableFormat == PVK_FORMAT_CT16) {
                uint16_t c = ct16(palette[i][0], palette[i][1], palette[i][2], palette[i][3]);
                memcpy(tex->table + i * 2, &c, 2);
            } else {
                uint32_t c = palette[i][0] | (uint32_t)palette[i][1] << 8 | (uint32_t)palette[i][2] << 16 |
                             gs_alpha(palette[i][3]) << 24;
                memcpy(tex->table + i * 4, &c, 4);
            }
        }
        tex->rec.colorTableFormat  = colorTableFormat;
        tex->rec.colorTableEntries = entries;
        tex->rec.colorTableSize    = entries * (colorTableFormat == PVK_FORMAT_CT16 ? 2 : 4);
        if (imageFormat == PVK_FORMAT_T4) { /* two indices per byte, the first in the low 4 bits */
            for (k = 0; k < n; k += 2)
                t[k / 2] = (uint8_t)(indices[k] | indices[k + 1] << 4);
            tex->rec.texelSize = (uint32_t)(n / 2);
        } else {
            memcpy(t, indices, n);
            tex->rec.texelSize = (uint32_t)n;
        }
        free(indices);
        break;
    }
    case PVK_FORMAT_CT16: {
        size_t k;
        for (k = 0; k < n; k++) {
            uint16_t c = ct16(rgba[k * 4], rgba[k * 4 + 1], rgba[k * 4 + 2], rgba[k * 4 + 3]);
            memcpy(t + k * 2, &c, 2);
        }
        tex->rec.texelSize = (uint32_t)(n * 2);
        break;
    }
    case PVK_FORMAT_CT24: {
        size_t k;
        for (k = 0; k < n; k++)
            memcpy(t + k * 3, rgba + k * 4, 3);
        tex->rec.texelSize = (uint32_t)(n * 3);
        break;
    }
    default: { /* PVK_FORMAT_CT32 */
        size_t k;
        memcpy(t, rgba, n * 4);
        for (k = 0; k < n; k++)
            t[k * 4 + 3] = (uint8_t)gs_alpha(t[k * 4 + 3]);
        tex->rec.texelSize = (uint32_t)(n * 4);
        break;
    }
    }
    tex->rgba = rgba;
    return textureCount++;
}

static int warned[4]; /* attributes left out, morph targets, cubic splines, texture coordinate sets */

/* The textures of a glTF material, in the order of PvklMaterial's texture members. */

static const cgltf_texture_view *slot_view(const cgltf_material *m, int slot)
{
    switch (slot) {
    case SLOT_BASE_COLOR:         return m->has_pbr_metallic_roughness ? &m->pbr_metallic_roughness.base_color_texture : NULL;
    case SLOT_METALLIC_ROUGHNESS: return m->has_pbr_metallic_roughness ? &m->pbr_metallic_roughness.metallic_roughness_texture : NULL;
    case SLOT_NORMAL:             return &m->normal_texture;
    case SLOT_OCCLUSION:          return &m->occlusion_texture;
    default:                      return &m->emissive_texture;
    }
}

/* The PNG image of one texture of a material, or NULL when the material has no such texture. */
static const cgltf_image *slot_image(const cgltf_material *m, int slot)
{
    static const char *const names[SLOTS] = { "base color", "metallic-roughness", "normal", "occlusion", "emissive" };
    const cgltf_texture_view *v = m ? slot_view(m, slot) : NULL;

    if (!v || !v->texture) {
        /* A white stand-in, so the factors alone draw through the same passes. */
        if (!m || !madeImages || !attributeFormat[PVKL_ATTRIBUTE_MATERIAL])
            return NULL;
        if (slot == SLOT_BASE_COLOR)
            return &madeImages[material_number(m) * MADE];
        if (slot == SLOT_EMISSIVE && (m->emissive_factor[0] > 0.0f || m->emissive_factor[1] > 0.0f || m->emissive_factor[2] > 0.0f))
            return &madeImages[material_number(m) * MADE + 1];
        return NULL;
    }
    if (!v->texture->image)
        die("material %s has a %s texture without a PNG image", m->name ? m->name : "without a name", names[slot]);
    if (v->texcoord != 0 && !warned[3]++)
        warn("a %s texture reads TEXCOORD_%d; the model file holds TEXCOORD_0", names[slot], (int)v->texcoord);
    return v->texture->image;
}

/* ---------------------------------------------------------------- textures read at the vertices */

static void norm3(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    if (l > 1e-12f) {
        v[0] /= l; v[1] /= l; v[2] /= l;
    } else {
        v[0] = 0.0f; v[1] = 0.0f; v[2] = 1.0f;
    }
}

/* One texture of a material at a texture coordinate, bilinear and repeating: red, green, blue, 0 to 1. */
static int slot_sample(const cgltf_data *data, const cgltf_material *m, int slot, float u, float v, float *out)
{
    const cgltf_image *image = slot_image(m, slot);
    const Tex *t;
    float x, y, fx, fy;
    long x0, y0, W, H;
    int c, k;

    if (!image)
        return 0;
    t = &textures[get_texture(data, image)];
    W = (long)t->rec.width; H = (long)t->rec.height;
    x = u * (float)W - 0.5f; y = v * (float)H - 0.5f;
    x0 = (long)floorf(x); y0 = (long)floorf(y);
    fx = x - (float)x0; fy = y - (float)y0;
    out[0] = out[1] = out[2] = 0.0f;
    for (k = 0; k < 4; k++) {
        long tx = ((x0 + (k & 1)) % W + W) % W, ty = ((y0 + (k >> 1)) % H + H) % H;
        float w = (k & 1 ? fx : 1.0f - fx) * (k >> 1 ? fy : 1.0f - fy);
        for (c = 0; c < 3; c++)
            out[c] += w * (float)t->rgba[((size_t)ty * (size_t)W + (size_t)tx) * 4 + c] / 255.0f;
    }
    return 1;
}

/* A tangent per vertex from the triangles' texture coordinates: x, y, z and the bitangent's sign. */
static float *make_tangents(uint32_t n, const float *P, const float *N, const float *UV, const uint32_t *indices, uint32_t count)
{
    float *tan = xalloc((size_t)n * 4 * sizeof(float)), *bit = xalloc((size_t)n * 3 * sizeof(float));
    uint32_t i;
    int c, k;

    for (i = 0; i < count; i++) {
        uint32_t v[3];
        float e1[3], e2[3], du1, dv1, du2, dv2, det;

        for (k = 0; k < 3; k++)
            v[k] = indices ? indices[i * 3 + k] : i * 3 + k;
        for (c = 0; c < 3; c++) {
            e1[c] = P[v[1] * 3 + c] - P[v[0] * 3 + c];
            e2[c] = P[v[2] * 3 + c] - P[v[0] * 3 + c];
        }
        du1 = UV[v[1] * 2] - UV[v[0] * 2]; dv1 = UV[v[1] * 2 + 1] - UV[v[0] * 2 + 1];
        du2 = UV[v[2] * 2] - UV[v[0] * 2]; dv2 = UV[v[2] * 2 + 1] - UV[v[0] * 2 + 1];
        det = du1 * dv2 - du2 * dv1;
        if (fabsf(det) < 1e-20f)
            continue;
        for (k = 0; k < 3; k++)
            for (c = 0; c < 3; c++) {
                tan[v[k] * 4 + c] += (e1[c] * dv2 - e2[c] * dv1) / det;
                bit[v[k] * 3 + c] += (e2[c] * du1 - e1[c] * du2) / det;
            }
    }
    for (i = 0; i < n; i++) {
        const float *nv = &N[i * 3];
        float *t = &tan[i * 4], d = nv[0] * t[0] + nv[1] * t[1] + nv[2] * t[2], x[3];

        for (c = 0; c < 3; c++)
            t[c] -= nv[c] * d;
        if (t[0] * t[0] + t[1] * t[1] + t[2] * t[2] < 1e-20f) { /* no texture direction: any vector across the normal */
            t[0] = fabsf(nv[0]) < 0.9f ? 1.0f : 0.0f; t[1] = fabsf(nv[0]) < 0.9f ? 0.0f : 1.0f; t[2] = 0.0f;
            d = nv[0] * t[0] + nv[1] * t[1] + nv[2] * t[2];
            for (c = 0; c < 3; c++)
                t[c] -= nv[c] * d;
        }
        norm3(t);
        x[0] = nv[1] * t[2] - nv[2] * t[1]; x[1] = nv[2] * t[0] - nv[0] * t[2]; x[2] = nv[0] * t[1] - nv[1] * t[0];
        t[3] = x[0] * bit[i * 3] + x[1] * bit[i * 3 + 1] + x[2] * bit[i * 3 + 2] < 0.0f ? -1.0f : 1.0f;
    }
    free(bit);
    return tan;
}

/* PVKL_ATTRIBUTE_MATERIAL: the occlusion and metallic-roughness textures at each vertex. */
static float *vertex_material(const cgltf_data *data, const cgltf_material *m, uint32_t n, const float *UV)
{
    float *out = xalloc((size_t)n * 3 * sizeof(float)), texel[3];
    uint32_t i;

    for (i = 0; i < n; i++) {
        float u = UV ? UV[i * 2] : 0.0f, v = UV ? UV[i * 2 + 1] : 0.0f;

        out[i * 3] = out[i * 3 + 1] = out[i * 3 + 2] = 1.0f;
        if (UV && slot_sample(data, m, SLOT_OCCLUSION, u, v, texel))
            out[i * 3] = texel[0];
        if (UV && slot_sample(data, m, SLOT_METALLIC_ROUGHNESS, u, v, texel)) {
            out[i * 3 + 1] = texel[1];
            out[i * 3 + 2] = texel[2];
        }
    }
    return out;
}

/* PVKL_ATTRIBUTE_NORMAL_TEXTURE: the normal texture at each vertex, turned into the mesh's space. */
static float *vertex_normal_texture(const cgltf_data *data, const cgltf_material *m, uint32_t n, const float *P, const float *N,
                                    const float *UV, const float *T, const uint32_t *indices, uint32_t indexCount, int triangles)
{
    float *out = xalloc((size_t)n * 3 * sizeof(float)), *made = NULL, texel[3];
    float scale = m && m->normal_texture.texture ? m->normal_texture.scale : 1.0f;
    uint32_t i;
    int c;

    if (!N)
        die("the normal texture at each vertex needs a primitive with NORMAL");
    memcpy(out, N, (size_t)n * 3 * sizeof(float));
    if (!UV || !m || !slot_image(m, SLOT_NORMAL))
        return out;
    if (!T) {
        if (!triangles)
            return out;
        T = made = make_tangents(n, P, N, UV, indices, indices ? indexCount / 3 : n / 3);
    }
    for (i = 0; i < n; i++) {
        const float *nv = &N[i * 3], *tv = &T[i * 4];
        float b[3], x, y, z;

        slot_sample(data, m, SLOT_NORMAL, UV[i * 2], UV[i * 2 + 1], texel);
        x = (texel[0] * 2.0f - 1.0f) * scale; y = (texel[1] * 2.0f - 1.0f) * scale; z = texel[2] * 2.0f - 1.0f;
        b[0] = (nv[1] * tv[2] - nv[2] * tv[1]) * tv[3];
        b[1] = (nv[2] * tv[0] - nv[0] * tv[2]) * tv[3];
        b[2] = (nv[0] * tv[1] - nv[1] * tv[0]) * tv[3];
        for (c = 0; c < 3; c++)
            out[i * 3 + c] = tv[c] * x + b[c] * y + nv[c] * z;
        norm3(&out[i * 3]);
    }
    free(made);
    return out;
}

/* ---------------------------------------------------------------- meshes */

static Buf vertexData, indexData;

/* PvklMesh::roughness of the meshes emit_mesh() writes next. */
static float meshRoughness = 1.0f;
/* A primitive of triangles becomes up to this many meshes, by the roughness of its triangles. */
#define ROUGHNESS_BANDS 3
#define ROUGHNESS_ROUNDS 24
/* The joint list of the meshes emit_mesh() writes next: indices into the skin's joints. */
static uint32_t meshJoints[PVKL_MAX_MESH_JOINTS], meshJointCount;

/* The meshes one glTF primitive became; each node that carries the primitive gets a copy with its node and skin. */
typedef struct Geometry {
    const cgltf_primitive *primitive;
    PvklMesh              *meshes;
    uint32_t             (*joints)[PVKL_MAX_MESH_JOINTS]; /* per mesh: its joint list, PvklMesh::jointCount entries */
    uint32_t               meshCount;
} Geometry;

static Geometry *geometries;
static uint32_t  geometryCount;

static float *read_floats(const cgltf_accessor *a, int comps, int have, uint32_t n)
{
    float *v = xalloc((size_t)n * (size_t)comps * sizeof(float));
    float *tmp = xalloc((size_t)n * (size_t)have * sizeof(float));
    uint32_t i;
    int c;

    if (a->count != n)
        die("an attribute has %u elements and POSITION has %u", (unsigned)a->count, (unsigned)n);
    if (cgltf_accessor_unpack_floats(a, tmp, (cgltf_size)n * (cgltf_size)have) != (cgltf_size)n * (cgltf_size)have)
        die("an accessor's data cannot be read");
    for (i = 0; i < n; i++)
        for (c = 0; c < comps; c++)
            v[i * comps + c] = c < have ? tmp[i * have + c] : 1.0f; /* a 3-component color gets alpha 1 */
    free(tmp);
    return v;
}

/* Writes one mesh: the vertices `remap` picks from the primitive, and its indices. */
static void emit_mesh(Geometry *g, PvkPrimitiveTopology topology, float *const *source, const uint32_t *remap, uint32_t vertexCount,
                      const uint16_t *indices, uint32_t indexCount, const float *lo, const float *hi)
{
    PvklMesh *m;
    uint32_t i, n = 0;
    int a, c;

    g->meshes = realloc(g->meshes, (g->meshCount + 1) * sizeof(PvklMesh));
    g->joints = realloc(g->joints, (g->meshCount + 1) * sizeof(*g->joints));
    if (!g->meshes || !g->joints)
        die("out of memory");
    memcpy(g->joints[g->meshCount], meshJoints, sizeof(meshJoints));
    m = &g->meshes[g->meshCount++];
    memset(m, 0, sizeof(*m));
    m->topology = topology;
    m->material = m->skin = m->node = PVKL_NONE;
    m->jointCount = meshJointCount;
    m->vertexCount = vertexCount;
    for (c = 0; c < 3; c++) {
        const Fmt *f = attributeFormat[PVKL_ATTRIBUTE_POSITION];
        float size = hi[c] - lo[c];

        if (f->kind == KIND_SNORM) {
            m->positionScale[c]  = size > 0.0f ? size * 0.5f : 1.0f;
            m->positionOffset[c] = (hi[c] + lo[c]) * 0.5f;
        } else if (f->kind == KIND_UNORM) {
            m->positionScale[c]  = size > 0.0f ? size : 1.0f;
            m->positionOffset[c] = lo[c];
        } else {
            m->positionScale[c]  = 1.0f;
            m->positionOffset[c] = 0.0f;
        }
    }
    for (a = 0; a < PVKL_MAX_MESH_ATTRIBUTES; a++) {
        const Fmt *f = attributeFormat[a];
        uint32_t stride, at;

        if (!source[a])
            continue;
        stride = (uint32_t)(f->comps * f->compBytes);
        buf_align(&vertexData, 16);
        at = buf_reserve(&vertexData, (size_t)vertexCount * stride);
        for (i = 0; i < vertexCount; i++) {
            const float *v = source[a] + (size_t)(remap ? remap[i] : i) * (size_t)f->comps;
            float p[4];

            if (a == PVKL_ATTRIBUTE_POSITION) {
                for (c = 0; c < 3; c++)
                    p[c] = (v[c] - m->positionOffset[c]) / m->positionScale[c];
                v = p;
            } else if (a == PVKL_ATTRIBUTE_WEIGHTS && f->kind == KIND_UNORM) {
                /* The 4 stored weights add up to exactly 1: the largest takes the rounding error. */
                long q[4], top = f->compBytes == 2 ? 65535 : 255, sum = 0;
                int big = 0;
                for (c = 0; c < 4; c++) {
                    q[c] = lrintf((v[c] < 0.0f ? 0.0f : v[c] > 1.0f ? 1.0f : v[c]) * (float)top);
                    sum += q[c];
                    big = q[c] > q[big] ? c : big;
                }
                q[big] += top - sum;
                for (c = 0; c < 4; c++)
                    p[c] = (float)(q[c] < 0 ? 0 : q[c]) / (float)top;
                v = p;
            }
            encode(vertexData.p + at + (size_t)i * stride, f, v);
        }
        m->bindings[n].binding    = n;
        m->bindings[n].stride     = stride;
        m->bindings[n].inputRate  = PVK_VERTEX_INPUT_RATE_VERTEX;
        m->attributes[n].location = (uint32_t)a;
        m->attributes[n].binding  = n;
        m->attributes[n].format   = f->format;
        m->attributes[n].offset   = 0;
        m->vertexOffsets[n]       = at;
        n++;
    }
    m->attributeCount = n;
    m->roughness = meshRoughness;
    if (indexCount) {
        m->indexCount = indexCount;
        m->firstIndex = (uint32_t)(indexData.n / 2);
        buf_add(&indexData, indices, (size_t)indexCount * 2);
    }
}

/* Vertices in a row that one VU1 batch of pvkCmdDrawIndexed() takes, halved so a batch holds many primitives. */
static uint32_t batch_window(float *const *source, uint32_t corners)
{
    /* PVK_BATCH_INPUT_QWORDS of src/pvk_internal.h: the VU1 input area a batch's vertices and indices share. */
    uint32_t budget = PVK_VU1_OUTPUT_ADDR - PVK_VU1_INPUT_ADDR - PVK_VU1_INPUT_HEADER;
    uint32_t qwords = 0, align = 1, span;
    int a;

    for (a = 0; a < PVKL_MAX_MESH_ATTRIBUTES; a++) {
        uint32_t stride, step = 16;
        if (!source[a])
            continue;
        qwords++; /* one VU1 qword per attribute */
        stride = (uint32_t)(attributeFormat[a]->comps * attributeFormat[a]->compBytes);
        /* a binding is sent in whole qwords: 16 / gcd(16, stride) vertices at a time */
        while (step > 1 && stride % step)
            step /= 2;
        align = 16 / step > align ? 16 / step : align;
    }
    span = (budget - corners) / qwords;
    span = span > 2 * (align - 1) ? span - 2 * (align - 1) : 0;
    return span / 2 > corners ? span / 2 : corners;
}

/* Writes an indexed primitive so the indices of each triangle, line or point lie within one batch_window() of
 * each other: a vertex whose last copy is further back is written again. Splits at 65536 vertices. */
static void emit_near(Geometry *g, PvkPrimitiveTopology topology, uint32_t corners, float *const *source,
                      const uint32_t *indices, uint32_t indexCount, uint32_t n, const float *lo, const float *hi, int split)
{
    uint32_t unit = corners ? corners : 1, window = batch_window(source, unit);
    uint32_t *remap = xalloc(65536 * 4), *last = xalloc((size_t)n * 4), *stamp = xalloc((size_t)n * 4);
    uint16_t *small = xalloc(((size_t)indexCount + 4) * 2);
    uint32_t used = 0, count = 0, pass = 1, at, i;

    indexCount -= indexCount % unit;
    for (at = 0; at < indexCount; at += unit) {
        uint32_t fresh = 0;

        for (i = 0; i < unit; i++) {
            uint32_t v = indices[at + i];
            if (stamp[v] != pass || last[v] + window < used + unit)
                fresh++;
        }
        if (used + fresh > 65536) {
            if (!corners && !split)
                die("a strip has more than 65536 vertices; only triangles, lines and points are split at 65536");
            emit_mesh(g, topology, source, remap, used, small, count, lo, hi);
            used = count = 0;
            pass++;
            if (!corners) {
                /* The next mesh repeats the strip's last two indices, at positions as odd or even as before. */
                at -= 2;
                if (at & 1) {
                    stamp[indices[at]] = pass;
                    last[indices[at]] = 0;
                    remap[used++] = indices[at];
                    small[count++] = 0;
                }
            }
        }
        for (i = 0, fresh = used; i < unit; i++) {
            uint32_t v = indices[at + i];
            if (stamp[v] != pass || last[v] + window < fresh + unit) {
                stamp[v] = pass;
                last[v] = used;
                remap[used++] = v;
            }
            small[count++] = (uint16_t)last[v];
        }
    }
    if (used)
        emit_mesh(g, topology, source, remap, used, small, count, lo, hi);
    free(remap); free(last); free(stamp); free(small);
}

/* A directed edge of a triangle: the two vertices in the triangle's winding order. */
typedef struct Edge {
    uint64_t key;
    uint32_t triangle;
} Edge;

typedef struct Strips {
    const uint32_t *indices;
    Edge           *edges;
    uint32_t        edgeCount;
    uint32_t       *mark; /* per triangle: UINT32_MAX once in a strip, else the last trial that walked over it */
} Strips;

static int by_edge(const void *a, const void *b)
{
    uint64_t x = ((const Edge *)a)->key, y = ((const Edge *)b)->key;
    return x < y ? -1 : x > y;
}

/* A triangle outside every strip and outside this trial with the edge a to b; *x gets its third vertex. */
static int edge_triangle(const Strips *s, uint32_t a, uint32_t b, uint32_t trial, uint32_t *triangle, uint32_t *x)
{
    uint64_t key = (uint64_t)a << 32 | b;
    uint32_t lo = 0, hi = s->edgeCount;

    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (s->edges[mid].key < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (; lo < s->edgeCount && s->edges[lo].key == key; lo++) {
        uint32_t t = s->edges[lo].triangle, m = s->mark[t];
        const uint32_t *v = s->indices + (size_t)t * 3;

        if (m == UINT32_MAX || m == trial)
            continue;
        *triangle = t;
        *x = v[0] != a && v[0] != b ? v[0] : v[1] != a && v[1] != b ? v[1] : v[2];
        return 1;
    }
    return 0;
}

/* Walks on from the strip's last two indices p, q, marking the triangles; n indices so far, out + n written.
 * Triangle n - 2 of a strip is wound p, q, x when n is even and q, p, x when n is odd; `flip` swaps the two. */
static uint32_t strip_grow(const Strips *s, uint32_t p, uint32_t q, uint32_t n, int flip, uint32_t trial, uint32_t *out)
{
    uint32_t next, x;

    while ((n & 1) ^ flip ? edge_triangle(s, q, p, trial, &next, &x) : edge_triangle(s, p, q, trial, &next, &x)) {
        uint32_t t, y;

        s->mark[next] = trial;
        /* No triangle straight on past x, but one round the corner past p and x: p again turns the strip. */
        if (!(((n + 1) & 1) ^ flip ? edge_triangle(s, x, q, trial, &t, &y) : edge_triangle(s, q, x, trial, &t, &y)) &&
            (((n + 2) & 1) ^ flip ? edge_triangle(s, x, p, trial, &t, &y) : edge_triangle(s, p, x, trial, &t, &y))) {
            if (out)
                out[n] = p;
            n++;
        } else {
            p = q;
        }
        if (out)
            out[n] = x;
        n++;
        q = x;
    }
    return n;
}

/* A strip through triangle `first`, grown forward from corner r and backward, marking its triangles;
 * returns its indices. `back` is scratch for two indices per triangle of the mesh, plus 4. */
static uint32_t strip_walk(const Strips *s, uint32_t first, int r, uint32_t trial, uint32_t *out, uint32_t *back)
{
    const uint32_t *v = s->indices + (size_t)first * 3;
    uint32_t a = v[r], p = v[(r + 1) % 3], q = v[(r + 2) % 3], m, n, i, lead;

    s->mark[first] = trial;
    /* Backward: the strip q, p, a read from its other end, so its windings are swapped. */
    m = strip_grow(s, p, a, 3, 1, trial, back) - 3;
    /* An odd count in front would swap the first triangle's winding: one repeated index sets it right. */
    lead = m & 1;
    if (out) {
        for (i = 0; i < lead; i++)
            out[i] = back[3 + m - 1];
        for (i = 0; i < m; i++)
            out[lead + i] = back[3 + m - 1 - i];
        out[lead + m] = a;
        out[lead + m + 1] = p;
        out[lead + m + 2] = q;
    }
    n = strip_grow(s, p, q, lead + m + 3, 0, trial, out);
    return n;
}

/* Triangles outside every strip that share an edge with triangle t. */
static uint32_t strip_neighbors(const Strips *s, uint32_t t)
{
    const uint32_t *v = s->indices + (size_t)t * 3;
    uint32_t count = 0, other, x;
    int c;

    for (c = 0; c < 3; c++)
        count += (uint32_t)edge_triangle(s, v[(c + 1) % 3], v[c], UINT32_MAX, &other, &x);
    return count;
}

/* Turns a triangle list into one triangle strip with every triangle's winding kept: each strip starts at the
 * triangle left with the fewest neighbors, and two strips are joined by repeated indices, which make triangles
 * of no area. */
static uint32_t *stripify(const uint32_t *indices, uint32_t indexCount, uint32_t *stripCount)
{
    uint32_t triangles = indexCount / 3, t, count = 0, trial = 0, left = 0;
    uint32_t *out = xalloc(((size_t)triangles * 6 + 8) * 4), *strip = xalloc(((size_t)triangles * 2 + 8) * 4);
    uint32_t *back = xalloc(((size_t)triangles * 2 + 8) * 4);
    Strips s = { indices, xalloc(((size_t)triangles * 3 + 1) * sizeof(Edge)), 0, xalloc(((size_t)triangles + 1) * 4) };
    int c;

    for (t = 0; t < triangles; t++) {
        const uint32_t *v = indices + (size_t)t * 3;

        s.mark[t] = 0;
        if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0]) {
            s.mark[t] = UINT32_MAX; /* a triangle of no area is left out */
            continue;
        }
        left++;
        for (c = 0; c < 3; c++) {
            s.edges[s.edgeCount].key = (uint64_t)v[c] << 32 | v[(c + 1) % 3];
            s.edges[s.edgeCount++].triangle = t;
        }
    }
    qsort(s.edges, s.edgeCount, sizeof(Edge), by_edge);

    while (left) {
        uint32_t start = 0, least = 4, best = 0, n, k;
        int corner = 0;

        for (t = 0; t < triangles && least; t++)
            if (s.mark[t] != UINT32_MAX && (k = strip_neighbors(&s, t)) < least) {
                least = k;
                start = t;
            }
        for (c = 0; c < 3; c++) {
            n = strip_walk(&s, start, c, ++trial, NULL, back);
            if (n > best) {
                best = n;
                corner = c;
            }
        }
        n = strip_walk(&s, start, corner, UINT32_MAX, strip, back);
        for (k = 0; k < n; k++)
            left -= k >= 2 && strip[k] != strip[k - 1] && strip[k] != strip[k - 2] && strip[k - 1] != strip[k - 2];
        if (count) {
            /* The strip's first index lands on an even position, so its triangles keep their winding. */
            out[count] = out[count - 1];
            count++;
            out[count++] = strip[0];
            if (count & 1)
                out[count++] = strip[0];
        }
        memcpy(out + count, strip, (size_t)n * 4);
        count += n;
    }
    free(strip); free(back); free(s.edges); free(s.mark);
    *stripCount = count;
    return out;
}

/* Writes a primitive's meshes: triangles with indices as strips by roughness, other indexed primitives with
 * emit_near(), the rest in runs of at most 65536 vertices. `mode` is the glTF mode, for the error. */
static void emit_geometry(Geometry *g, PvkPrimitiveTopology topology, uint32_t corners, int mode, float *const *source,
                          const uint32_t *indices, uint32_t indexCount, uint32_t n, const float *lo, const float *hi,
                          float roughnessFactor)
{
    uint32_t i;

    if (indices && topology == PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST) {
        const float *vm = source[PVKL_ATTRIBUTE_MATERIAL];
        uint32_t bands = vm ? ROUGHNESS_BANDS : 1, band, *part = xalloc(((size_t)indexCount + 3) * 4);
        float *smooth = xalloc((size_t)n * sizeof(float)), *sums = xalloc((size_t)n * sizeof(float));
        uint32_t *counts = xalloc((size_t)n * 4), round;

        /* The bands follow the roughness averaged over neighbors, so few strips are cut. */
        for (i = 0; vm && i < n; i++)
            smooth[i] = vm[i * 3 + 1];
        for (round = 0; vm && round < ROUGHNESS_ROUNDS; round++) {
            memset(sums, 0, (size_t)n * sizeof(float));
            memset(counts, 0, (size_t)n * 4);
            for (i = 0; i + 2 < indexCount; i += 3) {
                float r = (smooth[indices[i]] + smooth[indices[i + 1]] + smooth[indices[i + 2]]) / 3.0f;
                int c3;
                for (c3 = 0; c3 < 3; c3++) {
                    sums[indices[i + c3]] += r;
                    counts[indices[i + c3]]++;
                }
            }
            for (i = 0; i < n; i++)
                if (counts[i])
                    smooth[i] = sums[i] / (float)counts[i];
        }

        for (band = 0; band < bands; band++) {
            uint32_t count = 0, stripCount, *strip;
            double sum = 0.0;

            for (i = 0; i + 2 < indexCount; i += 3) {
                float r = vm ? roughnessFactor * (vm[indices[i] * 3 + 1] + vm[indices[i + 1] * 3 + 1] + vm[indices[i + 2] * 3 + 1]) / 3.0f
                             : meshRoughness;
                float s = vm ? roughnessFactor * (smooth[indices[i]] + smooth[indices[i + 1]] + smooth[indices[i + 2]]) / 3.0f : r;
                uint32_t b = (uint32_t)(s * (float)bands);

                if ((b < bands ? b : bands - 1) != band)
                    continue;
                memcpy(part + count, indices + i, 3 * 4);
                count += 3;
                sum += r;
            }
            if (!count)
                continue;
            meshRoughness = (float)(sum / (count / 3));
            strip = stripify(part, count, &stripCount);
            if (stripCount)
                emit_near(g, PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 0, source, strip, stripCount, n, lo, hi, 1);
            free(strip);
        }
        free(part); free(smooth); free(sums); free(counts);
    } else if (indices && topology != PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN) {
        emit_near(g, topology, corners, source, indices, indexCount, n, lo, hi, 0);
    } else if (n <= 65536) {
        uint16_t *small = xalloc((size_t)indexCount * 2);
        for (i = 0; i < indexCount; i++)
            small[i] = (uint16_t)indices[i];
        emit_mesh(g, topology, source, NULL, n, small, indexCount, lo, hi);
        free(small);
    } else if (!corners || indices) {
        die("a primitive of mode %d has %u vertices; only triangles, lines and points are split at 65536", mode, (unsigned)n);
    } else {
        /* Without indices: meshes of 65535 or 65536 vertices, whole triangles, lines or points each. */
        uint32_t step = 65536 - 65536 % corners, at;
        uint32_t *remap = xalloc(65536 * 4);

        for (at = 0; at < n - n % corners; at += step) {
            uint32_t count = n - n % corners - at < step ? n - n % corners - at : step;
            for (i = 0; i < count; i++)
                remap[i] = at + i;
            emit_mesh(g, topology, source, remap, count, NULL, 0, lo, hi);
        }
        free(remap);
    }
}

/* A vertex's joints of weight above 0, or all 4 without WEIGHTS_0, added to set[] once each; returns the new count. */
static uint32_t vertex_joints(float *const *source, uint32_t v, uint32_t *set, uint32_t count)
{
    const float *w = source[PVKL_ATTRIBUTE_WEIGHTS];
    uint32_t c, k;

    for (c = 0; c < 4; c++) {
        uint32_t j = (uint32_t)source[PVKL_ATTRIBUTE_JOINTS][(size_t)v * 4 + c];
        if (w && !(w[(size_t)v * 4 + c] > 0.0f))
            continue;
        for (k = 0; k < count && set[k] != j; k++)
            ;
        if (k == count)
            set[count++] = j;
    }
    return count;
}

/* The joints of one triangle, line or point: up to 12, rising, the rest UINT32_MAX. */
typedef struct UnitJoints {
    uint32_t joint[12];
    uint32_t count;
    uint32_t unit;
} UnitJoints;

static int by_joints(const void *x, const void *y)
{
    const UnitJoints *a = x, *b = y;
    int k;

    for (k = 0; k < 12; k++)
        if (a->joint[k] != b->joint[k])
            return a->joint[k] < b->joint[k] ? -1 : 1;
    return a->unit < b->unit ? -1 : a->unit > b->unit;
}

static int by_value(const void *x, const void *y)
{
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return a < b ? -1 : a > b;
}

/* Writes a skinned primitive as meshes of at most PVKL_MAX_MESH_JOINTS joints: strips and fans become lists, the
 * triangles, lines or points that use the same joints go together, and each group takes the group that adds the
 * fewest joints next. Each group's JOINTS values are rewritten as indices into the group's joint list. */
static void emit_skinned(Geometry *g, PvkPrimitiveTopology topology, uint32_t corners, int mode, float **source,
                         const uint32_t *indices, uint32_t indexCount, uint32_t n, const float *lo, const float *hi,
                         float roughnessFactor, uint32_t jointCount)
{
    uint32_t count = indices ? indexCount : n, unit = corners, units = 0, u, k, c, i, left, part = 0;
    PvkPrimitiveTopology list = topology;
    float *original = source[PVKL_ATTRIBUTE_JOINTS], *joints = xalloc((size_t)n * 4 * sizeof(float));
    float mean = meshRoughness;
    uint32_t *vertex, *slot = xalloc((size_t)jointCount * 4), *mark = xalloc((size_t)jointCount * 4);
    uint32_t *setStart, *setDone, setCount = 0, *chosen;
    UnitJoints *uj;

#define AT(x) (indices ? indices[x] : (x))
    if (!corners) {
        unit = topology == PVK_PRIMITIVE_TOPOLOGY_LINE_STRIP ? 2 : 3;
        list = unit == 2 ? PVK_PRIMITIVE_TOPOLOGY_LINE_LIST : PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    }
    vertex = xalloc(((size_t)count * 3 + 3) * 4);
    if (corners) {
        for (units = 0; (units + 1) * unit <= count; units++)
            for (c = 0; c < unit; c++)
                vertex[units * unit + c] = AT(units * unit + c);
    } else if (unit == 2) {
        for (k = 0; k + 1 < count; k++, units++) {
            vertex[units * 2]     = AT(k);
            vertex[units * 2 + 1] = AT(k + 1);
        }
    } else {
        for (k = 0; k + 2 < count; k++, units++) {
            int fan = topology == PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
            vertex[units * 3]     = fan ? AT(0) : AT(k + (k & 1));
            vertex[units * 3 + 1] = fan ? AT(k + 1) : AT(k + 1 - (k & 1));
            vertex[units * 3 + 2] = AT(k + 2);
        }
    }
#undef AT

    uj = xalloc(((size_t)units + 1) * sizeof(UnitJoints));
    for (u = 0; u < units; u++) {
        uint32_t set[12], m = 0;
        for (c = 0; c < unit; c++)
            m = vertex_joints(source, vertex[u * unit + c], set, m);
        qsort(set, m, 4, by_value);
        for (k = 0; k < 12; k++)
            uj[u].joint[k] = k < m ? set[k] : UINT32_MAX;
        uj[u].count = m;
        uj[u].unit  = u;
    }
    qsort(uj, units, sizeof(UnitJoints), by_joints);
    setStart = xalloc(((size_t)units + 2) * 4);
    for (u = 0; u < units; u++)
        if (!u || memcmp(uj[u].joint, uj[u - 1].joint, sizeof(uj[u].joint)))
            setStart[setCount++] = u;
    setStart[setCount] = units;
    setDone = xalloc(((size_t)setCount + 1) * 4);
    chosen  = xalloc(((size_t)units + 1) * 3 * 4);

    for (left = setCount; left; ) {
        uint32_t picked = 0;

        part++;
        meshJointCount = 0;
        for (;;) {
            uint32_t best = UINT32_MAX, bestNew = 0, s;

            for (s = 0; s < setCount; s++) {
                uint32_t fresh = 0;
                if (setDone[s])
                    continue;
                for (k = 0; k < uj[setStart[s]].count; k++)
                    fresh += mark[uj[setStart[s]].joint[k]] != part;
                if (meshJointCount + fresh > PVKL_MAX_MESH_JOINTS)
                    continue;
                if (best == UINT32_MAX || fresh < bestNew ||
                    (fresh == bestNew && setStart[s + 1] - setStart[s] > setStart[best + 1] - setStart[best])) {
                    best = s;
                    bestNew = fresh;
                }
            }
            if (best == UINT32_MAX)
                break;
            setDone[best] = 1;
            left--;
            for (k = 0; k < uj[setStart[best]].count; k++) {
                uint32_t j = uj[setStart[best]].joint[k];
                if (mark[j] != part) {
                    mark[j] = part;
                    slot[j] = meshJointCount;
                    meshJoints[meshJointCount++] = j;
                }
            }
            for (u = setStart[best]; u < setStart[best + 1]; u++)
                for (c = 0; c < unit; c++)
                    chosen[picked++] = vertex[uj[u].unit * unit + c];
        }
        if (!meshJointCount)
            meshJoints[meshJointCount++] = 0;

        /* The group's vertices name their joints by place in the group's list; a joint of weight 0 names entry 0. */
        for (i = 0; i < picked; i++) {
            uint32_t v = chosen[i];
            for (c = 0; c < 4; c++) {
                uint32_t j = (uint32_t)original[(size_t)v * 4 + c];
                int used = !source[PVKL_ATTRIBUTE_WEIGHTS] || source[PVKL_ATTRIBUTE_WEIGHTS][(size_t)v * 4 + c] > 0.0f;
                joints[(size_t)v * 4 + c] = used && mark[j] == part ? (float)slot[j] : 0.0f;
            }
        }
        source[PVKL_ATTRIBUTE_JOINTS] = joints;
        meshRoughness = mean;
        if (indices || !corners) {
            emit_geometry(g, list, unit, mode, source, chosen, picked, n, lo, hi, roughnessFactor);
        } else {
            uint32_t step = 65536 - 65536 % unit, at;
            for (at = 0; at < picked; at += step)
                emit_mesh(g, list, source, chosen + at, picked - at < step ? picked - at : step, NULL, 0, lo, hi);
        }
        source[PVKL_ATTRIBUTE_JOINTS] = original;
    }
    meshJointCount = 0;
    free(joints); free(vertex); free(slot); free(mark); free(uj); free(setStart); free(setDone); free(chosen);
}

static Geometry *get_geometry(const cgltf_data *data, const cgltf_primitive *prim, uint32_t jointCount)
{
    static const struct { PvkPrimitiveTopology topology; uint32_t corners; } modes[] = {
        [cgltf_primitive_type_points]         = { PVK_PRIMITIVE_TOPOLOGY_POINT_LIST, 1 },
        [cgltf_primitive_type_lines]          = { PVK_PRIMITIVE_TOPOLOGY_LINE_LIST, 2 },
        [cgltf_primitive_type_line_loop]      = { PVK_PRIMITIVE_TOPOLOGY_LINE_LIST, 0 },
        [cgltf_primitive_type_line_strip]     = { PVK_PRIMITIVE_TOPOLOGY_LINE_STRIP, 0 },
        [cgltf_primitive_type_triangles]      = { PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 3 },
        [cgltf_primitive_type_triangle_strip] = { PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 0 },
        [cgltf_primitive_type_triangle_fan]   = { PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN, 0 },
    };
    const cgltf_accessor *acc[PVKL_MAX_MESH_ATTRIBUTES] = { 0 };
    float *source[PVKL_MAX_MESH_ATTRIBUTES] = { 0 };
    float roughnessFactor = 1.0f;
    const cgltf_material *material = prim->material ? prim->material
                                   : attributeFormat[PVKL_ATTRIBUTE_MATERIAL] ? &defaultMaterial : NULL;
    float lo[3] = { 0, 0, 0 }, hi[3] = { 0, 0, 0 };
    const cgltf_image *image;
    uint32_t *indices = NULL;
    uint32_t i, n, indexCount = 0, corners;
    PvkPrimitiveTopology topology;
    Geometry *g;
    cgltf_size k;
    int a, c;

    for (i = 0; i < geometryCount; i++)
        if (geometries[i].primitive == prim)
            return &geometries[i];
    geometries = realloc(geometries, (geometryCount + 1) * sizeof(Geometry));
    if (!geometries)
        die("out of memory");
    g = &geometries[geometryCount++];
    memset(g, 0, sizeof(*g));
    g->primitive = prim;

    if (prim->type == cgltf_primitive_type_line_loop)
        die("a primitive has mode LINE_LOOP, which is not converted");
    if (prim->has_draco_mesh_compression)
        die("a primitive has compressed vertices (KHR_draco_mesh_compression), which are not converted");
    topology = modes[prim->type].topology;
    corners  = modes[prim->type].corners;
    if (prim->targets_count && !warned[1]++)
        warn("morph targets are left out");

    for (k = 0; k < prim->attributes_count; k++) {
        const cgltf_attribute *at = &prim->attributes[k];

        a = at->type == cgltf_attribute_type_position ? PVKL_ATTRIBUTE_POSITION
          : at->type == cgltf_attribute_type_normal   ? PVKL_ATTRIBUTE_NORMAL
          : at->type == cgltf_attribute_type_texcoord ? PVKL_ATTRIBUTE_TEXCOORD
          : at->type == cgltf_attribute_type_color    ? PVKL_ATTRIBUTE_COLOR
          : at->type == cgltf_attribute_type_joints   ? PVKL_ATTRIBUTE_JOINTS
          : at->type == cgltf_attribute_type_weights  ? PVKL_ATTRIBUTE_WEIGHTS
          : at->type == cgltf_attribute_type_tangent  ? PVKL_ATTRIBUTE_TANGENT : -1;
        if (a < 0 || at->index != 0) {
            if (!warned[0]++)
                warn("attributes other than POSITION, NORMAL, TANGENT, TEXCOORD_0, COLOR_0, JOINTS_0 and WEIGHTS_0 are left out (%s)",
                     at->name ? at->name : "no name");
            continue;
        }
        acc[a] = at->data;
    }
    if (!acc[PVKL_ATTRIBUTE_POSITION])
        die("a primitive has no POSITION");
    if (acc[PVKL_ATTRIBUTE_POSITION]->count > 0xFFFFFFFFu)
        die("a primitive has too many vertices");
    n = (uint32_t)acc[PVKL_ATTRIBUTE_POSITION]->count;
    if (!n)
        die("a primitive has no vertices");
    for (a = 0; a < PVKL_MAX_MESH_ATTRIBUTES; a++) {
        int have;
        if (!acc[a])
            continue;
        have = (int)cgltf_num_components(acc[a]->type);
        if (have > attributeFormat[a]->comps || (have < attributeFormat[a]->comps && a != PVKL_ATTRIBUTE_COLOR))
            die("%s has %d components", attributeInfo[a].gltfName, have);
        source[a] = read_floats(acc[a], attributeFormat[a]->comps, have, n);
    }

    for (i = 0; i < n; i++)
        for (c = 0; c < 3; c++) {
            float v = source[PVKL_ATTRIBUTE_POSITION][i * 3 + c];
            lo[c] = !i || v < lo[c] ? v : lo[c];
            hi[c] = !i || v > hi[c] ? v : hi[c];
        }
    /* A vertex holds the normal texture's direction, and the base color's texels take the relief. */
    if (attributeFormat[PVKL_ATTRIBUTE_NORMAL_TEXTURE] && material && slot_image(material, SLOT_NORMAL)) {
        reliefBase   = slot_image(material, SLOT_BASE_COLOR);
        reliefNormal = slot_image(material, SLOT_NORMAL);
        reliefScale  = material->normal_texture.scale;
    } else {
        reliefBase = reliefNormal = NULL;
    }
    /* A vertex holds the textures' values, and an opaque material's base color texels take them too. */
    shareBase = maskBase = maskEmissive = NULL;
    if (attributeFormat[PVKL_ATTRIBUTE_MATERIAL] && material && material->alpha_mode == cgltf_alpha_mode_mask) {
        maskBase     = slot_image(material, SLOT_BASE_COLOR);
        maskEmissive = slot_image(material, SLOT_EMISSIVE);
        maskMaterial = material;
    }
    if (attributeFormat[PVKL_ATTRIBUTE_MATERIAL] && material) {
        shareBase      = slot_image(material, SLOT_BASE_COLOR);
        shareMaterial  = material;
        shareKeepAlpha = material->alpha_mode != cgltf_alpha_mode_opaque;
    }
    reliefComposite = NULL;
    if (attributeFormat[PVKL_ATTRIBUTE_MATERIAL] && material && material->alpha_mode != cgltf_alpha_mode_opaque)
        reliefComposite = &madeImages[material_number(material) * MADE + 2];
    /* A primitive without TEXCOORD_0 gets the coordinate 0, 0, which reads a stand-in's white texel. */
    if (!source[PVKL_ATTRIBUTE_TEXCOORD] && attributeFormat[PVKL_ATTRIBUTE_TEXCOORD] && attributeFormat[PVKL_ATTRIBUTE_MATERIAL])
        source[PVKL_ATTRIBUTE_TEXCOORD] = xalloc((size_t)n * 2 * sizeof(float));
    /* A widened texture's image fills only its top left part; the textures of a material share TEXCOORD_0. */
    if (source[PVKL_ATTRIBUTE_TEXCOORD]) {
        float sx = 1.0f, sy = 1.0f;
        int slot, found = 0;

        for (slot = 0; slot < SLOTS; slot++) {
            const PvklModelTexture *t;
            uint32_t index;
            float fx, fy;

            if (!(image = slot_image(material, slot)))
                continue;
            /* A MASK or BLEND material is drawn with its composite and metal color in two of its slots. */
            if (slot == SLOT_METALLIC_ROUGHNESS && reliefComposite)
                get_texture(data, reliefComposite);
            if (slot == SLOT_OCCLUSION && reliefComposite)
                get_texture(data, reliefComposite + 1);
            index = get_texture(data, image); /* may move `textures` */
            t = &textures[index].rec;
            fx = (float)t->sourceWidth / (float)t->width;
            fy = (float)t->sourceHeight / (float)t->height;
            if (found && (fx != sx || fy != sy))
                die("material %s: its PNGs fill different parts of their textures once widened to powers of two; "
                    "give the PNGs of one material the same width and height, or powers of two",
                    material->name ? material->name : "without a name");
            sx = fx; sy = fy; found = 1;
        }
        for (i = 0; i < n; i++) {
            source[PVKL_ATTRIBUTE_TEXCOORD][i * 2]     *= sx;
            source[PVKL_ATTRIBUTE_TEXCOORD][i * 2 + 1] *= sy;
        }
    }
    if (material && material->normal_texture.texture && !acc[PVKL_ATTRIBUTE_TANGENT] &&
        !attributeFormat[PVKL_ATTRIBUTE_NORMAL_TEXTURE])
        warn("material %s has a normal texture and a primitive with the material has no TANGENT; tangents are not computed",
             material->name ? material->name : "without a name");
    if (source[PVKL_ATTRIBUTE_TEXCOORD] && attributeFormat[PVKL_ATTRIBUTE_TEXCOORD]->kind != KIND_FLOAT) {
        const Fmt *f = attributeFormat[PVKL_ATTRIBUTE_TEXCOORD];
        float least = f->kind == KIND_SNORM ? -1.0f : 0.0f;
        for (i = 0; i < n * 2; i++) {
            float v = source[PVKL_ATTRIBUTE_TEXCOORD][i];
            if (v < least - 0.0001f || v > 1.0001f)
                die("a texture coordinate is %g; %s holds %g..1 (R32G32_SFLOAT holds any)", v, f->name, least);
        }
    }
    if (source[PVKL_ATTRIBUTE_JOINTS]) {
        uint32_t most = attributeFormat[PVKL_ATTRIBUTE_JOINTS]->compBytes == 1 ? 255 : 65535;
        for (i = 0; i < n * 4; i++) {
            float v = source[PVKL_ATTRIBUTE_JOINTS][i];
            if (v < 0.0f || v > (float)most || (jointCount && v >= (float)jointCount))
                die("a vertex names joint %g; the skin has %u joints and %s holds 0..%u", v, (unsigned)jointCount,
                    attributeFormat[PVKL_ATTRIBUTE_JOINTS]->name, (unsigned)most);
        }
    }

    if (prim->indices) {
        indexCount = (uint32_t)prim->indices->count;
        indices = xalloc((size_t)indexCount * 4);
        for (i = 0; i < indexCount; i++) {
            indices[i] = (uint32_t)cgltf_accessor_read_index(prim->indices, i);
            if (indices[i] >= n)
                die("an index is %u and the primitive has %u vertices", (unsigned)indices[i], (unsigned)n);
        }
    }
    if (attributeFormat[PVKL_ATTRIBUTE_MATERIAL])
        source[PVKL_ATTRIBUTE_MATERIAL] = vertex_material(data, material, n, source[PVKL_ATTRIBUTE_TEXCOORD]);
    if (attributeFormat[PVKL_ATTRIBUTE_NORMAL_TEXTURE] && source[PVKL_ATTRIBUTE_NORMAL])
        source[PVKL_ATTRIBUTE_NORMAL_TEXTURE] =
            vertex_normal_texture(data, material, n, source[PVKL_ATTRIBUTE_POSITION], source[PVKL_ATTRIBUTE_NORMAL],
                                  source[PVKL_ATTRIBUTE_TEXCOORD], source[PVKL_ATTRIBUTE_TANGENT], indices, indexCount,
                                  prim->type == cgltf_primitive_type_triangles);

    {
        const float *vm = source[PVKL_ATTRIBUTE_MATERIAL];
        double sum = 0.0;

        roughnessFactor = material && material->has_pbr_metallic_roughness
                        ? material->pbr_metallic_roughness.roughness_factor : 1.0f;
        for (i = 0; vm && i < n; i++)
            sum += vm[i * 3 + 1];
        meshRoughness = roughnessFactor * (vm && n ? (float)(sum / n) : 1.0f);
    }
    if (source[PVKL_ATTRIBUTE_JOINTS] && jointCount)
        emit_skinned(g, topology, corners, (int)prim->type, source, indices, indexCount, n, lo, hi, roughnessFactor, jointCount);
    else
        emit_geometry(g, topology, corners, (int)prim->type, source, indices, indexCount, n, lo, hi, roughnessFactor);
    for (a = 0; a < PVKL_MAX_MESH_ATTRIBUTES; a++)
        free(source[a]);
    free(indices);
    return g;
}

/* ---------------------------------------------------------------- nodes */

static uint32_t *nodeOrder; /* glTF node index to model node index */
static uint32_t  nodesPlaced;

static void place_node(const cgltf_data *data, const cgltf_node *node)
{
    cgltf_size k;

    nodeOrder[node - data->nodes] = nodesPlaced++;
    for (k = 0; k < node->children_count; k++)
        place_node(data, node->children[k]);
}

/* A column-major matrix to translation, rotation quaternion and scale. */
static void decompose(const float *m, float *t, float *q, float *s)
{
    float r[3][3], trace;
    int c, i;

    for (c = 0; c < 3; c++) {
        t[c] = m[12 + c];
        s[c] = sqrtf(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] + m[c * 4 + 2] * m[c * 4 + 2]);
    }
    /* A mirrored matrix: one axis takes the flip. */
    if (m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]) < 0.0f)
        s[0] = -s[0];
    for (c = 0; c < 3; c++)
        for (i = 0; i < 3; i++)
            r[c][i] = s[c] != 0.0f ? m[c * 4 + i] / s[c] : (c == i ? 1.0f : 0.0f);
    trace = r[0][0] + r[1][1] + r[2][2];
    if (trace > 0.0f) {
        float k = sqrtf(trace + 1.0f) * 2.0f;
        q[3] = 0.25f * k;
        q[0] = (r[1][2] - r[2][1]) / k;
        q[1] = (r[2][0] - r[0][2]) / k;
        q[2] = (r[0][1] - r[1][0]) / k;
    } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
        float k = sqrtf(1.0f + r[0][0] - r[1][1] - r[2][2]) * 2.0f;
        q[3] = (r[1][2] - r[2][1]) / k;
        q[0] = 0.25f * k;
        q[1] = (r[1][0] + r[0][1]) / k;
        q[2] = (r[2][0] + r[0][2]) / k;
    } else if (r[1][1] > r[2][2]) {
        float k = sqrtf(1.0f + r[1][1] - r[0][0] - r[2][2]) * 2.0f;
        q[3] = (r[2][0] - r[0][2]) / k;
        q[0] = (r[1][0] + r[0][1]) / k;
        q[1] = 0.25f * k;
        q[2] = (r[2][1] + r[1][2]) / k;
    } else {
        float k = sqrtf(1.0f + r[2][2] - r[0][0] - r[1][1]) * 2.0f;
        q[3] = (r[0][1] - r[1][0]) / k;
        q[0] = (r[2][0] + r[0][2]) / k;
        q[1] = (r[2][1] + r[1][2]) / k;
        q[2] = 0.25f * k;
    }
}

static void normalize_quat(float *q)
{
    float len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    int c;

    if (len == 0.0f) {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
        return;
    }
    for (c = 0; c < 4; c++)
        q[c] /= len;
}

static void copy_name(char *dst, const char *src)
{
    if (src)
        snprintf(dst, PVKL_MAX_NAME, "%s", src);
}

/* ---------------------------------------------------------------- main */

static void usage(void)
{
    fprintf(stderr,
            "usage: meshc input.gltf|input.glb -o output.pvm [options]\n"
            "  --position FORMAT            R32G32B32_SFLOAT R16G16B16_SNORM R16G16B16_UNORM R8G8B8_SNORM R8G8B8_UNORM\n"
            "  --normal FORMAT              R32G32B32_SFLOAT R16G16B16_SNORM R8G8B8_SNORM\n"
            "  --texcoord FORMAT            R32G32_SFLOAT R16G16_UNORM R16G16_SNORM R8G8_UNORM R8G8_SNORM\n"
            "  --color FORMAT               R32G32B32A32_SFLOAT R16G16B16A16_UNORM R8G8B8A8_UNORM\n"
            "  --joints FORMAT              R16G16B16A16_USCALED R8G8B8A8_USCALED\n"
            "  --weights FORMAT             R32G32B32A32_SFLOAT R16G16B16A16_UNORM R8G8B8A8_UNORM\n"
            "  --image-format FORMAT        T8 T4 CT32 CT24 CT16\n"
            "  --color-table-format FORMAT  CT32 CT16, with --image-format T8 or T4\n"
            "An option left out takes the first format of its list.\n");
    exit(1);
}

int main(int argc, char **argv)
{
    const char *input = NULL, *output = NULL, *slash;
    cgltf_options options = { 0 };
    cgltf_data *data = NULL;
    PvklModelHeader header;
    PvklMesh *meshes = NULL;
    uint32_t (*meshJointLists)[PVKL_MAX_MESH_JOINTS] = NULL;
    Buf head = { 0 }, clipData = { 0 };
    uint32_t meshCount = 0, i, at;
    cgltf_size k, j;
    FILE *f;
    int a;

    for (a = 1; a < argc; a++) {
        int attribute = -1, n;

        for (n = 0; n < PVKL_MAX_MESH_ATTRIBUTES; n++)
            if (attributeInfo[n].option && !strcmp(argv[a], attributeInfo[n].option))
                attribute = n;
        if (attribute >= 0 || !strcmp(argv[a], "-o") || !strcmp(argv[a], "--image-format") ||
            !strcmp(argv[a], "--color-table-format")) {
            if (a + 1 >= argc)
                die("%s needs a value", argv[a]);
            if (attribute >= 0)
                attributeFormat[attribute] = parse_vertex_format(attribute, argv[a + 1]);
            else if (!strcmp(argv[a], "-o"))
                output = argv[a + 1];
            else if (!strcmp(argv[a], "--image-format"))
                imageFormat = parse_image_format(argv[a], argv[a + 1], 0);
            else
                colorTableFormat = parse_image_format(argv[a], argv[a + 1], 1);
            a++;
        } else if (argv[a][0] == '-') {
            usage();
        } else if (!input) {
            input = argv[a];
        } else {
            usage();
        }
    }
    if (!input || !output)
        usage();
    attributeFormat[PVKL_ATTRIBUTE_TANGENT]        = parse_vertex_format(PVKL_ATTRIBUTE_TANGENT, "R8G8B8A8_SNORM");
    attributeFormat[PVKL_ATTRIBUTE_MATERIAL]       = parse_vertex_format(PVKL_ATTRIBUTE_MATERIAL, "R32G32B32_SFLOAT");
    attributeFormat[PVKL_ATTRIBUTE_NORMAL_TEXTURE] = parse_vertex_format(PVKL_ATTRIBUTE_NORMAL_TEXTURE, "R32G32B32_SFLOAT");
    /* An option left out: the largest vertex format; T8 textures, whose CT32 color table the material passes swap. */
    for (a = 0; a < PVKL_MAX_MESH_ATTRIBUTES; a++)
        if (!attributeFormat[a])
            attributeFormat[a] = parse_vertex_format(a, attributeInfo[a].formats[0]);
    if (imageFormat == PVK_FORMAT_UNDEFINED)
        imageFormat = PVK_FORMAT_T8;
    if ((imageFormat == PVK_FORMAT_T8 || imageFormat == PVK_FORMAT_T4) && colorTableFormat == PVK_FORMAT_UNDEFINED)
        colorTableFormat = PVK_FORMAT_CT32;
    if (imageFormat != PVK_FORMAT_T8 && imageFormat != PVK_FORMAT_T4 && colorTableFormat != PVK_FORMAT_UNDEFINED)
        die("--color-table-format goes with --image-format T8 or T4 only");

    slash = strrchr(input, '/');
    if (strrchr(input, '\\') > slash)
        slash = strrchr(input, '\\');
    if (slash)
        snprintf(inputDir, sizeof(inputDir), "%.*s", (int)(slash - input + 1), input);

    if (cgltf_parse_file(&options, input, &data) != cgltf_result_success)
        die("cannot read %s as glTF 2.0", input);
    if (cgltf_load_buffers(&options, data, input) != cgltf_result_success)
        die("cannot read the buffers of %s", input);
    if (cgltf_validate(data) != cgltf_result_success)
        die("%s is not valid glTF 2.0", input);
    madeData   = data;
    madeImages = xalloc(((data->materials_count + 1) * MADE + 1) * sizeof(cgltf_image));
    defaultMaterial.has_pbr_metallic_roughness = 1;
    defaultMaterial.pbr_metallic_roughness.metallic_factor = defaultMaterial.pbr_metallic_roughness.roughness_factor = 1.0f;
    for (k = 0; k < 4; k++)
        defaultMaterial.pbr_metallic_roughness.base_color_factor[k] = 1.0f;
    defaultMaterial.alpha_cutoff = 0.5f;


    /* Nodes, a parent before its children. */
    nodeOrder = xalloc(data->nodes_count * 4);
    for (k = 0; k < data->nodes_count; k++)
        if (!data->nodes[k].parent)
            place_node(data, &data->nodes[k]);
    if (nodesPlaced != data->nodes_count)
        die("the nodes of %s do not form trees", input);

    /* Meshes: each node's primitives. */
    for (k = 0; k < data->nodes_count; k++) {
        const cgltf_node *node = &data->nodes[k];

        if (!node->mesh)
            continue;
        for (j = 0; j < node->mesh->primitives_count; j++) {
            const cgltf_primitive *prim = &node->mesh->primitives[j];
            const Geometry *g = get_geometry(data, prim, node->skin ? (uint32_t)node->skin->joints_count : 0);

            meshes = realloc(meshes, (meshCount + g->meshCount) * sizeof(PvklMesh));
            meshJointLists = realloc(meshJointLists, (meshCount + g->meshCount) * sizeof(*meshJointLists));
            if (!meshes || !meshJointLists)
                die("out of memory");
            for (i = 0; i < g->meshCount; i++) {
                PvklMesh *m = &meshes[meshCount];
                memcpy(meshJointLists[meshCount++], g->joints[i], sizeof(*meshJointLists));
                *m = g->meshes[i];
                m->jointCount = node->skin ? m->jointCount : 0;
                m->node     = nodeOrder[k];
                m->skin     = node->skin ? (uint32_t)(node->skin - data->skins) : PVKL_NONE;
                m->material = prim->material ? (uint32_t)(prim->material - data->materials)
                            : attributeFormat[PVKL_ATTRIBUTE_MATERIAL] ? (uint32_t)data->materials_count : PVKL_NONE;
                defaultUsed |= !prim->material && attributeFormat[PVKL_ATTRIBUTE_MATERIAL];
            }
        }
    }
    if (!meshCount)
        die("%s has no mesh on a node", input);

    /* The first part of the file: header, arrays, then the skins' and clips' data. */
    memset(&header, 0, sizeof(header));
    header.magic   = PVKL_MODEL_MAGIC;
    header.version = PVKL_MODEL_VERSION;
    buf_reserve(&head, sizeof(header));
    header.meshCount  = meshCount;
    header.meshOffset = buf_add(&head, meshes, meshCount * sizeof(PvklMesh));
    for (i = 0; i < meshCount; i++)
        if (meshes[i].jointCount) {
            uint32_t list = buf_add(&head, meshJointLists[i], meshes[i].jointCount * 4);
            ((PvklMesh *)(head.p + header.meshOffset))[i].jointsOffset = list;
        }

    header.materialCount  = (uint32_t)data->materials_count + (uint32_t)defaultUsed;
    header.materialOffset = (uint32_t)head.n;
    for (k = 0; k < header.materialCount; k++) {
        const cgltf_material *src = numbered_material((uint32_t)k);
        uint32_t slots[SLOTS];
        PvklMaterial m;
        int slot;

        for (slot = 0; slot < SLOTS; slot++) {
            const cgltf_image *image = slot_image(src, slot);
            slots[slot] = image ? get_texture(data, image) : PVKL_NONE;
        }
        if (attributeFormat[PVKL_ATTRIBUTE_MATERIAL] && src->alpha_mode != cgltf_alpha_mode_opaque) {
            slots[SLOT_METALLIC_ROUGHNESS] = get_texture(data, &madeImages[k * MADE + 2]);
            slots[SLOT_OCCLUSION]          = get_texture(data, &madeImages[k * MADE + 3]);
        }
        memset(&m, 0, sizeof(m));
        copy_name(m.name, src->name);
        m.baseColorFactor[0] = m.baseColorFactor[1] = m.baseColorFactor[2] = m.baseColorFactor[3] = 1.0f;
        m.metallicFactor = m.roughnessFactor = 1.0f;
        if (src->has_pbr_metallic_roughness) {
            memcpy(m.baseColorFactor, src->pbr_metallic_roughness.base_color_factor, sizeof(m.baseColorFactor));
            m.metallicFactor  = src->pbr_metallic_roughness.metallic_factor;
            m.roughnessFactor = src->pbr_metallic_roughness.roughness_factor;
        }
        m.baseColorTexture         = slots[SLOT_BASE_COLOR];
        m.metallicRoughnessTexture = slots[SLOT_METALLIC_ROUGHNESS];
        m.normalTexture            = slots[SLOT_NORMAL];
        m.occlusionTexture         = slots[SLOT_OCCLUSION];
        m.emissiveTexture          = slots[SLOT_EMISSIVE];
        m.normalScale              = src->normal_texture.texture ? src->normal_texture.scale : 1.0f;
        m.occlusionStrength        = src->occlusion_texture.texture ? src->occlusion_texture.scale : 1.0f;
        memcpy(m.emissiveFactor, src->emissive_factor, sizeof(m.emissiveFactor));
        m.alphaMode   = src->alpha_mode == cgltf_alpha_mode_mask ? PVKL_ALPHA_MODE_MASK
                      : src->alpha_mode == cgltf_alpha_mode_blend ? PVKL_ALPHA_MODE_BLEND : PVKL_ALPHA_MODE_OPAQUE;
        m.alphaCutoff = src->alpha_cutoff;
        m.doubleSided = src->double_sided ? 1 : 0;
        buf_add(&head, &m, sizeof(m));
    }

    header.textureCount  = textureCount;
    header.textureOffset = buf_reserve(&head, textureCount * sizeof(PvklModelTexture));

    header.nodeCount  = (uint32_t)data->nodes_count;
    header.nodeOffset = buf_reserve(&head, data->nodes_count * sizeof(PvklNode));
    for (k = 0; k < data->nodes_count; k++) {
        const cgltf_node *src = &data->nodes[k];
        PvklNode n;

        memset(&n, 0, sizeof(n));
        copy_name(n.name, src->name);
        n.parent = src->parent ? nodeOrder[src->parent - data->nodes] : PVKL_NONE;
        if (src->has_matrix) {
            decompose(src->matrix, n.translation, n.rotation, n.scale);
        } else {
            memcpy(n.translation, src->translation, sizeof(n.translation));
            memcpy(n.rotation, src->rotation, sizeof(n.rotation));
            memcpy(n.scale, src->scale, sizeof(n.scale));
        }
        normalize_quat(n.rotation);
        memcpy(head.p + header.nodeOffset + nodeOrder[k] * sizeof(PvklNode), &n, sizeof(n));
    }

    header.skinCount  = (uint32_t)data->skins_count;
    header.skinOffset = buf_reserve(&head, data->skins_count * sizeof(PvklSkin));
    for (k = 0; k < data->skins_count; k++) {
        const cgltf_skin *src = &data->skins[k];
        PvklSkin s;

        s.jointCount   = (uint32_t)src->joints_count;
        s.jointsOffset = (uint32_t)head.n;
        for (j = 0; j < src->joints_count; j++)
            buf_add(&head, &nodeOrder[src->joints[j] - data->nodes], 4);
        s.inverseBindOffset = buf_reserve(&head, src->joints_count * 64);
        for (j = 0; j < src->joints_count; j++) {
            float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
            if (src->inverse_bind_matrices && !cgltf_accessor_read_float(src->inverse_bind_matrices, j, m, 16))
                die("skin %u's inverse bind matrices cannot be read", (unsigned)k);
            memcpy(head.p + s.inverseBindOffset + j * 64, m, 64);
        }
        memcpy(head.p + header.skinOffset + k * sizeof(PvklSkin), &s, sizeof(s));
    }

    /* Each clip's range, written after the textures: the channels, then their keys. */
    header.clipCount  = (uint32_t)data->animations_count;
    header.clipOffset = buf_reserve(&head, data->animations_count * sizeof(PvklClip));
    for (k = 0; k < data->animations_count; k++) {
        const cgltf_animation *src = &data->animations[k];
        PvklChannel *channels = xalloc(src->channels_count * sizeof(PvklChannel));
        Buf keyData = { 0 };
        PvklClip clip;

        memset(&clip, 0, sizeof(clip));
        copy_name(clip.name, src->name);
        for (j = 0; j < src->channels_count; j++) {
            const cgltf_animation_channel *ch = &src->channels[j];
            const cgltf_animation_sampler *s = ch->sampler;
            PvklChannel *out = &channels[clip.channelCount];
            uint32_t comps, keys, per, n;
            float *times, *values;

            if (!ch->target_node || !s || !s->input || !s->output || !s->input->count)
                continue;
            if (ch->target_path == cgltf_animation_path_type_translation)
                out->path = PVKL_CHANNEL_PATH_TRANSLATION;
            else if (ch->target_path == cgltf_animation_path_type_rotation)
                out->path = PVKL_CHANNEL_PATH_ROTATION;
            else if (ch->target_path == cgltf_animation_path_type_scale)
                out->path = PVKL_CHANNEL_PATH_SCALE;
            else {
                if (!warned[1]++)
                    warn("morph targets are left out");
                continue;
            }
            comps = out->path == PVKL_CHANNEL_PATH_ROTATION ? 4 : 3;
            keys  = (uint32_t)s->input->count;
            per   = s->interpolation == cgltf_interpolation_type_cubic_spline ? 3 : 1;
            if (per == 3 && !warned[2]++)
                warn("CUBICSPLINE channels are stored as LINEAR, without their tangents");
            if (s->output->count != (cgltf_size)keys * per || cgltf_num_components(s->output->type) != comps)
                die("animation %u channel %u has %u keys and %u values of %u components", (unsigned)k, (unsigned)j, (unsigned)keys,
                    (unsigned)s->output->count, (unsigned)cgltf_num_components(s->output->type));
            times  = xalloc((size_t)keys * 4);
            values = xalloc((size_t)keys * per * comps * 4);
            if (cgltf_accessor_unpack_floats(s->input, times, keys) != keys ||
                cgltf_accessor_unpack_floats(s->output, values, (cgltf_size)keys * per * comps) != (cgltf_size)keys * per * comps)
                die("animation %u channel %u cannot be read", (unsigned)k, (unsigned)j);
            out->node          = nodeOrder[ch->target_node - data->nodes];
            out->interpolation = s->interpolation == cgltf_interpolation_type_step ? PVKL_INTERPOLATION_STEP : PVKL_INTERPOLATION_LINEAR;
            out->keyCount      = keys;
            out->timesOffset   = buf_add(&keyData, times, (size_t)keys * 4);
            out->valuesOffset  = (uint32_t)keyData.n;
            for (n = 0; n < keys; n++) {
                /* a cubic spline key is in-tangent, value, out-tangent */
                float *v = values + ((size_t)n * per + (per == 3)) * comps;
                if (comps == 4)
                    normalize_quat(v);
                buf_add(&keyData, v, comps * 4);
                if (times[n] > clip.duration)
                    clip.duration = times[n];
            }
            free(times);
            free(values);
            clip.channelCount++;
        }
        /* the keys follow the channels, so their offsets move past the channel array */
        for (j = 0; j < clip.channelCount; j++) {
            channels[j].timesOffset  += clip.channelCount * (uint32_t)sizeof(PvklChannel);
            channels[j].valuesOffset += clip.channelCount * (uint32_t)sizeof(PvklChannel);
        }
        clip.offset = buf_add(&clipData, channels, clip.channelCount * sizeof(PvklChannel));
        buf_add(&clipData, keyData.p, keyData.n);
        buf_align(&clipData, 16);
        clip.size = (uint32_t)(clipData.n - clip.offset);
        free(channels);
        free(keyData.p);
        memcpy(head.p + header.clipOffset + k * sizeof(PvklClip), &clip, sizeof(clip));
    }
    buf_align(&head, 16);
    buf_align(&vertexData, 16);
    buf_align(&indexData, 16);

    header.headSize     = (uint32_t)head.n;
    header.vertexOffset = header.headSize;
    header.vertexSize   = (uint32_t)vertexData.n;
    header.indexOffset  = header.vertexOffset + header.vertexSize;
    header.indexSize    = (uint32_t)indexData.n;
    at = header.indexOffset + header.indexSize;
    for (i = 0; i < textureCount; i++) {
        PvklModelTexture *t = &textures[i].rec;

        t->texelOffset = at;
        at += t->texelSize;
        if (t->colorTableSize) {
            t->colorTableOffset = at;
            at += (t->colorTableSize + 15) & ~15u;
        }
        memcpy(head.p + header.textureOffset + i * sizeof(PvklModelTexture), t, sizeof(*t));
    }
    for (k = 0; k < header.clipCount; k++) {
        PvklClip *clip = (PvklClip *)(head.p + header.clipOffset + k * sizeof(PvklClip));
        clip->offset += at;
    }
    at += (uint32_t)clipData.n;
    header.fileSize = at;
    memcpy(head.p, &header, sizeof(header));

    f = fopen(output, "wb");
    if (!f)
        die("cannot write %s", output);
    fwrite(head.p, 1, head.n, f);
    fwrite(vertexData.p, 1, vertexData.n, f);
    fwrite(indexData.p, 1, indexData.n, f);
    for (i = 0; i < textureCount; i++) {
        static const uint8_t zero[16];
        const PvklModelTexture *t = &textures[i].rec;

        fwrite(textures[i].texels, 1, t->texelSize, f);
        if (t->colorTableSize) {
            fwrite(textures[i].table, 1, t->colorTableSize, f);
            fwrite(zero, 1, ((t->colorTableSize + 15) & ~15u) - t->colorTableSize, f);
        }
    }
    fwrite(clipData.p, 1, clipData.n, f);
    if (ferror(f) || fclose(f))
        die("cannot write %s", output);

    printf("%s: %u bytes; %u meshes, %u bytes of vertices, %u of indices; %u materials; %u textures; %u nodes; %u skins; %u clips\n",
           output, (unsigned)header.fileSize, (unsigned)header.meshCount, (unsigned)header.vertexSize, (unsigned)header.indexSize,
           (unsigned)header.materialCount, (unsigned)header.textureCount, (unsigned)header.nodeCount, (unsigned)header.skinCount,
           (unsigned)header.clipCount);
    for (i = 0; i < textureCount; i++)
        printf("  texture %u: %ux%u from %ux%u, %u bytes of texels, %u of color table\n", (unsigned)i,
               (unsigned)textures[i].rec.width, (unsigned)textures[i].rec.height, (unsigned)textures[i].rec.sourceWidth,
               (unsigned)textures[i].rec.sourceHeight, (unsigned)textures[i].rec.texelSize, (unsigned)textures[i].rec.colorTableSize);
    return 0;
}
