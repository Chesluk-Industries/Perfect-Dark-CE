/**
 * MOD: vulkan renderer - a Vulkan renderer for the PC port (Extended > Video > Renderer), the same
 * GfxRenderingAPI the OpenGL one is: the same batches from gfx_pc.cpp, through the same colour
 * combiner shaders, with the same results on screen.
 *
 * Its design is the Vulkan renderer of Dab's Mod (DabDavis/perfect-dark-dabs-mod,
 * port/fast3d/gfx_vulkan.cpp, MIT): no render passes or framebuffer objects (dynamic rendering),
 * every texture and sampler in one descriptor set bound once and named by index in the push
 * constants, every image laid out in OpenGL's row order (row 0 is the picture's bottom) so that
 * viewports, scissors and the framebuffer copies mean what they mean to the OpenGL renderer,
 * and OpenGL's depth range. The code is our own:
 *
 * - The window is an image of our own (framebuffer 0, two of them: the other one is the front
 *   buffer, the frame on screen, which a copy of the screen "from the front" reads: the blur
 *   behind the menus). It is blitted upside down into the swapchain's image as the frame ends.
 * - Nothing links against a Vulkan library: SDL loads it, and every entry point comes through
 *   vkGetInstanceProcAddr. If anything in the start fails, the game plays on OpenGL
 *   (gfx_sdl2.cpp makes an OpenGL window instead).
 * - Shaders: the OpenGL renderer's combiner shaders (gfx_opengl.cpp), written for Vulkan and
 *   compiled to SPIR-V with glslang (linked statically) when a combiner is first seen. The
 *   SPIR-V is kept on disk by a hash of its source ($S/cache/vulkan-shaders.bin), and so is the
 *   driver's pipeline cache ($S/cache/vulkan-pipelines.bin).
 * - The port's own additions are here too: the decal edge clamp and decals kept to an object's
 *   pixels (the stencil), the level's translucent surfaces writing their depth, three-point
 *   filtering, MSAA.
 * - macOS: through MoltenVK (VK_KHR_portability_enumeration / _subset).
 */
#ifdef PD_HAVE_VULKAN

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <SDL.h>
#include <SDL_vulkan.h>
#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>

#ifndef _LANGUAGE_C
#define _LANGUAGE_C
#endif
#include <PR/gbi.h>

#include "gfx_cc.h"
#include "gfx_rendering_api.h"
#include "gfx_pc.h"
#include "gfx_vulkan.h"

extern "C" {
#include "system.h"
const char *fsFullPath(const char *relPath);
int32_t fsFileSize(const char *name);
int32_t fsCreateDir(const char *path);
#include "perflog.h" // (shaders compiled: the frame-time log)
}
extern uint32_t gfx_msaa_level;    // gfx_pc.cpp (Video.MSAA)
extern bool gfx_decal_clamp_scope; // gfx_opengl.cpp: wallhits (G_DECALCLAMP_EXT)
extern bool gfx_decal_cut;         // gfx_pc.cpp: decals cut to the level's triangles (not clamped)
extern bool gfx_xlu_depth_scope;   // gfx_opengl.cpp: the level's translucent surfaces (G_XLUDEPTH_EXT)
extern float gfx_decal_raw_z[];    // gfx_pc.cpp: each decal vertex's depth before its pull
extern "C" int32_t g_DecalClamp;   // port/src/video.c

// Everything here has internal linkage: the OpenGL renderer has types of its own under some of
// the same names (struct ShaderProgram, std::map instantiations of it)
namespace {

#define VK_GLOBAL_FUNCS(X) X(vkCreateInstance) X(vkEnumerateInstanceVersion) X(vkEnumerateInstanceExtensionProperties)
#define VK_INSTANCE_FUNCS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkCreateDevice) \
    X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceFormatProperties) \
    X(vkEnumerateDeviceExtensionProperties) X(vkGetDeviceProcAddr) \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)
#define VK_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkCreateCommandPool) X(vkResetCommandPool) \
    X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkQueueSubmit) \
    X(vkCreateFence) X(vkWaitForFences) X(vkResetFences) X(vkGetFenceStatus) \
    X(vkCreateSemaphore) X(vkDestroySemaphore) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateBuffer) X(vkDestroyBuffer) \
    X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) \
    X(vkCreateSampler) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) \
    X(vkCreatePipelineCache) X(vkGetPipelineCacheData) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCreateDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) X(vkCmdDraw) \
    X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetDepthBias) X(vkCmdPushConstants) X(vkCmdPipelineBarrier) \
    X(vkCmdCopyBufferToImage) X(vkCmdBlitImage) X(vkCmdResolveImage) X(vkCmdClearAttachments) \
    X(vkCmdSetStencilReference) X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) \
    X(vkQueuePresentKHR)

#define VK_DECLARE(name) PFN_##name name;
VK_GLOBAL_FUNCS(VK_DECLARE)
VK_INSTANCE_FUNCS(VK_DECLARE)
VK_DEVICE_FUNCS(VK_DECLARE)
#undef VK_DECLARE
PFN_vkGetInstanceProcAddr vk_gipa;
PFN_vkCmdBeginRendering vk_begin_rendering_fn; // core 1.3, or VK_KHR_dynamic_rendering's
PFN_vkCmdEndRendering vk_end_rendering_fn;

#define VK_FRAMES 3
#define VK_TEX_SLOTS_WANTED 8192
#define VK_MAX_SMP_SLOTS 256
#define VK_BLOCK_SIZE ((VkDeviceSize)32 << 20)
#define VK_VERTEX_CHUNK ((VkDeviceSize)8 << 20)
#define VK_STAGING_CHUNK ((VkDeviceSize)16 << 20)
#define VK_TEX_FORMAT VK_FORMAT_R8G8B8A8_UNORM // (textures and framebuffers alike)

bool vk_ok;               // the renderer is up
bool vk_broken;           // a call failed: nothing more is drawn
SDL_Window *vk_window;
VkInstance vk_instance;
VkSurfaceKHR vk_surface;
VkPhysicalDevice vk_phys;
VkPhysicalDeviceProperties vk_props;
VkPhysicalDeviceMemoryProperties vk_memprops;
VkDevice vk_dev;
uint32_t vk_family;
VkQueue vk_queue;
VkFormat vk_depth_format = VK_FORMAT_D32_SFLOAT;
VkSampleCountFlags vk_sample_counts = VK_SAMPLE_COUNT_1_BIT; // (colour, depth and stencil alike)
bool vk_have_depth_clamp, vk_have_clip_control, vk_have_mirror_clamp, vk_have_aniso;
VkDescriptorSetLayout vk_set_layout;
VkDescriptorPool vk_desc_pool;
VkDescriptorSet vk_set;
VkPipelineLayout vk_layout;
VkPipelineCache vk_pcache;
bool vk_pcache_dirty;
uint32_t vk_max_tex_slots = VK_TEX_SLOTS_WANTED; // (fewer where the device's table can't hold that many)

void vk_fail(const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (!vk_broken) {
        sysLogPrintf(LOG_ERROR, "Vulkan: %s", msg);
    }
    vk_broken = true;
}

// ---------------------------------------------------------------------------------------------
// Memory: images are carved out of 32 MB blocks (a first-fit free list per block), so that a
// texture cache of thousands of entries is not thousands of allocations. Buffers get one each.
// ---------------------------------------------------------------------------------------------
struct VkAlloc {
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkDeviceSize offset = 0, size = 0;
    int block = -1;
};

struct VkMemBlock {
    VkDeviceMemory mem;
    uint32_t type;
    VkDeviceSize size;
    std::vector<std::pair<VkDeviceSize, VkDeviceSize>> free_list; // offset, size; sorted by offset
};

std::vector<VkMemBlock> vk_blocks;

int vk_memory_type(uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < vk_memprops.memoryTypeCount; i++) {
        if ((bits & (1u << i)) && (vk_memprops.memoryTypes[i].propertyFlags & want) == want) {
            return (int)i;
        }
    }
    return -1;
}

bool vk_alloc(const VkMemoryRequirements &req, VkAlloc *out) {
    const int type = vk_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type < 0) {
        return false;
    }
    if (req.size <= VK_BLOCK_SIZE / 4) {
        for (int pass = 0; pass < 2; pass++) {
            for (size_t b = 0; b < vk_blocks.size(); b++) {
                VkMemBlock &blk = vk_blocks[b];
                if (blk.type != (uint32_t)type) {
                    continue;
                }
                for (size_t i = 0; i < blk.free_list.size(); i++) {
                    const VkDeviceSize off = blk.free_list[i].first, len = blk.free_list[i].second;
                    const VkDeviceSize start = (off + req.alignment - 1) / req.alignment * req.alignment;
                    if (start + req.size > off + len) {
                        continue;
                    }
                    blk.free_list.erase(blk.free_list.begin() + i);
                    if (start > off) {
                        blk.free_list.insert(blk.free_list.begin() + i, { off, start - off });
                        i++;
                    }
                    if (start + req.size < off + len) {
                        blk.free_list.insert(blk.free_list.begin() + i, { start + req.size, off + len - start - req.size });
                    }
                    out->mem = blk.mem;
                    out->offset = start;
                    out->size = req.size;
                    out->block = (int)b;
                    return true;
                }
            }
            if (pass == 0) {
                VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
                ai.allocationSize = VK_BLOCK_SIZE;
                ai.memoryTypeIndex = (uint32_t)type;
                VkMemBlock blk;
                if (vkAllocateMemory(vk_dev, &ai, NULL, &blk.mem) != VK_SUCCESS) {
                    break;
                }
                blk.type = (uint32_t)type;
                blk.size = VK_BLOCK_SIZE;
                blk.free_list.push_back({ 0, VK_BLOCK_SIZE });
                vk_blocks.push_back(blk);
            }
        }
    }
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = (uint32_t)type;
    out->offset = 0;
    out->size = req.size;
    out->block = -1;
    return vkAllocateMemory(vk_dev, &ai, NULL, &out->mem) == VK_SUCCESS;
}

void vk_free(const VkAlloc &a) {
    if (!a.mem) {
        return;
    }
    if (a.block < 0) {
        vkFreeMemory(vk_dev, a.mem, NULL);
        return;
    }
    auto &fl = vk_blocks[a.block].free_list;
    size_t i = 0;
    while (i < fl.size() && fl[i].first < a.offset) {
        i++;
    }
    fl.insert(fl.begin() + i, { a.offset, a.size });
    if (i + 1 < fl.size() && fl[i].first + fl[i].second == fl[i + 1].first) {
        fl[i].second += fl[i + 1].second;
        fl.erase(fl.begin() + i + 1);
    }
    if (i > 0 && fl[i - 1].first + fl[i - 1].second == fl[i].first) {
        fl[i - 1].second += fl[i].second;
        fl.erase(fl.begin() + i);
    }
}

// Anything the GPU may still be reading is destroyed once the submission it was last recorded
// into has finished
uint64_t vk_submitted, vk_completed;
std::deque<std::pair<uint64_t, std::function<void()>>> vk_graveyard;

void vk_defer(std::function<void()> fn) {
    vk_graveyard.push_back({ vk_submitted + 1, std::move(fn) });
}

void vk_collect(void) {
    while (!vk_graveyard.empty() && vk_graveyard.front().first <= vk_completed) {
        vk_graveyard.front().second();
        vk_graveyard.pop_front();
    }
}

struct VkBuf {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    uint8_t *mapped = nullptr;
    VkDeviceSize size = 0, used = 0;
};

bool vk_buffer_create(VkBuf &b, VkDeviceSize size, VkBufferUsageFlags usage) {
    VkBufferCreateInfo ci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    ci.size = size;
    ci.usage = usage;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(vk_dev, &ci, NULL, &b.buf) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(vk_dev, b.buf, &req);
    int type = vk_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = (uint32_t)type;
    void *p = NULL;
    if (type < 0 || vkAllocateMemory(vk_dev, &ai, NULL, &b.mem) != VK_SUCCESS
            || vkBindBufferMemory(vk_dev, b.buf, b.mem, 0) != VK_SUCCESS
            || vkMapMemory(vk_dev, b.mem, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS) {
        return false;
    }
    b.mapped = (uint8_t *)p;
    b.size = size;
    b.used = 0;
    return true;
}

// A frame's stream of small buffers (vertices, texture staging): chunks, kept from frame to frame
struct VkRing {
    std::vector<VkBuf> chunks;
    size_t cur = 0;
};

bool vk_ring_alloc(VkRing &r, VkDeviceSize size, VkDeviceSize align, VkDeviceSize chunk_size, VkBufferUsageFlags usage,
                   VkBuffer *buf, VkDeviceSize *offset, uint8_t **ptr) {
    for (;;) {
        if (r.cur < r.chunks.size()) {
            VkBuf &c = r.chunks[r.cur];
            const VkDeviceSize start = (c.used + align - 1) / align * align;
            if (start + size <= c.size) {
                c.used = start + size;
                *buf = c.buf;
                *offset = start;
                *ptr = c.mapped + start;
                return true;
            }
            r.cur++;
            if (r.cur < r.chunks.size()) {
                r.chunks[r.cur].used = 0;
            }
            continue;
        }
        VkBuf nb;
        if (!vk_buffer_create(nb, std::max(chunk_size, size), usage)) {
            vk_fail("out of memory for a %llu byte buffer", (unsigned long long)size);
            return false;
        }
        r.chunks.push_back(nb);
    }
}

void vk_ring_reset(VkRing &r) {
    r.cur = 0;
    if (!r.chunks.empty()) {
        r.chunks[0].used = 0;
    }
}


// ---------------------------------------------------------------------------------------------
// Images, and the table of them the shaders index (the "bindless" set)
// ---------------------------------------------------------------------------------------------
struct VkImg {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkImageView sview = VK_NULL_HANDLE; // (a framebuffer's, sampled: its alpha read as 1, as OpenGL's RGB8 ones)
    VkAlloc mem;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = 0;
    uint32_t width = 0, height = 0, mips = 1, samples = 1;
    int32_t slot = -1; // its place in the texture table, -1 for none
};

std::vector<int32_t> vk_free_slots;
int32_t vk_next_slot = 1; // (0: the black stand-in)

int32_t vk_slot_alloc(VkImageView view) {
    int32_t slot;
    if (!vk_free_slots.empty()) {
        slot = vk_free_slots.back();
        vk_free_slots.pop_back();
    } else if (vk_next_slot < (int32_t)vk_max_tex_slots) {
        slot = vk_next_slot++;
    } else {
        static bool warned;
        if (!warned) {
            warned = true;
            sysLogPrintf(LOG_WARNING, "Vulkan: all %u texture slots are in use", vk_max_tex_slots);
        }
        return 0;
    }
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = vk_set;
    w.dstBinding = 0;
    w.dstArrayElement = (uint32_t)slot;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(vk_dev, 1, &w, 0, NULL);
    return slot;
}

bool vk_is_depth(VkFormat f) {
    return f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_D32_SFLOAT_S8_UINT
        || f == VK_FORMAT_D16_UNORM || f == VK_FORMAT_X8_D24_UNORM_PACK32;
}

bool vk_has_stencil(VkFormat f) {
    return f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_D32_SFLOAT_S8_UINT;
}

bool vk_image_create(VkImg &img, uint32_t w, uint32_t h, uint32_t mips, VkFormat fmt, VkImageUsageFlags usage,
                     bool sampled, uint32_t samples = 1, bool opaque_view = false) {
    img = VkImg();
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent = { w, h, 1 };
    ci.mipLevels = mips;
    ci.arrayLayers = 1;
    ci.samples = (VkSampleCountFlagBits)samples;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(vk_dev, &ci, NULL, &img.image) != VK_SUCCESS) {
        vk_fail("vkCreateImage %ux%u failed", w, h);
        return false;
    }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(vk_dev, img.image, &req);
    if (!vk_alloc(req, &img.mem) || vkBindImageMemory(vk_dev, img.image, img.mem.mem, img.mem.offset) != VK_SUCCESS) {
        vk_fail("no memory for a %ux%u image", w, h);
        return false;
    }
    img.format = fmt;
    img.width = w;
    img.height = h;
    img.mips = mips;
    img.samples = samples;
    img.aspect = vk_is_depth(fmt) ? (VK_IMAGE_ASPECT_DEPTH_BIT | (vk_has_stencil(fmt) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0))
                                  : VK_IMAGE_ASPECT_COLOR_BIT;

    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    vi.image = img.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = { img.aspect, 0, mips, 0, 1 };
    if (vkCreateImageView(vk_dev, &vi, NULL, &img.view) != VK_SUCCESS) {
        vk_fail("vkCreateImageView failed");
        return false;
    }
    if (sampled && opaque_view) {
        vi.components.a = VK_COMPONENT_SWIZZLE_ONE;
        if (vkCreateImageView(vk_dev, &vi, NULL, &img.sview) != VK_SUCCESS) {
            vk_fail("vkCreateImageView failed");
            return false;
        }
    }
    if (sampled) {
        img.slot = vk_slot_alloc(img.sview ? img.sview : img.view);
    }
    return true;
}

