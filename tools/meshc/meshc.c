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
typedef char mesh_size_check[sizeof(PvklMesh) == 280 ? 1 : -1];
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

/* The formats each attribute's option takes, in PvklAttribute order. */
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
    { "--tangent",  "TANGENT",    { "R32G32B32A32_SFLOAT", "R16G16B16A16_SNORM", "R8G8B8A8_SNORM" } },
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
    if (imageFormat == PVK_FORMAT_UNDEFINED)
        die("the glTF file has a texture; name the image format of the textures with --image-format");
    snprintf(name, sizeof(name), "%u (%s)", (unsigned)(image - data->images),
             image->name ? image->name : image->uri && strncmp(image->uri, "data:", 5) ? image->uri : "no name");
    bytes = image_bytes(image, name, &size);
    src = decode_png(name, bytes, size, &w, &h);
    free(bytes);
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
    free(rgba);
    return textureCount++;
}

static int warned[4]; /* attributes left out, morph targets, cubic splines, texture coordinate sets */

/* The textures of a glTF material, in the order of PvklMaterial's texture members. */
enum { SLOT_BASE_COLOR, SLOT_METALLIC_ROUGHNESS, SLOT_NORMAL, SLOT_OCCLUSION, SLOT_EMISSIVE, SLOTS };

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

    if (!v || !v->texture)
        return NULL;
    if (!v->texture->image)
        die("material %s has a %s texture without a PNG image", m->name ? m->name : "without a name", names[slot]);
    if (v->texcoord != 0 && !warned[3]++)
        warn("a %s texture reads TEXCOORD_%d; the model file holds TEXCOORD_0", names[slot], (int)v->texcoord);
    return v->texture->image;
}

/* ---------------------------------------------------------------- meshes */

static Buf vertexData, indexData;

