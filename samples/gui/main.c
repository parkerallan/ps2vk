/* ps2vk gui sample: an equipment menu built from the GUI library and driven by pad 1 through libpad. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <libpad.h>
#include <loadfile.h>
#include <sifrpc.h>

#include "ps2vk.h"

#define WIDTH  640
#define HEIGHT 448

#define FONT_FILE     "host:build/font.pvf"
#define WINDOW_FILE   "host:assets/window.png"
#define CURSOR_FILE   "host:assets/cursor.png"
#define ARROW_FILE    "host:assets/arrow.png"
#define PORTRAIT_FILE "host:assets/portrait.png"

#define SLOT_COUNT 4
#define ITEM_COUNT 9
#define STAT_COUNT 5

#define CHECK(call)                                                       \
    do {                                                                  \
        PvkResult res_ = (call);                                          \
        if (res_ != PVK_SUCCESS) {                                        \
            printf("gui: %s failed (%d)\n", #call, (int)res_);            \
            return 1;                                                     \
        }                                                                 \
    } while (0)

typedef struct Item {
    const char *name;
    int         slot;              /* the slot the item fits */
    int         bonus[STAT_COUNT];
} Item;

static const char *const slotNames[SLOT_COUNT] = { "R-hand", "L-hand", "Head", "Body" };
static const char *const slotIcons[SLOT_COUNT] = {
    "host:assets/weapon.png", "host:assets/shield.png", "host:assets/helm.png", "host:assets/armor.png",
};
static const char *const statNames[STAT_COUNT] = { "Power", "Guard", "Magic", "Speed", "Luck" };
static const int baseStats[STAT_COUNT] = { 12, 9, 10, 11, 8 };

static const Item items[ITEM_COUNT] = {
    { "Tin Saber", 0, { 6, 0, 0, 0, 0 } },    { "Oak Staff", 0, { 2, 0, 7, 0, 0 } },
    { "Glass Fang", 0, { 11, -2, 0, 2, 0 } }, { "Pot Lid", 1, { 0, 3, 0, 0, 1 } },
    { "Kite Guard", 1, { 0, 8, 0, -2, 0 } },  { "Felt Cap", 2, { 0, 1, 2, 0, 0 } },
    { "Iron Dome", 2, { 0, 5, 0, -1, 0 } },   { "Wool Coat", 3, { 0, 2, 1, 0, 0 } },
    { "Scale Vest", 3, { 0, 7, 0, -1, 2 } },
};

static const PvkgHandle NONE = { -1, 0 };

static PvkgHandle slotButtons[SLOT_COUNT], itemButtons[ITEM_COUNT];
static PvkgHandle statOld[STAT_COUNT], statNew[STAT_COUNT];
static PvkgHandle cursor, slotMark;
static int equipped[SLOT_COUNT] = { 0, 3, 5, 7 };
static int choosing;     /* 0: the focus is in the slot list; 1: in the item list */
static int chosenSlot;
static char padBuffer[256] __attribute__((aligned(64)));

static PvkgHandle window(PvkgContext ctx, float x, float y, float w, float h)
{
    PvkgHandle p = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_PANEL, NONE);

    pvkgSetPos(ctx, p, x, y);
    pvkgSetSize(ctx, p, w, h);
    pvkgSetColor(ctx, p, 1.0f, 1.0f, 1.0f, 1.0f);
    pvkgSetTexture(ctx, p, WINDOW_FILE, PVK_FORMAT_CT32, PVK_FORMAT_UNDEFINED);
    pvkgSetSlice(ctx, p, 8.0f);
    return p;
}

static PvkgHandle label(PvkgContext ctx, PvkgHandle parent, float x, float y, float w, float h, PvkgAlignH align,
                        const char *text)
{
    PvkgHandle l = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_LABEL, parent);

    pvkgSetPos(ctx, l, x, y);
    pvkgSetSize(ctx, l, w, h);
    pvkgSetFont(ctx, l, FONT_FILE);
    pvkgSetFontSize(ctx, l, 16.0f);
    pvkgSetAlign(ctx, l, align, PVKG_ALIGN_MIDDLE);
    pvkgSetText(ctx, l, text);
    return l;
}

