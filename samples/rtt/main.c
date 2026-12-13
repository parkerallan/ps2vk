/*
 * ps2vk render-to-texture sample: a spinning cube with flat-colored faces is
 * rendered into a 256x256 texture, then a second cube is drawn on screen
 * with that texture on every face. Both passes are in one command buffer,
 * recorded once per swapchain image and submitted every frame; each cube's
 * matrix is in a uniform buffer written every frame.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math3d.h>

#include "ps2vk.h"

#define WIDTH  640
#define HEIGHT 448

#define TARGET_SIZE 256

#define CHECK(call)                                                       \
    do {                                                                  \
        PvkResult res_ = (call);                                          \
        if (res_ != PVK_SUCCESS) {                                        \
            printf("rtt: %s failed (%d)\n", #call, (int)res_);            \
            return 1;                                                     \
        }                                                                 \
    } while (0)

/* One vertex: position, face color and texture coordinate (xy used), each a vec4. */
typedef struct {
    float pos[4];
    float color[4];
    float uv[4];
} Vertex;

/* Four corners per face, counter-clockwise seen from outside. */
static void face(Vertex *v, const float *a, const float *b, const float *c, const float *d, const float *rgb)
{
    const float *corners[4] = { a, b, c, d };
    static const float uvs[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };

    for (int i = 0; i < 4; i++) {
        v[i].pos[0] = corners[i][0]; v[i].pos[1] = corners[i][1]; v[i].pos[2] = corners[i][2]; v[i].pos[3] = 1.0f;
        v[i].color[0] = rgb[0]; v[i].color[1] = rgb[1]; v[i].color[2] = rgb[2]; v[i].color[3] = 1.0f;
        v[i].uv[0] = uvs[i][0]; v[i].uv[1] = uvs[i][1]; v[i].uv[2] = 0.0f; v[i].uv[3] = 0.0f;
    }
}

/* 24 vertices (6 faces of 4) and 36 indices (2 triangles per face). */
static void build_cube(Vertex *v, uint16_t *idx)
{
    static const float p[8][3] = {
        { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 }, /* back  (z = -1) */
        { -1, -1,  1 }, { 1, -1,  1 }, { 1, 1,  1 }, { -1, 1,  1 }, /* front (z = +1) */
    };
    static const float colors[6][3] = {
        { 0.9f, 0.2f, 0.2f }, { 0.2f, 0.8f, 0.2f }, { 0.2f, 0.3f, 0.9f },
        { 0.9f, 0.8f, 0.2f }, { 0.8f, 0.2f, 0.8f }, { 0.2f, 0.8f, 0.8f },
    };

    face(v +  0, p[4], p[5], p[6], p[7], colors[0]); /* front */
    face(v +  4, p[1], p[0], p[3], p[2], colors[1]); /* back */
    face(v +  8, p[0], p[4], p[7], p[3], colors[2]); /* left */
    face(v + 12, p[5], p[1], p[2], p[6], colors[3]); /* right */
    face(v + 16, p[7], p[6], p[2], p[3], colors[4]); /* top (y = +1) */
    face(v + 20, p[0], p[1], p[5], p[4], colors[5]); /* bottom */

    for (int f = 0; f < 6; f++) {
        uint16_t b = (uint16_t)(f * 4);
        uint16_t *t = idx + f * 6;
        t[0] = b; t[1] = b + 1; t[2] = b + 2;
        t[3] = b; t[4] = b + 2; t[5] = b + 3;
    }
}

/* Column-major 4x4 matrices: m[col * 4 + row]. */
/* Vulkan clip space: y points down, depth 0 (near) to 1 (far). */
static void mat_perspective(float *m, float fovY, float aspect, float near, float far)
{
    float f = 1.0f / tanf(fovY * 0.5f);
    memset(m, 0, 16 * sizeof(float));
    m[0]  = f / aspect;
    m[5]  = -f;
    m[10] = far / (near - far);
    m[11] = -1.0f;
    m[14] = near * far / (near - far);
}

