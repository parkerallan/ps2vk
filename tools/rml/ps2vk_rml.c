/* ps2vk retained mode GUI library: widget tree, draw list and its recording. */
#include <libpad.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ps2vk.h"

#include "build/ps2vk_rml_solid_vert.c"
#include "build/ps2vk_rml_solid_frag.c"
#include "build/ps2vk_rml_image_vert.c"
#include "build/ps2vk_rml_image_frag.c"

#define ROOT 0

#define STICK_DEADZONE    0.55f
#define NAV_INITIAL_DELAY 0.36f
#define NAV_REPEAT_DELAY  0.11f

enum { NAV_NONE = -1, NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT };

typedef struct Widget {
    uint32_t generation;
    int32_t  alive;
    int32_t  kind;
    int32_t  parent, firstChild, lastChild, nextSibling;
    int32_t  anchor;
    int32_t  visible;
    float    x, y, w, h;
    float    color[4];
    int32_t  texture;        /* index into the context's textures, or -1 */
    float    slice;          /* 9-slice border in pixels and texels; 0 for none */
    int32_t  textOffset;     /* the string's place in the context's text pool, or -1 */
    uint32_t textCapacity;   /* bytes the string owns there, its terminator included */
    int32_t  font;           /* index into the context's fonts, or -1 */
    float    fontSize;
    int32_t  alignH, alignV;
    int32_t  wrap;
    int32_t  enabled, focusable;
    float    focusColor[4], textColor[4], focusTextColor[4];
    float    x0, y0, x1, y1; /* solved, framebuffer pixels */
} Widget;

/* Binding 0: clip-space position, then RGBA; 2 per quad. */
typedef struct Vertex {
    float pos[4];
    float color[4];
} Vertex;

/* Binding 1, after binding 0's vertices in the buffer: texture coordinates in texels; 2 per quad. */
typedef struct VertexUV {
    float uv[4];
} VertexUV;

enum { TEXTURE_PENDING, TEXTURE_RECORDED, TEXTURE_UPLOADED };

/* One loaded PNG: the GS image, its color table, and the EE RAM the upload reads. */
typedef struct Texture {
    char             path[PVKG_MAX_PATH];
    PvkFormat        format, colorTableFormat;
    uint32_t         width, height, colorTableEntries;
    int32_t          state;
    PvkImage         image, colorTable;
    PvkDeviceMemory  memory, tableMemory;
    PvkImageView     view;
    PvkBuffer        staging, tableStaging;
    PvkDeviceMemory  stagingMemory, tableStagingMemory;
    PvkDescriptorSet set;
} Texture;

#define FONT_MAGIC    0x464B5650u /* "PVKF" */
#define FONT_VERSION  1u
#define FONT_FALLBACK 0x3Fu

/* The records of a .pvf file, as tools/fontc writes them. */
typedef struct FontGlyph {
    uint32_t codepoint;
    float    advance, bearingX, bearingY, width, height;
    float    u0, v0, u1, v1; /* texels */
} FontGlyph;

typedef struct FontKerning {
    uint32_t left, right;
    float    advance;
} FontKerning;

typedef struct FontSize {
    float              pixelSize, ascent, descent, lineHeight;
    uint32_t           glyphCount, kerningCount;
    const FontGlyph   *glyphs;
    const FontKerning *kerning;
} FontSize;

/* One loaded .pvf file: its metrics in EE RAM and its T4 atlas. */
typedef struct Font {
    char     path[PVKG_MAX_PATH];
    void    *metrics; /* the file up to the atlas; the sizes point into it */
    uint32_t sizeCount;
    FontSize sizes[PVKG_MAX_FONT_SIZES];
    Texture  atlas;
} Font;

struct PvkgContext_T {
    PvkDevice         device;
    uint32_t          width, height;
    uint32_t          maxWidgets, maxQuads;
    PvkFormat         depthFormat, stencilFormat;
    Widget           *widgets;
    uint32_t          widgetCount;
    int32_t          *freeSlots;
    uint32_t          freeCount;
    int32_t           layoutDirty;
    int32_t           recordDirty;
    int32_t           focus;        /* index of the focused widget, or -1 */
    int32_t           paused;       /* stored for the application, read by nothing here */
    int32_t           navHeld;      /* the direction held at the last pvkgUpdate() */
    float             navTimer;     /* seconds until the held direction moves the focus again */
    uint32_t          confirmButtons, cancelButtons;
    int32_t           prevConfirm, prevCancel;
    PvkgEvent        *events;       /* a ring: eventCount events from eventHead on */
    uint32_t          eventHead, eventCount, maxEvents;
    PvkCommandBuffer  recorded; /* holds the current recording, or NULL */
    PvkgQuad         *quads;
    PvkgBatch        *batches;
    PvkgDrawList      drawList;
    PvkShaderModule   solidVs, solidFs;
    PvkPipelineLayout layout;
    PvkPipeline       solidPipeline;
    PvkBuffer         vertexBuffer;
    PvkDeviceMemory   vertexMemory;
    PvkPhysicalDeviceMemoryProperties memory;
    Texture               *textures;
    uint32_t               textureCount, maxTextures;
    PvkShaderModule        imageVs, imageFs;
    PvkDescriptorSetLayout imageSetLayout;
    PvkPipelineLayout      imageLayout;
    PvkPipeline            imagePipeline;
    PvkDescriptorPool      descriptorPool;
    PvkSampler             sampler;
    Font                  *fonts;
    uint32_t               fontCount, maxFonts;
    char                  *textPool;
    uint32_t               textPoolSize, textPoolUsed;
};

static const PvkgHandle noHandle = { -1, 0 };

static void reset_widget(Widget *w)
{
    uint32_t generation = w->generation;
    memset(w, 0, sizeof(*w));
    w->generation = generation;
    w->parent = w->firstChild = w->lastChild = w->nextSibling = -1;
    w->w = w->h = 100.0f;
    w->visible = 1;
    w->texture = -1;
    w->textOffset = -1;
    w->font = -1;
    w->fontSize = 32.0f;
    w->enabled = 1;
    w->color[0] = w->color[1] = w->color[2] = w->color[3] = 1.0f;
    w->focusColor[0] = w->focusColor[1] = w->focusColor[2] = w->focusColor[3] = 1.0f;
    w->textColor[0] = w->textColor[1] = w->textColor[2] = w->textColor[3] = 1.0f;
    w->focusTextColor[0] = w->focusTextColor[1] = w->focusTextColor[2] = w->focusTextColor[3] = 1.0f;
}

static int resolve(PvkgContext ctx, PvkgHandle h)
{
    if (!ctx || h.index < 0 || (uint32_t)h.index >= ctx->widgetCount)
        return -1;
    if (!ctx->widgets[h.index].alive || ctx->widgets[h.index].generation != h.generation)
        return -1;
    return h.index;
}

/* Steps from the root down to a widget. */
/* Adds an event to the end of the queue. */
static void raise_event(PvkgContext ctx, PvkgEventType type, int index)
{
    PvkgEvent *e;

    if (!ctx->maxEvents)
        return;
    if (ctx->eventCount == ctx->maxEvents) {
        printf("pvkg: the event queue holds its maxEvents (%u) events; an event was dropped\n", (unsigned)ctx->maxEvents);
        return;
    }
    e = &ctx->events[(ctx->eventHead + ctx->eventCount++) % ctx->maxEvents];
    e->type              = type;
    e->widget.index      = index;
    e->widget.generation = ctx->widgets[index].generation;
}

static int depth_of(PvkgContext ctx, int index)
{
    int depth = 0;
    while (index > ROOT && depth <= PVKG_MAX_DEPTH) {
        index = ctx->widgets[index].parent;
        depth++;
    }
    return depth;
}

static PvkResult create_pipeline(PvkgContext ctx, PvkShaderModule vs, PvkShaderModule fs, PvkPipelineLayout layout,
                                 uint32_t bindingCount, PvkPipeline *pipeline)
{
    PvkVertexInputBinding bindings[] = {
        { .binding = 0, .stride = sizeof(Vertex) },
        { .binding = 1, .stride = sizeof(VertexUV) },
    };
    PvkVertexInputAttribute attributes[] = {
        { .location = 0, .binding = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
        { .location = 1, .binding = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 16 },
        { .location = 2, .binding = 1, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
    };
    PvkPipelineShaderStageCreateInfo stages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = vs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = fs, .name = "main" },
    };
    PvkGraphicsPipelineCreateInfo info = {
        .stageCount     = 2,
        .stages         = stages,
        .layout         = layout,
        .bindingCount   = bindingCount,
        .bindings       = bindings,
        .attributeCount = bindingCount + 1,
        .attributes     = attributes,
        .topology       = PVK_PRIMITIVE_TOPOLOGY_SPRITE_LIST,
        .viewport       = { 0.0f, 0.0f, (float)ctx->width, (float)ctx->height, 0.0f, 1.0f },
        .scissor        = { 0, 0, ctx->width, ctx->height },
        .depthAttachmentFormat   = ctx->depthFormat,
        .stencilAttachmentFormat = ctx->stencilFormat,
        .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO },
        .colorBlend     = { .attachment = {
            .blendEnable         = 1,
            .srcColorBlendFactor = PVK_BLEND_FACTOR_SRC_ALPHA,
            .dstColorBlendFactor = PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .colorBlendOp        = PVK_BLEND_OP_ADD,
            .colorWriteMask      = PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT
                                 | PVK_COLOR_COMPONENT_B_BIT | PVK_COLOR_COMPONENT_A_BIT,
        } },
    };
    return pvkCreateGraphicsPipeline(ctx->device, NULL, &info, pipeline);
}

