/*
 * ps2vk pbr sample: a glTF model (DamagedHelmet) drawn with its whole
 * metallic-roughness material, in front of a sky.
 * The model mirrors its surroundings from a texture rendered every frame:
 * map_grid() bends the sky into a sphere map, every mip level of it. The EE
 * reads one level back for the soft light; the sun is a directional light.
 * The material is the sum of the draws pvklGetMaterialDraws() lists, with
 * the vertex shaders of pvklCreateMaterialShaders(). The frame's matrices are
 * in a uniform buffer written every frame; the draws are recorded once.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ps2vk.h"

#define WIDTH  640
#define HEIGHT 448

#define MODEL_FILE       "host:build/helmet.pvm"
#define SKY_FILE         "host:assets/sky.png" /* The sky all around: x once around the camera, y from straight up to straight down. */

#define CHECK(call)                                                       \
    do {                                                                  \
        PvkResult res_ = (call);                                          \
        if (res_ != PVK_SUCCESS) {                                        \
            printf("pbr: %s failed (%d)\n", #call, (int)res_);            \
            return 1;                                                     \
        }                                                                 \
    } while (0)

#define MAX_MATERIALS 4
#define MAX_MESHES    16
#define DISTANCE      2.3f /* from the camera to the model */
#define SKY_SEGMENTS  24   /* the sky grid's quads around the sphere */
#define SKY_RINGS     12   /* and from the sphere's top to its bottom */
#define SKY_VERTICES  ((SKY_SEGMENTS + 1) * (SKY_RINGS + 1))
#define TARGET_SIZE   128  /* the environment: the sphere map the model mirrors */
#define LEVELS        5    /* its mip levels: a smaller level is a blurrier mirror image */
#define READ_LEVEL    3    /* the level the EE reads back for the soft light */
#define READ_SIZE     (TARGET_SIZE >> READ_LEVEL)
#define MAP_N         16   /* quads across the grid that bends the sky into the sphere map */
#define MAP_COLUMNS   (2 * (MAP_N / 2 + 1))
#define MAP_VERTICES  (MAP_COLUMNS * (MAP_N + 1))
#define MAP_INDICES   (MAP_N * MAP_N * 6)

/* The sun: the unit direction to the sun and the sun's light on a surface facing the sun, 1 for white. */
static const float sunDirection[3] = { 0.005f, 0.860f, 0.511f };
static const float sunLight[3] = { 1.22f, 1.245f, 1.10f };

#define SKY_STRIP     ((SKY_SEGMENTS + 1) * 2) /* indices of one ring's triangle strip */

/* out = a * b. */
static void mat_mul(float *out, const float *a, const float *b)
{
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 4; k++)
            r[c * 4 + k] = a[k] * b[c * 4] + a[4 + k] * b[c * 4 + 1] + a[8 + k] * b[c * 4 + 2] + a[12 + k] * b[c * 4 + 3];
    memcpy(out, r, sizeof(r));
}

/* A rotation from a quaternion x, y, z, w. */
static void mat_quat(float *m, const float *q)
{
    float x = q[0], y = q[1], z = q[2], w = q[3];
    memset(m, 0, 16 * sizeof(float));
    m[0] = 1 - 2 * (y * y + z * z); m[1] = 2 * (x * y + z * w);     m[2] = 2 * (x * z - y * w);
    m[4] = 2 * (x * y - z * w);     m[5] = 1 - 2 * (x * x + z * z); m[6] = 2 * (y * z + x * w);
    m[8] = 2 * (x * z + y * w);     m[9] = 2 * (y * z - x * w);     m[10] = 1 - 2 * (x * x + y * y);
    m[15] = 1.0f;
}

/* A node's matrix from the root, and the same without translation and scale for the directions. */
static void node_matrix(const PvklModel *model, uint32_t index, float *world, float *rotation)
{
    float local[16], turn[16];

    mat_quat(world, (const float[4]){ 0.0f, 0.0f, 0.0f, 1.0f });
    memcpy(rotation, world, 16 * sizeof(float));
    for (; index != PVKL_NONE; index = model->nodes[index].parent) {
        const PvklNode *node = &model->nodes[index];

        mat_quat(turn, node->rotation);
        memcpy(local, turn, sizeof(local));
        for (int c = 0; c < 3; c++) {
            for (int r = 0; r < 3; r++)
                local[c * 4 + r] *= node->scale[c];
            local[12 + c] = node->translation[c];
        }
        mat_mul(world, local, world);
        mat_mul(rotation, turn, rotation);
    }
}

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

/* A flat grid for sky.vert to bend: x goes once around the sphere, y from its top to its bottom.
 * One triangle strip per ring. */
static void sky_grid(float (*grid)[2], uint16_t *indices)
{
    for (uint32_t j = 0; j <= SKY_RINGS; j++)
        for (uint32_t i = 0; i <= SKY_SEGMENTS; i++) {
            grid[j * (SKY_SEGMENTS + 1) + i][0] = (float)i / SKY_SEGMENTS;
            grid[j * (SKY_SEGMENTS + 1) + i][1] = (float)j / SKY_RINGS;
        }
    for (uint32_t j = 0; j < SKY_RINGS; j++)
        for (uint32_t i = 0; i <= SKY_SEGMENTS; i++) {
            indices[j * SKY_STRIP + i * 2]     = (uint16_t)(j * (SKY_SEGMENTS + 1) + i);
            indices[j * SKY_STRIP + i * 2 + 1] = (uint16_t)((j + 1) * (SKY_SEGMENTS + 1) + i);
        }
}