/* projection * translate(0, 0, z) * rotate_x(rx) * rotate_y(ry). */
static void cube_mvp(float *mvp, float *proj, float ry, float rx, float z)
{
    VECTOR spin = { rx, ry, 0.0f, 0.0f };
    VECTOR move = { 0.0f, 0.0f, z, 1.0f };

    matrix_unit(mvp);
    matrix_rotate(mvp, mvp, spin);
    matrix_translate(mvp, mvp, move);
    matrix_multiply(mvp, mvp, proj);
}

int main(void)
{
    PvkInstance instance;
    PvkPhysicalDevice physicalDevice;
    uint32_t physicalDeviceCount = 1;
    PvkDevice device;
    PvkQueue queue;
    PvkSwapchain swapchain;
    PvkImage images[2], depth, target, targetDepth;
    PvkImageView views[2], depthView, targetView, targetDepthView;
    PvkSampler sampler;
    uint32_t imageCount = 2;
    PvkBuffer vertexBuffer, indexBuffer, blockBuffers[2];
    PvkDeviceMemory blockMemory[2];
    float *blocks[2];
    PvkDeviceMemory depthMemory, targetMemory, targetDepthMemory, vertexMemory, indexMemory;
    PvkShaderModule vs, colorFs, textureFs;
    PvkDescriptorSetLayout setLayout, blockLayout;
    PvkPipelineCache pipelineCache;
    PvkDescriptorPool descriptorPool;
    PvkDescriptorSet descriptorSet, blockSets[2];
    PvkPipelineLayout layout;
    PvkPipeline innerPipeline, outerPipeline;
    PvkCommandPool commandPool;
    PvkCommandBuffer cmds[2];
    PvkFence fence;
    PvkSemaphore imageAvailable, renderDone;
    void *mapped;
    static Vertex vertices[24];
    static uint16_t indices[36];
    MATRIX innerProj, outerProj;

    build_cube(vertices, indices);

    PvkInstanceCreateInfo instanceInfo = { .applicationName = "rtt" };
    CHECK(pvkCreateInstance(&instanceInfo, &instance));
    CHECK(pvkEnumeratePhysicalDevices(instance, &physicalDeviceCount, &physicalDevice));
    /* Queue family 0 is the graphics queue (pvkGetPhysicalDeviceQueueFamilyProperties lists it). */
    PvkDeviceQueueCreateInfo queueInfo = { .queueFamilyIndex = 0, .queueCount = 1 };
    PvkDeviceCreateInfo deviceInfo = { .sType = PVK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .queueCreateInfos = &queueInfo };
    CHECK(pvkCreateDevice(physicalDevice, &deviceInfo, &device));
    pvkGetDeviceQueue(device, 0, 0, &queue);

    PvkSwapchainCreateInfo swapchainInfo = {
        .width = WIDTH, .height = HEIGHT, .format = PVK_FORMAT_CT32, .imageCount = 2,
        .imageUsage = PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = PVK_PRESENT_MODE_FIFO,
        .displayMode = PVK_DISPLAY_MODE_NTSC,
    };
    CHECK(pvkCreateSwapchain(device, &swapchainInfo, &swapchain));
    CHECK(pvkGetSwapchainImages(device, swapchain, &imageCount, images));
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkImageViewCreateInfo viewInfo = { .image = images[i], .levelCount = 1 };
        CHECK(pvkCreateImageView(device, &viewInfo, &views[i]));
    }

    /* The screen's depth buffer, then the render target and its own (narrower)
     * depth buffer, each in VRAM of its own. The target is rendered into and
     * sampled, so it asks for both usages. */
    PvkImageCreateInfo depthInfo = { .width = WIDTH, .height = HEIGHT, .format = PVK_FORMAT_Z24 };
    CHECK(pvkCreateImage(device, &depthInfo, &depth));
    PvkMemoryRequirements depthReq;
    pvkGetImageMemoryRequirements(device, depth, &depthReq);
    uint32_t depthMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, depthReq.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             &depthMemoryType));
    PvkMemoryAllocateInfo depthMemoryInfo = {
        .allocationSize  = depthReq.size,
        .memoryTypeIndex = depthMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &depthMemoryInfo, &depthMemory));
    CHECK(pvkBindImageMemory(device, depth, depthMemory, 0));
    PvkImageCreateInfo targetInfo = {
        .width = TARGET_SIZE, .height = TARGET_SIZE, .format = PVK_FORMAT_CT32,
        .usage = PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | PVK_IMAGE_USAGE_SAMPLED_BIT,
    };
    CHECK(pvkCreateImage(device, &targetInfo, &target));
    PvkMemoryRequirements targetReq;
    pvkGetImageMemoryRequirements(device, target, &targetReq);
    uint32_t targetMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, targetReq.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             &targetMemoryType));
    PvkMemoryAllocateInfo targetMemoryInfo = {
        .allocationSize  = targetReq.size,
        .memoryTypeIndex = targetMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &targetMemoryInfo, &targetMemory));
    CHECK(pvkBindImageMemory(device, target, targetMemory, 0));
    PvkImageCreateInfo targetDepthInfo = { .width = TARGET_SIZE, .height = TARGET_SIZE, .format = PVK_FORMAT_Z16 };
    CHECK(pvkCreateImage(device, &targetDepthInfo, &targetDepth));
    PvkMemoryRequirements targetDepthReq;
    pvkGetImageMemoryRequirements(device, targetDepth, &targetDepthReq);
    uint32_t targetDepthMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, targetDepthReq.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             &targetDepthMemoryType));
    PvkMemoryAllocateInfo targetDepthMemoryInfo = {
        .allocationSize  = targetDepthReq.size,
        .memoryTypeIndex = targetDepthMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &targetDepthMemoryInfo, &targetDepthMemory));
    CHECK(pvkBindImageMemory(device, targetDepth, targetDepthMemory, 0));
    PvkImageViewCreateInfo depthViewInfo = { .image = depth, .levelCount = 1 };
    CHECK(pvkCreateImageView(device, &depthViewInfo, &depthView));
    PvkImageViewCreateInfo targetViewInfo = { .image = target, .levelCount = 1 };
    CHECK(pvkCreateImageView(device, &targetViewInfo, &targetView));
    PvkImageViewCreateInfo targetDepthViewInfo = { .image = targetDepth, .levelCount = 1 };
    CHECK(pvkCreateImageView(device, &targetDepthViewInfo, &targetDepthView));

    PvkSamplerCreateInfo samplerInfo = {
        .magFilter = PVK_FILTER_LINEAR, .minFilter = PVK_FILTER_LINEAR,
        .addressModeU = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    };
    CHECK(pvkCreateSampler(device, &samplerInfo, &sampler));

    PvkBufferCreateInfo bufferInfo = { .size = sizeof(vertices) };
    CHECK(pvkCreateBuffer(device, &bufferInfo, &vertexBuffer));
    PvkMemoryRequirements vertexBufferReq;
    pvkGetBufferMemoryRequirements(device, vertexBuffer, &vertexBufferReq);
    uint32_t vertexBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, vertexBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &vertexBufferMemoryType));
    PvkMemoryAllocateInfo vertexMemoryInfo = {
        .allocationSize  = vertexBufferReq.size,
        .memoryTypeIndex = vertexBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &vertexMemoryInfo, &vertexMemory));
    CHECK(pvkBindBufferMemory(device, vertexBuffer, vertexMemory, 0));
    CHECK(pvkMapMemory(device, vertexMemory, 0, sizeof(vertices), &mapped));
    memcpy(mapped, vertices, sizeof(vertices));
    pvkUnmapMemory(device, vertexMemory);

    PvkBufferCreateInfo indexInfo = { .size = sizeof(indices) };
    CHECK(pvkCreateBuffer(device, &indexInfo, &indexBuffer));
    PvkMemoryRequirements indexBufferReq;
    pvkGetBufferMemoryRequirements(device, indexBuffer, &indexBufferReq);
    uint32_t indexBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, indexBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &indexBufferMemoryType));
    PvkMemoryAllocateInfo indexMemoryInfo = {
        .allocationSize  = indexBufferReq.size,
        .memoryTypeIndex = indexBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &indexMemoryInfo, &indexMemory));
    CHECK(pvkBindBufferMemory(device, indexBuffer, indexMemory, 0));
    CHECK(pvkMapMemory(device, indexMemory, 0, sizeof(indices), &mapped));
    memcpy(mapped, indices, sizeof(indices));
    pvkUnmapMemory(device, indexMemory);

    CHECK(pvklLoadShader(device, "host:build/rtt_vert.pvs", &vs));
    CHECK(pvklLoadShader(device, "host:build/color_frag.pvs", &colorFs));
    CHECK(pvklLoadShader(device, "host:build/texture_frag.pvs", &textureFs));

    PvkVertexInputBinding binding = { .binding = 0, .stride = sizeof(Vertex) };
    size_t noOffset = 0;
    PvkVertexInputAttribute attributes[] = {
        { .location = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
        { .location = 1, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 16 },
        { .location = 2, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 32 },
    };
    /* Set 0 holds texture.frag's sampler2D at binding 0. */
    PvkDescriptorSetLayoutBinding samplerBinding = {
        .binding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_FRAGMENT,
    };
    PvkDescriptorSetLayoutCreateInfo setLayoutInfo = { .bindingCount = 1, .bindings = &samplerBinding };
    CHECK(pvkCreateDescriptorSetLayout(device, &setLayoutInfo, &setLayout));

    /* Set 1 holds the vertex shader's uniform block at binding 0: one mat4. */
    PvkDescriptorSetLayoutBinding blockBinding = {
        .binding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_VERTEX,
    };
    PvkDescriptorSetLayoutCreateInfo blockLayoutInfo = { .bindingCount = 1, .bindings = &blockBinding };
    CHECK(pvkCreateDescriptorSetLayout(device, &blockLayoutInfo, &blockLayout));

    /* One layout for both pipelines: the sampler set and the uniform block set. */
    PvkDescriptorSetLayout setLayouts[2] = { setLayout, blockLayout };
    PvkPipelineLayoutCreateInfo layoutInfo = { .setLayoutCount = 2, .setLayouts = setLayouts };
    CHECK(pvkCreatePipelineLayout(device, &layoutInfo, &layout));

    /* One set pointing its binding at the render target, and one set per cube pointing at the cube's matrix. */
    PvkDescriptorPoolSize poolSizes[] = {
        { .type = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1 },
        { .type = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = 2 },
    };
    PvkDescriptorPoolCreateInfo poolInfo = { .maxSets = 3, .poolSizeCount = 2, .poolSizes = poolSizes };
    CHECK(pvkCreateDescriptorPool(device, &poolInfo, &descriptorPool));
    /* Each cube's uniform buffer stays mapped and is written every frame: 0 the inner cube, 1 the outer. */
    for (uint32_t i = 0; i < 2; i++) {
        PvkBufferCreateInfo blockInfo = { .size = 64 };
        PvkMemoryRequirements blockReq;
        uint32_t blockMemoryType;

        CHECK(pvkCreateBuffer(device, &blockInfo, &blockBuffers[i]));
        pvkGetBufferMemoryRequirements(device, blockBuffers[i], &blockReq);
        CHECK(pvklFindMemoryType(physicalDevice, blockReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                 &blockMemoryType));
        PvkMemoryAllocateInfo blockMemoryInfo = { .allocationSize = blockReq.size, .memoryTypeIndex = blockMemoryType };
        CHECK(pvkAllocateMemory(device, &blockMemoryInfo, &blockMemory[i]));
        CHECK(pvkBindBufferMemory(device, blockBuffers[i], blockMemory[i], 0));
        CHECK(pvkMapMemory(device, blockMemory[i], 0, 64, &mapped));
        blocks[i] = mapped;
        memset(blocks[i], 0, 64);

        PvkDescriptorSetAllocateInfo blockSetInfo = {
            .descriptorPool = descriptorPool, .descriptorSetCount = 1, .setLayouts = &blockLayout,
        };
        CHECK(pvkAllocateDescriptorSets(device, &blockSetInfo, &blockSets[i]));
        PvkDescriptorBufferInfo blockDescriptor = { .buffer = blockBuffers[i], .offset = 0, .range = PVK_WHOLE_SIZE };
        PvkWriteDescriptorSet blockWrite = {
            .dstSet = blockSets[i], .dstBinding = 0,
            .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &blockDescriptor,
        };
        pvkUpdateDescriptorSets(device, 1, &blockWrite);
    }
    PvkDescriptorSetAllocateInfo setInfo = {
        .descriptorPool = descriptorPool, .descriptorSetCount = 1, .setLayouts = &setLayout,
    };
    CHECK(pvkAllocateDescriptorSets(device, &setInfo, &descriptorSet));
    PvkDescriptorImageInfo targetDescriptor = { .sampler = sampler, .imageView = targetView };
    PvkWriteDescriptorSet write = {
        .dstSet = descriptorSet, .dstBinding = 0,
        .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .imageInfo = &targetDescriptor,
    };
    pvkUpdateDescriptorSets(device, 1, &write);

    /* Both pipelines go through one cache: they patch the same vertex shader the
     * same way, so the second shares the first's VU1 program and its bind skips the upload. */
    PvkPipelineCacheCreateInfo pipelineCacheInfo = { .flags = 0 };
    CHECK(pvkCreatePipelineCache(device, &pipelineCacheInfo, &pipelineCache));

    /* The inner cube's pipeline draws into the target: its viewport and depth
     * format are the target's. The outer cube's pipeline draws on screen. */
    PvkPipelineShaderStageCreateInfo stages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = vs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = colorFs, .name = "main" },
    };
    PvkGraphicsPipelineCreateInfo pipelineInfo = {
        .stageCount     = 2,
        .stages         = stages,
        .layout         = layout,
        .bindingCount   = 1,
        .bindings       = &binding,
        .attributeCount = 3,
        .attributes     = attributes,
        .topology       = PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .viewport       = { 0.0f, 0.0f, TARGET_SIZE, TARGET_SIZE, 0.0f, 1.0f },
        .colorBlend     = { .attachment = { .colorWriteMask = PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT
                                                             | PVK_COLOR_COMPONENT_B_BIT | PVK_COLOR_COMPONENT_A_BIT } },
        .depthAttachmentFormat = PVK_FORMAT_Z16,
        .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                            .cullMode = PVK_CULL_MODE_BACK_BIT, .frontFace = PVK_FRONT_FACE_COUNTER_CLOCKWISE },
        .depthStencil   = { .depthTestEnable = 1, .depthWriteEnable = 1, .depthCompareOp = PVK_COMPARE_OP_LESS },
    };
    CHECK(pvkCreateGraphicsPipeline(device, pipelineCache, &pipelineInfo, &innerPipeline));
    stages[1].module = textureFs;
    pipelineInfo.viewport = (PvkViewport){ 0.0f, 0.0f, WIDTH, HEIGHT, 0.0f, 1.0f };
    pipelineInfo.depthAttachmentFormat = PVK_FORMAT_Z24;
    CHECK(pvkCreateGraphicsPipeline(device, pipelineCache, &pipelineInfo, &outerPipeline));

    PvkCommandPoolCreateInfo commandPoolInfo = { .flags = 0 };
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &commandPool));
    PvkCommandBufferAllocateInfo cmdInfo = {
        .commandPool = commandPool, .level = PVK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2,
    };
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, cmds));
    CHECK(pvkCreateFence(device, NULL, &fence));
    CHECK(pvkCreateSemaphore(device, NULL, &imageAvailable));
    CHECK(pvkCreateSemaphore(device, NULL, &renderDone));
    PvkCommandBufferBeginInfo beginInfo = { .flags = 0 };

    /* The target is square; the display is 4:3 whatever the pixel count. */
    mat_perspective(innerProj, 60.0f * 3.14159265f / 180.0f, 1.0f, 0.5f, 10.0f);
    mat_perspective(outerProj, 60.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, 0.5f, 10.0f);

    printf("rtt: running\n");

    /* Recorded once: one command buffer per swapchain image, both passes in it, submitted every frame
     * the image is acquired. */
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkCommandBuffer cmd = cmds[i];

        CHECK(pvkBeginCommandBuffer(cmd, &beginInfo));

        /* Before pass 1: the frame before's pass 2 used the texture, and pass 1 is about to draw into it again.
         * Pass 1 clears it, so UNDEFINED: the old contents are not needed. On the PS2 this records a VIF FLUSH. */
        PvkImageSubresourceRange targetRange = {
            .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1,
        };
        PvkImageMemoryBarrier toAttachment = {
            .srcAccessMask       = PVK_ACCESS_SHADER_READ_BIT,
            .dstAccessMask       = PVK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout           = PVK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout           = PVK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED, /* one queue family: no handover */
            .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .image               = target,
            .subresourceRange    = targetRange,
        };
        pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              0, 0, NULL, 0, NULL, 1, &toAttachment);

        /* Pass 1: the inner cube into the texture. */
        PvkRenderingInfo toTexture = {
            .renderArea = { 0, 0, TARGET_SIZE, TARGET_SIZE },
            .colorAttachment = {
                .imageView  = targetView,
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = { .color = { { 0.08f, 0.08f, 0.2f, 1.0f } } },
            },
            .depthAttachment = {
                .imageView  = targetDepthView,
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_DONT_CARE,
                .clearValue = { .depthStencil = { .depth = 1.0f } },
            },
        };
        pvkCmdBeginRendering(cmd, &toTexture);
        pvkCmdBindPipeline(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, innerPipeline);
        pvkCmdBindDescriptorSets(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &blockSets[0], 0, NULL);
        pvkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &noOffset);
        pvkCmdBindIndexBuffer(cmd, indexBuffer, 0, PVK_INDEX_TYPE_UINT16);
        pvkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
        pvkCmdEndRendering(cmd);

        /* Between the passes: pass 2 must not use the texture until pass 1 has finished drawing into it.
         * On the PS2 this barrier records a VIF FLUSH and a GS TEXFLUSH. */
        PvkImageMemoryBarrier toSampled = {
            .srcAccessMask       = PVK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .dstAccessMask       = PVK_ACCESS_SHADER_READ_BIT,
            .oldLayout           = PVK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .newLayout           = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .image               = target,
            .subresourceRange    = targetRange,
        };
        pvkCmdPipelineBarrier(cmd, PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 1, &toSampled);

        /* Pass 2: the outer cube on screen, textured with pass 1's result. */
        PvkRenderingInfo toScreen = {
            .renderArea = { 0, 0, WIDTH, HEIGHT },
            .colorAttachment = {
                .imageView  = views[i],
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = { .color = { { 0.35f, 0.35f, 0.4f, 1.0f } } },
            },
            .depthAttachment = {
                .imageView  = depthView,
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_DONT_CARE,
                .clearValue = { .depthStencil = { .depth = 1.0f } },
            },
        };
        pvkCmdBeginRendering(cmd, &toScreen);
        pvkCmdBindPipeline(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, outerPipeline);
        pvkCmdBindDescriptorSets(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &descriptorSet, 0, NULL);
        pvkCmdBindDescriptorSets(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &blockSets[1], 0, NULL);
        pvkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &noOffset);
        pvkCmdBindIndexBuffer(cmd, indexBuffer, 0, PVK_INDEX_TYPE_UINT16);
        pvkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
        pvkCmdEndRendering(cmd);

        CHECK(pvkEndCommandBuffer(cmd));
    }

    for (unsigned frame = 0;; frame++) {
        uint32_t imageIndex;
        MATRIX innerMvp, outerMvp;

        cube_mvp(innerMvp, innerProj, (float)frame * 0.05f, (float)frame * 0.031f, -3.2f);
        cube_mvp(outerMvp, outerProj, (float)frame * 0.01f, 0.5f + sinf((float)frame * 0.007f) * 0.4f, -4.0f);

        /* The draws read the uniform buffers when they run, so the previous frame must be done with them. */
        CHECK(pvkWaitForFences(device, 1, &fence));
        CHECK(pvkResetFences(device, 1, &fence));
        memcpy(blocks[0], innerMvp, 64);
        memcpy(blocks[1], outerMvp, 64);
        /* imageAvailable is signaled when the image leaves the screen; the draw waits for it. */
        CHECK(pvkAcquireNextImage(device, swapchain, UINT64_MAX, imageAvailable, NULL, &imageIndex));

        /* The draw waits for the image and signals renderDone; the present waits for renderDone. */
        /* The chain waits whole, so the stage only documents what the wait protects: the color writes. */
        PvkPipelineStageFlags waitStage = PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        PvkSubmitInfo submit = {
            .waitSemaphoreCount   = 1, .waitSemaphores   = &imageAvailable, .waitDstStageMask = &waitStage,
            .commandBufferCount   = 1, .commandBuffers   = &cmds[imageIndex],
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