static PvkResult create_module(PvkgContext ctx, const unsigned char *code, unsigned int size, PvkShaderModule *module)
{
    PvkShaderModuleCreateInfo info = {
        .sType = PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = (const uint32_t *)code,
    };
    return pvkCreateShaderModule(ctx->device, &info, module);
}

static PvkResult create_pipelines(PvkgContext ctx)
{
    PvkPipelineLayoutCreateInfo layoutInfo = { 0 };
    PvkDescriptorSetLayoutBinding samplerBinding = {
        .binding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_FRAGMENT,
    };
    PvkDescriptorSetLayoutCreateInfo setLayoutInfo = { .bindingCount = 1, .bindings = &samplerBinding };
    PvkPipelineLayoutCreateInfo imageLayoutInfo = { .setLayoutCount = 1, .setLayouts = &ctx->imageSetLayout };
    /* Texture coordinates are texels: the GS reads UV, not ST and Q. */
    PvkSamplerCreateInfo samplerInfo = {
        .magFilter = PVK_FILTER_NEAREST, .minFilter = PVK_FILTER_NEAREST,
        .addressModeU = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .unnormalizedCoordinates = 1,
    };
    /* One set per texture and one per font atlas. */
    PvkDescriptorPoolSize poolSize = {
        .type = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = ctx->maxTextures + ctx->maxFonts,
    };
    PvkDescriptorPoolCreateInfo poolInfo = {
        .maxSets = ctx->maxTextures + ctx->maxFonts, .poolSizeCount = 1, .poolSizes = &poolSize,
    };
    PvkResult res;

    if ((res = create_module(ctx, pvkg_solid_vert, size_pvkg_solid_vert, &ctx->solidVs)) != PVK_SUCCESS
        || (res = create_module(ctx, pvkg_solid_frag, size_pvkg_solid_frag, &ctx->solidFs)) != PVK_SUCCESS
        || (res = create_module(ctx, pvkg_image_vert, size_pvkg_image_vert, &ctx->imageVs)) != PVK_SUCCESS
        || (res = create_module(ctx, pvkg_image_frag, size_pvkg_image_frag, &ctx->imageFs)) != PVK_SUCCESS
        || (res = pvkCreatePipelineLayout(ctx->device, &layoutInfo, &ctx->layout)) != PVK_SUCCESS
        || (res = pvkCreateDescriptorSetLayout(ctx->device, &setLayoutInfo, &ctx->imageSetLayout)) != PVK_SUCCESS
        || (res = pvkCreatePipelineLayout(ctx->device, &imageLayoutInfo, &ctx->imageLayout)) != PVK_SUCCESS
        || (res = pvkCreateSampler(ctx->device, &samplerInfo, &ctx->sampler)) != PVK_SUCCESS
        || (res = create_pipeline(ctx, ctx->solidVs, ctx->solidFs, ctx->layout, 1, &ctx->solidPipeline)) != PVK_SUCCESS
        || (res = create_pipeline(ctx, ctx->imageVs, ctx->imageFs, ctx->imageLayout, 2, &ctx->imagePipeline)) != PVK_SUCCESS)
        return res;
    if (!poolInfo.maxSets)
        return PVK_SUCCESS;
    return pvkCreateDescriptorPool(ctx->device, &poolInfo, &ctx->descriptorPool);
}

/* First memory type among the bits with the flags, or -1. */
static int memory_type(PvkgContext ctx, uint32_t bits, uint32_t flags)
{
    uint32_t i;

    for (i = 0; i < ctx->memory.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (ctx->memory.memoryTypes[i].propertyFlags & flags) == flags)
            return (int)i;
    return -1;
}