/* A list row: text with no background; the hand cursor marks the row that has the focus. */
static PvkgHandle row(PvkgContext ctx, PvkgHandle parent, float x, float y, float w, float h)
{
    PvkgHandle b = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_BUTTON, parent);

    pvkgSetPos(ctx, b, x, y);
    pvkgSetSize(ctx, b, w, h);
    pvkgSetColor(ctx, b, 0.0f, 0.0f, 0.0f, 0.0f);
    pvkgSetFocusColor(ctx, b, 0.0f, 0.0f, 0.0f, 0.0f);
    pvkgSetFont(ctx, b, FONT_FILE);
    pvkgSetFontSize(ctx, b, 16.0f);
    pvkgSetAlign(ctx, b, PVKG_ALIGN_LEFT, PVKG_ALIGN_MIDDLE);
    return b;
}

static PvkgHandle image(PvkgContext ctx, PvkgHandle parent, float x, float y, float size, const char *path)
{
    PvkgHandle i = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_IMAGE, parent);

    pvkgSetPos(ctx, i, x, y);
    pvkgSetSize(ctx, i, size, size);
    pvkgSetColor(ctx, i, 1.0f, 1.0f, 1.0f, 1.0f);
    pvkgSetTexture(ctx, i, path, PVK_FORMAT_CT32, PVK_FORMAT_UNDEFINED);
    return i;
}

static void build(PvkgContext ctx)
{
    PvkgHandle slots = window(ctx, 24, 44, 592, 160);
    PvkgHandle list = window(ctx, 24, 208, 592, 228);
    /* Created after the slot window, so the title box draws over the window's corner. */
    PvkgHandle title = window(ctx, 448, 12, 168, 48);
    PvkgHandle l;
    int i;

    l = label(ctx, title, 0, 0, 168, 48, PVKG_ALIGN_CENTER, "EQUIP");
    pvkgSetColor(ctx, l, 0.35f, 0.9f, 0.95f, 1.0f);

    for (i = 0; i < SLOT_COUNT; i++) {
        float y = 44.0f + 26.0f * (float)i;

        l = label(ctx, slots, 20, y, 112, 24, PVKG_ALIGN_LEFT, slotNames[i]);
        pvkgSetColor(ctx, l, 0.35f, 0.9f, 0.95f, 1.0f);
        image(ctx, slots, 148, y + 4.0f, 16, slotIcons[i]);
        slotButtons[i] = row(ctx, slots, 168, y, 256, 24);
    }
    /* The portrait is a 64x64 PNG with a palette: a T8 texture and its color table, drawn at twice its size. */
    l = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_IMAGE, slots);
    pvkgSetPos(ctx, l, 448, 22);
    pvkgSetSize(ctx, l, 128, 128);
    pvkgSetColor(ctx, l, 1.0f, 1.0f, 1.0f, 1.0f);
    pvkgSetTexture(ctx, l, PORTRAIT_FILE, PVK_FORMAT_T8, PVK_FORMAT_CT32);
    label(ctx, slots, 368, 122, 72, 24, PVKG_ALIGN_RIGHT, "park");

    /* A stat shares its row with the item of the same number. */
    for (i = 0; i < ITEM_COUNT; i++) {
        float y = 12.0f + 22.0f * (float)i;

        image(ctx, list, 20, y + 3.0f, 16, slotIcons[items[i].slot]);
        itemButtons[i] = row(ctx, list, 40, y, 240, 22);
        pvkgSetText(ctx, itemButtons[i], items[i].name);
        pvkgSetFocusable(ctx, itemButtons[i], 0);
        if (i >= STAT_COUNT)
            continue;
        l = label(ctx, list, 320, y, 112, 22, PVKG_ALIGN_LEFT, statNames[i]);
        pvkgSetColor(ctx, l, 0.35f, 0.9f, 0.95f, 1.0f);
        statOld[i] = label(ctx, list, 432, y, 48, 22, PVKG_ALIGN_RIGHT, "");
        image(ctx, list, 486, y + 3.0f, 16, ARROW_FILE);
        statNew[i] = label(ctx, list, 508, y, 48, 22, PVKG_ALIGN_RIGHT, "");
    }
    /* Created last, so both hands draw over the windows. */
    slotMark = image(ctx, NONE, 0, 0, 32, CURSOR_FILE);
    pvkgSetVisible(ctx, slotMark, 0);
    cursor = image(ctx, NONE, 0, 0, 32, CURSOR_FILE);
    pvkgSetVisible(ctx, cursor, 0);
}

