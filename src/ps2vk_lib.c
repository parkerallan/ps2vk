/* ps2vk helper functions (pvkl): the steps most applications repeat, built on the pvk functions. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <png.h>

#include "ps2vk.h"
#include "pvk_internal.h"

PvkResult pvklLoadShader(PvkDevice device, const char *path, PvkShaderModule *module)
{
    PvkShaderModuleCreateInfo info = { .sType = PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    FILE *f;
    uint32_t *code;
    long size;
    PvkResult res;

    if (!device || !path || !module) {
        pvk_error("pvklLoadShader: device, path and module must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    *module = NULL;
    f = fopen(path, "rb");
    if (!f) {
        pvk_error("pvklLoadShader: cannot open %s\n", path);
        return PVK_ERROR_INITIALIZATION_FAILED;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) {
        pvk_error("pvklLoadShader: %s is empty\n", path);
        fclose(f);
        return PVK_ERROR_INVALID_SHADER;
    }
    code = malloc((size_t)size);
    if (!code) {
        pvk_error("pvklLoadShader: out of memory for %s (%ld bytes)\n", path, size);
        fclose(f);
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    }
    if (fread(code, 1, (size_t)size, f) != (size_t)size) {
        pvk_error("pvklLoadShader: cannot read %s\n", path);
        fclose(f);
        free(code);
        return PVK_ERROR_INITIALIZATION_FAILED;
    }
    fclose(f);
    info.codeSize = (size_t)size;
    info.pCode    = code;
    res = pvkCreateShaderModule(device, &info, module);
    free(code); /* the module keeps its own copy */
    return res;
}

