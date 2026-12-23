/* ps2vk helper functions (pvkl): the steps most applications repeat, built on the pvk functions. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math3d.h>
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

/* Whether count elements of size bytes at offset lie in the part of a model file kept in EE RAM. */
static int in_head(const PvklModelHeader *h, uint32_t offset, uint32_t count, uint32_t size)
{
    return offset <= h->headSize && (uint64_t)count * size <= h->headSize - offset;
}

/* Why a model file's first part cannot be used, or NULL. */
static const char *check_model(const PvklModelHeader *h)
{
    const uint8_t *base = (const uint8_t *)h;
    const PvklMesh *meshes = (const PvklMesh *)(base + h->meshOffset);
    const PvklMaterial *materials = (const PvklMaterial *)(base + h->materialOffset);
    const PvklModelTexture *textures = (const PvklModelTexture *)(base + h->textureOffset);
    const PvklNode *nodes = (const PvklNode *)(base + h->nodeOffset);
    const PvklSkin *skins = (const PvklSkin *)(base + h->skinOffset);
    const PvklClip *clips = (const PvklClip *)(base + h->clipOffset);
    uint32_t i, k;

    if (!in_head(h, h->meshOffset, h->meshCount, sizeof(PvklMesh)) ||
        !in_head(h, h->materialOffset, h->materialCount, sizeof(PvklMaterial)) ||
        !in_head(h, h->textureOffset, h->textureCount, sizeof(PvklModelTexture)) ||
        !in_head(h, h->nodeOffset, h->nodeCount, sizeof(PvklNode)) ||
        !in_head(h, h->skinOffset, h->skinCount, sizeof(PvklSkin)) ||
        !in_head(h, h->clipOffset, h->clipCount, sizeof(PvklClip)))
        return "an array";
    if (h->vertexOffset > h->fileSize || h->vertexSize > h->fileSize - h->vertexOffset ||
        h->indexOffset > h->fileSize || h->indexSize > h->fileSize - h->indexOffset || !h->vertexSize)
        return "the vertices or indices";
    for (i = 0; i < h->meshCount; i++) {
        const PvklMesh *m = &meshes[i];

        if (m->attributeCount > PVKL_MAX_MESH_ATTRIBUTES || m->node >= h->nodeCount ||
            (m->material != PVKL_NONE && m->material >= h->materialCount) ||
            (m->skin != PVKL_NONE && m->skin >= h->skinCount) ||
            m->firstIndex > h->indexSize / 2 || m->indexCount > h->indexSize / 2 - m->firstIndex)
            return "a mesh";
        if (m->jointCount > PVKL_MAX_MESH_JOINTS || (m->jointCount && m->skin == PVKL_NONE) ||
            !in_head(h, m->jointsOffset, m->jointCount, 4))
            return "a mesh's joints";
        for (k = 0; k < m->jointCount; k++)
            if (((const uint32_t *)(base + m->jointsOffset))[k] >= skins[m->skin].jointCount)
                return "a mesh's joints";
        for (k = 0; k < m->attributeCount; k++)
            if (m->vertexOffsets[k] > h->vertexSize ||
                (uint64_t)m->vertexCount * m->bindings[k].stride > h->vertexSize - m->vertexOffsets[k])
                return "a mesh's vertices";
    }
    for (i = 0; i < h->materialCount; i++) {
        const PvklMaterial *m = &materials[i];
        const uint32_t used[5] = { m->baseColorTexture, m->metallicRoughnessTexture, m->normalTexture, m->occlusionTexture,
                                   m->emissiveTexture };

        for (k = 0; k < 5; k++)
            if (used[k] != PVKL_NONE && used[k] >= h->textureCount)
                return "a material";
        if ((uint32_t)m->alphaMode > PVKL_ALPHA_MODE_BLEND)
            return "a material";
    }
    for (i = 0; i < h->textureCount; i++)
        if (textures[i].texelOffset > h->fileSize || textures[i].texelSize > h->fileSize - textures[i].texelOffset ||
            textures[i].colorTableOffset > h->fileSize || textures[i].colorTableSize > h->fileSize - textures[i].colorTableOffset ||
            !textures[i].texelSize || (textures[i].colorTableEntries && !textures[i].colorTableSize))
            return "a texture";
    for (i = 0; i < h->nodeCount; i++)
        if (nodes[i].parent != PVKL_NONE && nodes[i].parent >= i)
            return "a node";
    for (i = 0; i < h->skinCount; i++) {
        if (!in_head(h, skins[i].jointsOffset, skins[i].jointCount, 4) || !in_head(h, skins[i].inverseBindOffset, skins[i].jointCount, 64))
            return "a skin";
        for (k = 0; k < skins[i].jointCount; k++)
            if (((const uint32_t *)(base + skins[i].jointsOffset))[k] >= h->nodeCount)
                return "a skin";
    }
    for (i = 0; i < h->clipCount; i++)
        if (clips[i].offset > h->fileSize || clips[i].size > h->fileSize - clips[i].offset ||
            (uint64_t)clips[i].channelCount * sizeof(PvklChannel) > clips[i].size)
            return "a clip";
    return NULL;
}

/* A buffer in EE RAM filled with size bytes of the file from offset on. */
static PvkResult model_buffer(PvkPhysicalDevice physicalDevice, PvkDevice device, FILE *f, uint32_t offset, uint32_t size,
                              PvkBuffer *buffer, PvkDeviceMemory *memory)
{
    PvkBufferCreateInfo info = { .size = size };
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkMemoryRequirements req;
    PvkResult res;
    void *mapped;
    size_t got;

    if ((res = pvkCreateBuffer(device, &info, buffer)) != PVK_SUCCESS)
        return res;
    pvkGetBufferMemoryRequirements(device, *buffer, &req);
    if ((res = pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                  &allocInfo.memoryTypeIndex)) != PVK_SUCCESS)
        return res;
    allocInfo.allocationSize = req.size;
    if ((res = pvkAllocateMemory(device, &allocInfo, memory)) != PVK_SUCCESS ||
        (res = pvkBindBufferMemory(device, *buffer, *memory, 0)) != PVK_SUCCESS ||
        (res = pvkMapMemory(device, *memory, 0, size, &mapped)) != PVK_SUCCESS)
        return res;
    got = fseek(f, (long)offset, SEEK_SET) ? 0 : fread(mapped, 1, size, f);
    pvkUnmapMemory(device, *memory);
    return got == size ? PVK_SUCCESS : PVK_ERROR_INITIALIZATION_FAILED;
}

/* An image in GS VRAM. */
static PvkResult model_image(PvkPhysicalDevice physicalDevice, PvkDevice device, uint32_t width, uint32_t height, PvkFormat format,
                             uint32_t mipLevels, PvkImage *image, PvkDeviceMemory *memory)
{
    PvkImageCreateInfo info = { .width = width, .height = height, .format = format, .mipLevels = mipLevels };
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkMemoryRequirements req;
    PvkResult res;

    if ((res = pvkCreateImage(device, &info, image)) != PVK_SUCCESS)
        return res;
    pvkGetImageMemoryRequirements(device, *image, &req);
    if ((res = pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                  &allocInfo.memoryTypeIndex)) != PVK_SUCCESS)
        return res;
    allocInfo.allocationSize = req.size;
    if ((res = pvkAllocateMemory(device, &allocInfo, memory)) != PVK_SUCCESS)
        return res;
    return pvkBindImageMemory(device, *image, *memory, 0);
}

/* Color table c's alpha. Base color of an opaque material: 1 - the metal's red, green or blue.
 * Metal color of a MASK or BLEND material: the metal color's red, green or blue. */