static int same(PvkgHandle a, PvkgHandle b)
{
    return a.index == b.index && a.generation == b.generation;
}

static int find(const PvkgHandle *list, int count, PvkgHandle h)
{
    int i;

    for (i = 0; i < count; i++)
        if (same(list[i], h))
            return i;
    return -1;
}

static void stats_with(int slot, int item, int out[STAT_COUNT])
{
    int s, k;

    for (k = 0; k < STAT_COUNT; k++) {
        out[k] = baseStats[k];
        for (s = 0; s < SLOT_COUNT; s++)
            out[k] += items[s == slot ? item : equipped[s]].bonus[k];
    }
}

static void point_at(PvkgContext ctx, PvkgHandle mark, PvkgHandle target)
{
    PvkgRect r = pvkgGetRect(ctx, target);

    /* The hand straddles the window's left edge, its finger level with the row. */
    pvkgSetPos(ctx, mark, 10.0f, (r.y0 + r.y1) * 0.5f - 8.0f);
    pvkgSetVisible(ctx, mark, 1);
}

/* Brings every text, color and cursor in line with the focus and the equipped items. */
static void refresh(PvkgContext ctx)
{
    PvkgHandle focus = pvkgGetFocus(ctx);
    int slot = choosing ? chosenSlot : find(slotButtons, SLOT_COUNT, focus);
    int item = choosing ? find(itemButtons, ITEM_COUNT, focus) : -1;
    int now[STAT_COUNT], then[STAT_COUNT], i;
    char text[8];

    for (i = 0; i < SLOT_COUNT; i++)
        pvkgSetText(ctx, slotButtons[i], items[equipped[i]].name);
    /* Items that do not fit the slot are gray. */
    for (i = 0; i < ITEM_COUNT; i++) {
        if (slot < 0 || items[i].slot == slot)
            pvkgSetTextColor(ctx, itemButtons[i], 1.0f, 1.0f, 1.0f, 1.0f);
        else
            pvkgSetTextColor(ctx, itemButtons[i], 0.4f, 0.45f, 0.62f, 1.0f);
    }

    stats_with(-1, 0, now);
    stats_with(item >= 0 ? chosenSlot : -1, item >= 0 ? item : 0, then);
    for (i = 0; i < STAT_COUNT; i++) {
        sprintf(text, "%d", now[i]);
        pvkgSetText(ctx, statOld[i], text);
        sprintf(text, "%d", then[i]);
        pvkgSetText(ctx, statNew[i], text);
        if (then[i] > now[i])
            pvkgSetColor(ctx, statNew[i], 1.0f, 0.84f, 0.36f, 1.0f);
        else if (then[i] < now[i])
            pvkgSetColor(ctx, statNew[i], 0.5f, 0.55f, 0.7f, 1.0f);
        else
            pvkgSetColor(ctx, statNew[i], 1.0f, 1.0f, 1.0f, 1.0f);
    }

    if (focus.index >= 0)
        point_at(ctx, cursor, focus);
    else
        pvkgSetVisible(ctx, cursor, 0);
    if (choosing)
        point_at(ctx, slotMark, slotButtons[chosenSlot]);
    else
        pvkgSetVisible(ctx, slotMark, 0);
}

/* Moves the focus between the two lists: only the list in use is focusable. */
static void choose(PvkgContext ctx, int on, int slot)
{
    int i;

    choosing = on;
    chosenSlot = slot;
    for (i = 0; i < SLOT_COUNT; i++)
        pvkgSetFocusable(ctx, slotButtons[i], !on);
    for (i = 0; i < ITEM_COUNT; i++) {
        pvkgSetFocusable(ctx, itemButtons[i], on);
        pvkgSetEnabled(ctx, itemButtons[i], items[i].slot == slot);
    }
    pvkgSetFocus(ctx, on ? itemButtons[equipped[slot]] : slotButtons[slot]);
}

