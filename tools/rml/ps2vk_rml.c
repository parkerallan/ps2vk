/* ps2vk retained mode GUI library: widget tree, draw list and its recording. */
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "ps2vk.h"

#include "build/ps2vk_rml_solid_vert.c"
#include "build/ps2vk_rml_solid_frag.c"

#define ROOT 0

typedef struct Widget {
    uint32_t generation;
    int32_t  alive;
    int32_t  kind;
    int32_t  parent, firstChild, lastChild, nextSibling;
    int32_t  anchor;
    int32_t  visible;
    float    x, y, w, h;
    float    color[4];
    float    x0, y0, x1, y1; /* solved, framebuffer pixels */
} Widget;

/* Clip-space position, then RGBA; 2 per quad. */
typedef struct Vertex {
    float pos[4];
    float color[4];
} Vertex;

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
    PvkCommandBuffer  recorded; /* holds the current recording, or NULL */
    PvkgQuad         *quads;
    PvkgBatch        *batches;
    PvkgDrawList      drawList;
    PvkShaderModule   solidVs, solidFs;
    PvkPipelineLayout layout;
    PvkPipeline       solidPipeline;
    PvkBuffer         vertexBuffer;
    PvkDeviceMemory   vertexMemory;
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
    w->color[0] = w->color[1] = w->color[2] = w->color[3] = 1.0f;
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
static int depth_of(PvkgContext ctx, int index)
{
    int depth = 0;
    while (index > ROOT && depth <= PVKG_MAX_DEPTH) {
        index = ctx->widgets[index].parent;
        depth++;
    }
    return depth;
}

static PvkResult create_pipeline(PvkgContext ctx)
{
    PvkShaderModuleCreateInfo vsInfo = {
        .sType = PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = size_pvkg_solid_vert, .pCode = (const uint32_t *)pvkg_solid_vert,
    };
    PvkShaderModuleCreateInfo fsInfo = {
        .sType = PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = size_pvkg_solid_frag, .pCode = (const uint32_t *)pvkg_solid_frag,
    };
    PvkPipelineLayoutCreateInfo layoutInfo = { 0 };
    PvkVertexInputBinding binding = { .binding = 0, .stride = sizeof(Vertex) };
    PvkVertexInputAttribute attributes[] = {
        { .location = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
        { .location = 1, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 16 },
    };
    PvkResult res;

    if ((res = pvkCreateShaderModule(ctx->device, &vsInfo, &ctx->solidVs)) != PVK_SUCCESS)
        return res;
    if ((res = pvkCreateShaderModule(ctx->device, &fsInfo, &ctx->solidFs)) != PVK_SUCCESS)
        return res;
    if ((res = pvkCreatePipelineLayout(ctx->device, &layoutInfo, &ctx->layout)) != PVK_SUCCESS)
        return res;

    PvkPipelineShaderStageCreateInfo stages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = ctx->solidVs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = ctx->solidFs, .name = "main" },
    };
    PvkGraphicsPipelineCreateInfo info = {
        .stageCount     = 2,
        .stages         = stages,
        .layout         = ctx->layout,
        .bindingCount   = 1,
        .bindings       = &binding,
        .attributeCount = 2,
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
    return pvkCreateGraphicsPipeline(ctx->device, NULL, &info, &ctx->solidPipeline);
}

