/*
 * ps2vk skinning sample: the glTF Fox, skinned on VU1 and played with the
 * animation player. Left and right on pad 1's d-pad or left stick crossfade
 * to the previous or next clip; a GUI window shows the clip's name between
 * two arrows. The Fox's draws are recorded once; the joint matrices are in a
 * uniform buffer written every frame.
 *
 * Fox, from the Khronos glTF Sample Assets: https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/Fox
 * Model by PixelMannen (CC0 1.0); rigging and animation by tomkranis (CC BY 4.0);
 * conversion to glTF by @AsoboStudio and @scurest (CC BY 4.0).
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <libpad.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <math3d.h>

#include "ps2vk.h"

#define WIDTH  640
#define HEIGHT 448

#define MODEL_FILE       "host:build/fox.pvm"
#define FONT_FILE        "host:build/font.pvf"
#define WINDOW_FILE      "host:assets/window.png"
#define ARROW_LEFT_FILE  "host:assets/arrow_left.png"
#define ARROW_RIGHT_FILE "host:assets/arrow_right.png"

#define MAX_MESHES 8
#define MAX_NODES  32
#define MAX_CLIPS  8
#define FADE       0.3f /* seconds a clip change blends over */
#define STICK      70   /* the left stick's distance from the center, 0x80, that counts as a push */

#define CHECK(call)                                                       \
    do {                                                                  \
        PvkResult res_ = (call);                                          \
        if (res_ != PVK_SUCCESS) {                                        \
            printf("skinning: %s failed (%d)\n", #call, (int)res_);       \
            return 1;                                                     \
        }                                                                 \
    } while (0)

static const PvkgHandle NONE = { -1, 0 };
static char padBuffer[256] __attribute__((aligned(64)));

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

/* -1 for left, 1 for right, 0 for neither: the d-pad, or the left stick in analog mode. */
static int pad_direction(const struct padButtonStatus *pad)
{
    unsigned held = 0xffff ^ pad->btns;
    int analog = (pad->mode >> 4) == 0x7 || (pad->mode >> 4) == 0x5;

    if ((held & PAD_LEFT) || (analog && pad->ljoy_h < 0x80 - STICK))
        return -1;
    if ((held & PAD_RIGHT) || (analog && pad->ljoy_h > 0x80 + STICK))
        return 1;
    return 0;
}

static PvkgHandle arrow(PvkgContext ctx, PvkgHandle parent, float x, const char *path)
{
    PvkgHandle a = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_IMAGE, parent);

    pvkgSetPos(ctx, a, x, 12);
    pvkgSetSize(ctx, a, 32, 32);
    pvkgSetColor(ctx, a, 1.0f, 1.0f, 1.0f, 1.0f);
    pvkgSetTexture(ctx, a, path, PVK_FORMAT_CT32, PVK_FORMAT_UNDEFINED);
    return a;
}