void vk_image_destroy(VkImg &img) {
    if (img.image) {
        const VkImage image = img.image;
        const VkImageView view = img.view, sview = img.sview;
        const VkAlloc mem = img.mem;
        const int32_t slot = img.slot;
        vk_defer([=]() {
            if (slot > 0) {
                vk_free_slots.push_back(slot);
            }
            vkDestroyImageView(vk_dev, view, NULL);
            if (sview) {
                vkDestroyImageView(vk_dev, sview, NULL);
            }
            vkDestroyImage(vk_dev, image, NULL);
            vk_free(mem);
        });
    }
    img = VkImg();
}

// ---------------------------------------------------------------------------------------------
// The frame: a command buffer for the drawing and one for the texture uploads, which runs first
// ---------------------------------------------------------------------------------------------
struct VkSlot {
    VkCommandPool pool;
    VkCommandBuffer cmd, upload;
    VkFence fence;
    VkSemaphore acquired; // the swapchain's image is ours (the present)
    bool pending = false, upload_used = false;
    uint64_t serial = 0;
    VkRing vertex, staging;
};

VkSlot vk_slots[VK_FRAMES];
int vk_slot = -1;
bool vk_recording;

struct VkTex {
    VkImg img;
    int32_t sampler = 0;
    bool live = false;
};

std::vector<VkTex> vk_textures;
std::vector<uint32_t> vk_free_tex_ids;

enum { VK_BIND_NONE, VK_BIND_TEXTURE, VK_BIND_FB };
struct VkBinding {
    int kind = VK_BIND_NONE;
    uint32_t id = 0;
};
VkBinding vk_bound[2];
int vk_active_tile;

// A framebuffer: its colour (single-sampled, what is sampled and copied), with MSAA a
// multisampled colour that is drawn to and resolved into it, and its depth (with the stencil)
struct VkFb {
    uint32_t width = 0, height = 0, msaa = 1;
    bool has_depth = false;
    bool invert_y = false; // drawn upside down, as the OpenGL renderer draws it: its first row is the picture's top
    VkImg color[2];        // [cur]: the picture. The window's (0) has two: the other is the front buffer
    int cur = 0;
    VkImg ms;              // msaa > 1: drawn to, resolved into color[cur] when it is read
    VkImg depth;
    bool resolved = true;  // color[cur] has what ms has
    int32_t sampler = 0;
    bool clear_color = false, clear_depth = false; // asked for, to be done as the pass begins
};

std::vector<VkFb> vk_fbs;
int vk_cur_fb;
bool vk_rendering;
int vk_rendering_class;
uint32_t vk_rendering_samples = 1;

// target classes, part of a pipeline's key
enum { VK_T_FB_DEPTH, VK_T_FB, VK_T_COUNT };

struct VkProgram {
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    uint8_t num_inputs = 0;
    bool used_textures[2] = { false, false };
    bool has_alpha = false; // (pc.depth_cut works: the translucent depth pass)
    uint8_t num_floats = 0, num_attribs = 0;
    uint8_t attrib_sizes[16], attrib_packed[16];
    std::vector<std::pair<uint32_t, VkPipeline>> pipelines;
};

std::map<std::pair<uint64_t, uint32_t>, VkProgram> vk_programs;
VkProgram *vk_cur_prg;

int vk_blend; // 0 none, 1 alpha, 2 modulate
bool vk_depth_test, vk_depth_write, vk_depth_bias;
VkCompareOp vk_depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
int vk_viewport[4], vk_scissor[4];
float vk_depth_near = 0.f, vk_depth_far = 1.f;
bool vk_dyn_dirty = true;
VkPipeline vk_bound_pipeline;
VkBuffer vk_bound_vbuf;
uint32_t vk_frame_count;
float vk_noise_scale = 1.f;
FilteringMode vk_filter_mode = FILTER_LINEAR;
MipmapFilteringMode vk_mipmap_mode = MIPMAP_LINEAR;
int vk_anisotropy = 1;

struct VkPush {
    int32_t frame_count;
    float noise_scale;
    int32_t tex[2];
    int32_t smp[2];
    int32_t flags;
    float depth_cut;
};

enum { VKF_3POINT0 = 16, VKF_3POINT1 = 32 };

// the stencil's uses (part of a pipeline's key): an object's pixels marked, its decals kept to
// them, and the decal edge clamp's two passes (as the OpenGL renderer's)
enum { VKS_NONE, VKS_MARK, VKS_USE, VKS_CLAMP1, VKS_CLAMP2 };
#define VK_PROPMASK_BIT 0x80

std::map<uint32_t, std::pair<VkSampler, int32_t>> vk_samplers;

void vk_wait_slot(int s) {
    VkSlot &sl = vk_slots[s];
    if (sl.pending) {
        vkWaitForFences(vk_dev, 1, &sl.fence, VK_TRUE, UINT64_MAX);
        vkResetFences(vk_dev, 1, &sl.fence);
        sl.pending = false;
        if (sl.serial > vk_completed) {
            vk_completed = sl.serial;
        }
    }
}

void vk_begin_recording(void) {
    vk_slot = (vk_slot + 1) % VK_FRAMES;
    VkSlot &sl = vk_slots[vk_slot];
    vk_wait_slot(vk_slot);
    // (anything older has finished too, or will have by the time its own slot comes round)
    for (int i = 0; i < VK_FRAMES; i++) {
        if (vk_slots[i].pending && vkGetFenceStatus(vk_dev, vk_slots[i].fence) == VK_SUCCESS
                && vk_slots[i].serial > vk_completed) {
            vk_completed = vk_slots[i].serial;
        }
    }
    vk_collect();
    vk_ring_reset(sl.vertex);
    vk_ring_reset(sl.staging);
    vkResetCommandPool(vk_dev, sl.pool, 0);
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(sl.upload, &bi);
    vkBeginCommandBuffer(sl.cmd, &bi);
    sl.upload_used = false;
    vk_recording = true;
    vk_rendering = false;
    vk_bound_pipeline = VK_NULL_HANDLE;
    vk_bound_vbuf = VK_NULL_HANDLE;
    vk_dyn_dirty = true;
    vkCmdBindDescriptorSets(sl.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_layout, 0, 1, &vk_set, 0, NULL);
}

inline VkCommandBuffer vk_cmd(void) {
    if (!vk_recording) {
        vk_begin_recording();
    }
    return vk_slots[vk_slot].cmd;
}

inline VkCommandBuffer vk_upload_cmd(void) {
    vk_cmd();
    vk_slots[vk_slot].upload_used = true;
    return vk_slots[vk_slot].upload;
}

void vk_end_rendering(void) {
    if (vk_rendering) {
        vk_end_rendering_fn(vk_cmd());
        vk_rendering = false;
    }
}

// The frame's command buffers to the GPU. wait: the swapchain image's semaphore (the drawing
// into it waits for it), signal: the present's
void vk_submit(VkSemaphore wait = VK_NULL_HANDLE, VkSemaphore signal = VK_NULL_HANDLE) {
    if (!vk_recording) {
        return;
    }
    vk_end_rendering();
    VkSlot &sl = vk_slots[vk_slot];
    vkEndCommandBuffer(sl.upload);
    vkEndCommandBuffer(sl.cmd);
    VkCommandBuffer cbs[2] = { sl.upload, sl.cmd };
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 2;
    si.pCommandBuffers = cbs;
    if (wait) {
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &wait;
        si.pWaitDstStageMask = &wait_stage;
    }
    if (signal) {
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &signal;
    }
    if (vkQueueSubmit(vk_queue, 1, &si, sl.fence) != VK_SUCCESS) {
        vk_fail("vkQueueSubmit failed");
    } else {
        sl.pending = true;
        sl.serial = ++vk_submitted;
    }
    vk_recording = false;
}