static PvkResult model_mirror_tables(PvkPhysicalDevice physicalDevice, PvklModel *model, uint32_t index)
{
    PvklTexture *t = &model->textures[index];
    const PvklMaterial *material = NULL;
    PvkBufferCreateInfo info = { .size = t->colorTableEntries * 4 };
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkMemoryRequirements req;
    PvkResult res;
    void *colorsMapped, *tableMapped;
    uint32_t i, c;

    for (i = 0; i < model->materialCount && !material; i++) {
        const PvklMaterial *m = &model->materials[i];

        if ((m->alphaMode == PVKL_ALPHA_MODE_OPAQUE ? m->baseColorTexture : m->occlusionTexture) == index)
            material = m;
    }
    if (!material || !t->colorTable || t->colorTableFormat != PVK_FORMAT_CT32)
        return PVK_SUCCESS;
    if ((res = pvkMapMemory(model->device, t->colorTableStagingMemory, 0, info.size, &colorsMapped)) != PVK_SUCCESS)
        return res;
    for (c = 0; c < 3 && res == PVK_SUCCESS; c++) {
        const uint32_t *colors = colorsMapped;
        uint32_t *table;

        if ((res = model_image(physicalDevice, model->device, t->colorTableEntries, 1, PVK_FORMAT_CT32, 1, &t->mirrorTables[c],
                               &t->mirrorTableMemory[c])) != PVK_SUCCESS ||
            (res = pvkCreateBuffer(model->device, &info, &t->mirrorTableStaging[c])) != PVK_SUCCESS)
            break;
        pvkGetBufferMemoryRequirements(model->device, t->mirrorTableStaging[c], &req);
        allocInfo.allocationSize = req.size;
        if ((res = pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                      &allocInfo.memoryTypeIndex)) != PVK_SUCCESS ||
            (res = pvkAllocateMemory(model->device, &allocInfo, &t->mirrorTableStagingMemory[c])) != PVK_SUCCESS ||
            (res = pvkBindBufferMemory(model->device, t->mirrorTableStaging[c], t->mirrorTableStagingMemory[c], 0)) != PVK_SUCCESS ||
            (res = pvkMapMemory(model->device, t->mirrorTableStagingMemory[c], 0, info.size, &tableMapped)) != PVK_SUCCESS)
            break;
        table = tableMapped;
        for (i = 0; i < t->colorTableEntries; i++) {
            /* The color's alpha is the diffuse share, 0x80 for 1. */
            uint32_t alpha = colors[i] >> 24;
            float share = alpha >= 128 ? 0.0f : 1.0f - (float)alpha / 128.0f;
            float metal = (float)((colors[i] >> (8 * c)) & 255) / 255.0f * material->baseColorFactor[c] * share;

            /* The metal color: its alpha is 0 where a MASK material is cut away; BLEND takes baseColorFactor's alpha. */
            if (material->alphaMode != PVKL_ALPHA_MODE_OPAQUE)
                metal = (float)((colors[i] >> (8 * c)) & 255) / 255.0f * material->baseColorFactor[c] *
                        (material->alphaMode == PVKL_ALPHA_MODE_MASK ? (alpha >= 128 ? 1.0f : (float)alpha / 128.0f)
                                                                     : material->baseColorFactor[3]);
            if (metal > 1.0f)
                metal = 1.0f;
            if (material->alphaMode != PVKL_ALPHA_MODE_OPAQUE)
                metal = 1.0f - metal;
            table[i] = 0x00FFFFFFu | (uint32_t)((1.0f - metal) * 128.0f + 0.5f) << 24;
        }
        pvkUnmapMemory(model->device, t->mirrorTableStagingMemory[c]);
    }
    pvkUnmapMemory(model->device, t->colorTableStagingMemory);
    return res;
}