/* A buffer in EE RAM holding a copy of the bytes. */
static PvkResult create_staging(PvkgContext ctx, const void *bytes, size_t size, PvkBuffer *buffer, PvkDeviceMemory *memory)
{
    PvkBufferCreateInfo bufferInfo = { .size = size };
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkMemoryRequirements req;
    PvkResult res;
    void *mapped;
    int type;

    if ((res = pvkCreateBuffer(ctx->device, &bufferInfo, buffer)) != PVK_SUCCESS)
        return res;
    pvkGetBufferMemoryRequirements(ctx->device, *buffer, &req);
    if ((type = memory_type(ctx, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) < 0)
        return PVK_ERROR_FEATURE_NOT_PRESENT;
    allocInfo.allocationSize  = req.size;
    allocInfo.memoryTypeIndex = (uint32_t)type;
    if ((res = pvkAllocateMemory(ctx->device, &allocInfo, memory)) != PVK_SUCCESS
        || (res = pvkBindBufferMemory(ctx->device, *buffer, *memory, 0)) != PVK_SUCCESS
        || (res = pvkMapMemory(ctx->device, *memory, 0, PVK_WHOLE_SIZE, &mapped)) != PVK_SUCCESS)
        return res;
    memcpy(mapped, bytes, size);
    pvkUnmapMemory(ctx->device, *memory);
    return PVK_SUCCESS;
}

/* An image in GS VRAM. */
static PvkResult create_image(PvkgContext ctx, uint32_t width, uint32_t height, PvkFormat format, PvkImage *image,
                              PvkDeviceMemory *memory)
{
    PvkImageCreateInfo imageInfo = { .width = width, .height = height, .format = format };
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkMemoryRequirements req;
    PvkResult res;
    int type;

    if ((res = pvkCreateImage(ctx->device, &imageInfo, image)) != PVK_SUCCESS)
        return res;
    pvkGetImageMemoryRequirements(ctx->device, *image, &req);
    if ((type = memory_type(ctx, req.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) < 0)
        return PVK_ERROR_FEATURE_NOT_PRESENT;
    allocInfo.allocationSize  = req.size;
    allocInfo.memoryTypeIndex = (uint32_t)type;
    if ((res = pvkAllocateMemory(ctx->device, &allocInfo, memory)) != PVK_SUCCESS)
        return res;
    return pvkBindImageMemory(ctx->device, *image, *memory, 0);
}

static void free_staging(PvkgContext ctx, Texture *t)
{
    pvkDestroyBuffer(ctx->device, t->staging);
    pvkFreeMemory(ctx->device, t->stagingMemory);
    pvkDestroyBuffer(ctx->device, t->tableStaging);
    pvkFreeMemory(ctx->device, t->tableStagingMemory);
    t->staging = t->tableStaging = NULL;
    t->stagingMemory = t->tableStagingMemory = NULL;
}

static void destroy_texture(PvkgContext ctx, Texture *t)
{
    free_staging(ctx, t);
    pvkDestroyImageView(ctx->device, t->view);
    pvkDestroyImage(ctx->device, t->image);
    pvkFreeMemory(ctx->device, t->memory);
    pvkDestroyImage(ctx->device, t->colorTable);
    pvkFreeMemory(ctx->device, t->tableMemory);
    memset(t, 0, sizeof(*t));
}

/* Creates everything of a texture but the upload, which pvkgUploadTextures() records. */
static PvkResult create_texture_from(PvkgContext ctx, Texture *t, uint32_t width, uint32_t height, PvkFormat format,
                                     const void *texels, size_t texelSize, uint32_t tableEntries, PvkFormat tableFormat,
                                     const void *table, size_t tableSize)
{
    PvkDescriptorSetAllocateInfo setInfo = {
        .descriptorPool = ctx->descriptorPool, .descriptorSetCount = 1, .setLayouts = &ctx->imageSetLayout,
    };
    PvkImageViewCreateInfo viewInfo = { .levelCount = 1 };
    PvkDescriptorImageInfo imageInfo = { .sampler = ctx->sampler };
    PvkWriteDescriptorSet write = {
        .dstBinding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .imageInfo = &imageInfo,
    };
    PvkResult res;

    memset(t, 0, sizeof(*t));
    if ((res = create_image(ctx, width, height, format, &t->image, &t->memory)) != PVK_SUCCESS
        || (res = create_staging(ctx, texels, texelSize, &t->staging, &t->stagingMemory)) != PVK_SUCCESS)
        goto fail;
    if (tableEntries
        && ((res = create_image(ctx, tableEntries, 1, tableFormat, &t->colorTable, &t->tableMemory)) != PVK_SUCCESS
            || (res = create_staging(ctx, table, tableSize, &t->tableStaging, &t->tableStagingMemory)) != PVK_SUCCESS))
        goto fail;
    viewInfo.image = t->image;
    if ((res = pvkCreateImageView(ctx->device, &viewInfo, &t->view)) != PVK_SUCCESS
        || (res = pvkAllocateDescriptorSets(ctx->device, &setInfo, &t->set)) != PVK_SUCCESS)
        goto fail;
    imageInfo.imageView  = t->view;
    imageInfo.colorTable = t->colorTable;
    write.dstSet = t->set;
    pvkUpdateDescriptorSets(ctx->device, 1, &write);
    t->width             = width;
    t->height            = height;
    t->colorTableEntries = tableEntries;
    t->state             = TEXTURE_PENDING;
    return PVK_SUCCESS;

fail:
    destroy_texture(ctx, t);
    return res;
}

/* A texture from a PNG file. */
static PvkResult create_texture(PvkgContext ctx, Texture *t, const char *path, PvkFormat format, PvkFormat colorTableFormat)
{
    PvklImage pic;
    PvkResult res;

    memset(t, 0, sizeof(*t));
    if ((res = pvklLoadImage(path, format, colorTableFormat, &pic)) != PVK_SUCCESS)
        return res;
    res = create_texture_from(ctx, t, pic.width, pic.height, pic.format, pic.texels, pic.texelSize, pic.colorTableEntries,
                              pic.colorTableFormat, pic.colorTable, pic.colorTableSize);
    pvklFreeImage(&pic);
    if (res != PVK_SUCCESS)
        return res;
    strcpy(t->path, path);
    t->format           = format;
    t->colorTableFormat = colorTableFormat;
    return PVK_SUCCESS;
}

static int power_of_two(uint32_t v)
{
    return v >= 8 && v <= 1024 && !(v & (v - 1));
}

/* Checks a .pvf file and points the font's sizes into it. Returns the atlas's offset, or 0. */
static uint32_t parse_font(Font *font, const uint8_t *file, uint32_t size, uint32_t *width, uint32_t *height)
{
    const uint32_t *head = (const uint32_t *)file;
    uint32_t offset = 20, i, k;

    if (size < 20 || head[0] != FONT_MAGIC || head[1] != FONT_VERSION || !power_of_two(head[2]) || !power_of_two(head[3])
        || !head[4] || head[4] > PVKG_MAX_FONT_SIZES)
        return 0;
    *width  = head[2];
    *height = head[3];
    font->sizeCount = head[4];
    for (i = 0; i < font->sizeCount; i++) {
        FontSize *z = &font->sizes[i];
        int fallback = 0;

        if (size - offset < 24)
            return 0;
        memcpy(z, file + offset, 24);
        offset += 24;
        if (!(z->pixelSize > 0.0f) || !(z->lineHeight > 0.0f) || !z->glyphCount || z->glyphCount > 256
            || z->kerningCount > 65536 || (size - offset) / 40 < z->glyphCount)
            return 0;
        z->glyphs = (const FontGlyph *)(file + offset);
        offset += z->glyphCount * 40;
        if ((size - offset) / 12 < z->kerningCount)
            return 0;
        z->kerning = (const FontKerning *)(file + offset);
        offset += z->kerningCount * 12;
        for (k = 0; k < z->glyphCount; k++)
            fallback |= z->glyphs[k].codepoint == FONT_FALLBACK;
        if (!fallback)
            return 0;
    }
    return size - offset == *width * *height / 2 ? offset : 0;
}

/* Reads a .pvf file and creates its atlas: T4 coverage with a 16-color CT32 table, white, alpha by coverage. */
static PvkResult create_font(PvkgContext ctx, Font *font, const char *path)
{
    uint8_t table[64];
    uint32_t width = 0, height = 0, atlas, i;
    uint8_t *file = NULL;
    PvkResult res;
    long size;
    FILE *f;

    memset(font, 0, sizeof(*font));
    f = fopen(path, "rb");
    if (!f) {
        printf("pvkgSetFont: cannot open %s\n", path);
        return PVK_ERROR_INITIALIZATION_FAILED;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > 0)
        file = memalign(16, (size_t)size);
    if (!file || fread(file, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(file);
        return file ? PVK_ERROR_INITIALIZATION_FAILED : PVK_ERROR_OUT_OF_HOST_MEMORY;
    }
    fclose(f);
    atlas = parse_font(font, file, (uint32_t)size, &width, &height);
    if (!atlas) {
        printf("pvkgSetFont: %s is not a .pvf file of version %u\n", path, (unsigned)FONT_VERSION);
        free(file);
        return PVK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    for (i = 0; i < 16; i++) {
        table[i * 4 + 0] = table[i * 4 + 1] = table[i * 4 + 2] = 0xFF;
        table[i * 4 + 3] = (uint8_t)((i * 0x80 + 7) / 15);
    }
    res = create_texture_from(ctx, &font->atlas, width, height, PVK_FORMAT_T4, file + atlas, width * height / 2, 16,
                              PVK_FORMAT_CT32, table, sizeof(table));
    /* Only the metrics stay in EE RAM; the sizes are moved to the copy. */
    if (res == PVK_SUCCESS && !(font->metrics = memalign(16, atlas))) {
        destroy_texture(ctx, &font->atlas);
        res = PVK_ERROR_OUT_OF_HOST_MEMORY;
    }
    if (res == PVK_SUCCESS) {
        memcpy(font->metrics, file, atlas);
        parse_font(font, font->metrics, (uint32_t)size, &width, &height);
        strcpy(font->path, path);
    }
    free(file);
    return res;
}

static PvkResult create_vertex_buffer(PvkgContext ctx)
{
    PvkBufferCreateInfo bufferInfo = { .size = (size_t)ctx->maxQuads * 2 * (sizeof(Vertex) + sizeof(VertexUV)) };
    PvkMemoryRequirements req;
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkResult res;
    int type;

    if ((res = pvkCreateBuffer(ctx->device, &bufferInfo, &ctx->vertexBuffer)) != PVK_SUCCESS)
        return res;
    pvkGetBufferMemoryRequirements(ctx->device, ctx->vertexBuffer, &req);
    if ((type = memory_type(ctx, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) < 0)
        return PVK_ERROR_FEATURE_NOT_PRESENT;
    allocInfo.allocationSize  = req.size;
    allocInfo.memoryTypeIndex = (uint32_t)type;
    if ((res = pvkAllocateMemory(ctx->device, &allocInfo, &ctx->vertexMemory)) != PVK_SUCCESS)
        return res;
    return pvkBindBufferMemory(ctx->device, ctx->vertexBuffer, ctx->vertexMemory, 0);
}

PvkResult pvkgCreateContext(PvkDevice device, const PvkgContextCreateInfo *info, PvkgContext *context)
{
    PvkgContext ctx;
    Widget *root;
    PvkResult res;

    if (!device || !info || !context || !info->physicalDevice || !info->width || !info->height
        || info->maxWidgets < 2 || info->maxWidgets > PVKG_MAX_WIDGETS) {
        printf("pvkgCreateContext: invalid create info\n");
        return PVK_ERROR_VALIDATION_FAILED;
    }
    ctx = calloc(1, sizeof(*ctx));
    if (!ctx)
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    ctx->device        = device;
    ctx->width         = info->width;
    ctx->height        = info->height;
    ctx->maxWidgets    = info->maxWidgets;
    ctx->maxQuads      = info->maxQuads ? info->maxQuads : info->maxWidgets;
    ctx->depthFormat   = info->depthAttachmentFormat;
    ctx->stencilFormat = info->stencilAttachmentFormat;
    ctx->widgets       = calloc(ctx->maxWidgets, sizeof(Widget));
    ctx->quads         = calloc(ctx->maxQuads, sizeof(PvkgQuad));
    ctx->batches       = calloc(ctx->maxQuads, sizeof(PvkgBatch));
    ctx->freeSlots     = calloc(ctx->maxWidgets, sizeof(int32_t));
    ctx->focus         = -1;
    ctx->navHeld       = NAV_NONE;
    ctx->confirmButtons = info->confirmButtons;
    ctx->cancelButtons  = info->cancelButtons;
    ctx->maxEvents      = info->maxEvents;
    ctx->events         = calloc(ctx->maxEvents ? ctx->maxEvents : 1, sizeof(PvkgEvent));
    ctx->maxTextures   = info->maxTextures;
    ctx->textures      = calloc(ctx->maxTextures ? ctx->maxTextures : 1, sizeof(Texture));
    ctx->maxFonts      = info->maxFonts;
    ctx->fonts         = calloc(ctx->maxFonts ? ctx->maxFonts : 1, sizeof(Font));
    ctx->textPoolSize  = info->textPoolSize;
    ctx->textPool      = malloc(ctx->textPoolSize ? ctx->textPoolSize : 1);
    pvkGetPhysicalDeviceMemoryProperties(info->physicalDevice, &ctx->memory);
    if (!ctx->widgets || !ctx->quads || !ctx->batches || !ctx->freeSlots || !ctx->textures || !ctx->fonts
        || !ctx->textPool || !ctx->events) {
        pvkgDestroyContext(device, ctx);
        return PVK_ERROR_OUT_OF_HOST_MEMORY;
    }

    /* The root: never drawn, covers the reference screen. */
    root = &ctx->widgets[ROOT];
    root->generation = 1;
    reset_widget(root);
    root->alive    = 1;
    root->kind     = PVKG_WIDGET_KIND_PANEL;
    root->color[3] = 0.0f;
    root->w        = (float)ctx->width;
    root->h        = (float)ctx->height;
    ctx->widgetCount = 1;
    ctx->layoutDirty = 1;
    ctx->recordDirty = 1;

    if ((res = create_pipelines(ctx)) != PVK_SUCCESS || (res = create_vertex_buffer(ctx)) != PVK_SUCCESS) {
        pvkgDestroyContext(device, ctx);
        return res;
    }
    *context = ctx;
    return PVK_SUCCESS;
}

void pvkgDestroyContext(PvkDevice device, PvkgContext ctx)
{
    uint32_t i;

    if (!ctx)
        return;
    for (i = 0; ctx->textures && i < ctx->textureCount; i++)
        destroy_texture(ctx, &ctx->textures[i]);
    for (i = 0; ctx->fonts && i < ctx->fontCount; i++) {
        destroy_texture(ctx, &ctx->fonts[i].atlas);
        free(ctx->fonts[i].metrics);
    }
    pvkDestroyDescriptorPool(device, ctx->descriptorPool);
    pvkDestroySampler(device, ctx->sampler);
    pvkDestroyPipeline(device, ctx->imagePipeline, NULL);
    pvkDestroyPipelineLayout(device, ctx->imageLayout);
    pvkDestroyDescriptorSetLayout(device, ctx->imageSetLayout);
    pvkDestroyShaderModule(device, ctx->imageVs);
    pvkDestroyShaderModule(device, ctx->imageFs);
    pvkDestroyPipeline(device, ctx->solidPipeline, NULL);
    pvkDestroyPipelineLayout(device, ctx->layout);
    pvkDestroyShaderModule(device, ctx->solidVs);
    pvkDestroyShaderModule(device, ctx->solidFs);
    pvkDestroyBuffer(device, ctx->vertexBuffer);
    pvkFreeMemory(device, ctx->vertexMemory);
    free(ctx->widgets);
    free(ctx->quads);
    free(ctx->batches);
    free(ctx->freeSlots);
    free(ctx->textures);
    free(ctx->fonts);
    free(ctx->textPool);
    free(ctx->events);
    free(ctx);
}

PvkgHandle pvkgCreateWidget(PvkgContext ctx, PvkgWidgetKind kind, PvkgHandle parent)
{
    PvkgHandle handle;
    Widget *w, *p;
    int parentIndex, index;

    if (!ctx || (int)kind < PVKG_WIDGET_KIND_PANEL || kind > PVKG_WIDGET_KIND_BUTTON)
        return noHandle;
    parentIndex = resolve(ctx, parent);
    if (parentIndex < 0)
        parentIndex = ROOT;
    if (depth_of(ctx, parentIndex) + 1 > PVKG_MAX_DEPTH)
        return noHandle;
    if (ctx->freeCount) {
        index = ctx->freeSlots[--ctx->freeCount];
    } else {
        if (ctx->widgetCount >= ctx->maxWidgets)
            return noHandle;
        index = (int)ctx->widgetCount++;
        ctx->widgets[index].generation = 1;
    }

    /* A reused slot keeps its generation, which only counts up. */
    w = &ctx->widgets[index];
    reset_widget(w);
    w->alive  = 1;
    w->kind   = kind;
    w->parent = parentIndex;
    /* The text of a label and of a button starts centered in the widget's rectangle. */
    if (kind == PVKG_WIDGET_KIND_LABEL || kind == PVKG_WIDGET_KIND_BUTTON) {
        w->alignH = PVKG_ALIGN_CENTER;
        w->alignV = PVKG_ALIGN_MIDDLE;
    }
    if (kind == PVKG_WIDGET_KIND_BUTTON)
        w->focusable = 1;

    /* Appended last, so later siblings draw in front. */
    p = &ctx->widgets[parentIndex];
    if (p->lastChild >= 0)
        ctx->widgets[p->lastChild].nextSibling = index;
    else
        p->firstChild = index;
    p->lastChild = index;
    ctx->layoutDirty = 1;
    ctx->recordDirty = 1;

    handle.index      = index;
    handle.generation = w->generation;
    return handle;
}

static void detach_from_parent(PvkgContext ctx, int index)
{
    Widget *p = &ctx->widgets[ctx->widgets[index].parent];
    int prev = -1, ci;

    for (ci = p->firstChild; ci >= 0 && ci != index; ci = ctx->widgets[ci].nextSibling)
        prev = ci;
    if (ci < 0)
        return;
    if (prev >= 0)
        ctx->widgets[prev].nextSibling = ctx->widgets[index].nextSibling;
    else
        p->firstChild = ctx->widgets[index].nextSibling;
    if (p->lastChild == index)
        p->lastChild = prev;
}

static void destroy_recursive(PvkgContext ctx, int index)
{
    Widget *w = &ctx->widgets[index];
    int ci, next;

    for (ci = w->firstChild; ci >= 0; ci = next) {
        next = ctx->widgets[ci].nextSibling;
        destroy_recursive(ctx, ci);
    }
    w->alive = 0;
    w->parent = w->firstChild = w->lastChild = w->nextSibling = -1;
    w->generation++; /* every handle to the slot is now stale */
    if (ctx->focus == index)
        ctx->focus = -1;
    ctx->freeSlots[ctx->freeCount++] = index;
}

void pvkgDestroyWidget(PvkgContext ctx, PvkgHandle widget)
{
    int i = resolve(ctx, widget);
    if (i <= ROOT)
        return;
    detach_from_parent(ctx, i);
    destroy_recursive(ctx, i);
    ctx->layoutDirty = 1;
    ctx->recordDirty = 1;
}

int pvkgWidgetAlive(PvkgContext ctx, PvkgHandle widget)
{
    return resolve(ctx, widget) >= 0;
}

void pvkgSetAnchor(PvkgContext ctx, PvkgHandle widget, PvkgAnchor anchor)
{
    int i = resolve(ctx, widget);
    if (i < 0 || (int)anchor < 0 || anchor > PVKG_ANCHOR_BOTTOM_RIGHT)
        return;
    ctx->widgets[i].anchor = anchor;
    ctx->layoutDirty = 1;
    ctx->recordDirty = 1;
}

void pvkgSetPos(PvkgContext ctx, PvkgHandle widget, float x, float y)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].x = x;
    ctx->widgets[i].y = y;
    ctx->layoutDirty = 1;
    ctx->recordDirty = 1;
}

void pvkgSetSize(PvkgContext ctx, PvkgHandle widget, float width, float height)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].w = width;
    ctx->widgets[i].h = height;
    ctx->layoutDirty = 1;
    ctx->recordDirty = 1;
}

void pvkgSetVisible(PvkgContext ctx, PvkgHandle widget, int visible)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].visible = visible != 0;
    ctx->recordDirty = 1;
}

