/*
 * ps2vk lighting sample: a slowly turning sphere lit by a directional light
 * that orbits it. The camera matrix, the light and the model rotation live in
 * three uniform buffers in one descriptor set; the light's and the rotation's
 * buffers are rewritten every frame, and the draw reads them when the command
 * buffer is submitted. The material color is a push constant. The draw is
 * recorded once per swapchain image and the recording is submitted every
 * frame. The vertex shader computes the dot
 * product of normal and light per vertex; the lit intensity comes from a ramp
 * texture the GS looks up per pixel, so the day/night line stays a clean curve.
 * The ramp is uploaded on the transfer queue (the GIF DMA channel, PATH3) and
 * handed to the graphics queue with a semaphore and a pair of queue family
 * ownership barriers, so the CPU never waits for the upload.
 * A specialization constant set when the pipeline is created switches the
 * lighting off, leaving the plain material color.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math3d.h>

#include "ps2vk.h"

#define WIDTH  640
#define HEIGHT 448
#define LIGHTING_OFF 0 /* 1 builds the pipeline with the vertex shader's LIGHTING constant off */

#define CHECK(call)                                                       \
    do {                                                                  \
        PvkResult res_ = (call);                                          \
        if (res_ != PVK_SUCCESS) {                                        \
            printf("lighting: %s failed (%d)\n", #call, (int)res_);       \
            return 1;                                                     \
        }                                                                 \
    } while (0)

/* One vertex: position and normal, each a vec4. */
typedef struct {
    float pos[4];
    float normal[4];
} Vertex;

/* The uniform blocks, laid out as the shader declares them (std140). */
typedef struct {
    MATRIX viewProj;
} Camera;

typedef struct {
    float direction[4];
    float color[4];
} Light;

typedef struct {
    MATRIX model;
} Object;

/* The push constant block. */
typedef struct {
    float material[4];
} Push;

/* The lighting ramp: texel x holds the intensity for dot product
 * (x / 255 - 0.5) / 0.49609375, the inverse of the vertex shader's mapping,
 * clamped below at the ambient level. GS modulate treats 0x80 as 1.0, so the
 * ramp tops out there and the vertex color is multiplied by at most 1. */
#define RAMP_WIDTH  256
#define RAMP_HEIGHT 8
#define AMBIENT     0.1f

static void build_ramp(uint32_t *pixels)
{
    for (int x = 0; x < RAMP_WIDTH; x++) {
        float d = ((float)x / (RAMP_WIDTH - 1) - 0.5f) / 0.49609375f;
        float v = AMBIENT + (1.0f - AMBIENT) * (d > 0.0f ? (d < 1.0f ? d : 1.0f) : 0.0f);
        uint32_t c = (uint32_t)(v * 128.0f + 0.5f);
        for (int y = 0; y < RAMP_HEIGHT; y++)
            pixels[y * RAMP_WIDTH + x] = 0x80000000u | (c << 16) | (c << 8) | c;
    }
}

/* A unit sphere of RINGS bands of SEGMENTS quads, two triangles each. The
 * normal of a unit sphere's point is the point itself. */
#define RINGS    32
#define SEGMENTS 64
#define VERTEX_COUNT ((RINGS + 1) * (SEGMENTS + 1))
#define INDEX_COUNT  (RINGS * SEGMENTS * 6)

static void build_sphere(Vertex *v, uint16_t *idx)
{
    for (int r = 0; r <= RINGS; r++) {
        float phi = 3.14159265f * (float)r / RINGS;   /* 0 at the top, pi at the bottom */
        for (int s = 0; s <= SEGMENTS; s++) {
            float theta = 2.0f * 3.14159265f * (float)s / SEGMENTS;
            Vertex *p = &v[r * (SEGMENTS + 1) + s];
            p->pos[0] = sinf(phi) * cosf(theta);
            p->pos[1] = cosf(phi);
            p->pos[2] = sinf(phi) * sinf(theta);
            p->pos[3] = 1.0f;
            p->normal[0] = p->pos[0];
            p->normal[1] = p->pos[1];
            p->normal[2] = p->pos[2];
            p->normal[3] = 0.0f;
        }
    }
    for (int r = 0; r < RINGS; r++) {
        for (int s = 0; s < SEGMENTS; s++) {
            uint16_t a = (uint16_t)(r * (SEGMENTS + 1) + s), b = (uint16_t)(a + SEGMENTS + 1);
            uint16_t *t = idx + (r * SEGMENTS + s) * 6;
            t[0] = a; t[1] = b;     t[2] = a + 1;
            t[3] = b; t[4] = b + 1; t[5] = a + 1;
        }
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

int main(void)
{
    PvkInstance instance;
    PvkPhysicalDevice physicalDevice;
    uint32_t physicalDeviceCount = 1;
    PvkDevice device;
    PvkQueue queue;
    PvkSwapchain swapchain;
    PvkImage images[2], depth, ramp;
    PvkImageView views[2], depthView, rampView;
    PvkSampler rampSampler;
    uint32_t imageCount = 2;
    PvkBuffer vertexBuffer, indexBuffer, cameraBuffer, lightBuffer, objectBuffer, rampBuffer;
    PvkDeviceMemory objectMemory;
    Object *object;
    PvkDeviceMemory depthMemory, rampMemory, vertexMemory, indexMemory, cameraMemory, lightMemory, rampBufferMemory;
    PvkShaderModule vs, fs;
    PvkDescriptorSetLayout setLayout;
    PvkDescriptorPool descriptorPool;
    PvkDescriptorSet descriptorSet;
    PvkPipelineLayout layout;
    PvkPipeline pipeline;
    PvkCommandPool commandPool, transferPool;
    PvkCommandBuffer cmds[2], acquireCmd, uploadCmd;
    PvkFence fence;
    PvkSemaphore imageAvailable, renderDone, rampUploaded;
    PvkQueue transferQueue;
    PvkQueueFamilyProperties families[PVK_MAX_QUEUE_FAMILIES];
    uint32_t familyCount = PVK_MAX_QUEUE_FAMILIES, graphicsFamily = ~0u, transferFamily = ~0u;
    void *mapped;
    Camera *camera;
    Light *light;
    static Vertex vertices[VERTEX_COUNT];
    static uint16_t indices[INDEX_COUNT];
    MATRIX proj, view;
    VECTOR back = { 0.0f, 0.0f, -3.5f, 1.0f };

    build_sphere(vertices, indices);

    PvkInstanceCreateInfo instanceInfo = { .applicationName = "lighting" };
    CHECK(pvkCreateInstance(&instanceInfo, &instance));
    CHECK(pvkEnumeratePhysicalDevices(instance, &physicalDeviceCount, &physicalDevice));
    /* The graphics family draws (and presents); a family with TRANSFER but not GRAPHICS copies alongside it. */
    pvkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &familyCount, families);
    for (uint32_t i = 0; i < familyCount; i++) {
        if (families[i].queueFlags & PVK_QUEUE_GRAPHICS_BIT && graphicsFamily == ~0u)
            graphicsFamily = i;
        else if (families[i].queueFlags & PVK_QUEUE_TRANSFER_BIT && transferFamily == ~0u)
            transferFamily = i;
    }
    if (graphicsFamily == ~0u || transferFamily == ~0u) {
        printf("lighting: no graphics or no transfer-only queue family\n");
        return 1;
    }
    PvkDeviceQueueCreateInfo queueInfos[2] = {
        { .queueFamilyIndex = graphicsFamily, .queueCount = 1 },
        { .queueFamilyIndex = transferFamily, .queueCount = 1 },
    };
    PvkDeviceCreateInfo deviceInfo = { .sType = PVK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 2, .queueCreateInfos = queueInfos };
    CHECK(pvkCreateDevice(physicalDevice, &deviceInfo, &device));
    pvkGetDeviceQueue(device, graphicsFamily, 0, &queue);
    pvkGetDeviceQueue(device, transferFamily, 0, &transferQueue);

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
    PvkImageCreateInfo rampInfo = { .width = RAMP_WIDTH, .height = RAMP_HEIGHT, .format = PVK_FORMAT_CT32 };
    CHECK(pvkCreateImage(device, &rampInfo, &ramp));
    PvkMemoryRequirements rampReq;
    pvkGetImageMemoryRequirements(device, ramp, &rampReq);
    uint32_t rampMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, rampReq.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             &rampMemoryType));
    PvkMemoryAllocateInfo rampMemoryInfo = {
        .allocationSize  = rampReq.size,
        .memoryTypeIndex = rampMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &rampMemoryInfo, &rampMemory));
    CHECK(pvkBindImageMemory(device, ramp, rampMemory, 0));
    PvkImageViewCreateInfo depthViewInfo = { .image = depth, .levelCount = 1 };
    CHECK(pvkCreateImageView(device, &depthViewInfo, &depthView));
    PvkImageViewCreateInfo rampViewInfo = { .image = ramp, .levelCount = 1 };
    CHECK(pvkCreateImageView(device, &rampViewInfo, &rampView));
    /* Clamp to edge: a dot product past either end of the ramp reads its end
     * texel instead of wrapping round to the other end. */
    PvkSamplerCreateInfo rampSamplerInfo = {
        .magFilter = PVK_FILTER_LINEAR, .minFilter = PVK_FILTER_LINEAR,
        .addressModeU = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    };
    CHECK(pvkCreateSampler(device, &rampSamplerInfo, &rampSampler));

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

    /* The camera is written once; the light stays mapped and is rewritten
     * every frame before the draw is recorded. */
    PvkBufferCreateInfo cameraInfo = { .size = sizeof(Camera) };
    CHECK(pvkCreateBuffer(device, &cameraInfo, &cameraBuffer));
    PvkMemoryRequirements cameraBufferReq;
    pvkGetBufferMemoryRequirements(device, cameraBuffer, &cameraBufferReq);
    uint32_t cameraBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, cameraBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &cameraBufferMemoryType));
    PvkMemoryAllocateInfo cameraMemoryInfo = {
        .allocationSize  = cameraBufferReq.size,
        .memoryTypeIndex = cameraBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &cameraMemoryInfo, &cameraMemory));
    CHECK(pvkBindBufferMemory(device, cameraBuffer, cameraMemory, 0));
    CHECK(pvkMapMemory(device, cameraMemory, 0, sizeof(Camera), &mapped));
    camera = mapped;
    mat_perspective(proj, 60.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, 0.5f, 10.0f); /* the display is 4:3 */
    matrix_unit(view);
    matrix_translate(view, view, back);
    matrix_multiply(camera->viewProj, view, proj);
    pvkUnmapMemory(device, cameraMemory);

    PvkBufferCreateInfo lightInfo = { .size = sizeof(Light) };
    CHECK(pvkCreateBuffer(device, &lightInfo, &lightBuffer));
    PvkMemoryRequirements lightBufferReq;
    pvkGetBufferMemoryRequirements(device, lightBuffer, &lightBufferReq);
    uint32_t lightBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, lightBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &lightBufferMemoryType));
    PvkMemoryAllocateInfo lightMemoryInfo = {
        .allocationSize  = lightBufferReq.size,
        .memoryTypeIndex = lightBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &lightMemoryInfo, &lightMemory));
    CHECK(pvkBindBufferMemory(device, lightBuffer, lightMemory, 0));
    CHECK(pvkMapMemory(device, lightMemory, 0, sizeof(Light), &mapped));
    light = mapped;
    memset(light, 0, sizeof(*light));
    light->color[0] = 1.0f; light->color[1] = 0.95f; light->color[2] = 0.85f; light->color[3] = 1.0f;

    /* The model rotation stays mapped too and is rewritten every frame. */
    PvkBufferCreateInfo objectInfo = { .size = sizeof(Object) };
    CHECK(pvkCreateBuffer(device, &objectInfo, &objectBuffer));
    PvkMemoryRequirements objectBufferReq;
    pvkGetBufferMemoryRequirements(device, objectBuffer, &objectBufferReq);
    uint32_t objectBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, objectBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &objectBufferMemoryType));
    PvkMemoryAllocateInfo objectMemoryInfo = {
        .allocationSize  = objectBufferReq.size,
        .memoryTypeIndex = objectBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &objectMemoryInfo, &objectMemory));
    CHECK(pvkBindBufferMemory(device, objectBuffer, objectMemory, 0));
    CHECK(pvkMapMemory(device, objectMemory, 0, sizeof(Object), &mapped));
    object = mapped;
    memset(object, 0, sizeof(*object));

    /* The ramp's pixels: a staging buffer, uploaded once below. */
    PvkBufferCreateInfo rampBufferInfo = { .size = RAMP_WIDTH * RAMP_HEIGHT * 4 };
    CHECK(pvkCreateBuffer(device, &rampBufferInfo, &rampBuffer));
    PvkMemoryRequirements rampBufferReq;
    pvkGetBufferMemoryRequirements(device, rampBuffer, &rampBufferReq);
    uint32_t rampBufferMemoryType;
    CHECK(pvklFindMemoryType(physicalDevice, rampBufferReq.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                             &rampBufferMemoryType));
    PvkMemoryAllocateInfo rampBufferMemoryInfo = {
        .allocationSize  = rampBufferReq.size,
        .memoryTypeIndex = rampBufferMemoryType,
    };
    CHECK(pvkAllocateMemory(device, &rampBufferMemoryInfo, &rampBufferMemory));
    CHECK(pvkBindBufferMemory(device, rampBuffer, rampBufferMemory, 0));
    CHECK(pvkMapMemory(device, rampBufferMemory, 0, rampBufferInfo.size, &mapped));
    build_ramp(mapped);
    pvkUnmapMemory(device, rampBufferMemory);

    CHECK(pvklLoadShader(device, "host:build/lighting_vert.pvs", &vs));
    CHECK(pvklLoadShader(device, "host:build/lighting_frag.pvs", &fs));

    PvkVertexInputBinding binding = { .binding = 0, .stride = sizeof(Vertex) };
    size_t noOffset = 0;
    PvkVertexInputAttribute attributes[] = {
        { .location = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
        { .location = 1, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 16 },
    };

    /* Set 0: the camera at binding 0, the light at binding 1 and the model rotation at binding 3,
     * read by the vertex shader; the ramp at binding 2, sampled by the fragment shader. */
    PvkDescriptorSetLayoutBinding bindings[] = {
        { .binding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_VERTEX },
        { .binding = 1, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_VERTEX },
        { .binding = 2, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_FRAGMENT },
        { .binding = 3, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
          .descriptorCount = 1, .stageFlags = PVK_SHADER_STAGE_VERTEX },
    };
    PvkDescriptorSetLayoutCreateInfo setLayoutInfo = { .bindingCount = 4, .bindings = bindings };
    CHECK(pvkCreateDescriptorSetLayout(device, &setLayoutInfo, &setLayout));

    PvkPushConstantRange pushRange = { .stageFlags = PVK_SHADER_STAGE_VERTEX, .offset = 0, .size = sizeof(Push) };
    PvkPipelineLayoutCreateInfo layoutInfo = {
        .setLayoutCount = 1, .setLayouts = &setLayout,
        .pushConstantRangeCount = 1, .pushConstantRanges = &pushRange,
    };
    CHECK(pvkCreatePipelineLayout(device, &layoutInfo, &layout));

    PvkDescriptorPoolSize poolSizes[] = {
        { .type = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = 3 },
        { .type = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1 },
    };
    PvkDescriptorPoolCreateInfo poolInfo = { .maxSets = 1, .poolSizeCount = 2, .poolSizes = poolSizes };
    CHECK(pvkCreateDescriptorPool(device, &poolInfo, &descriptorPool));
    PvkDescriptorSetAllocateInfo setInfo = {
        .descriptorPool = descriptorPool, .descriptorSetCount = 1, .setLayouts = &setLayout,
    };
    CHECK(pvkAllocateDescriptorSets(device, &setInfo, &descriptorSet));
    PvkDescriptorBufferInfo cameraDescriptor = { .buffer = cameraBuffer, .offset = 0, .range = PVK_WHOLE_SIZE };
    PvkDescriptorBufferInfo lightDescriptor  = { .buffer = lightBuffer,  .offset = 0, .range = PVK_WHOLE_SIZE };
    PvkDescriptorBufferInfo objectDescriptor = { .buffer = objectBuffer, .offset = 0, .range = PVK_WHOLE_SIZE };
    PvkDescriptorImageInfo rampDescriptor = { .sampler = rampSampler, .imageView = rampView };
    PvkWriteDescriptorSet writes[] = {
        { .dstSet = descriptorSet, .dstBinding = 0,
          .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &cameraDescriptor },
        { .dstSet = descriptorSet, .dstBinding = 1,
          .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &lightDescriptor },
        { .dstSet = descriptorSet, .dstBinding = 2,
          .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .imageInfo = &rampDescriptor },
        { .dstSet = descriptorSet, .dstBinding = 3,
          .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &objectDescriptor },
    };
    pvkUpdateDescriptorSets(device, 4, writes);

    /* The lighting switch. The shader's default is lit; set LIGHTING_OFF to
     * build the pipeline with the lighting off instead. The value becomes an
     * immediate in the pipeline's copy of the VU1 code, so the vertex shader
     * reads no push constant or uniform for it. */
    uint32_t off = 0;
    PvkSpecializationMapEntry lightingEntry = { .constantID = 0, .offset = 0, .size = sizeof(off) };
    PvkSpecializationInfo lightingOff = {
        .mapEntryCount = 1, .mapEntries = &lightingEntry, .dataSize = sizeof(off), .data = &off,
    };
    PvkPipelineShaderStageCreateInfo stages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = vs, .name = "main", .specializationInfo = LIGHTING_OFF ? &lightingOff : NULL },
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
        .depthAttachmentFormat = PVK_FORMAT_Z24,
        .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO },
        .depthStencil   ={ .depthTestEnable = 1, .depthWriteEnable = 1, .depthCompareOp = PVK_COMPARE_OP_LESS },
    };
    CHECK(pvkCreateGraphicsPipeline(device, NULL, &pipelineInfo, &pipeline));

    /* A pool records for the queue family it was created for. It holds every recording at once:
     * the draw for each swapchain image and the acquire barrier. */
    PvkCommandPoolCreateInfo commandPoolInfo = { .flags = 0, .queueFamilyIndex = graphicsFamily, .maxQwords = 3 * 4096 };
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &commandPool));
    PvkCommandBufferAllocateInfo cmdInfo = {
        .commandPool = commandPool, .level = PVK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2,
    };
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, cmds));
    cmdInfo.commandBufferCount = 1;
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, &acquireCmd));
    PvkCommandPoolCreateInfo transferPoolInfo = { .flags = 0, .queueFamilyIndex = transferFamily };
    CHECK(pvkCreateCommandPool(device, &transferPoolInfo, &transferPool));
    PvkCommandBufferAllocateInfo uploadInfo = {
        .commandPool = transferPool, .level = PVK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &uploadInfo, &uploadCmd));
    CHECK(pvkCreateFence(device, NULL, &fence));
    CHECK(pvkCreateSemaphore(device, NULL, &imageAvailable));
    CHECK(pvkCreateSemaphore(device, NULL, &renderDone));
    CHECK(pvkCreateSemaphore(device, NULL, &rampUploaded));
    PvkCommandBufferBeginInfo beginInfo = { .flags = 0 };

    /* Upload the ramp on the transfer queue. The ramp is EXCLUSIVE to one queue family at a time, so
     * the transfer queue releases it to the graphics family after the copy, and the first frame's
     * command buffer acquires it before drawing; the semaphore orders the two submissions. */
    CHECK(pvkBeginCommandBuffer(uploadCmd, &beginInfo));
    /* Before the upload: the ramp is new, so there is nothing to wait for; UNDEFINED says so. */
    PvkImageMemoryBarrier toTransfer = {
        .dstAccessMask       = PVK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout           = PVK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout           = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED, /* no handover yet */
        .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
        .image               = ramp,
        .subresourceRange    = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1 },
    };
    pvkCmdPipelineBarrier(uploadCmd, PVK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, PVK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                          0, NULL, 0, NULL, 1, &toTransfer);
    PvkBufferImageCopy copy = {
        .imageSubresource = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = 0, .layerCount = 1 },
        .imageExtent      = { RAMP_WIDTH, RAMP_HEIGHT, 1 },
    };
    pvkCmdCopyBufferToImage(uploadCmd, rampBuffer, ramp, PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    /* Release: the transfer family's writes are done; the graphics family takes the ramp over.
     * On the PS2 a transfer queue barrier records nothing: the GS takes the copies in order. */
    PvkImageMemoryBarrier release = {
        .srcAccessMask       = PVK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask       = 0,
        .oldLayout           = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout           = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = transferFamily,
        .dstQueueFamilyIndex = graphicsFamily,
        .image               = ramp,
        .subresourceRange    = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1 },
    };
    pvkCmdPipelineBarrier(uploadCmd, PVK_PIPELINE_STAGE_TRANSFER_BIT, PVK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                          0, NULL, 0, NULL, 1, &release);
    CHECK(pvkEndCommandBuffer(uploadCmd));
    PvkSubmitInfo uploadSubmit = {
        .commandBufferCount = 1, .commandBuffers = &uploadCmd,
        .signalSemaphoreCount = 1, .signalSemaphores = &rampUploaded,
    };
    CHECK(pvkQueueSubmit(transferQueue, 1, &uploadSubmit, NULL));

    printf("lighting: running\n");

    /* Recorded once, submitted once in front of the first frame's draw. */
    CHECK(pvkBeginCommandBuffer(acquireCmd, &beginInfo));
        /* Acquire: the graphics family takes the ramp over before the first draw samples it.
         * On the PS2 this barrier records a VIF FLUSHA and a GS TEXFLUSH. */
        PvkImageMemoryBarrier acquire = {
            .srcAccessMask       = 0,
            .dstAccessMask       = PVK_ACCESS_SHADER_READ_BIT,
            .oldLayout           = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout           = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = transferFamily,
            .dstQueueFamilyIndex = graphicsFamily,
            .image               = ramp,
            .subresourceRange    = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1 },
        };
        pvkCmdPipelineBarrier(acquireCmd, PVK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                              0, NULL, 0, NULL, 1, &acquire);
    CHECK(pvkEndCommandBuffer(acquireCmd));

    /* Recorded once: one command buffer per swapchain image, submitted every frame the image is acquired. */
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkCommandBuffer cmd = cmds[i];
        Push push = { .material = { 0.9f, 0.5f, 0.3f, 1.0f } };
        PvkRenderingInfo rendering = {
            .renderArea = { 0, 0, WIDTH, HEIGHT },
            .colorAttachment = {
                .imageView  = views[i],
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = { .color = { { 0.05f, 0.05f, 0.1f, 1.0f } } },
            },
            .depthAttachment = {
                .imageView  = depthView,
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_DONT_CARE,
                .clearValue = { .depthStencil = { .depth = 1.0f } },
            },
        };

        CHECK(pvkBeginCommandBuffer(cmd, &beginInfo));
        pvkCmdBeginRendering(cmd, &rendering);
        pvkCmdBindPipeline(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        pvkCmdBindDescriptorSets(cmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &descriptorSet, 0, NULL);
        pvkCmdPushConstants(cmd, layout, PVK_SHADER_STAGE_VERTEX, 0, sizeof(push), &push);
        pvkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &noOffset);
        pvkCmdBindIndexBuffer(cmd, indexBuffer, 0, PVK_INDEX_TYPE_UINT16);
        pvkCmdDrawIndexed(cmd, INDEX_COUNT, 1, 0, 0, 0);
        pvkCmdEndRendering(cmd);
        CHECK(pvkEndCommandBuffer(cmd));
    }

    for (unsigned frame = 0;; frame++) {
        uint32_t imageIndex;
        VECTOR spin = { 0.4f, (float)frame * 0.01f, 0.0f, 0.0f };
        float orbit;
        MATRIX model;

        matrix_unit(model);
        matrix_rotate(model, model, spin);   /* spin about y, tilted towards the camera */

        /* The draw reads the uniform buffers when it runs, so the previous frame must be done with them. */
        CHECK(pvkWaitForFences(device, 1, &fence));
        CHECK(pvkResetFences(device, 1, &fence));
        memcpy(object->model, model, sizeof(model));
        /* The light circles the sphere once every 600 frames, a little above it. */
        orbit = (float)frame * 2.0f * 3.14159265f / 600.0f;
        light->direction[0] = cosf(orbit) * 0.8f;
        light->direction[1] = 0.6f;
        light->direction[2] = sinf(orbit) * 0.8f;
        /* imageAvailable is signaled when the image leaves the screen; the draw waits for it. */
        CHECK(pvkAcquireNextImage(device, swapchain, UINT64_MAX, imageAvailable, NULL, &imageIndex));

        /* The draw waits for the image (and, the first time, for the ramp upload) and signals renderDone;
         * the present waits for renderDone. The chain waits whole, so each stage only documents what its
         * wait protects: the color writes, and the texture reads. */
        PvkSemaphore waits[2] = { imageAvailable, rampUploaded };
        PvkPipelineStageFlags waitStages[2] = { PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                               PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT };
        /* The first frame runs the acquire barrier in front of the draw. */
        PvkCommandBuffer run[2] = { acquireCmd, cmds[imageIndex] };
        PvkSubmitInfo submit = {
            .waitSemaphoreCount   = frame == 0 ? 2 : 1, .waitSemaphores = waits, .waitDstStageMask = waitStages,
            .commandBufferCount   = frame == 0 ? 2 : 1, .commandBuffers = frame == 0 ? run : run + 1,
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
