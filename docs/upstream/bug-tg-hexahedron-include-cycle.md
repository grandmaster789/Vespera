---
created: 2026-12-14
tags: [typed-geometry]
refs:
  - file: libs/base/typed-geometry/src/typed-geometry/geometry/impl/hexahedron.hh
  - file: libs/base/typed-geometry/src/typed-geometry/geometry/primitives/aabb.hh
  - file: libs/base/typed-geometry/src/typed-geometry/geometry/primitives/box.hh
  - file: libs/base/typed-geometry/src/typed-geometry/geometry/primitives/frustum.hh
---

<!-- Written in Vespera against shaped-core c6c96c7; to report upstream, copy to libs/base/typed-geometry/docs/issues/. -->

# camera/view_projection.hh does not compile as the first typed-geometry include

A translation unit whose first typed-geometry include is `camera/view_projection.hh` fails to compile:

```
geometry/primitives/box.hh(131,26):  error: no member named 'corner_edges' in namespace 'tg::impl'
geometry/primitives/box.hh(138,26):  error: no member named 'corner_faces' in namespace 'tg::impl'
geometry/primitives/aabb.hh(183,26): error: no member named 'corner_edges' in namespace 'tg::impl'
geometry/primitives/aabb.hh(189,26): error: no member named 'corner_faces' in namespace 'tg::impl'
```

Seen with clang-cl 22.1.3 (VS 2026) at shaped-core `c6c96c7`, in a file that only has `#include <typed-geometry/camera/view_projection.hh>`.

## Cause

An include cycle through `geometry/impl/hexahedron.hh`:

1. `view_projection.hh` includes `frustum.hh`, which includes `impl/hexahedron.hh`.
2. `hexahedron.hh` includes `quad.hh` and `segment.hh` before it declares `corner_edges` and `corner_faces`.
3. `quad.hh` includes `aabb.hh`, which includes `hexahedron.hh` (skipped: `#pragma once`, still open) and `box.hh`.
4. `aabb.hh` and `box.hh` name `tg::impl::corner_edges<...>` and `tg::impl::corner_faces` in member bodies.
   The names are qualified and not dependent, so they are looked up at the definition, before step 2 finishes.

Which headers fail when included first and alone:

| First include | Errors |
|---|---|
| `geometry/impl/hexahedron.hh` | 4 |
| `geometry/primitives/box.hh` | 2 |
| `geometry/primitives/frustum.hh` | 4 |
| `camera/view_projection.hh` | 4 |
| `geometry/primitives/aabb.hh`, `quad.hh`, `segment.hh` | 0 |
| `camera/projection.hh`, `camera/camera.hh`, `all.hh` | 0 (they reach `aabb.hh` first) |

## Workaround

Include `geometry/primitives/aabb.hh` before `camera/view_projection.hh`.

## Suggested fix (checked)

`hexahedron.hh` only uses `segment` and `quad` inside templates, so it needs no more than their declarations from `geometry/fwd.hh`. The types must be complete when `edges()` and `faces()` are instantiated, which happens later, in user code:

- `hexahedron.hh`: remove `#include <typed-geometry/geometry/primitives/quad.hh>` and `#include <typed-geometry/geometry/primitives/segment.hh>`.
- `aabb.hh`, `box.hh`, `frustum.hh`: include `quad.hh` and `segment.hh` directly, next to their `hexahedron.hh` include.

Tested on a copy of the headers. Each header in the table above was included first and alone, followed by calls to `aabb3f::edges/faces` and `box3f::edges/faces`. All of them compiled with 0 errors.
Not run: typed-geometry's own test suite.

A header self-containedness check (every public header compiles as the only include) would catch this class of error.