int pvkgGetVisible(PvkgContext ctx, PvkgHandle widget)
{
    int i = resolve(ctx, widget);
    return i >= 0 && ctx->widgets[i].visible;
}

void pvkgSetColor(PvkgContext ctx, PvkgHandle widget, float r, float g, float b, float a)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].color[0] = r;
    ctx->widgets[i].color[1] = g;
    ctx->widgets[i].color[2] = b;
    ctx->widgets[i].color[3] = a;
    ctx->recordDirty = 1;
}

void pvkgSetFocusColor(PvkgContext ctx, PvkgHandle widget, float r, float g, float b, float a)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].focusColor[0] = r;
    ctx->widgets[i].focusColor[1] = g;
    ctx->widgets[i].focusColor[2] = b;
    ctx->widgets[i].focusColor[3] = a;
    ctx->recordDirty = 1;
}

void pvkgSetTextColor(PvkgContext ctx, PvkgHandle widget, float r, float g, float b, float a)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].textColor[0] = r;
    ctx->widgets[i].textColor[1] = g;
    ctx->widgets[i].textColor[2] = b;
    ctx->widgets[i].textColor[3] = a;
    ctx->recordDirty = 1;
}

void pvkgSetFocusTextColor(PvkgContext ctx, PvkgHandle widget, float r, float g, float b, float a)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].focusTextColor[0] = r;
    ctx->widgets[i].focusTextColor[1] = g;
    ctx->widgets[i].focusTextColor[2] = b;
    ctx->widgets[i].focusTextColor[3] = a;
    ctx->recordDirty = 1;
}