static PvkResult create_vertex_buffer(PvkgContext ctx, PvkPhysicalDevice physicalDevice)
{
    PvkBufferCreateInfo bufferInfo = { .size = (size_t)ctx->maxQuads * 2 * sizeof(Vertex) };
    PvkPhysicalDeviceMemoryProperties memory;
    PvkMemoryRequirements req;
    PvkMemoryAllocateInfo allocInfo = { 0 };
    PvkResult res;
    uint32_t i;

    if ((res = pvkCreateBuffer(ctx->device, &bufferInfo, &ctx->vertexBuffer)) != PVK_SUCCESS)
        return res;
    pvkGetBufferMemoryRequirements(ctx->device, ctx->vertexBuffer, &req);
    pvkGetPhysicalDeviceMemoryProperties(physicalDevice, &memory);
    for (i = 0; i < memory.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i))
            && (memory.memoryTypes[i].propertyFlags & PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
            break;
    if (i == memory.memoryTypeCount)
        return PVK_ERROR_FEATURE_NOT_PRESENT;
    allocInfo.allocationSize  = req.size;
    allocInfo.memoryTypeIndex = i;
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
    if (!ctx->widgets || !ctx->quads || !ctx->batches || !ctx->freeSlots) {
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

    if ((res = create_pipeline(ctx)) != PVK_SUCCESS
        || (res = create_vertex_buffer(ctx, info->physicalDevice)) != PVK_SUCCESS) {
        pvkgDestroyContext(device, ctx);
        return res;
    }
    *context = ctx;
    return PVK_SUCCESS;
}

void pvkgDestroyContext(PvkDevice device, PvkgContext ctx)
{
    if (!ctx)
        return;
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
    free(ctx);
}

PvkgHandle pvkgCreateWidget(PvkgContext ctx, PvkgWidgetKind kind, PvkgHandle parent)
{
    PvkgHandle handle;
    Widget *w, *p;
    int parentIndex, index;

    if (!ctx || kind != PVKG_WIDGET_KIND_PANEL)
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

/* The anchor's point on the parent and on the child coincide, then the child moves by (x, y). */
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

static void emit_background(PvkgContext ctx, const Widget *w, const float *color)
{
    PvkgQuad *q;

    if (w->x1 - w->x0 <= 0.0f || w->y1 - w->y0 <= 0.0f || color[3] <= 0.0f)
        return;
    if (ctx->drawList.quadCount >= ctx->maxQuads)
        return;
    q = &ctx->quads[ctx->drawList.quadCount++];
    q->x0 = w->x0; q->y0 = w->y0;
    q->x1 = w->x1; q->y1 = w->y1;
    q->u0 = 0.0f;  q->v0 = 0.0f;
    q->u1 = 1.0f;  q->v1 = 1.0f;
    memcpy(q->rgba, color, sizeof(q->rgba));
    q->kind      = PVKG_QUAD_KIND_SOLID;
    q->textureId = -1;
}

/* Depth first: a parent before its children, siblings in creation order. */
static void emit_widget(PvkgContext ctx, int index)
{
    const Widget *w = &ctx->widgets[index];
    int ci;

    /* A hidden widget takes its whole subtree with it. */
    if (!w->visible)
        return;
    if (index != ROOT)
        emit_background(ctx, w, w->color);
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
    const float sx = 2.0f / (float)ctx->width, sy = 2.0f / (float)ctx->height;
    uint32_t i, k;

    for (i = 0; i < ctx->drawList.quadCount; i++) {
        const PvkgQuad *q = &ctx->quads[i];
        float corner[2][2] = { { q->x0, q->y0 }, { q->x1, q->y1 } };
        for (k = 0; k < 2; k++, v++) {
            v->pos[0] = corner[k][0] * sx - 1.0f;
            v->pos[1] = corner[k][1] * sy - 1.0f;
            v->pos[2] = 0.0f;
            v->pos[3] = 1.0f;
            memcpy(v->color, q->rgba, sizeof(v->color));
        }
    }
}

PvkResult pvkgRecord(PvkgContext ctx, PvkCommandBuffer cmd)
{
    PvkCommandBufferInheritanceInfo inheritance;
    PvkCommandBufferBeginInfo begin;
    size_t offset = 0;
    void *mapped;
    PvkResult res;
    uint32_t i;

    if (!ctx || !cmd)
        return PVK_ERROR_VALIDATION_FAILED;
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
    if (ctx->drawList.batchCount) {
        pvkCmdBindPipeline(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, ctx->solidPipeline);
        pvkCmdBindVertexBuffers(cmd, 0, 1, &ctx->vertexBuffer, &offset);
        for (i = 0; i < ctx->drawList.batchCount; i++) {
            const PvkgBatch *b = &ctx->batches[i];
            pvkCmdDraw(cmd, 2 * b->count, 1, 2 * b->first, 0);
        }
    }
    if ((res = pvkEndCommandBuffer(cmd)) != PVK_SUCCESS)
        return res;
    ctx->recorded    = cmd;
    ctx->recordDirty = 0;
    return PVK_SUCCESS;
}