static void on_event(PvkgContext ctx, const PvkgEvent *e)
{
    int slot = find(slotButtons, SLOT_COUNT, e->widget);
    int item = find(itemButtons, ITEM_COUNT, e->widget);

    if (e->type == PVKG_EVENT_TYPE_CONFIRM && !choosing && slot >= 0) {
        choose(ctx, 1, slot);
    } else if (e->type == PVKG_EVENT_TYPE_CONFIRM && choosing && item >= 0) {
        equipped[chosenSlot] = item;
        choose(ctx, 0, chosenSlot);
    } else if (e->type == PVKG_EVENT_TYPE_CANCEL && choosing) {
        choose(ctx, 0, chosenSlot);
    }
}

static void wait_pad(void)
{
    int state = 0, tries;

    for (tries = 0; tries < 400000 && state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1; tries++)
        state = padGetState(0, 0);
}

/* Opens pad 1 with libpad and switches the pad to analog mode, so the left stick counts. */
static int open_pad(void)
{
    SifInitRpc(0);
    if (SifLoadModule("rom0:SIO2MAN", 0, NULL) < 0 || SifLoadModule("rom0:PADMAN", 0, NULL) < 0)
        return 0;
    if (padInit(0) != 1 || !padPortOpen(0, 0, padBuffer))
        return 0;
    wait_pad();
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
    wait_pad();
    return 1;
}

