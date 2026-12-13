/*
 * ps2vk triangle sample: clear the screen and draw one triangle whose
 * corners are red, green and blue, using only ps2vk calls. The triangle
 * circles the screen: its position is a translation in a mat4 in a uniform
 * buffer written every frame, and the vertex shader multiplies each position
 * by it. The corners are drawn through an index buffer. The draw is recorded
 * once per swapchain image and the recording is submitted every frame.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2vk.h"

#define WIDTH  640
#define HEIGHT 448

#define CHECK(call)                                                       \
    do {                                                                  \
        PvkResult res_ = (call);                                          \
        if (res_ != PVK_SUCCESS) {                                        \
            printf("triangle: %s failed (%d)\n", #call, (int)res_);       \
            return 1;                                                     \
        }                                                                 \
    } while (0)

/* Clip-space position (Vulkan convention: y points down), then RGBA color. */
static const float vertices[] = {
     0.0f, -0.6f, 0.5f, 1.0f,   1.0f, 0.0f, 0.0f, 1.0f,
     0.6f,  0.6f, 0.5f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,
    -0.6f,  0.6f, 0.5f, 1.0f,   0.0f, 0.0f, 1.0f, 1.0f,
};

static const uint16_t indices[] = { 0, 1, 2 };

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
    PvkBuffer vertexBuffer, indexBuffer, blockBuffer;
    PvkDeviceMemory vertexMemory, indexMemory, blockMemory;
    PvkShaderModule vs, fs;
    PvkDescriptorSetLayout setLayout;
    PvkDescriptorPool descriptorPool;
    PvkDescriptorSet descriptorSet;
    PvkPipelineLayout layout;
    PvkPipeline pipeline;
    PvkCommandPool commandPool;
    PvkCommandBuffer cmds[2];
    float *mvp;
    PvkFence fence;
    PvkSemaphore imageAvailable, renderDone;
    void *mapped;

    PvkInstanceCreateInfo instanceInfo = { .applicationName = "triangle" };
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
        .displayMode = PVK_DISPLAY_MODE_NTSC, /* 480i: presents on even fields, 30 frames */
    };
    CHECK(pvkCreateSwapchain(device, &swapchainInfo, &swapchain));
    CHECK(pvkGetSwapchainImages(device, swapchain, &imageCount, images));
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkImageViewCreateInfo viewInfo = { .image = images[i], .levelCount = 1 };
        CHECK(pvkCreateImageView(device, &viewInfo, &views[i]));
    }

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

    CHECK(pvklLoadShader(device, "host:build/tri_vert.pvs", &vs));
    CHECK(pvklLoadShader(device, "host:build/tri_frag.pvs", &fs));

    PvkVertexInputBinding binding = { .binding = 0, .stride = 32 };
    size_t noOffset = 0;
    PvkVertexInputAttribute attributes[] = {
        { .location = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
        { .location = 1, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 16 },
    };

    /* The vertex shader's uniform block: one mat4. The buffer stays mapped and is written every frame. */
    PvkBufferCreateInfo blockInfo = { .size = 64 };
    CHECK(pvkCreateBuffer(device, &blockInfo, &blockBuffer));
    PvkMemoryRequirements blockBufferReq;
    pvkGetBufferMemoryRequirements(device, blockBuffer, &blockBufferReq);
    uint32_t blockBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, blockBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &blockBufferMemoryType));
    PvkMemoryAllocateInfo blockMemoryInfo = {
        .allocationSize  = blockBufferReq.size,
        .memoryTypeIndex = blockBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &blockMemoryInfo, &blockMemory));
    CHECK(pvkBindBufferMemory(device, blockBuffer, blockMemory, 0));
    CHECK(pvkMapMemory(device, blockMemory, 0, 64, &mapped));
    mvp = mapped;
    memset(mvp, 0, 64);

    PvkDescriptorSetLayoutBinding blockBinding = {
        .binding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
        .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_VERTEX,
    };
    PvkDescriptorSetLayoutCreateInfo setLayoutInfo = { .bindingCount = 1, .bindings = &blockBinding };
    CHECK(pvkCreateDescriptorSetLayout(device, &setLayoutInfo, &setLayout));
    PvkPipelineLayoutCreateInfo layoutInfo = { .setLayoutCount = 1, .setLayouts = &setLayout };
    CHECK(pvkCreatePipelineLayout(device, &layoutInfo, &layout));
    PvkDescriptorPoolSize poolSize = { .type = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = 1 };
    PvkDescriptorPoolCreateInfo poolInfo = { .maxSets = 1, .poolSizeCount = 1, .poolSizes = &poolSize };
    CHECK(pvkCreateDescriptorPool(device, &poolInfo, &descriptorPool));
    PvkDescriptorSetAllocateInfo setInfo = {
        .descriptorPool = descriptorPool, .descriptorSetCount = 1, .setLayouts = &setLayout,
    };
    CHECK(pvkAllocateDescriptorSets(device, &setInfo, &descriptorSet));
    PvkDescriptorBufferInfo blockDescriptor = { .buffer = blockBuffer, .offset = 0, .range = PVK_WHOLE_SIZE };
    PvkWriteDescriptorSet write = {
        .dstSet = descriptorSet, .dstBinding = 0,
        .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &blockDescriptor,
    };
    pvkUpdateDescriptorSets(device, 1, &write);

    PvkPipelineShaderStageCreateInfo stages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = vs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = fs, .name = "main" },
    };
    PvkGraphicsPipelineCreateInfo pipelineInfo = {
        .stageCount     = 2,
        .stages         = stages,
        .layout         = layout,
        .bindingCount   = 1,
        .bindings       = &binding,
        .attributeCount = 2,
        .attributes     = attributes,
        .topology       = PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .viewport       = { 0.0f, 0.0f, WIDTH, HEIGHT, 0.0f, 1.0f },
        .colorBlend     = { .attachment = { .colorWriteMask = PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT
                                                             | PVK_COLOR_COMPONENT_B_BIT | PVK_COLOR_COMPONENT_A_BIT } },
        .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO },
    };
    CHECK(pvkCreateGraphicsPipeline(device, NULL, &pipelineInfo, &pipeline));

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

    /* Recorded once: one command buffer per swapchain image, submitted every frame the image is acquired. */
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkCommandBuffer cmd = cmds[i];
        PvkRenderingInfo rendering = {
            .renderArea = { 0, 0, WIDTH, HEIGHT },
            .colorAttachment = {
                .imageView  = views[i],
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = { .color = { { 0.1f, 0.1f, 0.2f, 1.0f } } },
            },
        };

        CHECK(pvkBeginCommandBuffer(cmd, &beginInfo));
        pvkCmdBeginRendering(cmd, &rendering);
        pvkCmdBindPipeline(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        pvkCmdBindDescriptorSets(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &descriptorSet, 0, NULL);
        pvkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &noOffset);
        pvkCmdBindIndexBuffer(cmd, indexBuffer, 0, PVK_INDEX_TYPE_UINT16);
        pvkCmdDrawIndexed(cmd, 3, 1, 0, 0, 0);
        pvkCmdEndRendering(cmd);
        CHECK(pvkEndCommandBuffer(cmd));
    }

    printf("triangle: running\n");

    for (unsigned frame = 0;; frame++) {
        uint32_t imageIndex;
        /* One lap every 4 seconds at 60 Hz; the offset is the column-major mat4's last column. */
        float angle = (float)frame * (2.0f * 3.14159265f / 240.0f);

        /* The draw reads the uniform buffer when it runs, so the previous frame must be done with it. */
        CHECK(pvkWaitForFences(device, 1, &fence));
        CHECK(pvkResetFences(device, 1, &fence));
        memset(mvp, 0, 64);
        mvp[0] = mvp[5] = mvp[10] = mvp[15] = 1.0f;
        mvp[12] = 0.3f * cosf(angle);
        mvp[13] = 0.3f * sinf(angle);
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
