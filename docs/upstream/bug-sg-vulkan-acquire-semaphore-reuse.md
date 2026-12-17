---
created: 2026-12-03
tags: [vulkan, swapchain]
refs:
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_swapchain.cc
  - file: libs/graphics/shaped-graphics/backends/vulkan/src/shaped-graphics/backends/vulkan/vulkan_swapchain.hh
  - file: libs/graphics/shaped-graphics/docs/concepts/context.md
  - file: libs/graphics/shaped-graphics/src/shaped-graphics/context/context.hh
---

<!-- Written in Vespera against shaped-core c6c96c7; to report upstream, copy to libs/graphics/shaped-graphics/docs/issues/. -->

# Waiting with buffer_count() reuses a Vulkan acquire semaphore that still has a pending wait

A frame loop that follows the documented back-pressure gets a validation error on every frame:

```
VUID-vkAcquireNextImageKHR-semaphore-01779
```

That VUID says that the semaphore passed to `vkAcquireNextImageKHR` must not have any uncompleted signal or wait operations pending.

Seen in Vespera at shaped-core `c6c96c7` on Windows (NVIDIA RTX 3070 Ti Laptop, Debug build with validation on), with a default swapchain (`buffer_count = 2`) and this loop:

```cpp
auto const rt = sc->acquire_backbuffer();
// ... record ...
ctx->submit_command_list_and_present(*sc, std::move(cmd));
ctx->advance_epoch();
cc::async_blocking_get(ctx->epochs_in_flight_completion(sc->buffer_count()));
```

The docs recommend this bound in two places:
- `context.hh`, `epochs_in_flight_completion`: "a windowed renderer awaits it once a frame with its swapchain's back-buffer count".
- `docs/concepts/context.md`, the frame loop: `ctx->advance_epoch(sc->buffer_count())`.

The error is not an artifact of how validation was enabled:
- With sg's validation flag off, nothing is logged.
- With the layer injected into the same binary through `VK_INSTANCE_LAYERS`, the error comes back.

## Cause

`vulkan_swapchain` has `N = buffer_count` acquire semaphores and uses them round-robin by frame, not by image:
- `build()` creates one acquire semaphore per back buffer.
- `acquire_backbuffer()` acquires with `_acquire_semaphores[_frame]`.
- `record_present_transition()` makes that frame's submit wait on the same semaphore (`_present_wait`).
- `present()` advances `_frame = (_frame + 1) % N`.

So the acquire in frame `k` reuses the semaphore that frame `k - N`'s submit waits on.
That wait is complete only once frame `k - N`'s epoch has retired.

`epochs_in_flight_completion(N)`, awaited after frame `k - 1`, settles with up to `N` epochs still in flight: frames `k - N` to `k - 1`.
Frame `k - N` can therefore still be pending when frame `k` acquires, and its wait on the semaphore is then uncompleted.
With `N - 1` in flight, frame `k - N` has always retired.

The header comment on `_acquire_semaphores` reads "One acquire semaphore per frame in flight", but the count is the back-buffer count, and the documented bound allows one more frame in flight than that.

Other code in shaped-core that should hit the same error, but that I haven't run:
- `examples/vdoc/cube-editor` awaits `buffer_count()` with a default swapchain.
- `examples/graphics/sgl-cube` and the other cube examples await `2` with a default swapchain (`buffer_count = 2`).

## Workaround

Await `epochs_in_flight_completion(sc->buffer_count() - 1)`.
That gave zero validation errors in Vespera's hand checks on Windows.
The cost is one less frame of CPU/GPU overlap: with the default two buffers, only one epoch is in flight.

## Suggested fix (not tested)

Create `buffer_count + 1` acquire semaphores in `build()` and keep rotating `_frame` over all of them.
Frame `k` then reuses frame `k - N - 1`'s semaphore, which has retired under the documented bound of `N` epochs in flight.
The render-finished semaphores stay one per back buffer.

Alternatively, if the bound is meant to be `buffer_count - 1`, change the two doc passages and the examples instead.

A swapchain test that runs a few frames with validation on and the documented bound, and asserts zero validation errors, would catch this.