/* The meshes one glTF primitive became; each node that carries the primitive gets a copy with its node and skin. */
typedef struct Geometry {
    const cgltf_primitive *primitive;
    PvklMesh              *meshes;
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
    if (!g->meshes)
        die("out of memory");
    m = &g->meshes[g->meshCount++];
    memset(m, 0, sizeof(*m));
    m->topology = topology;
    m->material = m->skin = m->node = PVKL_NONE;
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

/* Walks a strip from triangle `first` entered at corner r, marking its triangles; returns its indices. */
static uint32_t strip_walk(const Strips *s, uint32_t first, int r, uint32_t trial, uint32_t *out)
{
    const uint32_t *v = s->indices + (size_t)first * 3;
    uint32_t p = v[(r + 1) % 3], q = v[(r + 2) % 3], n = 3, next, x;

    if (out) {
        out[0] = v[r];
        out[1] = p;
        out[2] = q;
    }
    s->mark[first] = trial;
    /* Triangle n - 2 of a strip is wound p, q, x when n is even and q, p, x when n is odd. */
    while (n & 1 ? edge_triangle(s, q, p, trial, &next, &x) : edge_triangle(s, p, q, trial, &next, &x)) {
        s->mark[next] = trial;
        if (out)
            out[n] = x;
        n++;
        p = q;
        q = x;
    }
    return n;
}

/* Turns a triangle list into one triangle strip with every triangle's winding kept: each strip is grown from
 * the first triangle left, and two strips are joined by repeated indices, which make triangles of no area. */
static uint32_t *stripify(const uint32_t *indices, uint32_t indexCount, uint32_t *stripCount)
{
    uint32_t triangles = indexCount / 3, t, count = 0, trial = 0;
    uint32_t *out = xalloc(((size_t)triangles * 6 + 8) * 4), *strip = xalloc(((size_t)triangles + 2) * 4);
    Strips s = { indices, xalloc(((size_t)triangles * 3 + 1) * sizeof(Edge)), 0, xalloc(((size_t)triangles + 1) * 4) };
    int c;

    for (t = 0; t < triangles; t++) {
        const uint32_t *v = indices + (size_t)t * 3;

        s.mark[t] = 0;
        if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0]) {
            s.mark[t] = UINT32_MAX; /* a triangle of no area is left out */
            continue;
        }
        for (c = 0; c < 3; c++) {
            s.edges[s.edgeCount].key = (uint64_t)v[c] << 32 | v[(c + 1) % 3];
            s.edges[s.edgeCount++].triangle = t;
        }
    }
    qsort(s.edges, s.edgeCount, sizeof(Edge), by_edge);

    for (t = 0; t < triangles; t++) {
        uint32_t best = 0, n;
        int corner = 0;

        if (s.mark[t] == UINT32_MAX)
            continue;
        for (c = 0; c < 3; c++) {
            n = strip_walk(&s, t, c, ++trial, NULL);
            if (n > best) {
                best = n;
                corner = c;
            }
        }
        n = strip_walk(&s, t, corner, UINT32_MAX, strip);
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
    free(strip); free(s.edges); free(s.mark);
    *stripCount = count;
    return out;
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
        if (!attributeFormat[a])
            die("the glTF file has %s; name the attribute's format with %s", attributeInfo[a].gltfName, attributeInfo[a].option);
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
    /* A widened texture's image fills only its top left part; the textures of a material share TEXCOORD_0. */
    if (source[PVKL_ATTRIBUTE_TEXCOORD]) {
        float sx = 1.0f, sy = 1.0f;
        int slot, found = 0;

        for (slot = 0; slot < SLOTS; slot++) {
            const PvklModelTexture *t;
            uint32_t index;
            float fx, fy;

            if (!(image = slot_image(prim->material, slot)))
                continue;
            index = get_texture(data, image); /* may move `textures` */
            t = &textures[index].rec;
            fx = (float)t->sourceWidth / (float)t->width;
            fy = (float)t->sourceHeight / (float)t->height;
            if (found && (fx != sx || fy != sy))
                die("material %s: its PNGs fill different parts of their textures once widened to powers of two; "
                    "give the PNGs of one material the same width and height, or powers of two",
                    prim->material->name ? prim->material->name : "without a name");
            sx = fx; sy = fy; found = 1;
        }
        for (i = 0; i < n; i++) {
            source[PVKL_ATTRIBUTE_TEXCOORD][i * 2]     *= sx;
            source[PVKL_ATTRIBUTE_TEXCOORD][i * 2 + 1] *= sy;
        }
    }
    if (prim->material && prim->material->normal_texture.texture && !acc[PVKL_ATTRIBUTE_TANGENT])
        warn("material %s has a normal texture and a primitive with the material has no TANGENT; tangents are not computed",
             prim->material->name ? prim->material->name : "without a name");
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

    if (indices && topology == PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST) {
        uint32_t stripCount, *strip = stripify(indices, indexCount, &stripCount);

        if (stripCount)
            emit_near(g, PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 0, source, strip, stripCount, n, lo, hi, 1);
        free(strip);
    } else if (indices && topology != PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN) {
        emit_near(g, topology, corners, source, indices, indexCount, n, lo, hi, 0);
    } else if (n <= 65536) {
        uint16_t *small = xalloc((size_t)indexCount * 2);
        for (i = 0; i < indexCount; i++)
            small[i] = (uint16_t)indices[i];
        emit_mesh(g, topology, source, NULL, n, small, indexCount, lo, hi);
        free(small);
    } else if (!corners || indices) {
        die("a primitive of mode %d has %u vertices; only triangles, lines and points are split at 65536", (int)prim->type, (unsigned)n);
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
            "  --tangent FORMAT             R32G32B32A32_SFLOAT R16G16B16A16_SNORM R8G8B8A8_SNORM\n"
            "  --image-format FORMAT        CT32 CT24 CT16 T8 T4\n"
            "  --color-table-format FORMAT  CT32 CT16, with --image-format T8 or T4\n"
            "An attribute or texture of the glTF file whose format is not named is an error.\n");
    exit(1);
}