void vk_barrier(VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect, uint32_t base_mip, uint32_t mips,
                VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = { aspect, base_mip, mips, 0, 1 };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

// (in the frame's command buffer: whatever is being rendered to is ended first)
void vk_image_to(VkImg &img, VkImageLayout layout) {
    if (img.layout == layout || !img.image) {
        return;
    }
    vk_end_rendering();
    vk_barrier(vk_cmd(), img.image, img.aspect, 0, img.mips, img.layout, layout);
    img.layout = layout;
}

int32_t vk_get_sampler(bool linear, int mipmode, int wrap_s, int wrap_t, int aniso) {
    const uint32_t key = (linear ? 1 : 0) | (mipmode << 1) | (wrap_s << 3) | (wrap_t << 6) | (aniso << 9);
    auto it = vk_samplers.find(key);
    if (it != vk_samplers.end()) {
        return it->second.second;
    }
    static const VkSamplerAddressMode modes[4] = { VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE };
    VkSamplerCreateInfo ci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    ci.magFilter = ci.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.mipmapMode = mipmode == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = modes[wrap_s];
    ci.addressModeV = modes[wrap_t];
    ci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    ci.maxLod = mipmode ? VK_LOD_CLAMP_NONE : 0.25f;
    if (aniso > 1 && vk_have_aniso) {
        ci.anisotropyEnable = VK_TRUE;
        ci.maxAnisotropy = std::min((float)aniso, vk_props.limits.maxSamplerAnisotropy);
    }
    VkSampler s;
    const int32_t index = (int32_t)vk_samplers.size();
    if (index >= VK_MAX_SMP_SLOTS || vkCreateSampler(vk_dev, &ci, NULL, &s) != VK_SUCCESS) {
        return 0;
    }
    VkDescriptorImageInfo ii = { s, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = vk_set;
    w.dstBinding = 1;
    w.dstArrayElement = (uint32_t)index;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(vk_dev, 1, &w, 0, NULL);
    vk_samplers[key] = { s, index };
    return index;
}


// ---------------------------------------------------------------------------------------------
// Shaders: the OpenGL renderer's combiner shaders (gfx_opengl.cpp), written for Vulkan --
// explicit locations, a push constant block instead of the loose uniforms, the textures by
// index in the table -- and compiled to SPIR-V with glslang when a combiner is first seen.
// ---------------------------------------------------------------------------------------------
#define VK_CACHE_DIR "$S/cache"
#define VK_SHADER_CACHE_PATH "$S/cache/vulkan-shaders.bin"
#define VK_PIPELINE_CACHE_PATH "$S/cache/vulkan-pipelines.bin"

static void append_str(char* buf, size_t* len, const char* str) {
    while (*str != '\0') {
        buf[(*len)++] = *str++;
    }
}

static void append_line(char* buf, size_t* len, const char* str) {
    while (*str != '\0') {
        buf[(*len)++] = *str++;
    }
    buf[(*len)++] = '\n';
}

#define RAND_NOISE "((random(vec3(floor(gl_FragCoord.xy * noise_scale), float(frame_count))) + 1.0) / 2.0)"

static const char* shader_item_to_str(uint32_t item, bool with_alpha, bool only_alpha, bool inputs_have_alpha,
                                      bool hint_single_element) {
    if (!only_alpha) {
        switch (item) {
            case SHADER_0:
                return with_alpha ? "vec4(0.0, 0.0, 0.0, 0.0)" : "vec3(0.0, 0.0, 0.0)";
            case SHADER_1:
                return with_alpha ? "vec4(1.0, 1.0, 1.0, 1.0)" : "vec3(1.0, 1.0, 1.0)";
            case SHADER_INPUT_1:
                return with_alpha || !inputs_have_alpha ? "vInput1" : "vInput1.rgb";
            case SHADER_INPUT_2:
                return with_alpha || !inputs_have_alpha ? "vInput2" : "vInput2.rgb";
            case SHADER_INPUT_3:
                return with_alpha || !inputs_have_alpha ? "vInput3" : "vInput3.rgb";
            case SHADER_INPUT_4:
                return with_alpha || !inputs_have_alpha ? "vInput4" : "vInput4.rgb";
            case SHADER_TEXEL0:
                return with_alpha ? "texVal0" : "texVal0.rgb";
            case SHADER_TEXEL0A:
                return hint_single_element ? "texVal0.a"
                                           : (with_alpha ? "vec4(texVal0.a, texVal0.a, texVal0.a, texVal0.a)"
                                                         : "vec3(texVal0.a, texVal0.a, texVal0.a)");
            case SHADER_TEXEL1A:
                return hint_single_element ? "texVal1.a"
                                           : (with_alpha ? "vec4(texVal1.a, texVal1.a, texVal1.a, texVal1.a)"
                                                         : "vec3(texVal1.a, texVal1.a, texVal1.a)");
            case SHADER_TEXEL1:
                return with_alpha ? "texVal1" : "texVal1.rgb";
            case SHADER_COMBINED:
                return with_alpha ? "texel" : "texel.rgb";
            case SHADER_NOISE:
                return with_alpha ? "vec4(" RAND_NOISE ", " RAND_NOISE ", " RAND_NOISE ", " RAND_NOISE ")"
                                  : "vec3(" RAND_NOISE ", " RAND_NOISE ", " RAND_NOISE ")";
        }
    } else {
        switch (item) {
            case SHADER_0:
                return "0.0";
            case SHADER_1:
                return "1.0";
            case SHADER_INPUT_1:
                return "vInput1.a";
            case SHADER_INPUT_2:
                return "vInput2.a";
            case SHADER_INPUT_3:
                return "vInput3.a";
            case SHADER_INPUT_4:
                return "vInput4.a";
            case SHADER_TEXEL0:
                return "texVal0.a";
            case SHADER_TEXEL0A:
                return "texVal0.a";
            case SHADER_TEXEL1A:
                return "texVal1.a";
            case SHADER_TEXEL1:
                return "texVal1.a";
            case SHADER_COMBINED:
                return "texel.a";
            case SHADER_NOISE:
                return RAND_NOISE;
        }
    }
    return "";
}

#undef RAND_NOISE

static void append_formula(char* buf, size_t* len, uint8_t c[2][4], bool do_single, bool do_multiply, bool do_mix,
                           bool with_alpha, bool only_alpha, bool opt_alpha) {
    if (do_single) {
        append_str(buf, len, shader_item_to_str(c[only_alpha][3], with_alpha, only_alpha, opt_alpha, false));
    } else if (do_multiply) {
        append_str(buf, len, shader_item_to_str(c[only_alpha][0], with_alpha, only_alpha, opt_alpha, false));
        append_str(buf, len, " * ");
        append_str(buf, len, shader_item_to_str(c[only_alpha][2], with_alpha, only_alpha, opt_alpha, true));
    } else if (do_mix) {
        append_str(buf, len, "mix(");
        append_str(buf, len, shader_item_to_str(c[only_alpha][1], with_alpha, only_alpha, opt_alpha, false));
        append_str(buf, len, ", ");
        append_str(buf, len, shader_item_to_str(c[only_alpha][0], with_alpha, only_alpha, opt_alpha, false));
        append_str(buf, len, ", ");
        append_str(buf, len, shader_item_to_str(c[only_alpha][2], with_alpha, only_alpha, opt_alpha, true));
        append_str(buf, len, ")");
    } else {
        append_str(buf, len, "(");
        append_str(buf, len, shader_item_to_str(c[only_alpha][0], with_alpha, only_alpha, opt_alpha, false));
        append_str(buf, len, " - ");
        append_str(buf, len, shader_item_to_str(c[only_alpha][1], with_alpha, only_alpha, opt_alpha, false));
        append_str(buf, len, ") * ");
        append_str(buf, len, shader_item_to_str(c[only_alpha][2], with_alpha, only_alpha, opt_alpha, true));
        append_str(buf, len, " + ");
        append_str(buf, len, shader_item_to_str(c[only_alpha][3], with_alpha, only_alpha, opt_alpha, false));
    }
}


std::unordered_map<uint64_t, std::vector<uint32_t>> vk_spirv_cache;
char vk_cache_path[512];
uint32_t vk_shaders_compiled, vk_shaders_cached;

uint64_t vk_hash(const char *s, bool fragment) {
    uint64_t h = 1469598103934665603ULL ^ (fragment ? 0x9e3779b97f4a7c15ULL : 0);
    for (; *s; s++) {
        h = (h ^ (uint8_t)*s) * 1099511628211ULL;
    }
    return h;
}

void vk_cache_load(void) {
    snprintf(vk_cache_path, sizeof(vk_cache_path), "%s", fsFullPath(VK_SHADER_CACHE_PATH));
    FILE *f = fopen(vk_cache_path, "rb");
    if (!f) {
        return;
    }
    uint64_t h;
    uint32_t n;
    while (fread(&h, sizeof(h), 1, f) == 1 && fread(&n, sizeof(n), 1, f) == 1 && n > 0 && n < (1u << 20)) {
        std::vector<uint32_t> words(n);
        if (fread(words.data(), 4, n, f) != n) {
            break;
        }
        vk_spirv_cache[h] = std::move(words);
    }
    fclose(f);
}

VkShaderModule vk_compile(const char *src, bool fragment, const char *what) {
    const uint64_t h = vk_hash(src, fragment);
    auto it = vk_spirv_cache.find(h);

    if (it == vk_spirv_cache.end()) {
        glslang_input_t in = {};
        in.language = GLSLANG_SOURCE_GLSL;
        in.stage = fragment ? GLSLANG_STAGE_FRAGMENT : GLSLANG_STAGE_VERTEX;
        in.client = GLSLANG_CLIENT_VULKAN;
        in.client_version = GLSLANG_TARGET_VULKAN_1_1;
        in.target_language = GLSLANG_TARGET_SPV;
        in.target_language_version = GLSLANG_TARGET_SPV_1_3;
        in.code = src;
        in.default_version = 450;
        in.default_profile = GLSLANG_NO_PROFILE;
        in.messages = GLSLANG_MSG_DEFAULT_BIT;
        in.resource = glslang_default_resource();

        glslang_shader_t *sh = glslang_shader_create(&in);
        if (!glslang_shader_preprocess(sh, &in) || !glslang_shader_parse(sh, &in)) {
            sysLogPrintf(LOG_ERROR, "Vulkan: %s does not compile:\n%s\n%s", what, glslang_shader_get_info_log(sh), src);
            glslang_shader_delete(sh);
            return VK_NULL_HANDLE;
        }
        glslang_program_t *prog = glslang_program_create();
        glslang_program_add_shader(prog, sh);
        if (!glslang_program_link(prog, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT)) {
            sysLogPrintf(LOG_ERROR, "Vulkan: %s does not link:\n%s", what, glslang_program_get_info_log(prog));
            glslang_program_delete(prog);
            glslang_shader_delete(sh);
            return VK_NULL_HANDLE;
        }
        glslang_program_SPIRV_generate(prog, in.stage);
        std::vector<uint32_t> words(glslang_program_SPIRV_get_size(prog));
        glslang_program_SPIRV_get(prog, words.data());
        glslang_program_delete(prog);
        glslang_shader_delete(sh);

        if (fsFileSize(VK_CACHE_DIR) < 0) {
            fsCreateDir(VK_CACHE_DIR);
        }
        FILE *f = fopen(vk_cache_path, "ab");
        if (f) {
            const uint32_t n = (uint32_t)words.size();
            fwrite(&h, sizeof(h), 1, f);
            fwrite(&n, sizeof(n), 1, f);
            fwrite(words.data(), 4, n, f);
            fclose(f);
        }
        it = vk_spirv_cache.emplace(h, std::move(words)).first;
        vk_shaders_compiled++;
    } else {
        vk_shaders_cached++;
    }

    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    ci.codeSize = it->second.size() * 4;
    ci.pCode = it->second.data();
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(vk_dev, &ci, NULL, &m) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return m;
}

#define VK_PC_BLOCK \
    "layout(push_constant) uniform PC { int frame_count; float noise_scale; ivec2 tex; ivec2 smp; int flags; " \
    "float depth_cut; } pc;"

struct ShaderProgram *gfx_vk_create_and_load_new_shader(uint64_t shader_id0, uint32_t shader_id1) {
    struct CCFeatures cc = { 0 };
    gfx_cc_get_features(shader_id0, shader_id1, &cc);

    static char vs_buf[8192], fs_buf[32768];
    size_t vs_len = 0, fs_len = 0;
    VkProgram prg;
    int loc = 0, vloc = 0;

    perfCount(PERFCOUNT_SHADERS, 1);

    auto attrib = [&](const char *type, const char *name, int floats, int packed) {
        vs_len += sprintf(vs_buf + vs_len, "layout(location = %d) in %s a%s;\n", loc, type, name);
        prg.attrib_sizes[loc] = (uint8_t)floats;
        prg.attrib_packed[loc] = (uint8_t)packed;
        prg.num_floats += floats;
        loc++;
    };
    auto varying = [&](const char *type, const char *name) {
        vs_len += sprintf(vs_buf + vs_len, "layout(location = %d) out %s v%s;\n", vloc, type, name);
        fs_len += sprintf(fs_buf + fs_len, "layout(location = %d) in %s v%s;\n", vloc, type, name);
        vloc++;
    };

    // Both stages
    append_line(vs_buf, &vs_len, "#version 450");
    append_line(vs_buf, &vs_len, VK_PC_BLOCK);

    append_line(fs_buf, &fs_len, "#version 450");
    append_line(fs_buf, &fs_len, VK_PC_BLOCK);
    fs_len += sprintf(fs_buf + fs_len, "layout(set = 0, binding = 0) uniform texture2D uTex[%u];\n", vk_max_tex_slots);
    fs_len += sprintf(fs_buf + fs_len, "layout(set = 0, binding = 1) uniform sampler uSmp[%d];\n", VK_MAX_SMP_SLOTS);
    append_line(fs_buf, &fs_len, "#define TEX0 sampler2D(uTex[pc.tex.x], uSmp[pc.smp.x])");
    append_line(fs_buf, &fs_len, "#define TEX1 sampler2D(uTex[pc.tex.y], uSmp[pc.smp.y])");
    append_line(fs_buf, &fs_len, "#define frame_count pc.frame_count");
    append_line(fs_buf, &fs_len, "#define noise_scale pc.noise_scale");
    append_line(fs_buf, &fs_len, "#define WRAP(x, low, high) mod((x)-(low), (high)-(low)) + (low)");

    attrib("vec4", "VtxPos", 4, 0);
    char name[32];
    for (int i = 0; i < 2; i++) {
        if (cc.used_textures[i]) {
            sprintf(name, "TexCoord%d", i);
            attrib("vec2", name, 2, 0);
            varying("vec2", name);
            for (int j = 0; j < 2; j++) {
                if (cc.clamp[i][j]) {
                    sprintf(name, "TexClamp%s%d", j == 0 ? "S" : "T", i);
                    attrib("float", name, 1, 0);
                    varying("float", name);
                }
            }
        }
    }
    // (packed vertex colours: 4 bytes in a float's place)
    if (cc.opt_fog) {
        attrib("vec4", "Fog", 1, 1);
        varying("vec4", "Fog");
    }
    if (cc.opt_grayscale) {
        attrib("vec4", "GrayscaleColor", 1, 1);
        varying("vec4", "GrayscaleColor");
    }
    for (int i = 0; i < cc.num_inputs; i++) {
        sprintf(name, "Input%d", i + 1);
        attrib(cc.opt_alpha ? "vec4" : "vec3", name, 1, 1);
        varying(cc.opt_alpha ? "vec4" : "vec3", name);
    }
    prg.num_attribs = (uint8_t)loc;

    // Vertex shader
    append_line(vs_buf, &vs_len, "void main() {");
    for (int i = 0; i < 2; i++) {
        if (cc.used_textures[i]) {
            vs_len += sprintf(vs_buf + vs_len, "    vTexCoord%d = aTexCoord%d;\n", i, i);
            for (int j = 0; j < 2; j++) {
                if (cc.clamp[i][j]) {
                    vs_len += sprintf(vs_buf + vs_len, "    vTexClamp%s%d = aTexClamp%s%d;\n", j == 0 ? "S" : "T", i, j == 0 ? "S" : "T", i);
                }
            }
        }
    }
    if (cc.opt_fog) {
        append_line(vs_buf, &vs_len, "    vFog = aFog;");
    }
    if (cc.opt_grayscale) {
        append_line(vs_buf, &vs_len, "    vGrayscaleColor = aGrayscaleColor;");
    }
    for (int i = 0; i < cc.num_inputs; i++) {
        vs_len += sprintf(vs_buf + vs_len, "    vInput%d = aInput%d;\n", i + 1, i + 1);
    }
    append_line(vs_buf, &vs_len, "    gl_Position = aVtxPos;");
    if (!vk_have_clip_control) {
        // OpenGL's clip space: z from -w to w
        append_line(vs_buf, &vs_len, "    gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;");
    }
    append_line(vs_buf, &vs_len, "}");

    // Fragment shader
    append_line(fs_buf, &fs_len, "vec4 filter3point(texture2D t, sampler s, vec2 uv, vec2 ts) {");
    append_line(fs_buf, &fs_len, "    vec2 offset = fract(uv * ts - vec2(0.5));");
    append_line(fs_buf, &fs_len, "    offset -= step(1.0, offset.x + offset.y);");
    append_line(fs_buf, &fs_len, "    vec4 c0 = texture(sampler2D(t, s), uv - offset / ts);");
    append_line(fs_buf, &fs_len, "    vec4 c1 = texture(sampler2D(t, s), uv - vec2(offset.x - sign(offset.x), offset.y) / ts);");
    append_line(fs_buf, &fs_len, "    vec4 c2 = texture(sampler2D(t, s), uv - vec2(offset.x, offset.y - sign(offset.y)) / ts);");
    append_line(fs_buf, &fs_len, "    return c0 + abs(offset.x) * (c1 - c0) + abs(offset.y) * (c2 - c0);");
    append_line(fs_buf, &fs_len, "}");
    append_line(fs_buf, &fs_len, "float random(in vec3 value) {");
    append_line(fs_buf, &fs_len, "    float random = dot(sin(value), vec3(12.9898, 78.233, 37.719));");
    append_line(fs_buf, &fs_len, "    return fract(sin(random) * 143758.5453);");
    append_line(fs_buf, &fs_len, "}");
    append_line(fs_buf, &fs_len, "layout(location = 0) out vec4 outColor;");
    append_line(fs_buf, &fs_len, "void main() {");

    for (int i = 0; i < 2; i++) {
        if (!cc.used_textures[i]) {
            continue;
        }
        const bool s = cc.clamp[i][0], t = cc.clamp[i][1];
        fs_len += sprintf(fs_buf + fs_len, "    vec2 texSize%d = vec2(textureSize(TEX%d, 0));\n", i, i);
        if (!s && !t) {
            fs_len += sprintf(fs_buf + fs_len, "    vec2 vTexCoordAdj%d = vTexCoord%d;\n", i, i);
        } else if (s && t) {
            fs_len += sprintf(fs_buf + fs_len, "    vec2 vTexCoordAdj%d = clamp(vTexCoord%d, 0.5 / texSize%d, vec2(vTexClampS%d, vTexClampT%d));\n", i, i, i, i, i);
        } else if (s) {
            fs_len += sprintf(fs_buf + fs_len, "    vec2 vTexCoordAdj%d = vec2(clamp(vTexCoord%d.s, 0.5 / texSize%d.s, vTexClampS%d), vTexCoord%d.t);\n", i, i, i, i, i);
        } else {
            fs_len += sprintf(fs_buf + fs_len, "    vec2 vTexCoordAdj%d = vec2(vTexCoord%d.s, clamp(vTexCoord%d.t, 0.5 / texSize%d.t, vTexClampT%d));\n", i, i, i, i, i);
        }
        if (cc.opt_blur) {
            // the blur behind the menus: 16 taps
            fs_len += sprintf(fs_buf + fs_len,
                "    vec4 texVal%d;\n    {\n        vec4 cw = vec4(0.0);\n        for (int i = 0; i < 16; ++i) {\n"
                "            vec2 xy = vec2(float(i & 3), float(i >> 2));\n"
                "            float w = 0.009947 - length(xy) * 0.001;\n"
                "            vec4 tex = texture(TEX%d, vTexCoordAdj%d + (vec2(-1.5) + xy) / texSize%d);\n"
                "            cw += vec4(tex.rgb * w, w);\n        }\n"
                "        texVal%d = vec4(cw.rgb / cw.a, 1.0);\n    }\n", i, i, i, i, i);
        } else {
            fs_len += sprintf(fs_buf + fs_len, "    vec4 texVal%d = (pc.flags & %d) != 0 ? filter3point(uTex[pc.tex.%c], uSmp[pc.smp.%c], vTexCoordAdj%d, texSize%d)"
                                               " : texture(TEX%d, vTexCoordAdj%d);\n", i, i == 0 ? VKF_3POINT0 : VKF_3POINT1, "xy"[i], "xy"[i], i, i, i, i);
        }
    }

    // (from 0: a first cycle that adds COMBINED, as Clocktown's pool water does, reads it before
    // anything was put there - OpenGL drivers give 0, a Vulkan driver anything, and it was lost)
    append_line(fs_buf, &fs_len, cc.opt_alpha ? "    vec4 texel = vec4(0.0);" : "    vec3 texel = vec3(0.0);");
    for (int c = 0; c < (cc.opt_2cyc ? 2 : 1); c++) {
        append_str(fs_buf, &fs_len, "    texel = ");
        if (!cc.color_alpha_same[c] && cc.opt_alpha) {
            append_str(fs_buf, &fs_len, "vec4(");
            append_formula(fs_buf, &fs_len, cc.c[c], cc.do_single[c][0], cc.do_multiply[c][0], cc.do_mix[c][0], false, false, true);
            append_str(fs_buf, &fs_len, ", ");
            append_formula(fs_buf, &fs_len, cc.c[c], cc.do_single[c][1], cc.do_multiply[c][1], cc.do_mix[c][1], true, true, true);
            append_str(fs_buf, &fs_len, ")");
        } else {
            append_formula(fs_buf, &fs_len, cc.c[c], cc.do_single[c][0], cc.do_multiply[c][0], cc.do_mix[c][0], cc.opt_alpha, false, cc.opt_alpha);
        }
        append_line(fs_buf, &fs_len, ";");
        if (c == 0) {
            append_line(fs_buf, &fs_len, "    texel = WRAP(texel, -1.01, 1.01);");
        }
    }
    append_line(fs_buf, &fs_len, "    texel = WRAP(texel, -0.51, 1.51);");
    append_line(fs_buf, &fs_len, "    texel = clamp(texel, 0.0, 1.0);");
    if (cc.opt_fog) {
        append_line(fs_buf, &fs_len, cc.opt_alpha ? "    texel = vec4(mix(texel.rgb, vFog.rgb, vFog.a), texel.a);"
                                                  : "    texel = mix(texel, vFog.rgb, vFog.a);");
    }
    if (cc.opt_texture_edge && cc.opt_alpha) {
        append_line(fs_buf, &fs_len, "    if (texel.a > 0.19) texel.a = 1.0; else discard;");
    }
    if (cc.opt_alpha && cc.opt_noise) {
        append_line(fs_buf, &fs_len, "    texel.a *= floor(clamp(random(vec3(floor(gl_FragCoord.xy * noise_scale), float(frame_count))) + texel.a, 0.0, 1.0));");
    }
    if (cc.opt_grayscale) {
        append_line(fs_buf, &fs_len, "    float intensity = (texel.r + texel.g + texel.b) / 3.0;");
        append_line(fs_buf, &fs_len, "    vec3 new_texel = vGrayscaleColor.rgb * intensity;");
        append_line(fs_buf, &fs_len, "    texel.rgb = mix(texel.rgb, new_texel, vGrayscaleColor.a);");
    }
    if (cc.opt_alpha) {
        if (cc.opt_alpha_threshold) {
            append_line(fs_buf, &fs_len, "    if (texel.a < 8.0 / 256.0) discard;");
        }
        if (cc.opt_invisible) {
            append_line(fs_buf, &fs_len, "    texel.a = 0.0;");
        }
        append_line(fs_buf, &fs_len, "    if (pc.depth_cut > 0.0 && texel.a < pc.depth_cut) discard;");
        append_line(fs_buf, &fs_len, "    outColor = texel;");
    } else {
        append_line(fs_buf, &fs_len, "    outColor = vec4(texel, 1.0);");
    }
    append_line(fs_buf, &fs_len, "}");
    vs_buf[vs_len] = '\0';
    fs_buf[fs_len] = '\0';

    prg.vs = vk_compile(vs_buf, false, "a vertex shader");
    prg.fs = vk_compile(fs_buf, true, "a fragment shader");
    if (!prg.vs || !prg.fs) {
        vk_fail("shader %llx/%x could not be made", (unsigned long long)shader_id0, shader_id1);
    }
    prg.num_inputs = (uint8_t)cc.num_inputs;
    prg.used_textures[0] = cc.used_textures[0];
    prg.used_textures[1] = cc.used_textures[1];
    prg.has_alpha = cc.opt_alpha;

    VkProgram *p = &vk_programs[std::make_pair(shader_id0, shader_id1)];
    *p = prg;
    vk_cur_prg = p;
    return (struct ShaderProgram *)p;
}

struct ShaderProgram *gfx_vk_lookup_shader(uint64_t shader_id0, uint32_t shader_id1) {
    auto it = vk_programs.find(std::make_pair(shader_id0, shader_id1));
    return it == vk_programs.end() ? NULL : (struct ShaderProgram *)&it->second;
}

void gfx_vk_shader_get_info(struct ShaderProgram *sp, uint8_t *num_inputs, bool used_textures[2]) {
    VkProgram *p = (VkProgram *)sp;
    *num_inputs = p->num_inputs;
    used_textures[0] = p->used_textures[0];
    used_textures[1] = p->used_textures[1];
}

void gfx_vk_unload_shader(struct ShaderProgram *old_prg) {
}

void gfx_vk_load_shader(struct ShaderProgram *new_prg) {
    vk_cur_prg = (VkProgram *)new_prg;
}

void vk_destroy_pipelines(void) {
    for (auto &kv : vk_programs) {
        for (auto &pp : kv.second.pipelines) {
            const VkPipeline p = pp.second;
            vk_defer([=]() { vkDestroyPipeline(vk_dev, p, NULL); });
        }
        kv.second.pipelines.clear();
    }
    vk_bound_pipeline = VK_NULL_HANDLE;
}

void gfx_vk_clear_shaders(void) {
    vk_destroy_pipelines();
    for (auto &kv : vk_programs) {
        const VkShaderModule vs = kv.second.vs, fs = kv.second.fs;
        vk_defer([=]() {
            vkDestroyShaderModule(vk_dev, vs, NULL);
            vkDestroyShaderModule(vk_dev, fs, NULL);
        });
    }
    vk_programs.clear();
    vk_cur_prg = NULL;
}

// ---------------------------------------------------------------------------------------------
// Pipelines: one per shader and per blend, depth, stencil and target state, the first time it draws
// ---------------------------------------------------------------------------------------------
VkPipeline vk_create_pipeline(VkShaderModule vsm, VkShaderModule fsm, const VkVertexInputBindingDescription *binding,
                              const VkVertexInputAttributeDescription *attrs, uint32_t num_attrs, int blend,
                              bool depth_test, bool depth_write, VkCompareOp op, bool bias, int target, uint32_t samples,
                              int stencil, bool color_writes) {
    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vsm;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fsm;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = binding;
    vi.vertexAttributeDescriptionCount = num_attrs;
    vi.pVertexAttributeDescriptions = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportDepthClipControlCreateInfoEXT clipc = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT };
    clipc.negativeOneToOne = VK_TRUE;
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    if (vk_have_clip_control) {
        vp.pNext = &clipc;
    }

    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.depthClampEnable = vk_have_depth_clamp ? VK_TRUE : VK_FALSE;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.depthBiasEnable = bias ? VK_TRUE : VK_FALSE;
    rs.lineWidth = 1.f;

    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = (VkSampleCountFlagBits)samples;

    const bool has_depth = target == VK_T_FB_DEPTH;
    const bool has_stencil = has_depth && vk_has_stencil(vk_depth_format);
    VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    ds.depthTestEnable = (depth_test && has_depth) ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = (depth_test && depth_write && has_depth) ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = op;
    if (!has_stencil) {
        stencil = VKS_NONE;
    }
    if (stencil != VKS_NONE) {
        // (the reference, compare and write masks are set as each draw is made)
        VkStencilOpState so = {};
        so.failOp = so.depthFailOp = VK_STENCIL_OP_KEEP;
        so.passOp = (stencil == VKS_MARK || stencil == VKS_CLAMP1) ? VK_STENCIL_OP_REPLACE : VK_STENCIL_OP_KEEP;
        so.compareOp = (stencil == VKS_MARK || stencil == VKS_CLAMP1) ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_EQUAL;
        ds.stencilTestEnable = VK_TRUE;
        ds.front = ds.back = so;
    }

    VkPipelineColorBlendAttachmentState att = {};
    att.colorWriteMask = color_writes ? 0xf : 0;
    if (blend == 1) {
        att.blendEnable = VK_TRUE;
        att.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        att.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    } else if (blend == 2) {
        att.blendEnable = VK_TRUE;
        att.srcColorBlendFactor = att.srcAlphaBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        att.dstColorBlendFactor = att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    }
    att.colorBlendOp = att.alphaBlendOp = VK_BLEND_OP_ADD;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1;
    cb.pAttachments = &att;

    const VkDynamicState dyn_states[6] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK };
    VkPipelineDynamicStateCreateInfo dyn = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    dyn.dynamicStateCount = stencil != VKS_NONE ? 6 : 3;
    dyn.pDynamicStates = dyn_states;

    const VkFormat color_format = VK_TEX_FORMAT;
    VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
    ri.colorAttachmentCount = 1;
    ri.pColorAttachmentFormats = &color_format;
    ri.depthAttachmentFormat = has_depth ? vk_depth_format : VK_FORMAT_UNDEFINED;
    ri.stencilAttachmentFormat = has_stencil ? vk_depth_format : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    ci.pNext = &ri;
    ci.stageCount = 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dyn;
    ci.layout = vk_layout;

    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(vk_dev, vk_pcache, 1, &ci, NULL, &p) != VK_SUCCESS) {
        vk_fail("vkCreateGraphicsPipelines failed");
        return VK_NULL_HANDLE;
    }
    vk_pcache_dirty = true;
    return p;
}