void pvkgSetEnabled(PvkgContext ctx, PvkgHandle widget, int enabled)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].enabled = enabled != 0;
}

int pvkgGetEnabled(PvkgContext ctx, PvkgHandle widget)
{
    int i = resolve(ctx, widget);
    return i >= 0 && ctx->widgets[i].enabled;
}

void pvkgSetFocusable(PvkgContext ctx, PvkgHandle widget, int focusable)
{
    int i = resolve(ctx, widget);
    if (i < 0)
        return;
    ctx->widgets[i].focusable = focusable != 0;
    /* A widget that stops being focusable gives the focus up. */
    if (!focusable && ctx->focus == i)
        ctx->focus = -1;
    ctx->recordDirty = 1;
}

void pvkgSetFocus(PvkgContext ctx, PvkgHandle widget)
{
    int i;

    if (!ctx)
        return;
    i = resolve(ctx, widget);
    /* A handle that names no widget takes the focus away. */
    if (i >= 0 && !ctx->widgets[i].focusable)
        return;
    if (ctx->focus == i)
        return;
    ctx->focus = i;
    ctx->recordDirty = 1;
    if (i >= 0)
        raise_event(ctx, PVKG_EVENT_TYPE_FOCUS, i);
}

int pvkgPopEvent(PvkgContext ctx, PvkgEvent *event)
{
    if (!ctx || !event || !ctx->eventCount)
        return 0;
    *event = ctx->events[ctx->eventHead];
    ctx->eventHead = (ctx->eventHead + 1) % ctx->maxEvents;
    ctx->eventCount--;
    return 1;
}

void pvkgSetPaused(PvkgContext ctx, int paused)
{
    if (ctx)
        ctx->paused = paused != 0;
}

int pvkgPaused(PvkgContext ctx)
{
    return ctx ? ctx->paused : 0;
}

PvkgHandle pvkgGetFocus(PvkgContext ctx)
{
    PvkgHandle h = noHandle;

    if (ctx && ctx->focus >= 0) {
        h.index      = ctx->focus;
        h.generation = ctx->widgets[ctx->focus].generation;
    }
    return h;
}

/* The anchor's point on the parent and on the child coincide, then the child moves by (x, y). */
void pvkgSetTexture(PvkgContext ctx, PvkgHandle widget, const char *path, PvkFormat format, PvkFormat colorTableFormat)
{
    int i = resolve(ctx, widget);
    PvkResult res;
    uint32_t t;

    if (i < 0)
        return;
    ctx->recordDirty = 1;
    ctx->widgets[i].texture = -1;
    if (!path || !path[0])
        return;
    for (t = 0; t < ctx->textureCount; t++)
        if (!strcmp(ctx->textures[t].path, path) && ctx->textures[t].format == format
            && ctx->textures[t].colorTableFormat == colorTableFormat) {
            ctx->widgets[i].texture = (int32_t)t;
            return;
        }
    if (strlen(path) >= PVKG_MAX_PATH) {
        printf("pvkgSetTexture: %s: path longer than PVKG_MAX_PATH - 1 characters\n", path);
        return;
    }
    if (ctx->textureCount >= ctx->maxTextures) {
        printf("pvkgSetTexture: %s: the context already holds its maxTextures (%u) textures\n", path,
               (unsigned)ctx->maxTextures);
        return;
    }
    if ((res = create_texture(ctx, &ctx->textures[ctx->textureCount], path, format, colorTableFormat)) != PVK_SUCCESS) {
        printf("pvkgSetTexture: %s: failed (%d)\n", path, (int)res);
        return;
    }
    ctx->widgets[i].texture = (int32_t)ctx->textureCount++;
}

void pvkgSetSlice(PvkgContext ctx, PvkgHandle widget, float slice)
{
    int i = resolve(ctx, widget);

    if (i < 0)
        return;
    ctx->widgets[i].slice = slice < 0.0f ? 0.0f : slice;
    ctx->recordDirty = 1;
}

/* Moves every live string to the front of the text pool. */
static int compact_text(PvkgContext ctx)
{
    char *packed = malloc(ctx->textPoolSize ? ctx->textPoolSize : 1);
    uint32_t used = 0, i;

    if (!packed)
        return 0;
    for (i = 0; i < ctx->widgetCount; i++) {
        Widget *w = &ctx->widgets[i];
        if (!w->alive || w->textOffset < 0)
            continue;
        memcpy(packed + used, ctx->textPool + w->textOffset, w->textCapacity);
        w->textOffset = (int32_t)used;
        used += w->textCapacity;
    }
    memcpy(ctx->textPool, packed, used);
    ctx->textPoolUsed = used;
    free(packed);
    return 1;
}

void pvkgSetText(PvkgContext ctx, PvkgHandle widget, const char *text)
{
    int i = resolve(ctx, widget);
    uint32_t length, need, others = 0, k;
    Widget *w;

    if (i < 0)
        return;
    w = &ctx->widgets[i];
    ctx->recordDirty = 1;
    length = text ? (uint32_t)strlen(text) : 0;
    if (length > PVKG_MAX_TEXT - 1)
        length = PVKG_MAX_TEXT - 1;
    if (!length) {
        w->textOffset = -1;
        w->textCapacity = 0;
        return;
    }
    need = length + 1;
    if (w->textOffset < 0 || need > w->textCapacity) {
        for (k = 0; k < ctx->widgetCount; k++)
            if ((int)k != i && ctx->widgets[k].alive && ctx->widgets[k].textOffset >= 0)
                others += ctx->widgets[k].textCapacity;
        if (others + need > ctx->textPoolSize) {
            printf("pvkgSetText: the text pool (%u bytes) has no room for %u more bytes; the text is unchanged\n",
                   (unsigned)ctx->textPoolSize, (unsigned)need);
            return;
        }
        w->textOffset = -1;
        if (ctx->textPoolUsed + need > ctx->textPoolSize && !compact_text(ctx)) {
            w->textCapacity = 0;
            return;
        }
        w->textOffset   = (int32_t)ctx->textPoolUsed;
        w->textCapacity = need;
        ctx->textPoolUsed += need;
    }
    memcpy(ctx->textPool + w->textOffset, text, length);
    ctx->textPool[w->textOffset + length] = 0;
}

const char *pvkgGetText(PvkgContext ctx, PvkgHandle widget)
{
    int i = resolve(ctx, widget);

    if (i < 0 || ctx->widgets[i].textOffset < 0)
        return "";
    return ctx->textPool + ctx->widgets[i].textOffset;
}

void pvkgSetFont(PvkgContext ctx, PvkgHandle widget, const char *path)
{
    int i = resolve(ctx, widget);
    PvkResult res;
    uint32_t f;

    if (i < 0)
        return;
    ctx->recordDirty = 1;
    ctx->widgets[i].font = -1;
    if (!path || !path[0])
        return;
    for (f = 0; f < ctx->fontCount; f++)
        if (!strcmp(ctx->fonts[f].path, path)) {
            ctx->widgets[i].font = (int32_t)f;
            return;
        }
    if (strlen(path) >= PVKG_MAX_PATH) {
        printf("pvkgSetFont: %s: path longer than PVKG_MAX_PATH - 1 characters\n", path);
        return;
    }
    if (ctx->fontCount >= ctx->maxFonts) {
        printf("pvkgSetFont: %s: the context already holds its maxFonts (%u) fonts\n", path, (unsigned)ctx->maxFonts);
        return;
    }
    if ((res = create_font(ctx, &ctx->fonts[ctx->fontCount], path)) != PVK_SUCCESS) {
        printf("pvkgSetFont: %s: failed (%d)\n", path, (int)res);
        return;
    }
    ctx->widgets[i].font = (int32_t)ctx->fontCount++;
}

void pvkgSetFontSize(PvkgContext ctx, PvkgHandle widget, float pixels)
{
    int i = resolve(ctx, widget);

    if (i < 0)
        return;
    ctx->widgets[i].fontSize = pixels > 0.0f ? pixels : 1.0f;
    ctx->recordDirty = 1;
}

void pvkgSetAlign(PvkgContext ctx, PvkgHandle widget, PvkgAlignH alignH, PvkgAlignV alignV)
{
    int i = resolve(ctx, widget);

    if (i < 0 || (int)alignH < 0 || alignH > PVKG_ALIGN_RIGHT || (int)alignV < 0 || alignV > PVKG_ALIGN_BOTTOM)
        return;
    ctx->widgets[i].alignH = alignH;
    ctx->widgets[i].alignV = alignV;
    ctx->recordDirty = 1;
}

void pvkgSetWrap(PvkgContext ctx, PvkgHandle widget, int wrap)
{
    int i = resolve(ctx, widget);

    if (i < 0)
        return;
    ctx->widgets[i].wrap = wrap != 0;
    ctx->recordDirty = 1;
}