PvkResult pvklLoadModel(PvkPhysicalDevice physicalDevice, PvkDevice device, const char *path, PvklModel *model)
{
    PvklModelHeader header;
    const PvklModelTexture *records;
    const char *wrong;
    uint8_t *head;
    PvkResult res;
    uint32_t i;
    FILE *f;

    if (!physicalDevice || !device || !path || !model) {
        pvk_error("pvklLoadModel: physicalDevice, device, path and model must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    memset(model, 0, sizeof(*model));
    f = fopen(path, "rb");
    if (!f) {
        pvk_error("pvklLoadModel: cannot open %s\n", path);
        return PVK_ERROR_INITIALIZATION_FAILED;
    }
    if (fread(&header, 1, sizeof(header), f) != sizeof(header) || header.magic != PVKL_MODEL_MAGIC ||
        header.version != PVKL_MODEL_VERSION || header.headSize < sizeof(header) || header.headSize > header.fileSize) {
        pvk_error("pvklLoadModel: %s is not a model file of version %u\n", path, (unsigned)PVKL_MODEL_VERSION);
        fclose(f);
        return PVK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    head = malloc(header.headSize);
    if (!head) {
        pvk_error("pvklLoadModel: out of memory for %s (%u bytes)\n", path, (unsigned)header.headSize);
        fclose(f);
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    }
    model->device = device;
    model->file   = (const PvklModelHeader *)head;
    memcpy(head, &header, sizeof(header));
    if (fread(head + sizeof(header), 1, header.headSize - sizeof(header), f) != header.headSize - sizeof(header)) {
        pvk_error("pvklLoadModel: cannot read %s\n", path);
        res = PVK_ERROR_INITIALIZATION_FAILED;
        goto fail;
    }
    if ((wrong = check_model(model->file)) != NULL) {
        pvk_error("pvklLoadModel: %s: an offset or index of %s points outside the file\n", path, wrong);
        res = PVK_ERROR_FORMAT_NOT_SUPPORTED;
        goto fail;
    }
    model->meshCount     = header.meshCount;
    model->meshes        = (const PvklMesh *)(head + header.meshOffset);
    model->materialCount = header.materialCount;
    model->materials     = (const PvklMaterial *)(head + header.materialOffset);
    model->nodeCount     = header.nodeCount;
    model->nodes         = (const PvklNode *)(head + header.nodeOffset);
    model->skinCount     = header.skinCount;
    model->skins         = (const PvklSkin *)(head + header.skinOffset);
    model->clipCount     = header.clipCount;
    model->clips         = (const PvklClip *)(head + header.clipOffset);
    records              = (const PvklModelTexture *)(head + header.textureOffset);
    if (header.textureCount) {
        model->textures = calloc(header.textureCount, sizeof(PvklTexture));
        if (!model->textures) {
            pvk_error("pvklLoadModel: out of memory for %s\n", path);
            res = PVK_ERROR_OUT_OF_HOST_MEMORY;
            goto fail;
        }
        model->textureCount = header.textureCount;
    }

    /* The vertices, indices and texels go from the file straight into their buffers. */
    if ((res = model_buffer(physicalDevice, device, f, header.vertexOffset, header.vertexSize, &model->vertexBuffer,
                            &model->vertexMemory)) != PVK_SUCCESS)
        goto failed_part;
    if (header.indexSize && (res = model_buffer(physicalDevice, device, f, header.indexOffset, header.indexSize,
                                                &model->indexBuffer, &model->indexMemory)) != PVK_SUCCESS)
        goto failed_part;
    for (i = 0; i < header.textureCount; i++) {
        const PvklModelTexture *r = &records[i];
        PvklTexture *t = &model->textures[i];
        PvkImageViewCreateInfo viewInfo = { .levelCount = 1 };

        t->width             = r->width;
        t->height            = r->height;
        t->sourceWidth       = r->sourceWidth;
        t->sourceHeight      = r->sourceHeight;
        t->format            = r->format;
        t->colorTableFormat  = r->colorTableFormat;
        t->colorTableEntries = r->colorTableEntries;
        if ((res = model_image(physicalDevice, device, r->width, r->height, r->format, 1, &t->image, &t->memory)) != PVK_SUCCESS ||
            (res = model_buffer(physicalDevice, device, f, r->texelOffset, r->texelSize, &t->staging, &t->stagingMemory)) != PVK_SUCCESS)
            goto failed_part;
        if (r->colorTableEntries &&
            ((res = model_image(physicalDevice, device, r->colorTableEntries, 1, r->colorTableFormat, 1, &t->colorTable,
                                &t->colorTableMemory)) != PVK_SUCCESS ||
             (res = model_buffer(physicalDevice, device, f, r->colorTableOffset, r->colorTableSize, &t->colorTableStaging,
                                 &t->colorTableStagingMemory)) != PVK_SUCCESS))
            goto failed_part;
        viewInfo.image = t->image;
        if ((res = pvkCreateImageView(device, &viewInfo, &t->view)) != PVK_SUCCESS ||
            (res = model_mirror_tables(physicalDevice, model, i)) != PVK_SUCCESS)
            goto failed_part;
    }
    fclose(f);
    return PVK_SUCCESS;

failed_part:
    pvk_error("pvklLoadModel: cannot read or create a buffer or texture of %s (%d)\n", path, (int)res);
fail:
    fclose(f);
    pvklFreeModel(model);
    return res;
}

PvkResult pvklLoadClip(const PvklModel *model, const char *path, uint32_t clip, PvklLoadedClip *loaded)
{
    PvklModelHeader header;
    const PvklClip *c;
    PvklChannel *channels;
    PvkResult res = PVK_ERROR_FORMAT_NOT_SUPPORTED;
    uint32_t i;
    FILE *f;

    if (loaded)
        memset(loaded, 0, sizeof(*loaded));
    if (!model || !model->file || !path || !loaded || clip >= model->clipCount) {
        pvk_error("pvklLoadClip: model, path and loaded must not be NULL and clip must be below the model's clip count\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    c = &model->clips[clip];
    f = fopen(path, "rb");
    if (!f) {
        pvk_error("pvklLoadClip: cannot open %s\n", path);
        return PVK_ERROR_INITIALIZATION_FAILED;
    }
    if (fread(&header, 1, sizeof(header), f) != sizeof(header) || memcmp(&header, model->file, sizeof(header))) {
        pvk_error("pvklLoadClip: %s is not the file the model was read from\n", path);
        fclose(f);
        return PVK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    channels = malloc(c->size ? c->size : 1);
    if (!channels) {
        pvk_error("pvklLoadClip: out of memory for clip %u of %s (%u bytes)\n", (unsigned)clip, path, (unsigned)c->size);
        fclose(f);
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    }
    if (fseek(f, (long)c->offset, SEEK_SET) || fread(channels, 1, c->size, f) != c->size) {
        pvk_error("pvklLoadClip: cannot read clip %u of %s\n", (unsigned)clip, path);
        res = PVK_ERROR_INITIALIZATION_FAILED;
        goto fail;
    }
    /* Every key a channel names must lie inside the block. */
    for (i = 0; i < c->channelCount; i++) {
        const PvklChannel *ch = &channels[i];
        uint32_t valueSize = ch->path == PVKL_CHANNEL_PATH_ROTATION ? 16 : 12;

        if (ch->node >= model->nodeCount || (uint32_t)ch->path > PVKL_CHANNEL_PATH_SCALE ||
            (uint32_t)ch->interpolation > PVKL_INTERPOLATION_LINEAR || !ch->keyCount || (ch->timesOffset & 3) ||
            (ch->valuesOffset & 3) || ch->timesOffset > c->size || (uint64_t)ch->keyCount * 4 > c->size - ch->timesOffset ||
            ch->valuesOffset > c->size || (uint64_t)ch->keyCount * valueSize > c->size - ch->valuesOffset) {
            pvk_error("pvklLoadClip: %s: channel %u of clip %u points outside the clip or the model's nodes\n", path,
                      (unsigned)i, (unsigned)clip);
            goto fail;
        }
    }
    fclose(f);
    loaded->duration     = c->duration;
    loaded->channelCount = c->channelCount;
    loaded->channels     = channels;
    return PVK_SUCCESS;

fail:
    fclose(f);
    free(channels);
    return res;
}

void pvklFreeClip(PvklLoadedClip *loaded)
{
    if (!loaded)
        return;
    free((void *)loaded->channels);
    memset(loaded, 0, sizeof(*loaded));
}

/* Exponent bits all set: NaN or infinity, which the EE FPU compares as huge numbers. */
static int is_finite(float f)
{
    uint32_t bits;

    memcpy(&bits, &f, sizeof(bits));
    return (bits & 0x7f800000u) != 0x7f800000u;
}

/* out = a blended toward b by f, 0 to 1: 3 floats linearly, or a rotation along the shorter arc. out may be a. */
static void blend(float *out, const float *a, const float *b, float f, uint32_t n)
{
    float wa = 1.0f - f, wb = f, dot, len;
    uint32_t i;

    if (n == 4) {
        float sign = 1.0f;

        dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
        if (dot < 0.0f) {                                   /* q and -q are one rotation: take the shorter arc */
            dot = -dot;
            sign = -1.0f;
        }
        if (dot < 0.9995f) {                                /* slerp; nearly equal rotations blend linearly */
            float angle = acosf(dot), s = sinf(angle);
            wa = sinf((1.0f - f) * angle) / s;
            wb = sinf(f * angle) / s;
        }
        wb *= sign;
    }
    for (i = 0; i < n; i++)
        out[i] = wa * a[i] + wb * b[i];
    if (n == 4) {
        len = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
        for (i = 0; i < 4; i++)
            out[i] /= len;
    }
}

/* The channel's value at time t into out: 3 floats, or 4 for a rotation. */
static void sample_channel(const PvklLoadedClip *clip, const PvklChannel *ch, float t, float *out)
{
    const float *times = (const float *)((const uint8_t *)clip->channels + ch->timesOffset);
    const float *values = (const float *)((const uint8_t *)clip->channels + ch->valuesOffset);
    uint32_t n = ch->path == PVKL_CHANNEL_PATH_ROTATION ? 4 : 3, lo = 0, hi = ch->keyCount - 1;
    float f;

    if (t <= times[0] || ch->keyCount == 1) {
        memcpy(out, values, n * sizeof(float));
        return;
    }
    if (t >= times[hi]) {
        memcpy(out, values + hi * n, n * sizeof(float));
        return;
    }
    while (hi - lo > 1) {                                   /* times[lo] <= t < times[hi] */
        uint32_t mid = (lo + hi) / 2;
        if (times[mid] <= t)
            lo = mid;
        else
            hi = mid;
    }
    f = times[hi] > times[lo] ? (t - times[lo]) / (times[hi] - times[lo]) : 0.0f;
    if (ch->interpolation == PVKL_INTERPOLATION_STEP || f == 0.0f)
        memcpy(out, values + lo * n, n * sizeof(float));
    else
        blend(out, values + lo * n, values + hi * n, f, n);
}

/* Every channel names a node of the model; who names the caller in the message. */
static int check_clip_nodes(const PvklModel *model, const PvklLoadedClip *clip, const char *who)
{
    uint32_t i;

    for (i = 0; i < clip->channelCount; i++)
        if (clip->channels[i].node >= model->nodeCount) {
            pvk_error("%s: channel %u names node %u, the model has %u nodes\n", who, (unsigned)i,
                      (unsigned)clip->channels[i].node, (unsigned)model->nodeCount);
            return 0;
        }
    return 1;
}

/* Each node's translation, rotation and scale at time, 0 to the clip's duration. */
static void sample_nodes(const PvklModel *model, const PvklLoadedClip *clip, float time, PvklNodePose *nodes)
{
    uint32_t i;

    for (i = 0; i < model->nodeCount; i++) {
        memcpy(nodes[i].translation, model->nodes[i].translation, sizeof(nodes[i].translation));
        memcpy(nodes[i].rotation, model->nodes[i].rotation, sizeof(nodes[i].rotation));
        memcpy(nodes[i].scale, model->nodes[i].scale, sizeof(nodes[i].scale));
    }
    for (i = 0; i < clip->channelCount; i++) {
        const PvklChannel *ch = &clip->channels[i];
        PvklNodePose *p = &nodes[ch->node];

        sample_channel(clip, ch, time,
                       ch->path == PVKL_CHANNEL_PATH_TRANSLATION ? p->translation :
                       ch->path == PVKL_CHANNEL_PATH_ROTATION    ? p->rotation : p->scale);
    }
}

/* Each node's world matrix: the node's own matrix, then the parent's, parents first. */
static void world_matrices(const PvklModel *model, const PvklNodePose *nodes, float (*worldMatrices)[16])
{
    MATRIX local;
    uint32_t i;

    for (i = 0; i < model->nodeCount; i++) {
        const PvklNodePose *p = &nodes[i];
        float x = p->rotation[0], y = p->rotation[1], z = p->rotation[2], w = p->rotation[3];
        uint32_t parent = model->nodes[i].parent;
        float *m = parent == PVKL_NONE ? worldMatrices[i] : local;

        /* Scale, then rotation, then translation: element [column * 4 + row]. */
        m[0]  = (1.0f - 2.0f * (y * y + z * z)) * p->scale[0];
        m[1]  = 2.0f * (x * y + z * w) * p->scale[0];
        m[2]  = 2.0f * (x * z - y * w) * p->scale[0];
        m[3]  = 0.0f;
        m[4]  = 2.0f * (x * y - z * w) * p->scale[1];
        m[5]  = (1.0f - 2.0f * (x * x + z * z)) * p->scale[1];
        m[6]  = 2.0f * (y * z + x * w) * p->scale[1];
        m[7]  = 0.0f;
        m[8]  = 2.0f * (x * z + y * w) * p->scale[2];
        m[9]  = 2.0f * (y * z - x * w) * p->scale[2];
        m[10] = (1.0f - 2.0f * (x * x + y * y)) * p->scale[2];
        m[11] = 0.0f;
        m[12] = p->translation[0];
        m[13] = p->translation[1];
        m[14] = p->translation[2];
        m[15] = 1.0f;
        if (parent != PVKL_NONE)
            matrix_multiply(worldMatrices[i], local, worldMatrices[parent]);  /* own matrix, then the parent's */
    }
}

void pvklSampleAnimation(const PvklModel *model, const PvklLoadedClip *clip, float time, PvklNodePose *nodes,
                         float (*worldMatrices)[16])
{
    if (!model || !model->nodes || !clip || !clip->channels || !nodes || !worldMatrices) {
        pvk_error("pvklSampleAnimation: model, nodes and worldMatrices must not be NULL and clip must be loaded by pvklLoadClip\n");
        return;
    }
    if (!check_clip_nodes(model, clip, "pvklSampleAnimation"))
        return;
    if (!is_finite(time) || time < 0.0f)
        time = 0.0f;
    if (time > clip->duration)
        time = clip->duration;
    sample_nodes(model, clip, time, nodes);
    world_matrices(model, nodes, worldMatrices);
}

void pvklPlayerUpdate(const PvklModel *model, PvklAnimationPlayer *player, float elapsed, PvklNodePose *nodes,
                      float (*worldMatrices)[16])
{
    PvklPlayerState state;
    PvklNodePose *target;
    float duration, time, step, fade, advance, f;
    uint32_t i;

    if (!model || !model->nodes || !player || !player->clip || !player->clip->channels || !nodes || !worldMatrices) {
        pvk_error("pvklPlayerUpdate: model, player, nodes and worldMatrices must not be NULL and the player's clip must be loaded by pvklLoadClip\n");
        return;
    }
    if ((uint32_t)player->state > PVKL_PLAYER_STATE_PAUSED) {
        pvk_error("pvklPlayerUpdate: state %u is not a PvklPlayerState\n", (unsigned)player->state);
        return;
    }
    if (!check_clip_nodes(model, player->clip, "pvklPlayerUpdate"))
        return;
    state    = player->state;
    duration = player->clip->duration;
    time     = is_finite(player->time) ? player->time : 0.0f;
    fade     = is_finite(player->fadeRemaining) && player->fadeRemaining > 0.0f ? player->fadeRemaining : 0.0f;
    advance  = state == PVKL_PLAYER_STATE_PLAYING && is_finite(elapsed) && elapsed > 0.0f ? elapsed : 0.0f;
    if (state == PVKL_PLAYER_STATE_STOPPED) {
        time = 0.0f;
        fade = 0.0f;
    } else if (state == PVKL_PLAYER_STATE_PLAYING && is_finite(elapsed) && is_finite(player->speed)) {
        step = elapsed * player->speed;
        if (is_finite(step) && is_finite(time + step))
            time += step;
    }
    if (!(duration > 0.0f))
        time = 0.0f;
    else if (time < 0.0f || time > duration) {
        if (player->loop) {
            time = fmodf(time, duration);                   /* whole durations off, either way */
            if (time < 0.0f)
                time += duration;
        } else {
            time = time < 0.0f ? 0.0f : duration;           /* held at the end it passed */
            if (state == PVKL_PLAYER_STATE_PLAYING)
                state = PVKL_PLAYER_STATE_PAUSED;
        }
    }
    player->time  = time;
    player->state = state;
    if (fade == 0.0f) {
        player->fadeRemaining = 0.0f;
        sample_nodes(model, player->clip, time, nodes);
        world_matrices(model, nodes, worldMatrices);
        return;
    }
    /* The clip's pose goes in the world matrices' memory, 64 bytes a node; nodes keeps the last pose drawn. */
    target = (PvklNodePose *)worldMatrices;
    sample_nodes(model, player->clip, time, target);
    f = fade - advance <= fade * 1e-4f ? 1.0f : advance / fade;  /* f of the way now leaves fade - advance; rounding ends it */
    for (i = 0; f > 0.0f && i < model->nodeCount; i++) {   /* no time passed: the last pose as it was */
        blend(nodes[i].translation, nodes[i].translation, target[i].translation, f, 3);
        blend(nodes[i].rotation, nodes[i].rotation, target[i].rotation, f, 4);
        blend(nodes[i].scale, nodes[i].scale, target[i].scale, f, 3);
    }
    player->fadeRemaining = f == 1.0f ? 0.0f : fade - advance;
    world_matrices(model, nodes, worldMatrices);
}

void pvklPlayerCrossfade(PvklAnimationPlayer *player, const PvklLoadedClip *clip, float time, float duration)
{
    if (!player || !clip || !clip->channels) {
        pvk_error("pvklPlayerCrossfade: player must not be NULL and clip must be loaded by pvklLoadClip\n");
        return;
    }
    player->clip          = clip;
    player->time          = time;
    player->fadeRemaining = is_finite(duration) && duration > 0.0f ? duration : 0.0f;
}

void pvklBlendPoses(const PvklModel *model, const PvklNodePose *a, const PvklNodePose *b, float weight, PvklNodePose *nodes,
                    float (*worldMatrices)[16])
{
    uint32_t i;

    if (!model || !model->nodes || !a || !b || !nodes || !worldMatrices) {
        pvk_error("pvklBlendPoses: model, a, b, nodes and worldMatrices must not be NULL\n");
        return;
    }
    if (!is_finite(weight) || weight < 0.0f)
        weight = 0.0f;
    if (weight > 1.0f)
        weight = 1.0f;
    if (weight == 0.0f || weight == 1.0f) {                 /* an end: the pose as it is, no renormalizing */
        const PvklNodePose *end = weight == 0.0f ? a : b;
        if (nodes != end)
            memmove(nodes, end, model->nodeCount * sizeof(PvklNodePose));
    } else
        for (i = 0; i < model->nodeCount; i++) {
            blend(nodes[i].translation, a[i].translation, b[i].translation, weight, 3);
            blend(nodes[i].rotation, a[i].rotation, b[i].rotation, weight, 4);
            blend(nodes[i].scale, a[i].scale, b[i].scale, weight, 3);
        }
    world_matrices(model, nodes, worldMatrices);
}

/* A share brought to 0 to 1; a NaN or an infinity is 0, as the EE FPU compares their bits as numbers. */
static float share(float f)
{
    return !is_finite(f) || f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

void pvklApplyLayers(const PvklModel *model, const PvklNodePose *base, const PvklAnimationLayer *layers, uint32_t layerCount,
                     PvklNodePose *nodes, float (*worldMatrices)[16])
{
    uint32_t l, i;

    if (!model || !model->nodes || !base || (layerCount && !layers) || !nodes || !worldMatrices) {
        pvk_error("pvklApplyLayers: model, base, nodes and worldMatrices must not be NULL, nor layers with a layerCount above 0\n");
        return;
    }
    for (l = 0; l < layerCount; l++) {
        if (!layers[l].pose || !layers[l].mask) {
            pvk_error("pvklApplyLayers: layer %u has a NULL pose or mask\n", (unsigned)l);
            return;
        }
        if (layers[l].pose == nodes) {
            pvk_error("pvklApplyLayers: nodes is the pose of layer %u\n", (unsigned)l);
            return;
        }
    }
    if (nodes != base)
        memmove(nodes, base, model->nodeCount * sizeof(PvklNodePose));
    for (l = 0; l < layerCount; l++) {
        float weight = share(layers[l].weight);

        for (i = 0; weight > 0.0f && i < model->nodeCount; i++) {
            float f = share(layers[l].mask[i]) * weight;

            if (f == 1.0f)                                  /* the layer's node as it is, no renormalizing */
                nodes[i] = layers[l].pose[i];
            else if (f > 0.0f) {
                blend(nodes[i].translation, nodes[i].translation, layers[l].pose[i].translation, f, 3);
                blend(nodes[i].rotation, nodes[i].rotation, layers[l].pose[i].rotation, f, 4);
                blend(nodes[i].scale, nodes[i].scale, layers[l].pose[i].scale, f, 3);
            }
        }
    }
    world_matrices(model, nodes, worldMatrices);
}

PvkResult pvklSetLayerMask(const PvklModel *model, const char *nodeName, float weight, float *mask)
{
    uint32_t top, i, n;

    if (!model || !model->nodes || !nodeName || !mask) {
        pvk_error("pvklSetLayerMask: model, nodeName and mask must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    for (top = 0; nodeName[0] && top < model->nodeCount; top++)
        if (!strcmp(model->nodes[top].name, nodeName))
            break;
    if (!nodeName[0] || top == model->nodeCount) {
        pvk_error("pvklSetLayerMask: the model has no node named \"%s\"\n", nodeName);
        return PVK_ERROR_VALIDATION_FAILED;
    }
    weight = share(weight);
    mask[top] = weight;
    /* A parent comes before its children, so the nodes under top follow top. */
    for (i = top + 1; i < model->nodeCount; i++) {
        for (n = model->nodes[i].parent; n != PVKL_NONE && n > top; n = model->nodes[n].parent)
            ;
        if (n == top)
            mask[i] = weight;
    }
    return PVK_SUCCESS;
}

void pvklWriteSkinMatrices(const PvklModel *model, const PvklMesh *mesh, const float (*worldMatrices)[16], void *data)
{
    const PvklSkin *skin;
    const uint32_t *list, *nodes;
    MATRIX inverseBind, joint;
    uint32_t p;

    if (!model || !model->meshes || !mesh || !worldMatrices || !data) {
        pvk_error("pvklWriteSkinMatrices: model, mesh, worldMatrices and data must not be NULL\n");
        return;
    }
    if (mesh < model->meshes || mesh >= model->meshes + model->meshCount) {
        pvk_error("pvklWriteSkinMatrices: mesh is not one of model's meshes\n");
        return;
    }
    if (mesh->skin == PVKL_NONE || !mesh->jointCount)
        return;
    skin  = &model->skins[mesh->skin];
    list  = (const uint32_t *)((const uint8_t *)model->file + mesh->jointsOffset);
    nodes = (const uint32_t *)((const uint8_t *)model->file + skin->jointsOffset);
    for (p = 0; p < mesh->jointCount; p++) {
        uint32_t j = list[p];

        memcpy(inverseBind, (const uint8_t *)model->file + skin->inverseBindOffset + j * 64, 64);
        matrix_multiply(joint, inverseBind, (float *)worldMatrices[nodes[j]]);  /* inverse bind, then the joint's world */
        memcpy((uint8_t *)data + p * 64, joint, 64);
    }
}

uint32_t pvklFindMaterial(const PvklModel *model, const char *name)
{
    uint32_t i;

    if (!model || !name)
        return PVKL_NONE;
    for (i = 0; i < model->materialCount; i++)
        if (!strncmp(model->materials[i].name, name, PVKL_MAX_NAME - 1))
            return i;
    return PVKL_NONE;
}

PvkResult pvklUploadModelTextures(PvklModel *model, PvkCommandBuffer cmd)
{
    const PvkImageSubresourceRange whole = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1 };
    uint32_t i, k;

    if (!model || !cmd) {
        pvk_error("pvklUploadModelTextures: model and cmd must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    for (i = 0; i < model->textureCount; i++)
        if (!model->textures[i].staging) {
            pvk_error("pvklUploadModelTextures: the model's staging buffers are freed\n");
            return PVK_ERROR_VALIDATION_FAILED;
        }
    for (i = 0; i < model->textureCount; i++) {
        const PvklTexture *t = &model->textures[i];
        uint32_t images = t->colorTable ? 2 : 1;
        PvkImageMemoryBarrier barriers[2];
        PvkBufferImageCopy copy = {
            .imageSubresource = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = 0, .layerCount = 1 },
            .imageExtent      = { t->width, t->height, 1 },
        };

        for (k = 0; k < images; k++) {
            memset(&barriers[k], 0, sizeof(barriers[k]));
            barriers[k].dstAccessMask       = PVK_ACCESS_TRANSFER_WRITE_BIT;
            barriers[k].oldLayout           = PVK_IMAGE_LAYOUT_UNDEFINED;
            barriers[k].newLayout           = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barriers[k].srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED;
            barriers[k].dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED;
            barriers[k].image               = k ? t->colorTable : t->image;
            barriers[k].subresourceRange    = whole;
        }
        pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, PVK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL,
                              images, barriers);
        pvkCmdCopyBufferToImage(cmd, t->staging, t->image, PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        if (t->colorTable) {
            copy.imageExtent.width  = t->colorTableEntries;
            copy.imageExtent.height = 1;
            pvkCmdCopyBufferToImage(cmd, t->colorTableStaging, t->colorTable, PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        }
        for (k = 0; k < images; k++) {
            barriers[k].srcAccessMask = PVK_ACCESS_TRANSFER_WRITE_BIT;
            barriers[k].dstAccessMask = PVK_ACCESS_SHADER_READ_BIT;
            barriers[k].oldLayout     = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barriers[k].newLayout     = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_TRANSFER_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL,
                              images, barriers);
        for (k = 0; k < 3 && t->mirrorTables[k]; k++) {
            barriers[0].srcAccessMask = 0;
            barriers[0].dstAccessMask = PVK_ACCESS_TRANSFER_WRITE_BIT;
            barriers[0].oldLayout     = PVK_IMAGE_LAYOUT_UNDEFINED;
            barriers[0].newLayout     = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barriers[0].image         = t->mirrorTables[k];
            pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, PVK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL,
                                  1, barriers);
            pvkCmdCopyBufferToImage(cmd, t->mirrorTableStaging[k], t->mirrorTables[k], PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                                    &copy);
            barriers[0].srcAccessMask = PVK_ACCESS_TRANSFER_WRITE_BIT;
            barriers[0].dstAccessMask = PVK_ACCESS_SHADER_READ_BIT;
            barriers[0].oldLayout     = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barriers[0].newLayout     = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_TRANSFER_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0,
                                  NULL, 1, barriers);
        }
    }
    return PVK_SUCCESS;
}

void pvklFreeModelStaging(PvklModel *model)
{
    uint32_t i, k;

    if (!model)
        return;
    for (i = 0; i < model->textureCount; i++) {
        PvklTexture *t = &model->textures[i];

        pvkDestroyBuffer(model->device, t->staging);
        pvkFreeMemory(model->device, t->stagingMemory);
        pvkDestroyBuffer(model->device, t->colorTableStaging);
        pvkFreeMemory(model->device, t->colorTableStagingMemory);
        t->staging = t->colorTableStaging = NULL;
        t->stagingMemory = t->colorTableStagingMemory = NULL;
        for (k = 0; k < 3; k++) {
            pvkDestroyBuffer(model->device, t->mirrorTableStaging[k]);
            pvkFreeMemory(model->device, t->mirrorTableStagingMemory[k]);
            t->mirrorTableStaging[k]       = NULL;
            t->mirrorTableStagingMemory[k] = NULL;
        }
    }
}

void pvklFreeModel(PvklModel *model)
{
    uint32_t i, k;

    if (!model || !model->device)
        return;
    pvklFreeModelStaging(model);
    for (i = 0; i < model->textureCount; i++) {
        PvklTexture *t = &model->textures[i];

        pvkDestroyImageView(model->device, t->view);
        pvkDestroyImage(model->device, t->image);
        pvkFreeMemory(model->device, t->memory);
        pvkDestroyImage(model->device, t->colorTable);
        pvkFreeMemory(model->device, t->colorTableMemory);
        for (k = 0; k < 3; k++) {
            pvkDestroyImage(model->device, t->mirrorTables[k]);
            pvkFreeMemory(model->device, t->mirrorTableMemory[k]);
        }
    }
    free(model->textures);
    pvkDestroyBuffer(model->device, model->vertexBuffer);
    pvkFreeMemory(model->device, model->vertexMemory);
    pvkDestroyBuffer(model->device, model->indexBuffer);
    pvkFreeMemory(model->device, model->indexMemory);
    free((void *)model->file);
    memset(model, 0, sizeof(*model));
}

PvkResult pvklCreateMaterialSet(const PvklModel *model, uint32_t material, const PvklMaterialSetCreateInfo *info,
                                PvklMaterialSet *set)
{
    PvkDescriptorSetAllocateInfo allocInfo = { 0 };
    PvkDescriptorImageInfo imageInfos[PVKL_MATERIAL_TEXTURE_COUNT], environmentInfo = { 0 };
    int mirrors;
    uint32_t mirrorSlot, mirrorTexture;
    PvkDescriptorBufferInfo bufferInfo = { 0 };
    PvkWriteDescriptorSet writes[PVKL_MATERIAL_TEXTURE_COUNT + 3];
    PvkBufferCreateInfo bufferCreate = { .size = sizeof(PvklMaterialFactors) };
    PvkMemoryAllocateInfo memoryInfo = { 0 };
    PvkMemoryRequirements req;
    PvklMaterialFactors *factors;
    const PvklMaterial *m;
    uint32_t textures[PVKL_MATERIAL_TEXTURE_COUNT], i, n, count;
    void *mapped;
    PvkResult res;

    if (set)
        memset(set, 0, sizeof(*set));
    if (!model || !model->device || !info || !set || !info->descriptorPool || !info->setLayout || !info->sampler) {
        pvk_error("pvklCreateMaterialSet: model, info, set, descriptorPool, setLayout and sampler must not be NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if (info->environment && (!(info->distance > 0.0f) || !info->environmentLevels)) {
        pvk_error("pvklCreateMaterialSet: with an environment, distance must be above 0 and environmentLevels at least 1\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    if (material >= model->materialCount) {
        pvk_error("pvklCreateMaterialSet: material %u of %u\n", (unsigned)material, (unsigned)model->materialCount);
        return PVK_ERROR_VALIDATION_FAILED;
    }
    m = &model->materials[material];
    textures[PVKL_MATERIAL_TEXTURE_BASE_COLOR]         = m->baseColorTexture;
    textures[PVKL_MATERIAL_TEXTURE_METALLIC_ROUGHNESS] = m->metallicRoughnessTexture;
    textures[PVKL_MATERIAL_TEXTURE_NORMAL]             = m->normalTexture;
    textures[PVKL_MATERIAL_TEXTURE_OCCLUSION]          = m->occlusionTexture;
    textures[PVKL_MATERIAL_TEXTURE_EMISSIVE]           = m->emissiveTexture;

    allocInfo.descriptorPool     = info->descriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.setLayouts         = &info->setLayout;
    /* The texture whose mirror color tables sets 1 to 3 hold. */
    mirrors = info->environment != NULL;
    mirrorSlot = m->alphaMode == PVKL_ALPHA_MODE_OPAQUE ? PVKL_MATERIAL_TEXTURE_BASE_COLOR : PVKL_MATERIAL_TEXTURE_OCCLUSION;
    mirrorTexture = m->alphaMode == PVKL_ALPHA_MODE_OPAQUE ? m->baseColorTexture : m->occlusionTexture;
    if (mirrors && (mirrorTexture == PVKL_NONE || !model->textures[mirrorTexture].mirrorTables[2])) {
        pvk_error("pvklCreateMaterialSet: to mirror an environment, material %u needs a %s texture with a "
                  "PVK_FORMAT_CT32 color table\n", (unsigned)material,
                  m->alphaMode == PVKL_ALPHA_MODE_OPAQUE ? "base color" : "metal color");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    set->setCount = mirrors ? PVKL_MATERIAL_SET_COUNT : 1;
    for (n = 0; n < set->setCount; n++)
        if ((res = pvkAllocateDescriptorSets(model->device, &allocInfo, &set->sets[n])) != PVK_SUCCESS)
            goto fail;
    if (mirrors) {
        /* The GS adds mipLodBias to log2(w), and w is near the distance: the roughness is left to pick the level.
         * The sphere map's rim is one direction, so its edge must not wrap. */
        PvkSamplerCreateInfo samplerInfo = {
            .magFilter = PVK_FILTER_LINEAR, .minFilter = PVK_FILTER_LINEAR, .mipmapMode = PVK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .mipLodBias = info->roughness * (float)(info->environmentLevels - 1) - log2f(info->distance),
            .maxLod = PVK_LOD_CLAMP_NONE,
        };

        if ((res = pvkCreateSampler(model->device, &samplerInfo, &set->environmentSampler)) != PVK_SUCCESS)
            goto fail;
    }
    if ((res = pvkCreateBuffer(model->device, &bufferCreate, &set->factors)) != PVK_SUCCESS)
        goto fail;
    pvkGetBufferMemoryRequirements(model->device, set->factors, &req);
    memoryInfo.allocationSize = req.size;
    if ((res = pvklFindMemoryType(info->physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                  &memoryInfo.memoryTypeIndex)) != PVK_SUCCESS ||
        (res = pvkAllocateMemory(model->device, &memoryInfo, &set->factorsMemory)) != PVK_SUCCESS ||
        (res = pvkBindBufferMemory(model->device, set->factors, set->factorsMemory, 0)) != PVK_SUCCESS ||
        (res = pvkMapMemory(model->device, set->factorsMemory, 0, sizeof(PvklMaterialFactors), &mapped)) != PVK_SUCCESS)
        goto fail;
    factors = mapped;
    memcpy(factors->baseColorFactor, m->baseColorFactor, sizeof(factors->baseColorFactor));
    memcpy(factors->emissiveFactor, m->emissiveFactor, sizeof(factors->emissiveFactor));
    factors->metallicFactor    = m->metallicFactor;
    factors->roughnessFactor   = m->roughnessFactor;
    factors->normalScale       = m->normalScale;
    factors->occlusionStrength = m->occlusionStrength;
    factors->alphaCutoff       = m->alphaCutoff;
    pvkUnmapMemory(model->device, set->factorsMemory);

    bufferInfo.buffer = set->factors;
    bufferInfo.range  = PVK_WHOLE_SIZE;
    for (n = 0; n < set->setCount; n++) {
        memset(writes, 0, sizeof(writes));
        memset(imageInfos, 0, sizeof(imageInfos));
        count = 0;
        /* A texture the material lacks leaves its binding unwritten. */
        for (i = 0; i < PVKL_MATERIAL_TEXTURE_COUNT; i++) {
            if (textures[i] == PVKL_NONE)
                continue;
            imageInfos[i].sampler    = info->sampler;
            imageInfos[i].imageView  = model->textures[textures[i]].view;
            imageInfos[i].colorTable = model->textures[textures[i]].colorTable;
            /* Sets 1 to 3: the mirrored texture with the mirror color table of red, green or blue. */
            if (n && i == mirrorSlot)
                imageInfos[i].colorTable = model->textures[textures[i]].mirrorTables[n - 1];
            writes[count].dstSet         = set->sets[n];
            writes[count].dstBinding     = i;
            writes[count].descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[count].imageInfo      = &imageInfos[i];
            count++;
        }
        writes[count].dstSet         = set->sets[n];
        writes[count].dstBinding     = PVKL_MATERIAL_BINDING_FACTORS;
        writes[count].descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[count].bufferInfo     = &bufferInfo;
        count++;
        if (info->frame.buffer) {
            writes[count].dstSet         = set->sets[n];
            writes[count].dstBinding     = PVKL_MATERIAL_BINDING_FRAME;
            writes[count].descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[count].bufferInfo     = &info->frame;
            count++;
        }
        if (mirrors && n == 0) {
            environmentInfo.sampler    = set->environmentSampler;
            environmentInfo.imageView  = info->environment;
            writes[count].dstSet         = set->sets[n];
            writes[count].dstBinding     = PVKL_MATERIAL_BINDING_ENVIRONMENT;
            writes[count].descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[count].imageInfo      = &environmentInfo;
            count++;
        }
        pvkUpdateDescriptorSets(model->device, count, writes);
    }
    return PVK_SUCCESS;

fail:
    pvk_error("pvklCreateMaterialSet: failed (%d)\n", (int)res);
    pvklDestroyMaterialSet(model->device, set);
    return res;
}

void pvklDestroyMaterialSet(PvkDevice device, PvklMaterialSet *set)
{
    if (!set)
        return;
    if (set->factors)
        pvkDestroyBuffer(device, set->factors);
    if (set->factorsMemory)
        pvkFreeMemory(device, set->factorsMemory);
    if (set->environmentSampler)
        pvkDestroySampler(device, set->environmentSampler);
    memset(set, 0, sizeof(*set));
}

/* A draw of a material. channel 0 writes red, green and blue; 1 to 3 write that one channel; 4 writes alpha.
 * first: compare LESS and write depth. set: index into PvklMaterialSet::sets. */
typedef struct MaterialDraw {
    PvklMaterialPass     pass;
    PvklMaterialFragment fragment;
    PvkBlendFactor       src, dst;
    uint8_t              first, channel, set;
} MaterialDraw;

/* The GS multiplies a color by an alpha only: the environment is drawn as is, then each color channel of the
 * pixel is multiplied by what the surface mirrors of the channel, Cd * (1 - As). */
static const MaterialDraw opaqueDraws[] = {
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ZERO, 1, 0, 0 },
    { PVKL_MATERIAL_PASS_MIRROR,      PVKL_MATERIAL_FRAGMENT_BASE_COLOR,  PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, 0, 1, 1 },
    { PVKL_MATERIAL_PASS_MIRROR,      PVKL_MATERIAL_FRAGMENT_BASE_COLOR,  PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, 0, 2, 2 },
    { PVKL_MATERIAL_PASS_MIRROR,      PVKL_MATERIAL_FRAGMENT_BASE_COLOR,  PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, 0, 3, 3 },
    { PVKL_MATERIAL_PASS_DIFFUSE,     PVKL_MATERIAL_FRAGMENT_BASE_COLOR,  PVK_BLEND_FACTOR_SRC_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
    { PVKL_MATERIAL_PASS_EMISSIVE,    PVKL_MATERIAL_FRAGMENT_EMISSIVE,    PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
};

/* MASK and BLEND: per color channel, the framebuffer's alpha becomes what the surface mirrors of the channel,
 * then the environment times that alpha is added, Cs * Ad + Cd. */
static const MaterialDraw maskDraws[] = {
    { PVKL_MATERIAL_PASS_DIFFUSE,     PVKL_MATERIAL_FRAGMENT_COMPOSITE_MASK, PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ZERO, 1, 0, 0 },
    { PVKL_MATERIAL_PASS_METAL,       PVKL_MATERIAL_FRAGMENT_METAL,       PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE, 0, 4, 1 },
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_DST_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 1, 0 },
    { PVKL_MATERIAL_PASS_METAL,       PVKL_MATERIAL_FRAGMENT_METAL,       PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE, 0, 4, 2 },
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_DST_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 2, 0 },
    { PVKL_MATERIAL_PASS_METAL,       PVKL_MATERIAL_FRAGMENT_METAL,       PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE, 0, 4, 3 },
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_DST_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 3, 0 },
    { PVKL_MATERIAL_PASS_EMISSIVE,    PVKL_MATERIAL_FRAGMENT_EMISSIVE_MASK,  PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
};
static const MaterialDraw blendDraws[] = {
    { PVKL_MATERIAL_PASS_LIT,         PVKL_MATERIAL_FRAGMENT_COMPOSITE,   PVK_BLEND_FACTOR_SRC_ALPHA, PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, 0, 0, 0 },
    { PVKL_MATERIAL_PASS_METAL,       PVKL_MATERIAL_FRAGMENT_METAL,       PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE, 0, 4, 1 },
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_DST_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 1, 0 },
    { PVKL_MATERIAL_PASS_METAL,       PVKL_MATERIAL_FRAGMENT_METAL,       PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE, 0, 4, 2 },
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_DST_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 2, 0 },
    { PVKL_MATERIAL_PASS_METAL,       PVKL_MATERIAL_FRAGMENT_METAL,       PVK_BLEND_FACTOR_ZERO, PVK_BLEND_FACTOR_ONE, 0, 4, 3 },
    { PVKL_MATERIAL_PASS_ENVIRONMENT, PVKL_MATERIAL_FRAGMENT_ENVIRONMENT, PVK_BLEND_FACTOR_DST_ALPHA, PVK_BLEND_FACTOR_ONE, 0, 3, 0 },
    { PVKL_MATERIAL_PASS_EMISSIVE,    PVKL_MATERIAL_FRAGMENT_EMISSIVE,    PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
};

/* Without an environment nothing is mirrored: the whole surface, metal too, is its color times the light
 * of PvklMaterialFrame. */
static const MaterialDraw plainOpaqueDraws[] = {
    { PVKL_MATERIAL_PASS_DIFFUSE,  PVKL_MATERIAL_FRAGMENT_BASE_COLOR, PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ZERO, 1, 0, 0 },
    { PVKL_MATERIAL_PASS_EMISSIVE, PVKL_MATERIAL_FRAGMENT_EMISSIVE,   PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
};
static const MaterialDraw plainMaskDraws[] = {
    { PVKL_MATERIAL_PASS_DIFFUSE,  PVKL_MATERIAL_FRAGMENT_COMPOSITE_MASK, PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ZERO, 1, 0, 0 },
    { PVKL_MATERIAL_PASS_DIFFUSE,  PVKL_MATERIAL_FRAGMENT_METAL_MASK,     PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
    { PVKL_MATERIAL_PASS_EMISSIVE, PVKL_MATERIAL_FRAGMENT_EMISSIVE_MASK,  PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
};
static const MaterialDraw plainBlendDraws[] = {
    { PVKL_MATERIAL_PASS_LIT,      PVKL_MATERIAL_FRAGMENT_COMPOSITE, PVK_BLEND_FACTOR_SRC_ALPHA, PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, 0, 0, 0 },
    { PVKL_MATERIAL_PASS_DIFFUSE,  PVKL_MATERIAL_FRAGMENT_METAL,     PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
    { PVKL_MATERIAL_PASS_EMISSIVE, PVKL_MATERIAL_FRAGMENT_EMISSIVE,  PVK_BLEND_FACTOR_ONE, PVK_BLEND_FACTOR_ONE, 0, 0, 0 },
};

/* The PvklAttribute locations each pass's vertex shader reads. */
static const struct {
    uint32_t locations[4];
    uint32_t count;
} passInputs[PVKL_MATERIAL_PASS_COUNT] = {
    [PVKL_MATERIAL_PASS_ENVIRONMENT] = { { PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_NORMAL_TEXTURE }, 2 },
    [PVKL_MATERIAL_PASS_MIRROR]      = { { PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_TEXCOORD, PVKL_ATTRIBUTE_MATERIAL,
                                           PVKL_ATTRIBUTE_NORMAL_TEXTURE }, 4 },
    [PVKL_MATERIAL_PASS_DIFFUSE]     = { { PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_TEXCOORD, PVKL_ATTRIBUTE_MATERIAL,
                                           PVKL_ATTRIBUTE_NORMAL_TEXTURE }, 4 },
    [PVKL_MATERIAL_PASS_EMISSIVE]    = { { PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_TEXCOORD }, 2 },
    [PVKL_MATERIAL_PASS_METAL]       = { { PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_TEXCOORD }, 2 },
    [PVKL_MATERIAL_PASS_LIT]         = { { PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_TEXCOORD, PVKL_ATTRIBUTE_MATERIAL,
                                           PVKL_ATTRIBUTE_NORMAL_TEXTURE }, 4 },
};

void pvklGetMaterialDraws(const PvklMaterial *material, PvkImageView environment, uint32_t *drawCount,
                          PvklMaterialDraw *draws)
{
    const MaterialDraw *table;
    uint32_t tableCount, i, count = 0;

    if (!material || !drawCount) {
        pvk_error("pvklGetMaterialDraws: material and drawCount must not be NULL\n");
        return;
    }
#define PICK(t) do { table = t; tableCount = sizeof(t) / sizeof(t[0]); } while (0)
    if (material->alphaMode == PVKL_ALPHA_MODE_BLEND) {
        if (environment) PICK(blendDraws); else PICK(plainBlendDraws);
    } else if (material->alphaMode == PVKL_ALPHA_MODE_MASK) {
        if (environment) PICK(maskDraws); else PICK(plainMaskDraws);
    } else {
        if (environment) PICK(opaqueDraws); else PICK(plainOpaqueDraws);
    }
#undef PICK
    for (i = 0; i < tableCount; i++) {
        const MaterialDraw *d = &table[i];
        PvklMaterialDraw *out;

        if (d->pass == PVKL_MATERIAL_PASS_EMISSIVE && material->emissiveTexture == PVKL_NONE)
            continue;
        if (draws && count < *drawCount) {
            out = &draws[count];
            memset(out, 0, sizeof(*out));
            out->pass                = d->pass;
            out->fragment            = d->fragment;
            out->blendEnable         = !(d->src == PVK_BLEND_FACTOR_ONE && d->dst == PVK_BLEND_FACTOR_ZERO);
            out->srcColorBlendFactor = d->src;
            out->dstColorBlendFactor = d->dst;
            out->colorWriteMask      = (d->channel == 1 ? PVK_COLOR_COMPONENT_R_BIT
                                        : d->channel == 2 ? PVK_COLOR_COMPONENT_G_BIT
                                        : d->channel == 3 ? PVK_COLOR_COMPONENT_B_BIT
                                        : d->channel == 4 ? PVK_COLOR_COMPONENT_A_BIT
                                        : PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT | PVK_COLOR_COMPONENT_B_BIT);
            out->depthWriteEnable    = d->first;
            out->depthCompareOp      = d->first ? PVK_COMPARE_OP_LESS : PVK_COMPARE_OP_LESS_OR_EQUAL;
            out->set                 = d->set;
            out->locationCount       = passInputs[d->pass].count;
            memcpy(out->locations, passInputs[d->pass].locations, sizeof(out->locations));
        }
        if (!draws || count < *drawCount)
            count++;
    }
    *drawCount = count;
}

void pvklGetEnvironmentIrradiance(const void *texels, uint32_t size, float *irradiance)
{
    const uint8_t *t = texels;
    float sum[4][3] = { { 0.0f } }, total = 0.0f;
    uint32_t x, y;
    int k, c;

    if (!texels || !size || !irradiance) {
        pvk_error("pvklGetEnvironmentIrradiance: texels and irradiance must not be NULL and size not 0\n");
        return;
    }
    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++) {
            float s = ((float)x + 0.5f) / (float)size * 2.0f - 1.0f, u = 1.0f - ((float)y + 0.5f) / (float)size * 2.0f;
            float r2 = s * s + u * u, nz, d[4];

            if (r2 >= 1.0f)
                continue;
            /* The direction the texel mirrors; nz is the solid angle the texel covers. */
            nz = sqrtf(1.0f - r2);
            d[0] = 2.0f * s * nz; d[1] = 2.0f * u * nz; d[2] = 2.0f * nz * nz - 1.0f; d[3] = 1.0f;
            for (k = 0; k < 4; k++)
                for (c = 0; c < 3; c++)
                    sum[k][c] += (float)t[(y * size + x) * 4 + c] / 255.0f * d[k] * nz;
            total += nz;
        }
    /* The mean of the colors plus twice their mean along each axis. */
    memset(irradiance, 0, 16 * sizeof(float));
    for (k = 0; k < 4; k++)
        for (c = 0; c < 3; c++)
            irradiance[k * 4 + c] = sum[k][c] / total * (k < 3 ? 2.0f : 1.0f);
}

/* ---------------------------------------------------------------- material shaders */

#include "material/build/pbr_environment_vert.c"
#include "material/build/pbr_mirror_vert.c"
#include "material/build/pbr_diffuse_vert.c"
#include "material/build/pbr_emissive_vert.c"
#include "material/build/pbr_lit_vert.c"
#include "material/build/pbr_metal_vert.c"
#include "material/build/skin_vert.c"
#include "material/build/pbr_base_color_frag.c"
#include "material/build/pbr_emissive_frag.c"
#include "material/build/pbr_environment_frag.c"
#include "material/build/pbr_composite_frag.c"
#include "material/build/pbr_composite_mask_frag.c"
#include "material/build/pbr_emissive_mask_frag.c"
#include "material/build/pbr_metal_frag.c"
#include "material/build/pbr_metal_mask_frag.c"

PvkResult pvklCreateMaterialShaders(PvkDevice device, PvkShaderModule *vertex, PvkShaderModule *fragment)
{
    const struct { const unsigned char *code; unsigned int size; } programs[PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_COUNT] = {
        [PVKL_MATERIAL_PASS_ENVIRONMENT] = { pvkl_material_pbr_environment_vert, size_pvkl_material_pbr_environment_vert },
        [PVKL_MATERIAL_PASS_MIRROR]    = { pvkl_material_pbr_mirror_vert, size_pvkl_material_pbr_mirror_vert },
        [PVKL_MATERIAL_PASS_DIFFUSE]   = { pvkl_material_pbr_diffuse_vert, size_pvkl_material_pbr_diffuse_vert },
        [PVKL_MATERIAL_PASS_EMISSIVE]  = { pvkl_material_pbr_emissive_vert, size_pvkl_material_pbr_emissive_vert },
        [PVKL_MATERIAL_PASS_LIT]       = { pvkl_material_pbr_lit_vert, size_pvkl_material_pbr_lit_vert },
        [PVKL_MATERIAL_PASS_METAL]     = { pvkl_material_pbr_metal_vert, size_pvkl_material_pbr_metal_vert },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_BASE_COLOR] =
            { pvkl_material_pbr_base_color_frag, size_pvkl_material_pbr_base_color_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_EMISSIVE] =
            { pvkl_material_pbr_emissive_frag, size_pvkl_material_pbr_emissive_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_ENVIRONMENT] =
            { pvkl_material_pbr_environment_frag, size_pvkl_material_pbr_environment_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_COMPOSITE] =
            { pvkl_material_pbr_composite_frag, size_pvkl_material_pbr_composite_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_COMPOSITE_MASK] =
            { pvkl_material_pbr_composite_mask_frag, size_pvkl_material_pbr_composite_mask_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_EMISSIVE_MASK] =
            { pvkl_material_pbr_emissive_mask_frag, size_pvkl_material_pbr_emissive_mask_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_METAL] =
            { pvkl_material_pbr_metal_frag, size_pvkl_material_pbr_metal_frag },
        [PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_METAL_MASK] =
            { pvkl_material_pbr_metal_mask_frag, size_pvkl_material_pbr_metal_mask_frag },
    };
    uint32_t i;

    if (!device || !vertex || !fragment) {
        pvk_error("pvklCreateMaterialShaders: device, vertex or fragment is NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    memset(vertex, 0, PVKL_MATERIAL_PASS_COUNT * sizeof(*vertex));
    memset(fragment, 0, PVKL_MATERIAL_FRAGMENT_COUNT * sizeof(*fragment));
    for (i = 0; i < PVKL_MATERIAL_PASS_COUNT + PVKL_MATERIAL_FRAGMENT_COUNT; i++) {
        PvkShaderModuleCreateInfo info = {
            .sType = PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = programs[i].size,
            .pCode = (const uint32_t *)programs[i].code,
        };
        PvkShaderModule *module = i < PVKL_MATERIAL_PASS_COUNT ? &vertex[i] : &fragment[i - PVKL_MATERIAL_PASS_COUNT];
        PvkResult res = pvkCreateShaderModule(device, &info, module);

        if (res != PVK_SUCCESS) {
            pvklDestroyMaterialShaders(device, vertex, fragment);
            return res;
        }
    }
    return PVK_SUCCESS;
}

void pvklDestroyMaterialShaders(PvkDevice device, PvkShaderModule *vertex, PvkShaderModule *fragment)
{
    uint32_t i;

    if (!device || !vertex || !fragment)
        return;
    for (i = 0; i < PVKL_MATERIAL_PASS_COUNT; i++) {
        if (vertex[i])
            pvkDestroyShaderModule(device, vertex[i]);
        vertex[i] = NULL;
    }
    for (i = 0; i < PVKL_MATERIAL_FRAGMENT_COUNT; i++) {
        if (fragment[i])
            pvkDestroyShaderModule(device, fragment[i]);
        fragment[i] = NULL;
    }
}

PvkResult pvklCreateSkinShaders(PvkDevice device, PvkShaderModule *vertex, PvkShaderModule *fragment)
{
    PvkShaderModuleCreateInfo info = {
        .sType = PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size_pvkl_material_skin_vert,
        .pCode = (const uint32_t *)pvkl_material_skin_vert,
    };
    PvkResult res;

    if (!device || !vertex || !fragment) {
        pvk_error("pvklCreateSkinShaders: device, vertex or fragment is NULL\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    *vertex = NULL;
    *fragment = NULL;
    res = pvkCreateShaderModule(device, &info, vertex);
    if (res != PVK_SUCCESS)
        return res;
    /* The material's base color fragment program: the texture at binding 0 times the vertex color. */
    info.codeSize = size_pvkl_material_pbr_base_color_frag;
    info.pCode = (const uint32_t *)pvkl_material_pbr_base_color_frag;
    res = pvkCreateShaderModule(device, &info, fragment);
    if (res != PVK_SUCCESS) {
        pvkDestroyShaderModule(device, *vertex);
        *vertex = NULL;
    }
    return res;
}

void pvklPerspective(float *matrix, float fovY, float aspect, float zNear, float zFar)
{
    float f;

    if (!matrix) {
        pvk_error("pvklPerspective: matrix must not be NULL\n");
        return;
    }
    f = 1.0f / tanf(fovY * 0.5f);
    memset(matrix, 0, 16 * sizeof(float));
    matrix[0]  = f / aspect;
    matrix[5]  = -f;                                /* y down */
    matrix[10] = zFar / (zNear - zFar);             /* depth 0 at zNear, 1 at zFar */
    matrix[11] = -1.0f;                             /* w = -z */
    matrix[14] = zNear * zFar / (zNear - zFar);
}

void pvklLookAt(float *matrix, const float *eye, const float *target, const float *up)
{
    float f[3], s[3], u[3], len;

    if (!matrix || !eye || !target || !up) {
        pvk_error("pvklLookAt: matrix, eye, target and up must not be NULL\n");
        return;
    }
    f[0] = target[0] - eye[0];
    f[1] = target[1] - eye[1];
    f[2] = target[2] - eye[2];
    len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len == 0.0f) {
        pvk_error("pvklLookAt: eye and target are the same point\n");
        return;
    }
    f[0] /= len; f[1] /= len; f[2] /= len;
    s[0] = f[1] * up[2] - f[2] * up[1];                  /* right = forward x up */
    s[1] = f[2] * up[0] - f[0] * up[2];
    s[2] = f[0] * up[1] - f[1] * up[0];
    len = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    if (len == 0.0f) {
        pvk_error("pvklLookAt: up is zero or points along target - eye\n");
        return;
    }
    s[0] /= len; s[1] /= len; s[2] /= len;
    u[0] = s[1] * f[2] - s[2] * f[1];                    /* camera up = right x forward */
    u[1] = s[2] * f[0] - s[0] * f[2];
    u[2] = s[0] * f[1] - s[1] * f[0];
    for (int i = 0; i < 3; i++) {
        matrix[i * 4 + 0] = s[i];
        matrix[i * 4 + 1] = u[i];
        matrix[i * 4 + 2] = -f[i];                       /* the camera looks down -z */
        matrix[i * 4 + 3] = 0.0f;
    }
    matrix[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
    matrix[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    matrix[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
    matrix[15] = 1.0f;
}