/* The sky as the sphere map keeps the sky: each grid point's direction looked up in the flat sky image. */
static void map_grid(float (*v)[4], uint16_t *idx)
{
    const int half = MAP_N / 2;

    for (int j = 0; j <= MAP_N; j++)
        for (int i = 0; i < MAP_COLUMNS; i++) {
            int left = i <= half;
            float s = left ? -1.0f + (float)i / half : (float)(i - half - 1) / half;
            float u = 1.0f - 2.0f * (float)j / MAP_N;
            float r2 = s * s + u * u, ss = s, uu = u;

            if (r2 > 1.0f) {
                float k = 1.0f / sqrtf(r2);
                ss *= k; uu *= k; r2 = 1.0f;
            }
            float nz = sqrtf(1.0f - r2);
            float dx = 2.0f * ss * nz, dy = 2.0f * uu * nz, dz = 2.0f * nz * nz - 1.0f;
            float around = atan2f(dx, -dz) / (2.0f * 3.14159265f);

            /* The image's seam lies straight ahead: the left half ends at 1, the right half starts at 0. */
            if (left && around <= 0.0f)
                around += 1.0f;
            if (dy > 1.0f) dy = 1.0f;
            if (dy < -1.0f) dy = -1.0f;
            float *o = v[j * MAP_COLUMNS + i];
            o[0] = s; o[1] = -u; o[2] = around; o[3] = 0.5f - asinf(dy) / 3.14159265f;
        }
    for (int j = 0; j < MAP_N; j++)
        for (int q = 0; q < MAP_N; q++) {
            int i = q < half ? q : q + 1;
            uint16_t a = (uint16_t)(j * MAP_COLUMNS + i), b = (uint16_t)(a + MAP_COLUMNS);

            *idx++ = a; *idx++ = b; *idx++ = a + 1;
            *idx++ = a + 1; *idx++ = b; *idx++ = b + 1;
        }
}