/* Records one texture's barriers and copies, if no earlier call did. */
static void upload_texture(PvkgContext ctx, PvkCommandBuffer cmd, Texture *t)
{
    const PvkImageSubresourceRange whole = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1 };
    uint32_t images = t->colorTable ? 2 : 1, k;
    PvkImageMemoryBarrier barriers[2];
    PvkBufferImageCopy copy = {
        .imageSubresource = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = 0, .layerCount = 1 },
        .imageExtent      = { t->width, t->height, 1 },
    };

    /* The copies of the call before this one have run: their EE RAM is free. */
    if (t->state == TEXTURE_RECORDED) {
        free_staging(ctx, t);
        t->state = TEXTURE_UPLOADED;
    }
    if (t->state != TEXTURE_PENDING)
        return;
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
        pvkCmdCopyBufferToImage(cmd, t->tableStaging, t->colorTable, PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    }
    for (k = 0; k < images; k++) {
        barriers[k].srcAccessMask = PVK_ACCESS_TRANSFER_WRITE_BIT;
        barriers[k].dstAccessMask = PVK_ACCESS_SHADER_READ_BIT;
        barriers[k].oldLayout     = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barriers[k].newLayout     = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_TRANSFER_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL,
                          images, barriers);
    t->state = TEXTURE_RECORDED;
    ctx->recordDirty = 1;
}

PvkResult pvkgUploadTextures(PvkgContext ctx, PvkCommandBuffer cmd)
{
    uint32_t i;

    if (!ctx || !cmd)
        return PVK_ERROR_VALIDATION_FAILED;
    for (i = 0; i < ctx->textureCount; i++)
        upload_texture(ctx, cmd, &ctx->textures[i]);
    for (i = 0; i < ctx->fontCount; i++)
        upload_texture(ctx, cmd, &ctx->fonts[i].atlas);
    return PVK_SUCCESS;
}

static void solve_children(PvkgContext ctx, int index)
{
    const Widget *p = &ctx->widgets[index];
    const float pw = p->x1 - p->x0, ph = p->y1 - p->y0;
    int ci;

    for (ci = p->firstChild; ci >= 0; ci = ctx->widgets[ci].nextSibling) {
        Widget *w = &ctx->widgets[ci];
        const float ax = (float)(w->anchor % 3) * 0.5f, ay = (float)(w->anchor / 3) * 0.5f;
        w->x0 = p->x0 + ax * pw - ax * w->w + w->x;
        w->y0 = p->y0 + ay * ph - ay * w->h + w->y;
        w->x1 = w->x0 + w->w;
        w->y1 = w->y0 + w->h;
        solve_children(ctx, ci);
    }
}

static void solve(PvkgContext ctx)
{
    Widget *root = &ctx->widgets[ROOT];

    if (!ctx->layoutDirty)
        return;
    root->x0 = root->y0 = 0.0f;
    root->x1 = (float)ctx->width;
    root->y1 = (float)ctx->height;
    solve_children(ctx, ROOT);
    ctx->layoutDirty = 0;
}

void pvkgSolveLayout(PvkgContext ctx)
{
    if (ctx)
        solve(ctx);
}

PvkgRect pvkgGetRect(PvkgContext ctx, PvkgHandle widget)
{
    PvkgRect rect = { 0.0f, 0.0f, 0.0f, 0.0f };
    int i = resolve(ctx, widget);

    if (i < 0)
        return rect;
    solve(ctx);
    rect.x0 = ctx->widgets[i].x0;
    rect.y0 = ctx->widgets[i].y0;
    rect.x1 = ctx->widgets[i].x1;
    rect.y1 = ctx->widgets[i].y1;
    return rect;
}

/* Adds one quad; texture -1 for a solid one. Quads past maxQuads are dropped. */
/* Focusable, enabled, and shown: the widget and every parent up to the root are visible. */
static int navigable(PvkgContext ctx, int index)
{
    const Widget *w;
    int walk;

    if (index < 0 || (uint32_t)index >= ctx->widgetCount)
        return 0;
    w = &ctx->widgets[index];
    if (!w->alive || !w->focusable || !w->enabled)
        return 0;
    for (walk = index; walk >= 0; walk = ctx->widgets[walk].parent)
        if (!ctx->widgets[walk].alive || !ctx->widgets[walk].visible)
            return 0;
    return 1;
}

/* The navigable widget in the direction with the lowest distance along it plus 3 times the distance across. */
static int pick_in_direction(PvkgContext ctx, int from, int dir)
{
    const Widget *src = &ctx->widgets[from];
    float sx = (src->x0 + src->x1) * 0.5f, sy = (src->y0 + src->y1) * 0.5f, bestScore = 0.0f;
    int best = -1;
    uint32_t i;

    for (i = 1; i < ctx->widgetCount; i++) {
        const Widget *dst = &ctx->widgets[i];
        float dx, dy, along, across, score;

        if ((int)i == from || !navigable(ctx, (int)i))
            continue;
        dx = (dst->x0 + dst->x1) * 0.5f - sx;
        dy = (dst->y0 + dst->y1) * 0.5f - sy;
        if (dir == NAV_UP || dir == NAV_DOWN) {
            along  = dir == NAV_UP ? -dy : dy;
            across = fabsf(dx);
        } else {
            along  = dir == NAV_LEFT ? -dx : dx;
            across = fabsf(dy);
        }
        if (along <= 0.0f)
            continue;
        score = along + across * 3.0f;
        if (best < 0 || score < bestScore) {
            best      = (int)i;
            bestScore = score;
        }
    }
    return best;
}

static void move_focus(PvkgContext ctx, int dir)
{
    int next = -1;
    uint32_t i;

    /* With no focus any direction gives the first navigable widget the focus. */
    if (ctx->focus < 0 || !navigable(ctx, ctx->focus)) {
        for (i = 1; i < ctx->widgetCount && next < 0; i++)
            if (navigable(ctx, (int)i))
                next = (int)i;
    } else {
        next = pick_in_direction(ctx, ctx->focus, dir);
    }
    /* At the edge of a menu the focus stays. */
    if (next < 0 || next == ctx->focus)
        return;
    ctx->focus = next;
    ctx->recordDirty = 1;
    raise_event(ctx, PVKG_EVENT_TYPE_FOCUS, next);
}

void pvkgUpdate(PvkgContext ctx, float dt, const struct padButtonStatus *pad)
{
    int dir = NAV_NONE, confirm, cancel;
    unsigned pressed = 0;

    if (!ctx)
        return;
    solve(ctx);
    /* A focused widget that was hidden or stopped being enabled loses the focus. */
    if (ctx->focus >= 0 && !navigable(ctx, ctx->focus)) {
        ctx->focus = -1;
        ctx->recordDirty = 1;
    }

    if (pad) {
        /* libpad: a pressed button is a 0 bit; the sticks are valid in the analog modes only, 0x80 at rest. */
        pressed = ~(unsigned)pad->btns & 0xFFFFu;
        int analog = (pad->mode >> 4) == 0x7 || (pad->mode >> 4) == 0x5;
        float lx = analog ? ((float)pad->ljoy_h - 128.0f) / 127.0f : 0.0f;
        float ly = analog ? ((float)pad->ljoy_v - 128.0f) / 127.0f : 0.0f;

        if ((pressed & PAD_UP) || ly < -STICK_DEADZONE)
            dir = NAV_UP;
        else if ((pressed & PAD_DOWN) || ly > STICK_DEADZONE)
            dir = NAV_DOWN;
        else if ((pressed & PAD_LEFT) || lx < -STICK_DEADZONE)
            dir = NAV_LEFT;
        else if ((pressed & PAD_RIGHT) || lx > STICK_DEADZONE)
            dir = NAV_RIGHT;
    }

    /* A held direction moves the focus once, again after the initial delay, then at the repeat delay. */
    if (dir == NAV_NONE) {
        ctx->navHeld  = NAV_NONE;
        ctx->navTimer = 0.0f;
    } else if (dir != ctx->navHeld) {
        ctx->navHeld  = dir;
        ctx->navTimer = NAV_INITIAL_DELAY;
        move_focus(ctx, dir);
    } else {
        ctx->navTimer -= dt;
        if (ctx->navTimer <= 0.0f) {
            ctx->navTimer = NAV_REPEAT_DELAY;
            move_focus(ctx, dir);
        }
    }

    /* Confirm and cancel count in the call that first sees the button pressed. */
    confirm = (pressed & ctx->confirmButtons) != 0;
    cancel  = (pressed & ctx->cancelButtons) != 0;
    if (confirm && !ctx->prevConfirm && ctx->focus >= 0 && navigable(ctx, ctx->focus))
        raise_event(ctx, PVKG_EVENT_TYPE_CONFIRM, ctx->focus);
    /* Cancel with no widget focused goes to the root. */
    if (cancel && !ctx->prevCancel)
        raise_event(ctx, PVKG_EVENT_TYPE_CANCEL, ctx->focus >= 0 ? ctx->focus : ROOT);
    ctx->prevConfirm = confirm;
    ctx->prevCancel  = cancel;
}