PvkResult pvklFindMemoryType(PvkPhysicalDevice physicalDevice, uint32_t memoryTypeBits, uint32_t properties,
                             uint32_t *memoryTypeIndex)
{
    PvkPhysicalDeviceMemoryProperties memory;

    if (!physicalDevice || !memoryTypeIndex) {
        pvk_error("pvklFindMemoryType: physicalDevice and memoryTypeIndex must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    pvkGetPhysicalDeviceMemoryProperties(physicalDevice, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; i++) {
        if ((memoryTypeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & properties) == properties) {
            *memoryTypeIndex = i;
            return PVK_SUCCESS;
        }
    }
    pvk_error("pvklFindMemoryType: no memory type in memoryTypeBits 0x%x has properties 0x%x\n",
              (unsigned)memoryTypeBits, (unsigned)properties);
    return PVK_ERROR_FEATURE_NOT_PRESENT;
}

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

PvkResult pvklLoadImage(const char *path, PvkFormat format, PvkFormat colorTableFormat, PvklImage *image)
{
    FILE *f;
    png_structp png;
    png_infop info;
    png_bytep *volatile rows = NULL;
    uint8_t *volatile buf = NULL;
    png_colorp plte = NULL;
    png_bytep trns = NULL;
    int entries = 0, trnsCount = 0, colorType, depth, indexed;
    uint32_t w, h, x, y, srcBytes;
    size_t i, n;
    volatile PvkResult res = PVK_ERROR_FORMAT_NOT_SUPPORTED;
    volatile PvkFormat fmt = format;

    if (!path || !image) {
        pvk_error("pvklLoadImage: path and image must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    memset(image, 0, sizeof(*image));
    if (format != PVK_FORMAT_CT32 && format != PVK_FORMAT_CT24 && format != PVK_FORMAT_CT16 &&
        format != PVK_FORMAT_T8 && format != PVK_FORMAT_T4) {
        pvk_error("pvklLoadImage: format must be a texture format (PVK_FORMAT_CT32/CT24/CT16/T8/T4)\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if (colorTableFormat != PVK_FORMAT_UNDEFINED && colorTableFormat != PVK_FORMAT_CT32 && colorTableFormat != PVK_FORMAT_CT16) {
        pvk_error("pvklLoadImage: colorTableFormat must be PVK_FORMAT_UNDEFINED, PVK_FORMAT_CT32 or PVK_FORMAT_CT16\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if ((format == PVK_FORMAT_T8 || format == PVK_FORMAT_T4) && colorTableFormat == PVK_FORMAT_UNDEFINED) {
        pvk_error("pvklLoadImage: PVK_FORMAT_T8 and PVK_FORMAT_T4 require a color table: "
                  "colorTableFormat must be PVK_FORMAT_CT32 or PVK_FORMAT_CT16\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    f = fopen(path, "rb");
    if (!f) {
        pvk_error("pvklLoadImage: cannot open %s\n", path);
        return PVK_ERROR_INITIALIZATION_FAILED;
    }
    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    info = png ? png_create_info_struct(png) : NULL;
    if (!info) {
        png_destroy_read_struct(&png, NULL, NULL);
        fclose(f);
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    }
    /* libpng jumps back here on any read error. */
    if (setjmp(png_jmpbuf(png))) {
        pvk_error("pvklLoadImage: %s is not a PNG libpng can read\n", path);
        goto fail;
    }
    png_init_io(png, f);
    png_read_info(png, info);
    w = png_get_image_width(png, info);
    h = png_get_image_height(png, info);
    colorType = png_get_color_type(png, info);
    depth = png_get_bit_depth(png, info);
    if (w < 8 || w > 1024 || (w & (w - 1)) || h < 8 || h > 1024 || (h & (h - 1))) {
        pvk_error("pvklLoadImage: %s is %ux%u; a GS texture's width and height are powers of two from 8 to 1024\n",
                  path, (unsigned)w, (unsigned)h);
        goto fail;
    }
    if (colorType == PNG_COLOR_TYPE_PALETTE) {
        png_get_PLTE(png, info, &plte, &entries);
        png_get_tRNS(png, info, &trns, &trnsCount, NULL);
    }
    indexed = fmt == PVK_FORMAT_T8 || fmt == PVK_FORMAT_T4;
    if (indexed && colorType != PNG_COLOR_TYPE_PALETTE) {
        pvk_error("pvklLoadImage: %s is not an indexed PNG; PVK_FORMAT_T8 and PVK_FORMAT_T4 keep a PNG's palette\n", path);
        goto fail;
    }
    if (fmt == PVK_FORMAT_T4 && entries > 16) {
        pvk_error("pvklLoadImage: %s has %d colors; PVK_FORMAT_T4 holds 16\n", path, entries);
        goto fail;
    }

    if (indexed) {
        image->colorTableFormat  = colorTableFormat;
        image->colorTableEntries = fmt == PVK_FORMAT_T4 ? 16 : 256;
        image->colorTableSize    = image->colorTableEntries * (image->colorTableFormat == PVK_FORMAT_CT16 ? 2 : 4);
        for (x = 0; x < image->colorTableEntries; x++) {
            uint32_t in = x < (uint32_t)entries;
            uint32_t r = in ? plte[x].red : 0, g = in ? plte[x].green : 0, b = in ? plte[x].blue : 0;
            uint32_t a = x < (uint32_t)trnsCount ? trns[x] : 255;
            if (image->colorTableFormat == PVK_FORMAT_CT16) {
                uint16_t c = ct16(r, g, b, a);
                memcpy(image->colorTable + x * 2, &c, 2);
            } else {
                uint32_t c = r | g << 8 | b << 16 | gs_alpha(a) << 24;
                memcpy(image->colorTable + x * 4, &c, 4);
            }
        }
        png_set_packing(png); /* one index per byte */
        srcBytes = 1;
    } else {
        /* Every PNG kind to 8-bit R, G, B, A. */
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
        srcBytes = 4;
    }
    png_read_update_info(png, info);

    n = (size_t)w * h;
    buf = malloc(n * srcBytes);
    rows = malloc(h * sizeof(png_bytep));
    if (!buf || !rows) {
        pvk_error("pvklLoadImage: out of memory for %s (%ux%u)\n", path, (unsigned)w, (unsigned)h);
        res = PVK_ERROR_OUT_OF_HOST_MEMORY;
        goto fail;
    }
    for (y = 0; y < h; y++)
        rows[y] = buf + (size_t)y * w * srcBytes;
    png_read_image(png, rows);
    png_destroy_read_struct(&png, &info, NULL);
    fclose(f);
    free(rows);

    /* Each format's texels are no larger than what was read, so buf is converted in place. */
    {
        uint8_t *t = buf;
        switch (fmt) {
        case PVK_FORMAT_T4: /* two indices per byte, the first in the low 4 bits */
            for (i = 0; i < n; i += 2)
                t[i / 2] = (uint8_t)((t[i] & 15) | (t[i + 1] & 15) << 4);
            image->rowBytes = w / 2;
            break;
        case PVK_FORMAT_T8:
            image->rowBytes = w;
            break;
        case PVK_FORMAT_CT16:
            for (i = 0; i < n; i++) {
                uint16_t c = ct16(t[i * 4], t[i * 4 + 1], t[i * 4 + 2], t[i * 4 + 3]);
                memcpy(t + i * 2, &c, 2);
            }
            image->rowBytes = w * 2;
            break;
        case PVK_FORMAT_CT24:
            for (i = 0; i < n; i++)
                memmove(t + i * 3, t + i * 4, 3);
            image->rowBytes = w * 3;
            break;
        default: /* PVK_FORMAT_CT32 */
            for (i = 0; i < n; i++)
                t[i * 4 + 3] = (uint8_t)gs_alpha(t[i * 4 + 3]);
            image->rowBytes = w * 4;
            break;
        }
    }
    image->width     = w;
    image->height    = h;
    image->format    = fmt;
    image->texels    = buf;
    image->texelSize = (size_t)image->rowBytes * h;
    return PVK_SUCCESS;

fail:
    png_destroy_read_struct(&png, &info, NULL);
    fclose(f);
    free(rows);
    free(buf);
    memset(image, 0, sizeof(*image));
    return res;
}

void pvklFreeImage(PvklImage *image)
{
    if (!image)
        return;
    free(image->texels);
    memset(image, 0, sizeof(*image));
}

/* Bytes of one row of a level w texels wide. */
static uint32_t row_bytes(PvkFormat format, uint32_t w)
{
    switch (format) {
    case PVK_FORMAT_T4:   return w / 2;
    case PVK_FORMAT_T8:   return w;
    case PVK_FORMAT_CT16: return w * 2;
    case PVK_FORMAT_CT24: return w * 3;
    default:              return w * 4;
    }
}

/* A CT16 texel as red, green, blue (5 bits each) and the alpha bit. */
static void ct16_split(uint16_t c, uint32_t *v)
{
    v[0] = c & 31;
    v[1] = (c >> 5) & 31;
    v[2] = (c >> 10) & 31;
    v[3] = c >> 15;
}

/* Color number i of the image's color table as 8-bit red, green, blue and GS alpha (0..0x80). */
static void table_color(const PvklImage *image, uint32_t i, uint32_t *v)
{
    if (image->colorTableFormat == PVK_FORMAT_CT16) {
        uint16_t c;
        memcpy(&c, image->colorTable + i * 2, 2);
        ct16_split(c, v);
        v[0] <<= 3; v[1] <<= 3; v[2] <<= 3; v[3] <<= 7;
    } else {
        for (int k = 0; k < 4; k++)
            v[k] = image->colorTable[i * 4 + k];
    }
}

/* Color number of an indexed texel. */
static uint32_t get_index(PvkFormat format, const uint8_t *row, uint32_t x)
{
    if (format == PVK_FORMAT_T4)
        return (row[x / 2] >> (x & 1) * 4) & 15;
    return row[x];
}

/* The average of the four colors a, b, c, d as the number of the nearest color in the table. */
static uint32_t nearest_color(const uint32_t (*table)[4], uint32_t entries, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t best = 0, bestDist = ~0u;
    int32_t avg[4];

    if (a == b && a == c && a == d)
        return a;
    for (int k = 0; k < 4; k++)
        avg[k] = (int32_t)((table[a][k] + table[b][k] + table[c][k] + table[d][k] + 2) / 4);
    for (uint32_t i = 0; i < entries; i++) {
        uint32_t dist = 0;
        for (int k = 0; k < 4; k++) {
            int32_t diff = (int32_t)table[i][k] - avg[k];
            dist += (uint32_t)(diff * diff);
        }
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

/* Writes a level w by h from the level above it: each texel from the 2x2 texels over it. */
static void halve_level(const PvklImage *image, const uint32_t (*table)[4], const uint8_t *src, uint8_t *dst,
                        uint32_t w, uint32_t h)
{
    PvkFormat format = image->format;
    uint32_t srcRow = row_bytes(format, w * 2), dstRow = row_bytes(format, w);

    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *s0 = src + (size_t)(y * 2) * srcRow, *s1 = s0 + srcRow;
        uint8_t *d = dst + (size_t)y * dstRow;

        for (uint32_t x = 0; x < w; x++) {
            switch (format) {
            case PVK_FORMAT_T4: {
                uint32_t i = nearest_color(table, image->colorTableEntries,
                                           get_index(format, s0, x * 2), get_index(format, s0, x * 2 + 1),
                                           get_index(format, s1, x * 2), get_index(format, s1, x * 2 + 1));
                /* two indices per byte, the first in the low 4 bits */
                d[x / 2] = (uint8_t)(x & 1 ? d[x / 2] | i << 4 : i);
                break;
            }
            case PVK_FORMAT_T8:
                d[x] = (uint8_t)nearest_color(table, image->colorTableEntries, s0[x * 2], s0[x * 2 + 1],
                                              s1[x * 2], s1[x * 2 + 1]);
                break;
            case PVK_FORMAT_CT16: {
                uint32_t sum[4] = { 0, 0, 0, 0 }, v[4];
                uint16_t c;
                for (int k = 0; k < 4; k++) {
                    memcpy(&c, (k < 2 ? s0 : s1) + (x * 2 + (k & 1)) * 2, 2);
                    ct16_split(c, v);
                    sum[0] += v[0]; sum[1] += v[1]; sum[2] += v[2]; sum[3] += v[3];
                }
                /* the alpha bit is set when two or more of the four are */
                c = (uint16_t)((sum[3] >= 2 ? 0x8000 : 0) | ((sum[2] + 2) / 4) << 10 | ((sum[1] + 2) / 4) << 5 |
                               ((sum[0] + 2) / 4));
                memcpy(d + x * 2, &c, 2);
                break;
            }
            default: { /* PVK_FORMAT_CT24 and PVK_FORMAT_CT32: one byte per channel */
                uint32_t n = format == PVK_FORMAT_CT24 ? 3 : 4;
                for (uint32_t k = 0; k < n; k++)
                    d[x * n + k] = (uint8_t)((s0[x * 2 * n + k] + s0[(x * 2 + 1) * n + k] +
                                              s1[x * 2 * n + k] + s1[(x * 2 + 1) * n + k] + 2) / 4);
                break;
            }
            }
        }
    }
}

PvkResult pvklGenerateMipmaps(PvklImage *image, uint32_t mipLevels, PvkBufferImageCopy *regions)
{
    uint32_t (*table)[4] = NULL;
    uint8_t *texels;
    size_t total = 0, offset = 0;
    int indexed;

    if (!image || !regions || !image->texels) {
        pvk_error("pvklGenerateMipmaps: image, its texels and regions must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if (image->format != PVK_FORMAT_CT32 && image->format != PVK_FORMAT_CT24 && image->format != PVK_FORMAT_CT16 &&
        image->format != PVK_FORMAT_T8 && image->format != PVK_FORMAT_T4) {
        pvk_error("pvklGenerateMipmaps: the image format must be PVK_FORMAT_CT32/CT24/CT16/T8/T4\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    indexed = image->format == PVK_FORMAT_T8 || image->format == PVK_FORMAT_T4;
    if (indexed && ((image->colorTableFormat != PVK_FORMAT_CT32 && image->colorTableFormat != PVK_FORMAT_CT16) ||
                    image->colorTableEntries != (image->format == PVK_FORMAT_T4 ? 16u : 256u))) {
        pvk_error("pvklGenerateMipmaps: a PVK_FORMAT_T8 or PVK_FORMAT_T4 image needs its color table\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if (image->texelSize != (size_t)row_bytes(image->format, image->width) * image->height) {
        pvk_error("pvklGenerateMipmaps: the image must hold level 0 alone (%ux%u)\n",
                  (unsigned)image->width, (unsigned)image->height);
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if (mipLevels < 1 || mipLevels > PVK_MAX_MIP_LEVELS) {
        pvk_error("pvklGenerateMipmaps: mipLevels is %u; must be 1 to %u\n", (unsigned)mipLevels, (unsigned)PVK_MAX_MIP_LEVELS);
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if ((image->width >> (mipLevels - 1)) < 8 || (image->height >> (mipLevels - 1)) < 8) {
        pvk_error("pvklGenerateMipmaps: level %u of a %ux%u image is smaller than 8 texels on a side\n",
                  (unsigned)(mipLevels - 1), (unsigned)image->width, (unsigned)image->height);
        return PVK_ERROR_VALIDATION_FAILED;
    }

    for (uint32_t n = 0; n < mipLevels; n++)
        total += (size_t)row_bytes(image->format, image->width >> n) * (image->height >> n);
    if (indexed) {
        table = malloc(image->colorTableEntries * sizeof(*table));
        if (!table) {
            pvk_error("pvklGenerateMipmaps: out of memory\n");
            return PVK_ERROR_OUT_OF_HOST_MEMORY;
        }
        for (uint32_t i = 0; i < image->colorTableEntries; i++)
            table_color(image, i, table[i]);
    }
    /* A failed realloc leaves the old block as it was. */
    texels = realloc(image->texels, total);
    if (!texels) {
        pvk_error("pvklGenerateMipmaps: out of memory for %u levels (%u bytes)\n", (unsigned)mipLevels, (unsigned)total);
        free(table);
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    }

    /* Every level's bytes are a multiple of 16, so the levels sit back to back. */
    for (uint32_t n = 0; n < mipLevels; n++) {
        uint32_t w = image->width >> n, h = image->height >> n;
        size_t size = (size_t)row_bytes(image->format, w) * h;

        if (n > 0)
            halve_level(image, (const uint32_t (*)[4])table, texels + offset - size * 4, texels + offset, w, h);
        memset(&regions[n], 0, sizeof(regions[n]));
        regions[n].bufferOffset                = offset;
        regions[n].imageSubresource.aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT;
        regions[n].imageSubresource.mipLevel   = n;
        regions[n].imageSubresource.layerCount = 1;
        regions[n].imageExtent.width           = w;
        regions[n].imageExtent.height          = h;
        regions[n].imageExtent.depth           = 1;
        offset += size;
    }
    free(table);
    image->texels    = texels;
    image->texelSize = total;
    return PVK_SUCCESS;
}