int main(void)
{
    PvkInstance instance;
    PvkPhysicalDevice physicalDevice;
    uint32_t physicalDeviceCount = 1, imageCount = 2;
    PvkDevice device;
    PvkQueue queue;
    PvkSwapchain swapchain;
    PvkImage images[2], depth, sky, target;
    PvkImageView views[2], depthView, skyView, targetView, levelViews[LEVELS];
    PvkDeviceMemory depthMemory, frameMemory, skyMemory, skyStagingMemory, targetMemory;
    PvkBuffer skyStaging;
    PvklImage skyPicture;
    PvkShaderModule mapVs;
    PvkPipeline mapPipelines[LEVELS];
    PvkBuffer mapBuffers[2], readBuffer; /* the map grid's vertices and indices; the level read back */
    PvkDeviceMemory mapMemory[2], readMemory;
    const uint8_t *readTexels;
    static float mapGrid[MAP_VERTICES][4];
    static uint16_t mapIndices[MAP_INDICES];
    float irradiance[16];
    PvkDeviceMemory skyBufferMemory[2];
    PvkBuffer frameBuffer;
    PvkBuffer skyBuffers[2]; /* the sky grid's vertices and indices */
    PvkSampler sampler, skySampler;
    PvkShaderModule skyVs, skyFs;
    PvkDescriptorSetLayout skySetLayout;
    PvkDescriptorSet skySet;
    PvkPipelineLayout skyLayout;
    PvkPipeline skyPipeline;
    static float skyGrid[SKY_VERTICES][2];
    static uint16_t skyIndices[SKY_RINGS * SKY_STRIP];
    PvkShaderModule vs[PVKL_MATERIAL_PASS_COUNT], fs[PVKL_MATERIAL_FRAGMENT_COUNT];
    PvkDescriptorSetLayout setLayout;
    PvkDescriptorPool descriptorPool;
    PvklMaterialSet materialSets[MAX_MESHES];
    PvklMaterialDraw draws[MAX_MATERIALS][PVKL_MAX_MATERIAL_DRAWS];
    uint32_t drawCounts[MAX_MATERIALS];
    PvkPipelineLayout layout;
    PvkPipeline pipelines[MAX_MATERIALS][PVKL_MAX_MATERIAL_DRAWS][2]; /* [0] front faces, [1] back faces of a double-sided material */
    PvkCommandPool commandPool, modelPool;
    PvkCommandBuffer cmds[2], uploadCmd, modelCmd;
    PvkFence fence;
    PvkSemaphore imageAvailable, renderDone;
    PvklModel model;
    PvklMaterialFrame *frame;
    float proj[16], nodes[MAX_MESHES][16], nodeRotations[MAX_MESHES][16];
    void *mapped;

    PvkInstanceCreateInfo instanceInfo = { .applicationName = "pbr" };
    CHECK(pvkCreateInstance(&instanceInfo, &instance));
    CHECK(pvkEnumeratePhysicalDevices(instance, &physicalDeviceCount, &physicalDevice));
    PvkDeviceQueueCreateInfo queueInfo = { .queueFamilyIndex = 0, .queueCount = 1 };
    /* The sky's pipeline clips, which is a feature to turn on. */
    PvkPhysicalDeviceDepthClipEnableFeatures clipFeatures = {
        .sType = PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES, .depthClipEnable = 1,
    };
    PvkDeviceCreateInfo deviceInfo = {
        .sType = PVK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &clipFeatures,
        .queueCreateInfoCount = 1, .queueCreateInfos = &queueInfo,
    };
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

    /* The sky's texture, from a PNG file. */
    CHECK(pvklLoadImage(SKY_FILE, PVK_FORMAT_CT16, PVK_FORMAT_UNDEFINED, &skyPicture));
    {
        PvkImageCreateInfo skyInfo = { .width = skyPicture.width, .height = skyPicture.height, .format = skyPicture.format };
        PvkBufferCreateInfo stagingInfo = { .size = skyPicture.texelSize };
        PvkMemoryRequirements req;
        PvkMemoryAllocateInfo memoryInfo = { 0 };

        CHECK(pvkCreateImage(device, &skyInfo, &sky));
        pvkGetImageMemoryRequirements(device, sky, &req);
        memoryInfo.allocationSize = req.size;
        CHECK(pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                 &memoryInfo.memoryTypeIndex));
        CHECK(pvkAllocateMemory(device, &memoryInfo, &skyMemory));
        CHECK(pvkBindImageMemory(device, sky, skyMemory, 0));
        PvkImageViewCreateInfo skyViewInfo = { .image = sky, .levelCount = 1 };
        CHECK(pvkCreateImageView(device, &skyViewInfo, &skyView));
        CHECK(pvkCreateBuffer(device, &stagingInfo, &skyStaging));
        pvkGetBufferMemoryRequirements(device, skyStaging, &req);
        memoryInfo.allocationSize = req.size;
        CHECK(pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                 &memoryInfo.memoryTypeIndex));
        CHECK(pvkAllocateMemory(device, &memoryInfo, &skyStagingMemory));
        CHECK(pvkBindBufferMemory(device, skyStaging, skyStagingMemory, 0));
        CHECK(pvkMapMemory(device, skyStagingMemory, 0, skyPicture.texelSize, &mapped));
        memcpy(mapped, skyPicture.texels, skyPicture.texelSize);
        pvkUnmapMemory(device, skyStagingMemory);
    }

    /* The environment: a texture the model's surroundings are rendered into every frame, as a sphere map.
     * One view per mip level to render into, one view of all levels to sample. */
    {
        PvkImageCreateInfo targetInfo = {
            .width = TARGET_SIZE, .height = TARGET_SIZE, .format = PVK_FORMAT_CT32, .mipLevels = LEVELS,
            .usage = PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | PVK_IMAGE_USAGE_SAMPLED_BIT | PVK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        };
        PvkMemoryRequirements req;
        PvkMemoryAllocateInfo memoryInfo = { 0 };

        CHECK(pvkCreateImage(device, &targetInfo, &target));
        pvkGetImageMemoryRequirements(device, target, &req);
        memoryInfo.allocationSize = req.size;
        CHECK(pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                 &memoryInfo.memoryTypeIndex));
        CHECK(pvkAllocateMemory(device, &memoryInfo, &targetMemory));
        CHECK(pvkBindImageMemory(device, target, targetMemory, 0));
        PvkImageViewCreateInfo viewInfo = { .image = target, .levelCount = LEVELS };
        CHECK(pvkCreateImageView(device, &viewInfo, &targetView));
        for (uint32_t l = 0; l < LEVELS; l++) {
            PvkImageViewCreateInfo levelInfo = { .image = target, .baseMipLevel = l, .levelCount = 1 };
            CHECK(pvkCreateImageView(device, &levelInfo, &levelViews[l]));
        }
    }
    memset(irradiance, 0, sizeof(irradiance));

    /* One PvklMaterialFrame block per mesh and one for the sky, kept mapped; the sky grid's vertices and indices. */
    sky_grid(skyGrid, skyIndices);
    map_grid(mapGrid, mapIndices);
    PvkBufferCreateInfo bufferInfos[6] = {
        { .size = (MAX_MESHES + 1) * sizeof(PvklMaterialFrame) }, { .size = sizeof(skyGrid) }, { .size = sizeof(skyIndices) },
        { .size = sizeof(mapGrid) }, { .size = sizeof(mapIndices) }, { .size = READ_SIZE * READ_SIZE * 4 },
    };
    PvkBuffer *buffers[6] = { &frameBuffer, &skyBuffers[0], &skyBuffers[1], &mapBuffers[0], &mapBuffers[1], &readBuffer };
    PvkDeviceMemory *bufferMemory[6] = {
        &frameMemory, &skyBufferMemory[0], &skyBufferMemory[1], &mapMemory[0], &mapMemory[1], &readMemory,
    };
    const void *bufferData[6] = { NULL, skyGrid, skyIndices, mapGrid, mapIndices, NULL };
    for (uint32_t i = 0; i < 6; i++) {
        PvkMemoryRequirements req;
        PvkMemoryAllocateInfo memoryInfo = { 0 };

        CHECK(pvkCreateBuffer(device, &bufferInfos[i], buffers[i]));
        pvkGetBufferMemoryRequirements(device, *buffers[i], &req);
        memoryInfo.allocationSize = req.size;
        CHECK(pvklFindMemoryType(physicalDevice, req.memoryTypeBits, PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                 &memoryInfo.memoryTypeIndex));
        CHECK(pvkAllocateMemory(device, &memoryInfo, bufferMemory[i]));
        CHECK(pvkBindBufferMemory(device, *buffers[i], *bufferMemory[i], 0));
        if (bufferData[i]) {
            CHECK(pvkMapMemory(device, *bufferMemory[i], 0, bufferInfos[i].size, &mapped));
            memcpy(mapped, bufferData[i], bufferInfos[i].size);
            pvkUnmapMemory(device, *bufferMemory[i]);
        }
    }
    CHECK(pvkMapMemory(device, frameMemory, 0, (MAX_MESHES + 1) * sizeof(PvklMaterialFrame), &mapped));
    frame = mapped;
    memset(frame, 0, (MAX_MESHES + 1) * sizeof(*frame));
    /* The level of the environment the GS copies back every frame, kept mapped. */
    CHECK(pvkMapMemory(device, readMemory, 0, READ_SIZE * READ_SIZE * 4, &mapped));
    memset(mapped, 0, READ_SIZE * READ_SIZE * 4);
    readTexels = mapped;

    CHECK(pvklLoadModel(physicalDevice, device, MODEL_FILE, &model));
    if (!model.meshCount || model.meshCount > MAX_MESHES || !model.materialCount || model.materialCount > MAX_MATERIALS) {
        printf("pbr: %s must hold 1 to %d meshes and 1 to %d materials\n", MODEL_FILE, MAX_MESHES, MAX_MATERIALS);
        return 1;
    }
    /* The pipelines are made from the first mesh: tools/meshc gives every mesh of a file the same vertex formats. */
    const PvklMesh *mesh = &model.meshes[0];
    for (uint32_t i = 0; i < model.meshCount; i++) {
        const PvklMesh *other = &model.meshes[i];

        if (other->material == PVKL_NONE || model.materials[other->material].baseColorTexture == PVKL_NONE ||
            other->attributeCount != mesh->attributeCount || other->topology != mesh->topology) {
            printf("pbr: the meshes of %s must have a material, one topology and the same vertex attributes\n", MODEL_FILE);
            return 1;
        }
        node_matrix(&model, other->node, nodes[i], nodeRotations[i]);
    }

    PvkSamplerCreateInfo samplerInfo = { .magFilter = PVK_FILTER_LINEAR, .minFilter = PVK_FILTER_LINEAR };
    CHECK(pvkCreateSampler(device, &samplerInfo, &sampler));
    CHECK(pvklCreateMaterialShaders(device, vs, fs));

    /* The sets of each mesh, from pvklCreateMaterialSet: the material's textures and factors, the mesh's frame
     * block and the environment, and one more set per color channel the environment is mirrored in. */
    PvkDescriptorSetLayoutBinding setBindings[PVKL_MATERIAL_BINDING_ENVIRONMENT + 1];
    for (uint32_t i = 0; i <= PVKL_MATERIAL_BINDING_ENVIRONMENT; i++) {
        int block = i == PVKL_MATERIAL_BINDING_FACTORS || i == PVKL_MATERIAL_BINDING_FRAME;
        setBindings[i] = (PvkDescriptorSetLayoutBinding){
            .binding = i, .descriptorCount = 1,
            .descriptorType = block ? PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .stageFlags = block ? PVK_SHADER_STAGE_VERTEX : PVK_SHADER_STAGE_FRAGMENT,
        };
    }
    PvkDescriptorSetLayoutCreateInfo setLayoutInfo = {
        .bindingCount = PVKL_MATERIAL_BINDING_ENVIRONMENT + 1, .bindings = setBindings,
    };
    CHECK(pvkCreateDescriptorSetLayout(device, &setLayoutInfo, &setLayout));
    PvkPipelineLayoutCreateInfo layoutInfo = { .setLayoutCount = 1, .setLayouts = &setLayout };
    CHECK(pvkCreatePipelineLayout(device, &layoutInfo, &layout));
    PvkDescriptorPoolSize poolSizes[] = {
        { .type = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = PVKL_MATERIAL_SET_COUNT * 6 * model.meshCount + 1 },
        { .type = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = PVKL_MATERIAL_SET_COUNT * 2 * model.meshCount + 1 },
    };
    PvkDescriptorPoolCreateInfo poolInfo = {
        .maxSets = PVKL_MATERIAL_SET_COUNT * model.meshCount + 1, .poolSizeCount = 2, .poolSizes = poolSizes,
    };
    CHECK(pvkCreateDescriptorPool(device, &poolInfo, &descriptorPool));
    memset(materialSets, 0, sizeof(materialSets));
    memset(pipelines, 0, sizeof(pipelines));
    for (uint32_t k = 0; k < model.meshCount; k++) {
        PvklMaterialSetCreateInfo setInfo = {
            .physicalDevice = physicalDevice, .descriptorPool = descriptorPool, .setLayout = setLayout, .sampler = sampler,
            .frame = { .buffer = frameBuffer, .offset = k * sizeof(PvklMaterialFrame), .range = sizeof(PvklMaterialFrame) },
            .environment = targetView, .environmentLevels = LEVELS,
            .roughness = model.meshes[k].roughness, .distance = DISTANCE,
        };
        CHECK(pvklCreateMaterialSet(&model, model.meshes[k].material, &setInfo, &materialSets[k]));
    }
    for (uint32_t k = 0; k < model.materialCount; k++) {
        const PvklMaterial *material = &model.materials[k];

        /* The draws of the material's alpha mode, in order. */
        drawCounts[k] = PVKL_MAX_MATERIAL_DRAWS;
        pvklGetMaterialDraws(material, targetView, &drawCounts[k], draws[k]);
        for (uint32_t i = 0; i < drawCounts[k]; i++) {
            const PvklMaterialDraw *draw = &draws[k][i];

            /* The draw's pipeline: the draw's shaders, vertex attributes, blend and depth state, and the material's cull mode. */
            PvkVertexInputAttribute attributes[4];
            uint32_t attributeCount = 0;
            for (uint32_t n = 0; n < draw->locationCount; n++)
                for (uint32_t a = 0; a < mesh->attributeCount; a++)
                    if (mesh->attributes[a].location == draw->locations[n])
                        attributes[attributeCount++] = mesh->attributes[a];
            if (attributeCount != draw->locationCount) {
                printf("pbr: %s lacks a vertex attribute the material's draws read\n", MODEL_FILE);
                return 1;
            }
            for (int side = 0; side <= (int)material->doubleSided; side++) {
            /* Constant 1: NORMAL_SIGN, -1 for the back faces of a double-sided material. */
            float normalSign = side ? -1.0f : 1.0f;
            PvkSpecializationMapEntry entry = { .constantID = 1, .offset = 0, .size = sizeof(float) };
            PvkSpecializationInfo alphaInfo = {
                .mapEntryCount = 1, .mapEntries = &entry, .dataSize = sizeof(normalSign), .data = &normalSign,
            };
            PvkPipelineShaderStageCreateInfo stages[] = {
                { .stage = PVK_SHADER_STAGE_VERTEX,   .module = vs[draw->pass], .name = "main", .specializationInfo = &alphaInfo },
                { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = fs[draw->fragment], .name = "main" },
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
                    .blendEnable         = draw->blendEnable,
                    .srcColorBlendFactor = draw->srcColorBlendFactor,
                    .dstColorBlendFactor = draw->dstColorBlendFactor,
                    .colorBlendOp        = PVK_BLEND_OP_ADD,
                    .colorWriteMask      = draw->colorWriteMask,
                } },
                .depthAttachmentFormat = PVK_FORMAT_Z16,
                .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                    .cullMode = side ? PVK_CULL_MODE_FRONT_BIT : PVK_CULL_MODE_BACK_BIT,
                                    .frontFace = PVK_FRONT_FACE_COUNTER_CLOCKWISE },
                .depthStencil   = { .depthTestEnable = 1, .depthWriteEnable = draw->depthWriteEnable,
                                    .depthCompareOp = draw->depthCompareOp },
            };
            CHECK(pvkCreateGraphicsPipeline(device, NULL, &pipelineInfo, &pipelines[k][i][side]));
            }
        }
    }

    /* The sky: its own shaders, a set with the sky texture and the camera's matrix, and one pipeline that
     * passes every depth and writes none, so the model draws over the sky. */
    CHECK(pvklLoadShader(device, "host:build/sky_vert.pvs", &skyVs));
    CHECK(pvklLoadShader(device, "host:build/sky_frag.pvs", &skyFs));
    /* The image's left and right edges are one direction, so the texture repeats around. */
    PvkSamplerCreateInfo skySamplerInfo = {
        .magFilter = PVK_FILTER_LINEAR, .minFilter = PVK_FILTER_LINEAR,
        .addressModeU = PVK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeV = PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    };
    CHECK(pvkCreateSampler(device, &skySamplerInfo, &skySampler));
    PvkDescriptorSetLayoutBinding skyBindings[] = {
        { .binding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1,
          .stageFlags = PVK_SHADER_STAGE_FRAGMENT },
        { .binding = 1, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = 1,
          .stageFlags = PVK_SHADER_STAGE_VERTEX },
    };
    PvkDescriptorSetLayoutCreateInfo skySetLayoutInfo = { .bindingCount = 2, .bindings = skyBindings };
    CHECK(pvkCreateDescriptorSetLayout(device, &skySetLayoutInfo, &skySetLayout));
    PvkPipelineLayoutCreateInfo skyLayoutInfo = { .setLayoutCount = 1, .setLayouts = &skySetLayout };
    CHECK(pvkCreatePipelineLayout(device, &skyLayoutInfo, &skyLayout));
    PvkDescriptorSetAllocateInfo skySetInfo = {
        .descriptorPool = descriptorPool, .descriptorSetCount = 1, .setLayouts = &skySetLayout,
    };
    CHECK(pvkAllocateDescriptorSets(device, &skySetInfo, &skySet));
    PvkDescriptorImageInfo skyImageInfo = { .sampler = skySampler, .imageView = skyView };
    /* The sky's block is the mvp at the start of the frame block behind the meshes' blocks. */
    PvkDescriptorBufferInfo skyBlockInfo = {
        .buffer = frameBuffer, .offset = MAX_MESHES * sizeof(PvklMaterialFrame), .range = 16 * sizeof(float),
    };
    PvkWriteDescriptorSet skyWrites[] = {
        { .dstSet = skySet, .dstBinding = 0, .descriptorType = PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
          .imageInfo = &skyImageInfo },
        { .dstSet = skySet, .dstBinding = 1, .descriptorType = PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .bufferInfo = &skyBlockInfo },
    };
    pvkUpdateDescriptorSets(device, 2, skyWrites);
    PvkPipelineShaderStageCreateInfo skyStages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = skyVs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = skyFs, .name = "main" },
    };
    PvkVertexInputBinding skyVertexBinding = { .binding = 0, .stride = sizeof(skyGrid[0]) };
    PvkVertexInputAttribute skyAttribute = { .location = 0, .binding = 0, .format = PVK_FORMAT_R32G32_SFLOAT, .offset = 0 };
    /* Part of the sphere is behind the camera: VU1 drops the triangles with a vertex there. */
    PvkPipelineRasterizationDepthClipStateCreateInfo skyClip = {
        .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO, .depthClipEnable = 1,
    };
    PvkGraphicsPipelineCreateInfo skyPipelineInfo = {
        .stageCount     = 2,
        .stages         = skyStages,
        .layout         = skyLayout,
        .bindingCount   = 1,
        .bindings       = &skyVertexBinding,
        .attributeCount = 1,
        .attributes     = &skyAttribute,
        .topology       = PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
        .viewport       = { 0.0f, 0.0f, WIDTH, HEIGHT, 0.0f, 1.0f },
        .scissor        = { 0, 0, WIDTH, HEIGHT },
        .colorBlend     = { .attachment = {
            .colorWriteMask = PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT | PVK_COLOR_COMPONENT_B_BIT,
        } },
        .depthAttachmentFormat = PVK_FORMAT_Z16,
        .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .pNext = &skyClip,
                            .cullMode = PVK_CULL_MODE_BACK_BIT, .frontFace = PVK_FRONT_FACE_COUNTER_CLOCKWISE },
        .depthStencil   = { .depthTestEnable = 1, .depthWriteEnable = 0, .depthCompareOp = PVK_COMPARE_OP_ALWAYS },
    };
    CHECK(pvkCreateGraphicsPipeline(device, NULL, &skyPipelineInfo, &skyPipeline));

    /* The sky into the environment: skymap.vert places the grid in the sphere map; one pipeline per mip level,
     * whose viewport is the level's size. No depth buffer: the sky is all that is drawn. */
    CHECK(pvklLoadShader(device, "host:build/skymap_vert.pvs", &mapVs));
    PvkPipelineShaderStageCreateInfo mapStages[] = {
        { .stage = PVK_SHADER_STAGE_VERTEX,   .module = mapVs, .name = "main" },
        { .stage = PVK_SHADER_STAGE_FRAGMENT, .module = skyFs, .name = "main" },
    };
    PvkVertexInputBinding mapBinding = { .binding = 0, .stride = sizeof(mapGrid[0]) };
    PvkVertexInputAttribute mapAttribute = { .location = 0, .binding = 0, .format = PVK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 };
    for (uint32_t l = 0; l < LEVELS; l++) {
        PvkGraphicsPipelineCreateInfo mapInfo = {
            .stageCount     = 2,
            .stages         = mapStages,
            .layout         = skyLayout,
            .bindingCount   = 1,
            .bindings       = &mapBinding,
            .attributeCount = 1,
            .attributes     = &mapAttribute,
            .topology       = PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
            .viewport       = { 0.0f, 0.0f, TARGET_SIZE >> l, TARGET_SIZE >> l, 0.0f, 1.0f },
            .scissor        = { 0, 0, TARGET_SIZE >> l, TARGET_SIZE >> l },
            .colorBlend     = { .attachment = {
                .colorWriteMask = PVK_COLOR_COMPONENT_R_BIT | PVK_COLOR_COMPONENT_G_BIT | PVK_COLOR_COMPONENT_B_BIT
                                  | PVK_COLOR_COMPONENT_A_BIT,
            } },
            .depthAttachmentFormat = PVK_FORMAT_UNDEFINED,
            .rasterization  = { .sType = PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                .cullMode = PVK_CULL_MODE_NONE, .frontFace = PVK_FRONT_FACE_COUNTER_CLOCKWISE },
        };
        CHECK(pvkCreateGraphicsPipeline(device, NULL, &mapInfo, &mapPipelines[l]));
    }

    PvkCommandPoolCreateInfo commandPoolInfo = { .flags = 0, .maxQwords = 65535 };
    CHECK(pvkCreateCommandPool(device, &commandPoolInfo, &commandPool));
    /* Room for the indices of every pass's draws: an indexed draw copies its indices into the recording. */
    PvkCommandPoolCreateInfo modelPoolInfo = { .flags = 0, .maxQwords = 8 * 65535 };
    CHECK(pvkCreateCommandPool(device, &modelPoolInfo, &modelPool));
    PvkCommandBufferAllocateInfo cmdInfo = {
        .commandPool = commandPool, .level = PVK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2,
    };
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, cmds));
    cmdInfo.commandBufferCount = 1;
    CHECK(pvkAllocateCommandBuffers(device, &cmdInfo, &uploadCmd));
    PvkCommandBufferAllocateInfo modelCmdInfo = {
        .commandPool = modelPool, .level = PVK_COMMAND_BUFFER_LEVEL_SECONDARY, .commandBufferCount = 1,
    };
    CHECK(pvkAllocateCommandBuffers(device, &modelCmdInfo, &modelCmd));
    CHECK(pvkCreateFence(device, NULL, &fence));
    CHECK(pvkCreateSemaphore(device, NULL, &imageAvailable));
    CHECK(pvkCreateSemaphore(device, NULL, &renderDone));
    PvkCommandBufferBeginInfo beginInfo = { .flags = 0 };

    /* Upload the model's textures and the sky's, once. */
    CHECK(pvkBeginCommandBuffer(uploadCmd, &beginInfo));
    CHECK(pvklUploadModelTextures(&model, uploadCmd));
    {
        PvkBufferImageCopy copy = {
            .imageSubresource = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = 0, .layerCount = 1 },
            .imageExtent      = { skyPicture.width, skyPicture.height, 1 },
        };
        PvkImageMemoryBarrier barrier = {
            .dstAccessMask = PVK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = PVK_IMAGE_LAYOUT_UNDEFINED, .newLayout = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .image = sky,
            .subresourceRange = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1 },
        };

        pvkCmdPipelineBarrier(uploadCmd, PVK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, PVK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL,
                              0, NULL, 1, &barrier);
        pvkCmdCopyBufferToImage(uploadCmd, skyStaging, sky, PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier.srcAccessMask = PVK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = PVK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout     = PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout     = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        pvkCmdPipelineBarrier(uploadCmd, PVK_PIPELINE_STAGE_TRANSFER_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL,
                              0, NULL, 1, &barrier);
    }
    CHECK(pvkEndCommandBuffer(uploadCmd));
    PvkSubmitInfo uploadSubmit = { .commandBufferCount = 1, .commandBuffers = &uploadCmd };
    CHECK(pvkQueueSubmit(queue, 1, &uploadSubmit, fence));
    CHECK(pvkWaitForFences(device, 1, &fence));
    pvklFreeModelStaging(&model);
    pvkDestroyBuffer(device, skyStaging);
    pvkFreeMemory(device, skyStagingMemory);
    pvklFreeImage(&skyPicture);

    /* Recorded once: the sky's and every mesh's draws, in a secondary command buffer both swapchain images' recordings execute. */
    PvkCommandBufferInheritanceInfo inheritance = { .depthAttachmentFormat = PVK_FORMAT_Z16 };
    PvkCommandBufferBeginInfo modelBegin = {
        .flags = PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT, .inheritanceInfo = &inheritance,
    };
    CHECK(pvkBeginCommandBuffer(modelCmd, &modelBegin));
    /* The sky first: one triangle strip per ring of the grid. */
    size_t skyOffset = 0;
    pvkCmdBindPipeline(modelCmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline);
    pvkCmdBindDescriptorSets(modelCmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, skyLayout, 0, 1, &skySet, 0, NULL);
    pvkCmdBindVertexBuffers(modelCmd, 0, 1, &skyBuffers[0], &skyOffset);
    pvkCmdBindIndexBuffer(modelCmd, skyBuffers[1], 0, PVK_INDEX_TYPE_UINT16);
    for (uint32_t j = 0; j < SKY_RINGS; j++)
        pvkCmdDrawIndexed(modelCmd, SKY_STRIP, 1, j * SKY_STRIP, 0, 0);
    pvkCmdBindIndexBuffer(modelCmd, model.indexBuffer, 0, PVK_INDEX_TYPE_UINT16);
    /* The meshes with alpha mode BLEND come last, over the finished picture of the others. */
    for (int blended = 0; blended < 2; blended++)
        for (uint32_t k = 0; k < model.meshCount; k++) {
            const PvklMesh *drawn = &model.meshes[k];
            PvkBuffer vertexBuffers[PVKL_MAX_MESH_ATTRIBUTES];
            size_t vertexOffsets[PVKL_MAX_MESH_ATTRIBUTES];

            if ((model.materials[drawn->material].alphaMode == PVKL_ALPHA_MODE_BLEND) != blended)
                continue;
            for (uint32_t a = 0; a < drawn->attributeCount; a++) {
                vertexBuffers[a] = model.vertexBuffer;
                vertexOffsets[a] = drawn->vertexOffsets[a];
            }
            pvkCmdBindVertexBuffers(modelCmd, 0, drawn->attributeCount, vertexBuffers, vertexOffsets);
            /* A double-sided material's back faces first, with the normal turned around. */
            for (int side = 1; side >= 0; side--)
                for (uint32_t i = 0; i < drawCounts[drawn->material]; i++) {
                    const PvklMaterialDraw *draw = &draws[drawn->material][i];

                    if (!pipelines[drawn->material][i][side])
                        continue;
                    /* The material's set, or the set of the color channel the draw mirrors. */
                    pvkCmdBindDescriptorSets(modelCmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1,
                                             &materialSets[k].sets[draw->set], 0, NULL);
                    pvkCmdBindPipeline(modelCmd, PVK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[drawn->material][i][side]);
                    pvkCmdDrawIndexed(modelCmd, drawn->indexCount, 1, drawn->firstIndex, 0, 0);
                }
        }
    CHECK(pvkEndCommandBuffer(modelCmd));

    /* Recorded once per swapchain image: the attachments are fixed in a recording. */
    for (uint32_t i = 0; i < imageCount; i++) {
        PvkRenderingInfo rendering = {
            .flags      = PVK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT,
            .renderArea = { 0, 0, WIDTH, HEIGHT },
            .colorAttachment = {
                .imageView  = views[i],
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_STORE,
                /* Alpha 0: nothing is mirrored where a MASK or BLEND mesh draws nothing. */
                .clearValue = { .color = { { 0.10f, 0.10f, 0.12f, 0.0f } } },
            },
            .depthAttachment = {
                .imageView  = depthView,
                .loadOp     = PVK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp    = PVK_ATTACHMENT_STORE_OP_DONT_CARE,
                .clearValue = { .depthStencil = { .depth = 1.0f } },
            },
        };

        CHECK(pvkBeginCommandBuffer(cmds[i], &beginInfo));
        /* First the surroundings into every level of the environment. The model's draws of the last frame
         * sampled the texture; UNDEFINED, since every level is drawn whole. */
        PvkImageSubresourceRange targetRange = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .levelCount = LEVELS, .layerCount = 1 };
        PvkImageMemoryBarrier toAttachment = {
            .srcAccessMask = PVK_ACCESS_SHADER_READ_BIT, .dstAccessMask = PVK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = PVK_IMAGE_LAYOUT_UNDEFINED, .newLayout = PVK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .image = target, .subresourceRange = targetRange,
        };
        PvkImageMemoryBarrier toRead = {
            .srcAccessMask = PVK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = PVK_ACCESS_TRANSFER_READ_BIT,
            .oldLayout = PVK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = PVK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .image = target, .subresourceRange = targetRange,
        };
        PvkImageMemoryBarrier toSampled = {
            .srcAccessMask = PVK_ACCESS_TRANSFER_READ_BIT, .dstAccessMask = PVK_ACCESS_SHADER_READ_BIT,
            .oldLayout = PVK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .newLayout = PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = PVK_QUEUE_FAMILY_IGNORED,
            .image = target, .subresourceRange = targetRange,
        };
        PvkBufferImageCopy readCopy = {
            .imageSubresource = { .aspectMask = PVK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = READ_LEVEL, .layerCount = 1 },
            .imageExtent      = { READ_SIZE, READ_SIZE, 1 },
        };
        size_t mapOffset = 0;

        pvkCmdPipelineBarrier(cmds[i], PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              0, 0, NULL, 0, NULL, 1, &toAttachment);
        for (uint32_t l = 0; l < LEVELS; l++) {
            PvkRenderingInfo toTexture = {
                .renderArea = { 0, 0, TARGET_SIZE >> l, TARGET_SIZE >> l },
                .colorAttachment = {
                    .imageView = levelViews[l], .loadOp = PVK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = PVK_ATTACHMENT_STORE_OP_STORE,
                    .clearValue = { .color = { { 0.0f, 0.0f, 0.0f, 1.0f } } },
                },
            };

            pvkCmdBeginRendering(cmds[i], &toTexture);
            pvkCmdBindPipeline(cmds[i], PVK_PIPELINE_BIND_POINT_GRAPHICS, mapPipelines[l]);
            pvkCmdBindDescriptorSets(cmds[i], PVK_PIPELINE_BIND_POINT_GRAPHICS, skyLayout, 0, 1, &skySet, 0, NULL);
            pvkCmdBindVertexBuffers(cmds[i], 0, 1, &mapBuffers[0], &mapOffset);
            pvkCmdBindIndexBuffer(cmds[i], mapBuffers[1], 0, PVK_INDEX_TYPE_UINT16);
            pvkCmdDrawIndexed(cmds[i], MAP_INDICES, 1, 0, 0, 0);
            pvkCmdEndRendering(cmds[i]);
        }
        /* The EE reads one small level back for the soft light; then the model's draws sample the texture. */
        pvkCmdPipelineBarrier(cmds[i], PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, PVK_PIPELINE_STAGE_TRANSFER_BIT,
                              0, 0, NULL, 0, NULL, 1, &toRead);
        pvkCmdCopyImageToBuffer(cmds[i], target, PVK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readBuffer, 1, &readCopy);
        pvkCmdPipelineBarrier(cmds[i], PVK_PIPELINE_STAGE_TRANSFER_BIT, PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 1, &toSampled);
        pvkCmdBeginRendering(cmds[i], &rendering);
        pvkCmdExecuteCommands(cmds[i], 1, &modelCmd);
        pvkCmdEndRendering(cmds[i]);
        CHECK(pvkEndCommandBuffer(cmds[i]));
    }

    mat_perspective(proj, 60.0f * 3.14159265f / 180.0f, 4.0f / 3.0f, 0.5f, 20.0f);
    /* The camera does not turn, so the sky's matrix is the projection, written once. */
    memcpy(frame[MAX_MESHES].mvp, proj, sizeof(proj));

    for (unsigned frameNumber = 0;; frameNumber++) {
        uint32_t imageIndex;
        float angle = (float)frameNumber * 0.01f;
        float turn[4] = { 0.0f, sinf(angle * 0.5f), 0.0f, cosf(angle * 0.5f) }, turned[16];

        /* The fence says the last submission has run, so the uniform buffer may be rewritten. */
        CHECK(pvkWaitForFences(device, 1, &fence));
        CHECK(pvkResetFences(device, 1, &fence));
        /* The soft light, from the level of the environment the last frame read back. */
        pvklGetEnvironmentIrradiance(readTexels, READ_SIZE, irradiance);

        /* The camera sits at the origin and looks down -z; the model turns DISTANCE in front. */
        mat_quat(turned, turn);
        for (uint32_t k = 0; k < model.meshCount; k++) {
            float world[16], rotation[16];

            mat_mul(world, turned, nodes[k]);
            mat_mul(rotation, turned, nodeRotations[k]);
            world[14] -= DISTANCE;
            mat_mul(frame[k].mvp, proj, world);
            memcpy(frame[k].model, world, sizeof(world));
            mat_mul(frame[k].irradiance, irradiance, rotation);
            /* The direction to the camera, +z, in the mesh's space: the rotation's transpose times +z. */
            for (int c = 0; c < 3; c++)
                frame[k].eye[c] = rotation[c * 4 + 2];
            frame[k].eye[3] = 0.04f;
            /* The direction to the sun in the mesh's space, by the same transpose. */
            for (int c = 0; c < 3; c++) {
                frame[k].sun[c] = rotation[c * 4] * sunDirection[0] + rotation[c * 4 + 1] * sunDirection[1]
                                + rotation[c * 4 + 2] * sunDirection[2];
                frame[k].sunLight[c] = sunLight[c];
            }
        }

        CHECK(pvkAcquireNextImage(device, swapchain, UINT64_MAX, imageAvailable, NULL, &imageIndex));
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
