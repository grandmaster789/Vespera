---
created: 2026-12-17
tags: [vulkan, swapchain, threading, deadlock]
refs:
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_swapchain.cc
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_upload_async.cc
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_forward_waits.hh
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_command_list.cc
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_context.hh
---

<!-- Written in Vespera against shaped-core c6c96c7; to report upstream, copy to libs/graphics/shaped-graphics/docs/issues/. -->

# present() holds queue_guard through vkQueuePresentKHR, which deadlocks against a pending async upload on lavapipe and RADV

A frame that reads a buffer whose async upload hasn't been submitted yet can hang the process for good in `present()`.

Seen in Vespera at shaped-core `c6c96c7`, on GitHub's Ubuntu 26.04 runners with lavapipe:
- Mesa 26.2.4, "llvmpipe (LLVM 22.1.2)", under `xvfb-run`, so presentation goes through Mesa's X11 WSI.
- Both x64 (256-bit) and ARM64 (128-bit) llvmpipe.
- Release builds hang every time.
- The ASan build of the same code passes, in about 8 s.

Also seen on a hardware driver, on 2026-12-18 (see [Reproduced on RADV](#reproduced-on-radv)):
- AMD Radeon AI PRO R9700, "RADV GFX1201", Mesa 26.3.1 (Arch Linux), x86_64.
- An X11 window through XWayland on a Hyprland desktop, so presentation goes through Mesa's X11 WSI here too.
- Release build, Clang 23.1.5.

What Vespera does at startup:

```cpp
// about 43,000 line segments, uploaded once
static_lines = ctx.persistent.create_buffer_from_data(lines, sg::buffer_usage::vertex_buffer);
```

The first frame draws that buffer, then calls `ctx.submit_command_list_and_present(swapchain, cmd)`.
That call never returns.

## Stacks

From `gdb -p` after 30 s.
Mesa's frames have no symbols:
- **Main thread:** `main` → `Renderer::render_frame` → `sg::context::submit_command_list_and_present` → `vulkan_swapchain::present()` → six `libvulkan_lvp.so` frames → `pthread_cond_wait`.
- **`sg-vulkan-upload` thread:** `vulkan_upload_actor::on_process` → `vulkan_upload_async_system::run_one_window` → `pthread_mutex_lock`.
- **lavapipe's queue thread:** `pthread_cond_timedwait` inside `libvulkan_lvp.so`.
- **The `WSI swapchain q` / `WSI swapchain e` threads:** waiting inside `libvulkan_lvp.so`.
- **The rest are idle:** the llvmpipe workers, the download actors, `bcache`, the slib reload watcher and the async pool.

Nothing is computing.

## Cause

Four things together:

1. **The upload reserves its value when queued.**
   `persistent.create_buffer_from_data` reserves the buffer's completion value at enqueue, and the upload actor submits the copy that signals it later.
2. **The frame waits before the signal exists.**
   The frame's command list waits on that value (`vulkan_command_list.cc`, the `add_async_wait` gathering).
   `vulkan_forward_waits.hh` says this wait-before-signal is routine in sg.
3. **Present blocks under the lock.**
   `vulkan_swapchain::present()` calls `vkQueuePresentKHR` inside `_ctx.queue_guard().lock(...)` (`vulkan_swapchain.cc:398`).
   lavapipe blocks in that call until the frame's rendering can run, and the rendering waits on the copy.
   My guess at why lavapipe blocks: a software driver copies the finished image to the X server on the CPU, so it has to wait for the frame to finish.
4. **The copy needs the same lock.**
   The upload actor needs `queue_guard()` to submit the copy (`vulkan_upload_async.cc:243`, and `:315` / `:735` on the other paths).
   It is the context's one queue lock, taken even where `has_dedicated_transfer_queue()` is true.

So present waits for the copy, and the copy waits for present to release the lock.

Whether the copy gets submitted before the first present is a race.
It is lost reliably in a Release build, and won in an ASan build, which is slower everywhere.
Any later `persistent` upload read by the next frame can hit the same race.

sg has already met this class of hang.
`vulkan_forward_waits.hh` and `docs/bugs-external/nvidia-device-create-vs-pending-wait-deadlock` describe a driver call that blocks while a forward wait has no signal queued.
`device_driver_barrier` covers device create and destroy, but not present.

## Workaround

Waiting for idle right after the startup uploads isn't enough, which CI showed.
`sr::imgui_routine` creates its font atlas while the first frame is recorded, and the atlas goes out on the same async path, with that frame's list waiting on it (`imgui_routine.cc:195`).
So the wait has to come after recording and before the submit:

```cpp
// ... record the frame, ImGui included ...
if (first_frame)
    (void)cc::async_blocking_get(ctx.idle_completion());
ctx.submit_command_list_and_present(swapchain, cc::move(cmd));
```

That blocks once.
It doesn't cover an async upload made later, such as a new ImGui texture or a `persistent` buffer created during play.

Vespera now drains before the submit of any frame that may read a fresh async upload:
- the first frame (ImGui's font atlas),
- the frame after each `Renderer::set_static_lines` (a `persistent` upload),
- a frame whose ImGui draw data has a texture in `ImTextureStatus_WantCreate`.

Each drain is a full `idle_completion()` wait on the render thread, so the frames that need one stall.

## Reproduced on RADV

The section that stood here guessed that hardware Mesa drivers hit this too.
They do: it reproduces on RADV, on the machine listed at the top.

Hang rates over a 20 to 40 s `timeout`, Release build, same machine, both drivers selected with `VK_DRIVER_FILES`:

| Vespera build | RADV (R9700) | lavapipe (LLVM 23.1.5) |
|---|---|---|
| Drain disabled, startup only | 2 of 3 hang | 4 of 5 hang |
| `persistent` re-upload of the 43k-segment landscape every 10 frames, drain only on the first frame | 3 of 3 hang | 3 of 3 hang |
| Same re-uploads, drain re-armed after each one | 0 of 5 hang | 0 of 5 hang |
| Shipping code (all drains on), startup only | 0 of 10 hang | 0 of 10 hang |

The hung RADV process, from a core dump (`SIGABRT`, then `coredumpctl debug`; Mesa's frames have no symbols):
- **Main thread:** `main` → `Renderer::render_frame` → `sg::context::submit_command_list_and_present` → `vulkan_swapchain::present()` → five `libvulkan_radeon.so` frames → `drmSyncobjTimelineWait` → `ioctl`.
- **`sg-vulkan-upload` thread:** `vulkan_upload_actor::on_process` → `vulkan_upload_async_system::run_one_window` → `pthread_mutex_lock`.
- **The rest:** idle in `pthread_cond_wait` / `pthread_cond_timedwait`.

So the cycle is the one in [Cause](#cause): RADV's present waits on a timeline point whose signal only the upload's copy submit provides,
and the upload thread can't submit that copy while present holds `queue_guard()`.
On RADV present waits in the kernel on the syncobj, where lavapipe waits on a condition variable; that difference doesn't matter here.

Not checked: ANV (Intel), and NVIDIA's proprietary driver on Linux.
The Windows NVIDIA machine Vespera is developed on hasn't shown the hang, which says nothing about whether the cycle is possible there.

## Suggested fix (not tested)

`vkQueuePresentKHR` needs the queue externally synchronized, so present can't simply drop the lock.
Instead, before taking `queue_guard()` for the present, wait outside the lock until every forward wait the frame's list queued has had its signal submitted.
That is what `before_forward_wait` already does while a `device_driver_barrier` is up, and `forward_wait_state` already tracks the needed state.

A narrower alternative is one lock per `VkQueue` where a dedicated transfer queue exists.
That helps only where the copy and the present are on different queues, and I haven't checked whether lavapipe offers a dedicated transfer queue.

A test that would catch this: on lavapipe or RADV, enqueue a large `persistent` upload, then at once draw it and present, a few times over.
The test fails if present doesn't return within a timeout.
Repeating the upload every few frames, as in the table above, made it hang in every run on both drivers.
