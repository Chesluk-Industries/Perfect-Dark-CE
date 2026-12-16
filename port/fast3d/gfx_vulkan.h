// MOD: vulkan renderer - the Vulkan renderer (gfx_vulkan.cpp), what the window and the rest call
#ifndef GFX_VULKAN_H
#define GFX_VULKAN_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

struct SDL_Window;

bool gfx_vk_attach_window(struct SDL_Window *window); // the device and the swapchain for this window; false: OpenGL is used
bool gfx_vk_on(void);                // the Vulkan renderer is the one drawing
void gfx_vk_present(void);           // the frame to the screen (where OpenGL swaps buffers)
void gfx_vk_set_swap_interval(int interval); // 0 off, 1 vsync, -1 adaptive
void gfx_vk_present_mode_changed(void); // MOD: no tearing - Video.NoTearing changed
int gfx_vk_get_swap_interval(void);
void gfx_vk_set_prop_mask(int mode); // G_PROPMASK_EXT (gfx_opengl.cpp's gfx_opengl_set_prop_mask passes it on)

#ifdef __cplusplus
}
extern struct GfxRenderingAPI gfx_vulkan_api;
#endif

#endif