static void emit_quad(PvkgContext ctx, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                      const float *color, PvkgQuadKind kind, int32_t texture)
{
    PvkgQuad *q;

    if (ctx->drawList.quadCount >= ctx->maxQuads)
        return;
    q = &ctx->quads[ctx->drawList.quadCount++];
    q->x0 = x0; q->y0 = y0;
    q->x1 = x1; q->y1 = y1;
    q->u0 = u0; q->v0 = v0;
    q->u1 = u1; q->v1 = v1;
    memcpy(q->rgba, color, sizeof(q->rgba));
    q->kind      = kind;
    q->textureId = texture;
}

/* 3 x 3 quads: the border keeps its size, the middle stretches. */
static void emit_nine_slice(PvkgContext ctx, const Widget *w, const Texture *t, const float *color)
{
    const float destW = w->x1 - w->x0, destH = w->y1 - w->y0;
    float sx = w->slice, sy = w->slice, su = w->slice, sv = w->slice;
    float xs[4], ys[4], us[4], vs[4];
    int row, col;

    /* The border takes at most half of the widget and half of the texture. */
    if (sx * 2.0f > destW) sx = destW * 0.5f;
    if (sy * 2.0f > destH) sy = destH * 0.5f;
    if (su * 2.0f > (float)t->width)  su = (float)t->width * 0.5f;
    if (sv * 2.0f > (float)t->height) sv = (float)t->height * 0.5f;
    xs[0] = w->x0; xs[1] = w->x0 + sx; xs[2] = w->x1 - sx; xs[3] = w->x1;
    ys[0] = w->y0; ys[1] = w->y0 + sy; ys[2] = w->y1 - sy; ys[3] = w->y1;
    us[0] = 0.0f;  us[1] = su; us[2] = (float)t->width - su;  us[3] = (float)t->width;
    vs[0] = 0.0f;  vs[1] = sv; vs[2] = (float)t->height - sv; vs[3] = (float)t->height;
    for (row = 0; row < 3; row++)
        for (col = 0; col < 3; col++) {
            /* A cell the border left no room for. */
            if (xs[col + 1] <= xs[col] || ys[row + 1] <= ys[row])
                continue;
            emit_quad(ctx, xs[col], ys[row], xs[col + 1], ys[row + 1], us[col], vs[row], us[col + 1], vs[row + 1], color,
                      PVKG_QUAD_KIND_TEXTURE, w->texture);
        }
}

static void emit_background(PvkgContext ctx, const Widget *w, const float *color)
{
    /* A texture whose upload is not recorded yet is not drawn. */
    const Texture *t = w->texture >= 0 && ctx->textures[w->texture].state != TEXTURE_PENDING
                     ? &ctx->textures[w->texture] : NULL;

    if (w->x1 - w->x0 <= 0.0f || w->y1 - w->y0 <= 0.0f)
        return;
    if (t && w->slice > 0.0f) {
        emit_nine_slice(ctx, w, t, color);
        return;
    }
    if (t) {
        emit_quad(ctx, w->x0, w->y0, w->x1, w->y1, 0.0f, 0.0f, (float)t->width, (float)t->height, color,
                  PVKG_QUAD_KIND_TEXTURE, w->texture);
        return;
    }
    /* Without a texture an image is nothing and a panel is its flat color. */
    if (w->kind == PVKG_WIDGET_KIND_IMAGE || color[3] <= 0.0f)
        return;
    emit_quad(ctx, w->x0, w->y0, w->x1, w->y1, 0.0f, 0.0f, 0.0f, 0.0f, color, PVKG_QUAD_KIND_SOLID, -1);
}

static int supported(uint32_t cp)
{
    return (cp >= 0x20u && cp <= 0x7Eu) || (cp >= 0xA0u && cp <= 0xFFu) || cp == '\n';
}