int main(void)
{
    PvkInstance instance;
    PvkPhysicalDevice physicalDevice;
    uint32_t physicalDeviceCount = 1, imageCount = 2;
    PvkDevice device;
    PvkQueue queue;
    PvkSwapchain swapchain;
    PvkImage images[2], depth;
    PvkImageView views[2], depthView;
    PvkDeviceMemory depthMemory, jointMemory;
    PvkBuffer jointBuffer;
    PvkSampler sampler;
    PvkShaderModule vs, fs;
    PvkDescriptorSetLayout setLayout;
    PvkDescriptorPool descriptorPool;
    PvkDescriptorSet sets[MAX_MESHES];
    PvkPipelineLayout layout;
    PvkPipeline pipeline;
    PvkCommandPool commandPool, modelPool, guiPool;
    PvkCommandBuffer cmd, uploadCmd, modelCmd, guiCmd;
    PvkFence fence;
    PvkSemaphore imageAvailable, renderDone;
    PvkgContext ctx;
    PvkgHandle name;
    PvklModel model;
    PvklLoadedClip clips[MAX_CLIPS];
    PvklAnimationPlayer player;
    PvklNodePose poses[MAX_NODES];
    MATRIX worlds[MAX_NODES];
    PvklSkinPushConstants push;
    MATRIX proj, view;
    uint8_t *joints;
    void *mapped;
    uint32_t clip = 0;
    int padOpen, lastDirection = 0;
    clock_t last = 0;

    PvkInstanceCreateInfo instanceInfo = { .applicationName = "skinning" };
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
    /* The depth buffer, in GS VRAM. */
    PvkImageCreateInfo depthInfo = { .width = WIDTH, .height = HEIGHT, .format = PVK_FORMAT_Z16 };
    PvkMemoryRequirements depthReq;
    PvkMemoryAllocateInfo depthMemoryInfo = { 0 };
    CHECK(pvkCreateImage(device, &depthInfo, &depth));
    pvkGetImageMemoryRequirements(device, depth, &depthReq);
    depthMemoryInfo.allocationSize = depthReq.size;
    CHECK(pvklFindMemoryType(physicalDevice, depthReq.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             &depthMemoryInfo.memoryTypeIndex));
    CHECK(pvkAllocateMemory(device, &depthMemoryInfo, &depthMemory));
    CHECK(pvkBindImageMemory(device, depth, depthMemory, 0));
    PvkImageViewCreateInfo depthViewInfo = { .image = depth, .levelCount = 1 };
    CHECK(pvkCreateImageView(device, &depthViewInfo, &depthView));

    /* The model, then every clip's keys: a few kilobytes each, kept loaded so a switch reads no file. */
    CHECK(pvklLoadModel(physicalDevice, device, MODEL_FILE, &model));
    if (!model.meshCount || model.meshCount > MAX_MESHES || model.nodeCount > MAX_NODES || !model.clipCount ||
        model.clipCount > MAX_CLIPS) {
        printf("skinning: %s must hold 1 to %d meshes, at most %d nodes and 1 to %d clips\n", MODEL_FILE, MAX_MESHES,
               MAX_NODES, MAX_CLIPS);
        return 1;
    }
    for (uint32_t i = 0; i < model.clipCount; i++)
        CHECK(pvklLoadClip(&model, MODEL_FILE, i, &clips[i]));
    /* The pipeline is made from the first mesh: tools/meshc gives every mesh of a file the same vertex formats. */
    const PvklMesh *mesh = &model.meshes[0];
    for (uint32_t k = 0; k < model.meshCount; k++) {
        const PvklMesh *other = &model.meshes[k];
        if (other->skin == PVKL_NONE || other->material == PVKL_NONE ||
            model.materials[other->material].baseColorTexture == PVKL_NONE ||
            other->attributeCount != mesh->attributeCount || other->topology != mesh->topology) {
            printf("skinning: the meshes of %s must be skinned, textured, of one topology and the same attributes\n",
                   MODEL_FILE);
            return 1;
        }
    }

    /* One block of PVKL_MAX_MESH_JOINTS matrices per mesh, kept mapped and rewritten every frame. */
    PvkBufferCreateInfo jointInfo = { .size = MAX_MESHES * PVK_MAX_UNIFORM_BYTES };
    PvkMemoryRequirements jointReq;
    PvkMemoryAllocateInfo jointMemoryInfo = { 0 };
    CHECK(pvkCreateBuffer(device, &jointInfo, &jointBuffer));
    pvkGetBufferMemoryRequirements(device, jointBuffer, &jointReq);
    jointMemoryInfo.allocationSize = jointReq.size;
    CHECK(pvklFindMemoryType(physicalDevice, jointReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &jointMemoryInfo.memoryTypeIndex));
    CHECK(pvkAllocateMemory(device, &jointMemoryInfo, &jointMemory));
    CHECK(pvkBindBufferMemory(device, jointBuffer, jointMemory, 0));
    CHECK(pvkMapMemory(device, jointMemory, 0, jointInfo.size, &mapped));
    joints = mapped;

    /* The library's skinning shaders: the texture at binding 0, the joint matrices at binding 1. */
    CHECK(pvklCreateSkinShaders(device, &vs, &fs));
    PvkSamplerCreateInfo samplerInfo = { .magFilter = PVK_FILTER_LINEAR, .minFilter = PVK_FILTER_LINEAR };
    CHECK(pvkCreateSampler(device, &samplerInfo, &sampler));
    PvkDescriptorSetLayoutBinding bindings[] = {
        { .binding = PVKL_MATERIAL_TEXTURE_BASE_COLOR, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_FRAGMENT },
        { .binding = PVKL_SKIN_BINDING_JOINTS, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_VERTEX },
    };
    PvkDescriptorSetLayoutCreateInfo setLayoutInfo = { .bindingCount = 2, .bindings = bindings };
    CHECK(pvkCreateDescriptorSetLayout(device, &setLayoutInfo, &setLayout));
    PvkPushConstantRange pushRange = { .stageFlags = PVK_SHADER_STAGE_VERTEX, .offset = 0, .size = sizeof(push) };
    PvkPipelineLayoutCreateInfo layoutInfo = {
        .setLayoutCount = 1, .setLayouts = &setLayout, .pushConstantRangeCount = 1, .pushConstantRanges = &pushRange,
    };
    CHECK(pvkCreatePipelineLayout(device, &layoutInfo, &layout));
    PvkDescriptorPoolSize poolSizes[] = {
        { .type = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = model.meshCount },
        { .type = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = model.meshCount },
    };
    PvkDescriptorPoolCreateInfo poolInfo = { .maxSets = model.meshCount, .poolSizeCount = 2, .poolSizes = poolSizes };
    CHECK(pvkCreateDescriptorPool(device, &poolInfo, &descriptorPool));
    /* One set per mesh: the mesh's texture and the mesh's block of joint matrices. */
    for (uint32_t k = 0; k < model.meshCount; k++) {
        const PvklTexture *texture = &model.textures[model.materials[model.meshes[k].material].baseColorTexture];
        PvkDescriptorSetAllocateInfo allocInfo = {
            .descriptorPool = descriptorPool, .descriptorSetCount = 1, .setLayouts = &setLayout,
        };
        CHECK(pvkAllocateDescriptorSets(device, &allocInfo, &sets[k]));
        PvkDescriptorImageInfo imageInfo = { .sampler = sampler, .imageView = texture->view, .colorTable = texture->colorTable };
        PvkDescriptorBufferInfo blockInfo = {
            .buffer = jointBuffer, .offset = k * PVK_MAX_UNIFORM_BYTES, .range = PVK_MAX_UNIFORM_BYTES,
        };
        PvkWriteDescriptorSet writes[] = {
            { .dstSet = sets[k], .dstBinding = PVKL_MATERIAL_TEXTURE_BASE_COLOR,
              .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .imageInfo = &imageInfo },
            { .dstSet = sets[k], .dstBinding = PVKL_SKIN_BINDING_JOINTS,
              .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &blockInfo },
        };
        pvkUpdateDescriptorSets(device, 2, writes);
    }

    /* The four attributes the skinning shader reads. */
    static const uint32_t locations[4] = {
        PVKL_ATTRIBUTE_POSITION, PVKL_ATTRIBUTE_TEXCOORD, PVKL_ATTRIBUTE_JOINTS, PVKL_ATTRIBUTE_WEIGHTS,
    };
    PvkVertexInputAttribute attributes[4];
    uint32_t attributeCount = 0;
    for (uint32_t n = 0; n < 4; n++)
        for (uint32_t a = 0; a < mesh->attributeCount; a++)
            if (mesh->attributes[a].location == locations[n])
                attributes[attributeCount++] = mesh->attributes[a];
    if (attributeCount != 4) {
        printf("skinning: %s lacks a position, texture coordinate, joints or weights\n", MODEL_FILE);
        return 1;
    }
    /* Edge antialiasing, GS PRIM.AA1: blends the pixels along each triangle's border by how much of the pixel it covers. */
    PvkPipelineRasterizationPolygonStateCreateInfo smooth = {
        .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_POLYGON_STATE_CREATE_INFO,
        .polygonRasterizationMode = PVK_POLYGON_RASTERIZATION_MODE_RECTANGULAR_SMOOTH,
    };
    PvkPipelineShaderStageCreateInfo stages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = vs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = fs, .name = "main" },
    };
    PvkGraphicsPipelineCreateInfo pipelineInfo = {
        .stageCount     = 2,
        .stages         = stages,
        .layout         = layout,
        .bindingCount   = mesh->attributeCount,
        .bindings       = mesh->bindings,
        .attributeCount = attributeCount,
        .attributes     = attributes,
        .topology       = mesh->topology,
        .viewport       = { 0.0f, 0.0f, WIDTH, HEIGHT, 0.0f, 1.0f },
        .scissor        = { 0, 0, WIDTH, HEIGHT },
        .colorBlend     = { .attachment = {
            .colorWriteMask = PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT | PVK_COLOR_COMPONENT_B_BIT,
        } },
        .depthAttachmentFormat = PVK_FORMAT_Z16,
        .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .pNext = &smooth,
                            .cullMode = PVK_CULL_MODE_BACK_BIT, .frontFace = PVK_FRONT_FACE_COUNTER_CLOCKWISE },
        .depthStencil   = { .depthTestEnable = 1, .depthWriteEnable = 1, .depthCompareOp = PVK_COMPARE_OP_LESS },
    };
    CHECK(pvkCreateGraphicsPipeline(device, NULL, &pipelineInfo, &pipeline));

    /* The GUI: a window at the bottom with the clip's name between two arrows, drawn over the Fox. */
    PvkgContextCreateInfo guiInfo = {
        .physicalDevice = physicalDevice, .width = WIDTH, .height = HEIGHT,
        .maxWidgets = 8, .maxQuads = 64, .maxTextures = 3, .maxFonts = 1, .textPoolSize = 64, .maxEvents = 4,
        .depthAttachmentFormat = PVK_FORMAT_Z16, .stencilAttachmentFormat = PVK_FORMAT_UNDEFINED,
    };
    CHECK(pvkgCreateContext(device, &guiInfo, &ctx));
    PvkgHandle window = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_PANEL, NONE);
    pvkgSetPos(ctx, window, 160, 368);
    pvkgSetSize(ctx, window, 320, 56);
    pvkgSetColor(ctx, window, 1.0f, 1.0f, 1.0f, 1.0f);
    pvkgSetTexture(ctx, window, WINDOW_FILE, PVK_FORMAT_CT32, PVK_FORMAT_UNDEFINED);
    pvkgSetSlice(ctx, window, 8.0f);
    arrow(ctx, window, 16, ARROW_LEFT_FILE);
    arrow(ctx, window, 272, ARROW_RIGHT_FILE);
    name = pvkgCreateWidget(ctx, PVKG_WIDGET_KIND_LABEL, window);
    pvkgSetPos(ctx, name, 56, 0);
    pvkgSetSize(ctx, name, 208, 56);
    pvkgSetFont(ctx, name, FONT_FILE);
    pvkgSetFontSize(ctx, name, 16.0f);
    pvkgSetAlign(ctx, name, PVKG_ALIGN_CENTER, PVKG_ALIGN_MIDDLE);
    pvkgSetText(ctx, name, model.clips[clip].name);
    padOpen = open_pad();
    if (!padOpen)
        printf("skinning: pad 1 did not open\n");

    PvkCommandPoolCreateInfo commandPoolInfo = { .flags = PVK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &commandPool));
    PvkCommandBufferAllocateInfo cmdInfo = {
        .commandPool = commandPool, .level = PVK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, &cmd));
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, &uploadCmd));
    /* The Fox's draws and the GUI's each have a secondary command buffer in a pool of its own. */
    PvkCommandPoolCreateInfo modelPoolInfo = { .flags = 0 };
    CHECK(pvkCreateCommandPool(device, &modelPoolInfo, &modelPool));
    PvkCommandBufferAllocateInfo modelCmdInfo = {
        .commandPool = modelPool, .level = PVK_COMMAND_BUFFER_LEVEL_SECONDARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &modelCmdInfo, &modelCmd));
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &guiPool));
    PvkCommandBufferAllocateInfo guiCmdInfo = {
        .commandPool = guiPool, .level = PVK_COMMAND_BUFFER_LEVEL_SECONDARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &guiCmdInfo, &guiCmd));
    CHECK(pvkCreateFence(device, NULL, &fence));
    CHECK(pvkCreateSemaphore(device, NULL, &imageAvailable));
    CHECK(pvkCreateSemaphore(device, NULL, &renderDone));
    PvkCommandBufferBeginInfo beginInfo = { .flags = 0 };

    /* Upload the Fox's texture once. */
    CHECK(pvkBeginCommandBuffer(uploadCmd, &beginInfo));
    CHECK(pvklUploadModelTextures(&model, uploadCmd));
    CHECK(pvkEndCommandBuffer(uploadCmd));
    PvkSubmitInfo uploadSubmit = { .commandBufferCount = 1, .commandBuffers = &uploadCmd };
    CHECK(pvkQueueSubmit(queue, 1, &uploadSubmit, fence));
    CHECK(pvkWaitForFences(device, 1, &fence));
    pvklFreeModelStaging(&model);

    /* The camera stands at the Fox's left side; the Fox's model space is the world. */
    {
        const float eye[3] = { 230.0f, 70.0f, -11.0f }, target[3] = { 0.0f, 38.0f, -11.0f }, up[3] = { 0.0f, 1.0f, 0.0f };
        pvklPerspective(proj, 60.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, 10.0f, 1000.0f); /* the display is 4:3 */
        pvklLookAt(view, eye, target, up);
        matrix_multiply(push.mvp, view, proj);
    }
    memcpy(push.color, model.materials[mesh->material].baseColorFactor, sizeof(push.color));

    /* Recorded once: every mesh with the mesh's set; the matrix and color are fixed, so push constants. */
    PvkCommandBufferInheritanceInfo inheritance = { .depthAttachmentFormat = PVK_FORMAT_Z16 };
    PvkCommandBufferBeginInfo modelBegin = {
        .flags = PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT, .inheritanceInfo = &inheritance,
    };
    CHECK(pvkBeginCommandBuffer(modelCmd, &modelBegin));
    pvkCmdBindPipeline(modelCmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    pvkCmdPushConstants(modelCmd, layout, PVK_SHADER_STAGE_VERTEX, 0, sizeof(push), &push);
    if (model.indexBuffer)
        pvkCmdBindIndexBuffer(modelCmd, model.indexBuffer, 0, PVK_INDEX_TYPE_UINT16);
    for (uint32_t k = 0; k < model.meshCount; k++) {
        const PvklMesh *drawn = &model.meshes[k];
        PvkBuffer vertexBuffers[PVKL_MAX_MESH_ATTRIBUTES];
        size_t vertexOffsets[PVKL_MAX_MESH_ATTRIBUTES];

        for (uint32_t a = 0; a < drawn->attributeCount; a++) {
            vertexBuffers[a] = model.vertexBuffer;
            vertexOffsets[a] = drawn->vertexOffsets[a];
        }
        pvkCmdBindVertexBuffers(modelCmd, 0, drawn->attributeCount, vertexBuffers, vertexOffsets);
        pvkCmdBindDescriptorSets(modelCmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &sets[k], 0, NULL);
        if (drawn->indexCount)
            pvkCmdDrawIndexed(modelCmd, drawn->indexCount, 1, drawn->firstIndex, 0, 0);
        else
            pvkCmdDraw(modelCmd, drawn->vertexCount, 1, 0, 0);
    }
    CHECK(pvkEndCommandBuffer(modelCmd));

    /* The player starts on the first clip; one update writes the pose a crossfade starts from. */
    player = (PvklAnimationPlayer){ .clip = &clips[clip], .state = PVKL_PLAYER_STATE_PLAYING, .speed = 1.0f, .loop = 1 };
    pvklPlayerUpdate(&model, &player, 0.0f, poses, worlds);

    for (;;) {
        struct padButtonStatus pad;
        uint32_t imageIndex;
        clock_t now = clock();
        float dt = last ? (float)(now - last) / (float)CLOCKS_PER_SEC : 0.0f;
        int direction = 0;

        last = now;
        /* The last frame has finished, so the joint matrices and the GUI's vertices may be rewritten. */
        CHECK(pvkWaitForFences(device, 1, &fence));
        CHECK(pvkResetFences(device, 1, &fence));
        CHECK(pvkAcquireNextImage(device, swapchain, UINT64_MAX, imageAvailable, NULL, &imageIndex));

        /* A new push left or right fades from the pose on screen into the previous or next clip's start. */
        if (padOpen && padRead(0, 0, &pad))
            direction = pad_direction(&pad);
        if (direction && direction != lastDirection) {
            clip = (clip + model.clipCount + (uint32_t)direction) % model.clipCount;
            pvklPlayerCrossfade(&player, &clips[clip], 0.0f, FADE);
            pvkgSetText(ctx, name, model.clips[clip].name);
        }
        lastDirection = direction;

        /* The pose at this frame, then each mesh's joint matrices into the mesh's block. */
        pvklPlayerUpdate(&model, &player, dt, poses, worlds);
        for (uint32_t k = 0; k < model.meshCount; k++)
            pvklWriteSkinMatrices(&model, &model.meshes[k], (const float (*)[16])worlds, joints + k * PVK_MAX_UNIFORM_BYTES);

        /* Recorded every frame for the GUI: its texture uploads, and its draws after a change of name. */
        CHECK(pvkBeginCommandBuffer(cmd, &beginInfo));
        CHECK(pvkgUploadTextures(ctx, cmd));
        CHECK(pvkgRecord(ctx, guiCmd));
        PvkRenderingInfo rendering = {
            .flags      = PVK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT,
            .renderArea = { 0, 0, WIDTH, HEIGHT },
            .colorAttachment = {
                .imageView  = views[imageIndex],
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = { .color = { { 0.25f, 0.30f, 0.36f, 1.0f } } },
            },
            .depthAttachment = {
                .imageView  = depthView,
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_DONT_CARE,
                .clearValue = { .depthStencil = { .depth = 1.0f } },
            },
        };
        PvkCommandBuffer secondaries[2] = { modelCmd, guiCmd };
        pvkCmdBeginRendering(cmd, &rendering);
        pvkCmdExecuteCommands(cmd, 2, secondaries);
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