int main(int argc, char **argv)
{
    const char *input = NULL, *output = NULL, *slash;
    cgltf_options options = { 0 };
    cgltf_data *data = NULL;
    PvklModelHeader header;
    PvklMesh *meshes = NULL;
    Buf head = { 0 };
    uint32_t meshCount = 0, i, at;
    cgltf_size k, j;
    FILE *f;
    int a;

    for (a = 1; a < argc; a++) {
        int attribute = -1, n;

        for (n = 0; n < PVKL_MAX_MESH_ATTRIBUTES; n++)
            if (!strcmp(argv[a], attributeInfo[n].option))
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
    if ((imageFormat == PVK_FORMAT_T8 || imageFormat == PVK_FORMAT_T4) && colorTableFormat == PVK_FORMAT_UNDEFINED)
        die("--image-format T8 and T4 require a color table: name its format with --color-table-format");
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

    /* Nodes, a parent before its children. */
    nodeOrder = xalloc(data->nodes_count * 4);
    for (k = 0; k < data->nodes_count; k++)
        if (!data->nodes[k].parent)
            place_node(data, &data->nodes[k]);
    if (nodesPlaced != data->nodes_count)
        die("the nodes of %s do not form trees", input);

    for (k = 0; k < data->skins_count; k++)
        if (data->skins[k].joints_count * 64 > PVK_MAX_UNIFORM_BYTES)
            die("skin %u has %u joints; the joint matrices of a skin go to VU1 in one uniform buffer of %u bytes, %u matrices",
                (unsigned)k, (unsigned)data->skins[k].joints_count, (unsigned)PVK_MAX_UNIFORM_BYTES,
                (unsigned)(PVK_MAX_UNIFORM_BYTES / 64));

    /* Meshes: each node's primitives. */
    for (k = 0; k < data->nodes_count; k++) {
        const cgltf_node *node = &data->nodes[k];

        if (!node->mesh)
            continue;
        for (j = 0; j < node->mesh->primitives_count; j++) {
            const cgltf_primitive *prim = &node->mesh->primitives[j];
            const Geometry *g = get_geometry(data, prim, node->skin ? (uint32_t)node->skin->joints_count : 0);

            meshes = realloc(meshes, (meshCount + g->meshCount) * sizeof(PvklMesh));
            if (!meshes)
                die("out of memory");
            for (i = 0; i < g->meshCount; i++) {
                PvklMesh *m = &meshes[meshCount++];
                *m = g->meshes[i];
                m->node     = nodeOrder[k];
                m->skin     = node->skin ? (uint32_t)(node->skin - data->skins) : PVKL_NONE;
                m->material = prim->material ? (uint32_t)(prim->material - data->materials) : PVKL_NONE;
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

    header.materialCount  = (uint32_t)data->materials_count;
    header.materialOffset = (uint32_t)head.n;
    for (k = 0; k < data->materials_count; k++) {
        const cgltf_material *src = &data->materials[k];
        uint32_t slots[SLOTS];
        PvklMaterial m;
        int slot;

        for (slot = 0; slot < SLOTS; slot++) {
            const cgltf_image *image = slot_image(src, slot);
            slots[slot] = image ? get_texture(data, image) : PVKL_NONE;
        }
        memset(&m, 0, sizeof(m));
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

    header.clipCount  = (uint32_t)data->animations_count;
    header.clipOffset = buf_reserve(&head, data->animations_count * sizeof(PvklClip));
    for (k = 0; k < data->animations_count; k++) {
        const cgltf_animation *src = &data->animations[k];
        PvklChannel *channels = xalloc(src->channels_count * sizeof(PvklChannel));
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
            out->timesOffset   = buf_add(&head, times, (size_t)keys * 4);
            out->valuesOffset  = (uint32_t)head.n;
            for (n = 0; n < keys; n++) {
                /* a cubic spline key is in-tangent, value, out-tangent */
                float *v = values + ((size_t)n * per + (per == 3)) * comps;
                if (comps == 4)
                    normalize_quat(v);
                buf_add(&head, v, comps * 4);
                if (times[n] > clip.duration)
                    clip.duration = times[n];
            }
            free(times);
            free(values);
            clip.channelCount++;
        }
        clip.channelsOffset = buf_add(&head, channels, clip.channelCount * sizeof(PvklChannel));
        free(channels);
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