/* One UTF-8 codepoint; anything but Basic Latin, Latin-1 Supplement and a newline comes out as '?'. */
static uint32_t decode(const char *text, uint32_t length, uint32_t *offset)
{
    uint32_t first, cp, count, i;

    if (*offset >= length)
        return 0;
    first = (uint8_t)text[(*offset)++];
    if (first < 0x80u)
        return supported(first) ? first : FONT_FALLBACK;
    if ((first & 0xE0u) == 0xC0u) {
        cp = first & 0x1Fu;
        count = 1;
        if (cp < 2u)
            return FONT_FALLBACK;
    } else if ((first & 0xF0u) == 0xE0u) {
        cp = first & 0x0Fu;
        count = 2;
    } else if ((first & 0xF8u) == 0xF0u) {
        cp = first & 0x07u;
        count = 3;
    } else {
        return FONT_FALLBACK;
    }
    for (i = 0; i < count; i++) {
        uint32_t next;
        if (*offset >= length)
            return FONT_FALLBACK;
        next = (uint8_t)text[*offset];
        if ((next & 0xC0u) != 0x80u)
            return FONT_FALLBACK;
        (*offset)++;
        cp = (cp << 6) | (next & 0x3Fu);
    }
    if ((count == 2 && cp < 0x800u) || (count == 3 && cp < 0x10000u) || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
        return FONT_FALLBACK;
    return supported(cp) ? cp : FONT_FALLBACK;
}

static const FontGlyph *find_glyph(const FontSize *z, uint32_t cp)
{
    uint32_t i;

    for (i = 0; i < z->glyphCount; i++)
        if (z->glyphs[i].codepoint == cp)
            return &z->glyphs[i];
    return cp != FONT_FALLBACK ? find_glyph(z, FONT_FALLBACK) : NULL;
}

static float find_kerning(const FontSize *z, uint32_t left, uint32_t right)
{
    uint32_t i;

    for (i = 0; i < z->kerningCount; i++)
        if (z->kerning[i].left == left && z->kerning[i].right == right)
            return z->kerning[i].advance;
    return 0.0f;
}

/* Width of the codepoints of text[start, end) set after the codepoint previous. */
static float measure(const FontSize *z, const char *text, uint32_t start, uint32_t end, int whitespace, uint32_t previous)
{
    float width = 0.0f;

    while (start < end) {
        uint32_t cp = decode(text, end, &start);
        const FontGlyph *g;
        if (whitespace)
            cp = ' ';
        if (!(g = find_glyph(z, cp)))
            continue;
        width += find_kerning(z, previous, cp) + g->advance;
        previous = cp;
    }
    return width;
}

/* Lays the text out from the left and the top and reports the block's size. */
/* With place set, also adds a quad per glyph, the block's top left at (ox, oy). */
static void layout_text(PvkgContext ctx, const FontSize *z, const char *text, float maxWidth, int place, float ox, float oy,
                        const float *color, int32_t font, float *blockWidth, float *blockHeight)
{
    const uint32_t length = (uint32_t)strlen(text);
    uint32_t offset = 0, previous = 0, lines = 1, glyphs = 0;
    float penX = 0.0f, penY = z->ascent, widest = 0.0f;
    int lineHasGlyph = 0;

#define NEW_LINE()                        \
    do {                                  \
        if (penX > widest)                \
            widest = penX;                \
        penX = 0.0f;                      \
        penY += z->lineHeight;            \
        previous = 0;                     \
        lineHasGlyph = 0;                 \
        lines++;                          \
    } while (0)

    while (offset < length && offset < PVKG_MAX_TEXT && glyphs < PVKG_MAX_GLYPHS) {
        uint32_t start = offset, end, cp = decode(text, length, &offset);
        int whitespace;
        float tokenWidth;

        if (cp == '\n') {
            NEW_LINE();
            continue;
        }
        /* A token: a run of spaces and tabs, or a run of anything else. */
        whitespace = cp == ' ' || cp == '\t';
        end = offset;
        while (end < length && end < PVKG_MAX_TEXT) {
            uint32_t saved = end, next = decode(text, length, &end);
            if (next == '\n' || (next == ' ' || next == '\t') != whitespace) {
                end = saved;
                break;
            }
        }
        offset = end;

        /* A word that does not fit the line starts the next one; spaces at a line's start are dropped. */
        tokenWidth = measure(z, text, start, end, whitespace, previous);
        if (maxWidth > 0.0f && lineHasGlyph && !whitespace && penX + tokenWidth > maxWidth)
            NEW_LINE();
        if (whitespace && !lineHasGlyph)
            continue;

        while (start < end && glyphs < PVKG_MAX_GLYPHS) {
            const FontGlyph *g;
            float kern;

            cp = decode(text, end, &start);
            if (whitespace)
                cp = ' ';
            if (!(g = find_glyph(z, cp)))
                continue;
            kern = find_kerning(z, previous, cp);
            /* A word wider than the line breaks between two of its glyphs. */
            if (maxWidth > 0.0f && lineHasGlyph && !whitespace && penX + kern + g->advance > maxWidth)
                NEW_LINE();
            penX += find_kerning(z, previous, cp);
            if (cp != ' ') {
                /* Whole pixels, so a texel of the atlas lands on one pixel. */
                float x = floorf(ox + penX + g->bearingX + 0.5f), y = floorf(oy + penY - g->bearingY + 0.5f);
                if (place && g->width > 0.0f)
                    emit_quad(ctx, x, y, x + g->width, y + g->height, g->u0, g->v0, g->u1, g->v1, color,
                              PVKG_QUAD_KIND_GLYPH, font);
                glyphs++;
                lineHasGlyph = 1;
            }
            penX += g->advance;
            previous = cp;
        }
    }
#undef NEW_LINE
    *blockWidth  = penX > widest ? penX : widest;
    *blockHeight = (float)lines * z->lineHeight;
}

static void emit_text(PvkgContext ctx, const Widget *w, const float *color)
{
    const Font *font = &ctx->fonts[w->font];
    const FontSize *z = &font->sizes[0];
    const char *text = ctx->textPool + w->textOffset;
    float maxWidth = w->wrap ? w->x1 - w->x0 : 0.0f, width, height, ox = w->x0, oy = w->y0;
    uint32_t i;

    /* A font whose upload is not recorded yet is not drawn. */
    if (font->atlas.state == TEXTURE_PENDING)
        return;
    /* The baked size nearest the widget's font size; the smaller of two equally near. */
    for (i = 1; i < font->sizeCount; i++)
        if (fabsf(font->sizes[i].pixelSize - w->fontSize) < fabsf(z->pixelSize - w->fontSize))
            z = &font->sizes[i];

    /* The block is measured from the left and the top, then moved as a whole. */
    layout_text(ctx, z, text, maxWidth, 0, 0.0f, 0.0f, color, w->font, &width, &height);
    if (w->alignH == PVKG_ALIGN_CENTER)
        ox = (w->x0 + w->x1) * 0.5f - width * 0.5f;
    else if (w->alignH == PVKG_ALIGN_RIGHT)
        ox = w->x1 - width;
    if (w->alignV == PVKG_ALIGN_MIDDLE)
        oy = (w->y0 + w->y1) * 0.5f - height * 0.5f;
    else if (w->alignV == PVKG_ALIGN_BOTTOM)
        oy = w->y1 - height;
    layout_text(ctx, z, text, maxWidth, 1, ox, oy, color, w->font, &width, &height);
}

static void emit_widget(PvkgContext ctx, int index)
{
    const Widget *w = &ctx->widgets[index];
    int ci;

    /* A hidden widget takes its whole subtree with it. */
    if (!w->visible)
        return;
    if (index != ROOT) {
        /* The focused widget draws in its focus colors. */
        int focused = w->focusable && ctx->focus == index;
        const float *color = focused ? w->focusColor : w->color;

        /* A label is its text alone, in the widget's color; text over a background takes the text color. */
        if (w->kind != PVKG_WIDGET_KIND_LABEL)
            emit_background(ctx, w, color);
        if (w->kind != PVKG_WIDGET_KIND_IMAGE && w->textOffset >= 0 && w->font >= 0)
            emit_text(ctx, w, w->kind == PVKG_WIDGET_KIND_LABEL ? color : focused ? w->focusTextColor : w->textColor);
    }
    for (ci = w->firstChild; ci >= 0; ci = ctx->widgets[ci].nextSibling)
        emit_widget(ctx, ci);
}

/* Merges runs of adjacent quads with one kind, texture and color; order is kept. */
static void build_batches(PvkgContext ctx)
{
    PvkgBatch *last = NULL;
    uint32_t i;

    for (i = 0; i < ctx->drawList.quadCount; i++) {
        const PvkgQuad *q = &ctx->quads[i];
        if (last && last->kind == q->kind && last->textureId == q->textureId
            && !memcmp(last->rgba, q->rgba, sizeof(q->rgba))) {
            last->count++;
            continue;
        }
        last = &ctx->batches[ctx->drawList.batchCount++];
        last->first     = i;
        last->count     = 1;
        last->kind      = q->kind;
        last->textureId = q->textureId;
        memcpy(last->rgba, q->rgba, sizeof(last->rgba));
    }
}

const PvkgDrawList *pvkgEmit(PvkgContext ctx)
{
    if (!ctx)
        return NULL;
    ctx->drawList.quads      = ctx->quads;
    ctx->drawList.quadCount  = 0;
    ctx->drawList.batches    = ctx->batches;
    ctx->drawList.batchCount = 0;
    solve(ctx);
    emit_widget(ctx, ROOT);
    build_batches(ctx);
    return &ctx->drawList;
}

/* Pixels to clip space; both corners carry the color, the GS uses the second. */
static void write_vertices(PvkgContext ctx, Vertex *v)
{
    VertexUV *t = (VertexUV *)(v + (size_t)ctx->maxQuads * 2);
    const float sx = 2.0f / (float)ctx->width, sy = 2.0f / (float)ctx->height;
    uint32_t i, k;

    for (i = 0; i < ctx->drawList.quadCount; i++) {
        const PvkgQuad *q = &ctx->quads[i];
        float corner[2][2] = { { q->x0, q->y0 }, { q->x1, q->y1 } };
        float uv[2][2] = { { q->u0, q->v0 }, { q->u1, q->v1 } };
        /* GS modulate is texel x color / 0x80: color 1.0 must reach the GS as 0x80 to leave a texel as is. */
        float scale = q->kind != PVKG_QUAD_KIND_SOLID ? 128.0f / 255.0f : 1.0f;
        for (k = 0; k < 2; k++, v++, t++) {
            t->uv[0] = uv[k][0];
            t->uv[1] = uv[k][1];
            t->uv[2] = t->uv[3] = 0.0f;
            v->pos[0] = corner[k][0] * sx - 1.0f;
            v->pos[1] = corner[k][1] * sy - 1.0f;
            v->pos[2] = 0.0f;
            v->pos[3] = 1.0f;
            v->color[0] = q->rgba[0] * scale;
            v->color[1] = q->rgba[1] * scale;
            v->color[2] = q->rgba[2] * scale;
            v->color[3] = q->rgba[3];
        }
    }
}

PvkResult pvkgRecord(PvkgContext ctx, PvkCommandBuffer cmd)
{
    PvkCommandBufferInheritanceInfo inheritance;
    PvkCommandBufferBeginInfo begin;
    PvkPipeline bound = NULL;
    PvkBuffer buffers[2];
    size_t offsets[2];
    void *mapped;
    PvkResult res;
    uint32_t i;

    if (!ctx || !cmd)
        return PVK_ERROR_VALIDATION_FAILED;
    buffers[0] = buffers[1] = ctx->vertexBuffer;
    offsets[0] = 0;
    offsets[1] = (size_t)ctx->maxQuads * 2 * sizeof(Vertex);
    /* Nothing changed since cmd was recorded: its recording still draws the GUI. */
    if (!ctx->recordDirty && ctx->recorded == cmd)
        return PVK_SUCCESS;
    ctx->recorded = NULL;
    pvkgEmit(ctx);
    if ((res = pvkMapMemory(ctx->device, ctx->vertexMemory, 0, PVK_WHOLE_SIZE, &mapped)) != PVK_SUCCESS)
        return res;
    write_vertices(ctx, (Vertex *)mapped);
    pvkUnmapMemory(ctx->device, ctx->vertexMemory);

    inheritance.depthAttachmentFormat   = ctx->depthFormat;
    inheritance.stencilAttachmentFormat = ctx->stencilFormat;
    begin.flags           = PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
    begin.inheritanceInfo = &inheritance;
    if ((res = pvkBeginCommandBuffer(cmd, &begin)) != PVK_SUCCESS)
        return res;
    for (i = 0; i < ctx->drawList.batchCount; i++) {
        const PvkgBatch *b = &ctx->batches[i];
        int textured = b->kind != PVKG_QUAD_KIND_SOLID;
        PvkPipeline pipeline = textured ? ctx->imagePipeline : ctx->solidPipeline;
        if (pipeline != bound) {
            pvkCmdBindPipeline(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            pvkCmdBindVertexBuffers(cmd, 0, textured ? 2 : 1, buffers, offsets);
            bound = pipeline;
        }
        /* A glyph batch samples its font's atlas, a texture batch its texture. */
        if (textured)
            pvkCmdBindDescriptorSets(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, ctx->imageLayout, 0, 1,
                                     b->kind == PVKG_QUAD_KIND_GLYPH ? &ctx->fonts[b->textureId].atlas.set
                                                                     : &ctx->textures[b->textureId].set, 0, NULL);
        pvkCmdDraw(cmd, 2 * b->count, 1, 2 * b->first, 0);
    }
    if ((res = pvkEndCommandBuffer(cmd)) != PVK_SUCCESS)
        return res;
    ctx->recorded    = cmd;
    ctx->recordDirty = 0;
    return PVK_SUCCESS;
}
