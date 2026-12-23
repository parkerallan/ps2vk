/**
 * @file ps2vk.h
 * @brief ps2vk - a Vulkan-like graphics API for the PlayStation 2.
 *
 *
 * Functions conceptually follow Vulkan, but instead use the "pvk" prefix.
 *
 */
#ifndef PS2VK_H
#define PS2VK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ======================================================================== */
/**
 * @defgroup common Results and formats
 * @brief Result codes, data formats, structure types and allocation callbacks used throughout the API.
 * @{
 */

/** @brief Result codes. */
typedef enum PvkResult {
    PVK_SUCCESS                        = 0,           /**< The call succeeded. */
    PVK_NOT_READY                      = 1,           /**< pvkAcquireNextImage() with timeout 0: no image is free. */
    PVK_TIMEOUT                        = 2,           /**< pvkAcquireNextImage() with a timeout: no image came free in that time, or none will until a present. */
    PVK_INCOMPLETE                     = 5,           /**< The array given was too small for every result. */
    PVK_ERROR_OUT_OF_HOST_MEMORY       = -1,          /**< EE main RAM allocation failed. */
    PVK_ERROR_OUT_OF_DEVICE_MEMORY     = -2,          /**< Not enough GS VRAM. */
    PVK_ERROR_INITIALIZATION_FAILED    = -3,          /**< Hardware setup failed. */
    PVK_ERROR_FEATURE_NOT_PRESENT      = -8,          /**< The PS2 or ps2vk doesn't support this yet. */
    PVK_ERROR_FORMAT_NOT_SUPPORTED     = -11,         /**< The format can't be used here. */
    PVK_ERROR_INVALID_SHADER           = -1000012000, /**< The shader code is missing or broken. */
    PVK_ERROR_VALIDATION_FAILED        = -1000011001  /**< Invalid use of the API; details are printed. */
} PvkResult;

/**
 * @brief Names the struct a pNext chain entry is.
 *
 * A struct with an sType member holds its own value there. Its pNext member
 * is NULL or points at another such struct that adds parameters to it; the
 * library walks the chain, reads the structs it knows by their sType and
 * skips the others.
 */
typedef enum PvkStructureType {
    PVK_STRUCTURE_TYPE_DEVICE_CREATE_INFO                            = 3,          /**< PvkDeviceCreateInfo. */
    PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO                     = 16,         /**< PvkShaderModuleCreateInfo. */
    PVK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO       = 21,         /**< PvkPipelineTessellationStateCreateInfo. */
    PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO      = 23,         /**< PvkPipelineRasterizationStateCreateInfo. */
    PVK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO                  = 29,         /**< PvkComputePipelineCreateInfo. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2                    = 1000059000, /**< PvkPhysicalDeviceFeatures2. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2                  = 1000059001, /**< PvkPhysicalDeviceProperties2. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES    = 1000102000, /**< PvkPhysicalDeviceDepthClipEnableFeatures. */
    PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO = 1000102001, /**< PvkPipelineRasterizationDepthClipStateCreateInfo. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES   = 1000259000, /**< PvkPhysicalDeviceLineRasterizationFeatures. */
    PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO = 1000259001, /**< PvkPipelineRasterizationLineStateCreateInfo. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_PROPERTIES = 1000259002, /**< PvkPhysicalDeviceLineRasterizationProperties. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT      = 1000328000, /**< PvkPhysicalDeviceMeshShaderFeaturesEXT. */
    PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT    = 1000328001, /**< PvkPhysicalDeviceMeshShaderPropertiesEXT. */
    PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_POLYGON_STATE_CREATE_INFO = 2000000000 /**< PS2 only: PvkPipelineRasterizationPolygonStateCreateInfo. */
} PvkStructureType;

/** @brief How long an allocation made through PvkAllocationCallbacks lives. */
typedef enum PvkSystemAllocationScope {
    PVK_SYSTEM_ALLOCATION_SCOPE_COMMAND  = 0, /**< Until the call that made it returns. */
    PVK_SYSTEM_ALLOCATION_SCOPE_OBJECT   = 1, /**< As long as the object being created. */
    PVK_SYSTEM_ALLOCATION_SCOPE_CACHE    = 2, /**< As long as a pipeline cache. */
    PVK_SYSTEM_ALLOCATION_SCOPE_DEVICE   = 3, /**< As long as the device. */
    PVK_SYSTEM_ALLOCATION_SCOPE_INSTANCE = 4  /**< As long as the instance. */
} PvkSystemAllocationScope;

/** @brief What memory reported to the internal allocation notifications holds. */
typedef enum PvkInternalAllocationType {
    PVK_INTERNAL_ALLOCATION_TYPE_EXECUTABLE = 0 /**< Code. */
} PvkInternalAllocationType;

/** @brief Returns size bytes aligned to alignment, or NULL when out of memory. */
typedef void *(*PFN_pvkAllocationFunction)(void *pUserData, size_t size, size_t alignment,
                                           PvkSystemAllocationScope allocationScope);
/** @brief Resizes pOriginal to size bytes aligned to alignment, keeping its contents. */
typedef void *(*PFN_pvkReallocationFunction)(void *pUserData, void *pOriginal, size_t size, size_t alignment,
                                             PvkSystemAllocationScope allocationScope);
/** @brief Frees memory the allocation or reallocation function returned; NULL does nothing. */
typedef void (*PFN_pvkFreeFunction)(void *pUserData, void *pMemory);
/** @brief Tells the application of memory the library allocated itself. */
typedef void (*PFN_pvkInternalAllocationNotification)(void *pUserData, size_t size,
                                                      PvkInternalAllocationType allocationType,
                                                      PvkSystemAllocationScope allocationScope);
/** @brief Tells the application of memory the library freed itself. */
typedef void (*PFN_pvkInternalFreeNotification)(void *pUserData, size_t size, PvkInternalAllocationType allocationType,
                                                PvkSystemAllocationScope allocationScope);

/**
 * @brief Host memory allocation callbacks for pvkCreateComputePipelines().
 *
 * A pipeline created with callbacks gets its struct and its VU1 program from
 * pfnAllocation with PVK_SYSTEM_ALLOCATION_SCOPE_OBJECT. pvkDestroyPipeline()
 * given the same callbacks frees the struct with pfnFree. The program may be
 * shared through a PvkPipelineCache with pipelines created later, so it keeps
 * a copy of the callbacks and frees itself with them when the last pipeline
 * or cache holding it lets go; the callbacks must stay valid until then.
 */
typedef struct PvkAllocationCallbacks {
    void                                 *pUserData;             /**< Passed to every callback. */
    PFN_pvkAllocationFunction             pfnAllocation;         /**< Allocates. */
    PFN_pvkReallocationFunction           pfnReallocation;       /**< Reallocates; ps2vk does not call it. */
    PFN_pvkFreeFunction                   pfnFree;               /**< Frees. */
    PFN_pvkInternalAllocationNotification pfnInternalAllocation; /**< NULL, or told of the library's own allocations; ps2vk makes none it reports. */
    PFN_pvkInternalFreeNotification       pfnInternalFree;       /**< NULL, or told of the library's own frees; ps2vk makes none it reports. */
} PvkAllocationCallbacks;

/**
 * @brief Data formats for vertex attributes and images.
 *
 * Vertex attribute formats are a vec4 of floats, or 1 to 4
 * components of 32-bit floats, 16-bit or 8-bit integers (see
 * PvkVertexInputBinding for how they are laid out). The shader always sees a
 * vec4: missing components read 0, a missing w reads 1; UNORM/SNORM integers
 * are scaled to 0..1 / -1..1 and USCALED/SSCALED are the integer's value.
 * Image formats are the GS's.
 *
 * A vertex is read by DMA for every draw, and VU1 holds about 430 qwords of
 * input per batch however the attributes are stored, so a smaller attribute
 * format means less main RAM, less DMA time per frame and nothing else: the
 * VIF widens the values on the way in and VU1 scales them with two or three
 * instructions per attribute. Each 8- or 16-bit attribute is a binding of its
 * own (see PvkVertexInputBinding).
 *
 * | Format | Bytes per vertex | VIF unpack | Shader sees | What you get |
 * | --- | --- | --- | --- | --- |
 * | PVK_FORMAT_R32G32B32A32_SFLOAT | 16 | V4-32 | the floats | Exact values; several may share one binding. Use when a vertex is rewritten by the CPU every frame, or when precision matters: positions of a large mesh, skinning weights that must sum to 1. |
 * | PVK_FORMAT_R32G32B32_SFLOAT, R32G32_SFLOAT, R32_SFLOAT | 12, 8, 4 | V3-32, V2-32, S-32 | the floats, w = 1 | Same precision without the padding of a vec4. Positions, 2D texture coordinates and scalars that need the full float range. |
 * | PVK_FORMAT_R16G16B16A16_SNORM, R16G16B16_SNORM, R16G16_SNORM, R16_SNORM | 8, 6, 4, 2 | V4-16, V3-16, V2-16, S-16 | -1..1 | 1/32767 steps, invisible for anything within a unit range. Normals, tangents, and the positions of a model that fits in a ±1 box (put the model's size in its matrix). |
 * | PVK_FORMAT_R16G16B16A16_UNORM, R16G16B16_UNORM, R16G16_UNORM, R16_UNORM | 8, 6, 4, 2 | V4-16, V3-16, V2-16, S-16 | 0..1 | 1/65535 steps. Texture coordinates for any texture the PS2 can hold (1024 texels at most, so 64 steps per texel), heights and other 0..1 fields. |
 * | PVK_FORMAT_R16G16B16A16_SSCALED/USCALED and the 3, 2, 1 component forms | 8, 6, 4, 2 | V4-16, V3-16, V2-16, S-16 | the integer | -32768..32767 or 0..65535 as a float. Positions on a world grid with the unit in a push constant or uniform, which is how PS2 games stored level geometry; indices such as bone numbers. |
 * | PVK_FORMAT_R8G8B8A8_SNORM, R8G8B8_SNORM, R8G8_SNORM, R8_SNORM | 4, 3, 2, 1 | V4-8, V3-8, V2-8, S-8 | -1..1 | 1/127 steps, enough for a normal when lighting is per vertex (the GS interpolates colors, not normals, so the shader's lighting result is what is smoothed). |
 * | PVK_FORMAT_R8G8B8A8_UNORM, R8G8B8_UNORM, R8G8_UNORM, R8_UNORM | 4, 3, 2, 1 | V4-8, V3-8, V2-8, S-8 | 0..1 | 1/255 steps: the GS itself only keeps 8 bits per color channel, so vertex colors lose nothing. Colors, blend weights, ambient occlusion. |
 * | PVK_FORMAT_R8G8B8A8_SSCALED/USCALED and the 3, 2, 1 component forms | 4, 3, 2, 1 | V4-8, V3-8, V2-8, S-8 | the integer | -128..127 or 0..255 as a float. Bone indices, material or palette numbers, anything the shader uses as a count. |
 *
 * The practical rule: colors as R8G8B8A8_UNORM, normals and texture
 * coordinates as 16-bit, positions as 16-bit when the model fits a known box
 * and float otherwise.
 */
typedef enum PvkFormat {
    PVK_FORMAT_UNDEFINED = 0,       /**< No format. */
    PVK_FORMAT_R32G32B32A32_SFLOAT, /**< Vertex attribute: 4 floats. */
    PVK_FORMAT_CT32,                /**< GS PSMCT32 color image (RGBA, 8 bits each; alpha 0x80 is opaque). */
    PVK_FORMAT_CT24,                /**< GS PSMCT24 texture or color table (RGB, 8 bits each, 3 bytes per texel). Reads as opaque. */
    PVK_FORMAT_CT16,                /**< GS PSMCT16 texture or color table, or GS PSMCT16S swapchain framebuffer (16 bits per pixel: R in bits 0-4, G 5-9, B 10-14, alpha bit 15). */
    PVK_FORMAT_T8,                  /**< GS PSMT8 texture: one byte per texel, an index into a 256-entry color table (PS2 only). */
    PVK_FORMAT_T4,                  /**< GS PSMT4 texture: 4 bits per texel, two per byte with the first in the low bits, an index into a 16-entry color table (PS2 only). */
    PVK_FORMAT_Z32,                 /**< GS PSMZ32 depth image. */
    PVK_FORMAT_Z24,                 /**< GS PSMZ24 depth image. */
    PVK_FORMAT_Z16,                 /**< GS PSMZ16 depth image. */
    PVK_FORMAT_R32G32B32_SFLOAT,    /**< Vertex attribute: 3 floats (VIF UNPACK V3-32). */
    PVK_FORMAT_R32G32_SFLOAT,       /**< Vertex attribute: 2 floats (V2-32). */
    PVK_FORMAT_R32_SFLOAT,          /**< Vertex attribute: 1 float (S-32). */
    PVK_FORMAT_R16G16B16A16_UNORM,  /**< Vertex attribute: 4 unsigned 16-bit integers, 0..65535 read as 0..1 (V4-16). */
    PVK_FORMAT_R16G16B16A16_SNORM,  /**< Vertex attribute: 4 signed 16-bit integers, -32767..32767 read as -1..1, -32768 as -1. */
    PVK_FORMAT_R16G16B16A16_USCALED,/**< Vertex attribute: 4 unsigned 16-bit integers read as their value. */
    PVK_FORMAT_R16G16B16A16_SSCALED,/**< Vertex attribute: 4 signed 16-bit integers read as their value. */
    PVK_FORMAT_R16G16B16_UNORM,     /**< Vertex attribute: 3 unsigned 16-bit integers (V3-16). */
    PVK_FORMAT_R16G16B16_SNORM,     /**< Vertex attribute: 3 signed 16-bit integers. */
    PVK_FORMAT_R16G16B16_USCALED,   /**< Vertex attribute: 3 unsigned 16-bit integers read as their value. */
    PVK_FORMAT_R16G16B16_SSCALED,   /**< Vertex attribute: 3 signed 16-bit integers read as their value. */
    PVK_FORMAT_R16G16_UNORM,        /**< Vertex attribute: 2 unsigned 16-bit integers (V2-16). */
    PVK_FORMAT_R16G16_SNORM,        /**< Vertex attribute: 2 signed 16-bit integers. */
    PVK_FORMAT_R16G16_USCALED,      /**< Vertex attribute: 2 unsigned 16-bit integers read as their value. */
    PVK_FORMAT_R16G16_SSCALED,      /**< Vertex attribute: 2 signed 16-bit integers read as their value. */
    PVK_FORMAT_R16_UNORM,           /**< Vertex attribute: 1 unsigned 16-bit integer (S-16). */
    PVK_FORMAT_R16_SNORM,           /**< Vertex attribute: 1 signed 16-bit integer. */
    PVK_FORMAT_R16_USCALED,         /**< Vertex attribute: 1 unsigned 16-bit integer read as its value. */
    PVK_FORMAT_R16_SSCALED,         /**< Vertex attribute: 1 signed 16-bit integer read as its value. */
    PVK_FORMAT_R8G8B8A8_UNORM,      /**< Vertex attribute: 4 unsigned bytes, 0..255 read as 0..1 (V4-8). */
    PVK_FORMAT_R8G8B8A8_SNORM,      /**< Vertex attribute: 4 signed bytes, -127..127 read as -1..1, -128 as -1. */
    PVK_FORMAT_R8G8B8A8_USCALED,    /**< Vertex attribute: 4 unsigned bytes read as their value. */
    PVK_FORMAT_R8G8B8A8_SSCALED,    /**< Vertex attribute: 4 signed bytes read as their value. */
    PVK_FORMAT_R8G8B8_UNORM,        /**< Vertex attribute: 3 unsigned bytes (V3-8). */
    PVK_FORMAT_R8G8B8_SNORM,        /**< Vertex attribute: 3 signed bytes. */
    PVK_FORMAT_R8G8B8_USCALED,      /**< Vertex attribute: 3 unsigned bytes read as their value. */
    PVK_FORMAT_R8G8B8_SSCALED,      /**< Vertex attribute: 3 signed bytes read as their value. */
    PVK_FORMAT_R8G8_UNORM,          /**< Vertex attribute: 2 unsigned bytes (V2-8). */
    PVK_FORMAT_R8G8_SNORM,          /**< Vertex attribute: 2 signed bytes. */
    PVK_FORMAT_R8G8_USCALED,        /**< Vertex attribute: 2 unsigned bytes read as their value. */
    PVK_FORMAT_R8G8_SSCALED,        /**< Vertex attribute: 2 signed bytes read as their value. */
    PVK_FORMAT_R8_UNORM,            /**< Vertex attribute: 1 unsigned byte (S-8). */
    PVK_FORMAT_R8_SNORM,            /**< Vertex attribute: 1 signed byte. */
    PVK_FORMAT_R8_USCALED,          /**< Vertex attribute: 1 unsigned byte read as its value. */
    PVK_FORMAT_R8_SSCALED           /**< Vertex attribute: 1 signed byte read as its value. */
} PvkFormat;

/** @} */

/* ======================================================================== */
/**
 * @defgroup device Instance and device
 * @brief Starting ps2vk and getting the graphics hardware ready.
 * @{
 */

/** @brief The connection to ps2vk. */
typedef struct PvkInstance_T      *PvkInstance;
/** @brief The graphics hardware as it can be queried before a device exists. The instance has exactly one. */
typedef struct PvkPhysicalDevice_T *PvkPhysicalDevice;
/** @brief The PS2 graphics hardware (EE DMA, VU1, GS). There is only one. */
typedef struct PvkDevice_T        *PvkDevice;
/**
 * @brief Where command buffers are submitted: one per queue family the device was created with.
 *
 * The graphics queue (family 0) sends its chains down DMA channel 1 through
 * VIF1 and PATH2; the transfer queue (family 1) sends its chains down DMA
 * channel 2 straight to the GIF through PATH3, so a texture upload runs
 * while VIF1 and VU1 feed draws. The GIF takes PATH2 and PATH3 packets in
 * turn, so the two queues interleave at GIF packet boundaries.
 */
typedef struct PvkQueue_T         *PvkQueue;
/**
 * @brief Lets the CPU wait until a submission has finished drawing, or an acquired swapchain image is free.
 *
 * Each submission ends with a GS FINISH and a GS SIGNAL whose ID names its
 * fence. The SIGNAL raises INTC_GS; the handler marks the fence signaled and
 * releases an EE semaphore, so a waiting thread sleeps instead of polling.
 * A fence given to pvkAcquireNextImage() is signaled the same way by the
 * vblank handler when the image leaves the screen.
 */
typedef struct PvkFence_T         *PvkFence;
/**
 * @brief Orders one queue operation after another without the CPU.
 *
 * Binary: a submission or an acquire signals it, and one later submission or
 * present waits for it, which resets it. The wait holds the waiting
 * operation back, not the CPU: a submission waiting on one stays in the
 * queue's ring and is started by an interrupt handler the moment the signal
 * arrives, the INTC_GS SIGNAL handler for a submission's signal or the
 * INTC_VBLANK_S handler for an acquire's; a present waiting on one is a
 * DISPFB write the vblank handler holds until the signal.
 */
typedef struct PvkSemaphore_T     *PvkSemaphore;

/** @brief Parameters for pvkCreateInstance(). */
typedef struct PvkInstanceCreateInfo {
    const char *applicationName; /**< Application name (informational). */
} PvkInstanceCreateInfo;

/** @brief What kind of device a physical device is. */
typedef enum PvkPhysicalDeviceType {
    PVK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU = 1 /**< The GS shares the console with the EE. */
} PvkPhysicalDeviceType;

/** @brief Length of PvkPhysicalDeviceProperties::deviceName. */
#define PVK_MAX_PHYSICAL_DEVICE_NAME_SIZE 256

/**
 * @brief Most mip levels a texture can have: the GS caps it at 7 (TEX1.MXL is 3
 * bits) whatever the size.
 */
#define PVK_MAX_MIP_LEVELS 7

/**
 * @brief What the hardware can do.
 *
 * The library checks against these same values, so a creation call that
 * stays within them does not fail for size.
 *
 * | Limit | Value | Where it comes from |
 * | --- | --- | --- |
 * | maxImageDimension2D | 1024 | GS TEX0.TW/TH are log2 sizes up to 10 |
 * | maxMipLevels (PS2 only) | PVK_MAX_MIP_LEVELS | TEX1.MXL |
 * | maxUniformBufferRange | PVK_MAX_UNIFORM_BYTES | the VU1 uniform area |
 * | maxPushConstantsSize | PVK_MAX_PUSH_CONSTANT_BYTES | 8 qwords of VU1 memory |
 * | maxBoundDescriptorSets | PVK_MAX_DESCRIPTOR_SETS | the set table in the command buffer |
 * | maxDescriptorSetBindings (PS2 only) | PVK_MAX_DESCRIPTOR_BINDINGS | the binding table of a set |
 * | maxPerStageDescriptorSamplers, maxPerStageDescriptorSampledImages | 1 | the GS has one TEX0 |
 * | maxPerStageDescriptorUniformBuffers | PVK_MAX_UNIFORM_BLOCKS | shaderc's block table |
 * | maxStorageBufferRange | PVK_MAX_STORAGE_BYTES | VU1 data memory (16384 bytes) less the dispatch header, the push constants and the invocation qwords |
 * | maxPerStageDescriptorStorageBuffers | PVK_MAX_STORAGE_BLOCKS | one VU1 integer register holds each block's address |
 * | maxTessellationGenerationLevel | PVK_MAX_TESSELLATION_LEVEL | the EE cuts a patch, so only the level's meaning bounds it |
 * | maxTessellationPatchSize | PVK_MAX_TESSELLATION_PATCH_SIZE | 32 control point records of 4 qwords are kept for the control shader |
 * | maxTessellationControlPerVertexInputComponents | 7 | a vertex shader writes one vec4, one vec2 and one float beside gl_Position |
 * | maxTessellationControlPerVertexOutputComponents | 28 | a control point of a patch record is gl_Position and 7 more qwords |
 * | maxTessellationControlPerPatchOutputComponents | 120 | a patch record has 30 qwords for the per-patch outputs |
 * | maxTessellationControlTotalOutputComponents | 1016 | 32 control points of 28, and the 120 per patch |
 * | maxTessellationEvaluationInputComponents | 28 | what a control point of a patch record holds |
 * | maxTessellationEvaluationOutputComponents | 7 | the GS takes one color (4), one texture coordinate pair (2) and one fog amount (1) per vertex |
 * | maxComputeWorkGroupCount | 65535 per axis | a 16-bit VU1 integer register counts an axis's work groups |
 * | maxComputeWorkGroupSize | PVK_MAX_COMPUTE_WORK_GROUP_SIZE per axis | VU1 keeps the invocation IDs as floats, exact below 16777216 |
 * | maxComputeWorkGroupInvocations | PVK_MAX_COMPUTE_WORK_GROUP_SIZE cubed | VU1 keeps gl_LocalInvocationIndex as a float, exact below 16777216 |
 * | maxVertexInputAttributes | PVK_MAX_VERTEX_INPUTS | one VU1 input qword each |
 * | maxVertexInputBindings | PVK_MAX_VERTEX_BINDINGS | one DMA REF per binding per batch |
 * | maxViewports | 1 | one XYOFFSET/SCISSOR pair |
 * | maxViewportDimensions | 2048 x 2048 | the 4096 primitive space minus the origin margin |
 * | viewportBoundsRange | -1024 to 3071 | XYOFFSET puts pixel 0 at 1024 of 4096 |
 * | maxFramebufferWidth, maxFramebufferHeight | 2048 | FRAME.FBW in 64-pixel units, DISPLAY height |
 * | maxColorAttachments | 1 | one FRAME register |
 * | maxDrawIndirectCount | 4294967295 | the EE reads each command when the chain reaches the draw |
 * | minUniformBufferOffsetAlignment, minStorageBufferOffsetAlignment, minMemoryMapAlignment | 16, 16, 64 | a VIF UNPACK qword, a VIF UNPACK qword, a cache line |
 * | maxSamplerLodBias | 127.9375 | TEX1.K is signed 7.4 fixed point |
 * | maxSamplerAnisotropy | 1 | none |
 * | pointSizeRange, lineWidthRange | 1 to 1 | GS points and lines are one pixel |
 * | subPixelPrecisionBits | 4 | XYZ2 is 12.4 fixed point |
 * | timestampPeriod | 1e9 / 294912000 ns | the EE COP0 Count register, read when the SIGNAL interrupt fires |
 * | timestampComputeAndGraphics | 1 | a GS SIGNAL goes through PATH2 and PATH3 alike |
 */
typedef struct PvkPhysicalDeviceLimits {
    uint32_t maxImageDimension2D;                 /**< Widest and tallest texture, in texels. */
    uint32_t maxMipLevels;                        /**< PS2 only: most mip levels of a texture. */
    uint32_t maxUniformBufferRange;               /**< Largest uniform buffer range, in bytes. */
    uint32_t maxPushConstantsSize;                /**< Bytes of push constants. */
    uint32_t maxBoundDescriptorSets;              /**< Descriptor sets a pipeline layout has and a command buffer binds. */
    uint32_t maxDescriptorSetBindings;            /**< PS2 only: bindings in one descriptor set layout. */
    uint32_t maxPerStageDescriptorSamplers;       /**< Samplers one shader stage reads. */
    uint32_t maxPerStageDescriptorUniformBuffers; /**< Uniform buffers one shader stage reads. */
    uint32_t maxPerStageDescriptorSampledImages;  /**< Sampled images one shader stage reads. */
    uint32_t maxStorageBufferRange;               /**< Largest storage buffer range, in bytes. */
    uint32_t maxPerStageDescriptorStorageBuffers; /**< Storage buffers one shader stage reads and writes. */
    uint32_t maxTessellationGenerationLevel;      /**< Largest tessellation level: the segments an edge of a patch is cut into. */
    uint32_t maxTessellationPatchSize;            /**< Most control points of a patch. */
    uint32_t maxTessellationControlPerVertexInputComponents;  /**< Numbers a vertex shader passes a control shader per control point, gl_Position apart. */
    uint32_t maxTessellationControlPerVertexOutputComponents; /**< Numbers a control shader writes per control point, gl_Position apart. */
    uint32_t maxTessellationControlPerPatchOutputComponents;  /**< Numbers a control shader writes per patch. */
    uint32_t maxTessellationControlTotalOutputComponents;     /**< Numbers a control shader writes for one patch altogether. */
    uint32_t maxTessellationEvaluationInputComponents;        /**< Numbers an evaluation shader reads per control point, gl_Position apart. */
    uint32_t maxTessellationEvaluationOutputComponents;       /**< Numbers an evaluation shader passes on per vertex, gl_Position apart. */
    uint32_t maxComputeWorkGroupCount[3];         /**< Largest groupCountX, groupCountY and groupCountZ of pvkCmdDispatch(). */
    uint32_t maxComputeWorkGroupInvocations;      /**< Most invocations in one work group: the product of a compute shader's local sizes. */
    uint32_t maxComputeWorkGroupSize[3];          /**< Largest local_size_x, local_size_y and local_size_z of a compute shader. */
    uint32_t maxVertexInputAttributes;            /**< Vertex attributes a pipeline declares. */
    uint32_t maxVertexInputBindings;              /**< Vertex buffer bindings a pipeline declares. */
    uint32_t maxViewports;                        /**< Viewports a pipeline has. */
    uint32_t maxViewportDimensions[2];            /**< Widest and tallest viewport, in pixels. */
    float    viewportBoundsRange[2];              /**< Lowest and highest viewport corner coordinate. */
    uint32_t maxFramebufferWidth;                 /**< Widest color or depth attachment. */
    uint32_t maxFramebufferHeight;                /**< Tallest color or depth attachment. */
    uint32_t maxColorAttachments;                 /**< Color attachments of one rendering pass. */
    uint32_t maxDrawIndirectCount;                /**< Largest drawCount of pvkCmdDrawIndirect() and pvkCmdDrawIndexedIndirect(). */
    size_t   minUniformBufferOffsetAlignment;     /**< Alignment of PvkDescriptorBufferInfo::offset for a uniform buffer. */
    uint64_t minStorageBufferOffsetAlignment;     /**< Alignment of PvkDescriptorBufferInfo::offset for a storage buffer. */
    size_t   minMemoryMapAlignment;               /**< Alignment of what pvkMapMemory() returns. */
    float    maxSamplerLodBias;                   /**< Largest magnitude of PvkSamplerCreateInfo::mipLodBias. */
    float    maxSamplerAnisotropy;                /**< Largest anisotropy; 1 means none. */
    float    pointSizeRange[2];                   /**< Smallest and largest point size, in pixels. */
    float    lineWidthRange[2];                   /**< Thinnest and widest line, in pixels. */
    uint32_t subPixelPrecisionBits;               /**< Fraction bits of a rasterized position. */
    float    timestampPeriod;                     /**< Nanoseconds per timestamp tick: the EE clock, 1e9 / 294912000. */
    uint32_t timestampComputeAndGraphics;         /**< 1: every queue family writes timestamps. */
} PvkPhysicalDeviceLimits;

/** @brief Who and what the physical device is. */
typedef struct PvkPhysicalDeviceProperties {
    uint32_t              apiVersion;    /**< The ps2vk API version, PVK_API_VERSION_1_0. */
    uint32_t              driverVersion; /**< The library version. */
    uint32_t              vendorID;      /**< 0x054C: Sony. */
    uint32_t              deviceID;      /**< 0: the Graphics Synthesizer. */
    PvkPhysicalDeviceType deviceType;    /**< PVK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU. */
    char                  deviceName[PVK_MAX_PHYSICAL_DEVICE_NAME_SIZE]; /**< "PlayStation 2 Graphics Synthesizer". */
    PvkPhysicalDeviceLimits limits;      /**< What it can do. */
} PvkPhysicalDeviceProperties;

/** @brief The API version pvkGetPhysicalDeviceProperties() reports: major 1, minor 0, patch 0, packed as major << 22 | minor << 12 | patch. */
#define PVK_API_VERSION_1_0 (1u << 22)

/**
 * @brief Optional device behaviour an application turns on.
 *
 * pvkGetPhysicalDeviceFeatures() says which the hardware supports; every
 * feature is off unless the application enables it in PvkDeviceCreateInfo,
 * and pvkCreateDevice() fails with PVK_ERROR_FEATURE_NOT_PRESENT for one the
 * hardware lacks. With robustBufferAccess a shader's run-time index into a
 * block array (see PvkShaderUniformBlock and PvkShaderStorageBlock) is
 * clamped to the array, so an index past the end reads or writes the last
 * element; the PS2 pays 3 to 4 VU1 instructions per indexed access for it.
 * Off, such an access takes whatever VU1 memory follows the array, undefined.
 * With multiDrawIndirect an indirect draw takes a drawCount above 1; with
 * drawIndirectFirstInstance an indirect command's firstInstance may be
 * nonzero. The EE reads every command, so both cost nothing on the PS2.
 * With tessellationShader a graphics pipeline may hold tessellation control
 * and evaluation stages and draw PVK_PRIMITIVE_TOPOLOGY_PATCH_LIST.
 */
typedef struct PvkPhysicalDeviceFeatures {
    uint32_t robustBufferAccess;       /**< Nonzero: run-time indices into block arrays are clamped. */
    uint32_t tessellationShader;       /**< Nonzero: pipelines with tessellation control and evaluation stages and PVK_PRIMITIVE_TOPOLOGY_PATCH_LIST. */
    uint32_t multiDrawIndirect;        /**< Nonzero: pvkCmdDrawIndirect() and pvkCmdDrawIndexedIndirect() take a drawCount above 1. */
    uint32_t drawIndirectFirstInstance; /**< Nonzero: an indirect command's firstInstance may be nonzero. */
} PvkPhysicalDeviceFeatures;

/**
 * @brief The features, with a pNext chain for the feature structs of their own.
 *
 * pvkGetPhysicalDeviceFeatures2() fills features and every struct it knows in
 * the chain (PvkPhysicalDeviceLineRasterizationFeatures,
 * PvkPhysicalDeviceMeshShaderFeaturesEXT and
 * PvkPhysicalDeviceDepthClipEnableFeatures). In PvkDeviceCreateInfo::pNext the
 * struct names the features to turn on, in place of
 * PvkDeviceCreateInfo::enabledFeatures, which must then be NULL.
 */
typedef struct PvkPhysicalDeviceFeatures2 {
    PvkStructureType          sType;    /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2. */
    void                     *pNext;    /**< NULL or the next struct of the chain. */
    PvkPhysicalDeviceFeatures features; /**< The features. */
} PvkPhysicalDeviceFeatures2;

/**
 * @brief The properties, with a pNext chain for the property structs of their own.
 *
 * pvkGetPhysicalDeviceProperties2() fills properties and every struct it
 * knows in the chain (PvkPhysicalDeviceLineRasterizationProperties and
 * PvkPhysicalDeviceMeshShaderPropertiesEXT).
 */
typedef struct PvkPhysicalDeviceProperties2 {
    PvkStructureType            sType;      /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2. */
    void                       *pNext;      /**< NULL or the next struct of the chain. */
    PvkPhysicalDeviceProperties properties; /**< The properties. */
} PvkPhysicalDeviceProperties2;

/**
 * @brief Which ways of drawing lines the hardware has.
 *
 * Read with pvkGetPhysicalDeviceFeatures2() and turned on by chaining the
 * struct to PvkDeviceCreateInfo::pNext; a pipeline may only name a
 * PvkLineRasterizationMode whose feature is on.
 *
 * | Feature | Value | Where it comes from |
 * | --- | --- | --- |
 * | rectangularLines | 0 | a GS line is a run of single pixels, not a rectangle |
 * | bresenhamLines | 1 | the GS steps a line one pixel at a time along its longer axis |
 * | smoothLines | 1 | GS PRIM.AA1 |
 * | stippledRectangularLines, stippledBresenhamLines, stippledSmoothLines | 0 | the GS has no line pattern |
 */
typedef struct PvkPhysicalDeviceLineRasterizationFeatures {
    PvkStructureType sType;                    /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES. */
    void            *pNext;                    /**< NULL or the next struct of the chain. */
    uint32_t         rectangularLines;         /**< Nonzero: PVK_LINE_RASTERIZATION_MODE_RECTANGULAR. */
    uint32_t         bresenhamLines;           /**< Nonzero: PVK_LINE_RASTERIZATION_MODE_BRESENHAM. */
    uint32_t         smoothLines;              /**< Nonzero: PVK_LINE_RASTERIZATION_MODE_RECTANGULAR_SMOOTH. */
    uint32_t         stippledRectangularLines; /**< Nonzero: stippledLineEnable with RECTANGULAR lines. */
    uint32_t         stippledBresenhamLines;   /**< Nonzero: stippledLineEnable with BRESENHAM lines. */
    uint32_t         stippledSmoothLines;      /**< Nonzero: stippledLineEnable with RECTANGULAR_SMOOTH lines. */
} PvkPhysicalDeviceLineRasterizationFeatures;

/** @brief Limits of line drawing, read with pvkGetPhysicalDeviceProperties2(). */
typedef struct PvkPhysicalDeviceLineRasterizationProperties {
    PvkStructureType sType;                     /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_PROPERTIES. */
    void            *pNext;                     /**< NULL or the next struct of the chain. */
    uint32_t         lineSubPixelPrecisionBits; /**< 4: fraction bits of a line's end points, XYZ2 being 12.4 fixed point. */
} PvkPhysicalDeviceLineRasterizationProperties;

/**
 * @brief Which parts of mesh shading the hardware has.
 *
 * Read with pvkGetPhysicalDeviceFeatures2() and turned on by chaining the
 * struct to PvkDeviceCreateInfo::pNext; a pipeline may only hold a
 * PVK_SHADER_STAGE_MESH_BIT_EXT or PVK_SHADER_STAGE_TASK_BIT_EXT stage whose
 * feature is on.
 *
 * | Feature | Value | Where it comes from |
 * | --- | --- | --- |
 * | taskShader | 1 | VU1 runs the task program and calls the mesh program that follows it in micro memory |
 * | meshShader | 1 | VU1 runs the mesh program and builds the GIF packets from the records it wrote |
 * | multiviewMeshShader | 0 | the GS draws one view |
 * | primitiveFragmentShadingRateMeshShader | 0 | the GS shades every pixel |
 * | meshShaderQueries | 0 | neither VU1 nor the GS counts invocations or primitives |
 */
typedef struct PvkPhysicalDeviceMeshShaderFeaturesEXT {
    PvkStructureType sType;                                  /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT. */
    void            *pNext;                                  /**< NULL or the next struct of the chain. */
    uint32_t         taskShader;                             /**< Nonzero: PVK_SHADER_STAGE_TASK_BIT_EXT stages. */
    uint32_t         meshShader;                             /**< Nonzero: PVK_SHADER_STAGE_MESH_BIT_EXT stages. */
    uint32_t         multiviewMeshShader;                    /**< Nonzero: mesh shaders in a rendering with several views. */
    uint32_t         primitiveFragmentShadingRateMeshShader; /**< Nonzero: a mesh shader may set a primitive's shading rate. */
    uint32_t         meshShaderQueries;                      /**< Nonzero: queries that count mesh primitives and task and mesh shader invocations. */
} PvkPhysicalDeviceMeshShaderFeaturesEXT;

/**
 * @brief Whether a pipeline may turn depth clipping on.
 *
 * Read with pvkGetPhysicalDeviceFeatures2() and turned on by chaining the
 * struct to PvkDeviceCreateInfo::pNext; a pipeline may only set
 * PvkPipelineRasterizationDepthClipStateCreateInfo::depthClipEnable when the
 * feature is on.
 *
 * | Feature | Value | Where it comes from |
 * | --- | --- | --- |
 * | depthClipEnable | 1 | VU1 tests each vertex's gl_Position and sets the ADC bit of a triangle's XYZ2 |
 */
typedef struct PvkPhysicalDeviceDepthClipEnableFeatures {
    PvkStructureType sType;           /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES. */
    void            *pNext;           /**< NULL or the next struct of the chain. */
    uint32_t         depthClipEnable; /**< Nonzero: PvkPipelineRasterizationDepthClipStateCreateInfo::depthClipEnable. */
} PvkPhysicalDeviceDepthClipEnableFeatures;

/**
 * @brief Limits of mesh shading, read with pvkGetPhysicalDeviceProperties2().
 *
 * VU1 data memory is 1024 qwords of 16 bytes, and a mesh draw keeps all it
 * works on there: 102 qwords of constants, uniform blocks and headers, then
 * PVK_MAX_MESH_MEMORY_BYTES shared by the task payload, the two shaders'
 * shared variables, the storage blocks and the mesh shader's outputs. A
 * scalar, a vector and a matrix column of the payload or of a shared variable
 * take a qword each; so does each output of a vertex and the indices of a
 * primitive.
 *
 * | Limit | Value | Where it comes from |
 * | --- | --- | --- |
 * | maxTaskWorkGroupTotalCount | 4294967295 | the three axes count on their own, so the product is bounded only by its 32 bits |
 * | maxTaskWorkGroupCount | 65535 per axis | a 16-bit VU1 integer register counts an axis's work groups |
 * | maxTaskWorkGroupInvocations | PVK_MAX_COMPUTE_WORK_GROUP_SIZE cubed | VU1 keeps gl_LocalInvocationIndex as a float, exact below 16777216 |
 * | maxTaskWorkGroupSize | PVK_MAX_COMPUTE_WORK_GROUP_SIZE per axis | VU1 keeps the invocation IDs as floats, exact below 16777216 |
 * | maxTaskPayloadSize | PVK_MAX_TASK_PAYLOAD_BYTES | 256 of the 922 qwords a mesh draw's payload, storage blocks and outputs share |
 * | maxTaskSharedMemorySize | PVK_MAX_SHARED_BYTES | 256 more of those 922 qwords |
 * | maxTaskPayloadAndSharedMemorySize | PVK_MAX_TASK_PAYLOAD_BYTES + PVK_MAX_SHARED_BYTES | the payload and the shared variables, each within its own limit |
 * | maxMeshWorkGroupTotalCount | 4294967295 | the three axes count on their own, so the product is bounded only by its 32 bits |
 * | maxMeshWorkGroupCount | 65535 per axis | a 16-bit VU1 integer register counts an axis's work groups |
 * | maxMeshWorkGroupInvocations | PVK_MAX_COMPUTE_WORK_GROUP_SIZE cubed | VU1 keeps gl_LocalInvocationIndex as a float, exact below 16777216 |
 * | maxMeshWorkGroupSize | PVK_MAX_COMPUTE_WORK_GROUP_SIZE per axis | VU1 keeps the invocation IDs as floats, exact below 16777216 |
 * | maxMeshSharedMemorySize | PVK_MAX_SHARED_BYTES | 256 of those 922 qwords |
 * | maxMeshPayloadAndSharedMemorySize | PVK_MAX_TASK_PAYLOAD_BYTES + PVK_MAX_SHARED_BYTES | the payload and the shared variables, each within its own limit |
 * | maxMeshOutputMemorySize | PVK_MAX_MESH_OUTPUT_BYTES | the 922 shared qwords less the two GIF packets of 61 qwords VU1 builds the primitives in |
 * | maxMeshPayloadAndOutputMemorySize | PVK_MAX_MESH_OUTPUT_BYTES | the payload and the outputs come out of those 800 qwords together |
 * | maxMeshOutputComponents | 7 | the GS takes one color (4), one texture coordinate pair (2) and one fog amount (1) per vertex |
 * | maxMeshOutputVertices | PVK_MAX_MESH_OUTPUT_VERTICES | 256 vertex records of a position and a color take 512 of the 800 qwords |
 * | maxMeshOutputPrimitives | PVK_MAX_MESH_OUTPUT_PRIMITIVES | 256 primitive records of indices take 256 of the 800 qwords |
 * | maxMeshOutputLayers | 1 | the GS draws into one image |
 * | maxMeshMultiviewViewCount | 1 | the GS draws one view |
 * | meshOutputPerVertexGranularity | 1 | VU1 memory is taken per vertex record |
 * | meshOutputPerPrimitiveGranularity | 1 | VU1 memory is taken per primitive record |
 * | maxPreferredTaskWorkGroupInvocations | 1 | invocations run one after another, so a larger work group gains nothing |
 * | maxPreferredMeshWorkGroupInvocations | 1 | invocations run one after another, so a larger work group gains nothing |
 * | prefersLocalInvocationVertexOutput | 0 | any invocation writes any vertex record at one cost |
 * | prefersLocalInvocationPrimitiveOutput | 0 | any invocation writes any primitive record at one cost |
 * | prefersCompactVertexOutput | 1 | VU1 transforms every vertex record SetMeshOutputsEXT counts, drawn or not |
 * | prefersCompactPrimitiveOutput | 0 | a primitive culled with gl_CullPrimitiveEXT costs one test |
 */
typedef struct PvkPhysicalDeviceMeshShaderPropertiesEXT {
    PvkStructureType sType;                                 /**< PVK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT. */
    void            *pNext;                                 /**< NULL or the next struct of the chain. */
    uint32_t         maxTaskWorkGroupTotalCount;            /**< Largest product of the three counts of pvkCmdDrawMeshTasksEXT() with a task shader. */
    uint32_t         maxTaskWorkGroupCount[3];              /**< Largest groupCountX, groupCountY and groupCountZ of pvkCmdDrawMeshTasksEXT() with a task shader. */
    uint32_t         maxTaskWorkGroupInvocations;           /**< Most invocations in one task work group: the product of the task shader's local sizes. */
    uint32_t         maxTaskWorkGroupSize[3];               /**< Largest local_size_x, local_size_y and local_size_z of a task shader. */
    uint32_t         maxTaskPayloadSize;                    /**< Largest task payload, in bytes of VU1 data memory. */
    uint32_t         maxTaskSharedMemorySize;               /**< Bytes of shared variables in a task shader. */
    uint32_t         maxTaskPayloadAndSharedMemorySize;     /**< Bytes of payload and shared variables together in a task shader. */
    uint32_t         maxMeshWorkGroupTotalCount;            /**< Largest product of the three counts of EmitMeshTasksEXT, or of pvkCmdDrawMeshTasksEXT() without a task shader. */
    uint32_t         maxMeshWorkGroupCount[3];              /**< Largest of each count of EmitMeshTasksEXT, or of pvkCmdDrawMeshTasksEXT() without a task shader. */
    uint32_t         maxMeshWorkGroupInvocations;           /**< Most invocations in one mesh work group: the product of the mesh shader's local sizes. */
    uint32_t         maxMeshWorkGroupSize[3];               /**< Largest local_size_x, local_size_y and local_size_z of a mesh shader. */
    uint32_t         maxMeshSharedMemorySize;               /**< Bytes of shared variables in a mesh shader. */
    uint32_t         maxMeshPayloadAndSharedMemorySize;     /**< Bytes of payload and shared variables together in a mesh shader. */
    uint32_t         maxMeshOutputMemorySize;               /**< Bytes of VU1 data memory a mesh shader's vertex and primitive records may take: max_vertices and max_primitives times a record's qwords. */
    uint32_t         maxMeshPayloadAndOutputMemorySize;     /**< Bytes of payload and of vertex and primitive records together in a mesh shader. */
    uint32_t         maxMeshOutputComponents;               /**< Most components of the outputs a mesh shader declares with a location. */
    uint32_t         maxMeshOutputVertices;                 /**< Largest max_vertices of a mesh shader. */
    uint32_t         maxMeshOutputPrimitives;               /**< Largest max_primitives of a mesh shader. */
    uint32_t         maxMeshOutputLayers;                   /**< Layers a mesh shader can draw into. */
    uint32_t         maxMeshMultiviewViewCount;             /**< Views a mesh shader can draw into. */
    uint32_t         meshOutputPerVertexGranularity;        /**< Vertex records the memory count of max_vertices is rounded up to a multiple of. */
    uint32_t         meshOutputPerPrimitiveGranularity;     /**< Primitive records the memory count of max_primitives is rounded up to a multiple of. */
    uint32_t         maxPreferredTaskWorkGroupInvocations;  /**< Invocations per task work group that run fastest. */
    uint32_t         maxPreferredMeshWorkGroupInvocations;  /**< Invocations per mesh work group that run fastest. */
    uint32_t         prefersLocalInvocationVertexOutput;    /**< Nonzero: a mesh shader runs faster when an invocation writes only the vertex at gl_LocalInvocationIndex. */
    uint32_t         prefersLocalInvocationPrimitiveOutput; /**< Nonzero: the same for the primitive at gl_LocalInvocationIndex. */
    uint32_t         prefersCompactVertexOutput;            /**< Nonzero: a mesh shader runs faster when it leaves out the vertices no primitive uses. */
    uint32_t         prefersCompactPrimitiveOutput;         /**< Nonzero: a mesh shader runs faster when it leaves out the primitives it culls instead of setting gl_CullPrimitiveEXT. */
} PvkPhysicalDeviceMeshShaderPropertiesEXT;

/** @brief Properties of a memory heap. */
typedef enum PvkMemoryHeapFlagBits {
    PVK_MEMORY_HEAP_DEVICE_LOCAL_BIT = 1 /**< GS VRAM: only the GS reads and writes it. */
} PvkMemoryHeapFlagBits;

/** @brief One pool of memory. */
typedef struct PvkMemoryHeap {
    size_t   size;  /**< Bytes in the heap. */
    uint32_t flags; /**< PvkMemoryHeapFlagBits. */
} PvkMemoryHeap;

/** @brief Most heaps pvkGetPhysicalDeviceMemoryProperties() lists. */
#define PVK_MAX_MEMORY_HEAPS 2

/** @brief How memory of a type behaves. */
typedef enum PvkMemoryPropertyFlagBits {
    PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT  = 1, /**< GS VRAM: the GS reads and writes it, the CPU can't map it. */
    PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT  = 2, /**< pvkMapMemory() works on it. */
    PVK_MEMORY_PROPERTY_HOST_COHERENT_BIT = 4  /**< Mapped writes need no flush: the data cache is written back at pvkQueueSubmit(). */
} PvkMemoryPropertyFlagBits;

/** @brief One kind of memory an allocation can be. */
typedef struct PvkMemoryType {
    uint32_t propertyFlags; /**< PvkMemoryPropertyFlagBits. */
    uint32_t heapIndex;     /**< The heap it comes from. */
} PvkMemoryType;

/** @brief Most memory types pvkGetPhysicalDeviceMemoryProperties() lists. */
#define PVK_MAX_MEMORY_TYPES 2

/**
 * @brief The device's memory.
 *
 * Heap 0 is EE main RAM, heap 1 is GS VRAM, both whole. Type 0 is heap 0,
 * host visible and coherent: buffers live there. Type 1 is heap 1, device
 * local: images live there. PvkMemoryRequirements::memoryTypeBits names the
 * type a resource takes.
 */
typedef struct PvkPhysicalDeviceMemoryProperties {
    uint32_t      memoryTypeCount;                   /**< Types listed. */
    PvkMemoryType memoryTypes[PVK_MAX_MEMORY_TYPES]; /**< The types. */
    uint32_t      memoryHeapCount;                   /**< Heaps listed. */
    PvkMemoryHeap memoryHeaps[PVK_MAX_MEMORY_HEAPS]; /**< The heaps. */
} PvkPhysicalDeviceMemoryProperties;

/** @brief What a queue family's queues can do. */
typedef enum PvkQueueFlagBits {
    PVK_QUEUE_GRAPHICS_BIT = 0x00000001, /**< Draws: pvkCmdBeginRendering() and everything inside it. */
    PVK_QUEUE_COMPUTE_BIT  = 0x00000002, /**< Dispatches: pvkCmdDispatch(). */
    PVK_QUEUE_TRANSFER_BIT = 0x00000004  /**< Copies: pvkCmdCopyBufferToImage() and pvkCmdCopyImageToBuffer(). A graphics family has it too. */
} PvkQueueFlagBits;
/** @brief Bitmask of PvkQueueFlagBits. */
typedef uint32_t PvkQueueFlags;

/** @brief A position in three dimensions. */
typedef struct PvkOffset3D {
    int32_t x; /**< Texels from the left edge. */
    int32_t y; /**< Texels from the top edge. */
    int32_t z; /**< 0: an image has one slice. */
} PvkOffset3D;

/** @brief A size in three dimensions. */
typedef struct PvkExtent3D {
    uint32_t width;  /**< Width. */
    uint32_t height; /**< Height. */
    uint32_t depth;  /**< Depth. */
} PvkExtent3D;

/**
 * @brief One queue family: a kind of queue and how many of it the device has.
 *
 * Family 0 is the graphics queue: VIF1 and PATH2, GRAPHICS, COMPUTE and
 * TRANSFER; VIF1 is the one way into VU1, which runs the vertex, task, mesh
 * and compute shaders, so a draw and a dispatch take turns on it. Family 1 is
 * the transfer queue: the GIF DMA channel and PATH3, TRANSFER only. Each has
 * one queue; family 0 alone presents.
 */
typedef struct PvkQueueFamilyProperties {
    PvkQueueFlags queueFlags;                  /**< PvkQueueFlagBits ORed together. */
    uint32_t      queueCount;                  /**< Queues in the family: 1. */
    uint32_t      timestampValidBits;          /**< 32: the EE COP0 Count register pvkCmdWriteTimestamp() reads. */
    PvkExtent3D   minImageTransferGranularity; /**< (1, 1, 1): a copy takes any offset and extent inside the image level. */
} PvkQueueFamilyProperties;

/** @brief Most queue families the device has. */
#define PVK_MAX_QUEUE_FAMILIES 2

/** @brief One queue family to create queues of, for PvkDeviceCreateInfo. */
typedef struct PvkDeviceQueueCreateInfo {
    uint32_t     queueFamilyIndex; /**< 0 for the graphics queue, 1 for the transfer queue. */
    uint32_t     queueCount;       /**< Queues of the family: 1. */
    const float *queuePriorities;  /**< One priority per queue, or NULL; the hardware has none to set. */
} PvkDeviceQueueCreateInfo;

/** @brief Parameters for pvkCreateDevice(). */
typedef struct PvkDeviceCreateInfo {
    PvkStructureType                sType;                /**< PVK_STRUCTURE_TYPE_DEVICE_CREATE_INFO. */
    const void                     *pNext;                /**< NULL, or a chain of the feature structs to turn on: PvkPhysicalDeviceFeatures2, PvkPhysicalDeviceLineRasterizationFeatures, PvkPhysicalDeviceMeshShaderFeaturesEXT, PvkPhysicalDeviceDepthClipEnableFeatures. */
    uint32_t                        queueCreateInfoCount; /**< Number of entries in queueCreateInfos, at least 1. */
    const PvkDeviceQueueCreateInfo *queueCreateInfos;     /**< The queue families to create queues of, each family once. */
    const PvkPhysicalDeviceFeatures *enabledFeatures;     /**< Features to turn on, or NULL for none; NULL when pNext holds a PvkPhysicalDeviceFeatures2. */
} PvkDeviceCreateInfo;

/**
 * @brief Creates the ps2vk instance.
 * @param info Instance parameters.
 * @param[out] instance The new instance.
 * @return PVK_SUCCESS or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateInstance(const PvkInstanceCreateInfo *info, PvkInstance *instance);

/**
 * @brief Destroys the instance.
 * @param instance Instance to destroy.
 */
void      pvkDestroyInstance(PvkInstance instance);

/**
 * @brief Lists the physical devices: the one PS2.
 * @param instance The instance.
 * @param[in,out] count With @p devices NULL, receives how many there are (1); otherwise how many fit, then how many were written.
 * @param[out] devices The devices, or NULL to ask for the count.
 * @return PVK_SUCCESS, or PVK_INCOMPLETE when @p count was 0 with @p devices given.
 */
PvkResult pvkEnumeratePhysicalDevices(PvkInstance instance, uint32_t *count, PvkPhysicalDevice *devices);

/**
 * @brief Reports what the hardware is and its limits.
 * @param physicalDevice The physical device.
 * @param[out] properties Filled in.
 */
void      pvkGetPhysicalDeviceProperties(PvkPhysicalDevice physicalDevice, PvkPhysicalDeviceProperties *properties);

/**
 * @brief Reports which features the hardware supports, each nonzero if it does.
 * @param physicalDevice The physical device.
 * @param[out] features Filled in.
 */
void      pvkGetPhysicalDeviceFeatures(PvkPhysicalDevice physicalDevice, PvkPhysicalDeviceFeatures *features);

/**
 * @brief Reports which features the hardware supports, those of the structs chained to @p features included.
 * @param physicalDevice The physical device.
 * @param[in,out] features sType and pNext set by the caller; features and every known struct of the chain are filled in.
 */
void      pvkGetPhysicalDeviceFeatures2(PvkPhysicalDevice physicalDevice, PvkPhysicalDeviceFeatures2 *features);

/**
 * @brief Reports what the hardware is and its limits, those of the structs chained to @p properties included.
 * @param physicalDevice The physical device.
 * @param[in,out] properties sType and pNext set by the caller; properties and every known struct of the chain are filled in.
 */
void      pvkGetPhysicalDeviceProperties2(PvkPhysicalDevice physicalDevice, PvkPhysicalDeviceProperties2 *properties);

/**
 * @brief Reports the memory types and heaps.
 * @param physicalDevice The physical device.
 * @param[out] properties Filled in.
 */
void      pvkGetPhysicalDeviceMemoryProperties(PvkPhysicalDevice physicalDevice, PvkPhysicalDeviceMemoryProperties *properties);

/**
 * @brief Reports the queue families: the graphics queue (family 0) and the transfer queue (family 1).
 * @param physicalDevice The physical device.
 * @param[in,out] count With @p properties NULL, receives how many there are (2); otherwise how many fit, then how many were written.
 * @param[out] properties The families, or NULL to ask for the count.
 */
void      pvkGetPhysicalDeviceQueueFamilyProperties(PvkPhysicalDevice physicalDevice, uint32_t *count, PvkQueueFamilyProperties *properties);

/**
 * @brief Prepares the graphics hardware: resets the GIF, sets up the VIF1 DMA channel and, when family 1 is asked for, the GIF DMA channel.
 * @param physicalDevice The physical device from pvkEnumeratePhysicalDevices().
 * @param info The queue families to create queues of and the features to enable.
 * @param[out] device The new device.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED if sType is wrong, no queue is asked for, a family is unknown or asked for twice, a queueCount is not 1, or enabledFeatures is given next to a PvkPhysicalDeviceFeatures2 in pNext; PVK_ERROR_FEATURE_NOT_PRESENT for an enabled feature the hardware lacks; or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateDevice(PvkPhysicalDevice physicalDevice, const PvkDeviceCreateInfo *info, PvkDevice *device);

/**
 * @brief Waits for the device to go idle, then destroys it.
 * @param device Device to destroy.
 */
void      pvkDestroyDevice(PvkDevice device);

/**
 * @brief Gets one of the device's queues.
 * @param device The device.
 * @param queueFamilyIndex A family named in the device's PvkDeviceCreateInfo: 0 graphics, 1 transfer.
 * @param queueIndex 0: each family has one queue.
 * @param[out] queue The queue, or NULL if the family was not asked for at pvkCreateDevice() or the index is not 0.
 */
void      pvkGetDeviceQueue(PvkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, PvkQueue *queue);

/**
 * @brief Waits until all submitted work has finished.
 * @param device The device.
 * @return PVK_SUCCESS.
 */
PvkResult pvkDeviceWaitIdle(PvkDevice device);

/** @} */

/* ======================================================================== */
/**
 * @defgroup memory Device memory
 * @brief Blocks of EE RAM or GS VRAM that buffers and images are placed in.
 *
 * A buffer or image is created empty and then bound to a part
 * of a PvkDeviceMemory allocation at an offset. One allocation holds as many
 * resources as fit, so an application lays its memory out itself: a frame's
 * buffers back to back in one EE RAM block, the depth buffer and textures
 * packed into the VRAM left after the framebuffers, or two resources used at
 * different times on the same bytes. pvkGetBufferMemoryRequirements() and
 * pvkGetImageMemoryRequirements() say how much a resource needs, at what
 * alignment and from which memory type.
 *
 * | Type | Heap | Memory | Alignment of an allocation | Resources |
 * | --- | --- | --- | --- | --- |
 * | 0 | 0 | EE main RAM, host visible and coherent | 64 bytes | Buffers |
 * | 1 | 1 | GS VRAM, device local | 8 KB (a GS page) | Images |
 *
 * VRAM offsets are bytes; the GS addresses words, 256-byte blocks (textures)
 * and 8 KB pages (framebuffers, depth buffers), which the requirements'
 * alignment reflects. The swapchain's framebuffers take VRAM of their own
 * when it is created, before any allocation; pvkGetPhysicalDeviceMemoryProperties()
 * reports the whole heap.
 * @{
 */

/** @brief A block of EE RAM or GS VRAM. */
typedef struct PvkDeviceMemory_T  *PvkDeviceMemory;

/** @brief The rest of a buffer or allocation, as a range or mapping size. */
#define PVK_WHOLE_SIZE (~(size_t)0)

/** @brief What a resource needs from an allocation. */
typedef struct PvkMemoryRequirements {
    size_t   size;           /**< Bytes the resource takes from its bind offset on. */
    size_t   alignment;      /**< The bind offset is a multiple of this. */
    uint32_t memoryTypeBits; /**< Bit i set: memory type i may hold it. */
} PvkMemoryRequirements;

/** @brief Parameters for pvkAllocateMemory(). */
typedef struct PvkMemoryAllocateInfo {
    size_t   allocationSize;  /**< Bytes to allocate; VRAM is taken in whole 8 KB pages. */
    uint32_t memoryTypeIndex; /**< Index into PvkPhysicalDeviceMemoryProperties::memoryTypes. */
} PvkMemoryAllocateInfo;

/**
 * @brief Allocates a block of memory from a heap.
 *
 * Type 0 memory is EE RAM from the C heap, 64-byte aligned. Type 1 memory is
 * GS VRAM, page aligned, taken from the part of VRAM the swapchain does not
 * use; it comes back to the heap with pvkFreeMemory(). Resources are placed
 * in it with pvkBindBufferMemory() and pvkBindImageMemory().
 *
 * @param device The device.
 * @param info Size and memory type.
 * @param[out] memory The new allocation.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED for a type the device lacks
 *         or a zero size, PVK_ERROR_OUT_OF_DEVICE_MEMORY when the heap has no
 *         room, or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkAllocateMemory(PvkDevice device, const PvkMemoryAllocateInfo *info, PvkDeviceMemory *memory);

/**
 * @brief Frees an allocation. The resources bound to it must not be used again, and no submission may still read it.
 * @param device The device.
 * @param memory Allocation to free; NULL does nothing.
 */
void      pvkFreeMemory(PvkDevice device, PvkDeviceMemory memory);

/**
 * @brief Gets a CPU pointer into a host visible allocation.
 *
 * Writes need no flushing: the data cache is written back at pvkQueueSubmit().
 * Only type 0 (EE RAM) memory can be mapped; a submission may read the
 * memory while it is mapped, so the pointer is good until pvkFreeMemory().
 *
 * @param device The device.
 * @param memory The allocation.
 * @param offset First byte mapped.
 * @param size Bytes mapped from offset on, or PVK_WHOLE_SIZE for the rest; 0 is an error.
 * @param[out] data Pointer to the memory at offset.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED for device local memory or
 *         a range outside the allocation.
 */
PvkResult pvkMapMemory(PvkDevice device, PvkDeviceMemory memory, size_t offset, size_t size, void **data);

/**
 * @brief Ends CPU access to an allocation. Currently does nothing.
 * @param device The device.
 * @param memory The allocation.
 */
void      pvkUnmapMemory(PvkDevice device, PvkDeviceMemory memory);

/** @} */

/* ======================================================================== */
/**
 * @defgroup images Images
 * @brief Pixel memory in GS VRAM: framebuffers, depth buffers and textures.
 *
 * The choice is almost entirely about GS VRAM, which is 4 MB shared by
 * framebuffers, depth buffer and every texture. A 640×448 CT32 framebuffer
 * pair plus a Z24 buffer already takes about 3.4 MB, so textures fight over
 * what is left. Smaller texel formats also move less data through the DMA on
 * upload and through the texture cache while drawing, which is why real PS2
 * games used 8-bit and 4-bit textures almost everywhere.
 *
 * | Format | Bits per texel | 256×256 texture | What you get |
 * | --- | --- | --- | --- |
 * | PVK_FORMAT_CT32 | 32 | 256 KB | Full RGB plus an 8-bit alpha. Use when you need smooth alpha gradients or exact color, such as a lighting ramp or a UI element with soft edges. |
 * | PVK_FORMAT_CT24 | 24 | 192 KB | Same RGB, no alpha; the GS reads it as opaque. Use for opaque full-color images that must not be quantized: photographs, pre-rendered backdrops, video frames and skyboxes. |
 * | PVK_FORMAT_CT16 | 16 | 128 KB | 5 bits per channel and a 1-bit alpha. Use for full-color textures with cut-out transparency: foliage, fences, grates, hair cards and particle sprites with hard edges. |
 * | PVK_FORMAT_T8 | 8 | 64 KB + 1 KB table | Each texel indexes a 256-entry table, and alpha comes from the table: a CT32 table gives every entry an 8-bit alpha, a CT16 table a 1-bit one, so T8 with a CT32 table does soft gradients at a quarter of CT32's size. Use for character skins, environment and terrain textures, props and anything painted: the bulk of a scene's textures. Swapping tables recolors a texture for free. |
 * | PVK_FORMAT_T4 | 4 | 32 KB + 64 B table | 16 colors, each with the alpha of its table entry (8-bit from a CT32 table, 1-bit from CT16). For sprites, fonts, decals, UI, and anything flat-shaded. Eight times smaller than CT32, so a whole sprite sheet fits where one CT32 texture would. |
 *
 * Color tables are separate images so several textures share one, and so the
 * same texture can be drawn with different palettes, which is how games did
 * team colors, damage states and day/night tints with no extra texture memory.
 *
 * The practical rule: start with T8, drop to T4 for flat art, go up to CT16
 * only when a palette visibly fails, and reserve CT32 for the few textures
 * where alpha gradients or exact values matter.
 *
 * A texture created with PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT can also be
 * rendered into: pvkCmdBeginRendering() points GS FRAME at its VRAM instead
 * of a swapchain image's, and a later draw, after a pvkCmdPipelineBarrier(),
 * samples the same VRAM through TEX0, which is how the PS2 did mirrors, in-game screens and post effects.
 * Such an image gets page-aligned VRAM (FRAME addresses in 8 KB pages, where
 * a plain texture only needs 256-byte blocks) and must be at least 64 wide,
 * the unit of FRAME.FBW. Everything that reads or renders an image goes
 * through a PvkImageView; a view picks the mip levels used.
 * @{
 */

/** @brief An image in GS VRAM: a swapchain framebuffer, a depth buffer, a texture or a render target. */
typedef struct PvkImage_T         *PvkImage;
/** @brief A way of using an image: the levels a texture is sampled through, or the one level rendered into. */
typedef struct PvkImageView_T     *PvkImageView;

/** @brief What an image is used for. */
typedef enum PvkImageUsageFlagBits {
    PVK_IMAGE_USAGE_TRANSFER_SRC_BIT             = 0x01, /**< Read by pvkCmdCopyImageToBuffer(): PVK_FORMAT_CT32/CT24/CT16/T8, a color table included. Not PVK_FORMAT_T4: the GS has no local-to-host transfer of PSMT4. */
    PVK_IMAGE_USAGE_TRANSFER_DST_BIT             = 0x02, /**< Filled by pvkCmdCopyBufferToImage(): a texture or color table. */
    PVK_IMAGE_USAGE_SAMPLED_BIT                  = 0x04, /**< Read through a combined image sampler binding: GS TEX0. */
    PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT         = 0x10, /**< Rendered into as the color attachment: GS FRAME. Page-aligned VRAM, PVK_FORMAT_CT32/CT24/CT16, at least 64 wide. */
    PVK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT = 0x20  /**< Rendered into as the depth attachment: GS ZBUF. */
} PvkImageUsageFlagBits;

/**
 * @brief Which queue families may use a buffer or image at once.
 *
 * GS VRAM and EE RAM are read the same way from both queues, so the mode
 * changes no bytes; with EXCLUSIVE, passing a resource from one queue to the
 * other is written as a pair of pvkCmdPipelineBarrier() ownership transfers.
 */
typedef enum PvkSharingMode {
    PVK_SHARING_MODE_EXCLUSIVE  = 0, /**< One queue family at a time; a barrier naming both families hands it over. */
    PVK_SHARING_MODE_CONCURRENT = 1  /**< The families in queueFamilyIndices, with no handover. */
} PvkSharingMode;

/** @brief Parameters for pvkCreateImage(). */
typedef struct PvkImageCreateInfo {
    uint32_t  width;     /**< Width in pixels; a depth buffer must be as wide as the color attachment it is used with, a texture a power of two from 8 to 1024 (64 or more when it is also a color attachment), a color table 16 or 256 (its entries). */
    uint32_t  height;    /**< Height in pixels; a texture a power of two from 8 to 1024, a color table 1. */
    uint32_t  mipLevels; /**< Texture only: number of mip levels, 0 or 1 for the base level alone, up to PVK_MAX_MIP_LEVELS. Each level halves the one before and must stay at least 8 on each side. */
    PvkFormat format;    /**< PVK_FORMAT_CT32, PVK_FORMAT_CT24, PVK_FORMAT_CT16, PVK_FORMAT_T8 or PVK_FORMAT_T4 for a texture; PVK_FORMAT_CT32 or PVK_FORMAT_CT16 for a color table; PVK_FORMAT_Z32, PVK_FORMAT_Z24 or PVK_FORMAT_Z16 for a depth buffer. */
    uint32_t  usage;     /**< PvkImageUsageFlagBits ORed together, or 0 for the format's usual use: TRANSFER_DST and SAMPLED for a texture, TRANSFER_DST for a color table, DEPTH_STENCIL_ATTACHMENT for a depth format. */
    PvkSharingMode  sharingMode;           /**< PVK_SHARING_MODE_EXCLUSIVE or PVK_SHARING_MODE_CONCURRENT. */
    uint32_t        queueFamilyIndexCount; /**< CONCURRENT only: number of entries in queueFamilyIndices, at least 2. */
    const uint32_t *queueFamilyIndices;    /**< CONCURRENT only: the families, each once. */
} PvkImageCreateInfo;

/**
 * @brief Creates an image: a texture, color table, render target or depth buffer, to be placed in GS VRAM.
 *
 * A color format image at least 8 texels on each side is a texture: fill
 * each of its mip levels with pvkCmdCopyBufferToImage() and sample it
 * through a descriptor set (see @ref descriptors). Every level gets its own
 * VRAM, addressed by GS TEX0 and MIPTBP1/MIPTBP2 when the texture is bound.
 * With PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT in usage each level is page
 * aligned so it can be rendered into as well (see @ref images).
 * A PVK_FORMAT_CT32 or PVK_FORMAT_CT16 image 16 or 256 wide and 1 high is
 * a color table: the palette a PVK_FORMAT_T4 or PVK_FORMAT_T8 texture's
 * indices pick colors from (GS TEX0.CBP/CPSM, loaded in CSM1 layout). A table
 * is paired with a texture in its PvkDescriptorImageInfo, so one table can
 * serve several textures and a texture can switch tables; a 256-entry table
 * also serves a PVK_FORMAT_T4 texture, which reads its first 16 entries.
 * Depth formats make depth buffers. Framebuffers come from the swapchain.
 * The image has no VRAM until pvkBindImageMemory() places it in a type 1
 * allocation; views of it and sets that hold it come after that.
 *
 * @param device The device.
 * @param info Image parameters.
 * @param[out] image The new image.
 * @return PVK_SUCCESS, PVK_ERROR_FORMAT_NOT_SUPPORTED, PVK_ERROR_VALIDATION_FAILED
 *         for a usage the format can't have, PVK_ERROR_OUT_OF_DEVICE_MEMORY or
 *         PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateImage(PvkDevice device, const PvkImageCreateInfo *info, PvkImage *image);

/**
 * @brief Destroys an image created with pvkCreateImage(). Its VRAM stays with the allocation it was bound to.
 * @param device The device.
 * @param image Image to destroy.
 */
void      pvkDestroyImage(PvkDevice device, PvkImage image);

/**
 * @brief Reports the VRAM an image needs.
 *
 * Each mip level is its own GS texture, so size covers every level laid out
 * in order, each at the image's alignment: 8 KB pages for a depth buffer or
 * color attachment (GS FRAME and ZBUF address pages), 256-byte blocks for a
 * texture or color table (GS TEX0 and CBP address blocks). A texture takes
 * every block its rows touch in the GS's swizzled layout. memoryTypeBits is
 * type 1.
 *
 * @param device The device.
 * @param image The image.
 * @param[out] requirements Filled in.
 */
void      pvkGetImageMemoryRequirements(PvkDevice device, PvkImage image, PvkMemoryRequirements *requirements);

/**
 * @brief Places an image in a type 1 (GS VRAM) allocation.
 *
 * Level 0 starts at offset; the other levels follow at the alignment
 * pvkGetImageMemoryRequirements() reports. An image is bound once.
 *
 * @param device The device.
 * @param image The image, not yet bound.
 * @param memory A type 1 allocation.
 * @param offset Byte offset in the allocation, a multiple of the image's alignment.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED when the image is bound
 *         already, the memory is not VRAM, the offset is misaligned or the image
 *         does not fit.
 */
PvkResult pvkBindImageMemory(PvkDevice device, PvkImage image, PvkDeviceMemory memory, size_t offset);

/** @brief Every level from baseMipLevel on, as the levelCount of a PvkImageViewCreateInfo. */
#define PVK_REMAINING_MIP_LEVELS (~0u)
/** @brief Every array layer from baseArrayLayer on. */
#define PVK_REMAINING_ARRAY_LAYERS (~0u)

/** @brief How an image is being used; named in barriers. The GS reads VRAM the same way in every layout, so a change moves no bytes. */
typedef enum PvkImageLayout {
    PVK_IMAGE_LAYOUT_UNDEFINED                        = 0, /**< Contents unknown: a new image, or one whose contents may be discarded. */
    PVK_IMAGE_LAYOUT_GENERAL                          = 1, /**< Any use. */
    PVK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL         = 2, /**< Rendered into through GS FRAME. */
    PVK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL = 3, /**< Rendered into through GS ZBUF. */
    PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL         = 5, /**< Sampled through GS TEX0. */
    PVK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL             = 6, /**< Read by pvkCmdCopyImageToBuffer(). */
    PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL             = 7, /**< Written by pvkCmdCopyBufferToImage(). */
    PVK_IMAGE_LAYOUT_PRESENT_SRC                      = 1000001002 /**< Shown through GS DISPFB. */
} PvkImageLayout;

/** @brief Which part of an image's pixels. */
typedef enum PvkImageAspectFlagBits {
    PVK_IMAGE_ASPECT_COLOR_BIT = 0x1, /**< The color of a CT32/CT24/CT16/T8/T4 image. */
    PVK_IMAGE_ASPECT_DEPTH_BIT = 0x2  /**< The depth of a Z32/Z24/Z16 image. */
} PvkImageAspectFlagBits;
/** @brief Bitmask of PvkImageAspectFlagBits. */
typedef uint32_t PvkImageAspectFlags;

/** @brief A range of an image's mip levels. */
typedef struct PvkImageSubresourceRange {
    PvkImageAspectFlags aspectMask;     /**< PVK_IMAGE_ASPECT_COLOR_BIT for a color image, PVK_IMAGE_ASPECT_DEPTH_BIT for a depth image. */
    uint32_t            baseMipLevel;   /**< First level. */
    uint32_t            levelCount;     /**< Levels from baseMipLevel on, or PVK_REMAINING_MIP_LEVELS. */
    uint32_t            baseArrayLayer; /**< 0: an image has one layer. */
    uint32_t            layerCount;     /**< 1, or PVK_REMAINING_ARRAY_LAYERS. */
} PvkImageSubresourceRange;

/** @brief One mip level of an image, named by a copy. */
typedef struct PvkImageSubresourceLayers {
    PvkImageAspectFlags aspectMask;     /**< PVK_IMAGE_ASPECT_COLOR_BIT: copies take color images. */
    uint32_t            mipLevel;       /**< The level, 0 for the base level; below the image's mipLevels. */
    uint32_t            baseArrayLayer; /**< 0: an image has one layer. */
    uint32_t            layerCount;     /**< 1. */
} PvkImageSubresourceLayers;

/** @brief Parameters for pvkCreateImageView(). */
typedef struct PvkImageViewCreateInfo {
    PvkImage  image;        /**< The image viewed. */
    PvkFormat format;       /**< The image's format, or PVK_FORMAT_UNDEFINED for it; the GS reads VRAM in the format it was written in. */
    uint32_t  baseMipLevel; /**< First mip level of the view; level 0 is the image's full size. */
    uint32_t  levelCount;   /**< Levels from baseMipLevel on, or PVK_REMAINING_MIP_LEVELS; 1 for a view rendered into. */
} PvkImageViewCreateInfo;

/**
 * @brief Creates a view of an image: the mip levels a binding samples or the level rendered into.
 *
 * A view of a texture goes into a PvkDescriptorImageInfo: TEX0 then points at
 * its base level (a smaller TW/TH when it is not level 0) and MIPTBP1/2 at the
 * levels after it, so one image can be sampled at full size by one set and
 * from a lower level by another. A view of one level of a color attachment
 * image, a swapchain image or a depth image goes into a
 * PvkRenderingAttachmentInfo. Views cost nothing on the PS2: they are a
 * record of the image and level range, read when a set is written or
 * rendering begins.
 *
 * @param device The device.
 * @param info The image and its levels.
 * @param[out] view The new view.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED for levels the image lacks or
 *         a format other than the image's, or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateImageView(PvkDevice device, const PvkImageViewCreateInfo *info, PvkImageView *view);

/**
 * @brief Destroys an image view. Sets that hold it must not be drawn with afterwards.
 * @param device The device.
 * @param view View to destroy.
 */
void      pvkDestroyImageView(PvkDevice device, PvkImageView view);

/** @} */

/* ======================================================================== */
/**
 * @defgroup samplers Samplers
 * @brief How a texture is read: filtering between texels and wrapping past its edges.
 *
 * A sampler goes into a combined image sampler binding next to the image
 * (PvkDescriptorImageInfo). On the PS2 its filters become GS TEX1.MMAG/MMIN
 * and its address modes CLAMP.WMS/WMT, written with the draw state. The GS
 * has no mirrored repeat, border color, anisotropy or depth comparison;
 * only repeat and clamp to edge exist.
 *
 * Mip level selection is TEX1.MXL/MMIN/K. The GS has no screen-space
 * derivatives: it computes LOD = log2(w) + mipLodBias from the vertex's
 * clip w (the Q it stores per vertex is 1/w), then clamps it to 0..MXL. So
 * mipLodBias carries the scale: log2 of the texels one pixel covers at
 * w = 1, which is log2(texture texels / (world size × focal length in
 * pixels)) for a perspective projection. The same LOD picks magFilter when it
 * is below 0 and minFilter otherwise. minLod must be 0 (the GS cannot clamp
 * from below); maxLod lowers MXL below the image's last level.
 *
 * With unnormalizedCoordinates the vertex shader's vec2 output is in texels
 * rather than 0 to 1, for sprite sheets and text. Draws with such a sampler
 * set GS PRIM.FST and store a UV register (12.4 fixed point) in place of
 * ST and Q: VU1 skips the divide by w, so the texture is not perspective
 * correct. The sampler must then clamp to edge on both axes,
 * use one filter for both magFilter and minFilter, nearest mipmapping and
 * maxLod 0.
 * @{
 */

/** @brief Rules for reading a texture, created with pvkCreateSampler(). */
typedef struct PvkSampler_T *PvkSampler;

/** @brief Texel filtering. */
typedef enum PvkFilter {
    PVK_FILTER_NEAREST = 0, /**< The nearest texel. GS MMAG/MMIN = NEAREST. */
    PVK_FILTER_LINEAR  = 1  /**< The 4 surrounding texels blended (bilinear). GS MMAG/MMIN = LINEAR. */
} PvkFilter;

/** @brief Mipmap selection. */
typedef enum PvkSamplerMipmapMode {
    PVK_SAMPLER_MIPMAP_MODE_NEAREST = 0, /**< Pick one level. GS MMIN = *_MIPMAP_NEAREST. */
    PVK_SAMPLER_MIPMAP_MODE_LINEAR  = 1  /**< Blend two levels (trilinear with PVK_FILTER_LINEAR). GS MMIN = *_MIPMAP_LINEAR. */
} PvkSamplerMipmapMode;

/** @brief A maxLod that never clamps: every level of the image is used. */
#define PVK_LOD_CLAMP_NONE 1000.0f

/** @brief What a coordinate outside 0 to 1 reads. */
typedef enum PvkSamplerAddressMode {
    PVK_SAMPLER_ADDRESS_MODE_REPEAT               = 0, /**< Tile the texture. GS WMS/WMT = REPEAT. */
    PVK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT      = 1, /**< Not supported. */
    PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE        = 2, /**< Stretch the edge texel outward. GS WMS/WMT = CLAMP. */
    PVK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER      = 3, /**< Not supported. */
    PVK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE = 4  /**< Not supported. */
} PvkSamplerAddressMode;

/** @brief Parameters for pvkCreateSampler(). All zeros is nearest filtering, repeat, the base level only. */
typedef struct PvkSamplerCreateInfo {
    PvkFilter             magFilter;    /**< Filter when a texel covers more than a pixel (zoomed in). GS TEX1.MMAG. */
    PvkFilter             minFilter;    /**< Filter when a pixel covers more than a texel (zoomed out). GS TEX1.MMIN. */
    PvkSamplerMipmapMode  mipmapMode;   /**< How levels are picked when the image has more than one and maxLod allows it. GS TEX1.MMIN. */
    PvkSamplerAddressMode addressModeU; /**< Wrapping of the s coordinate. GS CLAMP.WMS. */
    PvkSamplerAddressMode addressModeV; /**< Wrapping of the t coordinate. GS CLAMP.WMT. */
    float                 mipLodBias;   /**< Added to log2(w) to get the LOD (see @ref samplers); -128 to 127.9375, rounded to 1/16. GS TEX1.K. */
    float                 minLod;       /**< Must be 0: the GS has no lower LOD clamp. */
    float                 maxLod;       /**< Highest level used: 0 is the base level alone, PVK_LOD_CLAMP_NONE every level. The whole part becomes GS TEX1.MXL, capped at the image's last level. */
    uint32_t              unnormalizedCoordinates; /**< Nonzero: texture coordinates are in texels, not 0 to 1 (see @ref samplers). GS PRIM.FST with UV. */
} PvkSamplerCreateInfo;

/**
 * @brief Creates a sampler.
 * @param device The device.
 * @param info Filters and address modes.
 * @param[out] sampler The new sampler.
 * @return PVK_SUCCESS, PVK_ERROR_FEATURE_NOT_PRESENT for an address mode the GS
 *         lacks or a minLod other than 0, PVK_ERROR_VALIDATION_FAILED for a
 *         value outside the enums, a mipLodBias outside TEX1.K's range or
 *         unnormalizedCoordinates with filters, mipmapping, maxLod or address
 *         modes not allowed with it, or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateSampler(PvkDevice device, const PvkSamplerCreateInfo *info, PvkSampler *sampler);

/**
 * @brief Destroys a sampler. Descriptor sets that hold it must not be drawn with afterwards.
 * @param device The device.
 * @param sampler Sampler to destroy.
 */
void      pvkDestroySampler(PvkDevice device, PvkSampler sampler);

/** @} */

/* ======================================================================== */
/**
 * @defgroup swapchain Swapchain
 * @brief The framebuffers shown on the TV, and presenting them.
 * @{
 */

/** @brief The framebuffers shown on the TV in turn. */
typedef struct PvkSwapchain_T     *PvkSwapchain;

/**
 * @brief The video mode the swapchain is shown in, like a VK_KHR_display mode.
 *
 * Interlaced modes show one framebuffer for both fields of a picture, so they
 * present at most 30 (NTSC) or 25 (PAL) frames a second. Progressive 480p
 * presents up to 60 and needs a display that accepts it, which PCSX2 and
 * component or HDMI outputs do.
 */
typedef enum PvkDisplayMode {
    PVK_DISPLAY_MODE_AUTO = 0, /**< The console's region: NTSC or PAL, interlaced. */
    PVK_DISPLAY_MODE_NTSC,     /**< 480i: up to 448 lines, 60 fields a second; non-interlaced (240p) for an image of at most 224 lines. */
    PVK_DISPLAY_MODE_PAL,      /**< 576i: up to 512 lines, 50 fields a second; non-interlaced (288p) for an image of at most 256 lines. */
    PVK_DISPLAY_MODE_480P      /**< 480p: up to 480 lines progressive, 60 frames a second. */
} PvkDisplayMode;

/**
 * @brief When a presented image goes on screen.
 *
 * A present is ready once its wait semaphores are signaled. FIFO and
 * FIFO_RELAXED show every present, in order; IMMEDIATE shows every present
 * too, but mid-picture, so the TV can show parts of two images (tearing).
 * MAILBOX never tears and never makes drawing wait for the vblank: with 3
 * images one is on screen, one waits for the vblank and the third is free.
 */
typedef enum PvkPresentMode {
    PVK_PRESENT_MODE_IMMEDIATE    = 0, /**< DISPFB is written as soon as the present is ready, from the INTC_GS handler that signals its semaphore or from pvkQueuePresent() itself. */
    PVK_PRESENT_MODE_MAILBOX      = 1, /**< At the vblank, DISPFB takes the newest ready present; an older ready present is dropped when a newer one becomes ready, and its image is free at once. */
    PVK_PRESENT_MODE_FIFO         = 2, /**< At each vblank (even field in an interlaced mode), DISPFB takes the oldest present if ready. */
    PVK_PRESENT_MODE_FIFO_RELAXED = 3  /**< FIFO, but a present that becomes ready after a vblank that had none to show is shown at once. */
} PvkPresentMode;

/**
 * @brief Parameters for pvkCreateSwapchain().
 *
 * The size is free within what the display mode shows. The GS DISPLAY
 * register magnifies the image by whole factors, MAGH up to 16 and MAGV up
 * to 4, as far as the TV picture has room, and centers the result; what is
 * left over stays black. Both GS read circuits (DISPFB1, DISPFB2) start at
 * the image's first line.
 *
 * | displayMode | Width | Height | TV picture |
 * | --- | --- | --- | --- |
 * | NTSC | multiple of 64, up to 2048 | up to 448 | 2560 VCK units wide, 448 lines |
 * | PAL | multiple of 64, up to 2048 | up to 512 | 2560 VCK units wide, 512 lines |
 * | 480P | multiple of 64, up to 1408 | up to 480 | 1440 VCK units wide, 480 lines |
 *
 * In NTSC and PAL an image higher than one field (224 or 256 lines) is shown
 * interlaced, one image per two fields. A lower image is shown
 * non-interlaced, the whole image every vblank, so presents can follow each
 * other at 60 or 50 a second. 16:9 works in every display mode: a program
 * for a 16:9 TV gives its projection a 16:9 aspect.
 *
 * The format sets how many bits each framebuffer pixel has, and with that
 * the VRAM each framebuffer takes and the number of colors a pixel can hold.
 *
 * | format | GS format | Bits per pixel | Levels per channel | Colors | 640x448 framebuffer |
 * | --- | --- | --- | --- | --- | --- |
 * | PVK_FORMAT_CT32 | PSMCT32 | 32: 8 each of R, G, B, alpha | 256 | 16.7 million | 1120 KB |
 * | PVK_FORMAT_CT16 | PSMCT16S | 16: 5 each of R, G, B, 1 of alpha | 32 | 32768 | 560 KB |
 *
 * With PVK_FORMAT_CT16 the GS keeps the top 5 bits of each color channel
 * of every pixel drawn. Neighboring pixels of a smooth gradient then hold
 * the same color, so the gradient shows as bands. The alpha bit is 1 for a
 * drawn alpha of 0x80 or more. Textures keep their own formats.
 *
 * The GS format is PSMCT16S and not PSMCT16 because the GS pairs a PSMCT16
 * framebuffer with a PSMZ16 depth buffer only.
 */
typedef struct PvkSwapchainCreateInfo {
    uint32_t       width;       /**< Width in pixels: a multiple of 64 (GS FRAME.FBW), up to the display mode's limit. */
    uint32_t       height;      /**< Height in pixels, up to the display mode's lines. */
    PvkFormat      format;      /**< PVK_FORMAT_CT32 or PVK_FORMAT_CT16; see the format table above. Any other format returns PVK_ERROR_FORMAT_NOT_SUPPORTED. */
    uint32_t       imageCount;  /**< 2 or 3 framebuffers; each takes width x height x the format's bytes per pixel of the 4 MB GS VRAM in whole 8 KB pages. */
    PvkDisplayMode displayMode; /**< Video mode; 0 is PVK_DISPLAY_MODE_AUTO. */
    PvkPresentMode presentMode; /**< When a presented image goes on screen; 0 is PVK_PRESENT_MODE_IMMEDIATE. */
    uint32_t       imageUsage;  /**< PvkImageUsageFlagBits of the images, at least one: PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT to render into them, PVK_IMAGE_USAGE_SAMPLED_BIT to sample them, PVK_IMAGE_USAGE_TRANSFER_SRC_BIT for pvkCmdCopyImageToBuffer(). */
} PvkSwapchainCreateInfo;

/**
 * @brief Allocates the swapchain framebuffers in GS VRAM and turns on video output.
 *
 * Image 0 is shown first, so the first image to render into is image 1. The
 * video mode is set from PvkSwapchainCreateInfo::displayMode. Three 640x448
 * PVK_FORMAT_CT32 images take 3.4 MB of VRAM, which leaves no room for a
 * depth buffer of that size; three PVK_FORMAT_CT16 images take 1.7 MB.
 *
 * @param device The device.
 * @param info Swapchain parameters.
 * @param[out] swapchain The new swapchain.
 * @return PVK_SUCCESS, PVK_ERROR_FORMAT_NOT_SUPPORTED, PVK_ERROR_FEATURE_NOT_PRESENT
 *         (an image count, present mode, display mode or size the swapchain
 *         cannot have), PVK_ERROR_OUT_OF_DEVICE_MEMORY or
 *         PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateSwapchain(PvkDevice device, const PvkSwapchainCreateInfo *info, PvkSwapchain *swapchain);

/**
 * @brief Destroys the swapchain.
 * @param device The device.
 * @param swapchain Swapchain to destroy.
 */
void      pvkDestroySwapchain(PvkDevice device, PvkSwapchain swapchain);

/**
 * @brief Gets the swapchain images.
 *
 * Call with images = NULL to get the count, then again with an array of that size.
 *
 * @param device The device.
 * @param swapchain The swapchain.
 * @param[in,out] count Size of images on input; number written on output.
 * @param[out] images Image handles, or NULL.
 * @return PVK_SUCCESS.
 */
PvkResult pvkGetSwapchainImages(PvkDevice device, PvkSwapchain swapchain, uint32_t *count, PvkImage *images);

/**
 * @brief Picks the image to render into next and arranges a signal for when it is free.
 *
 * An image is free when DISPFB does not point at it, no queued present will
 * point DISPFB at it and no acquire has handed it out. A free image is
 * returned with the semaphore and fence signaled before the call returns.
 * With none free, FIFO, FIFO_RELAXED and IMMEDIATE show presents in order,
 * so the image that comes free first is known: its index is returned at
 * once and the semaphore and fence are signaled by the handler that performs
 * the flip. In MAILBOX either a flip or a replaced present frees an image
 * first, so the call sleeps until one does.
 *
 * @param device The device.
 * @param swapchain The swapchain.
 * @param timeout Nanoseconds a MAILBOX swapchain may sleep for a free image,
 *                counted in vblanks; UINT64_MAX for no limit, 0 to never
 *                sleep. The other modes never sleep.
 * @param semaphore Semaphore to signal when the image is free, or NULL.
 * @param fence Unsignaled fence not in use, to signal when the image is free, or NULL.
 * @param[out] imageIndex Index into the images from pvkGetSwapchainImages().
 * @return PVK_SUCCESS; PVK_NOT_READY (timeout 0) or PVK_TIMEOUT (any other
 *         timeout) if no image is free and no present is queued, so nothing
 *         would ever free one, or if a MAILBOX swapchain had no free image
 *         within the timeout; or PVK_ERROR_VALIDATION_FAILED if semaphore
 *         and fence are both NULL, the semaphore is signaled or has a signal
 *         pending, the fence is signaled or in use, or every image is
 *         acquired already.
 */
PvkResult pvkAcquireNextImage(PvkDevice device, PvkSwapchain swapchain, uint64_t timeout, PvkSemaphore semaphore,
                              PvkFence fence, uint32_t *imageIndex);

/** @brief Parameters for pvkQueuePresent(). */
typedef struct PvkPresentInfo {
    uint32_t            waitSemaphoreCount; /**< Number of entries in waitSemaphores, at most 4. */
    const PvkSemaphore *waitSemaphores;     /**< Semaphores that must be signaled before the flip; each is reset by the wait. */
    uint32_t            swapchainCount;     /**< Number of entries in swapchains, imageIndices and results: 1, the device has one swapchain. */
    const PvkSwapchain *swapchains;         /**< The device's swapchain. */
    const uint32_t     *imageIndices;       /**< Image to show. */
    PvkResult          *results;            /**< Written with the result for each swapchain, or NULL. */
} PvkPresentInfo;

/**
 * @brief Queues an image to be shown on the TV.
 *
 * Returns at once. Once its wait semaphores are all signaled, DISPFB is
 * pointed at the image when the swapchain's PvkPresentMode says: at a
 * vertical blank (even field in an interlaced mode) by the INTC_VBLANK_S
 * handler, or at once. The image that leaves the screen is then free for
 * the acquire waiting on it. One present per image can be queued, and the
 * call sleeps while there are that many.
 *
 * @param queue The graphics queue (family 0); the transfer queue does not present.
 * @param info What to show and what to wait for.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED if the queue is not
 *         the graphics queue, swapchainCount is
 *         not 1, the swapchain is not the device's, the image index is out
 *         of range or was not acquired, there are more than 4 wait
 *         semaphores, or a wait semaphore has no signal pending.
 */
PvkResult pvkQueuePresent(PvkQueue queue, const PvkPresentInfo *info);

/** @} */

/* ======================================================================== */
/**
 * @defgroup buffers Buffers
 * @brief Ranges of EE main RAM that the graphics hardware reads, such as vertex data.
 * @{
 */

/** @brief A range of EE main RAM that DMA reads directly, e.g. vertex data; bound to type 0 memory. */
typedef struct PvkBuffer_T        *PvkBuffer;

/** @brief Parameters for pvkCreateBuffer(). */
typedef struct PvkBufferCreateInfo {
    size_t          size;                  /**< Size in bytes; rounded up to a multiple of 16. */
    PvkSharingMode  sharingMode;           /**< PVK_SHARING_MODE_EXCLUSIVE or PVK_SHARING_MODE_CONCURRENT. */
    uint32_t        queueFamilyIndexCount; /**< CONCURRENT only: number of entries in queueFamilyIndices, at least 2. */
    const uint32_t *queueFamilyIndices;    /**< CONCURRENT only: the families, each once. */
} PvkBufferCreateInfo;

/**
 * @brief Creates a buffer. It has no memory until pvkBindBufferMemory() places it in a type 0 allocation.
 * @param device The device.
 * @param info Buffer parameters.
 * @param[out] buffer The new buffer.
 * @return PVK_SUCCESS or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateBuffer(PvkDevice device, const PvkBufferCreateInfo *info, PvkBuffer *buffer);

/**
 * @brief Destroys a buffer. Its memory stays with the allocation it was bound to.
 * @param device The device.
 * @param buffer Buffer to destroy.
 */
void      pvkDestroyBuffer(PvkDevice device, PvkBuffer buffer);

/**
 * @brief Reports the memory a buffer needs.
 *
 * size is the buffer's size rounded up to 16 plus 48 bytes: a vertex binding
 * is read in whole 16-byte units, up to 48 bytes past its last vertex.
 * alignment is 64 (a cache line; the DMA reads qwords), memoryTypeBits is type 0.
 *
 * @param device The device.
 * @param buffer The buffer.
 * @param[out] requirements Filled in.
 */
void      pvkGetBufferMemoryRequirements(PvkDevice device, PvkBuffer buffer, PvkMemoryRequirements *requirements);

/**
 * @brief Places a buffer in a type 0 (EE RAM) allocation. A buffer is bound once.
 * @param device The device.
 * @param buffer The buffer, not yet bound.
 * @param memory A type 0 allocation.
 * @param offset Byte offset in the allocation, a multiple of 64.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED when the buffer is bound
 *         already, the memory is VRAM, the offset is misaligned or the buffer
 *         does not fit.
 */
PvkResult pvkBindBufferMemory(PvkDevice device, PvkBuffer buffer, PvkDeviceMemory memory, size_t offset);

/** @} */

/* ======================================================================== */
/**
 * @defgroup pipelines Shaders and pipelines
 * @brief Compiled GLSL shaders and the pipelines built from them.
 * @{
 */

/** @brief A compiled shader (see PvkShaderCode). */
typedef struct PvkShaderModule_T  *PvkShaderModule;
/** @brief Declares what a pipeline's shaders read from outside the vertex buffer (see PvkPipelineLayoutCreateInfo). */
typedef struct PvkPipelineLayout_T *PvkPipelineLayout;
/** @brief The shape of a descriptor set: which bindings it has and what each holds (see @ref descriptors). */
typedef struct PvkDescriptorSetLayout_T *PvkDescriptorSetLayout;
/** @brief A vertex shader, or a mesh shader and its task shader (VU1 code), plus GS state, or a compute shader (VU1 code), created ahead of time. */
typedef struct PvkPipeline_T      *PvkPipeline;
/** @brief Holds the VU1 programs of the pipelines created through it, so pipelines with the same program share one copy (see PvkPipelineCacheCreateInfo). */
typedef struct PvkPipelineCache_T *PvkPipelineCache;

/** @brief Shader stages. The values are bits, so they can be ORed into a stage mask. */
typedef enum PvkShaderStage {
    PVK_SHADER_STAGE_VERTEX       = 1,    /**< Runs on VU1, once per vertex of a draw. */
    PVK_SHADER_STAGE_TESSELLATION_CONTROL_BIT    = 2, /**< Runs on VU1, once per output control point of a patch, and sets the patch's tessellation levels. */
    PVK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT = 4, /**< Runs on VU1, once per vertex the tessellation of a patch makes. */
    PVK_SHADER_STAGE_FRAGMENT     = 0x10, /**< Becomes GS settings. */
    PVK_SHADER_STAGE_COMPUTE_BIT  = 0x20, /**< Runs on VU1, once per invocation of a pvkCmdDispatch(). */
    PVK_SHADER_STAGE_TASK_BIT_EXT = 0x40, /**< Runs on VU1, once per invocation of a pvkCmdDrawMeshTasksEXT(), and starts the mesh shader's work groups. */
    PVK_SHADER_STAGE_MESH_BIT_EXT = 0x80  /**< Runs on VU1, once per invocation of a mesh work group, and writes the group's vertices and primitives. */
} PvkShaderStage;

/**
 * @brief How vertices are grouped into primitives.
 *
 * Each value is a GS primitive type, so the GS assembles the shapes itself.
 * A draw is split into VU1 batches; a strip or fan batch repeats the vertices
 * the next primitive shares with the previous batch (2 for a triangle strip,
 * the hub and the last vertex for a fan, 1 for a line strip), so the join is
 * seamless. Lists are cut to whole primitives, strips and fans draw nothing
 * with fewer vertices than one primitive. No primitive restart index.
 */
typedef enum PvkPrimitiveTopology {
    PVK_PRIMITIVE_TOPOLOGY_POINT_LIST     = 0, /**< Every vertex is a point (GS PRIM point). */
    PVK_PRIMITIVE_TOPOLOGY_LINE_LIST      = 1, /**< Every 2 vertices form a line. */
    PVK_PRIMITIVE_TOPOLOGY_LINE_STRIP     = 2, /**< Each vertex after the first makes a line with the previous one. */
    PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST  = 3, /**< Every 3 vertices form a triangle. */
    PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP = 4, /**< Each vertex after the second makes a triangle with the previous two. */
    PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN   = 5, /**< Each vertex after the second makes a triangle with the previous one and the first. */
    PVK_PRIMITIVE_TOPOLOGY_SPRITE_LIST    = 6, /**< PS2 only: every 2 vertices are opposite corners of an axis-aligned rectangle (GS PRIM sprite). The rectangle takes the second vertex's color and depth; texture coordinates interpolate between the corners. */
    PVK_PRIMITIVE_TOPOLOGY_PATCH_LIST     = 10 /**< Every patchControlPoints vertices are the control points of a patch, which the tessellation stages cut into triangles, lines or points. */
} PvkPrimitiveTopology;

/** @brief Most vertex inputs a vertex shader can have. */
#define PVK_MAX_VERTEX_INPUTS 8

/** @brief Most vertex buffer bindings a pipeline can declare and a command buffer can bind. */
#define PVK_MAX_VERTEX_BINDINGS 8

/** @brief Size of the push constant range, in bytes. */
#define PVK_MAX_PUSH_CONSTANT_BYTES 128

/** @brief Most descriptor sets a pipeline layout can have and a command buffer can bind. */
#define PVK_MAX_DESCRIPTOR_SETS 4

/** @brief Most uniform blocks one vertex shader can declare. */
#define PVK_MAX_UNIFORM_BLOCKS 8

/** @brief VU1 memory set aside for a vertex shader's uniform blocks together, in bytes. */
#define PVK_MAX_UNIFORM_BYTES 1024

/** @brief Most storage blocks one compute, task or mesh shader can declare. */
#define PVK_MAX_STORAGE_BLOCKS 4

/** @brief VU1 data memory a dispatch's storage blocks and uniform blocks share, in bytes: 1008 of its 1024 qwords. */
#define PVK_MAX_STORAGE_BYTES 16128

/** @brief Largest local_size_x, local_size_y and local_size_z of a compute, task or mesh shader. */
#define PVK_MAX_COMPUTE_WORK_GROUP_SIZE 256

/** @brief Largest max_vertices of a mesh shader. */
#define PVK_MAX_MESH_OUTPUT_VERTICES 256

/** @brief Largest max_primitives of a mesh shader. */
#define PVK_MAX_MESH_OUTPUT_PRIMITIVES 256

/** @brief VU1 data memory a mesh draw's task payload, shared variables, storage blocks and mesh shader outputs share, in bytes: 922 of its 1024 qwords. */
#define PVK_MAX_MESH_MEMORY_BYTES 14752

/** @brief VU1 data memory a mesh shader's vertex and primitive records may take, in bytes: PVK_MAX_MESH_MEMORY_BYTES less the two GIF packets VU1 builds the primitives in. */
#define PVK_MAX_MESH_OUTPUT_BYTES 12800

/** @brief Largest task payload, in bytes. */
#define PVK_MAX_TASK_PAYLOAD_BYTES 4096

/** @brief Most VU1 data memory the shared variables of a task shader or of a mesh shader may take, in bytes: a qword per scalar, vector or matrix column. */
#define PVK_MAX_SHARED_BYTES 4096

/** @brief Most control points of a tessellation patch. */
#define PVK_MAX_TESSELLATION_PATCH_SIZE 32

/** @brief Largest tessellation level: the most segments an edge of a patch is cut into. */
#define PVK_MAX_TESSELLATION_LEVEL 64

/**
 * @brief A uniform block of a vertex shader and where VU1 keeps it.
 *
 * shaderc places a shader's blocks one after another, in (set, binding)
 * order, in the PVK_MAX_UNIFORM_BYTES of VU1 memory reserved for them; the
 * draw fills each from the buffer in the bound descriptor set. A task
 * shader's blocks are packed against the end of that memory, a mesh shader's
 * against its start, so the two shaders of a mesh pipeline share it.
 *
 * A block, push constant or uniform, holds float, vec2, vec3, vec4, int and
 * matrix members and arrays of vectors or matrices, column-major. An array
 * element or matrix column may be picked at run time by an int member of a
 * block, gl_InstanceIndex or int() of a float, one such index per read. VU1
 * forms the address in an integer register, so the elements must be whole
 * 16-byte qwords (vec4, matrices, or any std140 array) and a vector's
 * component cannot be picked. The index is clamped to the array only when
 * the device has PvkPhysicalDeviceFeatures::robustBufferAccess.
 */
typedef struct PvkShaderUniformBlock {
    uint32_t set;     /**< Descriptor set index of the block (0 when the GLSL names none). */
    uint32_t binding; /**< Its binding number. */
    uint32_t qword;   /**< First qword of the block in the uniform area. */
    uint32_t bytes;   /**< Size of the block, std140. */
} PvkShaderUniformBlock;

/**
 * @brief A storage block of a compute, task or mesh shader and how its buffer range is used.
 *
 * pvkCmdDispatch() copies the buffer range bound to each block into VU1 data
 * memory, one block after another in (set, binding) order behind the shader's
 * uniform blocks, and copies a block the shader writes back into the buffer
 * when VU1 has finished. Each range is rounded up to 16 bytes; the ranges of
 * one dispatch and the shader's uniform blocks together take at most
 * PVK_MAX_STORAGE_BYTES. pvkCmdDrawMeshTasksEXT() copies a task and a mesh
 * shader's blocks in and out that way too, behind the task payload and the
 * task shader's shared variables; those ranges, the payload, the shared
 * variables and the mesh shader's outputs take at most
 * PVK_MAX_MESH_MEMORY_BYTES.
 *
 * A block (std430) holds float, int, uint, vec2, vec3, vec4 and matrix
 * members, structs of those and arrays of any of them; its last member may
 * be a runtime array, whose length() is the bound range's bytes past
 * arrayOffset divided by arrayStride. A float, int, uint or vector is read
 * or written alone, a struct of those also whole, a matrix is read whole or
 * by column and written by column. An array element or matrix column may be
 * picked at run time by an int or uint, one such index per access. VU1 forms
 * the address in an integer register, so those elements must be whole
 * 16-byte qwords (vec4, matrices, structs of 16, 32, ... bytes) and a
 * vector's component cannot be picked. The index is clamped to the array
 * only when the device has PvkPhysicalDeviceFeatures::robustBufferAccess.
 * VU1 computes with floats: an int or uint member is converted when
 * arithmetic reads it and when a computed value is stored to it, exact up to
 * 16777216.
 */
typedef struct PvkShaderStorageBlock {
    uint32_t set;         /**< Descriptor set index of the block (0 when the GLSL names none). */
    uint32_t binding;     /**< Its binding number. */
    uint32_t bytes;       /**< Size of the block without its runtime array: the smallest range that may be bound. */
    uint32_t arrayOffset; /**< Byte offset of its runtime array. */
    uint32_t arrayStride; /**< Bytes per element of the runtime array, or 0 when the block has none. */
    uint32_t written;     /**< Nonzero when the shader stores to the block: the dispatch copies the range back into the buffer. */
} PvkShaderStorageBlock;

/** @brief What a specialization constant of a vertex shader holds. VU1 computes with floats, so the pipeline converts the value to one. */
typedef enum PvkSpecConstantType {
    PVK_SPEC_CONSTANT_TYPE_FLOAT = 0, /**< GLSL float: the 4 bytes are the float. */
    PVK_SPEC_CONSTANT_TYPE_INT   = 1, /**< GLSL int: a signed 32-bit integer. */
    PVK_SPEC_CONSTANT_TYPE_UINT  = 2, /**< GLSL uint: an unsigned 32-bit integer. */
    PVK_SPEC_CONSTANT_TYPE_BOOL  = 3  /**< GLSL bool: 32 bits, 0 = false, anything else = true. */
} PvkSpecConstantType;

/**
 * @brief A specialization constant of a vertex shader (layout(constant_id = n) in the GLSL) and where it sits in the VU1 code.
 *
 * shaderc loads the constant with an LOI instruction whose 32-bit immediate is
 * the default from the GLSL. The microcode in the shader module keeps that default;
 * pvkCreateGraphicsPipeline() writes the value the stage's
 * PvkSpecializationInfo gives it over the immediate in the pipeline's own copy
 * of the code, as the float VU1 computes with. A vector constant has one entry
 * per specialized component. Only vertex shaders have specialization
 * constants: the fragment stage becomes GS settings, with no code to rewrite,
 * so shaderc rejects one there.
 */
typedef struct PvkShaderSpecConstant {
    uint32_t            constantID; /**< The constant_id. */
    const uint32_t     *vu1Word;    /**< The LOI immediate holding its default, in the microcode. */
    PvkSpecConstantType type;       /**< How to read the 4 bytes the application gives. */
} PvkShaderSpecConstant;

/**
 * @brief A compiled shader, as generated by tools/shaderc.
 *
 * shaderc simplifies the SPIR-V with spirv-opt before compiling it. Calls to the
 * shader's own functions and its local variables disappear into plain code
 * working on VU1 registers, and a loop that always runs the same number of
 * times is written out as repeated code instead of a loop. if/else, ?: and
 * loops whose number of times depends on the data become VU1 branches. A
 * specialization constant keeps its default in the code (see
 * PvkShaderSpecConstant); a branch or loop count that depends on one stays a
 * branch, since its value is only known when the pipeline is created.
 *
 * A mesh shader (GL_EXT_mesh_shader) runs as work groups of invocations with
 * the built-in inputs, push constants, uniform blocks and storage blocks of a
 * compute shader. It writes gl_MeshVerticesEXT[].gl_Position, per vertex at
 * most one vec4 (the color), one vec2 (the texture coordinate) and one float
 * (the fog amount) output, the indices of its primitives in
 * gl_PrimitiveTriangleIndicesEXT, gl_PrimitiveLineIndicesEXT or
 * gl_PrimitivePointIndicesEXT, and gl_CullPrimitiveEXT per primitive. A vec4
 * output declared perprimitiveEXT is the color of a whole primitive and takes
 * the place of the per-vertex color. SetMeshOutputsEXT says how many vertex
 * and primitive records the work group filled. An output element is picked by
 * a constant or by an int computed at run time, clamped to the array only
 * with robustBufferAccess. Stores to gl_PointSize and gl_PrimitiveID are
 * accepted and change nothing: a GS point is one pixel, and no fragment
 * shader reads the ID. shaderc rejects gl_ClipDistance, gl_CullDistance,
 * gl_Layer and gl_ViewportIndex.
 *
 * A task shader has those inputs and blocks too. It fills the task payload, a
 * taskPayloadSharedEXT variable of floats, ints, vectors, matrices and
 * structs and arrays of them, and calls EmitMeshTasksEXT with the mesh work
 * group counts. Of a work group's invocations the first to reach the call
 * sets the counts; a count of 0 runs no mesh work group. The mesh shader
 * reads the payload through a declaration of that type.
 *
 * A task and a mesh shader may declare shared variables of floats, ints,
 * vectors, matrices and structs and arrays of them, PVK_MAX_SHARED_BYTES per
 * shader with a qword for each scalar, vector and matrix column, and call
 * barrier(). VU1 runs a work group's invocations one after another: an
 * invocation that reaches a barrier() stores the registers in use in VU1
 * data memory and the next invocation runs, and when every invocation has
 * reached a barrier() or returned, each goes on in turn behind its own.
 * memoryBarrierShared() compiles to nothing, a store being in VU1 data
 * memory before the next read. A shared variable is written a member or an
 * element at a time. A whole shared struct or array can be read in one
 * statement when the struct or array has at most 8 members or elements,
 * each a scalar or a vector; a larger or nested one is read a member or
 * an element at a time. A compute shader has neither.
 *
 * A tessellation control shader runs on VU1 once per output control point
 * of a patch, behind the vertex shader, which has run for each of the
 * patch's control points. It reads gl_in[].gl_Position and, per control
 * point, what the vertex shader wrote beside it: one vec4, one vec2 and one
 * float, told apart by type. It writes gl_out[].gl_Position, per-vertex
 * outputs at locations 0 to 6, per-patch outputs at locations 0 to 29, each
 * location a qword, and gl_TessLevelOuter and gl_TessLevelInner. It reads
 * gl_InvocationID, gl_PatchVerticesIn and gl_PrimitiveID, may read its own
 * outputs, and may call barrier(), which works as in a mesh shader. Stores
 * to gl_PointSize and the clip and cull distances change nothing.
 *
 * A tessellation evaluation shader runs on VU1 once per vertex of the
 * triangles, lines or points a patch is cut into. Its input layout names
 * triangles, quads or isolines, equal_spacing, fractional_even_spacing or
 * fractional_odd_spacing, cw or ccw, and point_mode. It reads gl_TessCoord,
 * the control shader's outputs through gl_in[] and input declarations at
 * their locations, the two level arrays, gl_PatchVerticesIn and
 * gl_PrimitiveID, and writes what a vertex shader writes: gl_Position, one
 * vec4 color, one vec2 texture coordinate and one float fog amount. Uniform
 * blocks and push constants serve both shaders; storage blocks neither.
 *
 * Applications never fill this in by hand: shaderc writes a .pvs file (see
 * PvkPvsHeader), and pvkCreateShaderModule() builds one of these from the
 * file's bytes.
 */
typedef struct PvkShaderCode {
    PvkShaderStage stage;                  /**< Vertex, tessellation control, tessellation evaluation, fragment, compute, task or mesh. */
    const char    *name;                   /**< Source file name, for error messages. */
    const char    *entryPoint;             /**< Name of its entry point, as the GLSL declares it (main). */

    const uint32_t *vu1CodeStart;          /**< Every stage but fragment: start of the VU1 microcode, copied out of the .pvs file. */
    const uint32_t *vu1CodeEnd;            /**< Every stage but fragment: end of the VU1 microcode. */
    const uint32_t *vu1Convert;            /**< Vertex: the input conversion block in the microcode, preceded by one load per input: a branch, its delay slot, then 4 rows of one instruction per input (itof0, muli, maxi, mul by VF00). The instruction before an input's muli holds the input's scale in a loi, the last muli holds -1 for the maxi row. pvkCreateGraphicsPipeline() rewrites the block in its copy of the code for each attribute's format and points each load at the input's qword of the vertex or the instance. */
    uint32_t        vu1ClampCount;         /**< Every stage but fragment: number of entries in vu1Clamps. */
    const uint32_t *const *vu1Clamps;      /**< Every stage but fragment: the run-time index clamps in the microcode, 3 instruction pairs each, NOP'd in the pipeline's copy unless the device has robustBufferAccess. */
    uint32_t        vu1SpecConstantCount;  /**< Every stage but fragment: number of entries in vu1SpecConstants. */
    const PvkShaderSpecConstant *vu1SpecConstants; /**< Every stage but fragment: its specialization constants, each the LOI immediate in the microcode that holds its default; pvkCreateGraphicsPipeline() or pvkCreateComputePipelines() overwrites the immediate in its copy of the code with the value the stage's PvkSpecializationInfo gives it. */
    uint32_t        inputCount;            /**< Vertex: number of inputs, each one vec4. Tessellation evaluation: 1, the tessellation coordinate. */
    uint32_t        inputLocations[PVK_MAX_VERTEX_INPUTS]; /**< Vertex: input locations, in the order VU1 reads them. */
    int32_t         colorOutputLocation;   /**< Vertex, tessellation evaluation and mesh: location of the color output, or -1 if none. */
    int32_t         texcoordOutputLocation;/**< Vertex, tessellation evaluation and mesh: location of the vec2 texture coordinate output, or -1 if none. When set, VU1 emits ST (or UV for a sampler with unnormalizedCoordinates), RGBAQ, XYZ2 per vertex instead of RGBAQ, XYZ2. */
    int32_t         fogOutputLocation;     /**< Vertex, tessellation evaluation and mesh: location of the float output, the fog amount, or -1 if none. When set, VU1 clamps the value to 0..1 (0 = all fog, 1 = no fog, in 256 steps) and emits it per vertex in the GS FOG register, between RGBAQ and XYZ2; the GS interpolates it across the primitive. */
    uint32_t        pushConstantBytes;     /**< Every stage but fragment: size of its push constant block, 0 if it has none. */
    uint32_t        uniformBlockCount;     /**< Every stage but fragment: number of entries in uniformBlocks. */
    PvkShaderUniformBlock uniformBlocks[PVK_MAX_UNIFORM_BLOCKS]; /**< Every stage but fragment: its uniform blocks, in (set, binding) order. */

    int32_t         colorInputLocation;   /**< Fragment: location of the color input it uses, or -1 if none. */
    int32_t         texcoordInputLocation; /**< Fragment: location of the vec2 input it samples with, or -1 if it does not sample. */
    uint32_t        gouraud;               /**< Fragment: GS PRIM.IIP (blend vertex colors). */
    uint32_t        textured;              /**< Fragment: GS PRIM.TME (reads a texture). */
    uint32_t        textureFunction;       /**< Fragment: GS TEX0.TFX, 0 = modulate (texture * color), 1 = decal (texture only). */
    int32_t         samplerBinding;        /**< Fragment: the sampler2D's binding, or -1 if it has none. */
    int32_t         samplerSet;            /**< Fragment: the sampler2D's descriptor set (0 when the GLSL names none), or -1 if it has no sampler. */
    uint32_t        alphaTest;             /**< Fragment: GS TEST.ATE, 1 when the shader has a discard. The discard is unconditional, or its condition compares the alpha of the color the shader writes with a constant; shaderc rejects a discard on any other condition. A pixel that fails the test writes no color and no depth. */
    uint32_t        alphaTestFunction;     /**< Fragment: GS TEST.ATST, the comparison a pixel's alpha must pass to be kept: 0 never, 1 always, 2 <, 3 <=, 4 ==, 5 >=, 6 >, 7 !=. */
    uint32_t        alphaTestReference;    /**< Fragment: GS TEST.AREF, the value the alpha is compared with, 0 to 255 where 128 is 1.0; the shader's comparison is carried out on those steps. */
    int32_t         fogInputLocation;      /**< Fragment: location of the float input it fogs by, or -1 if it does not fog. */
    uint32_t        fog;                   /**< Fragment: GS PRIM.FGE, 1 when the shader mixes the red, green and blue of the color it writes with a constant vec3 by its float input, and keeps the alpha; shaderc rejects any other mix(). */
    uint32_t        fogColor;              /**< Fragment: GS FOGCOL, the constant the shader mixes with: red in bits 0-7, green in bits 8-15, blue in bits 16-23. */

    uint32_t        localSize[3];          /**< Compute, task and mesh: local_size_x, local_size_y and local_size_z, the invocations of one work group along each axis. The microcode holds the loops over the work groups and over these. */
    uint32_t        storageBlockCount;     /**< Compute, task and mesh: number of entries in storageBlocks. */
    PvkShaderStorageBlock storageBlocks[PVK_MAX_STORAGE_BLOCKS]; /**< Compute, task and mesh: its storage blocks, in (set, binding) order. */

    uint32_t        meshMaxVertices;       /**< Mesh: max_vertices, the vertex records one work group may write. */
    uint32_t        meshMaxPrimitives;     /**< Mesh: max_primitives, the primitive records one work group may write. */
    uint32_t        meshPrimitiveVertices; /**< Mesh: vertices per primitive of its output layout: 1 points, 2 lines, 3 triangles. */
    uint32_t        meshOutputAddress;     /**< Mesh: first VU1 data memory qword of its outputs, which reach to the end of the memory: the vertex records, the primitive records, then the two GIF packets. */
    uint32_t        meshKickAddress;       /**< Mesh: VU1 data memory qword of the GIF packet the first kick of a draw fills. */
    uint32_t        payloadBytes;          /**< Task and mesh: size of the task payload in VU1 data memory, a qword per scalar, vector or matrix column; 0 if the shader declares none. */
    uint32_t        sharedBytes;           /**< Task and mesh: VU1 data memory the shader keeps for its own work groups: its shared variables, a qword per scalar, vector or matrix column, and for each invocation the registers a barrier() holds. */

    uint32_t        vu1EpilogueWord;       /**< Vertex: word offset in the microcode of the first instruction pair behind the shader body; a tessellation pipeline writes a call of the control program there. */
    uint32_t        vu1NextWord;           /**< Vertex: word offset of the pair that moves on to the next vertex. */
    uint32_t        vu1KickWord;           /**< Vertex: word offset of the pair that XGKICKs the batch. */
    uint32_t        vu1CullWord;           /**< Vertex and tessellation evaluation: word offset of the culling code's first pair; a pipeline with depthClipEnable writes a branch to vu1ClipWord there. */
    uint32_t        vu1ClipWord;           /**< Vertex and tessellation evaluation: word offset of the depth clip code, which lies behind the XGKICK. */
    uint32_t        tessOutputVertices;    /**< Tessellation control: layout(vertices = n), the control points of the patch it writes. */
    uint32_t        tessBaseAddress;       /**< Tessellation control: lowest VU1 data memory qword the control program keeps data in; a batch's vertices stay below it. */
    uint32_t        tessInputs;            /**< Tessellation control: the vertex shader outputs it reads: bit 0 the vec4, bit 1 the vec2, bit 2 the float. */
    uint32_t        tessDomain;            /**< Tessellation evaluation: 0 triangles, 1 quads, 2 isolines. */
    uint32_t        tessSpacing;           /**< Tessellation evaluation: 0 equal_spacing, 1 fractional_even_spacing, 2 fractional_odd_spacing. */
    uint32_t        tessClockwise;         /**< Tessellation evaluation: 1 for cw, 0 for ccw. */
    uint32_t        tessPointMode;         /**< Tessellation evaluation: 1 for point_mode. */
} PvkShaderCode;

/** @brief The first word of a .pvs file: "PVS1". */
#define PVK_PVS_MAGIC   0x31535650u
/** @brief The .pvs layout version PvkPvsHeader describes. */
#define PVK_PVS_VERSION 6u

/** @brief One specialization constant of a vertex shader in a .pvs file. */
typedef struct PvkPvsSpecConstant {
    uint32_t constantID; /**< The constant_id. */
    uint32_t word;       /**< Word offset in the microcode of the LOI immediate holding its default. */
    uint32_t type;       /**< PvkSpecConstantType. */
} PvkPvsSpecConstant;

/**
 * @brief The header of a .pvs file: a compiled shader as tools/shaderc writes it and pvkCreateShaderModule() reads it.
 *
 * The header is followed by the shader's name and entry point (NUL-terminated
 * strings) and, for every stage but fragment, the word offsets of its
 * run-time index clamps, its specialization constants and its VU1 microcode.
 * Every value is a little-endian 32-bit word and every offset counts bytes
 * from the start of the file. The fields from inputCount on are the
 * PvkShaderCode fields of the same names.
 *
 * For every stage but fragment, shaderc writes the VU1 assembly, runs dvp-as
 * on it and puts the assembled microcode into the file.
 */
typedef struct PvkPvsHeader {
    uint32_t magic;            /**< PVK_PVS_MAGIC. */
    uint32_t version;          /**< PVK_PVS_VERSION. */
    uint32_t fileBytes;        /**< Size of the whole file, a multiple of 4. */
    uint32_t stage;            /**< PvkShaderStage. */
    uint32_t nameOffset;       /**< The source file name. */
    uint32_t entryPointOffset; /**< The entry point's name. */
    uint32_t codeOffset;       /**< Every stage but fragment: the VU1 microcode. */
    uint32_t codeWords;        /**< Every stage but fragment: its size in 32-bit words. */
    uint32_t convertWord;      /**< Vertex: word offset of the input conversion block in the microcode. */
    uint32_t clampCount;       /**< Every stage but fragment: number of run-time index clamps. */
    uint32_t clampsOffset;     /**< Every stage but fragment: their word offsets in the microcode, one uint32_t each. */
    uint32_t specCount;        /**< Every stage but fragment: number of specialization constants. */
    uint32_t specsOffset;      /**< Every stage but fragment: the PvkPvsSpecConstant entries. */
    uint32_t inputCount;       /**< PvkShaderCode::inputCount. */
    uint32_t inputLocations[PVK_MAX_VERTEX_INPUTS]; /**< PvkShaderCode::inputLocations. */
    int32_t  colorOutputLocation;    /**< PvkShaderCode::colorOutputLocation. */
    int32_t  texcoordOutputLocation; /**< PvkShaderCode::texcoordOutputLocation. */
    int32_t  fogOutputLocation;      /**< PvkShaderCode::fogOutputLocation. */
    uint32_t pushConstantBytes;      /**< PvkShaderCode::pushConstantBytes. */
    uint32_t uniformBlockCount;      /**< PvkShaderCode::uniformBlockCount. */
    PvkShaderUniformBlock uniformBlocks[PVK_MAX_UNIFORM_BLOCKS]; /**< PvkShaderCode::uniformBlocks. */
    int32_t  colorInputLocation;     /**< PvkShaderCode::colorInputLocation. */
    int32_t  texcoordInputLocation;  /**< PvkShaderCode::texcoordInputLocation. */
    uint32_t gouraud;                /**< PvkShaderCode::gouraud. */
    uint32_t textured;               /**< PvkShaderCode::textured. */
    uint32_t textureFunction;        /**< PvkShaderCode::textureFunction. */
    int32_t  samplerBinding;         /**< PvkShaderCode::samplerBinding. */
    int32_t  samplerSet;             /**< PvkShaderCode::samplerSet. */
    uint32_t alphaTest;              /**< PvkShaderCode::alphaTest. */
    uint32_t alphaTestFunction;      /**< PvkShaderCode::alphaTestFunction. */
    uint32_t alphaTestReference;     /**< PvkShaderCode::alphaTestReference. */
    int32_t  fogInputLocation;       /**< PvkShaderCode::fogInputLocation. */
    uint32_t fog;                    /**< PvkShaderCode::fog. */
    uint32_t fogColor;               /**< PvkShaderCode::fogColor. */
    uint32_t localSize[3];           /**< PvkShaderCode::localSize. */
    uint32_t storageBlockCount;      /**< PvkShaderCode::storageBlockCount. */
    PvkShaderStorageBlock storageBlocks[PVK_MAX_STORAGE_BLOCKS]; /**< PvkShaderCode::storageBlocks. */
    uint32_t meshMaxVertices;        /**< PvkShaderCode::meshMaxVertices. */
    uint32_t meshMaxPrimitives;      /**< PvkShaderCode::meshMaxPrimitives. */
    uint32_t meshPrimitiveVertices;  /**< PvkShaderCode::meshPrimitiveVertices. */
    uint32_t meshOutputAddress;      /**< PvkShaderCode::meshOutputAddress. */
    uint32_t meshKickAddress;        /**< PvkShaderCode::meshKickAddress. */
    uint32_t payloadBytes;           /**< PvkShaderCode::payloadBytes. */
    uint32_t sharedBytes;            /**< PvkShaderCode::sharedBytes. */
    uint32_t epilogueWord;           /**< PvkShaderCode::vu1EpilogueWord. */
    uint32_t nextWord;               /**< PvkShaderCode::vu1NextWord. */
    uint32_t kickWord;               /**< PvkShaderCode::vu1KickWord. */
    uint32_t cullWord;               /**< PvkShaderCode::vu1CullWord. */
    uint32_t clipWord;               /**< PvkShaderCode::vu1ClipWord. */
    uint32_t tessOutputVertices;     /**< PvkShaderCode::tessOutputVertices. */
    uint32_t tessBaseAddress;        /**< PvkShaderCode::tessBaseAddress. */
    uint32_t tessInputs;             /**< PvkShaderCode::tessInputs. */
    uint32_t tessDomain;             /**< PvkShaderCode::tessDomain. */
    uint32_t tessSpacing;            /**< PvkShaderCode::tessSpacing. */
    uint32_t tessClockwise;          /**< PvkShaderCode::tessClockwise. */
    uint32_t tessPointMode;          /**< PvkShaderCode::tessPointMode. */
} PvkPvsHeader;

/**
 * @brief Parameters for pvkCreateShaderModule().
 *
 * pCode holds the bytes of a .pvs file (see PvkPvsHeader), which the
 * application has read from a file or keeps in its own data. The module
 * copies what it needs, so the bytes may be freed once
 * pvkCreateShaderModule() returns.
 */
typedef struct PvkShaderModuleCreateInfo {
    PvkStructureType sType;    /**< PVK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO. */
    const void      *pNext;    /**< NULL. */
    uint32_t         flags;    /**< 0. */
    size_t           codeSize; /**< Bytes in pCode: the size of the .pvs file. */
    const uint32_t  *pCode;    /**< The .pvs file's contents. */
} PvkShaderModuleCreateInfo;

/** @brief Part of the push constant range that one or more shader stages read. */
typedef struct PvkPushConstantRange {
    uint32_t stageFlags; /**< PvkShaderStage values ORed together. Only the stages VU1 runs (vertex, compute, task and mesh) can read push constants on the PS2. */
    uint32_t offset;     /**< First byte of the range; a multiple of 4. */
    uint32_t size;       /**< Bytes in the range; a multiple of 4, offset + size at most PVK_MAX_PUSH_CONSTANT_BYTES. */
} PvkPushConstantRange;

/**
 * @brief Parameters for pvkCreatePipelineLayout().
 *
 * The push constant ranges may not overlap. Set layout i describes the
 * descriptor set bound at index i with pvkCmdBindDescriptorSets().
 */
typedef struct PvkPipelineLayoutCreateInfo {
    uint32_t                      setLayoutCount;         /**< Number of entries in setLayouts, at most PVK_MAX_DESCRIPTOR_SETS. */
    const PvkDescriptorSetLayout *setLayouts;             /**< The descriptor set layouts, in set index order, or NULL for none. */
    uint32_t                      pushConstantRangeCount; /**< Number of entries in pushConstantRanges. */
    const PvkPushConstantRange   *pushConstantRanges;     /**< The push constant ranges, or NULL for none. */
} PvkPipelineLayoutCreateInfo;

/**
 * @brief Creates a pipeline layout.
 *
 * The layout says which bytes of the 128-byte push constant range each shader
 * stage may read, which on the PS2 is the VU1 memory pvkCmdPushConstants()
 * writes, and which descriptor sets the shaders expect. Each shader of a
 * pipeline that VU1 runs (vertex, compute, task or mesh) must have its push
 * constant block inside the layout's ranges for its stage,
 * pvkCmdPushConstants() may only write bytes the layout gives the stages it
 * names, a fragment shader's sampler2D must be a combined image sampler
 * binding in the set layout at its set index, and each of those shaders'
 * uniform blocks must be a uniform buffer binding, and each storage block of
 * a compute, task or mesh shader a storage buffer binding, for its stage, in
 * the set layout at its set index. The set layouts are copied, so they may be
 * destroyed afterwards.
 *
 * @param device The device.
 * @param info Layout parameters.
 * @param[out] layout The new layout.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreatePipelineLayout(PvkDevice device, const PvkPipelineLayoutCreateInfo *info, PvkPipelineLayout *layout);

/**
 * @brief Destroys a pipeline layout. Pipelines created with it stay valid.
 * @param device The device.
 * @param layout Layout to destroy.
 */
void      pvkDestroyPipelineLayout(PvkDevice device, PvkPipelineLayout layout);

/** @brief How often a vertex buffer binding advances. */
typedef enum PvkVertexInputRate {
    PVK_VERTEX_INPUT_RATE_VERTEX   = 0, /**< One element per vertex. */
    PVK_VERTEX_INPUT_RATE_INSTANCE = 1  /**< One element per instance of the draw: every vertex of an instance reads the same values. */
} PvkVertexInputRate;

/**
 * @brief A vertex buffer binding: one stream of vertices.
 *
 * The VIF expands each binding into VU1 memory with one UNPACK format, so a
 * binding is a tightly packed array in one format: its attributes share the
 * format, feed consecutive shader inputs and lie one after another in the
 * vertex, and the stride is their total size. Attributes of float vec4s may
 * share a binding; an attribute of any other format is a binding of its own
 * (its stride is the format's size: 16-bit RGB normals are 6 bytes, 8-bit RGBA
 * colors 4). So a mesh with mixed formats keeps one array per format, bound
 * with pvkCmdBindVertexBuffers().
 *
 * A binding with PVK_VERTEX_INPUT_RATE_INSTANCE holds one element per
 * instance of a draw instead of per vertex: the draw's instanceCount and
 * firstInstance pick which, and VU1 reads the element once per instance while
 * it runs the vertices again. gl_InstanceIndex is firstInstance plus the
 * instance's number; VU1 keeps it as a float, so a shader reads
 * it only as float(gl_InstanceIndex).
 */
typedef struct PvkVertexInputBinding {
    uint32_t           binding;   /**< Binding number, below PVK_MAX_VERTEX_BINDINGS. */
    uint32_t           stride;    /**< Bytes per element in this binding: the attributes' format size times their count. */
    PvkVertexInputRate inputRate; /**< Per vertex or per instance. */
} PvkVertexInputBinding;

/** @brief One vertex attribute. */
typedef struct PvkVertexInputAttribute {
    uint32_t  location; /**< Shader input location it feeds. */
    uint32_t  binding;  /**< The PvkVertexInputBinding it is read from. */
    PvkFormat format;   /**< A vertex attribute format (PVK_FORMAT_R32G32B32A32_SFLOAT to PVK_FORMAT_R8_SSCALED). */
    uint32_t  offset;   /**< Bytes from the start of the vertex in its binding: the n-th attribute of a binding, in shader input order, is at n times the format's size. */
} PvkVertexInputAttribute;

/** @brief A rectangle in pixels. */
typedef struct PvkRect2D {
    int32_t  x;      /**< Left edge. */
    int32_t  y;      /**< Top edge. */
    uint32_t width;  /**< Width. */
    uint32_t height; /**< Height. */
} PvkRect2D;

/** @brief Maps clip space to framebuffer pixels (y points down). */
typedef struct PvkViewport {
    float x;        /**< Left edge in pixels. */
    float y;        /**< Top edge in pixels. */
    float width;    /**< Width in pixels. */
    float height;   /**< Height in pixels. */
    float minDepth; /**< Depth for clip-space z = 0, usually 0. */
    float maxDepth; /**< Depth for clip-space z = 1, usually 1. */
} PvkViewport;

/**
 * @brief Depth and stencil comparisons.
 *
 * As a depth comparison: the GS only compares with >= and >, so ps2vk stores
 * depth flipped (near is large) and supports the comparisons that map onto
 * that: LESS, LESS_OR_EQUAL, ALWAYS and NEVER. The others are rejected at
 * pipeline creation. As a stencil comparison all eight work, see
 * PvkStencilOpState.
 */
typedef enum PvkCompareOp {
    PVK_COMPARE_OP_NEVER            = 0, /**< Nothing passes. Depth: GS ZTST = 0. */
    PVK_COMPARE_OP_LESS             = 1, /**< Depth: nearer wins, GS ZTST = GREATER on flipped depth. */
    PVK_COMPARE_OP_EQUAL            = 2, /**< Depth: not supported. */
    PVK_COMPARE_OP_LESS_OR_EQUAL    = 3, /**< Depth: nearer or equal wins, GS ZTST = GEQUAL on flipped depth. */
    PVK_COMPARE_OP_GREATER          = 4, /**< Depth: not supported. */
    PVK_COMPARE_OP_NOT_EQUAL        = 5, /**< Depth: not supported. */
    PVK_COMPARE_OP_GREATER_OR_EQUAL = 6, /**< Depth: not supported. */
    PVK_COMPARE_OP_ALWAYS           = 7  /**< Everything passes. Depth: GS ZTST = 1. */
} PvkCompareOp;

/**
 * @brief What a draw does to a pixel's stencil bit.
 *
 * The stencil holds one bit, so the eight ops come to four actions:
 *
 * | Op | Action on the bit |
 * | --- | --- |
 * | KEEP | Keeps it. |
 * | ZERO, DECREMENT_AND_CLAMP | Turns it off. |
 * | REPLACE | Sets it to bit 0 of PvkStencilOpState::reference. |
 * | INCREMENT_AND_CLAMP | Turns it on. |
 * | INVERT, INCREMENT_AND_WRAP, DECREMENT_AND_WRAP | Flips it. |
 */
typedef enum PvkStencilOp {
    PVK_STENCIL_OP_KEEP                = 0, /**< Keeps the bit. */
    PVK_STENCIL_OP_ZERO                = 1, /**< Turns the bit off. */
    PVK_STENCIL_OP_REPLACE             = 2, /**< Sets the bit to bit 0 of the reference. */
    PVK_STENCIL_OP_INCREMENT_AND_CLAMP = 3, /**< Turns the bit on. */
    PVK_STENCIL_OP_DECREMENT_AND_CLAMP = 4, /**< Turns the bit off. */
    PVK_STENCIL_OP_INVERT              = 5, /**< Flips the bit. */
    PVK_STENCIL_OP_INCREMENT_AND_WRAP  = 6, /**< Flips the bit. */
    PVK_STENCIL_OP_DECREMENT_AND_WRAP  = 7  /**< Flips the bit. */
} PvkStencilOp;

/**
 * @brief The stencil test and stencil writes for one face of a triangle.
 *
 * The stencil of a pixel is one bit: the top alpha bit of that pixel in the
 * color attachment (bit 31 of a PVK_FORMAT_CT32 pixel, bit 15 of a
 * PVK_FORMAT_CT16 pixel). A pixel passes when (reference & compareMask)
 * compareOp (stencil & compareMask) holds, with bit 0 of each value.
 *
 * | compareOp | compareMask bit 0 clear | Reference bit 0 clear | Reference bit 0 set |
 * | --- | --- | --- | --- |
 * | NEVER | No pixel | No pixel | No pixel |
 * | LESS | No pixel | Stencil bit on | No pixel |
 * | EQUAL | Every pixel | Stencil bit off | Stencil bit on |
 * | LESS_OR_EQUAL | Every pixel | Every pixel | Stencil bit on |
 * | GREATER | No pixel | No pixel | Stencil bit off |
 * | NOT_EQUAL | No pixel | Stencil bit on | Stencil bit off |
 * | GREATER_OR_EQUAL | Every pixel | Stencil bit off | Every pixel |
 * | ALWAYS | Every pixel | Every pixel | Every pixel |
 *
 * "Stencil bit on" and "stencil bit off" are the GS destination alpha test
 * (TEST.DATE = 1, DATM = 1 or 0); "every pixel" is DATE = 0; with "no pixel"
 * the draw is skipped.
 *
 * The GS writes a pixel only when the pixel passes the stencil test and the
 * depth test, and its FBA register can turn the stencil bit of a written
 * pixel on, never off. So of the three ops:
 *
 * | Op | What the GS can do | GS |
 * | --- | --- | --- |
 * | passOp | Keep the bit, or turn it on | FRAME.FBMSK bit 31 set, or FBA = 1 |
 * | failOp | Keep the bit | The pixel is not written |
 * | depthFailOp | Keep the bit | The pixel is not written |
 *
 * An op counts as keeping the bit when writeMask bit 0 is clear, or when the
 * op leaves the bit at the value the test result implies (ZERO on a pixel
 * that passed EQUAL with reference 0). An op counts as turning the bit on
 * when it flips a bit the test result implies is off. Any other combination
 * is rejected at pipeline creation with PVK_ERROR_FEATURE_NOT_PRESENT. The
 * bit is turned off by a clear: PvkRenderingInfo::stencilAttachment with
 * PVK_ATTACHMENT_LOAD_OP_CLEAR.
 */
typedef struct PvkStencilOpState {
    PvkStencilOp failOp;      /**< For a pixel that fails the stencil test. */
    PvkStencilOp passOp;      /**< For a pixel that passes the stencil test and the depth test. */
    PvkStencilOp depthFailOp; /**< For a pixel that passes the stencil test and fails the depth test. */
    PvkCompareOp compareOp;   /**< The stencil test. */
    uint32_t     compareMask; /**< Bit 0: clear makes both sides of the comparison 0. */
    uint32_t     writeMask;   /**< Bit 0: clear makes every op keep the bit. */
    uint32_t     reference;   /**< Bit 0: the value compared with the stencil bit, and the value REPLACE writes. */
} PvkStencilOpState;

/**
 * @brief Depth and stencil test and write control.
 *
 * All zeros means no depth test, no depth writes and no stencil test, which
 * is what a pipeline without a depth or stencil attachment needs.
 *
 * The GS has one stencil state for both faces. front and back may differ
 * when PvkPipelineRasterizationStateCreateInfo::cullMode discards one face:
 * the state of the face that is drawn is used. Points, lines and sprites use
 * front. With no face culled, front and back must come to the same test and
 * the same action, or pipeline creation fails with
 * PVK_ERROR_FEATURE_NOT_PRESENT.
 */
typedef struct PvkPipelineDepthStencilStateCreateInfo {
    uint32_t          depthTestEnable;   /**< Nonzero to compare against the depth attachment. GS TEST.ZTE/ZTST. */
    uint32_t          depthWriteEnable;  /**< Nonzero to write passing depths; ignored when the test is off. GS ZBUF.ZMSK. */
    PvkCompareOp      depthCompareOp;    /**< Comparison when the test is on. */
    uint32_t          stencilTestEnable; /**< Nonzero to test and write the stencil bit with front and back; needs PvkGraphicsPipelineCreateInfo::stencilAttachmentFormat. Zero: every pixel passes and the bit is kept. */
    PvkStencilOpState front;             /**< Stencil state for front-facing triangles, and for points, lines and sprites. */
    PvkStencilOpState back;              /**< Stencil state for back-facing triangles. */
} PvkPipelineDepthStencilStateCreateInfo;

/** @brief Which triangles a pipeline discards. */
typedef enum PvkCullMode {
    PVK_CULL_MODE_NONE           = 0, /**< Draw every triangle. */
    PVK_CULL_MODE_FRONT_BIT      = 1, /**< Discard front-facing triangles. */
    PVK_CULL_MODE_BACK_BIT       = 2, /**< Discard back-facing triangles. */
    PVK_CULL_MODE_FRONT_AND_BACK = 3  /**< Discard all triangles: the draw is skipped. */
} PvkCullMode;

/** @brief Which winding is front-facing, as the triangle's vertices run on screen. */
typedef enum PvkFrontFace {
    PVK_FRONT_FACE_COUNTER_CLOCKWISE = 0, /**< A triangle whose vertices run counter-clockwise on screen is front-facing. */
    PVK_FRONT_FACE_CLOCKWISE         = 1  /**< A triangle whose vertices run clockwise on screen is front-facing. */
} PvkFrontFace;

/** @brief How a pipeline with a line topology draws its lines. */
typedef enum PvkLineRasterizationMode {
    PVK_LINE_RASTERIZATION_MODE_DEFAULT            = 0, /**< The GS line: one pixel per step along the longer axis. */
    PVK_LINE_RASTERIZATION_MODE_RECTANGULAR        = 1, /**< Not supported: rectangularLines is 0. */
    PVK_LINE_RASTERIZATION_MODE_BRESENHAM          = 2, /**< The GS line; needs bresenhamLines. */
    PVK_LINE_RASTERIZATION_MODE_RECTANGULAR_SMOOTH = 3  /**< Antialiased: each pixel's alpha is scaled by how much of the pixel the line covers. GS PRIM.AA1; needs smoothLines. */
} PvkLineRasterizationMode;

/**
 * @brief Line drawing of a pipeline, chained to PvkPipelineRasterizationStateCreateInfo::pNext.
 *
 * Without the struct a pipeline draws PVK_LINE_RASTERIZATION_MODE_DEFAULT
 * lines. The mode applies to PVK_PRIMITIVE_TOPOLOGY_LINE_LIST and
 * PVK_PRIMITIVE_TOPOLOGY_LINE_STRIP; every other topology ignores the struct.
 * A mode other than DEFAULT needs its feature turned on at pvkCreateDevice()
 * (see PvkPhysicalDeviceLineRasterizationFeatures).
 *
 * RECTANGULAR_SMOOTH lowers the alpha of the pixels along a line's border to
 * the part of the pixel the line covers, so the pipeline has to blend with
 * the fragment's alpha (blendEnable with a SRC_ALPHA factor) for the border
 * to fade into the attachment. Such a pipeline's line draws set GS PRIM.AA1,
 * which draws a line two pixels wide and fades the pixels by their coverage.
 * Two limits of the GS: PRIM.AA1 puts the coverage in place of the fragment's
 * alpha only where that alpha is 1.0, so a line drawn with any other alpha
 * is two pixels wide at that alpha and is not smoothed; and with blendEnable
 * 0 a line is drawn without PRIM.AA1, so the attachment's alpha gets the
 * fragment's alpha, not the coverage.
 *
 * The GS has no line pattern: the three stippled features are 0, so
 * stippledLineEnable must be 0 and the factor and pattern are not read.
 */
typedef struct PvkPipelineRasterizationLineStateCreateInfo {
    PvkStructureType         sType;                 /**< PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO. */
    const void              *pNext;                 /**< NULL or the next struct of the chain. */
    PvkLineRasterizationMode lineRasterizationMode; /**< How lines are drawn. */
    uint32_t                 stippledLineEnable;    /**< 0: no stippled feature is supported. */
    uint32_t                 lineStippleFactor;     /**< Repeat count of each pattern bit; read only with stippledLineEnable, unless PVK_DYNAMIC_STATE_LINE_STIPPLE is dynamic. */
    uint16_t                 lineStipplePattern;    /**< The pattern's 16 bits; read only with stippledLineEnable, unless PVK_DYNAMIC_STATE_LINE_STIPPLE is dynamic. */
} PvkPipelineRasterizationLineStateCreateInfo;

/** @brief PS2 only: how a pipeline with a triangle topology draws the edges of its triangles. */
typedef enum PvkPolygonRasterizationMode {
    PVK_POLYGON_RASTERIZATION_MODE_DEFAULT            = 0, /**< Every pixel of a triangle is drawn whole. */
    PVK_POLYGON_RASTERIZATION_MODE_RECTANGULAR_SMOOTH = 3  /**< Antialiased: the pixels along a triangle's border are blended by how much of the pixel the triangle covers. GS PRIM.AA1. */
} PvkPolygonRasterizationMode;

/**
 * @brief PS2 only: triangle edge drawing of a pipeline, chained to PvkPipelineRasterizationStateCreateInfo::pNext.
 *
 * Vulkan has no state for this. Without the struct a pipeline draws
 * PVK_POLYGON_RASTERIZATION_MODE_DEFAULT triangles. With
 * PVK_POLYGON_RASTERIZATION_MODE_RECTANGULAR_SMOOTH a pipeline with a
 * triangle topology and blendEnable 0 draws with GS PRIM.AA1: the GS works
 * out how much of each pixel along a triangle's border the triangle covers
 * and blends the triangle's color into the attachment by that amount (GS
 * ALPHA (Cs - Cd) * As + Cd, the coverage standing in for As). Inside the
 * triangle the coverage is whole, so the triangle is opaque whatever the
 * fragment's alpha.
 *
 * A border pixel blends with what the attachment holds when the triangle is
 * drawn, so what lies behind an edge has to be drawn before the triangle.
 * A pipeline with blendEnable draws without PRIM.AA1, since the GS takes the
 * coverage only where the fragment's alpha is 1.0 and draws every other
 * border at the fragment's alpha. Points, lines and sprites ignore the
 * struct.
 */
typedef struct PvkPipelineRasterizationPolygonStateCreateInfo {
    PvkStructureType sType;               /**< PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_POLYGON_STATE_CREATE_INFO. */
    const void      *pNext;               /**< NULL or the next struct of the chain. */
    PvkPolygonRasterizationMode polygonRasterizationMode; /**< How triangle edges are drawn. */
} PvkPipelineRasterizationPolygonStateCreateInfo;

/**
 * @brief Depth clipping of a pipeline, chained to PvkPipelineRasterizationStateCreateInfo::pNext.
 *
 * Without the struct, or with depthClipEnable 0, VU1 sends every triangle to
 * the GS. A vertex behind the camera has a negative w, the divide by w
 * mirrors the vertex to the opposite side of the screen, and the GS fills
 * the triangle between the mirrored vertex and the others across the
 * picture.
 *
 * With depthClipEnable nonzero VU1 tests gl_Position of each vertex before
 * the divide, and sets the ADC bit of the XYZ2 that completes a triangle
 * with a vertex outside, so the GS draws nothing of that triangle. A vertex
 * is outside when z is below 0 or above w, or when the vertex's window
 * position is beyond the GS's coordinates, which reach from 1024 pixels
 * before the attachment's left and top edge to 3071 pixels behind.
 *
 * depthClipEnable needs its feature turned on at pvkCreateDevice() (see
 * PvkPhysicalDeviceDepthClipEnableFeatures). Only triangle topologies are
 * tested; points, lines and sprites ignore the struct. A strip's and a fan's
 * shared vertices are followed per batch, and culling applies to the
 * triangles that are left. pvkCreateGraphicsPipelines() fails with
 * PVK_ERROR_FEATURE_NOT_PRESENT for a mesh pipeline with depthClipEnable.
 */
typedef struct PvkPipelineRasterizationDepthClipStateCreateInfo {
    PvkStructureType sType;           /**< PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO. */
    const void      *pNext;           /**< NULL or the next struct of the chain. */
    uint32_t         depthClipEnable; /**< Nonzero to drop a triangle with a vertex outside. */
} PvkPipelineRasterizationDepthClipStateCreateInfo;

/**
 * @brief Culling and line drawing.
 *
 * sType set and the rest zero means no culling, counter-clockwise front faces
 * and default lines. Only triangle
 * topologies cull; points, lines and sprites ignore it. The GS cannot cull, so
 * the vertex shader's epilogue computes each triangle's signed area in screen
 * space when its last vertex is transformed and, for a culled one, sets the
 * ADC bit of that vertex's XYZ2 so the GS does not draw it. A strip's
 * alternating winding and a fan's shared hub are followed per batch.
 */
typedef struct PvkPipelineRasterizationStateCreateInfo {
    PvkStructureType sType; /**< PVK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO. */
    const void  *pNext;     /**< NULL, or a chain of PvkPipelineRasterizationLineStateCreateInfo, PvkPipelineRasterizationPolygonStateCreateInfo and PvkPipelineRasterizationDepthClipStateCreateInfo. */
    PvkCullMode  cullMode;  /**< Triangles to discard. */
    PvkFrontFace frontFace; /**< Winding of a front-facing triangle. */
} PvkPipelineRasterizationStateCreateInfo;

/**
 * @brief Blend factors.
 *
 * The GS blends as (A - B) * C + D, where A, B and D are the source color,
 * the destination color or zero and C is the source alpha, the destination
 * alpha or a fixed value. So a factor must be an alpha, one minus an alpha,
 * zero or one, both factors must use the same alpha, and color factors
 * (SRC_COLOR, DST_COLOR, ...) are rejected at pipeline creation.
 */
typedef enum PvkBlendFactor {
    PVK_BLEND_FACTOR_ZERO                     = 0,  /**< 0. */
    PVK_BLEND_FACTOR_ONE                      = 1,  /**< 1. */
    PVK_BLEND_FACTOR_SRC_COLOR                = 2,  /**< Not supported. */
    PVK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR      = 3,  /**< Not supported. */
    PVK_BLEND_FACTOR_DST_COLOR                = 4,  /**< Not supported. */
    PVK_BLEND_FACTOR_ONE_MINUS_DST_COLOR      = 5,  /**< Not supported. */
    PVK_BLEND_FACTOR_SRC_ALPHA                = 6,  /**< The fragment's alpha. GS ALPHA.C = As. */
    PVK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA      = 7,  /**< 1 - the fragment's alpha. */
    PVK_BLEND_FACTOR_DST_ALPHA                = 8,  /**< The framebuffer's alpha. GS ALPHA.C = Ad. */
    PVK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA      = 9,  /**< 1 - the framebuffer's alpha. */
    PVK_BLEND_FACTOR_CONSTANT_COLOR           = 10, /**< Not supported. */
    PVK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR = 11, /**< Not supported. */
    PVK_BLEND_FACTOR_CONSTANT_ALPHA           = 12, /**< blendConstants[3]. GS ALPHA.C = FIX. */
    PVK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA = 13  /**< 1 - blendConstants[3]. */
} PvkBlendFactor;

/** @brief Blend operations. */
typedef enum PvkBlendOp {
    PVK_BLEND_OP_ADD              = 0, /**< src * srcFactor + dst * dstFactor. */
    PVK_BLEND_OP_SUBTRACT         = 1, /**< src * srcFactor - dst * dstFactor. */
    PVK_BLEND_OP_REVERSE_SUBTRACT = 2, /**< dst * dstFactor - src * srcFactor. */
    PVK_BLEND_OP_MIN              = 3, /**< Not supported. */
    PVK_BLEND_OP_MAX              = 4  /**< Not supported. */
} PvkBlendOp;

/** @brief Color channels of the color attachment. */
typedef enum PvkColorComponentFlagBits {
    PVK_COLOR_COMPONENT_R_BIT = 0x00000001, /**< Red. */
    PVK_COLOR_COMPONENT_G_BIT = 0x00000002, /**< Green. */
    PVK_COLOR_COMPONENT_B_BIT = 0x00000004, /**< Blue. */
    PVK_COLOR_COMPONENT_A_BIT = 0x00000008  /**< Alpha. */
} PvkColorComponentFlagBits;
/** @brief Bitmask of PvkColorComponentFlagBits. */
typedef uint32_t PvkColorComponentFlags;

/**
 * @brief Blending and channel writes of the color attachment.
 *
 * The equation src * srcColorBlendFactor (op) dst * dstColorBlendFactor is
 * rewritten into the GS's (A - B) * C + D at pipeline creation; combinations
 * that do not fit are rejected with PVK_ERROR_FEATURE_NOT_PRESENT. The usual
 * ones do: alpha blending (SRC_ALPHA, ONE_MINUS_SRC_ALPHA, ADD), additive
 * (SRC_ALPHA or ONE, ONE, ADD) and subtractive (SRC_ALPHA, ONE,
 * REVERSE_SUBTRACT). The GS has no alpha blending: the attachment's alpha is
 * always the fragment's alpha.
 *
 * colorWriteMask names the channels a draw writes; the others keep the
 * attachment's values, and 0 writes no color at all (depth is still written).
 * A clear by pvkCmdBeginRendering() ignores the mask. The GS FRAME register
 * holds the mask (FBMSK, a set bit protects that bit of every pixel) next to
 * the attachment's address, which a secondary command buffer recorded with
 * PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT does not know. So
 * pvkCmdBeginRendering() keeps a GIF packet holding FRAME_1 and FRAME_2 in
 * VU1 memory, the first draw with another mask overwrites only the packet's
 * FBMSK word (a masked VIF UNPACK) and runs a VU1 routine that sends the
 * packet to the GS (XGKICK). Such a secondary puts the masks back to all
 * channels at its end.
 */
typedef struct PvkPipelineColorBlendAttachmentState {
    uint32_t       blendEnable;         /**< Nonzero to blend. GS PRIM.ABE. */
    PvkBlendFactor srcColorBlendFactor; /**< Factor on the fragment's color. */
    PvkBlendFactor dstColorBlendFactor; /**< Factor on the framebuffer's color. */
    PvkBlendOp     colorBlendOp;        /**< How the two products combine. */
    PvkColorComponentFlags colorWriteMask; /**< Channels the draws write; 0 writes none. GS FRAME.FBMSK. */
} PvkPipelineColorBlendAttachmentState;

/** @brief Blend state of a pipeline. */
typedef struct PvkPipelineColorBlendStateCreateInfo {
    PvkPipelineColorBlendAttachmentState attachment;        /**< Blending and write mask of the single color attachment. */
    float                                blendConstants[4]; /**< Only [3] is used, by the CONSTANT_ALPHA factors, as GS ALPHA.FIX (0..1, 1 = 128). Ignored when PVK_DYNAMIC_STATE_BLEND_CONSTANTS is dynamic. */
} PvkPipelineColorBlendStateCreateInfo;

/**
 * @brief Pipeline state that is set while recording instead of at creation.
 *
 * The three the GS can change between draws, and the line stipple. A pipeline
 * that lists one ignores the value in its create info; the matching
 * pvkCmdSet*() must have been called in the command buffer before a draw with
 * it. The line stipple is read only by a pipeline with stippledLineEnable,
 * which no pipeline has, so a draw does not need pvkCmdSetLineStipple().
 */
typedef enum PvkDynamicState {
    PVK_DYNAMIC_STATE_VIEWPORT        = 0, /**< PvkGraphicsPipelineCreateInfo::viewport is set by pvkCmdSetViewport(). */
    PVK_DYNAMIC_STATE_SCISSOR         = 1, /**< PvkGraphicsPipelineCreateInfo::scissor is set by pvkCmdSetScissor(). */
    PVK_DYNAMIC_STATE_BLEND_CONSTANTS = 4, /**< PvkPipelineColorBlendStateCreateInfo::blendConstants is set by pvkCmdSetBlendConstants(). */
    PVK_DYNAMIC_STATE_LINE_STIPPLE    = 1000259000 /**< PvkPipelineRasterizationLineStateCreateInfo::lineStippleFactor and lineStipplePattern are set by pvkCmdSetLineStipple(). */
} PvkDynamicState;

/** @brief Which state a pipeline leaves dynamic. All zeros means none. */
typedef struct PvkPipelineDynamicStateCreateInfo {
    uint32_t               dynamicStateCount; /**< Number of entries in dynamicStates. */
    const PvkDynamicState *dynamicStates;     /**< The states set while recording. */
} PvkPipelineDynamicStateCreateInfo;

/** @brief Where one specialization constant's value lies in PvkSpecializationInfo::data. */
typedef struct PvkSpecializationMapEntry {
    uint32_t constantID; /**< The constant_id of the specialization constant it sets. */
    uint32_t offset;     /**< Byte offset of the value in PvkSpecializationInfo::data. */
    size_t   size;       /**< Bytes of the value: 4, the size of every specialization constant type (see PvkSpecConstantType). */
} PvkSpecializationMapEntry;

/**
 * @brief Values for a shader's specialization constants, applied when the pipeline is created.
 *
 * Each map entry names a constant_id and where its value lies in data. A
 * constant the entries do not name keeps the default from the GLSL; an entry
 * naming a constant_id the shader does not have is ignored. Every entry must
 * lie within data, and an entry that names one of the shader's constants must
 * be 4 bytes. The value is read as the constant's GLSL type: float, int, uint,
 * or bool as 32 bits where 0 is false.
 */
typedef struct PvkSpecializationInfo {
    uint32_t                         mapEntryCount; /**< Number of entries in mapEntries. */
    const PvkSpecializationMapEntry *mapEntries;    /**< The entries, or NULL for none. */
    size_t                           dataSize;      /**< Bytes in data. */
    const void                      *data;          /**< The values the entries point into. */
} PvkSpecializationInfo;

/**
 * @brief One shader stage of a pipeline.
 */
typedef struct PvkPipelineShaderStageCreateInfo {
    PvkShaderStage               stage;              /**< PVK_SHADER_STAGE_VERTEX, PVK_SHADER_STAGE_FRAGMENT, PVK_SHADER_STAGE_TASK_BIT_EXT or PVK_SHADER_STAGE_MESH_BIT_EXT in a graphics pipeline, PVK_SHADER_STAGE_COMPUTE_BIT in a compute pipeline; the module's stage. */
    PvkShaderModule              module;             /**< The shader for that stage. */
    const char                  *name;               /**< Entry point to run: the module's PvkShaderCode::entryPoint. */
    const PvkSpecializationInfo *specializationInfo; /**< Values for the shader's specialization constants, or NULL to keep every default. A fragment shader has none. */
} PvkPipelineShaderStageCreateInfo;

/**
 * @brief Parameters for pvkCreatePipelineCache().
 *
 * A pipeline's VU1 program is its vertex shader's code with the vertex input
 * formats and specialization constants patched in; a mesh pipeline's is its
 * task shader's code followed by its mesh shader's, with their specialization
 * constants patched in. Pipelines created through one cache whose patched
 * programs come out identical share one copy of the program, and
 * pvkCmdBindPipeline() skips the upload to VU1 program memory when the
 * program the command buffer last uploaded is that same copy. A program stays
 * in EE RAM for as long as the cache or a pipeline refers to it, so a cache
 * may be destroyed before the pipelines made with it. There is no program
 * data to carry between runs (every program is patched from a shader module's
 * code), so initialData is accepted and ignored, as Vulkan allows for cache
 * data an implementation does not recognize.
 */
typedef struct PvkPipelineCacheCreateInfo {
    uint32_t    flags;           /**< 0. */
    size_t      initialDataSize; /**< Bytes in initialData, or 0. */
    const void *initialData;     /**< Ignored. */
} PvkPipelineCacheCreateInfo;

/** @brief Parameters for pvkCreateGraphicsPipeline(). */
/**
 * @brief The patches of a tessellation pipeline.
 *
 * Read only by a pipeline with tessellation stages, whose topology is
 * PVK_PRIMITIVE_TOPOLOGY_PATCH_LIST.
 */
typedef struct PvkPipelineTessellationStateCreateInfo {
    PvkStructureType sType;              /**< PVK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO. */
    const void      *pNext;              /**< NULL. */
    uint32_t         flags;              /**< 0. */
    uint32_t         patchControlPoints; /**< Vertices of a draw that make one patch: 1 to PvkPhysicalDeviceLimits::maxTessellationPatchSize. */
} PvkPipelineTessellationStateCreateInfo;

typedef struct PvkGraphicsPipelineCreateInfo {
    uint32_t                       stageCount;     /**< Number of entries in stages: 2, 3 for a mesh pipeline with a task stage, 4 for a tessellation pipeline. */
    const PvkPipelineShaderStageCreateInfo *stages; /**< One PVK_SHADER_STAGE_FRAGMENT stage and either one PVK_SHADER_STAGE_VERTEX stage or, for a mesh pipeline, one PVK_SHADER_STAGE_MESH_BIT_EXT stage with or without a PVK_SHADER_STAGE_TASK_BIT_EXT stage, in any order. A tessellation pipeline adds one PVK_SHADER_STAGE_TESSELLATION_CONTROL_BIT and one PVK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT stage to the vertex stage. */
    PvkPipelineLayout              layout;         /**< Layout whose push constant ranges cover the block of the vertex shader, or of the task and the mesh shader, for that shader's stage. */
    uint32_t                       bindingCount;   /**< Number of entries in bindings. A mesh pipeline reads neither bindings nor attributes. */
    const PvkVertexInputBinding   *bindings;       /**< The vertex buffer bindings the attributes come from. */
    uint32_t                       attributeCount; /**< Number of entries in attributes. */
    const PvkVertexInputAttribute *attributes;     /**< One per vertex shader input. */
    PvkPrimitiveTopology           topology;       /**< How the vertices of a draw are grouped into primitives. Not read by a mesh pipeline: the mesh shader's output layout (points, lines or triangles) names the primitive. */
    PvkPipelineTessellationStateCreateInfo tessellation; /**< The patch size, read by a pipeline with tessellation stages. */
    PvkViewport                    viewport;       /**< Viewport, unless PVK_DYNAMIC_STATE_VIEWPORT is dynamic. */
    PvkRect2D                      scissor;        /**< Pixels the draws may write, clipped to the attachment, unless PVK_DYNAMIC_STATE_SCISSOR is dynamic; a zero width or height means the whole attachment level, which a secondary command buffer recorded with PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT does not know, so its draws need a real rectangle. GS SCISSOR. */
    PvkFormat                      depthAttachmentFormat; /**< Format of the depth attachment the pipeline draws with, or PVK_FORMAT_UNDEFINED for none. Sets the depth range the viewport maps to. */
    PvkPipelineRasterizationStateCreateInfo rasterization; /**< Back-face culling and, through its pNext, line drawing. */
    PvkFormat                      stencilAttachmentFormat; /**< Format of the stencil attachment the pipeline draws with: the color attachment's PVK_FORMAT_CT32 or PVK_FORMAT_CT16, or PVK_FORMAT_UNDEFINED for none. With a stencil attachment every draw keeps the color pixel's top alpha bit for the stencil, see PvkRenderingInfo. */
    PvkPipelineDepthStencilStateCreateInfo depthStencil; /**< Depth and stencil test and write control. */
    PvkPipelineColorBlendStateCreateInfo   colorBlend;   /**< Blending with the color attachment and the channels written. */
    PvkPipelineDynamicStateCreateInfo      dynamicState; /**< State set while recording instead of here. */
} PvkGraphicsPipelineCreateInfo;

/**
 * @brief Creates a shader module from the bytes of a .pvs file compiled by tools/shaderc.
 *
 * Checks the bytes against the .pvs layout (PvkPvsHeader) and copies the
 * shader out of them. A pipeline created from the module keeps what it needs
 * of the shader, so the module may be destroyed once its pipelines exist.
 *
 * @param device The device.
 * @param info Shader module parameters.
 * @param[out] module The new shader module.
 * @return PVK_SUCCESS; PVK_ERROR_VALIDATION_FAILED for a wrong sType or nonzero flags;
 *         PVK_ERROR_INVALID_SHADER for bytes that are no .pvs file of this version, are
 *         cut short, or hold a vertex or compute shader without microcode; or
 *         PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateShaderModule(PvkDevice device, const PvkShaderModuleCreateInfo *info, PvkShaderModule *module);

/**
 * @brief Destroys a shader module.
 * @param device The device.
 * @param module Shader module to destroy.
 */
void      pvkDestroyShaderModule(PvkDevice device, PvkShaderModule module);

/**
 * @brief Creates a graphics pipeline.
 *
 * Checks that stages hold one vertex and one fragment shader, that they
 * match each other, the vertex layout and the pipeline layout, and precomputes the viewport transform, GS primitive
 * settings, culling, depth test and blend equation. A depth test needs a
 * depthAttachmentFormat, the comparison must be one the GS can do (see
 * PvkCompareOp) and the blend factors must fit the GS equation (see
 * PvkPipelineColorBlendAttachmentState), and colorWriteMask may hold only
 * PvkColorComponentFlagBits. rasterization needs its sType, and a line
 * rasterization mode or a depthClipEnable chained to it needs its feature
 * turned on at pvkCreateDevice() (see
 * PvkPipelineRasterizationLineStateCreateInfo and
 * PvkPipelineRasterizationDepthClipStateCreateInfo). A vertex shader of more than 2044 VU1
 * instructions is rejected with PVK_ERROR_INVALID_SHADER: the last 4 of
 * VU1's 2048 hold the frame routine. The states listed in dynamicState
 * are read from the command buffer instead (see PvkDynamicState). Every
 * vertex shader input needs an attribute in a declared binding (see
 * PvkVertexInputBinding); the pipeline
 * keeps its own copy of the VU1 code with the integer-to-float conversion
 * each input's format needs patched in, so float inputs cost nothing, and
 * each input's load pointed at its binding's per-vertex or per-instance
 * stream. The vertex stage's specialization constants are written into that
 * copy too (see PvkSpecializationInfo). When cache is not NULL and already
 * holds a program identical to that copy, the pipeline shares the cached one
 * (see PvkPipelineCacheCreateInfo).
 *
 * A mesh pipeline holds a PVK_SHADER_STAGE_MESH_BIT_EXT stage in place of the
 * vertex stage and may hold a PVK_SHADER_STAGE_TASK_BIT_EXT stage; each needs
 * its feature turned on at pvkCreateDevice() (see
 * PvkPhysicalDeviceMeshShaderFeaturesEXT). Its program is the task shader's
 * code followed by the mesh shader's, together at most 2044 VU1 instructions,
 * and pvkCmdDrawMeshTasksEXT() draws with it. The two shaders' uniform blocks
 * share PVK_MAX_UNIFORM_BYTES, a mesh shader that reads a task payload needs a
 * task stage whose payload has that size, and the payload, the two shaders'
 * shared variables and the mesh shader's outputs together take at most
 * PVK_MAX_MESH_OUTPUT_BYTES. Culling applies to a mesh shader's triangles as
 * to a triangle list.
 *
 * A tessellation pipeline holds a vertex, a tessellation control and a
 * tessellation evaluation stage, needs the tessellationShader feature turned
 * on at pvkCreateDevice(), and has the topology
 * PVK_PRIMITIVE_TOPOLOGY_PATCH_LIST with tessellation.patchControlPoints
 * vertices to a patch. Its program is the three shaders' code one behind
 * the other, together at most 2044 VU1 instructions. VU1 runs the vertex
 * shader for a patch's control points and then the control shader; the EE
 * reads the levels the control shader wrote and cuts the patch as the
 * evaluation shader's layout says; VU1 runs the evaluation shader for
 * every vertex of the pieces, and the GS draws them as triangles, lines
 * or points. Culling, blending and the depth test apply to those pieces. A
 * fractional spacing puts its two shorter segments at the ends of an edge.
 *
 * @param device The device.
 * @param cache Cache the pipeline's program is looked up in and added to, or NULL.
 * @param info Pipeline parameters.
 * @param[out] pipeline The new pipeline.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED, PVK_ERROR_FORMAT_NOT_SUPPORTED,
 *         PVK_ERROR_FEATURE_NOT_PRESENT, PVK_ERROR_INVALID_SHADER or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateGraphicsPipeline(PvkDevice device, PvkPipelineCache cache, const PvkGraphicsPipelineCreateInfo *info,
                                    PvkPipeline *pipeline);

/** @brief Parameters for one pipeline of pvkCreateComputePipelines(). */
typedef struct PvkComputePipelineCreateInfo {
    PvkStructureType                 sType;              /**< PVK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO. */
    const void                      *pNext;              /**< NULL. */
    uint32_t                         flags;              /**< 0. */
    PvkPipelineShaderStageCreateInfo stage;              /**< The PVK_SHADER_STAGE_COMPUTE_BIT stage. */
    PvkPipelineLayout                layout;             /**< Layout whose compute push constant ranges cover the shader's block and whose set layouts hold its uniform and storage blocks. */
    PvkPipeline                      basePipelineHandle; /**< Ignored: flags has no derivative bit, so no pipeline is derived from another. */
    int32_t                          basePipelineIndex;  /**< Ignored, as basePipelineHandle. */
} PvkComputePipelineCreateInfo;

/**
 * @brief Creates compute pipelines.
 *
 * Creates one pipeline for each of the createInfoCount entries of
 * pCreateInfos into the same entry of pPipelines. Every entry is tried; an
 * entry that fails gets NULL and the call returns the first entry's failure.
 *
 * For each entry, checks the sType and flags, and that the stage holds a
 * compute shader that matches the pipeline layout: its push constant block
 * inside the layout's compute ranges, each uniform block a
 * PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER binding and each storage block a
 * PVK_DESCRIPTOR_TYPE_STORAGE_BUFFER binding for the compute stage in the set
 * layout at its set index. The pipeline keeps its own copy of the shader's
 * VU1 code with the stage's specialization constants written in (see
 * PvkSpecializationInfo) and the run-time index clamps NOP'd unless the
 * device has robustBufferAccess. A compute shader of more than 2044 VU1
 * instructions is rejected with PVK_ERROR_INVALID_SHADER. When pipelineCache
 * is not NULL and already holds a program identical to that copy, the
 * pipeline shares the cached one (see PvkPipelineCacheCreateInfo). The
 * pipeline is bound at PVK_PIPELINE_BIND_POINT_COMPUTE and destroyed with
 * pvkDestroyPipeline().
 *
 * @param device The device.
 * @param pipelineCache Cache the pipelines' programs are looked up in and added to, or NULL.
 * @param createInfoCount Number of pipelines to create.
 * @param pCreateInfos Parameters of each pipeline.
 * @param pAllocator Callbacks the pipelines' memory is allocated with, or NULL (see PvkAllocationCallbacks).
 * @param[out] pPipelines The new pipelines, createInfoCount of them.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED, PVK_ERROR_INVALID_SHADER or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateComputePipelines(PvkDevice device, PvkPipelineCache pipelineCache, uint32_t createInfoCount,
                                    const PvkComputePipelineCreateInfo *pCreateInfos,
                                    const PvkAllocationCallbacks *pAllocator, PvkPipeline *pPipelines);

/**
 * @brief Creates a pipeline cache.
 * @param device The device.
 * @param info Cache parameters. May be NULL.
 * @param[out] cache The new cache, empty.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreatePipelineCache(PvkDevice device, const PvkPipelineCacheCreateInfo *info, PvkPipelineCache *cache);

/**
 * @brief Destroys a pipeline cache. Pipelines created through it stay valid.
 * @param device The device.
 * @param cache Cache to destroy.
 */
void      pvkDestroyPipelineCache(PvkDevice device, PvkPipelineCache cache);

/**
 * @brief Destroys a pipeline.
 * @param device The device.
 * @param pipeline Pipeline to destroy.
 * @param pAllocator The callbacks the pipeline was created with, or NULL if it was created without.
 */
void      pvkDestroyPipeline(PvkDevice device, PvkPipeline pipeline, const PvkAllocationCallbacks *pAllocator);

/** @} */

/* ======================================================================== */
/**
 * @defgroup descriptors Descriptor sets
 * @brief Bundles of resources a pipeline's shaders read or write, bound in one call.
 *
 * A descriptor set layout names the bindings a set has; a pipeline layout
 * lists the set layouts a pipeline expects; sets are allocated from a pool,
 * filled with pvkUpdateDescriptorSets() and bound with
 * pvkCmdBindDescriptorSets(). A binding holds a combined image sampler, the
 * texture a fragment shader's sampler2D reads, a uniform buffer, the memory
 * behind a uniform block of a vertex, compute, task or mesh shader, or a
 * storage buffer, the memory behind a storage block of a compute, task or
 * mesh shader. On the PS2 the bound set's image is written into GS TEX0 with
 * the draw state, when the command is recorded; its uniform buffers are sent
 * to VU1 memory ahead of the first draw after a bind and ahead of every
 * dispatch, by DMA straight from the buffer when the command buffer is
 * submitted; its storage buffers go to VU1 memory ahead of every dispatch and
 * every mesh draw the same way and come back after it (see pvkCmdDispatch()
 * and pvkCmdDrawMeshTasksEXT()).
 * @{
 */

/** @brief A pool that descriptor sets are allocated from. */
typedef struct PvkDescriptorPool_T      *PvkDescriptorPool;
/** @brief A set of resources, filled in with pvkUpdateDescriptorSets(). */
typedef struct PvkDescriptorSet_T       *PvkDescriptorSet;

/** @brief What a descriptor binding holds. */
typedef enum PvkDescriptorType {
    PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER = 1, /**< An image view (and its color table) a sampler2D reads: GS TEX0. */
    PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER         = 6, /**< Part of a PvkBuffer a uniform block of a vertex, compute, task or mesh shader reads: VIF UNPACK into VU1 memory. */
    PVK_DESCRIPTOR_TYPE_STORAGE_BUFFER         = 7  /**< Part of a PvkBuffer a storage block of a compute, task or mesh shader reads and writes: VIF UNPACK into VU1 memory, and an EE copy out of it after the dispatch or the mesh draw. */
} PvkDescriptorType;

/** @brief Most bindings in one descriptor set layout. */
#define PVK_MAX_DESCRIPTOR_BINDINGS 8

/** @brief One binding of a descriptor set layout. */
typedef struct PvkDescriptorSetLayoutBinding {
    uint32_t          binding;         /**< The binding number the shader's layout(binding = n) names. */
    PvkDescriptorType descriptorType;  /**< What it holds. */
    uint32_t          descriptorCount; /**< Must be 1: binding arrays are not supported. */
    uint32_t          stageFlags;      /**< PvkShaderStage values ORed together; a combined image sampler needs PVK_SHADER_STAGE_FRAGMENT, a uniform buffer PVK_SHADER_STAGE_VERTEX, PVK_SHADER_STAGE_COMPUTE_BIT, PVK_SHADER_STAGE_TASK_BIT_EXT or PVK_SHADER_STAGE_MESH_BIT_EXT (the stage of the shader that reads it), a storage buffer one of the last three. */
} PvkDescriptorSetLayoutBinding;

/** @brief Parameters for pvkCreateDescriptorSetLayout(). */
typedef struct PvkDescriptorSetLayoutCreateInfo {
    uint32_t                             bindingCount; /**< Number of entries in bindings, at most PVK_MAX_DESCRIPTOR_BINDINGS. */
    const PvkDescriptorSetLayoutBinding *bindings;     /**< The bindings, each with a distinct binding number; any order. */
} PvkDescriptorSetLayoutCreateInfo;

/**
 * @brief Creates a descriptor set layout.
 *
 * Two layouts with the same bindings are interchangeable: a set allocated
 * with one may be used with a pipeline layout created from the other.
 *
 * @param device The device.
 * @param info Layout parameters.
 * @param[out] layout The new layout.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED, PVK_ERROR_FEATURE_NOT_PRESENT
 *         or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateDescriptorSetLayout(PvkDevice device, const PvkDescriptorSetLayoutCreateInfo *info,
                                       PvkDescriptorSetLayout *layout);

/**
 * @brief Destroys a descriptor set layout. Pipeline layouts and sets made with it stay valid.
 * @param device The device.
 * @param layout Layout to destroy.
 */
void      pvkDestroyDescriptorSetLayout(PvkDevice device, PvkDescriptorSetLayout layout);

/** @brief How many descriptors of one type a pool holds. */
typedef struct PvkDescriptorPoolSize {
    PvkDescriptorType type;            /**< The descriptor type. */
    uint32_t          descriptorCount; /**< Descriptors of that type the pool can hand out in total. */
} PvkDescriptorPoolSize;

/** @brief Parameters for pvkCreateDescriptorPool(). */
typedef struct PvkDescriptorPoolCreateInfo {
    uint32_t                     maxSets;       /**< Most sets allocated from the pool at once. */
    uint32_t                     poolSizeCount; /**< Number of entries in poolSizes. */
    const PvkDescriptorPoolSize *poolSizes;     /**< Descriptors available per type. */
} PvkDescriptorPoolCreateInfo;

/**
 * @brief Creates a descriptor pool. Its sets' memory is allocated here, once.
 * @param device The device.
 * @param info Pool parameters.
 * @param[out] pool The new pool.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateDescriptorPool(PvkDevice device, const PvkDescriptorPoolCreateInfo *info, PvkDescriptorPool *pool);

/**
 * @brief Destroys a pool and every set allocated from it.
 * @param device The device.
 * @param pool Pool to destroy.
 */
void      pvkDestroyDescriptorPool(PvkDevice device, PvkDescriptorPool pool);

/**
 * @brief Returns all of a pool's sets to it. The set handles become invalid.
 * @param device The device.
 * @param pool The pool.
 * @return PVK_SUCCESS.
 */
PvkResult pvkResetDescriptorPool(PvkDevice device, PvkDescriptorPool pool);

/** @brief Parameters for pvkAllocateDescriptorSets(). */
typedef struct PvkDescriptorSetAllocateInfo {
    PvkDescriptorPool             descriptorPool;     /**< Pool to allocate from. */
    uint32_t                      descriptorSetCount; /**< Number of sets, one per entry in setLayouts. */
    const PvkDescriptorSetLayout *setLayouts;         /**< The layout of each set. */
} PvkDescriptorSetAllocateInfo;

/**
 * @brief Allocates descriptor sets from a pool.
 *
 * Fails, allocating none, when the pool has too few sets or descriptors left.
 * Sets are freed only by resetting or destroying the pool. A new set's
 * bindings are empty until pvkUpdateDescriptorSets() fills them.
 *
 * @param device The device.
 * @param info The pool and the layouts.
 * @param[out] sets One handle per layout.
 * @return PVK_SUCCESS or PVK_ERROR_OUT_OF_HOST_MEMORY (the pool is exhausted).
 */
PvkResult pvkAllocateDescriptorSets(PvkDevice device, const PvkDescriptorSetAllocateInfo *info, PvkDescriptorSet *sets);

/** @brief The image and sampler a combined image sampler binding reads. */
typedef struct PvkDescriptorImageInfo {
    PvkSampler   sampler;    /**< How the image is read (see @ref samplers). */
    PvkImageView imageView;  /**< A view of an image with PVK_IMAGE_USAGE_SAMPLED_BIT: a texture, a render target or a swapchain image. Its base level is what texture coordinates 0 to 1 cover. */
    PvkImage     colorTable; /**< For a PVK_FORMAT_T8 or PVK_FORMAT_T4 image, the color table its indices read (256 entries, or 16 for T4); NULL for other formats. */
} PvkDescriptorImageInfo;

/** @brief The part of a buffer a uniform buffer or storage buffer binding uses. */
typedef struct PvkDescriptorBufferInfo {
    PvkBuffer buffer; /**< The buffer. */
    size_t    offset; /**< Byte offset of the block's first byte; a multiple of 16. */
    size_t    range;  /**< Bytes from offset the block may use, or PVK_WHOLE_SIZE; at least the shader's block size, and for a storage buffer at most PVK_MAX_STORAGE_BYTES. A storage block's runtime array has as many elements as fit in the range. */
} PvkDescriptorBufferInfo;

/** @brief One binding to fill in with pvkUpdateDescriptorSets(). */
typedef struct PvkWriteDescriptorSet {
    PvkDescriptorSet               dstSet;         /**< The set to write. */
    uint32_t                       dstBinding;     /**< The binding number within it. */
    PvkDescriptorType              descriptorType; /**< Must match the binding's type in the set's layout. */
    const PvkDescriptorImageInfo  *imageInfo;      /**< The image, for a combined image sampler. */
    const PvkDescriptorBufferInfo *bufferInfo;     /**< The buffer range, for a uniform buffer or a storage buffer. */
} PvkWriteDescriptorSet;

/**
 * @brief Writes resources into descriptor set bindings.
 *
 * A set may be rewritten at any time; draws recorded before the write keep
 * what was bound when they were recorded, since the command buffer reads the
 * set at pvkCmdDraw() time. A uniform buffer's contents, though, are read by
 * DMA when the command buffer is submitted, so the values in the buffer at
 * submit time are what the draws see. The data is laid out as
 * in the shader's block (std140): a mat4 is four 16-byte columns, a vec3 and
 * a float array element each take a 16-byte slot. A storage buffer's range
 * is read the same way, by DMA when the submitted command buffer reaches the
 * dispatch, and laid out as in the shader's block (std430, see
 * PvkShaderStorageBlock).
 *
 * @param device The device.
 * @param writeCount Number of entries in writes.
 * @param writes The bindings to fill and what to put in them.
 */
void      pvkUpdateDescriptorSets(PvkDevice device, uint32_t writeCount, const PvkWriteDescriptorSet *writes);

/** @} */

/* ======================================================================== */
/**
 * @defgroup commands Command buffers
 * @brief Recording drawing and compute commands into a list the hardware runs later.
 * @{
 */

/** @brief A recorded list of commands: a DMA chain in main RAM, for VIF1 (graphics family) or the GIF channel (transfer family). */
typedef struct PvkCommandBuffer_T *PvkCommandBuffer;

/**
 * @brief What pvkCmdBeginRendering() does with the pixels an attachment already holds.
 *
 * A rendering pass is every draw between pvkCmdBeginRendering() and
 * pvkCmdEndRendering(). An attachment is an image the pass draws into: the
 * color image or the depth image. The application picks one load op per
 * attachment.
 *
 * | Value     | What ps2vk sends to the GS                   | Pixels in the image when the first draw runs                       |
 * | --------- | -------------------------------------------- | ------------------------------------------------------------------ |
 * | LOAD      | Nothing                                      | The pixels the image held before the pass                          |
 * | CLEAR     | Sprites that fill renderArea with clearValue | clearValue inside renderArea, the old pixels outside renderArea    |
 * | DONT_CARE | Nothing                                      | Not specified: the application promises to draw over every pixel   |
 * | NONE      | Nothing                                      | Not specified: the application promises the pass draws no pixel    |
 *
 * The GS writes each pixel into VRAM when the pixel is drawn, so keeping the
 * old pixels costs nothing and only CLEAR sends data.
 */
typedef enum PvkAttachmentLoadOp {
    PVK_ATTACHMENT_LOAD_OP_LOAD      = 0,         /**< Keep the pixels the image held before the pass. */
    PVK_ATTACHMENT_LOAD_OP_CLEAR     = 1,         /**< Fill renderArea with clearValue. */
    PVK_ATTACHMENT_LOAD_OP_DONT_CARE = 2,         /**< The old pixels are not needed. */
    PVK_ATTACHMENT_LOAD_OP_NONE      = 1000400000 /**< The pass does not use the image. */
} PvkAttachmentLoadOp;

/**
 * @brief Whether the application needs an attachment's pixels after pvkCmdEndRendering().
 *
 * The application picks one store op per attachment.
 *
 * | Value     | What ps2vk sends to the GS | Pixels in the image after the pass                                 |
 * | --------- | -------------------------- | ------------------------------------------------------------------ |
 * | STORE     | Nothing                    | The pixels the pass drew                                           |
 * | DONT_CARE | Nothing                    | Not specified: the application promises never to read the pixels   |
 * | NONE      | Nothing                    | The pixels the image held before the pass, when the pass drew none |
 *
 * STORE is required for an image that is presented with pvkQueuePresent(),
 * sampled as a texture, or drawn on by a later pass with
 * PVK_ATTACHMENT_LOAD_OP_LOAD. The GS writes each pixel into VRAM when the
 * pixel is drawn, so nothing is left to save when the pass ends and no
 * store op sends data.
 */
typedef enum PvkAttachmentStoreOp {
    PVK_ATTACHMENT_STORE_OP_STORE     = 0,         /**< The pixels the pass drew are needed after the pass. */
    PVK_ATTACHMENT_STORE_OP_DONT_CARE = 1,         /**< The pixels are not needed after the pass. */
    PVK_ATTACHMENT_STORE_OP_NONE      = 1000301000 /**< The pass does not draw into the image. */
} PvkAttachmentStoreOp;

/**
 * @brief The memory command buffers are recorded into.
 *
 * A pool is one 64-byte-aligned block of main RAM. pvkBeginCommandBuffer()
 * gives the command buffer the free space at the top of the block and
 * pvkEndCommandBuffer() keeps only what was recorded, so command buffers of
 * one pool are recorded one after another: a second pvkBeginCommandBuffer()
 * while another of the pool's command buffers is recording fails.
 * pvkResetCommandPool() frees every recording at once by rewinding the block;
 * a command buffer recorded before the reset must be recorded again before it
 * is submitted. Recording a command buffer a second time without a pool reset
 * needs PVK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; its old recording's
 * space is reused when it is the topmost, taken again from the top otherwise.
 */
typedef struct PvkCommandPool_T *PvkCommandPool;

/** @brief Flags for PvkCommandPoolCreateInfo. */
typedef enum PvkCommandPoolCreateFlagBits {
    PVK_COMMAND_POOL_CREATE_TRANSIENT_BIT            = 1, /**< Command buffers are re-recorded often. Accepted, changes nothing. */
    PVK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT = 2  /**< pvkBeginCommandBuffer() may be called again on a recorded command buffer without pvkResetCommandPool(). */
} PvkCommandPoolCreateFlagBits;

/** @brief Flags for pvkResetCommandPool(). */
typedef enum PvkCommandPoolResetFlagBits {
    PVK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT = 1 /**< Accepted, changes nothing: the block is never shrunk. */
} PvkCommandPoolResetFlagBits;

/**
 * @brief Parameters for pvkCreateCommandPool().
 *
 * A pool's command buffers are submitted to the queue of its family. Those of
 * the graphics family (0) are VIF1 chains and take every command; those of
 * the transfer family (1) are GIF channel chains, which carry no VIF codes,
 * so they take pvkCmdCopyBufferToImage(), pvkCmdCopyImageToBuffer(), pvkCmdPipelineBarrier() and
 * pvkCmdExecuteCommands() only.
 */
typedef struct PvkCommandPoolCreateInfo {
    uint32_t flags;            /**< PvkCommandPoolCreateFlagBits, or 0. */
    uint32_t queueFamilyIndex; /**< Family of the queue the pool's command buffers are submitted to: 0 graphics, 1 transfer. */
    uint32_t maxQwords;        /**< Size of the block in 16-byte qwords, shared by all of the pool's recordings; 0 = 4096 (64 KB). */
} PvkCommandPoolCreateInfo;

/**
 * @brief Level of a command buffer: primary or secondary.
 *
 * A primary command buffer is submitted to a queue with pvkQueueSubmit(). A
 * secondary command buffer is never submitted; a primary runs it with
 * pvkCmdExecuteCommands(), as many times as it likes, so work recorded once
 * can be replayed every frame. On the PS2 the primary's DMA chain reaches the
 * secondary's with a CALL tag and the secondary's ends in a RET tag, so
 * nothing is copied.
 *
 * A secondary inherits no state from the primary: its pipeline, descriptor
 * sets, vertex buffers and push constants are bound inside it. One recorded
 * with PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT draws into the
 * attachments of the primary's pvkCmdBeginRendering(), knowing only their
 * depth format from PvkCommandBufferInheritanceInfo, so its pipelines need a
 * scissor rectangle: there is no attachment for a zero one to stand for.
 */
typedef enum PvkCommandBufferLevel {
    PVK_COMMAND_BUFFER_LEVEL_PRIMARY   = 0, /**< Submitted to a queue with pvkQueueSubmit(). */
    PVK_COMMAND_BUFFER_LEVEL_SECONDARY = 1  /**< Run from a primary command buffer with pvkCmdExecuteCommands(). */
} PvkCommandBufferLevel;

/** @brief Parameters for pvkAllocateCommandBuffers(). */
typedef struct PvkCommandBufferAllocateInfo {
    PvkCommandPool        commandPool;        /**< Pool the command buffers record into. */
    PvkCommandBufferLevel level;              /**< Primary or secondary. */
    uint32_t              commandBufferCount; /**< Number of command buffers to allocate. */
} PvkCommandBufferAllocateInfo;

/** @brief Flags for PvkCommandBufferBeginInfo. */
typedef enum PvkCommandBufferUsageFlagBits {
    PVK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT      = 1, /**< The recording is submitted (or executed) once; a second use without recording again fails. */
    PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT = 2, /**< A secondary command buffer that runs entirely inside the primary's pvkCmdBeginRendering() / pvkCmdEndRendering(). Ignored for a primary. */
    PVK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT     = 4  /**< The command buffer may be pending more than once. Accepted, changes nothing: one submission runs at a time. */
} PvkCommandBufferUsageFlagBits;

/**
 * @brief What a secondary command buffer inherits from the primary that runs it.
 *
 * No render pass, subpass, framebuffer or query fields: ps2vk renders with
 * pvkCmdBeginRendering() alone and has no queries. The attachment formats are
 * what a secondary recorded with PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT
 * knows about the images it draws into; the color format is not needed, since
 * pipelines do not depend on it.
 */
typedef struct PvkCommandBufferInheritanceInfo {
    PvkFormat depthAttachmentFormat; /**< Format of the depth attachment the primary renders with, or PVK_FORMAT_UNDEFINED for none. The pipelines bound inside must match it, as they match pvkCmdBeginRendering()'s. */
    PvkFormat stencilAttachmentFormat; /**< Format of the stencil attachment the primary renders with (its color attachment's PVK_FORMAT_CT32 or PVK_FORMAT_CT16), or PVK_FORMAT_UNDEFINED for none. The pipelines bound inside must match it. */
} PvkCommandBufferInheritanceInfo;

/** @brief Parameters for pvkBeginCommandBuffer(). */
typedef struct PvkCommandBufferBeginInfo {
    uint32_t                               flags;           /**< PvkCommandBufferUsageFlagBits ORed together; 0 turns none of them on. */
    const PvkCommandBufferInheritanceInfo *inheritanceInfo; /**< For a secondary command buffer; ignored for a primary. */
} PvkCommandBufferBeginInfo;

/** @brief A clear color. */
typedef struct PvkClearColorValue {
    float float32[4]; /**< Red, green, blue, alpha, each 0 to 1. */
} PvkClearColorValue;

/** @brief A clear depth and a clear stencil. */
typedef struct PvkClearDepthStencilValue {
    float    depth;   /**< Depth to fill the depth attachment with, 0 to 1; usually 1 (far). */
    uint32_t stencil; /**< Bit 0: the value every stencil bit of the stencil attachment's render area gets. */
} PvkClearDepthStencilValue;

/** @brief The value an attachment is cleared to; which member is used depends on the attachment. */
typedef union PvkClearValue {
    PvkClearColorValue        color;        /**< For the color attachment. */
    PvkClearDepthStencilValue depthStencil; /**< For the depth attachment and the stencil attachment. */
} PvkClearValue;

/** @brief One attachment of a rendering pass: the image, the load op, the store op and the clear value. */
typedef struct PvkRenderingAttachmentInfo {
    PvkImageView         imageView;  /**< A one-level view of the target: a swapchain image or a PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT image for color, a depth image for depth, the color attachment's view for stencil; NULL for no attachment. */
    PvkAttachmentLoadOp  loadOp;     /**< What pvkCmdBeginRendering() does with the pixels the image already holds. */
    PvkAttachmentStoreOp storeOp;    /**< Whether the image's pixels are needed after pvkCmdEndRendering(). */
    PvkClearValue        clearValue; /**< Value used when loadOp is CLEAR. */
} PvkRenderingAttachmentInfo;

/** @brief Flags for PvkRenderingInfo. */
typedef enum PvkRenderingFlagBits {
    PVK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT = 1 /**< The drawing comes from secondary command buffers run with pvkCmdExecuteCommands(); draws recorded in the primary itself fail. */
} PvkRenderingFlagBits;

/**
 * @brief Parameters for pvkCmdBeginRendering().
 *
 * The depth attachment is optional (imageView NULL). When present it must be
 * as wide as the color attachment's level, since the GS gives both buffers one
 * width, and the pipelines drawn with it must name its format in
 * depthAttachmentFormat. Rendering into a texture and sampling it later in the
 * same command buffer needs a pvkCmdPipelineBarrier() between the two, as
 * in Vulkan: the barrier carries the GS TEXFLUSH that empties the texture
 * cache.
 *
 * The stencil attachment is optional (imageView NULL). The GS has no stencil
 * memory of its own: the stencil of a pixel is the top alpha bit of that
 * pixel in the color attachment. So the stencil attachment's imageView is a
 * view of the color attachment's level, of a PVK_FORMAT_CT32 or
 * PVK_FORMAT_CT16 image (a PVK_FORMAT_CT24 pixel stores no alpha), and the
 * pipelines drawn with it name that format in stencilAttachmentFormat.
 *
 * | With a stencil attachment | GS |
 * | --- | --- |
 * | A draw keeps or sets the stencil bit as its pipeline's PvkStencilOpState says | FRAME.FBMSK bit 31, FBA |
 * | The color's alpha is stored in the pixel's other alpha bits: 7 bits of PVK_FORMAT_CT32, none of PVK_FORMAT_CT16. An alpha of 1.0 (GS 0x80), drawn or cleared, is stored as 0 | FRAME.FBMSK bit 31 |
 * | loadOp CLEAR on the stencil attachment sets every stencil bit of renderArea to bit 0 of clearValue.depthStencil.stencil | The clear sprite's alpha bit 7 |
 * | loadOp CLEAR on the color attachment leaves the stencil bits alone | FRAME.FBMSK bit 31 on the clear sprite |
 */
typedef struct PvkRenderingInfo {
    uint32_t                   flags;           /**< PvkRenderingFlagBits ORed together; 0 turns none of them on, so the primary draws itself. */
    PvkRect2D                  renderArea;      /**< Area to render (and clear), in pixels of the attachment's level. */
    PvkRenderingAttachmentInfo colorAttachment; /**< The color image. */
    PvkRenderingAttachmentInfo depthAttachment; /**< The depth image, or imageView NULL for none. */
    PvkRenderingAttachmentInfo stencilAttachment; /**< The stencil: a view of the color attachment's level, or imageView NULL for none. */
} PvkRenderingInfo;

/**
 * @brief Creates a command pool, allocating its block once.
 * @param device The device.
 * @param info Pool parameters, or NULL for no flags and the default size.
 * @param[out] pool The new pool.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateCommandPool(PvkDevice device, const PvkCommandPoolCreateInfo *info, PvkCommandPool *pool);

/**
 * @brief Destroys a pool and every command buffer allocated from it. Waits for a submission still reading one of them.
 * @param device The device.
 * @param pool Pool to destroy, or NULL.
 */
void      pvkDestroyCommandPool(PvkDevice device, PvkCommandPool pool);

/**
 * @brief Discards every recording in the pool; its command buffers stay allocated. Waits for a submission still reading one of them.
 * @param device The device.
 * @param pool The pool.
 * @param flags PvkCommandPoolResetFlagBits, or 0.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED if one of its command buffers is recording.
 */
PvkResult pvkResetCommandPool(PvkDevice device, PvkCommandPool pool, uint32_t flags);

/**
 * @brief Allocates command buffers from a pool. They hold no recording until pvkBeginCommandBuffer().
 * @param device The device.
 * @param info Pool, level and count.
 * @param[out] cmds The new command buffers, info->commandBufferCount of them.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkAllocateCommandBuffers(PvkDevice device, const PvkCommandBufferAllocateInfo *info, PvkCommandBuffer *cmds);

/**
 * @brief Frees command buffers back to their pool. Their space in the block comes back at the next pvkResetCommandPool().
 * @param device The device.
 * @param pool The pool they were allocated from.
 * @param count Number of entries in cmds.
 * @param cmds Command buffers to free; NULL entries are skipped. None may be in use by a submission.
 */
void      pvkFreeCommandBuffers(PvkDevice device, PvkCommandPool pool, uint32_t count, const PvkCommandBuffer *cmds);

/**
 * @brief Starts recording into the free space of the command buffer's pool, discarding anything recorded before.
 *
 * Recording a secondary command buffer again (or resetting its pool) leaves
 * every primary that executed it unusable: pvkQueueSubmit() refuses such a
 * primary until it is recorded again.
 *
 * @param cmd The command buffer.
 * @param info Usage flags and, for a secondary command buffer, what it inherits; NULL for no flags.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED if the pool is full, another of its command buffers is
 * recording, this one was recorded before without PVK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT or a pool
 * reset, or a secondary command buffer has no inheritanceInfo.
 */
PvkResult pvkBeginCommandBuffer(PvkCommandBuffer cmd, const PvkCommandBufferBeginInfo *info);

/**
 * @brief Finishes recording; the space not used is given back to the pool.
 *
 * A primary's chain ends with a GS FINISH and a DMA END tag, a secondary's
 * with a DMA RET tag back to the primary that called it.
 *
 * @param cmd The command buffer.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED if any command failed to record.
 */
PvkResult pvkEndCommandBuffer(PvkCommandBuffer cmd);

/**
 * @brief Runs secondary command buffers from a primary one.
 *
 * Records a DMA CALL tag into each secondary's chain. Inside pvkCmdBeginRendering() /
 * pvkCmdEndRendering() the rendering must have PVK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT
 * and each secondary must have been recorded with PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT
 * and the attachments' depth format; outside, the secondaries must not have that bit. Afterwards the
 * primary's bound pipeline, descriptor sets, vertex and index buffers, push constants and dynamic
 * state are undefined, as in Vulkan: the secondary replaced the VU1 program, its memory and the GS
 * registers, so bind them again before the primary's next draw.
 *
 * @param cmd A primary command buffer that is recording.
 * @param count Number of entries in cmds.
 * @param cmds Secondary command buffers that have finished recording, from pools of the primary's family, in the order they run.
 */
void pvkCmdExecuteCommands(PvkCommandBuffer cmd, uint32_t count, const PvkCommandBuffer *cmds);

/**
 * @brief Starts rendering into a color image and optionally a depth image, clearing them if requested.
 *
 * Sets GS FRAME, ZBUF, SCISSOR (the attachment level's size) and XYOFFSET. A
 * clear is a sprite fill over the render area; depth and color are cleared in
 * one pass when both ask for it. The color attachment may be a swapchain
 * image or any level of a PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT texture; the
 * pipelines drawn with it should have a viewport of that level's size.
 * Also loads VU1 with the frame packet (GS FRAME_1 and FRAME_2) and the
 * routine that sends the packet, which a color write mask change uses (see
 * PvkPipelineColorBlendAttachmentState).
 *
 * @param cmd The command buffer.
 * @param info Target images, render area and load operations.
 */
void pvkCmdBeginRendering(PvkCommandBuffer cmd, const PvkRenderingInfo *info);

/**
 * @brief Ends rendering into the current image.
 * @param cmd The command buffer.
 */
void pvkCmdEndRendering(PvkCommandBuffer cmd);

/**
 * @brief What a bound pipeline and its descriptor sets are used by.
 *
 * A command buffer holds one pipeline and one table of descriptor sets per
 * bind point; binding at one leaves the other as it was.
 */
typedef enum PvkPipelineBindPoint {
    PVK_PIPELINE_BIND_POINT_GRAPHICS = 0, /**< The draws: a pipeline from pvkCreateGraphicsPipeline(). */
    PVK_PIPELINE_BIND_POINT_COMPUTE  = 1  /**< The dispatches: a pipeline from pvkCreateComputePipelines(). */
} PvkPipelineBindPoint;

/**
 * @brief Binds a pipeline for the following draws or dispatches.
 *
 * A graphics pipeline's program and constants go to VU1 here. A compute
 * pipeline's go with each pvkCmdDispatch(), since the draws in between use
 * the same VU1.
 *
 * @param cmd The command buffer.
 * @param pipelineBindPoint The bind point; must be the one of the pipeline's kind.
 * @param pipeline The pipeline.
 */
void pvkCmdBindPipeline(PvkCommandBuffer cmd, PvkPipelineBindPoint pipelineBindPoint, PvkPipeline pipeline);

/**
 * @brief Sets the viewport for the following draws with a pipeline that has PVK_DYNAMIC_STATE_VIEWPORT.
 *
 * Pipelines without it keep their own viewport. The value stays set for the
 * rest of the command buffer, across pvkCmdBindPipeline(). The first draw
 * after a change rewrites VU1's viewport transform, after waiting for the
 * running batch.
 *
 * @param cmd The command buffer.
 * @param firstViewport Must be 0: the GS has one viewport.
 * @param viewportCount Must be 1.
 * @param viewports The viewport.
 */
void pvkCmdSetViewport(PvkCommandBuffer cmd, uint32_t firstViewport, uint32_t viewportCount,
                       const PvkViewport *viewports);

/**
 * @brief Sets the scissor rectangle for the following draws with a pipeline that has PVK_DYNAMIC_STATE_SCISSOR.
 *
 * Pixels outside the rectangle are not written. It is clipped to the
 * attachment level; a draw whose rectangle is empty after clipping draws
 * nothing. The value stays set for the rest of the command buffer. Sent as GS
 * SCISSOR with the draw state.
 *
 * @param cmd The command buffer.
 * @param firstScissor Must be 0: the GS has one scissor.
 * @param scissorCount Must be 1.
 * @param scissors The rectangle in framebuffer pixels.
 */
void pvkCmdSetScissor(PvkCommandBuffer cmd, uint32_t firstScissor, uint32_t scissorCount, const PvkRect2D *scissors);

/**
 * @brief Sets the blend constants for the following draws with a pipeline that has PVK_DYNAMIC_STATE_BLEND_CONSTANTS.
 *
 * Only blendConstants[3] has an effect, through the CONSTANT_ALPHA factors;
 * the GS has no constant color. The value stays set for the rest of the
 * command buffer. Sent as GS ALPHA.FIX with the draw state.
 *
 * @param cmd The command buffer.
 * @param blendConstants RGBA, each 0..1; [3] becomes ALPHA.FIX (1 = 128).
 */
void pvkCmdSetBlendConstants(PvkCommandBuffer cmd, const float blendConstants[4]);

/**
 * @brief Sets the line stipple for the following draws with a pipeline that has PVK_DYNAMIC_STATE_LINE_STIPPLE.
 *
 * The values stay set for the rest of the command buffer. They are read by a
 * pipeline with stippledLineEnable; the GS has no line pattern, so no
 * pipeline has it and nothing is sent to the GS.
 *
 * @param cmd The command buffer.
 * @param lineStippleFactor Repeat count of each pattern bit, 1 to 256.
 * @param lineStipplePattern The pattern's 16 bits.
 */
void pvkCmdSetLineStipple(PvkCommandBuffer cmd, uint32_t lineStippleFactor, uint16_t lineStipplePattern);

/**
 * @brief Sets push constants for the following draws and dispatches.
 *
 * The bytes written must lie in the layout's ranges for every stage in
 * stageFlags. The data is copied, so it may change after this call. The
 * values stay set across pvkCmdBindPipeline() as long as the new pipeline's
 * layout has the same push constant ranges; pvkCmdDraw() fails if the vertex
 * shader, pvkCmdDrawMeshTasksEXT() if the task or the mesh shader, and
 * pvkCmdDispatch() if the compute shader, reads bytes that were not set with
 * a matching layout. The one range serves both bind points.
 *
 * @param cmd The command buffer.
 * @param layout Pipeline layout the ranges come from.
 * @param stageFlags PvkShaderStage values ORed together; the stages that read the bytes.
 * @param offset Byte offset into the push constant range; a multiple of 4.
 * @param size Bytes to write; a multiple of 4, offset + size at most PVK_MAX_PUSH_CONSTANT_BYTES.
 * @param data The values, laid out as in the shader's block (std430): a mat4 is
 *             its four columns, 16 bytes each, column-major as GLSL stores it.
 */
void pvkCmdPushConstants(PvkCommandBuffer cmd, PvkPipelineLayout layout, uint32_t stageFlags,
                         uint32_t offset, uint32_t size, const void *data);

/**
 * @brief Binds vertex buffers to bindings for the following draws.
 *
 * A draw reads binding b of its pipeline from buffers[b - firstBinding] at
 * offsets[b - firstBinding]. The vertices stream from the buffers into VU1
 * by DMA when the command buffer runs, so the buffers' contents at submit
 * time are what the draw sees. The DMA moves whole 16-byte units: a batch
 * of a binding whose stride is not a multiple of 16 starts at the vertex on
 * the last 16-byte boundary before its first and ends at the one after its
 * last, so up to 15 vertices around a draw are read too; pvkCreateBuffer()
 * leaves room after the buffer for this, and the extra vertices are not
 * drawn.
 *
 * @param cmd The command buffer.
 * @param firstBinding The binding the first buffer goes to.
 * @param bindingCount Number of buffers; firstBinding + bindingCount at most PVK_MAX_VERTEX_BINDINGS.
 * @param buffers The buffers.
 * @param offsets Byte offset of the first vertex in each buffer; each a multiple of 16.
 */
void pvkCmdBindVertexBuffers(PvkCommandBuffer cmd, uint32_t firstBinding, uint32_t bindingCount,
                             const PvkBuffer *buffers, const size_t *offsets);

/** @brief Size of the indices in an index buffer. */
typedef enum PvkIndexType {
    PVK_INDEX_TYPE_UINT16 = 0 /**< 16-bit indices, the only size VU1 reads. */
} PvkIndexType;

/**
 * @brief Binds the index buffer for the following pvkCmdDrawIndexed() calls.
 *
 * The indices are read by the CPU when a draw is recorded and copied into the
 * command buffer, so the index buffer may change after the draw.
 * pvkCmdDrawIndexedIndirect() reads them with its commands, when the chain
 * reaches the draw.
 *
 * @param cmd The command buffer.
 * @param buffer The buffer holding the indices.
 * @param offset Byte offset of the first index; must be a multiple of 2.
 * @param type Must be PVK_INDEX_TYPE_UINT16.
 */
void pvkCmdBindIndexBuffer(PvkCommandBuffer cmd, PvkBuffer buffer, size_t offset, PvkIndexType type);

/**
 * @brief A region copied between a buffer and one mip level of an image.
 *
 * The buffer holds the region's texels in the image's format (see PvkFormat),
 * row after row from bufferOffset. A buffer row is bufferRowLength texels
 * long and the copy uses its first imageExtent.width texels. A
 * PVK_FORMAT_T4 byte holds 2 texels, so for that format imageOffset.x,
 * imageExtent.width and bufferRowLength are even.
 */
typedef struct PvkBufferImageCopy {
    size_t                    bufferOffset;      /**< Byte offset of the region's first texel in the buffer. */
    uint32_t                  bufferRowLength;   /**< Texels from one buffer row to the next: 0 for imageExtent.width, else at least imageExtent.width. */
    uint32_t                  bufferImageHeight; /**< Rows from one buffer slice to the next: 0 for imageExtent.height, else at least imageExtent.height. An image has one slice, so the value moves no texel. */
    PvkImageSubresourceLayers imageSubresource;  /**< The mip level. */
    PvkOffset3D               imageOffset;       /**< Top left texel of the region in that level (level n is the image size shifted right by n); z is 0. A color table is its entries wide and 1 high. */
    PvkExtent3D               imageExtent;       /**< Size of the region in texels, inside the level; depth is 1. */
} PvkBufferImageCopy;

/**
 * @brief Uploads texels from a buffer into regions of a texture or a color table.
 *
 * Each region is a GS host-to-local transfer (BITBLTBUF at the level's VRAM,
 * TRXPOS, TRXREG, TRXDIR, then the texels as GIF IMAGE packets). The texels
 * are read from the buffer at pvkQueueSubmit(), so the buffer must stay
 * unchanged from then until the copy has run. The GS keeps a color table in
 * its CSM1 layout (a 256-entry table swaps index bits 3 and 4), so a color
 * table region is one transfer per run of entries that are neighbors in that
 * layout, 8 entries at most.
 *
 * | Transfer | How the texels reach the GS |
 * | --- | --- |
 * | bufferOffset a multiple of 16, buffer rows imageExtent.width long, texel bytes a multiple of 16 | DMA streams the texels straight from the buffer. |
 * | Any other | pvkQueueSubmit() packs the rows into EE RAM the command buffer owns; DMA streams that. |
 *
 * In a graphics family command buffer the packets go through VIF1 DIRECT
 * (PATH2); in a transfer family one they go down the GIF channel (PATH3),
 * each 16K-qword IMAGE packet ending its GIF packet so a draw chain may take
 * the GIF between them. Must be called outside pvkCmdBeginRendering() /
 * pvkCmdEndRendering().
 *
 * @param commandBuffer The command buffer.
 * @param srcBuffer Source texels in the image's format.
 * @param dstImage Destination texture or color table, created with PVK_IMAGE_USAGE_TRANSFER_DST_BIT.
 * @param dstImageLayout Layout of the image when the copy runs: PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL or PVK_IMAGE_LAYOUT_GENERAL.
 * @param regionCount Number of regions.
 * @param pRegions The regions.
 */
void pvkCmdCopyBufferToImage(PvkCommandBuffer commandBuffer, PvkBuffer srcBuffer, PvkImage dstImage,
                             PvkImageLayout dstImageLayout, uint32_t regionCount, const PvkBufferImageCopy *pRegions);

/**
 * @brief Copies regions of an image out of GS VRAM into a buffer in EE RAM.
 *
 * The source is a swapchain image, a render target, a texture or a color
 * table with PVK_IMAGE_USAGE_TRANSFER_SRC_BIT. The buffer holds the texels
 * once the fence of the pvkQueueSubmit() that ran the command buffer is
 * signaled; a program that writes those texels to a file has a screenshot.
 *
 * Each region is a GS local-to-host transfer. The command buffer's DMA chain
 * ends at the copy with a GS SIGNAL, and interrupt handlers run these steps:
 *
 * | Step | Hardware |
 * | --- | --- |
 * | Wait | The VIF1 and GIF DMA channels finish the chains they are sending; no queue starts another chain. |
 * | Set up | A VIF1 packet holds PATH3 off (MSKPATH3), waits for the GS paths (FLUSHA) and writes BITBLTBUF (the level's VRAM as the source), TRXPOS, TRXREG, a second SIGNAL and TRXDIR = 1. |
 * | Turn | At the second SIGNAL the VIF1 FIFO is turned to GS-to-EE (VIF1_STAT.FDR) and the GS bus with it (BUSDIR = 1). |
 * | Read | The VIF1 DMA channel writes the texels into EE RAM, at most 32768 qwords per start. |
 * | Resume | FDR and BUSDIR go back to 0, PATH3 is let go and the rest of the command buffer's chain starts. |
 *
 * | Region | Where the DMA writes |
 * | --- | --- |
 * | bufferOffset a multiple of 16, buffer rows imageExtent.width long, texel bytes a multiple of 16 | Straight into the buffer. |
 * | Any other region | The region's rows, at the level's whole buffer width, go into EE RAM the command buffer owns; the handler copies the region's texels into the buffer. |
 * | A color table | The whole table is read; the handler stores the region's entries in index order. |
 *
 * A PVK_FORMAT_CT24 texel is 3 bytes in the buffer, a PVK_FORMAT_CT16 texel
 * 2 bytes. The command works in both queue families and in a secondary
 * command buffer. Must be called outside pvkCmdBeginRendering() /
 * pvkCmdEndRendering().
 *
 * @param commandBuffer The command buffer.
 * @param srcImage Source image, created with PVK_IMAGE_USAGE_TRANSFER_SRC_BIT.
 * @param srcImageLayout Layout of the image when the copy runs: PVK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL or PVK_IMAGE_LAYOUT_GENERAL.
 * @param dstBuffer Destination buffer.
 * @param regionCount Number of regions.
 * @param pRegions The regions.
 */
void pvkCmdCopyImageToBuffer(PvkCommandBuffer commandBuffer, PvkImage srcImage, PvkImageLayout srcImageLayout,
                             PvkBuffer dstBuffer, uint32_t regionCount, const PvkBufferImageCopy *pRegions);

/**
 * @brief Binds descriptor sets for the following draws or dispatches.
 *
 * Set i of the array goes to set index firstSet + i of the bind point's
 * table, replacing whatever was bound there. A draw reads the sets at the
 * indices the fragment shader's sampler2D and the vertex shader's uniform
 * blocks name, a mesh draw those the fragment shader's sampler2D and the task
 * and the mesh shader's uniform and storage blocks name, a dispatch those the
 * compute shader's uniform and storage blocks name; each such set's layout
 * must have the same bindings as the pipeline layout's set layout at that
 * index, and the bindings must have been written. Texture coordinates run
 * 0..1 over the bound image. Sets may be bound before or after the pipeline.
 * The first draw after a bind of sets or a pipeline sends the uniform blocks'
 * buffers to VU1 again, after waiting for the running batch. ps2vk has no
 * dynamic descriptor types, so the sets hold no dynamic descriptors and
 * dynamicOffsetCount is 0.
 *
 * @param cmd The command buffer.
 * @param pipelineBindPoint The bind point whose table the sets go into.
 * @param layout The pipeline layout the sets are used with (for the sets' expected layouts).
 * @param firstSet Set index of the first set.
 * @param setCount Number of sets; firstSet + setCount at most PVK_MAX_DESCRIPTOR_SETS.
 * @param sets The sets.
 * @param dynamicOffsetCount Number of entries in pDynamicOffsets: 0.
 * @param pDynamicOffsets NULL.
 */
void pvkCmdBindDescriptorSets(PvkCommandBuffer cmd, PvkPipelineBindPoint pipelineBindPoint, PvkPipelineLayout layout,
                              uint32_t firstSet, uint32_t setCount, const PvkDescriptorSet *sets,
                              uint32_t dynamicOffsetCount, const uint32_t *pDynamicOffsets);

/**
 * @brief Runs the bound compute pipeline's shader.
 *
 * The shader runs groupCountX × groupCountY × groupCountZ work groups, each
 * the shader's local size of invocations, one invocation after another on
 * VU1. The command needs a pipeline bound at PVK_PIPELINE_BIND_POINT_COMPUTE,
 * the push constants its shader reads, and the descriptor sets bound at that
 * bind point which its uniform and storage blocks name, each written with a
 * range that holds the block (see PvkShaderStorageBlock for what the ranges
 * may take together). The chain it records uploads the pipeline's program,
 * then sends a header, the uniform blocks and every storage block's range to
 * VU1 memory through VIF1, by DMA straight from the buffers when the
 * submitted command buffer reaches the dispatch, and starts the program.
 * For a shader that writes a storage block the chain then stops until VU1
 * has finished and the EE has copied each written block's range from VU1
 * data memory back into its buffer, so the commands recorded after the
 * dispatch, and the application once the submission's fence is signaled,
 * find the results in the buffer. A draw recorded after a dispatch sends the
 * graphics pipeline's program, constants and uniform blocks to VU1 again. A
 * count of 0 runs nothing.
 *
 * Must be called outside pvkCmdBeginRendering()/pvkCmdEndRendering(), in a
 * command buffer of queue family 0, the family with PVK_QUEUE_COMPUTE_BIT.
 *
 * @param cmd The command buffer.
 * @param groupCountX Work groups along x, at most 65535.
 * @param groupCountY Work groups along y, at most 65535.
 * @param groupCountZ Work groups along z, at most 65535.
 */
void pvkCmdDispatch(PvkCommandBuffer cmd, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ);

/**
 * @brief Draws vertices from the bound vertex buffers.
 *
 * Must be called between pvkCmdBeginRendering() and pvkCmdEndRendering(),
 * with a pipeline and its vertex buffers bound. The pipeline's
 * depthAttachmentFormat must match the depth attachment (or its absence). The
 * pipeline's topology groups the vertices into primitives; only whole ones are
 * drawn. The vertices are drawn once per instance, in instance order, each
 * instance starting its primitives afresh, with the instance-rate bindings
 * supplying what differs between them. When the whole draw fits one batch of
 * VU1 work, a batch holds as many instances as its output has room for, so
 * a small mesh drawn many times is sent once per batch.
 *
 * With a tessellation pipeline the vertices are control points, whole
 * patches of them only. The chain stops when VU1 has run the control
 * shader for a batch of patches, pvkQueueSubmit() cuts those patches and
 * builds their draws, and the chain goes on; pvkCmdDrawIndexed() and the
 * indirect draws do so too. gl_PrimitiveID counts the patches of an
 * instance from 0.
 *
 * @param cmd The command buffer.
 * @param vertexCount Number of vertices to draw.
 * @param instanceCount Number of instances; 0 draws nothing.
 * @param firstVertex Index of the first vertex.
 * @param firstInstance Index of the first instance in the instance-rate bindings.
 */
void pvkCmdDraw(PvkCommandBuffer cmd, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex,
                uint32_t firstInstance);

/**
 * @brief Draws vertices in the order the bound index buffer gives.
 *
 * Needs what pvkCmdDraw() needs plus an index buffer. The vertices a batch
 * refers to are sent to VU1 as one block, so index lists that stay local in
 * the vertex buffer (a mesh in draw order) use the least DMA; VU1 then fetches
 * each vertex by its index. The pipeline's topology groups the indices into
 * primitives; only whole ones are drawn. Instances work as in pvkCmdDraw().
 *
 * @param cmd The command buffer.
 * @param indexCount Number of indices to draw.
 * @param instanceCount Number of instances; 0 draws nothing.
 * @param firstIndex Position of the first index in the index buffer.
 * @param vertexOffset Added to every index before it selects a vertex.
 * @param firstInstance Index of the first instance in the instance-rate bindings.
 */
void pvkCmdDrawIndexed(PvkCommandBuffer cmd, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex,
                       int32_t vertexOffset, uint32_t firstInstance);

/** @brief One draw read by pvkCmdDrawIndirect(): the parameters of pvkCmdDraw(), in its order. */
typedef struct PvkDrawIndirectCommand {
    uint32_t vertexCount;   /**< Number of vertices to draw. */
    uint32_t instanceCount; /**< Number of instances; 0 draws nothing. */
    uint32_t firstVertex;   /**< Index of the first vertex. */
    uint32_t firstInstance; /**< Index of the first instance; 0 unless the device has PvkPhysicalDeviceFeatures::drawIndirectFirstInstance. */
} PvkDrawIndirectCommand;

/** @brief One draw read by pvkCmdDrawIndexedIndirect(): the parameters of pvkCmdDrawIndexed(), in its order. */
typedef struct PvkDrawIndexedIndirectCommand {
    uint32_t indexCount;    /**< Number of indices to draw. */
    uint32_t instanceCount; /**< Number of instances; 0 draws nothing. */
    uint32_t firstIndex;    /**< Position of the first index in the index buffer. */
    int32_t  vertexOffset;  /**< Added to every index before it selects a vertex. */
    uint32_t firstInstance; /**< Index of the first instance; 0 unless the device has PvkPhysicalDeviceFeatures::drawIndirectFirstInstance. */
} PvkDrawIndexedIndirectCommand;

/**
 * @brief Draws with parameters read from a buffer: drawCount PvkDrawIndirectCommand
 * structures starting at offset, each stride bytes after the previous.
 *
 * Each command is drawn as pvkCmdDraw() with its four values would be, in
 * order, so it needs what pvkCmdDraw() needs. The commands are read when the
 * command buffer executes: its DMA chain stops in front of the call,
 * pvkQueueSubmit() reads the commands and builds the VU1 batches from them,
 * with the pipeline, the descriptor sets and the vertex buffers bound at this
 * call, and the chain goes on. The commands drawn are the buffer's contents at
 * that moment, whether the application wrote them or an earlier command of the
 * queue did. A drawCount above 1 needs
 * PvkPhysicalDeviceFeatures::multiDrawIndirect and a stride that is a multiple
 * of 4 and at least sizeof(PvkDrawIndirectCommand); drawCount 0 draws nothing.
 *
 * @param cmd The command buffer.
 * @param buffer Buffer holding the commands; bound to memory.
 * @param offset Byte offset of the first command; a multiple of 4.
 * @param drawCount Number of commands; at most PvkPhysicalDeviceLimits::maxDrawIndirectCount.
 * @param stride Bytes from one command to the next; ignored when drawCount is 0 or 1.
 */
void pvkCmdDrawIndirect(PvkCommandBuffer cmd, PvkBuffer buffer, size_t offset, uint32_t drawCount, uint32_t stride);

/**
 * @brief Draws with the bound index buffer and parameters read from a buffer: drawCount
 * PvkDrawIndexedIndirectCommand structures starting at offset, each stride bytes after the previous.
 *
 * Each command is drawn as pvkCmdDrawIndexed() with its five values would be,
 * in order, so it needs what pvkCmdDrawIndexed() needs. The commands, and the
 * indices they name in the index buffer bound at this call, are read as for
 * pvkCmdDrawIndirect(), and the same rules apply to drawCount and stride, with
 * sizeof(PvkDrawIndexedIndirectCommand) as the least stride.
 *
 * @param cmd The command buffer.
 * @param buffer Buffer holding the commands; bound to memory.
 * @param offset Byte offset of the first command; a multiple of 4.
 * @param drawCount Number of commands; at most PvkPhysicalDeviceLimits::maxDrawIndirectCount.
 * @param stride Bytes from one command to the next; ignored when drawCount is 0 or 1.
 */
void pvkCmdDrawIndexedIndirect(PvkCommandBuffer cmd, PvkBuffer buffer, size_t offset, uint32_t drawCount,
                               uint32_t stride);

/**
 * @brief Draws with the bound mesh pipeline: groupCountX x groupCountY x groupCountZ work groups.
 *
 * With a task shader the counts are its work groups, and each one that calls
 * EmitMeshTasksEXT runs the mesh work groups the call names; without a task
 * shader they are the mesh shader's work groups. A mesh work group's
 * invocations write vertex and primitive records into VU1 data memory. VU1
 * then brings the vertices to screen coordinates, drops the primitives the
 * shader culls with gl_CullPrimitiveEXT and the triangles the pipeline's
 * culling rejects, and sends the rest to the GS in GIF packets of whole
 * primitives.
 *
 * The command needs what pvkCmdDraw() needs except vertex buffers: a
 * rendering, a pipeline with a mesh stage, and the push constants and
 * descriptor sets its shaders read. The buffer ranges bound to the task and
 * the mesh shader's storage blocks are copied into VU1 data memory with each
 * call, behind the task payload and the task shader's shared variables, and a
 * block a shader writes is copied back into its buffer when VU1 has finished.
 * The ranges, each rounded up to 16 bytes, the payload, the two shaders'
 * shared variables and the mesh shader's outputs share
 * PVK_MAX_MESH_MEMORY_BYTES. Nothing is drawn when a count is 0.
 *
 * @param cmd The command buffer.
 * @param groupCountX Work groups along x; at most PvkPhysicalDeviceMeshShaderPropertiesEXT::maxTaskWorkGroupCount[0], or maxMeshWorkGroupCount[0] without a task shader.
 * @param groupCountY Work groups along y; at most entry [1] of that limit.
 * @param groupCountZ Work groups along z; at most entry [2] of that limit.
 */
void pvkCmdDrawMeshTasksEXT(PvkCommandBuffer cmd, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ);

/** @brief One draw of pvkCmdDrawMeshTasksIndirectEXT(): the arguments of pvkCmdDrawMeshTasksEXT(). */
typedef struct PvkDrawMeshTasksIndirectCommandEXT {
    uint32_t groupCountX; /**< Work groups along x. */
    uint32_t groupCountY; /**< Work groups along y. */
    uint32_t groupCountZ; /**< Work groups along z. */
} PvkDrawMeshTasksIndirectCommandEXT;

/**
 * @brief Draws with the bound mesh pipeline and work group counts read from a buffer: drawCount
 * PvkDrawMeshTasksIndirectCommandEXT structures starting at offset, each stride bytes after the previous.
 *
 * Each command is drawn as pvkCmdDrawMeshTasksEXT() with its three values
 * would be, in order, so it needs what pvkCmdDrawMeshTasksEXT() needs. The
 * commands are read as for pvkCmdDrawIndirect(), and the same rules apply to
 * drawCount and stride, with sizeof(PvkDrawMeshTasksIndirectCommandEXT) as the
 * least stride.
 *
 * @param cmd The command buffer.
 * @param buffer Buffer holding the commands; bound to memory.
 * @param offset Byte offset of the first command; a multiple of 4.
 * @param drawCount Number of commands; at most PvkPhysicalDeviceLimits::maxDrawIndirectCount.
 * @param stride Bytes from one command to the next; ignored when drawCount is 0 or 1.
 */
void pvkCmdDrawMeshTasksIndirectEXT(PvkCommandBuffer cmd, PvkBuffer buffer, size_t offset, uint32_t drawCount,
                                    uint32_t stride);

/** @} */

/* ======================================================================== */
/**
 * @defgroup sync Submission and synchronization
 * @brief Sending command buffers to the hardware and waiting for them.
 * @{
 */


/** @brief Parameters for pvkCreateFence(). May be NULL. */
typedef struct PvkFenceCreateInfo {
    uint32_t signaled; /**< Nonzero to create the fence already signaled. */
} PvkFenceCreateInfo;

/** @brief Parameters for pvkCreateSemaphore(). May be NULL. */
typedef struct PvkSemaphoreCreateInfo {
    uint32_t flags; /**< Reserved; 0. */
} PvkSemaphoreCreateInfo;

/**
 * @brief Points in the hardware's processing of a command buffer.
 *
 * A command buffer is one VIF1 DMA chain that the GS consumes in order, and
 * a wait holds back the start of that chain. So every stage maps to the same
 * point, the chain's DMA start, and a wait at any stage is a wait at the
 * start; the values are kept so a mask reads as in a Vulkan program.
 */
typedef enum PvkPipelineStageFlagBits {
    PVK_PIPELINE_STAGE_TOP_OF_PIPE_BIT             = 0x00000001, /**< The chain's DMA start. */
    PVK_PIPELINE_STAGE_DRAW_INDIRECT_BIT           = 0x00000002, /**< Same point. */
    PVK_PIPELINE_STAGE_VERTEX_INPUT_BIT            = 0x00000004, /**< Same point: the VIF unpacks vertices as the chain runs. */
    PVK_PIPELINE_STAGE_VERTEX_SHADER_BIT           = 0x00000008, /**< Same point: VU1 runs as the chain runs. */
    PVK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT    = 0x00000010, /**< Same point: VU1 runs the control shader as the chain runs. */
    PVK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT = 0x00000020, /**< Same point: VU1 runs the evaluation shader as the chain runs. */
    PVK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT         = 0x00000080, /**< Same point: GS register state set by the chain. */
    PVK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT    = 0x00000100, /**< Same point: GS TEST. */
    PVK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT     = 0x00000200, /**< Same point: GS TEST. */
    PVK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT = 0x00000400, /**< Same point: GS FRAME writes. */
    PVK_PIPELINE_STAGE_COMPUTE_SHADER_BIT          = 0x00000800, /**< Same point: VU1 runs a dispatch as the chain runs, and the chain stops after a dispatch that writes storage blocks until they are back in their buffers. */
    PVK_PIPELINE_STAGE_TRANSFER_BIT                = 0x00001000, /**< Same point: image copies in the chain. */
    PVK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT          = 0x00002000, /**< Same point. */
    PVK_PIPELINE_STAGE_ALL_GRAPHICS_BIT            = 0x00008000, /**< Same point. */
    PVK_PIPELINE_STAGE_ALL_COMMANDS_BIT            = 0x00010000, /**< Same point. */
    PVK_PIPELINE_STAGE_TASK_SHADER_BIT_EXT         = 0x00080000, /**< Same point: VU1 runs a mesh draw's task shader as the chain runs. */
    PVK_PIPELINE_STAGE_MESH_SHADER_BIT_EXT         = 0x00100000  /**< Same point: VU1 runs a mesh draw's mesh shader as the chain runs. */
} PvkPipelineStageFlagBits;
/** @brief Bitmask of PvkPipelineStageFlagBits. */
typedef uint32_t PvkPipelineStageFlags;

/** @brief Ways a stage reads or writes memory; names what a barrier makes visible. */
typedef enum PvkAccessFlagBits {
    PVK_ACCESS_INDIRECT_COMMAND_READ_BIT          = 0x00000001, /**< Draw parameters read by the EE when the chain stops in front of the draw. */
    PVK_ACCESS_INDEX_READ_BIT                     = 0x00000002, /**< Indices read when the draw is recorded, or with the draw parameters for an indirect draw. */
    PVK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT          = 0x00000004, /**< Vertex buffers read by the VIF as the chain runs. */
    PVK_ACCESS_UNIFORM_READ_BIT                   = 0x00000008, /**< Uniform buffers read by the VIF as the chain runs. */
    PVK_ACCESS_SHADER_READ_BIT                    = 0x00000020, /**< A texture sampled through GS TEX0, or a storage buffer read by the VIF ahead of a dispatch; a barrier whose destination has this bit ends with a GS TEXFLUSH. */
    PVK_ACCESS_SHADER_WRITE_BIT                   = 0x00000040, /**< A storage buffer written by a compute, task or mesh shader: back in the buffer before the chain goes past the dispatch or the mesh draw. */
    PVK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT         = 0x00000100, /**< Pixels written through GS FRAME. */
    PVK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT = 0x00000400, /**< Depth written through GS ZBUF. */
    PVK_ACCESS_TRANSFER_READ_BIT                  = 0x00000800, /**< Texels read by pvkCmdCopyImageToBuffer(). */
    PVK_ACCESS_TRANSFER_WRITE_BIT                 = 0x00001000, /**< Texels written by pvkCmdCopyBufferToImage(), buffer bytes written by pvkCmdCopyImageToBuffer(). */
    PVK_ACCESS_HOST_WRITE_BIT                     = 0x00004000, /**< CPU writes to mapped memory; written back at pvkQueueSubmit(). */
    PVK_ACCESS_MEMORY_READ_BIT                    = 0x00008000, /**< Any read. */
    PVK_ACCESS_MEMORY_WRITE_BIT                   = 0x00010000  /**< Any write. */
} PvkAccessFlagBits;
/** @brief Bitmask of PvkAccessFlagBits. */
typedef uint32_t PvkAccessFlags;

/** @brief Flags for pvkCmdPipelineBarrier(). */
typedef enum PvkDependencyFlagBits {
    PVK_DEPENDENCY_BY_REGION_BIT = 0x00000001 /**< The dependency holds per pixel; the GS finishes whole draws, so the barrier is the same. */
} PvkDependencyFlagBits;
/** @brief Bitmask of PvkDependencyFlagBits. */
typedef uint32_t PvkDependencyFlags;

/** @brief Barrier source and destination queue family meaning no ownership transfer. */
#define PVK_QUEUE_FAMILY_IGNORED (~0u)

/** @brief A barrier over all memory. */
typedef struct PvkMemoryBarrier {
    PvkAccessFlags srcAccessMask; /**< Writes made before the barrier. */
    PvkAccessFlags dstAccessMask; /**< Reads and writes made after it. */
} PvkMemoryBarrier;

/** @brief A barrier over a range of a buffer. */
typedef struct PvkBufferMemoryBarrier {
    PvkAccessFlags srcAccessMask;       /**< Writes made before the barrier. */
    PvkAccessFlags dstAccessMask;       /**< Reads and writes made after it. */
    uint32_t       srcQueueFamilyIndex; /**< Family giving the range up, or PVK_QUEUE_FAMILY_IGNORED with dstQueueFamilyIndex for no handover. */
    uint32_t       dstQueueFamilyIndex; /**< Family taking the range over; the command buffer's family must be one of the two. */
    PvkBuffer      buffer;              /**< The buffer. */
    size_t         offset;              /**< First byte of the range. */
    size_t         size;                /**< Bytes from offset, or PVK_WHOLE_SIZE. */
} PvkBufferMemoryBarrier;

/** @brief A barrier over a range of an image's mip levels, with its layout change. */
typedef struct PvkImageMemoryBarrier {
    PvkAccessFlags           srcAccessMask;       /**< Writes made before the barrier. */
    PvkAccessFlags           dstAccessMask;       /**< Reads and writes made after it. */
    PvkImageLayout           oldLayout;           /**< The layout the image is in, or PVK_IMAGE_LAYOUT_UNDEFINED when its contents may be discarded. */
    PvkImageLayout           newLayout;           /**< The layout the image is in after the barrier. */
    uint32_t                 srcQueueFamilyIndex; /**< Family giving the levels up, or PVK_QUEUE_FAMILY_IGNORED with dstQueueFamilyIndex for no handover. */
    uint32_t                 dstQueueFamilyIndex; /**< Family taking the levels over; the command buffer's family must be one of the two. */
    PvkImage                 image;               /**< The image. */
    PvkImageSubresourceRange subresourceRange;    /**< The levels covered. */
} PvkImageMemoryBarrier;

/**
 * @brief Records a barrier: the work recorded after it waits for the work recorded before it.
 *
 * A command buffer is one VIF1 DMA chain, so when the barrier is reached the
 * only work still running is the VU1 program and the GS primitives of the
 * last draw, and the GS texture cache may hold texels of a level that was
 * uploaded or rendered into before. The barrier is a VIF FLUSHE when
 * srcStageMask names only vertex stages (waits for VU1 to end) and a VIF
 * FLUSH otherwise (waits for VU1 to end and the GS to take every primitive
 * and texel), followed by a GS TEXFLUSH when a barrier's dstAccessMask has
 * PVK_ACCESS_SHADER_READ_BIT, so the next sampling draw reads VRAM and not
 * the cache. A barrier taking a resource over from the transfer family
 * (srcQueueFamilyIndex 1) opens with a VIF FLUSHA instead, which also waits
 * for the PATH3 packet the GIF is taking. A layout change and an ownership
 * transfer move no bytes: the GS reads VRAM the same way in every layout and
 * from either path. In a transfer family command buffer the barrier records
 * nothing: the GIF channel carries no VIF codes and the GS takes the copies
 * in order. Must be called outside pvkCmdBeginRendering() /
 * pvkCmdEndRendering().
 *
 * @param cmd The command buffer.
 * @param srcStageMask Stages whose work must have finished.
 * @param dstStageMask Stages whose work waits.
 * @param dependencyFlags PvkDependencyFlagBits ORed together, or 0.
 * @param memoryBarrierCount Number of entries in memoryBarriers.
 * @param memoryBarriers Barriers over all memory.
 * @param bufferMemoryBarrierCount Number of entries in bufferMemoryBarriers.
 * @param bufferMemoryBarriers Barriers over buffer ranges.
 * @param imageMemoryBarrierCount Number of entries in imageMemoryBarriers.
 * @param imageMemoryBarriers Barriers over image level ranges.
 */
void pvkCmdPipelineBarrier(PvkCommandBuffer cmd, PvkPipelineStageFlags srcStageMask, PvkPipelineStageFlags dstStageMask,
                           PvkDependencyFlags dependencyFlags,
                           uint32_t memoryBarrierCount, const PvkMemoryBarrier *memoryBarriers,
                           uint32_t bufferMemoryBarrierCount, const PvkBufferMemoryBarrier *bufferMemoryBarriers,
                           uint32_t imageMemoryBarrierCount, const PvkImageMemoryBarrier *imageMemoryBarriers);

/** @brief One batch of command buffers for pvkQueueSubmit(). */
typedef struct PvkSubmitInfo {
    uint32_t                waitSemaphoreCount;   /**< Number of entries in waitSemaphores and waitDstStageMask, at most 4. */
    const PvkSemaphore     *waitSemaphores;       /**< Semaphores that must be signaled before the first command buffer's chain starts; each is reset by the wait. */
    const PvkPipelineStageFlags *waitDstStageMask; /**< Stage at which each wait takes effect: every stage is the chain's DMA start. */
    uint32_t                commandBufferCount;   /**< Number of entries in commandBuffers; 0 submits only the semaphore operations. */
    const PvkCommandBuffer *commandBuffers;       /**< Primary command buffers, run in order. */
    uint32_t                signalSemaphoreCount; /**< Number of entries in signalSemaphores, at most 4. */
    const PvkSemaphore     *signalSemaphores;     /**< Semaphores signaled when the last command buffer has finished drawing. */
} PvkSubmitInfo;

/**
 * @brief Queues command buffers for the hardware.
 *
 * Writes the CPU cache back to RAM and places each command buffer's DMA
 * chain in the queue's ring of 8. Chains are started in ring order by the
 * DMAC and vblank interrupt handlers, each as soon as the queue's channel
 * (VIF1 for the graphics queue, GIF for the transfer queue) is free and its
 * wait semaphores are signaled, so the GS may still be drawing the chain
 * before it. The call sleeps only while the ring is full. The ring holds
 * 7 chains at a time: a call with more command buffers than the ring has
 * room for queues the ones placed so far and sleeps until their chains
 * finish and free ring entries for the rest. Each chain ends
 * with a GS SIGNAL whose ID names the queue and ring entry; its INTC_GS
 * handler reads the ID back from SIGLBLID, signals the submit's semaphores
 * after the submit's last chain and the fence after the last chain of the
 * call. A batch with no command buffer takes one ring entry too: its waits
 * are consumed and its signals and the fence raised once every earlier
 * entry has finished. A submission without a fence uses one the queue
 * keeps, so it waits for the previous fenceless submission to finish first.
 *
 * The chain of a command buffer stops in front of each indirect draw (see
 * pvkCmdDrawIndirect()) and for every batch of patches of a tessellation
 * draw (see pvkCmdDraw()). This call then reads the draw's commands from
 * their buffer, or cuts the patches, builds the draws and lets the chain go
 * on, so the call returns once the last such draw of its command buffers
 * has been reached.
 *
 * A command buffer recorded without
 * PVK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT may be submitted again
 * without recording again: the call rewrites only the GS SIGNAL at the end
 * of the chain. The recording holds the attachments, the pipelines, the
 * descriptor set bindings, the push constant values and the indices of
 * indexed draws; the contents of uniform, storage and vertex buffers are
 * read when the chain runs, so values written into those buffers before a
 * submit reach the draws of that submit. The attachments being in the
 * recording, a frame that draws into a swapchain image needs one recording
 * per swapchain image.
 *
 * @param queue The queue.
 * @param submitCount Number of entries in submits.
 * @param submits The batches, run in order.
 * @param fence Unsignaled fence not in use by another submission or acquire,
 *              to signal when the last command buffer finishes drawing; or NULL.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED if a command buffer is
 *         secondary, still recording, failed to record, holds no recording
 *         (never recorded, or its pool was reset since), was recorded with
 *         PVK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT and submitted before,
 *         executes a secondary command buffer that was recorded again or
 *         lost its recording since; if a batch has more than 4 semaphores
 *         in a list; if a wait semaphore has no signal
 *         pending or a signal semaphore is signaled or has one pending;
 *         if a command buffer's pool is of another family than the queue;
 *         if an indirect draw's command asks for what the plain draw with
 *         those values would fail on (that draw draws nothing, the rest
 *         of the submission runs); or if the fence is signaled or in use.
 *         PVK_ERROR_OUT_OF_HOST_MEMORY if no EE RAM is left for an
 *         indirect draw's batches.
 */
PvkResult pvkQueueSubmit(PvkQueue queue, uint32_t submitCount, const PvkSubmitInfo *submits, PvkFence fence);

/**
 * @brief Creates a semaphore, unsignaled.
 * @param device The device.
 * @param info Semaphore parameters, or NULL.
 * @param[out] semaphore The new semaphore.
 * @return PVK_SUCCESS or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateSemaphore(PvkDevice device, const PvkSemaphoreCreateInfo *info, PvkSemaphore *semaphore);

/**
 * @brief Destroys a semaphore.
 *
 * Waits until the queue is idle first, since a queued chain or present may still name it.
 *
 * @param device The device.
 * @param semaphore Semaphore to destroy.
 */
void      pvkDestroySemaphore(PvkDevice device, PvkSemaphore semaphore);

/**
 * @brief Creates a fence.
 * @param device The device.
 * @param info Fence parameters, or NULL for an unsignaled fence.
 * @param[out] fence The new fence.
 * @return PVK_SUCCESS or PVK_ERROR_OUT_OF_HOST_MEMORY.
 */
PvkResult pvkCreateFence(PvkDevice device, const PvkFenceCreateInfo *info, PvkFence *fence);

/**
 * @brief Destroys a fence, waiting first if its submission is still running.
 * @param device The device.
 * @param fence Fence to destroy.
 */
void      pvkDestroyFence(PvkDevice device, PvkFence fence);

/**
 * @brief Sets fences back to unsignaled.
 * @param device The device.
 * @param count Number of fences.
 * @param fences The fences; none may be in use by a submission.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED if a fence is in use.
 */
PvkResult pvkResetFences(PvkDevice device, uint32_t count, const PvkFence *fences);

/**
 * @brief Waits until the fences' submissions have finished drawing.
 *
 * The thread sleeps on each pending fence's semaphore until the GS SIGNAL
 * interrupt releases it; a fence that is already signaled costs nothing.
 *
 * @param device The device.
 * @param count Number of fences.
 * @param fences The fences.
 * @return PVK_SUCCESS.
 */
PvkResult pvkWaitForFences(PvkDevice device, uint32_t count, const PvkFence *fences);

/** @} */

/**
 * @defgroup queries Queries
 * @brief Timestamps the GS writes as a command buffer runs, read back after it finishes.
 * @{
 */

/** @brief A pool of query slots. Each slot holds one timestamp and whether the slot has been written. */
typedef struct PvkQueryPool_T *PvkQueryPool;

/** @brief What a query measures. */
typedef enum PvkQueryType {
    PVK_QUERY_TYPE_OCCLUSION           = 0, /**< Pixels that passed the depth test. The GS counts no pixels, so pvkCreateQueryPool() fails with PVK_ERROR_FEATURE_NOT_PRESENT. */
    PVK_QUERY_TYPE_PIPELINE_STATISTICS = 1, /**< Primitive and shader invocation counts. The GS and VU1 count nothing, so pvkCreateQueryPool() fails with PVK_ERROR_FEATURE_NOT_PRESENT. */
    PVK_QUERY_TYPE_TIMESTAMP           = 2  /**< The EE COP0 Count register, read when the GS reaches the pvkCmdWriteTimestamp(). */
} PvkQueryType;

/** @brief Most slots in one query pool: the GS SIGNAL ID carries the slot in 12 bits. */
#define PVK_MAX_QUERIES_PER_POOL 4096
/** @brief Most query pools a device has at once: the GS SIGNAL ID carries the pool's number in 4 bits. */
#define PVK_MAX_QUERY_POOLS 16

/** @brief Parameters for pvkCreateQueryPool(). */
typedef struct PvkQueryPoolCreateInfo {
    uint32_t     flags;              /**< Reserved; 0. */
    PvkQueryType queryType;          /**< PVK_QUERY_TYPE_TIMESTAMP. */
    uint32_t     queryCount;         /**< Slots in the pool, 1 to PVK_MAX_QUERIES_PER_POOL. */
    uint32_t     pipelineStatistics; /**< Reserved; 0. */
} PvkQueryPoolCreateInfo;

/** @brief How pvkGetQueryPoolResults() writes the results. */
typedef enum PvkQueryResultFlagBits {
    PVK_QUERY_RESULT_64_BIT_BIT            = 0x00000001, /**< Each value is a uint64_t; a uint32_t otherwise. */
    PVK_QUERY_RESULT_WAIT_BIT              = 0x00000002, /**< Sleep until every slot asked for has been written. */
    PVK_QUERY_RESULT_WITH_AVAILABILITY_BIT = 0x00000004, /**< After each value, one more of the same size: nonzero when the slot has been written. */
    PVK_QUERY_RESULT_PARTIAL_BIT           = 0x00000008  /**< Not allowed for a timestamp pool, the only kind: pvkGetQueryPoolResults() fails with PVK_ERROR_VALIDATION_FAILED. */
} PvkQueryResultFlagBits;
/** @brief Bitmask of PvkQueryResultFlagBits. */
typedef uint32_t PvkQueryResultFlags;

/**
 * @brief Creates a pool of timestamp slots, all unwritten.
 *
 * The pool takes one of the PVK_MAX_QUERY_POOLS numbers of the device, which
 * the INTC_GS handler finds in a SIGNAL ID.
 *
 * @param device The device.
 * @param info Type and slot count.
 * @param pool Receives the pool.
 * @return PVK_SUCCESS, PVK_ERROR_FEATURE_NOT_PRESENT for a type other than
 *         PVK_QUERY_TYPE_TIMESTAMP, PVK_ERROR_VALIDATION_FAILED for a count
 *         of 0 or above PVK_MAX_QUERIES_PER_POOL, or
 *         PVK_ERROR_OUT_OF_HOST_MEMORY, also when every pool number is taken.
 */
PvkResult pvkCreateQueryPool(PvkDevice device, const PvkQueryPoolCreateInfo *info, PvkQueryPool *pool);

/**
 * @brief Destroys a query pool.
 * @param device The device.
 * @param pool The pool, or NULL; no submitted command buffer may still write to the pool.
 */
void      pvkDestroyQueryPool(PvkDevice device, PvkQueryPool pool);

/**
 * @brief Marks slots unwritten from the CPU, at once.
 * @param device The device.
 * @param pool The pool.
 * @param firstQuery First slot.
 * @param queryCount Slots from firstQuery; the range must lie in the pool.
 */
void      pvkResetQueryPool(PvkDevice device, PvkQueryPool pool, uint32_t firstQuery, uint32_t queryCount);

/**
 * @brief Records a reset: the slots are marked unwritten when the GS reaches this point.
 *
 * A GS SIGNAL whose ID names the pool and the range; the INTC_GS handler
 * clears the slots. A slot must be reset, here or with pvkResetQueryPool(),
 * before each pvkCmdWriteTimestamp() into the slot. Must be called outside
 * pvkCmdBeginRendering() / pvkCmdEndRendering().
 *
 * @param cmd The command buffer, of either queue family.
 * @param pool The pool.
 * @param firstQuery First slot.
 * @param queryCount Slots from firstQuery; the range must lie in the pool.
 */
void      pvkCmdResetQueryPool(PvkCommandBuffer cmd, PvkQueryPool pool, uint32_t firstQuery, uint32_t queryCount);

/**
 * @brief Records a timestamp: the slot takes the time at which the GS reaches this point.
 *
 * A VIF FLUSH (none in a transfer family command buffer), a GS FINISH and a
 * GS SIGNAL whose ID names the pool and slot; the INTC_GS handler reads the
 * EE COP0 Count register when the SIGNAL interrupt fires and stores the
 * count in the slot. The GS has taken every primitive recorded before this
 * point, so every value of @p pipelineStage marks that same point, as every
 * stage of a wait marks the chain's DMA start (see PvkPipelineStageFlagBits).
 * Count runs at the EE clock, PvkPhysicalDeviceLimits::timestampPeriod
 * nanoseconds per tick, and has 32 bits: the difference of two values is
 * right while the two lie less than 2^32 ticks (14.5 s) apart.
 *
 * @param cmd The command buffer, of either queue family; inside or outside a rendering.
 * @param pipelineStage One PvkPipelineStageFlagBits value.
 * @param pool The pool.
 * @param query The slot, below the pool's queryCount.
 */
void      pvkCmdWriteTimestamp(PvkCommandBuffer cmd, PvkPipelineStageFlagBits pipelineStage, PvkQueryPool pool, uint32_t query);

/**
 * @brief Copies slot values out of a pool.
 *
 * Slot firstQuery + i is written at @p data + i × @p stride as a uint32_t,
 * or a uint64_t with PVK_QUERY_RESULT_64_BIT_BIT; with
 * PVK_QUERY_RESULT_WITH_AVAILABILITY_BIT a second value of the same size
 * follows, nonzero when the slot has been written. With
 * PVK_QUERY_RESULT_WAIT_BIT the thread sleeps until every slot in the range
 * has been written, and never wakes for a slot no submitted command buffer
 * writes. Without the bit, an unwritten slot is skipped and the call returns
 * PVK_NOT_READY after writing the slots that are ready.
 *
 * @param device The device.
 * @param pool The pool.
 * @param firstQuery First slot.
 * @param queryCount Slots from firstQuery; the range must lie in the pool.
 * @param dataSize Bytes at @p data; must hold the last slot's values.
 * @param data Where the values go.
 * @param stride Bytes between one slot's values and the next's.
 * @param flags PvkQueryResultFlagBits.
 * @return PVK_SUCCESS, PVK_NOT_READY, or PVK_ERROR_VALIDATION_FAILED for a
 *         range outside the pool, PVK_QUERY_RESULT_PARTIAL_BIT, a @p stride
 *         smaller than the values or a @p dataSize too small.
 */
PvkResult pvkGetQueryPoolResults(PvkDevice device, PvkQueryPool pool, uint32_t firstQuery, uint32_t queryCount,
                                 size_t dataSize, void *data, size_t stride, PvkQueryResultFlags flags);

/** @} */

/**
 * @defgroup helpers Helper functions
 * @brief The steps most applications repeat, each as one call.
 *
 * Implemented in src/ps2vk_lib.c on top of the pvk functions.
 *
 * @anchor paths
 * A path given to a helper or to the GUI library is a file name with its
 * device and is passed to the C library's fopen() unchanged.
 *
 * | Device | Files | Form of the path |
 * | --- | --- | --- |
 * | host: | The folder of the PC the ELF was started from | host:texture.png, host:build/cube_vert.pvs |
 * | cdrom0: | The disc in the PS2's drive (drive number 0, the only one), an ISO 9660 file system | cdrom0:\\TEXTURE.PNG;1, cdrom0:\\DATA\\TEXTURE.PNG;1 |
 *
 * | Part of a cdrom0: path | Rule |
 * | --- | --- |
 * | File and folder names | Upper case, as ISO 9660 stores them. A lower case name is not found. |
 * | ;1 after the file name | The file's version number. ISO 9660 stores a version number with every file name, written after a semicolon, and a disc holds version 1 of each file. The PS2's disc driver also finds the file when ;1 is left out. |
 * | Separator | A backslash or a forward slash. The separator after cdrom0: may be left out. |
 * @{
 */

/**
 * @brief Reads a .pvs file compiled by tools/shaderc into EE RAM and creates a shader module from the file's bytes.
 *
 * Calls pvkCreateShaderModule() with the whole file as pCode and frees the
 * bytes afterwards: the module keeps its own copy of the shader.
 *
 * @param device The device.
 * @param path   File name with its device, see @ref paths.
 * @param[out] module The new shader module; NULL on failure. Destroyed with pvkDestroyShaderModule().
 * @return PVK_SUCCESS; PVK_ERROR_INITIALIZATION_FAILED when the file cannot be
 *         opened or read; PVK_ERROR_INVALID_SHADER for an empty file or bytes
 *         pvkCreateShaderModule() rejects; PVK_ERROR_OUT_OF_HOST_MEMORY; or
 *         PVK_ERROR_VALIDATION_FAILED for a NULL argument. The reason is
 *         printed.
 */
PvkResult pvklLoadShader(PvkDevice device, const char *path, PvkShaderModule *module);

/**
 * @brief Finds the first memory type of pvkGetPhysicalDeviceMemoryProperties() that a resource can take and that has every asked property.
 *
 * Memory type i matches when bit i of memoryTypeBits is set and
 * PvkMemoryType::propertyFlags of type i contains every bit of properties.
 *
 * | properties | Memory type found |
 * | --- | --- |
 * | 0 | The lowest type in memoryTypeBits |
 * | PVK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, PVK_MEMORY_PROPERTY_HOST_COHERENT_BIT or both | 0, EE RAM |
 * | PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | 1, GS VRAM |
 * | PVK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT with either other bit | None |
 *
 * @param physicalDevice  The physical device.
 * @param memoryTypeBits  PvkMemoryRequirements::memoryTypeBits of the buffer or image.
 * @param properties      PvkMemoryPropertyFlagBits the memory type must have.
 * @param[out] memoryTypeIndex The type's index, for PvkMemoryAllocateInfo::memoryTypeIndex; unchanged on failure.
 * @return PVK_SUCCESS; PVK_ERROR_FEATURE_NOT_PRESENT when no type in
 *         memoryTypeBits has the properties; or PVK_ERROR_VALIDATION_FAILED
 *         for a NULL argument. The reason is printed.
 */
PvkResult pvklFindMemoryType(PvkPhysicalDevice physicalDevice, uint32_t memoryTypeBits, uint32_t properties,
                             uint32_t *memoryTypeIndex);

/** @brief A PNG read by pvklLoadImage(): the texels of a texture and, for image formats PVK_FORMAT_T8 and PVK_FORMAT_T4, the texture's color table. */
typedef struct PvklImage {
    uint32_t  width;             /**< Width of the texture in texels. */
    uint32_t  height;            /**< Height of the texture in texels. */
    PvkFormat format;            /**< Image format of the texture. */
    void     *texels;            /**< The texels, top row first, as pvkCmdCopyBufferToImage() reads them: level 0, followed by levels 1 and up after pvklGenerateMipmaps(). Freed by pvklFreeImage(). */
    size_t    texelSize;         /**< Bytes at @c texels. */
    uint32_t  rowBytes;          /**< Bytes of one row of level 0 in @c texels. */
    PvkFormat colorTableFormat;  /**< Color table format; PVK_FORMAT_UNDEFINED when the texture has no color table. */
    uint32_t  colorTableEntries; /**< Width of the color table: 256 or 16 colors; 0 when the texture has no color table. */
    size_t    colorTableSize;    /**< Bytes of @c colorTable in use. */
    uint8_t   colorTable[1024];  /**< The color table, as pvkCmdCopyBufferToImage() reads a color table. */
} PvklImage;

/**
 * @brief Reads a PNG file into EE RAM as the texels of a texture and, for image formats PVK_FORMAT_T8 and PVK_FORMAT_T4, the texture's color table.
 *
 * | Image format, @p format | PNG file it loads | Texels returned | Texel bytes for 256×256 | Color table |
 * | --- | --- | --- | --- | --- |
 * | PVK_FORMAT_CT32 | Any PNG | 4 bytes each: red, green, blue, alpha. PNG alpha 0..255 becomes 0..0x80. | 262144 | Not indexed: none |
 * | PVK_FORMAT_CT24 | Any PNG | 3 bytes each: red, green, blue. PNG alpha is dropped. | 196608 | Not indexed: none |
 * | PVK_FORMAT_CT16 | Any PNG | 2 bytes each: red, green, blue cut to 5 bits each, alpha 1 bit, set for PNG alpha 128..255. | 131072 | Not indexed: none |
 * | PVK_FORMAT_T8 | A 256-color PNG | 1 byte each: the pixel's color number in the PNG, 0..255. | 65536 | Indexed: requires one. Returned with the PNG's 256 colors, in color number order. |
 * | PVK_FORMAT_T4 | A 16-color PNG | 4 bits each, two texels per byte: the pixel's color number in the PNG, 0..15. | 32768 | Indexed: requires one. Returned with the PNG's 16 colors, in color number order. |
 *
 * | Color table format, @p colorTableFormat | Each color of the color table | Bytes for 256 colors | Bytes for 16 colors |
 * | --- | --- | --- | --- |
 * | PVK_FORMAT_CT32 | 4 bytes: red, green, blue, alpha. PNG alpha 0..255 becomes 0..0x80, so every color has its own transparency. | 1024 | 64 |
 * | PVK_FORMAT_CT16 | 2 bytes: red, green, blue cut to 5 bits each, alpha 1 bit, set for PNG alpha 128..255, so a color is opaque or fully transparent. | 512 | 32 |
 * | PVK_FORMAT_UNDEFINED | No color table: for the image formats that are not indexed. | 0 | 0 |
 *
 * An indexed image format with color table format PVK_FORMAT_UNDEFINED
 * fails: an indexed image format requires a color table.
 *
 * A PNG with more than 256 colors does not load as image format
 * PVK_FORMAT_T8 or PVK_FORMAT_T4, and a PNG with more than 16 colors does
 * not load as image format PVK_FORMAT_T4: pvklLoadImage() fails.
 *
 * The PNG's width and height must be powers of two from 8 to 1024. The
 * application links libpng and zlib from ps2sdk-ports (-lpng -lz) after
 * libps2vk.a.
 *
 * @param path             File name with its device, see @ref paths.
 * @param format           Image format of the texture.
 * @param colorTableFormat Color table format: PVK_FORMAT_CT32 or PVK_FORMAT_CT16 for an indexed image format, PVK_FORMAT_UNDEFINED for no color table.
 * @param image            Filled in on success; zeroed on failure. Released with pvklFreeImage().
 * @return PVK_SUCCESS; PVK_ERROR_INITIALIZATION_FAILED when the file cannot be
 *         opened; PVK_ERROR_FORMAT_NOT_SUPPORTED when the file is not a PNG,
 *         its width or height is not a power of two from 8 to 1024, or the
 *         PNG is not one the image format takes;
 *         PVK_ERROR_OUT_OF_HOST_MEMORY; or PVK_ERROR_VALIDATION_FAILED for a
 *         NULL or invalid argument, or an indexed image format with color
 *         table format PVK_FORMAT_UNDEFINED. The reason is printed.
 */
PvkResult pvklLoadImage(const char *path, PvkFormat format, PvkFormat colorTableFormat, PvklImage *image);

/**
 * @brief Frees the texels of an image read by pvklLoadImage() and zeroes the structure.
 *
 * The texels are no longer needed once they are copied into a staging
 * buffer. A NULL @p image or one already freed is ignored.
 */
void pvklFreeImage(PvklImage *image);

/**
 * @brief Computes mip levels 1 and up of an image read by pvklLoadImage() on the EE and appends them to the image's texels.
 *
 * The GS samples mip levels and has no operation that computes one, so the
 * EE computes them. Level n is the image's width and height shifted right
 * by n, and each texel of level n is made from the 2×2 texels of level n − 1
 * that cover it.
 *
 * | Image format | Texel of level n, from the 2×2 texels of level n − 1 |
 * | --- | --- |
 * | PVK_FORMAT_CT32 | Red, green, blue and alpha: each the average of the four, rounded to nearest. |
 * | PVK_FORMAT_CT24 | Red, green and blue: each the average of the four, rounded to nearest. |
 * | PVK_FORMAT_CT16 | Red, green and blue: each the average of the four 5-bit values, rounded to nearest. The alpha bit is set when two or more of the four alpha bits are set. |
 * | PVK_FORMAT_T8 | The four colors are read from the color table and averaged; the texel is the color number, 0..255, of the color in the color table nearest to that average. |
 * | PVK_FORMAT_T4 | The four colors are read from the color table and averaged; the texel is the color number, 0..15, of the color in the color table nearest to that average. |
 *
 * The GS reads every level of a texture through one color table, so the
 * color table is unchanged.
 *
 * | Member of @p image | After pvklGenerateMipmaps() |
 * | --- | --- |
 * | texels | Reallocated: level 0, then level 1, up to level @p mipLevels − 1, back to back. Each level starts at a multiple of 16 bytes. |
 * | texelSize | Bytes of all the levels together. |
 * | width, height, rowBytes | Unchanged: the width, height and row bytes of level 0. |
 * | format, colorTableFormat, colorTableEntries, colorTableSize, colorTable | Unchanged. |
 *
 * | Member of regions[n] | Value |
 * | --- | --- |
 * | bufferOffset | Byte offset of level n in @c texels. |
 * | bufferRowLength, bufferImageHeight | 0 |
 * | imageSubresource | aspectMask PVK_IMAGE_ASPECT_COLOR_BIT, mipLevel n, baseArrayLayer 0, layerCount 1 |
 * | imageOffset | 0, 0, 0 |
 * | imageExtent | width >> n, height >> n, 1 |
 *
 * | Level 0 | Largest @p mipLevels |
 * | --- | --- |
 * | 1024 or 512 on its shorter side | 7, PVK_MAX_MIP_LEVELS |
 * | 256 | 6 |
 * | 128 | 5 |
 * | 64 | 4 |
 * | 32 | 3 |
 * | 16 | 2 |
 * | 8 | 1 |
 *
 * pvklGenerateMipmaps() calls no pvk function. The application creates the
 * image with @p mipLevels in PvkImageCreateInfo::mipLevels, copies
 * @c texelSize bytes of @c texels to the start of a buffer, and passes
 * @p regions with regionCount @p mipLevels to pvkCmdCopyBufferToImage().
 *
 * @param image     An image holding level 0 alone, as pvklLoadImage() returns it; unchanged on failure.
 * @param mipLevels Number of levels in @c texels afterwards, level 0 included: 1 to PVK_MAX_MIP_LEVELS, with the last level at least 8 texels on each side.
 * @param[out] regions An array of @p mipLevels elements; regions[n] is filled in for level n. Unchanged on failure.
 * @return PVK_SUCCESS; PVK_ERROR_OUT_OF_HOST_MEMORY; or
 *         PVK_ERROR_VALIDATION_FAILED for a NULL argument, an image without
 *         texels, an image that already holds more than level 0, an indexed
 *         image format without its color table, @p mipLevels 0 or above
 *         PVK_MAX_MIP_LEVELS, or a last level smaller than 8 texels on a
 *         side. The reason is printed.
 */
PvkResult pvklGenerateMipmaps(PvklImage *image, uint32_t mipLevels, PvkBufferImageCopy *regions);

/** @brief First four bytes of a model file written by tools/meshc: the characters P, V, K, M. */
#define PVKL_MODEL_MAGIC 0x4D4B5650u

/** @brief The model file layout version PvklModelHeader describes. */
#define PVKL_MODEL_VERSION 7

/** @brief Value of an index that names nothing: a mesh without a material or a skin, a material without a texture, a node without a parent. */
#define PVKL_NONE 0xFFFFFFFFu

/** @brief Most vertex attributes of a PvklMesh: one of each PvklAttribute. */
#define PVKL_MAX_MESH_ATTRIBUTES 9

/** @brief Most joints of a PvklMesh: the joint matrices of one draw, 64 bytes each, fill the PVK_MAX_UNIFORM_BYTES of VU1 memory that uniform blocks take. */
#define PVKL_MAX_MESH_JOINTS (PVK_MAX_UNIFORM_BYTES / 64)

/** @brief Size of the buffer a material's, a node's or a clip's name is kept in: a longer glTF name is cut to PVKL_MAX_NAME - 1 characters. */
#define PVKL_MAX_NAME 32

/** @brief A vertex attribute of a model; the value is the shader input location of the attribute. */
typedef enum PvklAttribute {
    PVKL_ATTRIBUTE_POSITION = 0, /**< glTF POSITION: 3 components. */
    PVKL_ATTRIBUTE_NORMAL   = 1, /**< glTF NORMAL: 3 components. */
    PVKL_ATTRIBUTE_TEXCOORD = 2, /**< glTF TEXCOORD_0: 2 components, 0, 0 at the top left texel of the texture. */
    PVKL_ATTRIBUTE_COLOR    = 3, /**< glTF COLOR_0: red, green, blue, alpha; alpha is 1 when the glTF color has 3 components. */
    PVKL_ATTRIBUTE_JOINTS   = 4, /**< glTF JOINTS_0: 4 indices into the mesh's joint list, PvklMesh::jointsOffset; a joint of weight 0 is index 0. */
    PVKL_ATTRIBUTE_WEIGHTS  = 5, /**< glTF WEIGHTS_0: the weight of each of the 4 joints; the 4 weights add up to 1. */
    PVKL_ATTRIBUTE_TANGENT  = 6, /**< glTF TANGENT: the tangent's x, y, z, a unit vector, and w, 1 or -1: the bitangent is cross(normal, tangent) times w. */
    PVKL_ATTRIBUTE_MATERIAL = 7, /**< No glTF attribute: the material's textures read at the vertex. x: red of the occlusion texture; y: green of the metallic-roughness texture, the roughness; z: blue of the metallic-roughness texture, the metallic value. 0 to 1, without the material's factors; 1 for a texture the material lacks. */
    PVKL_ATTRIBUTE_NORMAL_TEXTURE = 8 /**< No glTF attribute: the material's normal texture read at the vertex, scaled by the texture's scale and turned into the mesh's space: 3 components, a unit vector. The vertex's normal when the material has no normal texture. */
} PvklAttribute;

/**
 * @brief One draw of a model: a glTF primitive, with one vertex binding per attribute.
 *
 * Part of the model file. Each attribute is a run of @c vertexCount
 * elements of one format in PvklModel::vertexBuffer, so attribute n is
 * binding n: bindings[n] and attributes[n] go into
 * PvkGraphicsPipelineCreateInfo as they are, and vertexOffsets[n] is the
 * offset pvkCmdBindVertexBuffers() takes for binding n.
 *
 * | Position format | Position of a vertex in the node's space |
 * | --- | --- |
 * | PVK_FORMAT_R32G32B32_SFLOAT | The value the shader reads. @c positionScale is 1, 1, 1 and @c positionOffset is 0, 0, 0. |
 * | An SNORM format | The value the shader reads, -1..1, times @c positionScale plus @c positionOffset: the mesh's bounding box is stored across -1..1 on each axis. |
 * | A UNORM format | The value the shader reads, 0..1, times @c positionScale plus @c positionOffset: the mesh's bounding box is stored across 0..1 on each axis. |
 */
typedef struct PvklMesh {
    PvkPrimitiveTopology    topology;       /**< From the glTF primitive's mode; PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP for a primitive of mode TRIANGLES with indices. */
    uint32_t                material;       /**< Index into PvklModel::materials, or PVKL_NONE. */
    uint32_t                node;           /**< Index into PvklModel::nodes of the node the mesh hangs on. */
    uint32_t                skin;           /**< Index into PvklModel::skins, or PVKL_NONE for a mesh without joints. */
    uint32_t                jointCount;     /**< Joints the mesh's vertices name, at most PVKL_MAX_MESH_JOINTS; 0 for a mesh without a skin. */
    uint32_t                jointsOffset;   /**< Bytes from PvklModel::file to @c jointCount uint32_t: entry p is the index into the skin's joints of the joint a PVKL_ATTRIBUTE_JOINTS value p names. */
    uint32_t                vertexCount;    /**< Vertices of the mesh, at most 65536. */
    uint32_t                indexCount;     /**< Indices of the mesh, for pvkCmdDrawIndexed(); 0 for a mesh without indices, drawn with pvkCmdDraw(). */
    uint32_t                firstIndex;     /**< The mesh's first index in PvklModel::indexBuffer, counted in indices. */
    uint32_t                attributeCount; /**< Attributes of the mesh, and bindings. */
    PvkVertexInputBinding   bindings[PVKL_MAX_MESH_ATTRIBUTES];      /**< Binding n: number n, the stride of attribute n's format, PVK_VERTEX_INPUT_RATE_VERTEX. */
    PvkVertexInputAttribute attributes[PVKL_MAX_MESH_ATTRIBUTES];    /**< Attribute n: location the attribute's PvklAttribute, binding n, the format named to tools/meshc, offset 0. In PvklAttribute order. */
    uint32_t                vertexOffsets[PVKL_MAX_MESH_ATTRIBUTES]; /**< Byte offset of binding n in PvklModel::vertexBuffer, a multiple of 16. */
    float                   positionScale[3];  /**< See the table above. */
    float                   positionOffset[3]; /**< See the table above. */
    float                   roughness;         /**< Mean roughness of the mesh's triangles, the texture times the factor. */
} PvklMesh;

/** @brief A glTF material's alphaMode: what the alpha of the base color stands for. */
typedef enum PvklAlphaMode {
    PVKL_ALPHA_MODE_OPAQUE = 0, /**< The alpha is not used; the mesh is drawn without blending. */
    PVKL_ALPHA_MODE_MASK   = 1, /**< A pixel whose alpha is below PvklMaterial::alphaCutoff is not drawn: an alpha test, GS TEST.ATE. */
    PVKL_ALPHA_MODE_BLEND  = 2  /**< The alpha blends the pixel with the pixel behind: PvkPipelineColorBlendAttachmentState, GS ALPHA. */
} PvklAlphaMode;

/**
 * @brief A glTF material: every property of the glTF 2.0 material without extensions. Part of the model file.
 *
 * The values are the glTF file's, or the glTF default where the file
 * has none. A texture member is an index into PvklModel::textures, or
 * PVKL_NONE for a material without that texture. Every texture is read
 * with PVKL_ATTRIBUTE_TEXCOORD. The application's pipelines and shaders
 * carry the values out: pvklLoadModel() sets no pipeline state.
 *
 * | glTF property | Members | Default |
 * | --- | --- | --- |
 * | pbrMetallicRoughness.baseColorFactor, baseColorTexture | @c baseColorFactor, @c baseColorTexture | 1, 1, 1, 1 |
 * | pbrMetallicRoughness.metallicFactor, roughnessFactor, metallicRoughnessTexture | @c metallicFactor, @c roughnessFactor, @c metallicRoughnessTexture | 1, 1 |
 * | normalTexture and its scale | @c normalTexture, @c normalScale | 1 |
 * | occlusionTexture and its strength | @c occlusionTexture, @c occlusionStrength | 1 |
 * | emissiveFactor, emissiveTexture | @c emissiveFactor, @c emissiveTexture | 0, 0, 0 |
 * | alphaMode, alphaCutoff | @c alphaMode, @c alphaCutoff | PVKL_ALPHA_MODE_OPAQUE, 0.5 |
 * | doubleSided | @c doubleSided | 0 |
 * | name | @c name | Empty |
 */
typedef struct PvklMaterial {
    char          name[PVKL_MAX_NAME];      /**< The glTF name, zero terminated; empty for a material without one. */
    float         baseColorFactor[4];       /**< Red, green, blue, alpha, 0 to 1; multiplied with the base color texture's texel. */
    float         metallicFactor;           /**< 0 to 1; multiplied with the blue of the metallic-roughness texture's texel. */
    float         roughnessFactor;          /**< 0 to 1; multiplied with the green of the metallic-roughness texture's texel. */
    uint32_t      baseColorTexture;         /**< Red, green, blue and alpha of the surface. */
    uint32_t      metallicRoughnessTexture; /**< Roughness in green, metallic in blue. */
    uint32_t      normalTexture;            /**< A normal in tangent space: red, green, blue 0 to 1 stand for x, y, z -1 to 1. Needs PVKL_ATTRIBUTE_TANGENT. */
    float         normalScale;              /**< Multiplied with the x and y of the normal texture's normal. */
    uint32_t      occlusionTexture;         /**< Red: 1 where indirect light reaches the surface, 0 where none does. */
    float         occlusionStrength;        /**< 0 to 1: how much of the occlusion texture's darkening is applied. */
    uint32_t      emissiveTexture;          /**< Red, green, blue of the light the surface gives off. */
    float         emissiveFactor[3];        /**< Red, green, blue; multiplied with the emissive texture's texel. */
    PvklAlphaMode alphaMode;                /**< What the alpha of the base color stands for. */
    float         alphaCutoff;              /**< With PVKL_ALPHA_MODE_MASK: the alpha below which a pixel is not drawn, 0 to 1. */
    uint32_t      doubleSided;              /**< 1: both faces are drawn; 0: back faces are culled. */
} PvklMaterial;

/** @brief A glTF node: a place in the model's hierarchy that meshes hang on and that skins use as joints. Part of the model file. */
typedef struct PvklNode {
    char     name[PVKL_MAX_NAME]; /**< The glTF name, zero terminated; empty for a node without one. */
    uint32_t parent;              /**< Index into PvklModel::nodes, lower than the node's own index, or PVKL_NONE for a root. */
    float    translation[3];      /**< Translation from the parent. */
    float    rotation[4];         /**< Rotation from the parent, a unit quaternion: x, y, z, w. */
    float    scale[3];            /**< Scale from the parent. */
} PvklNode;

/** @brief A glTF skin: the nodes the joint lists of its meshes name, PvklMesh::jointsOffset. Part of the model file. */
typedef struct PvklSkin {
    uint32_t jointCount;         /**< Joints of the skin; any number, as tools/meshc splits a skinned primitive into meshes of at most PVKL_MAX_MESH_JOINTS joints. */
    uint32_t jointsOffset;       /**< Bytes from PvklModel::file to @c jointCount uint32_t: joint j's index into PvklModel::nodes. */
    uint32_t inverseBindOffset;  /**< Bytes from PvklModel::file to @c jointCount matrices of 16 floats, column-major: joint j's inverse bind matrix. */
} PvklSkin;

/** @brief Which member of a PvklNode a PvklChannel animates. */
typedef enum PvklChannelPath {
    PVKL_CHANNEL_PATH_TRANSLATION = 0, /**< PvklNode::translation: 3 floats per key. */
    PVKL_CHANNEL_PATH_ROTATION    = 1, /**< PvklNode::rotation: 4 floats per key. */
    PVKL_CHANNEL_PATH_SCALE       = 2  /**< PvklNode::scale: 3 floats per key. */
} PvklChannelPath;

/** @brief How a PvklChannel's value is found between two keys. */
typedef enum PvklInterpolation {
    PVKL_INTERPOLATION_STEP   = 0, /**< The value of the earlier key. */
    PVKL_INTERPOLATION_LINEAR = 1  /**< A blend of the two keys by time; a rotation is blended along the shorter arc. */
} PvklInterpolation;

/** @brief One animated member of one node in a clip: keys of a time and a value. Part of a clip's range of the model file, read by pvklLoadClip(). */
typedef struct PvklChannel {
    uint32_t          node;          /**< Index into PvklModel::nodes. */
    PvklChannelPath   path;          /**< The member the keys replace. */
    PvklInterpolation interpolation; /**< Between keys. A glTF CUBICSPLINE channel is stored as PVKL_INTERPOLATION_LINEAR without its tangents. */
    uint32_t          keyCount;      /**< Keys of the channel, at least 1. */
    uint32_t          timesOffset;   /**< Bytes from PvklLoadedClip::channels to @c keyCount floats: each key's time in seconds, rising. */
    uint32_t          valuesOffset;  /**< Bytes from PvklLoadedClip::channels to @c keyCount values of 3 or 4 floats, see PvklChannelPath. */
} PvklChannel;

/** @brief A glTF animation as the model file lists it: the name, the duration and where the clip's channels and keys lie in the file. Part of the model file. */
typedef struct PvklClip {
    char     name[PVKL_MAX_NAME]; /**< The glTF name, zero terminated; empty for an animation without one. */
    float    duration;            /**< Time of the clip's last key, in seconds. */
    uint32_t channelCount;        /**< Channels of the clip. */
    uint32_t offset;              /**< Bytes from the start of the file to the clip's range: @c channelCount PvklChannel, then each channel's times and values. */
    uint32_t size;                /**< Bytes of the clip's range, a multiple of 16: the bytes pvklLoadClip() reads into EE RAM. */
} PvklClip;

/** @brief A clip read by pvklLoadClip(): the clip's channels and keys in one block of EE RAM. */
typedef struct PvklLoadedClip {
    float              duration;     /**< PvklClip::duration. */
    uint32_t           channelCount; /**< Elements of @c channels. */
    const PvklChannel *channels;     /**< The start of the block, PvklClip::size bytes: the channels, then the keys their offsets point to. */
} PvklLoadedClip;

/** @brief A texture as the model file stores one. Read by pvklLoadModel(), which fills a PvklTexture from each. */
typedef struct PvklModelTexture {
    uint32_t  width;             /**< PvklTexture::width. */
    uint32_t  height;            /**< PvklTexture::height. */
    uint32_t  sourceWidth;       /**< PvklTexture::sourceWidth. */
    uint32_t  sourceHeight;      /**< PvklTexture::sourceHeight. */
    PvkFormat format;            /**< PvklTexture::format. */
    uint32_t  texelOffset;       /**< Bytes from the start of the file to the texels, top row first, as pvkCmdCopyBufferToImage() reads them. */
    uint32_t  texelSize;         /**< Bytes of texels. */
    PvkFormat colorTableFormat;  /**< PvklTexture::colorTableFormat. */
    uint32_t  colorTableEntries; /**< PvklTexture::colorTableEntries. */
    uint32_t  colorTableOffset;  /**< Bytes from the start of the file to the color table. */
    uint32_t  colorTableSize;    /**< Bytes of color table. */
} PvklModelTexture;

/**
 * @brief The start of a model file written by tools/meshc.
 *
 * | Part of the file | Holds | Where pvklLoadModel() reads the part to |
 * | --- | --- | --- |
 * | Bytes 0 to @c headSize | This header, the PvklMesh, PvklMaterial, PvklModelTexture, PvklNode, PvklSkin and PvklClip arrays, and each skin's data | One block of EE RAM, PvklModel::file |
 * | @c vertexOffset, @c vertexSize bytes | Every mesh's vertex attributes | PvklModel::vertexBuffer |
 * | @c indexOffset, @c indexSize bytes | Every mesh's 16-bit indices | PvklModel::indexBuffer |
 * | After the indices | Each texture's texels and color table | Each PvklTexture's staging buffers |
 * | PvklClip::offset, PvklClip::size bytes, after the textures | Each clip's channels and keys | Not read by pvklLoadModel(); pvklLoadClip() reads one clip into a block of EE RAM, PvklLoadedClip::channels |
 *
 * Every number is little-endian. An offset of an array is in bytes from the
 * start of the file.
 */
typedef struct PvklModelHeader {
    uint32_t magic;          /**< PVKL_MODEL_MAGIC. */
    uint32_t version;        /**< PVKL_MODEL_VERSION. */
    uint32_t headSize;       /**< Bytes of the first part of the file. */
    uint32_t fileSize;       /**< Bytes of the whole file. */
    uint32_t meshCount;      /**< PvklMesh in the file. */
    uint32_t meshOffset;     /**< Offset of the PvklMesh array. */
    uint32_t materialCount;  /**< PvklMaterial in the file. */
    uint32_t materialOffset; /**< Offset of the PvklMaterial array. */
    uint32_t textureCount;   /**< PvklModelTexture in the file. */
    uint32_t textureOffset;  /**< Offset of the PvklModelTexture array. */
    uint32_t nodeCount;      /**< PvklNode in the file. */
    uint32_t nodeOffset;     /**< Offset of the PvklNode array. */
    uint32_t skinCount;      /**< PvklSkin in the file. */
    uint32_t skinOffset;     /**< Offset of the PvklSkin array. */
    uint32_t clipCount;      /**< PvklClip in the file. */
    uint32_t clipOffset;     /**< Offset of the PvklClip array. */
    uint32_t vertexOffset;   /**< Offset of the vertex attributes. */
    uint32_t vertexSize;     /**< Bytes of vertex attributes, a multiple of 16. */
    uint32_t indexOffset;    /**< Offset of the indices. */
    uint32_t indexSize;      /**< Bytes of indices, a multiple of 16; 0 when no mesh has indices. */
} PvklModelHeader;

/** @brief A texture of a loaded model: the image in GS VRAM, the image's view and, for image formats PVK_FORMAT_T8 and PVK_FORMAT_T4, the color table. */
typedef struct PvklTexture {
    uint32_t        width;             /**< Width of the texture in texels: a power of two from 8 to 1024. */
    uint32_t        height;            /**< Height of the texture in texels: a power of two from 8 to 1024. */
    uint32_t        sourceWidth;       /**< Width of the glTF image, which fills the left @c sourceWidth texels of each row. */
    uint32_t        sourceHeight;      /**< Height of the glTF image, which fills the top @c sourceHeight rows. */
    PvkFormat       format;            /**< Image format of the texture. */
    PvkFormat       colorTableFormat;  /**< Color table format; PVK_FORMAT_UNDEFINED when the texture has no color table. */
    uint32_t        colorTableEntries; /**< Width of the color table: 256 or 16 colors; 0 when the texture has no color table. */
    PvkImage        image;             /**< The texture. */
    PvkImageView    view;              /**< A view of level 0 of @c image, for PvkDescriptorImageInfo::imageView. */
    PvkImage        colorTable;        /**< The color table, for PvkDescriptorImageInfo::colorTable; NULL when the texture has no color table. */
    PvkDeviceMemory memory;            /**< GS VRAM of @c image. */
    PvkDeviceMemory colorTableMemory;  /**< GS VRAM of @c colorTable. */
    PvkBuffer       staging;           /**< The texels in EE RAM until pvklFreeModelStaging(). */
    PvkDeviceMemory stagingMemory;     /**< EE RAM of @c staging. */
    PvkBuffer       colorTableStaging; /**< The color table in EE RAM until pvklFreeModelStaging(). */
    PvkDeviceMemory colorTableStagingMemory; /**< EE RAM of @c colorTableStaging. */
    PvkImage        mirrorTables[3];   /**< Three more color tables, of red, green and blue. For the base color texture of a material with PVKL_ALPHA_MODE_OPAQUE, read by PVKL_MATERIAL_PASS_MIRROR: the alpha of a color is 1 minus what the surface mirrors of the channel. For the metal color texture of a material with PVKL_ALPHA_MODE_MASK or PVKL_ALPHA_MODE_BLEND, read by PVKL_MATERIAL_PASS_METAL: the alpha is what the surface mirrors of the channel. NULL for any other texture and for a color table that is not PVK_FORMAT_CT32. */
    PvkDeviceMemory mirrorTableMemory[3];  /**< GS VRAM of @c mirrorTables. */
    PvkBuffer       mirrorTableStaging[3]; /**< The mirror color tables in EE RAM until pvklFreeModelStaging(). */
    PvkDeviceMemory mirrorTableStagingMemory[3]; /**< EE RAM of @c mirrorTableStaging. */
} PvklTexture;

/** @brief A model read by pvklLoadModel(): the vertex buffer, index buffer and textures of a model file, and the file's meshes, materials, nodes, skins and clips. */
typedef struct PvklModel {
    PvkDevice              device;        /**< The device the buffers and textures belong to. */
    const PvklModelHeader *file;          /**< The first PvklModelHeader::headSize bytes of the file, in EE RAM. */
    uint32_t               meshCount;     /**< Elements of @c meshes. */
    const PvklMesh        *meshes;        /**< One per draw. */
    uint32_t               materialCount; /**< Elements of @c materials. */
    const PvklMaterial    *materials;     /**< The glTF materials. */
    uint32_t               textureCount;  /**< Elements of @c textures. */
    PvklTexture           *textures;      /**< The textures the materials name. */
    uint32_t               nodeCount;     /**< Elements of @c nodes. */
    const PvklNode        *nodes;         /**< The glTF nodes, a parent before the parent's children. */
    uint32_t               skinCount;     /**< Elements of @c skins. */
    const PvklSkin        *skins;         /**< The glTF skins. */
    uint32_t               clipCount;     /**< Elements of @c clips. */
    const PvklClip        *clips;         /**< The glTF animations: each clip's name, duration and range of the file. pvklLoadClip() reads a clip's channels and keys. */
    PvkBuffer              vertexBuffer;  /**< Every mesh's vertex attributes, in EE RAM. */
    PvkDeviceMemory        vertexMemory;  /**< EE RAM of @c vertexBuffer. */
    PvkBuffer              indexBuffer;   /**< Every mesh's indices, PVK_INDEX_TYPE_UINT16, in EE RAM; NULL when no mesh has indices. */
    PvkDeviceMemory        indexMemory;   /**< EE RAM of @c indexBuffer. */
} PvklModel;

/**
 * @brief Reads a model file written by tools/meshc and creates the model's vertex buffer, index buffer and textures.
 *
 * tools/meshc runs on the PC and writes the file from a glTF 2.0 file
 * (.gltf or .glb). Each option of tools/meshc names one format. An option
 * left out takes the first format of its row. For a vertex attribute the
 * first format is the largest, which holds any value of the attribute; a
 * smaller format saves EE RAM. For the textures the first format is
 * PVK_FORMAT_T8 with a PVK_FORMAT_CT32 color table, the color table
 * pvklCreateMaterialSet() needs to mirror an environment.
 *
 * tools/meshc converts tangents and every material without an option:
 * no option switches a part of the material on or off.
 *
 * | Part of the glTF file | What tools/meshc writes |
 * | --- | --- |
 * | The occlusion and metallic-roughness textures | PVKL_ATTRIBUTE_MATERIAL at every vertex, PVK_FORMAT_R32G32B32_SFLOAT. The base color texture also takes the textures per texel: red, green and blue times the occlusion and, for an opaque material, alpha = 1 - metallic * (1 - roughness) |
 * | TANGENT of a primitive | PVKL_ATTRIBUTE_TANGENT at every vertex, PVK_FORMAT_R8G8B8A8_SNORM |
 * | The normal texture | PVKL_ATTRIBUTE_NORMAL_TEXTURE at every vertex of a primitive with NORMAL, PVK_FORMAT_R32G32B32_SFLOAT. The base color texture of a material with a normal texture also takes the normal texture's relief: a texel in a groove is darkened and a texel on a ridge brightened |
 * | Roughness | A primitive of triangles becomes up to three meshes, each of the triangles in one third of the roughness range, so a draw can blur the environment by PvklMesh::roughness |
 * | Alpha mode MASK or BLEND | The metallic-roughness texture is replaced by a composite and the occlusion texture by a metal color: the composite's red, green and blue are the base color times the occlusion and the diffuse share; the metal color's are what the surface mirrors, the base color for a metal and 0.04 for a dielectric, times 1 - roughness. For MASK the alpha of both is 1, or 0 where the cutoff drops the texel; for BLEND the composite's alpha is the base color's alpha and the metal color is multiplied by that alpha |
 * | A primitive without a material | glTF's default material, written after the file's materials |
 * | A missing base color texture, or a missing emissive texture with an emissive factor | A white texture in its place; a primitive without TEXCOORD_0 gets the coordinate 0, 0 |
 *
 * | Option of tools/meshc | Names | Formats the option takes, the default first |
 * | --- | --- | --- |
 * | \--position | Vertex format of PVKL_ATTRIBUTE_POSITION | PVK_FORMAT_R32G32B32_SFLOAT, PVK_FORMAT_R16G16B16_SNORM, PVK_FORMAT_R16G16B16_UNORM, PVK_FORMAT_R8G8B8_SNORM, PVK_FORMAT_R8G8B8_UNORM |
 * | \--normal | Vertex format of PVKL_ATTRIBUTE_NORMAL | PVK_FORMAT_R32G32B32_SFLOAT, PVK_FORMAT_R16G16B16_SNORM, PVK_FORMAT_R8G8B8_SNORM |
 * | \--texcoord | Vertex format of PVKL_ATTRIBUTE_TEXCOORD | PVK_FORMAT_R32G32_SFLOAT; PVK_FORMAT_R16G16_UNORM and PVK_FORMAT_R8G8_UNORM for coordinates within 0..1; PVK_FORMAT_R16G16_SNORM and PVK_FORMAT_R8G8_SNORM for coordinates within -1..1 |
 * | \--color | Vertex format of PVKL_ATTRIBUTE_COLOR | PVK_FORMAT_R32G32B32A32_SFLOAT, PVK_FORMAT_R16G16B16A16_UNORM, PVK_FORMAT_R8G8B8A8_UNORM |
 * | \--joints | Vertex format of PVKL_ATTRIBUTE_JOINTS | PVK_FORMAT_R16G16B16A16_USCALED, PVK_FORMAT_R8G8B8A8_USCALED |
 * | \--weights | Vertex format of PVKL_ATTRIBUTE_WEIGHTS | PVK_FORMAT_R32G32B32A32_SFLOAT, PVK_FORMAT_R16G16B16A16_UNORM, PVK_FORMAT_R8G8B8A8_UNORM |
 * | \--image-format | Image format of every texture | PVK_FORMAT_T8, PVK_FORMAT_T4, PVK_FORMAT_CT32, PVK_FORMAT_CT24, PVK_FORMAT_CT16 |
 * | \--color-table-format | Color table format of every texture, with image format PVK_FORMAT_T8 or PVK_FORMAT_T4 | PVK_FORMAT_CT32, PVK_FORMAT_CT16 |
 *
 * A format is written without PVK_FORMAT_. The texels of each image format
 * and the colors of each color table format are laid out as
 * pvklLoadImage() lays them out; with image format PVK_FORMAT_T8 or
 * PVK_FORMAT_T4 tools/meshc numbers the colors. tools/meshc is built with
 * the PC's compiler and links the PC's libpng and zlib (-lpng -lz).
 *
 * | In the glTF file | In the model file |
 * | --- | --- |
 * | A primitive | One PvklMesh; a primitive of triangles, lines or points with more than 65536 vertices becomes several |
 * | Indices of 8, 16 or 32 bits | 16-bit indices |
 * | The vertices of a primitive with indices | Written in the order the indices use them. A vertex is written again when the indices use the vertex far from the vertex's last copy, so the indices of each triangle, line or point lie within the run of vertices one VU1 batch of pvkCmdDrawIndexed() holds. The mesh can hold more vertices than the primitive |
 * | A primitive of mode TRIANGLES with indices | Meshes of PVK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP that hold every triangle with an area once, with the triangle's winding. The strips of a mesh are one run of indices: two strips are joined by repeated indices, which form triangles without area that the GS draws no pixel for. VU1 runs the vertex shader once per index, and a strip takes about one index per triangle where a list takes three. A draw of part of a mesh starts at an even index of the mesh and 2 indices before the end of the part drawn before |
 * | A material | One PvklMaterial with every property of the glTF 2.0 material; the material's extensions are left out |
 * | A material's base color, metallic-roughness, normal, occlusion and emissive textures, PNGs | One texture each in the image format named; a PNG that several materials name is one texture. Image format PVK_FORMAT_T8 keeps up to 256 colors and PVK_FORMAT_T4 up to 16; a PNG with more is reduced to the 256 or 16 colors nearest to its own |
 * | A PNG whose width or height is not a power of two from 8 to 1024 | The texture is widened to the next power of two, the added texels repeat the PNG's last column and row, and the texture coordinates of the meshes with that texture are scaled to the PNG's part. A PNG above 1024 is not converted |
 * | A material whose PNGs fill different parts of their textures once widened | Not converted: the textures of a material are read with one texture coordinate |
 * | A texture that reads TEXCOORD_1 or higher | Read with TEXCOORD_0; tools/meshc prints a warning |
 * | A material with a normal texture on a primitive without TANGENT | Converted without PVKL_ATTRIBUTE_TANGENT; tools/meshc computes the tangents PVKL_ATTRIBUTE_NORMAL_TEXTURE needs from the triangles |
 * | A primitive on a node with a skin | Meshes of at most PVKL_MAX_MESH_JOINTS joints each, as a draw's joint matrices fill the uniform area of VU1 memory: the triangles, lines or points are grouped by the joints their vertices weigh, a strip, fan or line strip turned into a list first. Each mesh lists its joints, PvklMesh::jointsOffset, and its PVKL_ATTRIBUTE_JOINTS values index that list; a joint of weight 0 is index 0. A skin may have any number of joints |
 * | A JPEG texture, a primitive of mode LINE_LOOP, compressed vertices | Not converted |
 * | Other attributes, material extensions (KHR_materials_*, KHR_texture_transform), morph targets, cameras, lights | Left out |
 *
 * pvklLoadModel() reads the first part of the file into one block of EE
 * RAM, the vertex attributes and indices straight into the two buffers,
 * and each texture's texels and color table straight into staging buffers.
 * For each texture the call creates the image and the color table in GS
 * VRAM and the image view. The texels reach GS VRAM with
 * pvklUploadModelTextures(). The clips' channels and keys stay in the
 * file until pvklLoadClip(). The application creates the pipelines, the
 * samplers and the descriptor sets and records the draws.
 *
 * @param physicalDevice The physical device.
 * @param device The device.
 * @param path   File name with its device, see @ref paths.
 * @param[out] model Filled in on success; zeroed on failure. Released with pvklFreeModel().
 * @return PVK_SUCCESS; PVK_ERROR_INITIALIZATION_FAILED when the file cannot be
 *         opened or read; PVK_ERROR_FORMAT_NOT_SUPPORTED when the file is not
 *         a model file of PVKL_MODEL_VERSION or an offset in the file points
 *         outside the file; PVK_ERROR_OUT_OF_HOST_MEMORY;
 *         PVK_ERROR_OUT_OF_DEVICE_MEMORY when GS VRAM cannot hold the
 *         textures; or PVK_ERROR_VALIDATION_FAILED for a NULL argument. The
 *         reason is printed.
 */
PvkResult pvklLoadModel(PvkPhysicalDevice physicalDevice, PvkDevice device, const char *path, PvklModel *model);

/**
 * @brief Records the copy into GS VRAM of every texture of a model.
 *
 * For each texture, records into @p cmd a pvkCmdPipelineBarrier() to
 * PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, a pvkCmdCopyBufferToImage() of the
 * texels (and one of the color table), and a pvkCmdPipelineBarrier() to
 * PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL. The application submits
 * @p cmd; @p cmd must run on the GS before a draw samples a texture of the
 * model.
 *
 * @param model A model read by pvklLoadModel(), before pvklFreeModelStaging().
 * @param cmd A primary command buffer of the graphics queue family that is recording, outside pvkCmdBeginRendering() / pvkCmdEndRendering().
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED for a NULL argument or a
 *         model whose staging buffers are freed.
 */
PvkResult pvklUploadModelTextures(PvklModel *model, PvkCommandBuffer cmd);

/**
 * @brief Frees the staging buffers of a model's textures.
 *
 * The staging buffers hold the texels and color tables in EE RAM for the
 * copies pvklUploadModelTextures() records. The submission that ran those
 * copies must have finished (pvkWaitForFences()). A NULL @p model or one
 * whose staging buffers are already freed is ignored.
 */
void pvklFreeModelStaging(PvklModel *model);

/**
 * @brief Destroys the buffers, images and image views of a model read by pvklLoadModel(), frees their memory and zeroes the structure.
 *
 * No submitted command buffer that draws the model may still be running.
 * A NULL @p model or one already freed is ignored.
 */
void pvklFreeModel(PvklModel *model);

/**
 * @brief Reads one clip's channels and keys from a model file into one block of EE RAM.
 *
 * Only the clip's range of the file, PvklClip::size bytes from
 * PvklClip::offset, is read; the block holds nothing else.
 * pvklFreeClip() frees the block. A clip takes EE RAM from pvklLoadClip()
 * to pvklFreeClip() and none before or after; the model needs none of the
 * clip's bytes in between.
 *
 * @param model A model read by pvklLoadModel().
 * @param path  The file @p model was read from, see @ref paths.
 * @param clip  Index into PvklModel::clips.
 * @param[out] loaded Filled in on success; zeroed on failure. Released with pvklFreeClip().
 * @return PVK_SUCCESS; PVK_ERROR_INITIALIZATION_FAILED when the file cannot be
 *         opened or read; PVK_ERROR_FORMAT_NOT_SUPPORTED when the file's
 *         header differs from PvklModel::file's, or when a channel names a
 *         node outside PvklModel::nodes, has no keys, or has an offset
 *         that points outside the clip's range;
 *         PVK_ERROR_OUT_OF_HOST_MEMORY; or PVK_ERROR_VALIDATION_FAILED for a
 *         NULL argument or @p clip not below PvklModel::clipCount. The
 *         reason is printed.
 */
PvkResult pvklLoadClip(const PvklModel *model, const char *path, uint32_t clip, PvklLoadedClip *loaded);

/**
 * @brief Frees the block of EE RAM of a clip read by pvklLoadClip() and zeroes the structure.
 *
 * A NULL @p loaded or one already freed is ignored.
 */
void pvklFreeClip(PvklLoadedClip *loaded);

/** @brief One node's place relative to the node's parent at one time of a clip, written by pvklSampleAnimation(). */
typedef struct PvklNodePose {
    float translation[3]; /**< Translation from the parent. */
    float rotation[4];    /**< Rotation from the parent, a unit quaternion: x, y, z, w. */
    float scale[3];       /**< Scale from the parent. */
} PvklNodePose;

/**
 * @brief Writes every node's pose at one time of a clip read by pvklLoadClip(): each node's translation, rotation and scale, and each node's world matrix.
 *
 * Each node starts from PvklModel::nodes. Each channel of @p clip then
 * replaces the member PvklChannel::path names with the channel's value at
 * @p time:
 *
 * | PvklChannel::interpolation | Value between two keys |
 * |----------------------------|------------------------|
 * | PVKL_INTERPOLATION_STEP    | The earlier key's |
 * | PVKL_INTERPOLATION_LINEAR  | Translation and scale: blended by time. Rotation: blended along the shorter arc, unit length |
 *
 * Before a channel's first key the first key's value is used, and after the
 * last key the last key's. A @p time below 0, a NaN or an infinity is taken
 * as 0, and one above PvklLoadedClip::duration as the duration; the
 * function keeps no time between calls.
 *
 * A node's world matrix is the node's own matrix, scale then rotation then
 * translation, followed by the parent's world matrix; a root's world matrix
 * is the node's own. The parents are worked out before their children, with
 * math3d's matrix_multiply(). Each matrix is 16 floats, column-major:
 * element [column * 4 + row], the layout math3d's matrix_multiply() takes.
 * The application links math3d, -lmath3d.
 *
 * The function allocates no memory: the application owns @p nodes and
 * @p worldMatrices, one element per node, and keeps one pair per drawn
 * model, since two models drawn from one PvklModel can be at different
 * times of different clips.
 *
 * @param model A model read by pvklLoadModel().
 * @param clip  A clip of @p model read by pvklLoadClip().
 * @param time  Seconds from the start of the clip.
 * @param[out] nodes PvklModel::nodeCount elements: node n's translation, rotation and scale.
 * @param[out] worldMatrices PvklModel::nodeCount matrices, 16-byte aligned, such as an array of math3d's MATRIX: node n's world matrix.
 *
 * A NULL argument, a freed @p clip or a channel naming a node outside
 * PvklModel::nodes writes nothing; the reason is printed.
 */
void pvklSampleAnimation(const PvklModel *model, const PvklLoadedClip *clip, float time, PvklNodePose *nodes,
                         float (*worldMatrices)[16]);

/**
 * @brief Whether a PvklAnimationPlayer's time moves.
 *
 * | State                       | What pvklPlayerUpdate() does |
 * |-----------------------------|------------------------------|
 * | PVKL_PLAYER_STATE_STOPPED   | Sets PvklAnimationPlayer::time and PvklAnimationPlayer::fadeRemaining to 0 and samples at time 0 |
 * | PVKL_PLAYER_STATE_PLAYING   | Advances the time and the fade, then samples |
 * | PVKL_PLAYER_STATE_PAUSED    | Samples at the time as it is; a fade holds where it is |
 */
typedef enum PvklPlayerState {
    PVKL_PLAYER_STATE_STOPPED = 0, /**< At the first frame of the clip. */
    PVKL_PLAYER_STATE_PLAYING = 1, /**< The time advances by each update's elapsed time times PvklAnimationPlayer::speed. */
    PVKL_PLAYER_STATE_PAUSED  = 2  /**< The time holds; also set by pvklPlayerUpdate() when a clip without looping reaches its end. */
} PvklPlayerState;

/**
 * @brief One drawn model's clip and time, advanced by pvklPlayerUpdate().
 *
 * The application owns the structure, fills every member before the first
 * pvklPlayerUpdate() and controls the player by writing the members:
 *
 * | Control | Members the application writes |
 * |---------|-------------------------------|
 * | Play    | @c state = PVKL_PLAYER_STATE_PLAYING |
 * | Pause   | @c state = PVKL_PLAYER_STATE_PAUSED |
 * | Stop    | @c state = PVKL_PLAYER_STATE_STOPPED |
 * | Seek    | @c time |
 * | Speed   | @c speed |
 * | Looping | @c loop |
 * | Change clip at once | @c clip, and @c time for where in the new clip to start |
 * | Change clip with a fade | pvklPlayerCrossfade() |
 *
 * Each drawn model has a player of its own; players can share one
 * PvklLoadedClip.
 */
typedef struct PvklAnimationPlayer {
    const PvklLoadedClip *clip;  /**< A clip read by pvklLoadClip(), kept loaded while the player uses it. */
    PvklPlayerState       state; /**< Whether the time moves. */
    float                 time;  /**< Seconds from the start of the clip, 0 to PvklLoadedClip::duration after each pvklPlayerUpdate(). */
    float                 speed; /**< Seconds of the clip per second of elapsed time: 1 is the clip's own speed, 0.5 half, 2 double; below 0 the clip plays backward. */
    uint32_t              loop;  /**< Nonzero: past an end the time wraps to the other end. 0: the time stops at the end and @c state becomes PVKL_PLAYER_STATE_PAUSED. */
    float                 fadeRemaining; /**< Seconds left of a fade started by pvklPlayerCrossfade(); 0 when no fade is running. */
} PvklAnimationPlayer;

/**
 * @brief Advances a player's time by one frame's elapsed time and writes the pose at the new time with pvklSampleAnimation().
 *
 * With PVKL_PLAYER_STATE_PLAYING, PvklAnimationPlayer::time grows by
 * @p elapsed times PvklAnimationPlayer::speed. A time past
 * PvklLoadedClip::duration, or below 0 when playing backward, wraps by
 * whole durations with PvklAnimationPlayer::loop, so an @p elapsed longer
 * than the clip lands where the clip would be; without looping the time
 * stops at the end it passed and the state becomes
 * PVKL_PLAYER_STATE_PAUSED. A time the application wrote outside 0 to the
 * duration is brought inside in the same way. A clip of duration 0 stays
 * at time 0.
 *
 * While PvklAnimationPlayer::fadeRemaining is above 0, @p nodes holds the
 * pose the previous update wrote, and each update moves that pose toward
 * the clip's pose at the new time by @p elapsed / fadeRemaining of the
 * way, then lowers fadeRemaining by @p elapsed. The fade reaches the clip's
 * pose when fadeRemaining reaches 0, and a pose that started still blends
 * evenly over the fade. The blend is per node: translation and scale by
 * the fraction, rotation along the shorter arc. The world matrices are
 * worked out from the blended @p nodes, as pvklSampleAnimation() works
 * them out. @p elapsed is real time; PvklAnimationPlayer::speed does not
 * change the fade's length.
 *
 * A NaN or an infinity in @p elapsed, PvklAnimationPlayer::speed or
 * PvklAnimationPlayer::time is taken as 0. The function allocates no
 * memory.
 *
 * @param model   A model read by pvklLoadModel().
 * @param player  The drawn model's player; PvklAnimationPlayer::time, @c state and @c fadeRemaining are updated.
 * @param elapsed Seconds since the previous update, such as 1/60 at 60 frames a second.
 * @param[in,out] nodes PvklModel::nodeCount elements, see pvklSampleAnimation(); during a fade, the previous update's pose is read from them.
 * @param[out] worldMatrices PvklModel::nodeCount matrices, 16-byte aligned, see pvklSampleAnimation().
 *
 * A NULL argument, a NULL or freed PvklAnimationPlayer::clip or a state
 * outside PvklPlayerState changes and writes nothing; the reason is printed.
 */
void pvklPlayerUpdate(const PvklModel *model, PvklAnimationPlayer *player, float elapsed, PvklNodePose *nodes,
                      float (*worldMatrices)[16]);

/**
 * @brief Changes a player's clip over a set time: the pose last drawn blends into the new clip's pose by @p duration seconds.
 *
 * Sets PvklAnimationPlayer::clip to @p clip, PvklAnimationPlayer::time to
 * @p time and PvklAnimationPlayer::fadeRemaining to @p duration; the next
 * pvklPlayerUpdate() calls carry out the fade. The old clip is not sampled
 * again: the fade starts from the pose in the @c nodes array the player's
 * updates write. A crossfade during a fade starts from the pose the last
 * update wrote, so the model does not jump. PvklAnimationPlayer::state,
 * @c speed and @c loop are kept; the application writes them for the new
 * clip.
 *
 * A @p duration of 0 or below, a NaN or an infinity changes the clip at
 * once. The player's @c nodes array must hold a pose written by
 * pvklPlayerUpdate() before a fade starts; before the first update,
 * PvklAnimationPlayer::clip is set directly instead.
 *
 * @param player   The drawn model's player.
 * @param clip     A clip read by pvklLoadClip(); may be the clip already playing, to restart it with a fade.
 * @param time     Seconds into @p clip to start from.
 * @param duration Seconds the fade lasts.
 *
 * A NULL @p player, a NULL or freed @p clip changes nothing; the reason is
 * printed.
 */
void pvklPlayerCrossfade(PvklAnimationPlayer *player, const PvklLoadedClip *clip, float time, float duration);

/**
 * @brief Mixes two poses by a weight, node by node, and writes the mixed pose and its world matrices.
 *
 * Each node of @p nodes is @p a's node blended toward @p b's by
 * @p weight: translation and scale by the fraction, rotation along the
 * shorter arc at unit length. A @p weight of 0 writes @p a as it is and 1
 * writes @p b as it is; a weight below 0 is taken as 0, above 1 as 1, and a
 * NaN as 0. The world matrices are worked out from the mixed @p nodes, as
 * pvklSampleAnimation() works them out.
 *
 * @p a and @p b are poses of one model, such as two clips written by
 * pvklSampleAnimation(). Two looping clips of different lengths blend
 * without the feet sliding when both are sampled at the same fraction of
 * their PvklLoadedClip::duration; the application keeps that fraction.
 *
 * @p nodes may be @p a or @p b. The function allocates no memory.
 *
 * @param model  A model read by pvklLoadModel().
 * @param a      PvklModel::nodeCount elements: the pose at weight 0.
 * @param b      PvklModel::nodeCount elements: the pose at weight 1.
 * @param weight 0 to 1: how far from @p a toward @p b.
 * @param[out] nodes PvklModel::nodeCount elements: the mixed pose.
 * @param[out] worldMatrices PvklModel::nodeCount matrices, 16-byte aligned, see pvklSampleAnimation(); may not overlap @p a, @p b or @p nodes.
 *
 * A NULL argument writes nothing; the reason is printed.
 */
void pvklBlendPoses(const PvklModel *model, const PvklNodePose *a, const PvklNodePose *b, float weight, PvklNodePose *nodes,
                    float (*worldMatrices)[16]);

/**
 * @brief One layer of pvklApplyLayers(): a pose and the share of the pose each node takes.
 *
 * The share node n takes is mask[n] times @c weight, each brought to 0 to
 * 1: below 0 is taken as 0, above 1 as 1, and a NaN or an infinity as 0.
 * A share of 0 leaves the node as the layers before left it, 1 replaces
 * the node with the layer's, and a share between blends the node toward
 * the layer's by that share. pvklSetLayerMask() writes a mask by node
 * name.
 */
typedef struct PvklAnimationLayer {
    const PvklNodePose *pose;   /**< PvklModel::nodeCount elements: the layer's pose, such as the nodes a pvklPlayerUpdate() of the layer's own player writes. */
    const float        *mask;   /**< PvklModel::nodeCount elements: the share of the layer node n takes, 0 to 1. */
    float               weight; /**< 0 to 1: multiplies every element of @c mask, so the whole layer fades in or out. */
} PvklAnimationLayer;

/**
 * @brief Writes a base pose with layers over it, in order, and the world matrices of the result.
 *
 * @p nodes starts as @p base. Each layer of @p layers, first to last,
 * then moves each node toward the layer's node by the node's share, see
 * PvklAnimationLayer: translation and scale by the share, rotation along
 * the shorter arc at unit length. A later layer works on what the earlier
 * layers wrote, so where two masks overlap the later layer is on top. The
 * world matrices are worked out from the result, as pvklSampleAnimation()
 * works them out.
 *
 * Each layer has a player of its own, so a layer keeps its own clip, time,
 * looping and fades; the application updates every player with
 * pvklPlayerUpdate(), each with its own @c nodes and @c worldMatrices,
 * before the call.
 *
 * @p nodes may be @p base, but not the PvklAnimationLayer::pose of a layer.
 * The function allocates no memory.
 *
 * @param model      A model read by pvklLoadModel().
 * @param base       PvklModel::nodeCount elements: the pose under every layer.
 * @param layers     @p layerCount layers, in order; may be NULL when @p layerCount is 0.
 * @param layerCount Layers in @p layers; 0 writes @p base as it is.
 * @param[out] nodes PvklModel::nodeCount elements: the result.
 * @param[out] worldMatrices PvklModel::nodeCount matrices, 16-byte aligned, see pvklSampleAnimation(); may not overlap @p base, a layer's pose or @p nodes.
 *
 * A NULL argument, a layer with a NULL PvklAnimationLayer::pose or
 * PvklAnimationLayer::mask, or @p nodes that is a layer's pose writes
 * nothing; the reason is printed.
 */
void pvklApplyLayers(const PvklModel *model, const PvklNodePose *base, const PvklAnimationLayer *layers, uint32_t layerCount,
                     PvklNodePose *nodes, float (*worldMatrices)[16]);

/**
 * @brief Writes one share into a layer's mask for a node and every node under the node, found by the node's glTF name.
 *
 * The node is the first of PvklModel::nodes whose PvklNode::name equals
 * @p nodeName. mask[n] is set to @p weight for that node and for each
 * node whose parent chain reaches that node; every other element of
 * @p mask keeps its value. So a mask cleared to 0 and set from the neck
 * covers the neck and the head, and a second call can lower a part, such
 * as a hand, to another share.
 *
 * @p weight below 0 is taken as 0, above 1 as 1, and a NaN or an infinity
 * as 0.
 *
 * @param model    A model read by pvklLoadModel().
 * @param nodeName The glTF name of the node; an empty name names no node.
 * @param weight   0 to 1: the share the nodes take.
 * @param[in,out] mask PvklModel::nodeCount elements, see PvklAnimationLayer::mask.
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED for a NULL argument
 *         or a name no node has, which leaves @p mask unchanged; the
 *         reason is printed.
 */
PvkResult pvklSetLayerMask(const PvklModel *model, const char *nodeName, float weight, float *mask);

/**
 * @brief Writes the joint matrices of a skinned mesh into mapped uniform buffer memory: each joint's world matrix after the joint's inverse bind matrix.
 *
 * Matrix p is the joint matrix of the joint a PVKL_ATTRIBUTE_JOINTS value
 * p names through the mesh's joint list, PvklMesh::jointsOffset: the
 * joint's inverse bind matrix, PvklSkin::inverseBindOffset, followed by
 * the world matrix of the joint's node from @p worldMatrices, multiplied
 * with math3d's matrix_multiply(). A vertex skinned with these matrices,
 * the sum of each joint's matrix times the position by the joint's weight,
 * lands in the model's space: the matrix of the node the mesh hangs on is
 * not applied, as glTF skins leave that matrix out.
 *
 * | Mesh | Written to @p data |
 * | --- | --- |
 * | A mesh with a skin | PvklMesh::jointCount matrices of 16 floats, column-major, matrix p at byte p * 64: a std140 array of mat4 |
 * | A mesh without a skin | Nothing |
 *
 * tools/meshc gives each mesh at most PVKL_MAX_MESH_JOINTS joints, so one
 * draw's joint matrices fit the PVK_MAX_UNIFORM_BYTES uniform area of VU1
 * memory; a vertex shader declares the block as PVKL_MAX_MESH_JOINTS mat4
 * and reads one per joint index. Each mesh of a skin needs its own buffer
 * range, since a draw sends the uniform blocks to VU1 when the queue runs
 * the command buffer, not when the draw is recorded.
 *
 * The function allocates no memory.
 *
 * @param model A model read by pvklLoadModel().
 * @param mesh  One of PvklModel::meshes.
 * @param worldMatrices PvklModel::nodeCount matrices, 16-byte aligned, written by pvklSampleAnimation(), pvklPlayerUpdate() or pvklBlendPoses().
 * @param[out] data Memory of a uniform buffer mapped by pvkMapMemory(), at the offset of the block: PvklMesh::jointCount * 64 bytes.
 *
 * A NULL argument or a @p mesh outside PvklModel::meshes writes nothing;
 * the reason is printed.
 */
void pvklWriteSkinMatrices(const PvklModel *model, const PvklMesh *mesh, const float (*worldMatrices)[16], void *data);

/**
 * @brief Finds the material of a model by its glTF name.
 *
 * The name is compared with PvklMaterial::name, upper and lower case
 * apart. A glTF name longer than PVKL_MAX_NAME - 1 characters is found by
 * its first PVKL_MAX_NAME - 1 characters. Of several materials with one
 * name, the lowest index is returned.
 *
 * @param model A model read by pvklLoadModel().
 * @param name The glTF name of the material, zero terminated.
 * @return The index into PvklModel::materials, which PvklMesh::material
 *         and pvklCreateMaterialSet() take; PVKL_NONE for a NULL argument
 *         or when no material has the name.
 */
uint32_t pvklFindMaterial(const PvklModel *model, const char *name);

/** @brief One texture of a PvklMaterial. */
typedef enum PvklMaterialTexture {
    PVKL_MATERIAL_TEXTURE_BASE_COLOR         = 0, /**< PvklMaterial::baseColorTexture. */
    PVKL_MATERIAL_TEXTURE_METALLIC_ROUGHNESS = 1, /**< PvklMaterial::metallicRoughnessTexture. */
    PVKL_MATERIAL_TEXTURE_NORMAL             = 2, /**< PvklMaterial::normalTexture. */
    PVKL_MATERIAL_TEXTURE_OCCLUSION          = 3, /**< PvklMaterial::occlusionTexture. */
    PVKL_MATERIAL_TEXTURE_EMISSIVE           = 4  /**< PvklMaterial::emissiveTexture. */
} PvklMaterialTexture;

/** @brief Number of PvklMaterialTexture values. */
#define PVKL_MATERIAL_TEXTURE_COUNT 5

/** @brief Binding of a material set that holds the material's PvklMaterialFactors: a PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER of the vertex stage. */
#define PVKL_MATERIAL_BINDING_FACTORS 5

/** @brief Binding of a material set that holds the application's PvklMaterialFrame: a PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER of the vertex stage. */
#define PVKL_MATERIAL_BINDING_FRAME 6

/** @brief Binding of a material set that holds the environment, a sphere map the application renders: a PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER. */
#define PVKL_MATERIAL_BINDING_ENVIRONMENT 7

/**
 * @brief A material's factors as a shader's uniform block reads them: 48 bytes.
 *
 * | Member | GLSL member of the block |
 * | --- | --- |
 * | @c baseColorFactor | vec4 |
 * | @c emissiveFactor | vec3 |
 * | @c metallicFactor, @c roughnessFactor, @c normalScale, @c occlusionStrength, @c alphaCutoff | float each, in this order |
 */
typedef struct PvklMaterialFactors {
    float baseColorFactor[4]; /**< PvklMaterial::baseColorFactor. */
    float emissiveFactor[3];  /**< PvklMaterial::emissiveFactor. */
    float metallicFactor;     /**< PvklMaterial::metallicFactor. */
    float roughnessFactor;    /**< PvklMaterial::roughnessFactor. */
    float normalScale;        /**< PvklMaterial::normalScale. */
    float occlusionStrength;  /**< PvklMaterial::occlusionStrength. */
    float alphaCutoff;        /**< PvklMaterial::alphaCutoff. */
} PvklMaterialFactors;

/** @brief Descriptor sets pvklCreateMaterialSet() makes of a material with an environment: one for the material and one per color channel. */
#define PVKL_MATERIAL_SET_COUNT 4

/**
 * @brief Parameters for pvklCreateMaterialSet().
 *
 * The environment is a texture the application renders every frame: what
 * surrounds the mesh, as a sphere map seen from the mesh. The image is
 * square, PVK_FORMAT_CT32, created with
 * PVK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT and PVK_IMAGE_USAGE_SAMPLED_BIT.
 *
 * | Part of the sphere map | Contents |
 * | --- | --- |
 * | The texel at (s, u), each -1 to 1 with u up, inside the circle s * s + u * u < 1 | The color seen from the mesh in the direction (2 * s * nz, 2 * u * nz, 2 * nz * nz - 1) of the camera's space, where nz is the square root of 1 - s * s - u * u. The center is the direction to the camera, +z; the rim is the direction away from the camera |
 * | Each mip level | The same surroundings, rendered by the application into that level. A rough mesh mirrors a small level, which the GS stretches into a blurred image |
 */
typedef struct PvklMaterialSetCreateInfo {
    PvkPhysicalDevice      physicalDevice; /**< The device's physical device; its memory types are searched for the factors' EE RAM. */
    PvkDescriptorPool      descriptorPool; /**< Pool the sets are allocated from. */
    PvkDescriptorSetLayout setLayout;      /**< Layout of the sets, with the bindings pvklCreateMaterialSet() lists. */
    PvkSampler             sampler;        /**< Sampler written with every texture of the material. */
    PvkDescriptorBufferInfo frame;         /**< The application's PvklMaterialFrame, written at PVKL_MATERIAL_BINDING_FRAME; a NULL buffer leaves the binding unwritten. */
    PvkImageView           environment;    /**< A view of every level of the environment the material mirrors; NULL makes one set with PVKL_MATERIAL_BINDING_ENVIRONMENT unwritten. */
    uint32_t               environmentLevels; /**< With @c environment: mip levels of the view, at least 1. */
    float                  roughness;      /**< With @c environment: PvklMesh::roughness of the mesh the sets draw, which picks the environment's level. */
    float                  distance;       /**< With @c environment: distance from the camera to the mesh, above 0; the GS picks a level from the distance, which the sampler takes back out. */
} PvklMaterialSetCreateInfo;

/** @brief The descriptor sets made by pvklCreateMaterialSet(). */
typedef struct PvklMaterialSet {
    PvkDescriptorSet sets[PVKL_MATERIAL_SET_COUNT]; /**< The sets, for pvkCmdBindDescriptorSets(). [0] holds the material and the environment. [1], [2] and [3] are made with an environment: the material with the PvklTexture::mirrorTables of red, green and blue. */
    uint32_t         setCount;      /**< Sets made: PVKL_MATERIAL_SET_COUNT with an environment, 1 without. */
    PvkBuffer        factors;       /**< A uniform buffer of one PvklMaterialFactors in EE RAM, written into every set. */
    PvkDeviceMemory  factorsMemory; /**< EE RAM of @c factors. */
    PvkSampler       environmentSampler; /**< The sampler of the environment; NULL without an environment. */
} PvklMaterialSet;
/**
 * @brief Allocates a material's descriptor sets and writes the material's textures and factors, the frame block and the environment into them.
 *
 * | Binding of PvklMaterialSetCreateInfo::setLayout | Descriptor type | What is written |
 * | --- | --- | --- |
 * | A PvklMaterialTexture value, 0 to 4 | PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER | That texture's image view, its color table and PvklMaterialSetCreateInfo::sampler. In sets 1 to 3 the color table of one texture is PvklTexture::mirrorTables of red, green and blue: the base color texture of a material with PVKL_ALPHA_MODE_OPAQUE, the metal color texture, at PVKL_MATERIAL_TEXTURE_OCCLUSION, of the other alpha modes. Left unwritten when the material has no such texture |
 * | PVKL_MATERIAL_BINDING_FACTORS | PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER | A new uniform buffer that holds one PvklMaterialFactors with the material's values |
 * | PVKL_MATERIAL_BINDING_FRAME | PVK_DESCRIPTOR_TYPE_UNIFORM_BUFFER | PvklMaterialSetCreateInfo::frame |
 * | PVKL_MATERIAL_BINDING_ENVIRONMENT | PVK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER | In set 0: PvklMaterialSetCreateInfo::environment and a new sampler, linear between levels, clamped to the edge, mipLodBias PvklMaterialSetCreateInfo::roughness times the last level minus log2 of PvklMaterialSetCreateInfo::distance |
 *
 * PvklMaterialDraw::set names the set each draw of pvklGetMaterialDraws()
 * binds.
 *
 * A draw reads one texture, GS TEX0: the fragment module of the draw's
 * pipeline names the binding the draw samples.
 *
 * @param model    A model read by pvklLoadModel().
 * @param material Index into PvklModel::materials.
 * @param info     The pool, the layout, the sampler, the frame block and the environment.
 * @param[out] set Filled in on success; zeroed on failure. The buffer and the sampler are released with pvklDestroyMaterialSet().
 * @return PVK_SUCCESS; PVK_ERROR_VALIDATION_FAILED for a NULL argument, a
 *         @p material that is no index into PvklModel::materials, an
 *         environment with a distance of 0 or less or with no levels, or
 *         an environment and a material whose base color texture, or
 *         metal color texture for PVKL_ALPHA_MODE_MASK and
 *         PVKL_ALPHA_MODE_BLEND, has no PvklTexture::mirrorTables;
 *         PVK_ERROR_OUT_OF_HOST_MEMORY; or the result of
 *         pvkAllocateDescriptorSets(). The reason is printed.
 */
PvkResult pvklCreateMaterialSet(const PvklModel *model, uint32_t material, const PvklMaterialSetCreateInfo *info,
                                PvklMaterialSet *set);

/**
 * @brief Destroys the uniform buffer and the sampler of the sets made by pvklCreateMaterialSet(), frees the buffer's memory and zeroes the structure.
 *
 * The descriptor set is freed with its pool. No submitted command buffer
 * that draws with the set may still be running. A NULL @p set is ignored.
 *
 * @param device The device.
 * @param set    The set.
 */
void pvklDestroyMaterialSet(PvkDevice device, PvklMaterialSet *set);

/**
 * @brief The passes that draw a mesh with its whole material.
 *
 * The GS reads one texture per draw and runs no program per pixel, so the
 * material is the sum of several draws of the mesh. Each pass has a vertex
 * shader from pvklCreateMaterialShaders(), which weighs the pass per vertex
 * on VU1; the GS multiplies the pass's texture by that weight and blends.
 *
 * | Pass | Texture, PvklMaterialFragment | PvklAttribute locations read | Blend: source, destination factor, op | Depth |
 * | --- | --- | --- | --- | --- |
 * | ENVIRONMENT | The environment, ENVIRONMENT | POSITION, NORMAL_TEXTURE | None | Compare LESS, written |
 * | MIRROR | Base color with a mirror color table, BASE_COLOR | POSITION, TEXCOORD, MATERIAL, NORMAL_TEXTURE | ZERO, ONE_MINUS_SRC_ALPHA, ADD | Compare LESS_OR_EQUAL |
 * | DIFFUSE | Base color, BASE_COLOR | POSITION, TEXCOORD, MATERIAL, NORMAL_TEXTURE | SRC_ALPHA, ONE, ADD | Compare LESS_OR_EQUAL |
 * | EMISSIVE | Emissive, EMISSIVE | POSITION, TEXCOORD | ONE, ONE, ADD | Compare LESS_OR_EQUAL |
 *
 * A material with PVKL_ALPHA_MODE_OPAQUE and an environment is drawn with
 * the four passes above, in that order, MIRROR once per color channel.
 * ENVIRONMENT draws the environment in the direction the surface mirrors,
 * as is. MIRROR multiplies the pixel by what the surface mirrors: the base
 * color times the mirror share for a metal, and Schlick's Fresnel term,
 * cut by roughness and occlusion, for a dielectric. The GS multiplies a
 * color by an alpha only, so MIRROR is drawn three times, each with a
 * colorWriteMask of one of red, green and blue and the set of
 * PvklMaterialSet::sets whose base color texture has the mirror color
 * table of that channel. DIFFUSE adds the base color lit by
 * PvklMaterialFrame::irradiance and the sun of PvklMaterialFrame; the lit
 * color is cut at twice white. EMISSIVE adds the light the surface gives
 * off.
 *
 * pvklLoadModel() makes the mirror color tables, PvklTexture::mirrorTables,
 * of the base color texture of an opaque material, and of the metal color
 * texture of a MASK or BLEND material, whose color table is
 * PVK_FORMAT_CT32. The alpha of a base color texel written by tools/meshc
 * is the diffuse share, 1 - metallic * (1 - roughness), so roughness and
 * metallic split MIRROR and DIFFUSE per pixel.
 *
 * A draw's sampler picks the level of the environment: a mesh mirrors the
 * level that PvklMesh::roughness times the last level names, so a rough
 * mesh mirrors a blurred environment.
 *
 * The other alpha modes use two more passes. LIT reads POSITION,
 * TEXCOORD, MATERIAL and NORMAL_TEXTURE; METAL reads POSITION and
 * TEXCOORD. pvklGetMaterialDraws() lists the draws of a material with
 * their state.
 *
 * | Alpha mode | Draws with an environment, in order: pass, fragment, blend (source, destination factor), depth |
 * | --- | --- |
 * | PVKL_ALPHA_MODE_MASK | DIFFUSE with COMPOSITE_MASK, no blend, compare LESS, written. Once per color channel, compare LESS_OR_EQUAL: METAL with METAL, alpha alone written, then ENVIRONMENT with ENVIRONMENT, DST_ALPHA, ONE. EMISSIVE with EMISSIVE_MASK, ONE, ONE, compare LESS_OR_EQUAL |
 * | PVKL_ALPHA_MODE_BLEND | After every mesh of the other alpha modes, without depth writes and with compare LESS_OR_EQUAL: LIT with COMPOSITE, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; once per color channel, METAL with METAL, alpha alone written, then ENVIRONMENT with ENVIRONMENT, DST_ALPHA, ONE; EMISSIVE with EMISSIVE, ONE, ONE |
 *
 * METAL binds the set of PvklMaterialSet::sets whose metal color texture
 * has the mirror color table of one channel and writes that table's
 * alpha, what the surface mirrors of the channel, into the framebuffer's
 * alpha; the alpha is 0 where a MASK material is cut away. ENVIRONMENT
 * then adds the environment times that alpha, with a colorWriteMask of
 * the channel and set 0. The swapchain image keeps an alpha for the pair:
 * PVK_FORMAT_CT32.
 *
 * The composite and the metal color are the textures tools/meshc writes
 * in place of a MASK or BLEND material's metallic-roughness and occlusion
 * textures. The composite's red, green
 * and blue are the base color times the occlusion and the diffuse share.
 * The metal color's red, green and blue are what the surface mirrors: the
 * base color for a metal, 0.04 for a dielectric, times 1 - roughness.
 * The mirror color tables multiply the metal color by baseColorFactor
 * and, for PVKL_ALPHA_MODE_BLEND, by baseColorFactor's alpha.
 *
 * The ENVIRONMENT, MIRROR, DIFFUSE and LIT vertex shaders have
 * specialization constant 1, a float that multiplies the normal: 1, the
 * default, for front faces; -1 for the back faces of a material with
 * PvklMaterial::doubleSided, which are drawn first by pipelines with
 * PVK_CULL_MODE_FRONT_BIT.
 *
 * For PVKL_ALPHA_MODE_MASK the alpha of the composite, metal color and
 * emissive texels is 1 where the base color's alpha times
 * baseColorFactor's reaches the cutoff and 0 elsewhere; COMPOSITE_MASK
 * discards a fragment whose alpha is below 1/32, METAL_MASK and
 * EMISSIVE_MASK below a half. For PVKL_ALPHA_MODE_BLEND the composite's
 * alpha is the base color's alpha and the metal color is multiplied by
 * that alpha; LIT multiplies the alpha by baseColorFactor's alpha.
 *
 * Every pass reads a set made by pvklCreateMaterialSet(): the
 * PvklMaterialFrame at PVKL_MATERIAL_BINDING_FRAME, the PvklMaterialFactors
 * at PVKL_MATERIAL_BINDING_FACTORS, and the texture at the binding the
 * fragment module names.
 */
typedef enum PvklMaterialPass {
    PVKL_MATERIAL_PASS_ENVIRONMENT = 0, /**< The environment in the direction the surface mirrors, opaque. */
    PVKL_MATERIAL_PASS_MIRROR   = 1, /**< One color channel of the pixel times what the surface mirrors of that channel. */
    PVKL_MATERIAL_PASS_DIFFUSE  = 2, /**< The base color lit by the environment's irradiance and the sun. */
    PVKL_MATERIAL_PASS_EMISSIVE = 3, /**< The light the surface gives off. */
    PVKL_MATERIAL_PASS_LIT      = 4, /**< The composite lit by the environment's irradiance and the sun, its alpha times baseColorFactor's, for alpha mode BLEND. */
    PVKL_MATERIAL_PASS_METAL    = 5  /**< One color channel of what the surface mirrors, as the framebuffer's alpha, for alpha modes MASK and BLEND. */
} PvklMaterialPass;

/** @brief Number of PvklMaterialPass values. */
#define PVKL_MATERIAL_PASS_COUNT 6

/** @brief The fragment modules of pvklCreateMaterialShaders(): each multiplies one texture of a material set by the vertex color. */
typedef enum PvklMaterialFragment {
    PVKL_MATERIAL_FRAGMENT_BASE_COLOR      = 0, /**< Samples binding PVKL_MATERIAL_TEXTURE_BASE_COLOR. */
    PVKL_MATERIAL_FRAGMENT_EMISSIVE        = 1, /**< Samples binding PVKL_MATERIAL_TEXTURE_EMISSIVE. */
    PVKL_MATERIAL_FRAGMENT_ENVIRONMENT     = 2, /**< Samples binding PVKL_MATERIAL_BINDING_ENVIRONMENT. */
    PVKL_MATERIAL_FRAGMENT_COMPOSITE       = 3, /**< Samples binding PVKL_MATERIAL_TEXTURE_METALLIC_ROUGHNESS, the composite of a MASK or BLEND material. */
    PVKL_MATERIAL_FRAGMENT_COMPOSITE_MASK  = 4, /**< COMPOSITE, discarding a fragment whose alpha is below 1/32. */
    PVKL_MATERIAL_FRAGMENT_EMISSIVE_MASK   = 5, /**< EMISSIVE, discarding a fragment whose alpha is below a half. */
    PVKL_MATERIAL_FRAGMENT_METAL           = 6, /**< Samples binding PVKL_MATERIAL_TEXTURE_OCCLUSION, the metal color of a MASK or BLEND material. */
    PVKL_MATERIAL_FRAGMENT_METAL_MASK      = 7  /**< METAL, discarding a fragment whose alpha is below a half. */
} PvklMaterialFragment;

/** @brief Number of PvklMaterialFragment values. */
#define PVKL_MATERIAL_FRAGMENT_COUNT 8

/**
 * @brief The uniform block the material vertex shaders read at PVKL_MATERIAL_BINDING_FRAME.
 *
 * Matrices are column-major: element [column * 4 + row]. The directions are
 * in the mesh's space, so one block serves a mesh until the mesh turns.
 */
typedef struct PvklMaterialFrame {
    float mvp[16];        /**< Projection times view times model. */
    float model[16];      /**< A rotation and a translation: turns the mesh's directions into the camera's. */
    float irradiance[16]; /**< The environment's light on a surface facing n: irradiance times (n, 1) is red, green, blue. */
    float eye[4];         /**< x, y, z: the unit direction to the camera; w: what a dielectric mirrors head on, 0.04. */
    float sun[4];         /**< x, y, z: the unit direction to the sun, a directional light. */
    float sunLight[4];    /**< Red, green, blue: the sun's light on a surface facing the sun, 1 for white, added to the light of @c irradiance; 0 for no sun. An environment texture holds no color above white, so a sun brighter than white is given here. */
} PvklMaterialFrame;

/** @brief Most draws pvklGetMaterialDraws() lists for one material, with or without an environment. */
#define PVKL_MAX_MATERIAL_DRAWS 8

/** @brief One draw of a mesh, listed by pvklGetMaterialDraws(): a material pass and the pipeline state the material's alpha mode gives the pass. */
typedef struct PvklMaterialDraw {
    PvklMaterialPass       pass;                /**< Index of the vertex module of pvklCreateMaterialShaders(). */
    PvklMaterialFragment   fragment;            /**< Index of the fragment module of pvklCreateMaterialShaders(). */
    uint32_t               blendEnable;         /**< PvkPipelineColorBlendAttachmentState::blendEnable. */
    PvkBlendFactor         srcColorBlendFactor; /**< PvkPipelineColorBlendAttachmentState::srcColorBlendFactor; the blend op is PVK_BLEND_OP_ADD. */
    PvkBlendFactor         dstColorBlendFactor; /**< PvkPipelineColorBlendAttachmentState::dstColorBlendFactor. */
    PvkColorComponentFlags colorWriteMask;      /**< PvkPipelineColorBlendAttachmentState::colorWriteMask. */
    uint32_t               depthWriteEnable;    /**< Depth write of the pipeline; the depth test is on. */
    PvkCompareOp           depthCompareOp;      /**< Depth compare of the pipeline. */
    uint32_t               set;                 /**< Index into PvklMaterialSet::sets of the set the draw binds. */
    uint32_t               locationCount;       /**< Vertex attributes the pass reads. */
    uint32_t               locations[4];        /**< The PvklAttribute location of each. */
} PvklMaterialDraw;

/**
 * @brief Lists the draws of a mesh with a material, in order.
 *
 * With an environment the draws are those PvklMaterialPass lists for the
 * material's PvklAlphaMode; PvklMaterialDraw::set names the set of
 * PvklMaterialSet::sets each binds.
 *
 * Without an environment nothing is mirrored and every draw binds
 * PvklMaterialSet::sets[0]: the whole surface, metal too, is the surface's
 * color times the light of PvklMaterialFrame, which the application fills
 * with its own light.
 *
 * | Alpha mode | Draws without an environment, in order: pass, fragment, blend (source, destination factor), depth |
 * | --- | --- |
 * | PVKL_ALPHA_MODE_OPAQUE | DIFFUSE with BASE_COLOR, no blend, compare LESS, written. EMISSIVE with EMISSIVE, ONE, ONE, compare LESS_OR_EQUAL |
 * | PVKL_ALPHA_MODE_MASK | DIFFUSE with COMPOSITE_MASK, no blend, compare LESS, written. DIFFUSE with METAL_MASK, ONE, ONE, compare LESS_OR_EQUAL. EMISSIVE with EMISSIVE_MASK, ONE, ONE, compare LESS_OR_EQUAL |
 * | PVKL_ALPHA_MODE_BLEND | Without depth writes and with compare LESS_OR_EQUAL: LIT with COMPOSITE, SRC_ALPHA, ONE_MINUS_SRC_ALPHA; DIFFUSE with METAL, ONE, ONE; EMISSIVE with EMISSIVE, ONE, ONE |
 *
 * A material
 * without an emissive texture has no PVKL_MATERIAL_PASS_EMISSIVE draw. The
 * meshes with PVKL_ALPHA_MODE_BLEND are drawn after every other mesh. For
 * a material with PvklMaterial::doubleSided the draws are recorded twice:
 * the back faces first, then the front faces.
 *
 * @param material A material of a model read by pvklLoadModel().
 * @param environment The environment of the material's sets, PvklMaterialSetCreateInfo::environment; NULL for none.
 * @param[in,out] drawCount With @p draws NULL, set to the number of draws.
 *        Otherwise the elements in @p draws on entry and the draws written
 *        on return.
 * @param[out] draws The draws, or NULL; PVKL_MAX_MATERIAL_DRAWS elements hold every material's.
 */
void pvklGetMaterialDraws(const PvklMaterial *material, PvkImageView environment, uint32_t *drawCount,
                          PvklMaterialDraw *draws);

/**
 * @brief Computes PvklMaterialFrame::irradiance from the texels of an environment.
 *
 * The texels are one level of the environment's sphere map, read back
 * with pvkCmdCopyImageToBuffer(): @p size rows of @p size
 * PVK_FORMAT_CT32 texels. The light on a surface facing n is the mean of
 * the texels inside the sphere map's circle plus twice their mean along
 * each axis, each texel weighted by the solid angle the texel covers. The
 * matrix is in the camera's space; PvklMaterialFrame::irradiance is this
 * matrix times the mesh's rotation.
 *
 * @param texels @p size * @p size texels of 4 bytes: red, green, blue, alpha.
 * @param size Width and height of the level in texels, above 0.
 * @param[out] irradiance 16 floats, column-major: the matrix times (n, 1) is red, green, blue, 1 for white.
 */
void pvklGetEnvironmentIrradiance(const void *texels, uint32_t size, float *irradiance);

/**
 * @brief Creates the shader modules of the material passes from the programs built into the library.
 *
 * @param device The device.
 * @param[out] vertex PVKL_MATERIAL_PASS_COUNT modules, indexed by PvklMaterialPass; all NULL on failure.
 * @param[out] fragment PVKL_MATERIAL_FRAGMENT_COUNT modules, indexed by PvklMaterialFragment; all NULL on failure.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED for a NULL argument, or the error of pvkCreateShaderModule().
 */
PvkResult pvklCreateMaterialShaders(PvkDevice device, PvkShaderModule *vertex, PvkShaderModule *fragment);

/**
 * @brief Destroys the shader modules of pvklCreateMaterialShaders() and sets them to NULL.
 *
 * @param device The device.
 * @param vertex The PVKL_MATERIAL_PASS_COUNT vertex modules.
 * @param fragment The PVKL_MATERIAL_FRAGMENT_COUNT fragment modules.
 */
void pvklDestroyMaterialShaders(PvkDevice device, PvkShaderModule *vertex, PvkShaderModule *fragment);

/** @brief Binding of set 0 that the skinning vertex shader of pvklCreateSkinShaders() reads the joint matrices from: a uniform buffer of PVKL_MAX_MESH_JOINTS mat4, written by pvklWriteSkinMatrices(). */
#define PVKL_SKIN_BINDING_JOINTS 1

/** @brief The push constants of the skinning vertex shader of pvklCreateSkinShaders(), at offset 0 of the vertex stage: 80 bytes. */
typedef struct PvklSkinPushConstants {
    float mvp[16];  /**< Projection times view times the model's place, column-major: element [column * 4 + row]. Applied after the joint matrices, which leave a vertex in the model's space. */
    float color[4]; /**< Red, green, blue, alpha the texture is multiplied by: 1 leaves the texture as is, such as PvklMaterial::baseColorFactor. */
} PvklSkinPushConstants;

/**
 * @brief Creates the shader modules that draw a skinned mesh with its base color texture, from the programs built into the library.
 *
 * The vertex module moves each vertex by the mesh's joint matrices and
 * passes the texture coordinate on; the fragment module multiplies the
 * texture by PvklSkinPushConstants::color. No light is applied.
 *
 * | Input | Where the shaders read it |
 * | --- | --- |
 * | Position | Vertex attribute location PVKL_ATTRIBUTE_POSITION |
 * | Texture coordinate | Vertex attribute location PVKL_ATTRIBUTE_TEXCOORD |
 * | Joint indices | Vertex attribute location PVKL_ATTRIBUTE_JOINTS: indices into the mesh's joint list |
 * | Joint weights | Vertex attribute location PVKL_ATTRIBUTE_WEIGHTS |
 * | Joint matrices | Set 0, binding PVKL_SKIN_BINDING_JOINTS: a uniform buffer range of PVKL_MAX_MESH_JOINTS * 64 bytes, its first PvklMesh::jointCount matrices written by pvklWriteSkinMatrices(), vertex stage |
 * | Texture | Set 0, binding PVKL_MATERIAL_TEXTURE_BASE_COLOR: a combined image sampler, fragment stage |
 * | Matrix and color | PvklSkinPushConstants, vertex stage, offset 0 |
 *
 * The skinned position is the sum over the 4 joints of the joint's matrix
 * times the position times the joint's weight, followed by
 * PvklSkinPushConstants::mvp. A joint index of PVKL_ATTRIBUTE_JOINTS is
 * taken as a whole number. The joint matrices fill the
 * PVK_MAX_UNIFORM_BYTES uniform area of VU1 memory, so the matrix and the
 * color are push constants.
 *
 * The modules are destroyed with pvkDestroyShaderModule().
 *
 * @param device The device.
 * @param[out] vertex The skinning vertex module; NULL on failure.
 * @param[out] fragment The fragment module; NULL on failure.
 * @return PVK_SUCCESS, PVK_ERROR_VALIDATION_FAILED for a NULL argument, or the error of pvkCreateShaderModule().
 */
PvkResult pvklCreateSkinShaders(PvkDevice device, PvkShaderModule *vertex, PvkShaderModule *fragment);

/**
 * @brief Builds a perspective projection matrix for clip space: y down, depth 0 at the near plane and 1 at the far plane.
 *
 * The camera looks down -z. The matrix is 16 floats, column-major: element
 * [column * 4 + row], the layout math3d's matrix_multiply() takes; the
 * projection is its last argument. math3d's create_view_screen() builds
 * OpenGL's clip space instead, with y up and depth -1 to 1.
 *
 * | Element | Value, f = 1 / tan(fovY / 2) |
 * | --- | --- |
 * | [0] | f / aspect |
 * | [5] | -f |
 * | [10] | zFar / (zNear - zFar) |
 * | [11] | -1 |
 * | [14] | zNear * zFar / (zNear - zFar) |
 * | Others | 0 |
 *
 * @param[out] matrix 16 floats.
 * @param fovY   Vertical field of view in radians, above 0 and below pi.
 * @param aspect Width divided by height of the viewport.
 * @param zNear  Distance to the near plane, above 0.
 * @param zFar   Distance to the far plane, above zNear.
 */
void pvklPerspective(float *matrix, float fovY, float aspect, float zNear, float zFar);

/**
 * @brief Builds a camera's view matrix from where the camera stands, the point the camera looks at and an up direction.
 *
 * The view matrix moves the world so the camera stands at the origin,
 * looking down -z, with +x to its right and +y up: the space
 * pvklPerspective() takes. The matrix is 16 floats, column-major: element
 * [column * 4 + row], the layout math3d's matrix_multiply() takes; the view
 * matrix goes between the model matrix and the projection.
 *
 * | Vector | Value |
 * | --- | --- |
 * | f, forward | normalize(target - eye) |
 * | s, right | normalize(cross(f, up)) |
 * | u, camera up | cross(s, f) |
 *
 * | Element | Value |
 * | --- | --- |
 * | [0], [4], [8] | s.x, s.y, s.z |
 * | [1], [5], [9] | u.x, u.y, u.z |
 * | [2], [6], [10] | -f.x, -f.y, -f.z |
 * | [12], [13], [14] | -dot(s, eye), -dot(u, eye), dot(f, eye) |
 * | [15] | 1 |
 * | Others | 0 |
 *
 * When @p eye equals @p target, or @p up points along target - eye, no
 * camera turn is defined: @p matrix is left unchanged and the reason is
 * printed.
 *
 * @param[out] matrix 16 floats.
 * @param eye    3 floats: x, y, z of the camera's position.
 * @param target 3 floats: x, y, z of the point the camera looks at.
 * @param up     3 floats: the direction that is up on the screen, usually 0, 1, 0; need not be unit length.
 */
void pvklLookAt(float *matrix, const float *eye, const float *target, const float *up);

/** @} */

/**
 * @defgroup gui GUI library
 * @brief A retained-mode GUI: a tree of widgets created once, kept between frames and drawn as GS sprites.
 *
 * Declared here, implemented in tools/rml/ps2vk_rml.c on top of the pvk
 * functions. A context holds the widgets; pvkgEmit() turns the tree into a
 * draw list of quads grouped into batches and pvkgRecord() records the
 * batches into a secondary command buffer, which is replayed every frame
 * and recorded again only after a widget changed.
 *
 * Positions and sizes are framebuffer pixels of the context's width and
 * height, origin at the top left, +y down.
 *
 * A widget's texture is a PNG file named with pvkgSetTexture(). The context
 * reads the file with pvklLoadImage() and keeps one texture per file in GS
 * VRAM; pvkgUploadTextures() records the copy of the texels into GS VRAM.
 *
 * A label's font is a .pvf file named with pvkgSetFont(). The file is made
 * from a TrueType font when the program is built: a rule in the program's
 * Makefile runs tools/fontc, a program for the PC that the ps2vk Makefile
 * builds, and lists the heights the program draws text at. The rule's
 * command is:
 *
 *     fontc font.ttf -o font.pvf size [size ...]
 *
 * | Argument | Meaning |
 * | --- | --- |
 * | font.ttf | The TrueType font. The font must have a glyph for '?'. |
 * | -o font.pvf | The file to write. |
 * | size | A height in pixels, 4 to 256, from the top of the tallest glyph to the bottom of the lowest. 1 to PVKG_MAX_FONT_SIZES sizes. |
 *
 * For each size the file holds the size's line metrics, one record per
 * glyph (the codepoints 0x20 to 0x7E and 0xA0 to 0xFF the font has) and
 * the font's kerning pairs. The glyphs of all sizes are drawn into one
 * PVK_FORMAT_T4 image, the atlas: a texel is how much of the pixel the
 * glyph covers, 0 to 15. The atlas's sides are powers of two, 1024 at most.
 *
 * | Part of a .pvf file | Bytes | Content |
 * | --- | --- | --- |
 * | Header | 20 | "PVKF", version 1, atlas width, atlas height, number of sizes: 5 × uint32_t |
 * | Size, once per size | 24 | Pixel size, ascent, descent, line height: 4 × float. Glyph count, kerning pair count: 2 × uint32_t |
 * | Glyph, once per glyph of the size | 40 | Codepoint: uint32_t. Advance, bearing x, bearing y, width, height, then left, top, right, bottom in atlas texels: 9 × float |
 * | Kerning pair, once per pair of the size | 12 | Left codepoint, right codepoint: 2 × uint32_t. Advance: float |
 * | Atlas | width × height / 2 | The texels, 4 bits each, the texel with the lower x in the low 4 bits of a byte |
 *
 * All numbers are little endian, the byte order of the EE.
 * @{
 */

struct padButtonStatus;

/** @brief A GUI context: the widget tree, its textures, its fonts, its text, its draw list, and the pipelines and vertex buffer the draw list is drawn with. */
typedef struct PvkgContext_T *PvkgContext;

/** @brief Most widgets a context can be created for, the root included. */
#define PVKG_MAX_WIDGETS 4096

/** @brief Most levels of the tree below the root: a child of the root is at depth 1. Layout and emit recurse once per level. */
#define PVKG_MAX_DEPTH 32

/** @brief Size of the buffer a texture's file name is kept in: a path given to pvkgSetTexture() is at most PVKG_MAX_PATH - 1 characters. */
#define PVKG_MAX_PATH 128

/** @brief Size of the longest string a widget keeps, its terminating 0 included: pvkgSetText() keeps the first PVKG_MAX_TEXT - 1 bytes. */
#define PVKG_MAX_TEXT 4096

/** @brief Most glyphs one widget's text is drawn with; the text after them is not drawn. */
#define PVKG_MAX_GLYPHS 2048

/** @brief Most sizes one .pvf font file holds. */
#define PVKG_MAX_FONT_SIZES 8

/**
 * @brief Names one widget of a context.
 *
 * Widget 0 is the root: it covers the whole reference screen, is never
 * drawn, is never destroyed, and is the parent of every widget created
 * without one. Its handle is index 0, generation 1.
 *
 * Every slot of the widget array has a generation, 1 when the slot is first
 * used. pvkgDestroyWidget() adds 1 to the generation and frees the slot for
 * the next pvkgCreateWidget(). A handle names a widget only while the
 * handle's generation is the slot's, so the handle of a destroyed widget
 * names nothing, also after another widget took the slot. Every function
 * given a handle that names nothing does nothing; one that returns a value
 * returns 0.
 */
typedef struct PvkgHandle {
    int32_t  index;      /**< The widget's slot in the context's array, or -1 for no widget. */
    uint32_t generation; /**< The slot's generation when the handle was made. */
} PvkgHandle;

/**
 * @brief The point of a widget that is pinned to the same point of its parent.
 *
 * Layout puts the named point of the parent's rectangle and the same named
 * point of the widget's rectangle on one pixel, then moves the widget by the
 * (x, y) of pvkgSetPos(). With PVKG_ANCHOR_CENTER and (0, 0) the widget is
 * centered in its parent; with PVKG_ANCHOR_BOTTOM_RIGHT and (-10, -10) its
 * bottom-right corner is 10 pixels inside the parent's.
 *
 * The value is row × 3 + column of a 3 × 3 grid, so along x the point is at
 * (value % 3) × 0.5 of the width and along y at (value / 3) × 0.5 of the
 * height.
 */
typedef enum PvkgAnchor {
    PVKG_ANCHOR_TOP_LEFT     = 0, /**< Top-left corners. The value a new widget has. */
    PVKG_ANCHOR_TOP          = 1, /**< Middles of the top edges. */
    PVKG_ANCHOR_TOP_RIGHT    = 2, /**< Top-right corners. */
    PVKG_ANCHOR_LEFT         = 3, /**< Middles of the left edges. */
    PVKG_ANCHOR_CENTER       = 4, /**< Centers. */
    PVKG_ANCHOR_RIGHT        = 5, /**< Middles of the right edges. */
    PVKG_ANCHOR_BOTTOM_LEFT  = 6, /**< Bottom-left corners. */
    PVKG_ANCHOR_BOTTOM       = 7, /**< Middles of the bottom edges. */
    PVKG_ANCHOR_BOTTOM_RIGHT = 8  /**< Bottom-right corners. */
} PvkgAnchor;

/** @brief Where a widget's text sits in the widget's rectangle, left to right. */
typedef enum PvkgAlignH {
    PVKG_ALIGN_LEFT   = 0, /**< The text's left edge on the rectangle's left edge. The value a new panel or image has. */
    PVKG_ALIGN_CENTER = 1, /**< The text's middle on the rectangle's middle. The value a new label or button has. */
    PVKG_ALIGN_RIGHT  = 2  /**< The text's right edge on the rectangle's right edge. */
} PvkgAlignH;

/** @brief Where a widget's text sits in the widget's rectangle, top to bottom. */
typedef enum PvkgAlignV {
    PVKG_ALIGN_TOP    = 0, /**< The first line's top on the rectangle's top edge. The value a new panel or image has. */
    PVKG_ALIGN_MIDDLE = 1, /**< The middle of the lines on the rectangle's middle. The value a new label or button has. */
    PVKG_ALIGN_BOTTOM = 2  /**< The last line's bottom on the rectangle's bottom edge. */
} PvkgAlignV;

/** @brief What happened to a widget. */
typedef enum PvkgEventType {
    PVKG_EVENT_TYPE_CONFIRM = 0, /**< A confirm button was pressed while the widget had the focus and was navigable, see pvkgUpdate(). */
    PVKG_EVENT_TYPE_CANCEL  = 1, /**< A cancel button was pressed. The widget is the one with the focus; with no widget focused it is the root, whose handle has index 0. */
    PVKG_EVENT_TYPE_FOCUS   = 2  /**< The widget got the focus, from pvkgUpdate() or from pvkgSetFocus(). Taking the focus away raises no event. */
} PvkgEventType;

/** @brief One event of a context's queue, read with pvkgPopEvent(). */
typedef struct PvkgEvent {
    PvkgEventType type;   /**< What happened. */
    PvkgHandle    widget; /**< The widget the event is for. The handle names no widget when the widget was destroyed after the event was raised. */
} PvkgEvent;

/** @brief A widget's rectangle after layout, in framebuffer pixels. */
typedef struct PvkgRect {
    float x0; /**< Left edge. */
    float y0; /**< Top edge. */
    float x1; /**< Right edge. */
    float y1; /**< Bottom edge. */
} PvkgRect;

/** @brief What a widget is. */
typedef enum PvkgWidgetKind {
    PVKG_WIDGET_KIND_PANEL = 0, /**< A rectangle filled with the widget's color or, when the widget has a texture, with the texture multiplied by the widget's color. */
    PVKG_WIDGET_KIND_LABEL = 1, /**< The widget's text in the widget's font and color, see pvkgSetText(). A label has no background: without text or without a font the widget draws nothing. */
    PVKG_WIDGET_KIND_IMAGE = 2, /**< A rectangle filled with the widget's texture multiplied by the widget's color. Without a texture the widget draws nothing. */
    PVKG_WIDGET_KIND_BUTTON = 3 /**< A panel that starts focusable, see pvkgSetFocus(), and with its text centered. */
} PvkgWidgetKind;

/** @brief What the GS does with a quad of the draw list. */
typedef enum PvkgQuadKind {
    PVKG_QUAD_KIND_SOLID   = 0, /**< An untextured sprite in the quad's color. */
    PVKG_QUAD_KIND_TEXTURE = 1, /**< A textured sprite: each texel multiplied by the quad's color (GS TEX0.TFX = MODULATE, TCC = 1). */
    PVKG_QUAD_KIND_GLYPH   = 2  /**< One glyph of a font's atlas: a sprite in the quad's color, its alpha multiplied by the glyph's coverage of each pixel. */
} PvkgQuadKind;

/** @brief One rectangle of the draw list, in framebuffer pixels. */
typedef struct PvkgQuad {
    float        x0;        /**< Left edge. */
    float        y0;        /**< Top edge. */
    float        x1;        /**< Right edge; the GS draws up to, not including, the pixel there. */
    float        y1;        /**< Bottom edge; the GS draws up to, not including, the line there. */
    float        u0;        /**< Texture coordinate at the left edge, in texels. Not read for PVKG_QUAD_KIND_SOLID. */
    float        v0;        /**< Texture coordinate at the top edge, in texels. */
    float        u1;        /**< Texture coordinate at the right edge, in texels: the texture's width for a whole texture. */
    float        v1;        /**< Texture coordinate at the bottom edge, in texels: the texture's height for a whole texture. */
    float        rgba[4];   /**< Red, green, blue, alpha, each 0 to 1. */
    PvkgQuadKind kind;      /**< How the quad is drawn. */
    int32_t      textureId; /**< PVKG_QUAD_KIND_TEXTURE: number of the context's texture the quad samples, counted from 0 in the order the textures were loaded. PVKG_QUAD_KIND_GLYPH: number of the context's font, counted the same way. -1 for PVKG_QUAD_KIND_SOLID. */
} PvkgQuad;

/**
 * @brief A run of quads drawn by one pvkCmdDraw().
 *
 * Quads next to each other in the draw list that have the same kind, the
 * same texture and the same color form one batch. Only neighbors merge, so
 * the drawing order never changes.
 */
typedef struct PvkgBatch {
    uint32_t     first;     /**< Index of the batch's first quad in PvkgDrawList::quads. */
    uint32_t     count;     /**< Number of quads in the batch. */
    PvkgQuadKind kind;      /**< Kind of every quad in the batch. */
    int32_t      textureId; /**< Texture of every quad in the batch. */
    float        rgba[4];   /**< Color of every quad in the batch. */
} PvkgBatch;

/**
 * @brief The quads of one pvkgEmit(), in the order they are drawn, and their batches.
 *
 * Back to front: the tree walked depth first, a parent before its children
 * and the children of one parent in the order they were created.
 */
typedef struct PvkgDrawList {
    const PvkgQuad  *quads;      /**< The quads; owned by the context, overwritten by the next pvkgEmit(). */
    uint32_t         quadCount;  /**< Number of entries in quads. */
    const PvkgBatch *batches;    /**< The batches, covering every quad once, in order; owned by the context. */
    uint32_t         batchCount; /**< Number of entries in batches. */
} PvkgDrawList;

/**
 * @brief Parameters for pvkgCreateContext().
 *
 * width and height are the reference space every widget is placed in: the
 * extent of the swapchain the GUI is drawn into, for example 640 × 448. The
 * two attachment formats are those of the pvkCmdBeginRendering() the GUI's
 * command buffer is executed in; the GUI neither tests nor writes depth or
 * stencil.
 */
typedef struct PvkgContextCreateInfo {
    PvkPhysicalDevice physicalDevice;          /**< The device's physical device; its memory types are searched for the vertex buffer's EE RAM. */
    uint32_t          width;                   /**< Width of the reference space in pixels. */
    uint32_t          height;                  /**< Height of the reference space in pixels. */
    uint32_t          maxWidgets;              /**< Size of the widget array, the root included: 2 to PVKG_MAX_WIDGETS. */
    uint32_t          maxQuads;                /**< Most quads one draw list holds; 0 = maxWidgets. The vertex buffer takes 96 bytes of EE RAM per quad. */
    uint32_t          maxEvents;               /**< Most events the queue holds between two drains with pvkgPopEvent(), 12 bytes of EE RAM each. An event raised while the queue is full is dropped and a line is printed. 0: no event is queued. */
    uint32_t          confirmButtons;          /**< The buttons that confirm: libpad PAD_ bits, such as PAD_CROSS; any one of them pressed counts. 0: no button confirms. */
    uint32_t          cancelButtons;           /**< The buttons that cancel: libpad PAD_ bits, such as PAD_CIRCLE; any one of them pressed counts. 0: no button cancels. */
    uint32_t          maxFonts;                /**< Most fonts the context holds: the number of different files pvkgSetFont() can load. 0: the context holds no font. */
    uint32_t          textPoolSize;            /**< Bytes of EE RAM for the strings of all widgets together, each string taking its length plus 1. 0: no widget has text. */
    uint32_t          maxTextures;             /**< Most textures the context holds: the number of different files pvkgSetTexture() can load. 0: the context holds no texture. */
    PvkFormat         depthAttachmentFormat;   /**< Format of the depth attachment the GUI is drawn with, or PVK_FORMAT_UNDEFINED for none. */
    PvkFormat         stencilAttachmentFormat; /**< Format of the stencil attachment the GUI is drawn with, or PVK_FORMAT_UNDEFINED for none. */
} PvkgContextCreateInfo;

/**
 * @brief Creates a GUI context holding only the root widget.
 *
 * Allocates the widget array, the quad array and the texture array in EE
 * RAM, a vertex buffer of 2 vertices per quad, and two pipelines that draw
 * PVK_PRIMITIVE_TOPOLOGY_SPRITE_LIST with source-alpha blending, no depth
 * test and no depth write: one for PVKG_QUAD_KIND_SOLID and one for
 * PVKG_QUAD_KIND_TEXTURE. The pipelines' shaders are built into the
 * library. Textures are read through one sampler: nearest filtering,
 * clamp to edge, unnormalizedCoordinates.
 *
 * @param device The device.
 * @param info Reference space, array sizes and attachment formats.
 * @param[out] context The new context.
 * @return PVK_SUCCESS; PVK_ERROR_VALIDATION_FAILED for a zero width or
 *         height or a maxWidgets outside 2 to PVKG_MAX_WIDGETS;
 *         PVK_ERROR_OUT_OF_HOST_MEMORY; or what creating the pipeline or
 *         the vertex buffer returned.
 */
PvkResult pvkgCreateContext(PvkDevice device, const PvkgContextCreateInfo *info, PvkgContext *context);

/**
 * @brief Destroys a context, its widgets, its textures, its pipelines and its vertex buffer.
 * @param device The device.
 * @param context The context, or NULL; no submitted command buffer may still run a command buffer pvkgRecord() recorded from the context.
 */
void pvkgDestroyContext(PvkDevice device, PvkgContext context);

/**
 * @brief Creates a widget as the last child of a parent.
 *
 * The new widget is anchored at its parent's top-left corner with no
 * offset, 100 × 100 pixels, opaque white, with no texture, no text, no
 * font and a font size of 32. Its focus color, text color and focus text
 * color are opaque white; it is enabled, and focusable only when it is a
 * button. It is drawn after its parent and after the children its parent
 * already has, so on top of them.
 *
 * @param context The context.
 * @param kind What the widget is.
 * @param parent The parent; a handle that names no widget makes the widget a child of the root.
 * @return The widget's handle, or a handle with index -1 when no slot of the
 *         widget array is free or the widget would be deeper than
 *         PVKG_MAX_DEPTH.
 */
PvkgHandle pvkgCreateWidget(PvkgContext context, PvkgWidgetKind kind, PvkgHandle parent);

/**
 * @brief Destroys a widget and every widget below it in the tree.
 *
 * Each destroyed widget's slot is freed and its handles go stale, see
 * PvkgHandle. The slot freed last is the first one pvkgCreateWidget() takes
 * again.
 *
 * @param context The context.
 * @param widget The widget; the root is not destroyed.
 */
void pvkgDestroyWidget(PvkgContext context, PvkgHandle widget);

/**
 * @brief Tells whether a handle still names a widget.
 * @param context The context.
 * @param widget The handle.
 * @return 1 when the handle names a widget, 0 when the widget was destroyed or the handle never named one.
 */
int pvkgWidgetAlive(PvkgContext context, PvkgHandle widget);

/**
 * @brief Sets the point of a widget that is pinned to its parent. Marks the layout dirty.
 * @param context The context.
 * @param widget The widget.
 * @param anchor The point; a value that is no PvkgAnchor changes nothing.
 */
void pvkgSetAnchor(PvkgContext context, PvkgHandle widget, PvkgAnchor anchor);

/**
 * @brief Sets how far a widget is moved from the place its anchor gives it. Marks the layout dirty.
 * @param context The context.
 * @param widget The widget.
 * @param x Pixels to the right; negative moves left.
 * @param y Pixels down; negative moves up.
 */
void pvkgSetPos(PvkgContext context, PvkgHandle widget, float x, float y);

/**
 * @brief Sets a widget's size. Marks the layout dirty.
 * @param context The context.
 * @param widget The widget.
 * @param width Width in pixels; a widget with no width draws nothing.
 * @param height Height in pixels; a widget with no height draws nothing.
 */
void pvkgSetSize(PvkgContext context, PvkgHandle widget, float width, float height);

/**
 * @brief Works out every widget's rectangle, if the layout is dirty.
 *
 * Walks the tree from the root, whose rectangle is the reference space, and
 * places each widget against its parent's rectangle as PvkgAnchor
 * describes. pvkgCreateWidget(), pvkgDestroyWidget(), pvkgSetAnchor(),
 * pvkgSetPos() and pvkgSetSize() mark the layout dirty; with a clean layout
 * the call does nothing. pvkgGetRect(), pvkgEmit() and pvkgRecord() call
 * it themselves.
 *
 * @param context The context.
 */
void pvkgSolveLayout(PvkgContext context);

/**
 * @brief Returns a widget's rectangle, solving the layout first if it is dirty.
 * @param context The context.
 * @param widget The widget.
 * @return The rectangle; all zeros for a handle that names no widget.
 */
PvkgRect pvkgGetRect(PvkgContext context, PvkgHandle widget);

/**
 * @brief Shows or hides a widget.
 *
 * pvkgEmit() skips a hidden widget and every widget below it in the tree,
 * whatever their own flags say. The layout still places hidden widgets.
 *
 * @param context The context.
 * @param widget The widget.
 * @param visible Nonzero to show, 0 to hide. A new widget is shown.
 */
void pvkgSetVisible(PvkgContext context, PvkgHandle widget, int visible);

/**
 * @brief Returns a widget's own visible flag.
 * @param context The context.
 * @param widget The widget.
 * @return 1 when the widget's flag is set, also when a hidden parent keeps the widget off the screen; 0 when the flag is clear or the handle names no widget.
 */
int pvkgGetVisible(PvkgContext context, PvkgHandle widget);

/**
 * @brief Sets a widget's color: a panel's fill, the color a widget's texture is multiplied by, or the color of a label's text.
 * @param context The context.
 * @param widget The widget.
 * @param r Red, 0 to 1.
 * @param g Green, 0 to 1.
 * @param b Blue, 0 to 1.
 * @param a Alpha, 0 to 1: how much of the color replaces the pixels behind the widget. A panel with alpha 0 and no texture draws nothing.
 */
void pvkgSetColor(PvkgContext context, PvkgHandle widget, float r, float g, float b, float a);

/**
 * @brief Gives a widget the texture of a PNG file, or takes the widget's texture away.
 *
 * The context keeps one texture for each different combination of @p path,
 * @p format and @p colorTableFormat. The first call with a combination
 * reads the file with pvklLoadImage(), creates the texture's image in GS
 * VRAM (and, for image formats PVK_FORMAT_T8 and PVK_FORMAT_T4, the color
 * table's image), and keeps the texels in EE RAM until
 * pvkgUploadTextures() has recorded their copy. A later call with the same
 * combination, for any widget, uses the texture the context already holds.
 * A texture stays in GS VRAM until pvkgDestroyContext().
 *
 * | Widget | With a texture | Without a texture, or before pvkgUploadTextures() recorded the texture's copy |
 * | --- | --- | --- |
 * | PVKG_WIDGET_KIND_PANEL | The texture stretched over the widget's rectangle, each texel multiplied by the widget's color. | The widget's color. |
 * | PVKG_WIDGET_KIND_IMAGE | The texture stretched over the widget's rectangle, each texel multiplied by the widget's color. | Nothing. |
 *
 * The GS reads the nearest texel. Texel alpha and the alpha of the widget's
 * color are multiplied, so a texel with alpha 0 leaves the pixels behind
 * the widget unchanged. The GS multiplies as texel × color / 0x80, so the
 * red, green and blue of the widget's color reach the GS as 0 to 0x80: a
 * color of 1 leaves a texel as the file has it, and no color makes a texel
 * brighter.
 *
 * When the file does not load, the context already holds
 * PvkgContextCreateInfo::maxTextures textures, or GS VRAM or EE RAM runs
 * out, the call prints the reason and the widget is left without a
 * texture.
 *
 * @param context The context.
 * @param widget The widget.
 * @param path File name with its device, see @ref paths, at most PVKG_MAX_PATH - 1 characters; NULL or an empty string takes the widget's texture away.
 * @param format Image format of the texture, see pvklLoadImage().
 * @param colorTableFormat Color table format, see pvklLoadImage().
 */
void pvkgSetTexture(PvkgContext context, PvkgHandle widget, const char *path, PvkFormat format, PvkFormat colorTableFormat);

/**
 * @brief Sets the border of a widget's texture that keeps its size when the widget is larger or smaller than the texture.
 *
 * With a border above 0, pvkgEmit() cuts the widget's rectangle and the
 * widget's texture into a grid of 3 × 3 cells and adds one quad per cell:
 *
 * | Cells | Widget pixels | Texels |
 * | --- | --- | --- |
 * | 4 corners | @p slice wide, @p slice high | @p slice wide, @p slice high: drawn texel for pixel |
 * | Top and bottom edge | The width between the corners, @p slice high | The texture's width less 2 × @p slice, @p slice high: stretched along x only |
 * | Left and right edge | @p slice wide, the height between the corners | @p slice wide, the texture's height less 2 × @p slice: stretched along y only |
 * | Middle | The width and the height between the corners | The texels inside the border: stretched along x and y |
 *
 * Along x the border is at most half the widget's width and at most half
 * the texture's width; along y at most half of the two heights. A cell
 * that is left with no width or no height adds no quad, so a widget takes
 * up to 9 quads of PvkgContextCreateInfo::maxQuads. All quads of one
 * widget have one texture and one color and draw as one batch.
 *
 * The border has no effect on a widget without a texture.
 *
 * @param context The context.
 * @param widget The widget.
 * @param slice The border in pixels of the widget and texels of the texture; 0, the value a new widget has, or less for no border: the whole texture stretched over the widget.
 */
void pvkgSetSlice(PvkgContext context, PvkgHandle widget, float slice);

/**
 * @brief Sets a widget's text.
 *
 * The string is copied into the context's text pool, see
 * PvkgContextCreateInfo::textPoolSize. When the pool has no room for the
 * string, the call prints that and the widget keeps the text it had.
 *
 * A widget with text and a font draws the text, one quad per glyph, all
 * in one batch.
 *
 * | Kind | Text | Color of the text | Color of the text while the widget has the focus |
 * | --- | --- | --- | --- |
 * | PVKG_WIDGET_KIND_LABEL | Drawn | pvkgSetColor() | pvkgSetFocusColor() |
 * | PVKG_WIDGET_KIND_PANEL, PVKG_WIDGET_KIND_BUTTON | Drawn over the widget's background | pvkgSetTextColor() | pvkgSetFocusTextColor() |
 * | PVKG_WIDGET_KIND_IMAGE | Kept and not drawn | | |
 *
 * | Byte of the string | Drawn as |
 * | --- | --- |
 * | 0x20 to 0x7E | The glyph of that codepoint. A space draws nothing and moves on by the space's advance. |
 * | UTF-8 of codepoints 0xA0 to 0xFF | The glyph of that codepoint. |
 * | 0x0A (newline) | Nothing: the next glyph starts the next line. |
 * | Any other byte (a tab included), any other codepoint, or a codepoint the font has no glyph for | The glyph of '?'. |
 *
 * | Step of the layout | Rule |
 * | --- | --- |
 * | Size | The size of the font file nearest to pvkgSetFontSize(), the smaller of two equally near. Glyphs are drawn texel for pixel, never scaled. |
 * | Line | Glyphs follow each other by their advance plus the kerning of each pair; a line is the size's line height tall. |
 * | Wrap | With pvkgSetWrap(), a word that would pass the rectangle's width starts the next line; spaces at the start of a wrapped line are dropped; a word wider than the rectangle breaks between two glyphs. |
 * | Block | The lines form a block as wide as the widest line. pvkgSetAlign() places the block in the widget's rectangle; text larger than the rectangle is drawn outside the rectangle, not cut. |
 * | Pixels | Each glyph is moved to whole pixels. |
 *
 * @param context The context.
 * @param widget The widget.
 * @param text The string, UTF-8, ending in 0; the first PVKG_MAX_TEXT - 1 bytes are kept. NULL or an empty string takes the widget's text away.
 */
void pvkgSetText(PvkgContext context, PvkgHandle widget, const char *text);

/**
 * @brief Returns a widget's text.
 * @param context The context.
 * @param widget The widget.
 * @return The string in the context's text pool, valid until the next pvkgSetText() or pvkgDestroyContext(); an empty string for a widget without text or a handle that names no widget.
 */
const char *pvkgGetText(PvkgContext context, PvkgHandle widget);

/**
 * @brief Gives a widget the font of a .pvf file, or takes the widget's font away.
 *
 * The context keeps one font per @p path. The first call with a path reads
 * the file, keeps the glyph records in EE RAM and creates the atlas in GS
 * VRAM: a PVK_FORMAT_T4 image and a 16-color PVK_FORMAT_CT32 color table,
 * white with alpha 0 to 0x80 by coverage. pvkgUploadTextures() records
 * the atlas's copy into GS VRAM; text in the font is drawn from the next
 * pvkgRecord() after that. A font stays in GS VRAM until
 * pvkgDestroyContext().
 *
 * When the file does not load, the context already holds
 * PvkgContextCreateInfo::maxFonts fonts, or GS VRAM or EE RAM runs out,
 * the call prints the reason and the widget is left without a font.
 *
 * @param context The context.
 * @param widget The widget.
 * @param path File name with its device, see @ref paths, at most PVKG_MAX_PATH - 1 characters; NULL or an empty string takes the widget's font away.
 */
void pvkgSetFont(PvkgContext context, PvkgHandle widget, const char *path);

/**
 * @brief Sets the size a widget's text is drawn at.
 * @param context The context.
 * @param widget The widget.
 * @param pixels The size asked for, in pixels; 0 or less is taken as 1. The text is drawn at the size of the font file nearest to this value. A new widget has 32.
 */
void pvkgSetFontSize(PvkgContext context, PvkgHandle widget, float pixels);

/**
 * @brief Sets where a widget's text sits in the widget's rectangle.
 * @param context The context.
 * @param widget The widget.
 * @param alignH Left to right. A value that is no PvkgAlignH changes nothing.
 * @param alignV Top to bottom. A value that is no PvkgAlignV changes nothing.
 */
void pvkgSetAlign(PvkgContext context, PvkgHandle widget, PvkgAlignH alignH, PvkgAlignV alignV);

/**
 * @brief Sets whether a widget's text wraps at the width of the widget's rectangle.
 * @param context The context.
 * @param widget The widget.
 * @param wrap Nonzero to wrap; 0, the value a new widget has, for lines that end only at a newline.
 */
void pvkgSetWrap(PvkgContext context, PvkgHandle widget, int wrap);

/**
 * @brief Gives a widget the focus, or takes the focus away.
 *
 * At most one widget of a context has the focus: the highlighted widget
 * of a menu. The widget with the focus is drawn with pvkgSetFocusColor()
 * in place of pvkgSetColor() and its text with pvkgSetFocusTextColor() in
 * place of pvkgSetTextColor(), from the next pvkgEmit() or pvkgRecord()
 * on. The application moves the focus with this function; pvkgUpdate()
 * moves the focus from the pad.
 *
 * | @p widget | Effect |
 * | --- | --- |
 * | A focusable widget, see pvkgSetFocusable() | That widget has the focus, also when it is hidden or not enabled. |
 * | A widget that is not focusable | Nothing changes. |
 * | A handle that names no widget | No widget has the focus. |
 *
 * The focus is also taken away when the widget that has it is destroyed
 * or stops being focusable.
 *
 * @param context The context.
 * @param widget The widget.
 */
void pvkgSetFocus(PvkgContext context, PvkgHandle widget);

/**
 * @brief Returns the widget that has the focus.
 * @param context The context.
 * @return The widget's handle; a handle with index -1 when no widget has the focus.
 */
PvkgHandle pvkgGetFocus(PvkgContext context);

/**
 * @brief Sets whether a widget can have the focus.
 * @param context The context.
 * @param widget The widget.
 * @param focusable Nonzero when pvkgSetFocus() can give the widget the focus. A new button is focusable, a new widget of another kind is not. 0 on the widget that has the focus takes the focus away.
 */
void pvkgSetFocusable(PvkgContext context, PvkgHandle widget, int focusable);

/**
 * @brief Sets a widget's enabled flag.
 *
 * The flag is stored and read back with pvkgGetEnabled(). The flag changes
 * nothing a widget draws and does not stop pvkgSetFocus(); pvkgUpdate()
 * does not move the focus to a widget that is not enabled.
 *
 * @param context The context.
 * @param widget The widget.
 * @param enabled Nonzero for enabled, the value a new widget has; 0 for not enabled.
 */
void pvkgSetEnabled(PvkgContext context, PvkgHandle widget, int enabled);

/**
 * @brief Returns a widget's enabled flag.
 * @param context The context.
 * @param widget The widget.
 * @return 1 when the flag is set; 0 when the flag is clear or the handle names no widget.
 */
int pvkgGetEnabled(PvkgContext context, PvkgHandle widget);

/**
 * @brief Moves the focus and raises events from the state of a pad, once per frame.
 *
 * @p pad is the state the application reads with padRead() of ps2sdk's
 * libpad; the application opens the pad's port and the library reads no
 * pad of its own.
 *
 * | Direction | Held when |
 * | --- | --- |
 * | Up | PAD_UP is pressed, or the left stick is more than 0.55 of its travel up |
 * | Down | PAD_DOWN is pressed, or the left stick is more than 0.55 of its travel down |
 * | Left | PAD_LEFT is pressed, or the left stick is more than 0.55 of its travel left |
 * | Right | PAD_RIGHT is pressed, or the left stick is more than 0.55 of its travel right |
 *
 * With more than one direction held, the first row of the table that is
 * held counts. The left stick counts only while the pad is in an analog
 * mode (the upper 4 bits of padButtonStatus::mode are 0x7 or 0x5); a
 * stick byte of 0x80 is the stick at rest. A pad starts in digital mode,
 * where its stick bytes are 0; the application switches the pad to an
 * analog mode with libpad's padSetMainMode().
 *
 * A widget is navigable when it is focusable, enabled, and visible along
 * with every parent up to the root.
 *
 * | Step | Rule |
 * | --- | --- |
 * | Drop | A focused widget that is not navigable loses the focus. |
 * | Repeat | A direction moves the focus in the call that first sees it held, again once it has been held 0.36 s, then every 0.11 s. A direction that changes or is let go starts over. |
 * | First | With no widget focused, a move gives the focus to the navigable widget created first. |
 * | Next | Otherwise the focus goes to the navigable widget whose center lies in the direction from the focused widget's center, the one with the lowest distance along the direction plus 3 × the distance across it. With no such widget the focus stays. |
 *
 * | Event, in the order one call raises them | Raised when |
 * | --- | --- |
 * | PVKG_EVENT_TYPE_FOCUS | The call moved the focus to a widget. |
 * | PVKG_EVENT_TYPE_CONFIRM | A button of PvkgContextCreateInfo::confirmButtons is pressed and none was pressed at the call before, and the widget with the focus is navigable. |
 * | PVKG_EVENT_TYPE_CANCEL | A button of PvkgContextCreateInfo::cancelButtons is pressed and none was pressed at the call before. |
 *
 * The application reads the events with pvkgPopEvent() after the call.
 *
 * @param context The context.
 * @param dt Seconds since the last call.
 * @param pad The pad's state from padRead(); NULL for no pad, which counts as no direction held.
 */
void pvkgUpdate(PvkgContext context, float dt, const struct padButtonStatus *pad);

/**
 * @brief Takes the oldest event out of a context's queue.
 *
 * pvkgUpdate() and pvkgSetFocus() add events to the end of the queue,
 * which holds PvkgContextCreateInfo::maxEvents events; the application
 * calls this function until it returns 0, once per frame after
 * pvkgUpdate().
 *
 * @param context The context.
 * @param event Receives the event.
 * @return 1 when @p event was written; 0 when the queue is empty or an argument is NULL.
 */
int pvkgPopEvent(PvkgContext context, PvkgEvent *event);

/**
 * @brief Sets a context's pause flag.
 *
 * The context stores the flag and does nothing else with the flag:
 * pvkgUpdate(), pvkgPopEvent() and pvkgEmit() work the same with the flag
 * set. The application reads the flag with pvkgPaused() to skip its own
 * physics, animation and audio while a menu is open.
 *
 * @param context The context.
 * @param paused Nonzero sets the flag, 0 clears the flag. A new context's flag is clear.
 */
void pvkgSetPaused(PvkgContext context, int paused);

/**
 * @brief Reads a context's pause flag.
 * @param context The context.
 * @return 1 when the flag is set; 0 when the flag is clear or @p context is NULL.
 */
int pvkgPaused(PvkgContext context);

/**
 * @brief Sets the color a widget is drawn with in place of pvkgSetColor() while the widget has the focus.
 * @param context The context.
 * @param widget The widget.
 * @param r Red, 0 to 1.
 * @param g Green, 0 to 1.
 * @param b Blue, 0 to 1.
 * @param a Alpha, 0 to 1.
 */
void pvkgSetFocusColor(PvkgContext context, PvkgHandle widget, float r, float g, float b, float a);

/**
 * @brief Sets the color of the text of a panel or a button.
 *
 * A label's text takes pvkgSetColor(), because a label has no background.
 *
 * @param context The context.
 * @param widget The widget.
 * @param r Red, 0 to 1.
 * @param g Green, 0 to 1.
 * @param b Blue, 0 to 1.
 * @param a Alpha, 0 to 1.
 */
void pvkgSetTextColor(PvkgContext context, PvkgHandle widget, float r, float g, float b, float a);

/**
 * @brief Sets the color of the text of a panel or a button while the widget has the focus.
 * @param context The context.
 * @param widget The widget.
 * @param r Red, 0 to 1.
 * @param g Green, 0 to 1.
 * @param b Blue, 0 to 1.
 * @param a Alpha, 0 to 1.
 */
void pvkgSetFocusTextColor(PvkgContext context, PvkgHandle widget, float r, float g, float b, float a);

/**
 * @brief Records the copy into GS VRAM of every texture and font atlas loaded since the last call.
 *
 * For each texture pvkgSetTexture() loaded, each font atlas pvkgSetFont()
 * loaded, and no earlier call recorded,
 * records into @p cmd a pvkCmdPipelineBarrier() to
 * PVK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, a pvkCmdCopyBufferToImage() of the
 * texels (and one of the color table), and a pvkCmdPipelineBarrier() to
 * PVK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL. With no such texture the call
 * records nothing. The application submits @p cmd; the widgets of a
 * recorded texture are drawn from the next pvkgRecord() on, so @p cmd must
 * run on the GS before the command buffer that pvkgRecord() records.
 *
 * The call also frees the EE RAM holding the texels of the textures the
 * call before recorded: the submission that ran that earlier recording
 * must have finished (pvkWaitForFences()). Called once per frame in the
 * frame's primary command buffer, before pvkCmdBeginRendering(), both
 * rules hold.
 *
 * @param context The context.
 * @param cmd A primary command buffer of the graphics queue family that is recording, outside pvkCmdBeginRendering() / pvkCmdEndRendering().
 * @return PVK_SUCCESS, or PVK_ERROR_VALIDATION_FAILED for a NULL argument.
 */
PvkResult pvkgUploadTextures(PvkgContext context, PvkCommandBuffer cmd);

/**
 * @brief Builds the draw list from the widget tree.
 *
 * Calls pvkgSolveLayout(), then walks the tree from the root, skipping
 * each hidden widget with its subtree, and adds one quad per widget that
 * has a size and something to draw, see pvkgSetTexture(), or up to 9 for a
 * widget with a border, see pvkgSetSlice(), or one per glyph of a label,
 * see pvkgSetText(); a panel without a texture needs a nonzero alpha.
 * Quads past
 * PvkgContextCreateInfo::maxQuads are dropped. The quads are then grouped
 * into batches, see PvkgBatch.
 *
 * @param context The context.
 * @return The draw list, owned by the context and valid until the next pvkgEmit() or pvkgRecord().
 */
const PvkgDrawList *pvkgEmit(PvkgContext context);

/**
 * @brief Records the GUI into a secondary command buffer, unless the command buffer already holds the GUI as it is.
 *
 * The context remembers the command buffer it recorded last and whether a
 * widget changed since: pvkgCreateWidget(), pvkgDestroyWidget(), every
 * pvkgSet function given a handle that names a widget, and a
 * pvkgUploadTextures() that recorded a texture count as a change, also
 * when the value set is the one the widget had. Called with that same
 * command buffer and no change, pvkgRecord() returns PVK_SUCCESS at once:
 * no pvkgEmit(), no vertex written, the recording untouched. So the
 * application calls pvkgRecord() every frame and executes @p cmd every
 * frame, and the GUI is recorded again only in a frame after a change.
 *
 * Otherwise it calls pvkgEmit(), writes 2 vertices per quad into the
 * context's vertex buffer, then begins @p cmd with
 * PVK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT and the context's
 * attachment formats, and records one pvkCmdDraw() per batch, of 2
 * vertices per quad, binding the batch's pipeline when the kind changes and
 * the texture's descriptor set for a PVKG_QUAD_KIND_TEXTURE batch, and ends
 * @p cmd. The
 * application runs @p cmd with pvkCmdExecuteCommands() inside a
 * pvkCmdBeginRendering() that has
 * PVK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT.
 *
 * The draws read the vertex buffer when the chain runs, not when it is
 * recorded: a submission that executes an earlier recording of the context
 * must have finished (pvkWaitForFences()) before a call that records. A
 * pvkResetCommandPool() of the pool of @p cmd discards the recording
 * without the context knowing; record into another command buffer after
 * one, or change a widget.
 *
 * @param context The context.
 * @param cmd A secondary command buffer that is not recording. When it is recorded more than once, its pool needs PVK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT and should hold no other command buffer: a recording that is not the pool's topmost takes new space from the pool every time.
 * @return PVK_SUCCESS, or what pvkMapMemory(), pvkBeginCommandBuffer() or pvkEndCommandBuffer() returned.
 */
PvkResult pvkgRecord(PvkgContext context, PvkCommandBuffer cmd);

/** @} */

#ifdef __cplusplus
}
#endif

#endif /* PS2VK_H */