int vk_stencil_mode = VKS_NONE; // (the draw being made: gfx_vk_draw_triangles)
bool vk_color_writes = true;

uint32_t vk_samples_log2(uint32_t samples) {
    uint32_t l = 0;
    while ((2u << l) <= samples) {
        l++;
    }
    return l;
}

VkPipeline vk_get_pipeline(void) {
    VkProgram *prg = vk_cur_prg;
    const uint32_t key = (uint32_t)vk_blend | (vk_depth_test ? 4 : 0) | (vk_depth_write ? 8 : 0) | ((uint32_t)vk_depth_op << 4)
                       | (vk_depth_bias ? 0x100 : 0) | ((uint32_t)vk_rendering_class << 9) | (vk_samples_log2(vk_rendering_samples) << 11)
                       | ((uint32_t)vk_stencil_mode << 14) | (vk_color_writes ? 0 : 0x20000);
    for (auto &pp : prg->pipelines) {
        if (pp.first == key) {
            return pp.second;
        }
    }
    VkVertexInputBindingDescription binding = { 0, (uint32_t)prg->num_floats * 4, VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attrs[16];
    uint32_t off = 0;
    for (int i = 0; i < prg->num_attribs; i++) {
        attrs[i].location = (uint32_t)i;
        attrs[i].binding = 0;
        attrs[i].offset = off;
        if (prg->attrib_packed[i]) {
            attrs[i].format = VK_FORMAT_R8G8B8A8_UNORM;
        } else {
            attrs[i].format = prg->attrib_sizes[i] == 4 ? VK_FORMAT_R32G32B32A32_SFLOAT
                            : prg->attrib_sizes[i] == 2 ? VK_FORMAT_R32G32_SFLOAT : VK_FORMAT_R32_SFLOAT;
        }
        off += prg->attrib_sizes[i] * 4;
    }
    VkPipeline p = vk_create_pipeline(prg->vs, prg->fs, &binding, attrs, prg->num_attribs, vk_blend, vk_depth_test,
                                      vk_depth_write, vk_depth_op, vk_depth_bias, vk_rendering_class, vk_rendering_samples,
                                      vk_stencil_mode, vk_color_writes);
    prg->pipelines.push_back({ key, p });
    return p;
}

// ---------------------------------------------------------------------------------------------
// Rendering to a framebuffer
// ---------------------------------------------------------------------------------------------
int vk_clamp_ref; // the decal edge clamp's stencil values (1..127): each clamped draw its own
int vk_clamp_fb = -1;

// Begins (or goes on with) the pass on the current framebuffer. False: nothing to draw to
bool vk_ensure_rendering(void) {
    if (vk_broken) {
        return false;
    }
    if (vk_rendering) {
        return true;
    }
    if (vk_cur_fb < 0 || vk_cur_fb >= (int)vk_fbs.size()) {
        return false;
    }
    VkFb &fb = vk_fbs[vk_cur_fb];
    VkImg &target = fb.msaa > 1 ? fb.ms : fb.color[fb.cur];
    if (!target.image || fb.width == 0) {
        return false;
    }
    const bool with_depth = fb.has_depth && fb.depth.image;
    const VkCommandBuffer cb = vk_cmd();

    const bool clear_color = fb.clear_color || target.layout == VK_IMAGE_LAYOUT_UNDEFINED;
    if (target.layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        vk_barrier(cb, target.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, clear_color ? VK_IMAGE_LAYOUT_UNDEFINED : target.layout,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        target.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    const bool clear_depth = with_depth && (fb.clear_depth || fb.depth.layout == VK_IMAGE_LAYOUT_UNDEFINED);
    if (with_depth && fb.depth.layout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
        vk_barrier(cb, fb.depth.image, fb.depth.aspect, 0, 1, clear_depth ? VK_IMAGE_LAYOUT_UNDEFINED : fb.depth.layout,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        fb.depth.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }

    VkRenderingAttachmentInfo color = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    color.imageView = target.view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = clear_color ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color.float32[3] = 1.f;

    VkRenderingAttachmentInfo depth = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    depth.imageView = fb.depth.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp = clear_depth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil.depth = 1.f;
    depth.clearValue.depthStencil.stencil = 0;
    VkRenderingAttachmentInfo stencil = depth; // (the same image: its stencil, cleared with the depth)
    const bool with_stencil = with_depth && vk_has_stencil(vk_depth_format);
    if (clear_depth) {
        vk_clamp_ref = 0;
    }

    VkRenderingInfo ri = { VK_STRUCTURE_TYPE_RENDERING_INFO };
    ri.renderArea = { { 0, 0 }, { target.width, target.height } };
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &color;
    ri.pDepthAttachment = with_depth ? &depth : NULL;
    ri.pStencilAttachment = with_stencil ? &stencil : NULL;
    vk_begin_rendering_fn(cb, &ri);

    fb.clear_color = fb.clear_depth = false;
    fb.resolved = fb.msaa <= 1;
    vk_rendering = true;
    vk_rendering_class = with_depth ? VK_T_FB_DEPTH : VK_T_FB;
    vk_rendering_samples = fb.msaa > 1 ? fb.msaa : 1;
    vk_dyn_dirty = true;
    return true;
}

// A clear that was asked for but that nothing was drawn after: done now
void vk_flush_clears(int fb_id) {
    if (fb_id >= 0 && fb_id < (int)vk_fbs.size() && (vk_fbs[fb_id].clear_color || vk_fbs[fb_id].clear_depth)) {
        const int keep = vk_cur_fb;
        if (vk_rendering && keep != fb_id) {
            vk_end_rendering();
        }
        vk_cur_fb = fb_id;
        vk_ensure_rendering();
        if (keep != fb_id) {
            vk_end_rendering();
        }
        vk_cur_fb = keep;
        vk_fbs[fb_id].clear_color = vk_fbs[fb_id].clear_depth = false;
    }
}

// A framebuffer's picture, single-sampled: with MSAA, what was drawn resolved into it first
VkImg &vk_fb_picture(int fb_id, int which) {
    VkFb &fb = vk_fbs[fb_id];
    vk_flush_clears(fb_id);
    if (fb.msaa > 1 && fb.ms.image && !fb.resolved && fb.ms.layout != VK_IMAGE_LAYOUT_UNDEFINED) {
        VkImg &dst = fb.color[fb.cur];
        vk_image_to(fb.ms, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vk_image_to(dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageResolve res = {};
        res.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        res.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        res.extent = { fb.width, fb.height, 1 };
        vkCmdResolveImage(vk_cmd(), fb.ms.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.image,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &res);
        fb.resolved = true;
    }
    return fb.color[which];
}

void vk_apply_dynamic(VkCommandBuffer cb) {
    if (!vk_dyn_dirty) {
        return;
    }
    vk_dyn_dirty = false;
    const VkFb &fb = vk_fbs[vk_cur_fb];
    const int W = (int)fb.width, H = (int)fb.height;
    // (OpenGL's row order: row 0 is the bottom, as a viewport's y counts)
    VkViewport vp;
    vp.x = (float)vk_viewport[0];
    vp.y = (float)vk_viewport[1];
    vp.width = (float)std::max(vk_viewport[2], 1);
    vp.height = (float)std::max(vk_viewport[3], 1);
    vp.minDepth = vk_depth_near;
    vp.maxDepth = vk_depth_far;
    const int sx0 = std::max(vk_scissor[0], 0), sx1 = std::min(vk_scissor[0] + vk_scissor[2], W);
    const int sy0 = std::max(vk_scissor[1], 0), sy1 = std::min(vk_scissor[1] + vk_scissor[3], H);
    VkRect2D sc = { { sx0, sy0 }, { (uint32_t)std::max(sx1 - sx0, 0), (uint32_t)std::max(sy1 - sy0, 0) } };
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdSetDepthBias(cb, vk_depth_bias ? -2.f : 0.f, 0.f, 0.f); // (OpenGL's polygon offset 0, -2: decals)
}

const char *gfx_vk_get_name(void) {
    return "Vulkan";
}

int gfx_vk_get_max_texture_size(void) {
    return vk_ok ? (int)vk_props.limits.maxImageDimension2D : 4096;
}

struct GfxClipParameters gfx_vk_get_clip_parameters(void) {
    // as OpenGL: the depth in its range, and the game's own framebuffers drawn upside down
    return { false, vk_cur_fb >= 0 && vk_cur_fb < (int)vk_fbs.size() && vk_fbs[vk_cur_fb].invert_y };
}

uint32_t gfx_vk_new_texture(void) {
    uint32_t id;
    if (!vk_free_tex_ids.empty()) {
        id = vk_free_tex_ids.back();
        vk_free_tex_ids.pop_back();
    } else {
        id = (uint32_t)vk_textures.size();
        vk_textures.emplace_back();
    }
    vk_textures[id] = VkTex();
    vk_textures[id].live = true;
    return id;
}

void gfx_vk_delete_texture(uint32_t id) {
    if (id < vk_textures.size() && vk_textures[id].live) {
        vk_image_destroy(vk_textures[id].img);
        vk_textures[id].live = false;
        vk_free_tex_ids.push_back(id);
        for (int i = 0; i < 2; i++) {
            if (vk_bound[i].kind == VK_BIND_TEXTURE && vk_bound[i].id == id) {
                vk_bound[i].kind = VK_BIND_NONE;
            }
        }
    }
}

bool vk_bound_linear[2]; // the tiles' textures are filtered (three-point, when that is the mode)

void gfx_vk_select_texture(int tile, uint32_t texture_id, bool linear_filter) {
    vk_bound_linear[tile & 1] = linear_filter;
    vk_active_tile = tile & 1;
    vk_bound[vk_active_tile].kind = VK_BIND_TEXTURE;
    vk_bound[vk_active_tile].id = texture_id;
}

// (a new image every time: the upload runs before the frame's drawing, so an image that was
// drawn with earlier this frame must not change under those draws)
void gfx_vk_upload_texture(const uint8_t *rgba32_buf, uint32_t width, uint32_t height, bool gen_mipmaps) {
    const VkBinding &b = vk_bound[vk_active_tile];
    if (vk_broken || b.kind != VK_BIND_TEXTURE || b.id >= vk_textures.size() || width == 0 || height == 0) {
        return;
    }
    VkTex &t = vk_textures[b.id];
    uint32_t mips = 1;
    if (gen_mipmaps) {
        for (uint32_t d = std::max(width, height); d > 1; d >>= 1) {
            mips++;
        }
    }
    const VkCommandBuffer cb = vk_upload_cmd();
    vk_image_destroy(t.img);
    if (!vk_image_create(t.img, width, height, mips, VK_TEX_FORMAT,
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, true)) {
        return;
    }
    VkBuffer sbuf;
    VkDeviceSize soff;
    uint8_t *sptr;
    const VkDeviceSize bytes = (VkDeviceSize)width * height * 4;
    if (!vk_ring_alloc(vk_slots[vk_slot].staging, bytes, 16, VK_STAGING_CHUNK, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &sbuf, &soff, &sptr)) {
        return;
    }
    memcpy(sptr, rgba32_buf, bytes);

    vk_barrier(cb, t.img.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region = {};
    region.bufferOffset = soff;
    region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    region.imageExtent = { width, height, 1 };
    vkCmdCopyBufferToImage(cb, sbuf, t.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    int32_t mw = (int32_t)width, mh = (int32_t)height;
    for (uint32_t m = 1; m < mips; m++) {
        vk_barrier(cb, t.img.image, VK_IMAGE_ASPECT_COLOR_BIT, m - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkImageBlit blit = {};
        blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m - 1, 0, 1 };
        blit.srcOffsets[1] = { mw, mh, 1 };
        mw = std::max(mw / 2, 1);
        mh = std::max(mh / 2, 1);
        blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 };
        blit.dstOffsets[1] = { mw, mh, 1 };
        vkCmdBlitImage(cb, t.img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    }
    if (mips > 1) {
        vk_barrier(cb, t.img.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, mips - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    vk_barrier(cb, t.img.image, VK_IMAGE_ASPECT_COLOR_BIT, mips - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    t.img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

int vk_wrap(uint32_t cm) {
    switch (cm) {
        case G_TX_NOMIRROR | G_TX_CLAMP: return 2;
        case G_TX_MIRROR | G_TX_WRAP: return 1;
        case G_TX_MIRROR | G_TX_CLAMP: return vk_have_mirror_clamp ? 3 : 2;
    }
    return 0;
}

void gfx_vk_set_sampler_parameters(int tile, bool linear_filter, uint32_t cms, uint32_t cmt, bool mipmaps) {
    mipmaps = mipmaps && vk_mipmap_mode != MIPMAP_DISABLED && vk_filter_mode != FILTER_THREE_POINT;
    const bool linear = linear_filter && vk_filter_mode == FILTER_LINEAR; // (three-point: the shader filters point samples)
    const int aniso = (vk_anisotropy > 1 && linear) ? vk_anisotropy : 1;
    const int32_t s = vk_get_sampler(linear, mipmaps ? (int)vk_mipmap_mode : 0, vk_wrap(cms), vk_wrap(cmt), aniso);
    const VkBinding &b = vk_bound[tile & 1];
    if (b.kind == VK_BIND_TEXTURE && b.id < vk_textures.size()) {
        vk_textures[b.id].sampler = s;
    } else if (b.kind == VK_BIND_FB && b.id < vk_fbs.size()) {
        vk_fbs[b.id].sampler = s;
    }
}

bool vk_cur_decal, vk_cur_xlu_z, vk_cur_depth_test; // (for the decal clamp and the translucent depth pass)

void gfx_vk_set_depth_mode(bool depth_test, bool depth_update, bool depth_compare, bool depth_source_prim, uint16_t zmode) {
    vk_cur_decal = depth_test && depth_compare && zmode == ZMODE_DEC;
    vk_cur_xlu_z = depth_test && depth_compare && zmode == ZMODE_XLU;
    vk_cur_depth_test = depth_test && depth_compare;
    vk_depth_test = depth_test;
    vk_depth_write = depth_update;
    vk_depth_bias = false;
    vk_depth_op = VK_COMPARE_OP_ALWAYS;
    if (depth_test && depth_compare) {
        switch (zmode) {
            case ZMODE_INTER:
                vk_depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
                break;
            case ZMODE_OPA:
            case ZMODE_XLU:
                vk_depth_op = depth_source_prim ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_LESS;
                break;
            case ZMODE_DEC:
                vk_depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
                vk_depth_bias = true;
                break;
        }
    }
    vk_dyn_dirty = true;
}

void gfx_vk_set_depth_range(float znear, float zfar) {
    vk_depth_near = znear;
    vk_depth_far = zfar;
    vk_dyn_dirty = true;
}

void gfx_vk_set_viewport(int x, int y, int width, int height) {
    vk_viewport[0] = x; vk_viewport[1] = y; vk_viewport[2] = width; vk_viewport[3] = height;
    vk_dyn_dirty = true;
}

void gfx_vk_set_scissor(int x, int y, int width, int height) {
    vk_scissor[0] = x; vk_scissor[1] = y; vk_scissor[2] = width; vk_scissor[3] = height;
    vk_dyn_dirty = true;
}

void gfx_vk_set_use_alpha(bool use_alpha, bool modulate) {
    vk_blend = modulate ? 2 : (use_alpha ? 1 : 0);
}

void vk_resolve_binding(const VkBinding &b, int32_t *tex, int32_t *smp) {
    *tex = 0;
    *smp = 0;
    if (b.kind == VK_BIND_TEXTURE && b.id < vk_textures.size() && vk_textures[b.id].img.image) {
        *tex = vk_textures[b.id].img.slot;
        *smp = vk_textures[b.id].sampler;
    } else if (b.kind == VK_BIND_FB && b.id < vk_fbs.size() && (int)b.id != vk_cur_fb && vk_fbs[b.id].color[vk_fbs[b.id].cur].image) {
        VkFb &fb = vk_fbs[b.id];
        if (fb.color[fb.cur].layout == VK_IMAGE_LAYOUT_UNDEFINED && (fb.msaa <= 1 || fb.ms.layout == VK_IMAGE_LAYOUT_UNDEFINED)
                && !fb.clear_color) {
            return; // never drawn to: the black stand-in
        }
        VkImg &pic = vk_fb_picture((int)b.id, fb.cur);
        vk_image_to(pic, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        *tex = pic.slot;
        *smp = fb.sampler;
    }
}

int vk_prop_mask;        // G_PROPMASK_EXT: 0, 1 mark, 2 use
bool vk_prop_clear;

void gfx_vk_draw_triangles(float buf_vbo[], size_t buf_vbo_len, size_t buf_vbo_num_tris) {
    VkProgram *prg = vk_cur_prg;
    if (vk_broken || !prg || !prg->vs || !prg->fs || buf_vbo_num_tris == 0) {
        return;
    }
    VkPush push;
    int32_t tex[2] = { 0, 0 }, smp[2] = { 0, 0 };
    for (int i = 0; i < 2; i++) {
        if (prg->used_textures[i]) {
            vk_resolve_binding(vk_bound[i], &tex[i], &smp[i]);
        }
    }
    if (!vk_ensure_rendering()) {
        return;
    }
    const VkCommandBuffer cb = vk_cmd();
    const uint32_t stride = (uint32_t)prg->num_floats * 4;
    const VkDeviceSize bytes = buf_vbo_len * sizeof(float);
    VkBuffer vbuf;
    VkDeviceSize voff;
    uint8_t *vptr;
    if (!vk_ring_alloc(vk_slots[vk_slot].vertex, bytes, stride, VK_VERTEX_CHUNK, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vbuf, &voff, &vptr)) {
        return;
    }
    memcpy(vptr, buf_vbo, bytes);

    push.frame_count = (int32_t)vk_frame_count;
    push.noise_scale = vk_noise_scale;
    push.tex[0] = tex[0];
    push.tex[1] = tex[1];
    push.smp[0] = smp[0];
    push.smp[1] = smp[1];
    push.flags = 0;
    push.depth_cut = 0.f;
    if (vk_filter_mode == FILTER_THREE_POINT) {
        for (int i = 0; i < 2; i++) {
            if (prg->used_textures[i] && vk_bound[i].kind == VK_BIND_TEXTURE && vk_bound_linear[i]) {
                push.flags |= i == 0 ? VKF_3POINT0 : VKF_3POINT1;
            }
        }
    }
    const uint32_t count = (uint32_t)(3 * buf_vbo_num_tris);

    // one draw of these vertices with the pipeline for the state as it is now
    // (sref >= 0: the stencil's reference, compare and write masks, for a pipeline that uses it;
    // big_bias: the decal clamp's second pass)
    auto draw = [&](VkBuffer buf, VkDeviceSize off, int sref = -1, uint32_t scompare = 0, uint32_t swrite = 0,
                    bool big_bias = false) -> bool {
        const VkPipeline pipe = vk_get_pipeline();
        if (!pipe) {
            return false;
        }
        if (pipe != vk_bound_pipeline) {
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            vk_bound_pipeline = pipe;
        }
        if (buf != vk_bound_vbuf) {
            const VkDeviceSize zero = 0;
            vkCmdBindVertexBuffers(cb, 0, 1, &buf, &zero);
            vk_bound_vbuf = buf;
        }
        vk_apply_dynamic(cb);
        if (sref >= 0) {
            vkCmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, (uint32_t)sref);
            vkCmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, scompare);
            vkCmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, swrite);
        }
        if (big_bias) {
            vkCmdSetDepthBias(cb, 16384.f, 0.f, 1.f); // (as the OpenGL renderer's polygon offset 1, 16384)
            vk_dyn_dirty = true; // (as the state says, at the next draw)
        }
        vkCmdPushConstants(cb, vk_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
        vkCmdDraw(cb, count, 1, (uint32_t)(off / stride), 0);
        return true;
    };

    // (the stencil's uses: drawing with a depth buffer that has one)
    const bool stencil_ok = vk_has_stencil(vk_depth_format) && vk_rendering_class == VK_T_FB_DEPTH;
    auto clear_stencil = [&]() {
        VkClearAttachment att = {};
        att.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
        const VkFb &cfb = vk_fbs[vk_cur_fb];
        const VkClearRect rect = { { { 0, 0 }, { cfb.width, cfb.height } }, 0, 1 };
        vkCmdClearAttachments(cb, 1, &att, 1, &rect);
        vk_clamp_fb = vk_cur_fb;
        vk_clamp_ref = 0;
    };

    // MOD: object decals - an object marks its pixels (stencil bit 0x80), its decals keep to them.
    // The last object's marks are cleared first (and with them the decal clamp's values)
    if (vk_prop_mask == 1 && stencil_ok) {
        if (vk_prop_clear) {
            clear_stencil();
            vk_prop_clear = false;
        }
        vk_stencil_mode = VKS_MARK;
        draw(vbuf, voff, VK_PROPMASK_BIT, VK_PROPMASK_BIT, VK_PROPMASK_BIT);
        vk_stencil_mode = VKS_NONE;
        return;
    }
    const bool propmask = vk_prop_mask == 2 && stencil_ok;

    // MOD: decal edge clamp - a decal only where the surface under it is at its depth: pass 1
    // marks where the surface isn't in front of it, pass 2 draws there where it isn't far behind
    // either (from the decal's depth before its pull). Each draw marks with a value of its own
    if ((vk_cur_decal || vk_cur_xlu_z) && g_DecalClamp && gfx_decal_clamp_scope && !gfx_decal_cut && stencil_ok) {
        if (vk_clamp_fb != vk_cur_fb || vk_clamp_ref >= 127) {
            clear_stencil();
        }
        const uint32_t ref = (uint32_t)++vk_clamp_ref;
        const bool keep_write = vk_depth_write;
        const VkCompareOp keep_op = vk_depth_op;
        const bool keep_bias = vk_depth_bias;

        // 1
        vk_stencil_mode = VKS_CLAMP1;
        vk_color_writes = false;
        vk_depth_write = false;
        vk_depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
        draw(vbuf, voff, (int)ref, 0x7f, 0x7f);

        // 2: the vertices at their depth before the pull
        VkBuffer vbuf2 = vbuf;
        VkDeviceSize voff2 = voff;
        uint8_t *vptr2;
        if (buf_vbo_len % (3 * buf_vbo_num_tris) == 0
                && vk_ring_alloc(vk_slots[vk_slot].vertex, bytes, stride, VK_VERTEX_CHUNK, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vbuf2, &voff2, &vptr2)) {
            const size_t fstride = buf_vbo_len / (3 * buf_vbo_num_tris);
            float *f = (float *)vptr2;
            memcpy(f, buf_vbo, bytes);
            for (size_t v = 0; v < 3 * buf_vbo_num_tris; v++) {
                f[v * fstride + 2] = gfx_decal_raw_z[v];
            }
        }
        vk_stencil_mode = VKS_CLAMP2;
        vk_color_writes = true;
        vk_depth_write = keep_write;
        vk_depth_op = VK_COMPARE_OP_GREATER_OR_EQUAL;
        vk_depth_bias = true;
        draw(vbuf2, voff2, (int)(propmask ? (ref | VK_PROPMASK_BIT) : ref), propmask ? 0xff : 0x7f, 0, true);
        vk_stencil_mode = VKS_NONE;
        vk_depth_op = keep_op;
        vk_depth_bias = keep_bias;
        return;
    }

    if (propmask) {
        vk_stencil_mode = VKS_USE;
        draw(vbuf, voff, VK_PROPMASK_BIT, VK_PROPMASK_BIT, 0);
        vk_stencil_mode = VKS_NONE;
    } else {
        draw(vbuf, voff);
    }

    // MOD: level translucency depth - the level's translucent surfaces (railings, grates) write
    // the depth of their solid texels after they are drawn, so what is behind them stays behind
    if (gfx_xlu_depth_scope && vk_blend == 1 && vk_cur_depth_test && !vk_depth_write && prg->has_alpha
            && vk_rendering_class == VK_T_FB_DEPTH) {
        vk_color_writes = false;
        vk_depth_write = true;
        push.depth_cut = 0.95f;
        draw(vbuf, voff);
        vk_color_writes = true;
        vk_depth_write = false;
    }
}

// ---------------------------------------------------------------------------------------------
// Framebuffers
// ---------------------------------------------------------------------------------------------
int gfx_vk_create_framebuffer(void) {
    vk_fbs.emplace_back();
    return (int)vk_fbs.size() - 1;
}

void gfx_vk_update_framebuffer_parameters(int fb_id, uint32_t width, uint32_t height, uint32_t msaa_level, bool opengl_invert_y,
                                          bool render_target, bool has_depth_buffer, bool can_extract_depth) {
    if (vk_broken || fb_id < 0 || fb_id >= (int)vk_fbs.size()) {
        return;
    }
    VkFb &fb = vk_fbs[fb_id];
    width = std::max(width, 1u);
    height = std::max(height, 1u);
    uint32_t samples = 1;
    while (samples * 2 <= msaa_level && (vk_sample_counts & (samples * 2))) {
        samples *= 2;
    }
    if (fb_id == 0) {
        // the window: never multisampled, always a depth buffer (as OpenGL's)
        samples = 1;
        has_depth_buffer = true;
    }
    fb.invert_y = opengl_invert_y;
    if (fb.width == width && fb.height == height && fb.msaa == samples && fb.has_depth == has_depth_buffer && fb.color[0].image) {
        return;
    }
    if (vk_cur_fb == fb_id) {
        vk_end_rendering();
    }
    if (samples != fb.msaa && msaa_level > 1 && fb_id != 0) {
        sysLogPrintf(LOG_NOTE, "Vulkan: framebuffer %d drawn with %ux MSAA%s", fb_id, samples, samples < msaa_level ? " (the most the device has)" : "");
    }
    for (int c = 0; c < 2; c++) {
        vk_image_destroy(fb.color[c]);
    }
    vk_image_destroy(fb.ms);
    vk_image_destroy(fb.depth);
    fb.width = width;
    fb.height = height;
    fb.msaa = samples;
    fb.has_depth = has_depth_buffer;
    fb.clear_color = fb.clear_depth = false;
    fb.cur = 0;
    fb.resolved = true;
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                                  | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    for (int c = 0; c < (fb_id == 0 ? 2 : 1); c++) {
        vk_image_create(fb.color[c], width, height, 1, VK_TEX_FORMAT, usage, true, 1, true);
    }
    if (samples > 1) {
        vk_image_create(fb.ms, width, height, 1, VK_TEX_FORMAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                        false, samples);
    }
    if (has_depth_buffer) {
        vk_image_create(fb.depth, width, height, 1, vk_depth_format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, false, samples);
    }
    fb.sampler = vk_get_sampler(true, 0, 2, 2, 1);
}

bool gfx_vk_start_draw_to_framebuffer(int fb_id, float noise_scale) {
    if (fb_id < 0 || fb_id >= (int)vk_fbs.size()) {
        return false;
    }
    if (noise_scale != 0.f) {
        vk_noise_scale = 1.f / noise_scale;
    }
    if (fb_id != vk_cur_fb) {
        const int old = vk_cur_fb;
        vk_flush_clears(old);
        vk_end_rendering();
        vk_cur_fb = fb_id;
        vk_dyn_dirty = true;
    }
    return true;
}

void gfx_vk_clear_framebuffer(bool clear_color, bool clear_depth) {
    if (vk_broken || vk_cur_fb < 0 || vk_cur_fb >= (int)vk_fbs.size()) {
        return;
    }
    VkFb &fb = vk_fbs[vk_cur_fb];
    if (!vk_rendering) {
        // as the pass begins: its load operation
        fb.clear_color = fb.clear_color || clear_color;
        fb.clear_depth = fb.clear_depth || clear_depth;
        return;
    }
    VkClearAttachment att[2];
    uint32_t n = 0;
    if (clear_color) {
        att[n] = {};
        att[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        att[n].clearValue.color.float32[3] = 1.f;
        n++;
    }
    if (clear_depth && vk_rendering_class == VK_T_FB_DEPTH) {
        att[n] = {};
        att[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT | (vk_has_stencil(vk_depth_format) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        att[n].clearValue.depthStencil.depth = 1.f;
        n++;
        vk_clamp_ref = 0;
    }
    if (n) {
        VkClearRect rect = { { { 0, 0 }, { fb.width, fb.height } }, 0, 1 };
        vkCmdClearAttachments(vk_cmd(), n, att, 1, &rect);
    }
}

void vk_blit(VkImg &src, VkImg &dst, int sx0, int sy0, int sx1, int sy1, int dx0, int dy0, int dx1, int dy1, VkFilter filter) {
    if (&src == &dst || !src.image || !dst.image) {
        return;
    }
    vk_image_to(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    vk_image_to(dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit blit = {};
    blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    blit.srcOffsets[0] = { sx0, sy0, 0 };
    blit.srcOffsets[1] = { sx1, sy1, 1 };
    blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    blit.dstOffsets[0] = { dx0, dy0, 0 };
    blit.dstOffsets[1] = { dx1, dy1, 1 };
    vkCmdBlitImage(vk_cmd(), src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1, &blit, filter);
}

// The whole of the source's picture into the target (gfx_pc.cpp: the MSAA framebuffer into the
// window, or into a framebuffer of its size)
void gfx_vk_resolve_msaa_color_buffer(int fb_id_target, int fb_id_source) {
    if (vk_broken || fb_id_target < 0 || fb_id_target >= (int)vk_fbs.size() || fb_id_source < 0
            || fb_id_source >= (int)vk_fbs.size() || fb_id_target == fb_id_source) {
        return;
    }
    if (vk_cur_fb == fb_id_target) {
        vk_flush_clears(fb_id_target);
    }
    vk_end_rendering();
    VkFb &dst = vk_fbs[fb_id_target];
    VkImg &from = vk_fb_picture(fb_id_source, vk_fbs[fb_id_source].cur);
    VkImg &to = dst.color[dst.cur];
    vk_blit(from, to, 0, 0, (int)from.width, (int)from.height, 0, 0, (int)to.width, (int)to.height, VK_FILTER_NEAREST);
    dst.clear_color = false;
}

void *gfx_vk_get_framebuffer_texture_id(int fb_id) {
    return (void *)(uintptr_t)fb_id;
}

void gfx_vk_select_texture_fb(int fb_id) {
    if (fb_id < 0 || fb_id >= (int)vk_fbs.size()) {
        return;
    }
    vk_active_tile = 0;
    vk_bound[0].kind = VK_BIND_FB;
    vk_bound[0].id = (uint32_t)fb_id;
    vk_bound_linear[0] = true;
}

// As the OpenGL renderer's: the whole of src scaled into dst, or (left, top >= 0) a rectangle of
// dst's size from there. Coordinates are OpenGL's (y from the bottom of the picture). The
// window's front buffer (use_back false) is the frame on screen
void gfx_vk_copy_framebuffer(int fb_dst, int fb_src, int left, int top, bool flip_y, bool use_back) {
    // MOD: vulkan renderer - a copy that isn't made is logged (a few times): the blur effects
    // (drugged, the menus' background) come from these copies, and some players see none
    static int skiplogs = 0;
    if (vk_broken || fb_dst < 0 || fb_dst >= (int)vk_fbs.size() || fb_src < 0 || fb_src >= (int)vk_fbs.size() || fb_dst == fb_src) {
        if (skiplogs < 8) {
            skiplogs++;
            sysLogPrintf(LOG_NOTE, "Vulkan: framebuffer copy %d -> %d not made (%s, %d framebuffers)", fb_src, fb_dst,
                         vk_broken ? "renderer broken" : "no such framebuffer", (int)vk_fbs.size());
        }
        return;
    }
    VkFb &src = vk_fbs[fb_src];
    VkFb &dst = vk_fbs[fb_dst];
    const bool front = fb_src == 0 && !use_back;
    VkImg &from = front ? src.color[src.cur ^ 1] : vk_fb_picture(fb_src, src.cur);
    VkImg &to = dst.color[dst.cur];
    if (!from.image || !to.image || from.layout == VK_IMAGE_LAYOUT_UNDEFINED) {
        if (skiplogs < 8) {
            skiplogs++;
            sysLogPrintf(LOG_NOTE, "Vulkan: framebuffer copy %d -> %d not made (%s%s%s), from %ux%u to %ux%u", fb_src, fb_dst,
                         !from.image ? "no source image " : "", !to.image ? "no destination image " : "",
                         from.image && from.layout == VK_IMAGE_LAYOUT_UNDEFINED ? (front ? "the front buffer not drawn yet" : "the source not drawn yet") : "",
                         from.width, from.height, to.width, to.height);
        }
        return;
    }
    {
        static int copylogs = 0;
        if (copylogs < 4) {
            copylogs++;
            sysLogPrintf(LOG_NOTE, "Vulkan: framebuffer copy %d -> %d (%s): %ux%u to %ux%u%s", fb_src, fb_dst, front ? "front buffer" : "picture",
                         from.width, from.height, to.width, to.height, left >= 0 && top >= 0 ? ", a rectangle" : ", scaled");
        }
    }
    if (vk_cur_fb == fb_dst) {
        vk_flush_clears(fb_dst);
    }
    vk_end_rendering();

    const int sw = (int)from.width, sh = (int)from.height;
    int sx0 = 0, sy0 = 0, sx1 = sw, sy1 = sh;
    int dx0 = 0, dy0 = 0, dx1 = (int)to.width, dy1 = (int)to.height;
    if (left >= 0 && top >= 0) {
        // unscaled rect copy, kept inside the source (OpenGL clips it)
        sx0 = left;
        sy0 = top;
        sx1 = left + (int)to.width;
        sy1 = top + (int)to.height;
        if (sx1 > sw) {
            dx1 -= sx1 - sw;
            sx1 = sw;
        }
        if (sy1 > sh) {
            dy1 -= sy1 - sh;
            sy1 = sh;
        }
        if (sx0 >= sx1 || sy0 >= sy1 || dx1 <= 0 || dy1 <= 0) {
            return;
        }
    }
    if (flip_y) {
        std::swap(dy0, dy1);
    }
    vk_blit(from, to, sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, VK_FILTER_NEAREST);
    dst.clear_color = false;
    dst.resolved = true;
}

void gfx_vk_set_texture_filter(enum FilteringMode mode) {
    vk_filter_mode = mode;
}

enum FilteringMode gfx_vk_get_texture_filter(void) {
    return vk_filter_mode;
}

void gfx_vk_set_mipmap_filter(enum MipmapFilteringMode mode) {
    vk_mipmap_mode = mode;
}

void gfx_vk_set_anisotropy_level(int level) {
    vk_anisotropy = level;
}

int gfx_vk_get_max_anisotropy_level(void) {
    return vk_have_aniso ? (int)vk_props.limits.maxSamplerAnisotropy : 1;
}

int gfx_vk_texture_slots(void) {
    return 1; // (a texture is two numbers in the push constants: a change of texture ends no batch here)
}

void gfx_vk_set_texture_slot(int tile, int slot) {
}

int gfx_vk_shader_texture_slots(struct ShaderProgram *prg) {
    return 1;
}

// ---------------------------------------------------------------------------------------------
// The swapchain: the window's image (framebuffer 0) is blitted into one of its images, upside
// down (ours is in OpenGL's row order, the swapchain's top row first), and presented
// ---------------------------------------------------------------------------------------------
VkSwapchainKHR vk_swapchain;
VkFormat vk_swap_format = VK_FORMAT_B8G8R8A8_UNORM;
VkColorSpaceKHR vk_swap_colorspace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
VkExtent2D vk_swap_extent;
std::vector<VkImage> vk_swap_images;
std::vector<VkSemaphore> vk_swap_done; // one per image: its drawing is done, it can be presented
std::vector<VkPresentModeKHR> vk_present_modes;
int vk_swap_interval = 1;
bool vk_swap_dirty = true;

extern "C" int g_VkNoTearing; // MOD: no tearing (video.c)

VkPresentModeKHR vk_pick_present_mode(void) {
    auto have = [](VkPresentModeKHR m) {
        return std::find(vk_present_modes.begin(), vk_present_modes.end(), m) != vk_present_modes.end();
    };
    if (vk_swap_interval == 0) {
        // MOD: no tearing - VSync off: the newest finished frame is shown at each refresh
        // (mailbox): no waiting for the screen (the frame rate and the mouse stay even), and
        // no tearing either. Video.NoTearing 0: immediate (tears).
        if (g_VkNoTearing && have(VK_PRESENT_MODE_MAILBOX_KHR)) {
            return VK_PRESENT_MODE_MAILBOX_KHR;
        }
        if (have(VK_PRESENT_MODE_IMMEDIATE_KHR)) {
            return VK_PRESENT_MODE_IMMEDIATE_KHR;
        }
        if (have(VK_PRESENT_MODE_MAILBOX_KHR)) {
            return VK_PRESENT_MODE_MAILBOX_KHR;
        }
    } else if (vk_swap_interval < 0 && have(VK_PRESENT_MODE_FIFO_RELAXED_KHR)) {
        return VK_PRESENT_MODE_FIFO_RELAXED_KHR; // (adaptive vsync)
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

void vk_wait_idle(void) {
    if (vk_recording) {
        vk_submit();
    }
    vkDeviceWaitIdle(vk_dev);
    for (int i = 0; i < VK_FRAMES; i++) {
        vk_wait_slot(i);
    }
    vk_collect();
}

// MOD: vsync present wait - with VSync (FIFO, FIFO relaxed) the frame's GPU work is waited for
// before it's presented. AMD's Windows driver otherwise waits inside vkQueuePresentKHR for the
// present's semaphore while the frame's blit itself waits for the image the screen still shows,
// and the presents stop for good after a few frames (until the window loses focus). It happens
// only while a new swapchain starts out (once past it, the game ran on without the wait), so the
// wait is kept to the first 5 seconds and 120 presents of each swapchain: after that the GPU and
// the renderer overlap again. Video.VkWaitBeforePresent: -1 so (with VSync), 0 never, 1 always
extern "C" int g_VkWaitBeforePresent; // (video.c)
static VkPresentModeKHR vk_cur_present_mode = VK_PRESENT_MODE_FIFO_KHR;
static uint64_t vk_swap_made_at = 0;   // when the swapchain was made (SDL performance counter)
static uint32_t vk_swap_presents = 0;  // presents to it since

static bool vk_wait_before_present(void) {
    if (g_VkWaitBeforePresent >= 0) {
        return g_VkWaitBeforePresent != 0;
    }
    if (vk_cur_present_mode != VK_PRESENT_MODE_FIFO_KHR && vk_cur_present_mode != VK_PRESENT_MODE_FIFO_RELAXED_KHR) {
        return false;
    }
    const uint64_t age = SDL_GetPerformanceCounter() - vk_swap_made_at;
    return vk_swap_presents < 120 || age < 5 * SDL_GetPerformanceFrequency();
}

bool vk_create_swapchain(void) {
    vk_wait_idle();
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk_phys, vk_surface, &caps) != VK_SUCCESS) {
        return false;
    }
    int w = 0, h = 0;
    SDL_Vulkan_GetDrawableSize(vk_window, &w, &h);
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFF) {
        extent.width = std::max(caps.minImageExtent.width, std::min(caps.maxImageExtent.width, (uint32_t)std::max(w, 1)));
        extent.height = std::max(caps.minImageExtent.height, std::min(caps.maxImageExtent.height, (uint32_t)std::max(h, 1)));
    }
    for (VkSemaphore s : vk_swap_done) {
        vkDestroySemaphore(vk_dev, s, NULL);
    }
    vk_swap_done.clear();
    vk_swap_dirty = false;
    if (extent.width == 0 || extent.height == 0) {
        // minimised: nothing to present into until it comes back
        if (vk_swapchain) {
            vkDestroySwapchainKHR(vk_dev, vk_swapchain, NULL);
            vk_swapchain = VK_NULL_HANDLE;
        }
        vk_swap_images.clear();
        vk_swap_extent = extent;
        return true;
    }

    uint32_t count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(vk_phys, vk_surface, &count, NULL);
    vk_present_modes.resize(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(vk_phys, vk_surface, &count, vk_present_modes.data());

    uint32_t images = std::max(caps.minImageCount + 1, 2u);
    if (caps.maxImageCount && images > caps.maxImageCount) {
        images = caps.maxImageCount;
    }
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    ci.surface = vk_surface;
    ci.minImageCount = images;
    ci.imageFormat = vk_swap_format;
    ci.imageColorSpace = vk_swap_colorspace;
    ci.imageExtent = extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                          : caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha & (~caps.supportedCompositeAlpha + 1));
    ci.presentMode = vk_pick_present_mode();
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = vk_swapchain;
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    const VkResult r = vkCreateSwapchainKHR(vk_dev, &ci, NULL, &sc);
    if (vk_swapchain) {
        vkDestroySwapchainKHR(vk_dev, vk_swapchain, NULL);
        vk_swapchain = VK_NULL_HANDLE;
    }
    if (r != VK_SUCCESS) {
        vk_fail("could not make the swapchain (%d)", (int)r);
        vk_swap_images.clear();
        return false;
    }
    vk_swapchain = sc;
    vk_swap_extent = extent;
    vk_cur_present_mode = ci.presentMode; // MOD: vsync present wait
    vk_swap_made_at = SDL_GetPerformanceCounter();
    vk_swap_presents = 0;
    count = 0;
    vkGetSwapchainImagesKHR(vk_dev, vk_swapchain, &count, NULL);
    vk_swap_images.resize(count);
    vkGetSwapchainImagesKHR(vk_dev, vk_swapchain, &count, vk_swap_images.data());
    vk_swap_done.resize(count);
    for (uint32_t i = 0; i < count; i++) {
        VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(vk_dev, &si, NULL, &vk_swap_done[i]);
    }
    static const char *mode_names[] = { "immediate", "mailbox", "fifo (vsync)", "fifo relaxed (adaptive vsync)" };
    sysLogPrintf(LOG_NOTE, "Vulkan: swapchain %ux%u, %u images, %s", extent.width, extent.height, count,
                 (int)ci.presentMode < 4 ? mode_names[ci.presentMode] : "?");
    return true;
}

// The frame to the screen (gfx_sdl2.cpp, where OpenGL would swap buffers)
void vk_present(void) {
    if (!vk_ok || vk_broken) {
        return;
    }
    vk_cmd();
    vk_flush_clears(0);
    vk_end_rendering();

    int dw = 0, dh = 0;
    SDL_Vulkan_GetDrawableSize(vk_window, &dw, &dh);
    const bool minimised = (SDL_GetWindowFlags(vk_window) & SDL_WINDOW_MINIMIZED) != 0;
    if (!minimised && (vk_swap_dirty || (uint32_t)dw != vk_swap_extent.width || (uint32_t)dh != vk_swap_extent.height)) {
        vk_create_swapchain();
        vk_cmd(); // (the frame's recording, after the wait for the GPU)
    }

    VkFb &fb0 = vk_fbs[0];
    VkImg &src = fb0.color[fb0.cur];
    VkSlot &sl = vk_slots[vk_slot];
    uint32_t index = 0;
    VkResult r = VK_NOT_READY;
    if (vk_swapchain && !minimised && src.image && src.layout != VK_IMAGE_LAYOUT_UNDEFINED) {
        r = vkAcquireNextImageKHR(vk_dev, vk_swapchain, UINT64_MAX, sl.acquired, VK_NULL_HANDLE, &index);
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        // nothing to show it in (minimised, or the window changed): drawn anyway
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            vk_swap_dirty = true;
        }
        vk_submit();
        return;
    }
    const VkCommandBuffer cb = vk_cmd();
    const VkImage dst = vk_swap_images[index];
    vk_image_to(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    vk_barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit blit = {};
    blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    blit.srcOffsets[1] = { (int32_t)src.width, (int32_t)src.height, 1 };
    blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    blit.dstOffsets[0] = { 0, (int32_t)vk_swap_extent.height, 0 };
    blit.dstOffsets[1] = { (int32_t)vk_swap_extent.width, 0, 1 };
    vkCmdBlitImage(cb, src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                   (src.width == vk_swap_extent.width && src.height == vk_swap_extent.height) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    vk_barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    vk_submit(sl.acquired, vk_swap_done[index]);
    if (vk_wait_before_present()) {
        vk_wait_slot(vk_slot); // MOD: vsync present wait
    }
    vk_swap_presents++;

    VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &vk_swap_done[index];
    pi.swapchainCount = 1;
    pi.pSwapchains = &vk_swapchain;
    pi.pImageIndices = &index;
    r = vkQueuePresentKHR(vk_queue, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) {
        vk_swap_dirty = true;
    } else if (r != VK_SUCCESS) {
        vk_fail("vkQueuePresentKHR failed (%d)", (int)r);
    }
    // what was just shown is the front buffer now; the next frame is drawn into the other image
    fb0.cur ^= 1;
    fb0.clear_color = true;
}

// ---------------------------------------------------------------------------------------------
// Start-up
// ---------------------------------------------------------------------------------------------
bool vk_has_ext(const std::vector<VkExtensionProperties> &exts, const char *name) {
    for (const auto &e : exts) {
        if (!strcmp(e.extensionName, name)) {
            return true;
        }
    }
    return false;
}

struct VkDeviceChoice {
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    uint32_t family = UINT32_MAX;
    int score = -1;
};

// Whether a device can run the renderer, and how much it is wanted (a discrete card first)
int vk_rate_device(VkPhysicalDevice pd, uint32_t api, uint32_t *family, std::string &why) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(pd, &p);
    if (p.apiVersion < VK_API_VERSION_1_2) {
        why = "Vulkan 1.2 is needed";
        return -1;
    }
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(pd, NULL, &n, NULL);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(pd, NULL, &n, exts.data());
    if (!vk_has_ext(exts, "VK_KHR_swapchain")) {
        why = "no swapchain";
        return -1;
    }
    if (!(api >= VK_API_VERSION_1_3 && p.apiVersion >= VK_API_VERSION_1_3) && !vk_has_ext(exts, "VK_KHR_dynamic_rendering")) {
        why = "no dynamic rendering";
        return -1;
    }
    VkPhysicalDeviceDynamicRenderingFeatures f_dyn = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    f2.pNext = &f12;
    f12.pNext = &f_dyn;
    vkGetPhysicalDeviceFeatures2(pd, &f2);
    if (!f_dyn.dynamicRendering || !f12.descriptorBindingPartiallyBound || !f12.descriptorBindingSampledImageUpdateAfterBind
            || !f12.descriptorBindingUpdateUnusedWhilePending || !f2.features.shaderSampledImageArrayDynamicIndexing) {
        why = "a feature is missing (dynamic rendering, descriptor indexing)";
        return -1;
    }
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, NULL);
    std::vector<VkQueueFamilyProperties> fams(n);
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, fams.data());
    *family = UINT32_MAX;
    for (uint32_t i = 0; i < n; i++) {
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, vk_surface, &present);
        if ((fams[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
            *family = i;
            break;
        }
    }
    if (*family == UINT32_MAX) {
        why = "it can't show a picture in the window";
        return -1;
    }
    switch (p.deviceType) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: return 0;
        default: return 1;
    }
}

bool vk_init(SDL_Window *window) {
    vk_window = window;
    vk_gipa = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
    if (!vk_gipa) {
        sysLogPrintf(LOG_NOTE, "Vulkan: no Vulkan library on this system (%s)", SDL_GetError());
        return false;
    }
#define VK_LOAD(name) name = (PFN_##name)vk_gipa(NULL, #name);
    VK_GLOBAL_FUNCS(VK_LOAD)
#undef VK_LOAD
    if (!vkCreateInstance || !vkEnumerateInstanceExtensionProperties) {
        return false;
    }
    uint32_t inst_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) {
        vkEnumerateInstanceVersion(&inst_version);
    }
    if (inst_version < VK_API_VERSION_1_2) {
        sysLogPrintf(LOG_NOTE, "Vulkan: the Vulkan library is older than 1.2");
        return false;
    }
    const uint32_t api = std::min(inst_version, (uint32_t)VK_API_VERSION_1_3);

    // the window's extensions (SDL's), and MoltenVK's portability one where there is one (macOS)
    unsigned int nsdl = 0;
    if (!SDL_Vulkan_GetInstanceExtensions(window, &nsdl, NULL)) {
        sysLogPrintf(LOG_NOTE, "Vulkan: SDL has no Vulkan window extensions (%s)", SDL_GetError());
        return false;
    }
    std::vector<const char *> iexts(nsdl);
    SDL_Vulkan_GetInstanceExtensions(window, &nsdl, iexts.data());
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &n, NULL);
    std::vector<VkExtensionProperties> avail(n);
    vkEnumerateInstanceExtensionProperties(NULL, &n, avail.data());
    VkInstanceCreateFlags iflags = 0;
    if (vk_has_ext(avail, "VK_KHR_portability_enumeration")) {
        iexts.push_back("VK_KHR_portability_enumeration");
        iflags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    if (vk_has_ext(avail, "VK_KHR_get_physical_device_properties2") && api < VK_API_VERSION_1_1) {
        iexts.push_back("VK_KHR_get_physical_device_properties2");
    }

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = "Perfect Dark";
    app.pEngineName = "fast3d";
    app.apiVersion = api;
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    ici.flags = iflags;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = (uint32_t)iexts.size();
    ici.ppEnabledExtensionNames = iexts.data();
    VkResult r = vkCreateInstance(&ici, NULL, &vk_instance);
    if (r != VK_SUCCESS) {
        sysLogPrintf(LOG_NOTE, "Vulkan: no instance (%d)", (int)r);
        return false;
    }
#define VK_LOAD(name) name = (PFN_##name)vk_gipa(vk_instance, #name);
    VK_INSTANCE_FUNCS(VK_LOAD)
#undef VK_LOAD
    if (!SDL_Vulkan_CreateSurface(window, vk_instance, &vk_surface)) {
        sysLogPrintf(LOG_NOTE, "Vulkan: no surface for the window (%s)", SDL_GetError());
        return false;
    }

    // the device: the best one that can do it all (a discrete card first)
    n = 0;
    vkEnumeratePhysicalDevices(vk_instance, &n, NULL);
    std::vector<VkPhysicalDevice> pds(n);
    vkEnumeratePhysicalDevices(vk_instance, &n, pds.data());
    VkDeviceChoice best;
    for (VkPhysicalDevice pd : pds) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(pd, &p);
        uint32_t family;
        std::string why;
        const int score = vk_rate_device(pd, api, &family, why);
        sysLogPrintf(LOG_NOTE, "Vulkan: device %s (Vulkan %u.%u): %s", p.deviceName, VK_VERSION_MAJOR(p.apiVersion),
                     VK_VERSION_MINOR(p.apiVersion), score < 0 ? why.c_str() : "usable");
        if (score > best.score) {
            best.pd = pd;
            best.family = family;
            best.score = score;
        }
    }
    if (!best.pd) {
        sysLogPrintf(LOG_NOTE, "Vulkan: no device can run the renderer");
        return false;
    }
    vk_phys = best.pd;
    vk_family = best.family;
    vkGetPhysicalDeviceProperties(vk_phys, &vk_props);
    vkGetPhysicalDeviceMemoryProperties(vk_phys, &vk_memprops);
    const bool core13 = api >= VK_API_VERSION_1_3 && vk_props.apiVersion >= VK_API_VERSION_1_3;

    n = 0;
    vkEnumerateDeviceExtensionProperties(vk_phys, NULL, &n, NULL);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(vk_phys, NULL, &n, exts.data());
    std::vector<const char *> want;
    want.push_back("VK_KHR_swapchain");
    if (!core13) {
        want.push_back("VK_KHR_dynamic_rendering");
        if (vk_has_ext(exts, "VK_KHR_depth_stencil_resolve")) {
            want.push_back("VK_KHR_depth_stencil_resolve"); // (what dynamic rendering builds on, before 1.3)
        }
        if (vk_has_ext(exts, "VK_KHR_create_renderpass2")) {
            want.push_back("VK_KHR_create_renderpass2");
        }
    }
    if (vk_has_ext(exts, "VK_KHR_portability_subset")) {
        want.push_back("VK_KHR_portability_subset"); // (MoltenVK: it must be asked for)
    }
    const bool ext_clip = vk_has_ext(exts, "VK_EXT_depth_clip_control");

    VkPhysicalDeviceDepthClipControlFeaturesEXT f_clip = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT };
    VkPhysicalDeviceDynamicRenderingFeatures f_dyn = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    f2.pNext = &f12;
    f12.pNext = &f_dyn;
    if (ext_clip) {
        f_dyn.pNext = &f_clip;
    }
    vkGetPhysicalDeviceFeatures2(vk_phys, &f2);
    vk_have_depth_clamp = f2.features.depthClamp;
    vk_have_aniso = f2.features.samplerAnisotropy;
    vk_have_mirror_clamp = f12.samplerMirrorClampToEdge;
    vk_have_clip_control = ext_clip && f_clip.depthClipControl;
    if (vk_have_clip_control) {
        want.push_back("VK_EXT_depth_clip_control");
    }
    vk_sample_counts = vk_props.limits.framebufferColorSampleCounts & vk_props.limits.framebufferDepthSampleCounts
                     & vk_props.limits.framebufferStencilSampleCounts;
    {
        // the texture table's size, as the device allows
        VkPhysicalDeviceDescriptorIndexingProperties dip = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES };
        VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        p2.pNext = &dip;
        PFN_vkGetPhysicalDeviceProperties2 getprops2 = (PFN_vkGetPhysicalDeviceProperties2)vk_gipa(vk_instance, "vkGetPhysicalDeviceProperties2");
        if (getprops2) {
            getprops2(vk_phys, &p2);
            const uint32_t lim = std::min(dip.maxPerStageDescriptorUpdateAfterBindSampledImages, dip.maxDescriptorSetUpdateAfterBindSampledImages);
            if (lim >= 1024 && lim < vk_max_tex_slots) {
                vk_max_tex_slots = lim;
                sysLogPrintf(LOG_NOTE, "Vulkan: the texture table holds %u", lim);
            } else if (lim < 1024) {
                sysLogPrintf(LOG_NOTE, "Vulkan: %s's texture table is too small (%u)", vk_props.deviceName, lim);
                return false;
            }
        }
    }

    // (only what is used is asked for)
    VkPhysicalDeviceFeatures2 e2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    VkPhysicalDeviceVulkan12Features e12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceDynamicRenderingFeatures e_dyn = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES };
    VkPhysicalDeviceDepthClipControlFeaturesEXT e_clip = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT };
    e2.features.depthClamp = vk_have_depth_clamp;
    e2.features.samplerAnisotropy = vk_have_aniso;
    e2.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    e12.descriptorIndexing = f12.descriptorIndexing;
    e12.descriptorBindingPartiallyBound = VK_TRUE;
    e12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    e12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    e12.samplerMirrorClampToEdge = vk_have_mirror_clamp;
    e_dyn.dynamicRendering = VK_TRUE;
    e_clip.depthClipControl = VK_TRUE;
    e2.pNext = &e12;
    e12.pNext = &e_dyn;
    if (vk_have_clip_control) {
        e_dyn.pNext = &e_clip;
    }

    const float prio = 1.f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    qci.queueFamilyIndex = vk_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    dci.pNext = &e2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = (uint32_t)want.size();
    dci.ppEnabledExtensionNames = want.data();
    r = vkCreateDevice(vk_phys, &dci, NULL, &vk_dev);
    if (r != VK_SUCCESS || !vk_dev) {
        sysLogPrintf(LOG_NOTE, "Vulkan: could not make a device on %s (%d)", vk_props.deviceName, (int)r);
        return false;
    }
#define VK_LOAD(name) name = (PFN_##name)vkGetDeviceProcAddr(vk_dev, #name);
    VK_DEVICE_FUNCS(VK_LOAD)
#undef VK_LOAD
    vk_begin_rendering_fn = (PFN_vkCmdBeginRendering)vkGetDeviceProcAddr(vk_dev, core13 ? "vkCmdBeginRendering" : "vkCmdBeginRenderingKHR");
    vk_end_rendering_fn = (PFN_vkCmdEndRendering)vkGetDeviceProcAddr(vk_dev, core13 ? "vkCmdEndRendering" : "vkCmdEndRenderingKHR");
    if (!vk_begin_rendering_fn || !vk_end_rendering_fn || !vkCmdDraw || !vkQueuePresentKHR) {
        return false;
    }
    vkGetDeviceQueue(vk_dev, vk_family, 0, &vk_queue);

    // depth: 24 bits like OpenGL's where there are, or 32-bit float, with a stencil (the decal edge
    // clamp and decals on objects)
    for (VkFormat f : { VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D32_SFLOAT }) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(vk_phys, f, &fp);
        if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
            vk_depth_format = f;
            break;
        }
    }

    // the swapchain's format: 8 bits a channel, not sRGB (the game's values as they are, as
    // OpenGL's window shows them)
    {
        n = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(vk_phys, vk_surface, &n, NULL);
        std::vector<VkSurfaceFormatKHR> fmts(n);
        vkGetPhysicalDeviceSurfaceFormatsKHR(vk_phys, vk_surface, &n, fmts.data());
        bool found = false;
        for (VkFormat want_fmt : { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32 }) {
            for (const auto &f : fmts) {
                if (!found && f.format == want_fmt && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    vk_swap_format = f.format;
                    vk_swap_colorspace = f.colorSpace;
                    found = true;
                }
            }
        }
        if (!found && !fmts.empty()) {
            vk_swap_format = fmts[0].format;
            vk_swap_colorspace = fmts[0].colorSpace;
        }
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(vk_phys, vk_swap_format, &fp);
        if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
            sysLogPrintf(LOG_NOTE, "Vulkan: the window's format (%d) can't be blitted to", (int)vk_swap_format);
            return false;
        }
    }

    // the table of textures and samplers
    VkDescriptorSetLayoutBinding binds[2] = {};
    binds[0].binding = 0;
    binds[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    binds[0].descriptorCount = vk_max_tex_slots;
    binds[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    binds[1].binding = 1;
    binds[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    binds[1].descriptorCount = VK_MAX_SMP_SLOTS;
    binds[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorBindingFlags bflags[2] = {
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT,
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT,
    };
    VkDescriptorSetLayoutBindingFlagsCreateInfo bfi = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
    bfi.bindingCount = 2;
    bfi.pBindingFlags = bflags;
    VkDescriptorSetLayoutCreateInfo lci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    lci.pNext = &bfi;
    lci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    lci.bindingCount = 2;
    lci.pBindings = binds;
    const VkDescriptorPoolSize sizes[2] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, vk_max_tex_slots }, { VK_DESCRIPTOR_TYPE_SAMPLER, VK_MAX_SMP_SLOTS } };
    VkDescriptorPoolCreateInfo pci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    pci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pci.maxSets = 1;
    pci.poolSizeCount = 2;
    pci.pPoolSizes = sizes;
    VkDescriptorSetAllocateInfo sai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(VkPush) };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    if (vkCreateDescriptorSetLayout(vk_dev, &lci, NULL, &vk_set_layout) != VK_SUCCESS
            || vkCreateDescriptorPool(vk_dev, &pci, NULL, &vk_desc_pool) != VK_SUCCESS) {
        return false;
    }
    sai.descriptorPool = vk_desc_pool;
    sai.descriptorSetCount = 1;
    sai.pSetLayouts = &vk_set_layout;
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &vk_set_layout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges = &pcr;
    if (vkAllocateDescriptorSets(vk_dev, &sai, &vk_set) != VK_SUCCESS
            || vkCreatePipelineLayout(vk_dev, &plci, NULL, &vk_layout) != VK_SUCCESS) {
        return false;
    }

    // the driver's pipeline cache, kept on disk
    {
        std::vector<uint8_t> data;
        FILE *f = fopen(fsFullPath(VK_PIPELINE_CACHE_PATH), "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long len = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (len > 0 && len < (64 << 20)) {
                data.resize((size_t)len);
                if (fread(data.data(), 1, data.size(), f) != data.size()) {
                    data.clear();
                }
            }
            fclose(f);
        }
        VkPipelineCacheCreateInfo cci = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
        cci.initialDataSize = data.size();
        cci.pInitialData = data.data();
        if (vkCreatePipelineCache(vk_dev, &cci, NULL, &vk_pcache) != VK_SUCCESS) {
            cci.initialDataSize = 0;
            vkCreatePipelineCache(vk_dev, &cci, NULL, &vk_pcache);
        }
    }

    for (int i = 0; i < VK_FRAMES; i++) {
        VkSlot &sl = vk_slots[i];
        VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        cpi.queueFamilyIndex = vk_family;
        VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VkCommandBuffer cbs[2];
        if (vkCreateCommandPool(vk_dev, &cpi, NULL, &sl.pool) != VK_SUCCESS) {
            return false;
        }
        cai.commandPool = sl.pool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 2;
        if (vkAllocateCommandBuffers(vk_dev, &cai, cbs) != VK_SUCCESS || vkCreateFence(vk_dev, &fci, NULL, &sl.fence) != VK_SUCCESS
                || vkCreateSemaphore(vk_dev, &sci, NULL, &sl.acquired) != VK_SUCCESS) {
            return false;
        }
        sl.cmd = cbs[0];
        sl.upload = cbs[1];
    }

    glslang_initialize_process();
    vk_cache_load();

    vk_fbs.clear();
    vk_fbs.emplace_back(); // framebuffer 0: the window's picture
    vk_cur_fb = 0;
    vk_ok = true;

    // slot 0 of the table: a black texture, for whatever has none; sampler 0: plain
    vk_get_sampler(true, 0, 0, 0, 1);
    {
        const uint32_t id = gfx_vk_new_texture();
        const uint8_t black[4] = { 0, 0, 0, 255 };
        vk_next_slot = 0;
        gfx_vk_select_texture(0, id, false);
        gfx_vk_upload_texture(black, 1, 1, false);
        vk_bound[0].kind = VK_BIND_NONE;
    }

    sysLogPrintf(LOG_NOTE, "Vulkan: using %s, Vulkan %u.%u.%u%s%s; up to %ux MSAA; %u shaders in the cache",
                 vk_props.deviceName, VK_VERSION_MAJOR(vk_props.apiVersion), VK_VERSION_MINOR(vk_props.apiVersion),
                 VK_VERSION_PATCH(vk_props.apiVersion), vk_have_clip_control ? ", OpenGL clip depth" : "",
                 vk_have_depth_clamp ? ", depth clamp" : "",
                 (vk_sample_counts & 16) ? 16 : (vk_sample_counts & 8) ? 8 : (vk_sample_counts & 4) ? 4 : (vk_sample_counts & 2) ? 2 : 1,
                 (unsigned)vk_spirv_cache.size());
    return !vk_broken;
}

// a start that failed part way: everything made so far let go of (the window is made again for OpenGL)
void vk_shutdown(void) {
    if (vk_dev) {
        vkDeviceWaitIdle(vk_dev);
        vkDestroyDevice(vk_dev, NULL); // (whatever is left on it goes with it)
        vk_dev = VK_NULL_HANDLE;
    }
    if (vk_surface && vkDestroySurfaceKHR) {
        vkDestroySurfaceKHR(vk_instance, vk_surface, NULL);
        vk_surface = VK_NULL_HANDLE;
    }
    if (vk_instance && vkDestroyInstance) {
        vkDestroyInstance(vk_instance, NULL);
        vk_instance = VK_NULL_HANDLE;
    }
    vk_ok = false;
}

void vk_save_pipeline_cache(void) {
    size_t len = 0;
    if (vkGetPipelineCacheData(vk_dev, vk_pcache, &len, NULL) == VK_SUCCESS && len > 0) {
        std::vector<uint8_t> data(len);
        if (vkGetPipelineCacheData(vk_dev, vk_pcache, &len, data.data()) == VK_SUCCESS) {
            if (fsFileSize(VK_CACHE_DIR) < 0) {
                fsCreateDir(VK_CACHE_DIR);
            }
            FILE *f = fopen(fsFullPath(VK_PIPELINE_CACHE_PATH), "wb");
            if (f) {
                fwrite(data.data(), 1, len, f);
                fclose(f);
            }
        }
    }
}

void gfx_vk_init(void) {
    // (the device was made with the window: gfx_vk_attach_window)
}

void gfx_vk_on_resize(void) {
}

void gfx_vk_start_frame(void) {
    vk_frame_count++;
}

void gfx_vk_end_frame(void) {
    if (!vk_ok) {
        return;
    }
    // the driver's pipelines are saved once they've stopped coming (not every frame)
    static uint32_t since_new;
    if (vk_pcache_dirty) {
        since_new = 0;
        vk_pcache_dirty = false;
    } else if (++since_new == 300) {
        vk_save_pipeline_cache();
    }
}

void gfx_vk_finish_render(void) {
}

} // namespace

// ---------------------------------------------------------------------------------------------
// What the window (gfx_sdl2.cpp) and the rest call (gfx_vulkan.h)
// ---------------------------------------------------------------------------------------------
extern "C" bool gfx_vk_attach_window(SDL_Window *window) {
    if (vk_ok) {
        return true;
    }
    if (!vk_init(window) || !vk_create_swapchain()) {
        vk_shutdown();
        return false;
    }
    return true;
}

extern "C" bool gfx_vk_on(void) {
    return vk_ok;
}

extern "C" void gfx_vk_present(void) {
    vk_present();
}

extern "C" void gfx_vk_set_swap_interval(int interval) {
    if (interval != vk_swap_interval) {
        vk_swap_interval = interval;
        vk_swap_dirty = true;
    }
}

extern "C" int gfx_vk_get_swap_interval(void) {
    return vk_swap_interval;
}

// MOD: no tearing - the setting changed: the swapchain is made again with the new present mode
extern "C" void gfx_vk_present_mode_changed(void) {
    vk_swap_dirty = true;
}

// MOD: object decals (G_PROPMASK_EXT): 1 an object's pixels are marked as it is drawn, 2 its decals
// are drawn on them only, 0 neither
extern "C" void gfx_vk_set_prop_mask(int mode) {
    if (mode == 1 && vk_prop_mask != 1) {
        vk_prop_clear = true; // (the marks of the object before: off, as the first draw of this one is made)
    }
    vk_prop_mask = mode;
}

struct GfxRenderingAPI gfx_vulkan_api = {
    gfx_vk_get_name,
    gfx_vk_get_max_texture_size,
    gfx_vk_get_clip_parameters,
    gfx_vk_unload_shader,
    gfx_vk_load_shader,
    gfx_vk_create_and_load_new_shader,
    gfx_vk_lookup_shader,
    gfx_vk_shader_get_info,
    gfx_vk_clear_shaders,
    gfx_vk_new_texture,
    gfx_vk_select_texture,
    gfx_vk_upload_texture,
    gfx_vk_set_sampler_parameters,
    gfx_vk_set_depth_mode,
    gfx_vk_set_depth_range,
    gfx_vk_set_viewport,
    gfx_vk_set_scissor,
    gfx_vk_set_use_alpha,
    gfx_vk_draw_triangles,
    gfx_vk_init,
    gfx_vk_on_resize,
    gfx_vk_start_frame,
    gfx_vk_end_frame,
    gfx_vk_finish_render,
    gfx_vk_create_framebuffer,
    gfx_vk_update_framebuffer_parameters,
    gfx_vk_start_draw_to_framebuffer,
    gfx_vk_copy_framebuffer,
    gfx_vk_clear_framebuffer,
    gfx_vk_resolve_msaa_color_buffer,
    gfx_vk_get_framebuffer_texture_id,
    gfx_vk_select_texture_fb,
    gfx_vk_delete_texture,
    gfx_vk_set_texture_filter,
    gfx_vk_get_texture_filter,
    gfx_vk_set_mipmap_filter,
    gfx_vk_set_anisotropy_level,
    gfx_vk_get_max_anisotropy_level,
    gfx_vk_texture_slots,
    gfx_vk_set_texture_slot,
    gfx_vk_shader_texture_slots,
};

#else // !PD_HAVE_VULKAN: an OpenGL-only build

#include <stdbool.h>
#include <stddef.h>
#include "gfx_rendering_api.h"
#include "gfx_vulkan.h"

extern "C" bool gfx_vk_attach_window(SDL_Window *window) { return false; }
extern "C" bool gfx_vk_on(void) { return false; }
extern "C" void gfx_vk_present(void) {}
extern "C" void gfx_vk_set_swap_interval(int interval) {}
extern "C" int gfx_vk_get_swap_interval(void) { return 0; }
extern "C" void gfx_vk_present_mode_changed(void) {}
extern "C" void gfx_vk_set_prop_mask(int mode) {}
struct GfxRenderingAPI gfx_vulkan_api = {};

#endif