int main(void)
{
    PvkInstance instance;
    PvkPhysicalDevice physicalDevice;
    uint32_t physicalDeviceCount = 1;
    PvkDevice device;
    PvkQueue queue;
    PvkSwapchain swapchain;
    PvkImage images[2];
    PvkImageView views[2];
    uint32_t imageCount = 2;
    PvkCommandPool commandPool, guiPool;
    PvkCommandBuffer cmd, guiCmd;
    PvkFence fence;
    PvkSemaphore imageAvailable, renderDone;
    PvkgContext ctx;
    clock_t last = 0;
    int padOpen;

    PvkInstanceCreateInfo instanceInfo = { .applicationName = "gui" };
    CHECK(pvkCreateInstance(&instanceInfo, &instance));
    CHECK(pvkEnumeratePhysicalDevices(instance, &physicalDeviceCount, &physicalDevice));
    PvkDeviceQueueCreateInfo queueInfo = { .queueFamilyIndex = 0, .queueCount = 1 };
    PvkDeviceCreateInfo deviceInfo = {
        .sType = PVK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .queueCreateInfos = &queueInfo,
    };
    CHECK(pvkCreateDevice(physicalDevice, &deviceInfo, &device));
    pvkGetDeviceQueue(device, 0, 0, &queue);

    PvkSwapchainCreateInfo swapchainInfo = {
        .width = WIDTH, .height = HEIGHT, .format = PVK_FORMAT_CT32, .imageCount = 2,
        .imageUsage  = PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = PVK_PRESENT_MODE_FIFO,
        .displayMode = PVK_DISPLAY_MODE_NTSC,
    };
    CHECK(pvkCreateSwapchain(device, &swapchainInfo, &swapchain));
    CHECK(pvkGetSwapchainImages(device, swapchain, &imageCount, images));
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkImageViewCreateInfo viewInfo = { .image = images[i], .levelCount = 1 };
        CHECK(pvkCreateImageView(device, &viewInfo, &views[i]));
    }

    /* Confirm and cancel are libpad button bits; the GUI draws with no depth or stencil attachment. */
    PvkgContextCreateInfo guiInfo = {
        .physicalDevice = physicalDevice, .width = WIDTH, .height = HEIGHT,
        .maxWidgets = 64, .maxQuads = 512, .maxTextures = 8, .maxFonts = 1, .textPoolSize = 1024,
        .maxEvents = 8, .confirmButtons = PAD_CROSS, .cancelButtons = PAD_CIRCLE,
        .depthAttachmentFormat = PVK_FORMAT_UNDEFINED, .stencilAttachmentFormat = PVK_FORMAT_UNDEFINED,
    };
    CHECK(pvkgCreateContext(device, &guiInfo, &ctx));
    build(ctx);
    pvkgSetFocus(ctx, slotButtons[0]);
    refresh(ctx);
    padOpen = open_pad();
    if (!padOpen)
        printf("gui: pad 1 did not open\n");

    PvkCommandPoolCreateInfo commandPoolInfo = { .flags = PVK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &commandPool));
    PvkCommandBufferAllocateInfo cmdInfo = {
        .commandPool = commandPool, .level = PVK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, &cmd));
    /* The GUI's secondary command buffer has a pool of its own, so a re-recording reuses the pool's space. */
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &guiPool));
    PvkCommandBufferAllocateInfo guiCmdInfo = {
        .commandPool = guiPool, .level = PVK_COMMAND_BUFFER_LEVEL_SECONDARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &guiCmdInfo, &guiCmd));
    CHECK(pvkCreateFence(device, NULL, &fence));
    CHECK(pvkCreateSemaphore(device, NULL, &imageAvailable));
    CHECK(pvkCreateSemaphore(device, NULL, &renderDone));
    PvkCommandBufferBeginInfo beginInfo = { .flags = 0 };

    for (;;) {
        struct padButtonStatus pad;
        uint32_t imageIndex;
        PvkgEvent event;
        clock_t now = clock();
        float dt = last ? (float)(now - last) / (float)CLOCKS_PER_SEC : 0.0f;
        int changed = 0;

        last = now;
        /* The last frame has finished, so the GUI may write its vertex buffer and record again. */
        CHECK(pvkWaitForFences(device, 1, &fence));
        CHECK(pvkResetFences(device, 1, &fence));
        CHECK(pvkAcquireNextImage(device, swapchain, UINT64_MAX, imageAvailable, NULL, &imageIndex));

        /* The pad moves the focus; each event is acted on, then the texts and cursors follow. */
        if (padOpen && padRead(0, 0, &pad))
            pvkgUpdate(ctx, dt, &pad);
        while (pvkgPopEvent(ctx, &event)) {
            on_event(ctx, &event);
            changed = 1;
        }
        if (changed)
            refresh(ctx);

        /* Texture and font atlas copies go into the primary command buffer, before the rendering. */
        CHECK(pvkBeginCommandBuffer(cmd, &beginInfo));
        CHECK(pvkgUploadTextures(ctx, cmd));
        /* Records the GUI's draws only in a frame after a widget changed. */
        CHECK(pvkgRecord(ctx, guiCmd));

        PvkRenderingInfo rendering = {
            .flags      = PVK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT,
            .renderArea = { 0, 0, WIDTH, HEIGHT },
            .colorAttachment = {
                .imageView  = views[imageIndex],
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = { .color = { { 0.0f, 0.0f, 0.0f, 1.0f } } },
            },
        };
        pvkCmdBeginRendering(cmd, &rendering);
        pvkCmdExecuteCommands(cmd, 1, &guiCmd);
        pvkCmdEndRendering(cmd);
        CHECK(pvkEndCommandBuffer(cmd));

        PvkPipelineStageFlags waitStage = PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        PvkSubmitInfo submit = {
            .waitSemaphoreCount   = 1, .waitSemaphores   = &imageAvailable, .waitDstStageMask = &waitStage,
            .commandBufferCount   = 1, .commandBuffers   = &cmd,
            .signalSemaphoreCount = 1, .signalSemaphores = &renderDone,
        };
        CHECK(pvkQueueSubmit(queue, 1, &submit, fence));
        PvkPresentInfo present = {
            .waitSemaphoreCount = 1, .waitSemaphores = &renderDone,
            .swapchainCount     = 1, .swapchains     = &swapchain, .imageIndices = &imageIndex,
        };
        CHECK(pvkQueuePresent(queue, &present));
    }

    return 0;
}
