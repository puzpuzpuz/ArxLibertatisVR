# Renderer, shaders and OpenXR images

The target is a Quest 3: Adreno 740, tile-based, Vulkan with multiview, 72 Hz, so 13.9 ms per frame. The desktop uses the
same Vulkan renderer with other defaults, and Direct3D 11 or OpenGL.

## Paths to trace

A change to the scene, the shaders or the post-processing has to be right in each of these that it can reach:

- **Stereo:** multiview with a 2-layer image, side by side without multiview, one swapchain per eye, no VR at all.
- **Scene pass** (`StereoPass*`): direct resolve, direct grading, offscreen, dynamic. The offscreen one is used with
  bloom, cel shading, a render scale below 1, or the desktop view. The dynamic one has no `VkRenderPass2` and is used
  without multiview or VR, or if the device does not support render pass 2.
- **Bloom:** the mobile one, the desktop one, off. They mark the book and the panels in different ways.
- **Foveation:** with a density map, without, and not supported by the device.
- **Settings:** MSAA off, color grading off, cel shading on and off, pixel lighting, relief and highlights all off, and
  switching them while playing.
- **Things drawn late or apart:** the held book and notes, inventory panel, hand menus, overlays, loading screen.
- **Other backends:** new virtual functions of `Renderer` and `VRGraphics` need a sensible default there. They are not
  part of the Android build, so nothing compiles them unless you do.

Values limited to `__ANDROID__` often should not be, and the other way round. Ask for each one why it is there.

## Shaders

- **Special variants must keep every guard of `psMain`.** `psWorldIce` missed the check for a usable tangent frame, cel
  shading the ones for a missing texture and for missing normals. Compare them line by line.
- **Some geometry has zero normals:** blended world polygons, decals, sprites, glowing polygons. It must not reach
  lighting or relief, and should use the cheap shaders.
- **The shader choice in `prepareDraw()`** has to depend on this draw, not only on global settings. A strength taken from
  the texture material can force decals into the most expensive shader.
- **Packed keys:** `PipelineState::key()` and the descriptor keys must contain everything that changes the result, and a
  new enum value must still fit into its bits.
- **Half precision** is fine for colors, but not for positions, UVs, depth, half vectors, or `pow()` with a high exponent.
- **Rounding:** `dot()` and `rsqrt()` can leave `[0, 1]`. Lights exactly opposite to the viewer, lights at the surface,
  and a fall start equal to the fall end must not give `NaN`.
- **Compilers:** the Direct3D 11 source goes through FXC, which rejects constructors of `typedef` types (use
  `#define half_t`). MSVC limits one string literal to 16,380 bytes and the joined string to 65,535. Shaders only used by
  Vulkan belong into `vulkanShaderSource`.
- **"Other shaders are unchanged"** can be tested, see [checks.md](checks.md).

## Lights

- Torches and spells get a random color in every frame. Ranking, fading or a threshold with that color flickers. Use the
  intensity or an average, and break ties in a fixed order.
- A capped list of lights must contain every light that something else relies on, such as the ones casting shadows.
- The Direct3D 11 renderer shows the intended look of an effect that is new in Vulkan.

## Vulkan and OpenXR rules

- `vkDeviceWaitIdle` does not cover commands still being recorded. Submit them first, or use `deferRelease()`.
- Destroy framebuffers before their image views, and cached views before their swapchain.
- A barrier after `vkAcquireNextImageKHR` needs the wait stage of the semaphore in its source stage. `TOP_OF_PIPE` does
  not order anything.
- Attachments that are not stored are lost if the pass is interrupted. Nothing may end the scene pass in between.
- Caches need to be invalidated with everything in their key: color format, size, sampler settings, released textures.
- An acquired swapchain image must be released on every path. If it was not written, leave out the projection layer.
- Both eyes come from the same frame. If one fails, do not submit the other.
- Every optional extension or feature needs a check, and a menu option that needs it is disabled without it.

## Buffers and caches

- Changing the pipeline layout of a set also disturbs the sets above it. If a post-processing pass bound set 0 with
  another layout, set 1 has to be bound again after set 0, also in the loop over the eyes.
- Everything that changes a buffer has to mark it as changed, also a write through `lock()`.
- If a buffer keeps the pointer of the caller instead of a copy, the data must live until the last draw that uses it.
- When a texture, view or sampler is released, all cached sets with it are removed, also from other indexes of the cache.
- The vertex stride and the inputs of the pipeline match what is uploaded for this shader variant.

## Failures

Go through each new `vkCreate*`, `vmaCreate*` and `xr*` call and assume that it fails:

- The scene is still drawn, by a simpler path. Losing an effect is fine, losing the image is not.
- State that tracks what is bound, started or cleared changes only after the call succeeded.
- The failure is remembered, so that it is not tried and logged again in every draw or frame.
- What was already created is released, also if only the second of two objects failed.
- Subsampled images cannot be drawn without their density map: then the swapchain has to be recreated without foveation.

## Cost on the Quest

- A draw that writes depth and masks color channels turns off LRZ until the next clear. `discard` and alpha to coverage
  prevent early depth tests.
- More draw calls and shader changes can cost more than a cheaper shader saves. An experiment in #13 cut the triangles
  with shadows from 1840 to 386 and became 1 ms slower.
- Look for texture fetches, uploads and lights that are never used, and for the same work done for each eye.

Read performance numbers critically:

- Old and new have to be measured at the same place, in the same session, at the same GPU clock.
- Differences of about 0.3 ms are noise. A single run right after a menu closes is not usable.
- Say so if later commits changed what was measured.
