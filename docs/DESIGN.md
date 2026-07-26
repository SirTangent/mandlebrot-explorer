# Mandelbrot Explorer — Design & Implementation Plan

## Context

Build a native Windows desktop application for interactively exploring the Mandelbrot set. The repo is empty (README only), so this is a greenfield project. Constraints and decisions agreed with the user:

- **Bare-bones dependencies**: raw Win32 API for windowing/UI, Vulkan for rendering. No UI frameworks, no third-party math libraries. PNG export via WIC (ships with Windows).
- **Deep zoom via perturbation theory**: arbitrary-precision reference orbit on CPU, per-pixel delta iteration on GPU. Practically unlimited zoom (target 10^100+; v1 capped near 10^290 by double exponent range, extensible later).
- **Compute + progressive rendering**: a compute shader writes smooth iteration counts to a storage image; a separate graphics pass colorizes and presents. Coarse preview during interaction, tiled full-quality refinement when idle. Palette changes recolor instantly without re-iterating.
- **Toolchain**: C++20, CMake (Visual Studio generator / MSVC), Vulkan SDK for headers + `glslc` shader compilation.

---

## 1. Requirements

### User requirements

| # | Requirement |
|---|---|
| U1 | The user shall be able to pan the view by dragging with the left mouse button. |
| U2 | The user shall be able to zoom in and out with the mouse wheel, and the application shall center the zoom on the cursor position. |
| U3 | The user shall be able to zoom far beyond double precision (target ≥ 10^100 magnification), and the application shall render without visual breakdown at those depths. |
| U4 | The user shall be able to adjust the maximum iteration count via a slider and an edit box. |
| U5 | The user shall be able to choose among several color palettes, and the application shall apply a palette change instantly. |
| U6 | The user shall be able to reset the view to the default full-set framing. |
| U7 | The application shall display the current center coordinates, zoom level, iteration cap, and render time/progress in a status bar. |
| U8 | The user shall be able to save the current view as a PNG image via File → Save Image…. |
| U9 | The application shall keep the UI responsive at all times; during interaction it shall show an immediate (coarse) preview that sharpens when the user goes idle. |
| U10 | The application shall provide a menu bar (File/View/Help) with keyboard accelerators (e.g. Ctrl+S save, Ctrl+0 reset, Esc cancel render). |

### System requirements

| # | Requirement |
|---|---|
| S1 | The application shall run on Windows 10 21H2 or later and Windows 11, x64. |
| S2 | The application shall require a Vulkan 1.2-capable GPU and driver. |
| S3 | The application shall require GPU support for `shaderFloat64` (standard on desktop GPUs from all three vendors), shall check for it at startup, and shall show a clear error dialog if it is absent (a float32 fallback is future work). |
| S4 | The application shall build with Visual Studio 2022 (MSVC v143), CMake ≥ 3.24, and Vulkan SDK ≥ 1.3 (for `vulkan.h` + `glslc`). |
| S5 | The application shall limit its runtime dependencies to: `vulkan-1.dll` (loader), user32/gdi32/comctl32 (Win32), windowscodecs (WIC), and shell32/comdlg32 (file dialog). |
| S6 | The application shall be Per-Monitor-V2 DPI aware (via manifest) and shall render the fractal view at native pixel resolution. |

---

## 2. Architecture overview

Four layers, dependencies point downward only:

```
┌─────────────────────────────────────────────────────────────┐
│ app/        Application, InputController                     │  orchestration,
│             owns the main loop, wires everything together    │  interaction logic
├─────────────────────────────────────────────────────────────┤
│ platform/   MainWindow, ControlPanel, StatusBarView,        │  Win32 only —
│             MenuBuilder, FileDialogs, ImageEncoder (WIC)     │  no Vulkan, no math
├─────────────────────────────────────────────────────────────┤
│ render/     RenderEngine, VulkanContext, Swapchain,         │  Vulkan only —
│             IterationPass (compute), ColorPass (graphics),   │  consumes plain
│             TileScheduler, PaletteLut, Readback              │  structs from math/
├─────────────────────────────────────────────────────────────┤
│ math/       BigFloat, ComplexBF, Viewport,                  │  pure CPU math,
│             ReferenceOrbit, OrbitWorker                      │  no OS/GPU deps
└─────────────────────────────────────────────────────────────┘
```

### Key design points

**Perturbation rendering.** The view center `C_ref` is held in arbitrary precision (`BigFloat`). A CPU worker iterates the reference orbit `Z_{n+1} = Z_n² + C_ref` in full precision, storing each `Z_n` rounded to double into an array. The GPU iterates only per-pixel deltas in double precision:

- `δc` = pixel offset from reference (double; magnitude ≈ view scale, so representable to ~10^-290)
- `δ_{n+1} = 2·Z_n·δ_n + δ_n² + δc`, escape when `|Z_n + δ_n|² > 256` (large bailout for smooth coloring)
- **Rebasing (Zhuoran's method)** instead of multi-reference glitch passes: whenever `|Z_n + δ_n| < |δ_n|`, set `δ ← Z_n + δ_n` and reset the reference index to 0. This eliminates virtually all perturbation glitches with a single reference orbit and no CPU round-trips — a major architectural simplification over classic Pauldelbrot glitch detection/re-referencing.

**Compute → color split.** `IterationPass` (compute shader) reads the orbit SSBO and writes smooth iteration values (`float`, R32_SFLOAT storage image; negative value = interior). `ColorPass` (fullscreen-triangle graphics pipeline) maps iteration values through a 1D palette LUT and writes to the swapchain. Changing palette or color cycling only re-runs the cheap color pass.

**Progressive refinement.** `TileScheduler` owns render quality state:
- *Interacting* (drag/wheel active): one low-res compute dispatch per frame (e.g. ⅛ resolution), upscaled by the color pass — instant feedback.
- *Idle*: full-resolution compute dispatched in tiles (e.g. 256×256), a few tiles per frame to keep the message loop live; status bar shows progress. Iteration image persists, so completed tiles stay sharp.

**Threading.** Main thread runs the Win32 message pump and all Vulkan work (pump with `PeekMessage`; render when dirty or tiles pending, else `GetMessage` blocks). Reference-orbit computation — the only long CPU task — runs on a `std::jthread` `OrbitWorker` with `std::stop_token` cancellation; a new pan/zoom cancels stale jobs. Completion is signaled by `PostMessage(WM_APP_ORBIT_READY)`, so all state mutation happens on the main thread. No locks beyond the job queue.

**Orbit reuse.** Panning does not move `C_ref` (deltas just shift), so pans and zoom-ins that keep the reference on-screen and within precision reuse the existing orbit — recompute is needed only when the reference leaves the useful range, precision runs out, or max-iterations rises above the stored orbit length.

**BigFloat.** Sign + magnitude fixed-point, dynamic precision: `bits = max(64, ceil(log2(zoom))) + 64` guard bits, stored as `uint64_t` limbs. Operations needed: add, sub, mul (schoolbook; Karatsuba unnecessary below ~50 limbs), compare, `toDouble`, `fromDouble`, decimal parse/format (for status bar and a future "go to coordinates" dialog). Complex square via 3 real muls. At 10^100 zoom that's ~6 limbs — reference orbits of 10^6 iterations complete in well under a second.

---

## 3. Class relationships (UML)

```mermaid
classDiagram
    direction TB

    class Application {
        -MainWindow window
        -RenderEngine renderer
        -OrbitWorker orbitWorker
        -Viewport viewport
        -InputController input
        +run() int
        -onViewportChanged()
        -onOrbitReady(OrbitData)
        -onCommand(id)
        -frame()
    }

    class InputController {
        -bool dragging
        -POINT lastPos
        +onMouseDown/Move/Up/Wheel()
        +isInteracting() bool
    }

    class MainWindow {
        -HWND hwnd
        -ControlPanel panel
        -StatusBarView status
        +create(callbacks)
        +fractalHwnd() HWND
        -wndProc(msg) LRESULT
    }
    class ControlPanel {
        -HWND slider, edit, combo, buttons
        +setIterations(int)
        +setPalettes(names)
    }
    class StatusBarView {
        +setCoords(text)
        +setZoom(text)
        +setProgress(text)
    }
    class ImageEncoder {
        +savePng(path, pixels, w, h)$
    }

    class Viewport {
        +BigFloat centerX, centerY
        +double log2Zoom
        +int maxIterations
        +uint64 generation
        +pixelToDelta(px, py) dvec2
        +panByPixels(dx, dy)
        +zoomAt(px, py, steps)
        +requiredPrecisionBits() int
    }
    class BigFloat {
        -int sign, exponent
        -vector~uint64~ limbs
        +add/sub/mul/cmp
        +toDouble() double
        +toDecimalString() string
    }
    class ReferenceOrbit {
        +vector~dvec2~ z
        +BigFloat refX, refY
        +int iterations
        +uint64 viewportGeneration
    }
    class OrbitWorker {
        -jthread thread
        -HWND notifyHwnd
        +submit(OrbitJob)
        +cancel()
        +take() ReferenceOrbit
    }

    class RenderEngine {
        -VulkanContext ctx
        -Swapchain swapchain
        -IterationPass iterPass
        -ColorPass colorPass
        -TileScheduler tiles
        -PaletteLut palette
        +init(HWND)
        +uploadOrbit(ReferenceOrbit)
        +setView(ViewParams)
        +renderFrame() bool workRemaining
        +setPalette(id)
        +readbackImage() pixels
        +resize(w, h)
    }
    class VulkanContext {
        +instance, physicalDevice, device
        +graphicsQueue  // also compute
        +createBuffer/Image helpers
    }
    class Swapchain {
        +acquire()/present()
        +recreate(w, h)
    }
    class IterationPass {
        -VkPipeline computePipeline
        -orbit SSBO, iteration image
        +dispatchTile(rect, ViewParams)
    }
    class ColorPass {
        -VkPipeline gfxPipeline
        +record(cmd, targetView)
    }
    class TileScheduler {
        -deque~Tile~ pending
        +invalidate(quality)
        +nextTiles(n) vector~Tile~
        +progress() float
    }
    class PaletteLut {
        +select(id)  // rebuilds 1D LUT
    }

    Application *-- MainWindow
    Application *-- RenderEngine
    Application *-- OrbitWorker
    Application *-- Viewport
    Application *-- InputController
    MainWindow *-- ControlPanel
    MainWindow *-- StatusBarView
    Viewport ..> BigFloat
    OrbitWorker ..> ReferenceOrbit : produces
    ReferenceOrbit ..> BigFloat
    RenderEngine *-- VulkanContext
    RenderEngine *-- Swapchain
    RenderEngine *-- IterationPass
    RenderEngine *-- ColorPass
    RenderEngine *-- TileScheduler
    RenderEngine *-- PaletteLut
    Application ..> ImageEncoder : save
    MainWindow ..> Application : callbacks
```

Notes:
- `platform/` classes never see Vulkan or BigFloat internals; `Application` translates (e.g. formats coordinates to strings for the status bar).
- `RenderEngine` consumes a plain `ViewParams { dvec2 deltaOrigin, deltaStep; int maxIter; int orbitLen; }` snapshot — it never touches `BigFloat`. `Application` derives `ViewParams` from `Viewport` + current `ReferenceOrbit`.
- `Viewport.generation` is a monotonic counter; orbit results carry the generation they were computed for, so stale worker results are discarded trivially.

---

## 4. UI mockup

```
┌──────────────────────────────────────────────────────────────────────────┐
│ File   View   Help                                                       │ ← menu bar
├────────────────────────────────────────────────┬─────────────────────────┤
│                                                │  Controls               │
│                                                │  ─────────────────────  │
│                                                │  Max iterations         │
│                                                │  [========|——] [ 5000 ] │ ← trackbar + edit
│                                                │                         │
│              FRACTAL VIEW                      │  Palette                │
│         (child HWND, Vulkan surface,           │  [ Ultra Fractal   ▼ ]  │ ← combobox
│          native-DPI resolution)                │                         │
│                                                │  [    Reset View     ]  │
│   drag = pan     wheel = zoom @ cursor         │  [    Save Image…    ]  │
│                                                │                         │
│                                                │                         │
├────────────────────────────────────────────────┴─────────────────────────┤
│ Re: -1.7685…e+0 | Im: 3.0524…e-3 | Zoom: 1.3e+42 | Iter: 5000 | 37% ▓▓░ │ ← status bar
└──────────────────────────────────────────────────────────────────────────┘
```

- Menu: **File** → Save Image… (Ctrl+S), Exit · **View** → Reset (Ctrl+0), Palette submenu, Increase/Decrease Iterations (+/−) · **Help** → About.
- Fixed-width (~220 DIP) right panel of standard Win32 common controls; fractal view fills the rest and resizes with the window.
- Status bar (`msctls_statusbar32`) parts: Re, Im (truncated with … at high precision; full value could go in a tooltip), zoom as 10^x, iteration cap, render progress / last render time.

---

## 5. Workflows & sequence diagrams

### 5.1 Startup

```mermaid
sequenceDiagram
    participant M as main()
    participant A as Application
    participant W as MainWindow
    participant R as RenderEngine
    participant O as OrbitWorker
    M->>A: construct + run()
    A->>W: create() — RegisterClassEx, CreateWindowEx,\nchild controls, menu, accelerators
    A->>R: init(fractalHwnd) — instance, pick device\n(require shaderFloat64), device+queue,\nWin32 surface, swapchain, pipelines, LUT
    A->>O: start worker thread (idle)
    A->>A: viewport = default (center −0.75+0i, zoom 0.35)
    A->>O: submit initial OrbitJob
    O-->>A: WM_APP_ORBIT_READY
    A->>R: uploadOrbit + setView, invalidate tiles
    loop message pump
        A->>A: PeekMessage / Translate / Dispatch
        A->>R: renderFrame() while work pending, else block in GetMessage
    end
```

### 5.2 Pan / zoom interaction (the core loop)

```mermaid
sequenceDiagram
    actor U as User
    participant W as MainWindow(wndProc)
    participant I as InputController
    participant V as Viewport
    participant A as Application
    participant O as OrbitWorker
    participant R as RenderEngine
    U->>W: WM_MOUSEWHEEL over fractal view
    W->>I: onWheel(pt, delta)
    I->>V: zoomAt(pt, steps)  — BigFloat center adjust,\nlog2Zoom += steps, generation++
    I->>A: viewportChanged()
    A->>A: orbit still valid?\n(precision ok ∧ ref near view ∧ orbitLen ≥ maxIter)
    alt orbit reusable
        A->>R: setView(new ViewParams)
        A->>R: invalidate(LOW_RES)
    else orbit stale
        A->>O: cancel(); submit(OrbitJob{center, bits, maxIter, gen})
        A->>R: setView (old orbit, best effort preview)
        A->>R: invalidate(LOW_RES)
        O-->>A: WM_APP_ORBIT_READY (async, ms..s later)
        A->>A: discard if job.gen ≠ viewport.gen
        A->>R: uploadOrbit + setView
        A->>R: invalidate(LOW_RES)
    end
    Note over A,R: each pump iteration while interacting:
    A->>R: renderFrame() → 1 low-res dispatch + color pass + present
    U->>W: (mouse idle 150 ms / WM_LBUTTONUP)
    A->>R: invalidate(FULL_RES)
    loop until TileScheduler empty
        A->>R: renderFrame() → N full-res tiles + color pass + present
        A->>W: status.setProgress(...)
    end
    A->>W: status: render time, final coords
```

### 5.3 GPU frame detail (inside `renderFrame`)

```
acquire swapchain image
if tiles pending:
    barrier iteration image → GENERAL
    for tile in scheduler.nextTiles(k):        # k tuned ≈ frame budget
        vkCmdDispatch(iterPass, tile, push{ViewParams, quality})
    barrier iteration image → SHADER_READ
color pass: fullscreen triangle, sample iteration image → LUT → swapchain
present
```

Compute shader (GLSL, `float64`): per pixel, `δc = deltaOrigin + pixel·deltaStep`; iterate `δ` against orbit SSBO with Zhuoran rebasing; write smooth iteration count (or −1 interior) to R32F image.

### 5.4 Save image

```mermaid
sequenceDiagram
    actor U as User
    participant A as Application
    participant R as RenderEngine
    participant E as ImageEncoder
    U->>A: File → Save Image… (Ctrl+S)
    A->>A: wait/finish pending full-res tiles (or warn if interacting)
    A->>A: GetSaveFileName() dialog
    A->>R: readbackImage() — color pass into linear staging\nimage, vkQueueWaitIdle, map
    R-->>A: RGBA8 pixels
    A->>E: savePng(path, pixels) via WIC\n(IWICImagingFactory → PNG encoder)
    A->>U: status bar: "Saved foo.png"
```

### 5.5 Other workflows

- **Resize** (`WM_SIZE`): recreate swapchain + iteration image, reallocate tiles, `invalidate(FULL_RES)` (preview first frame at low res).
- **Iteration slider** (`WM_HSCROLL`): update `Viewport.maxIterations`; if > orbit length → new OrbitJob (orbit can extend rather than restart — stored orbit is a prefix); invalidate full-res.
- **Palette change**: `PaletteLut.select(id)` + color pass only — no compute, instant.
- **Reset view** / accelerator: reset `Viewport`, same path as 5.2.
- **Esc**: cancel orbit job + clear tile queue (keeps last presented image).

---

## 6. Project structure

```
manddlebrot-explorer/
├─ CMakeLists.txt              # C++20, /W4, finds Vulkan SDK, glslc custom commands
├─ shaders/
│  ├─ mandelbrot.comp          # perturbation + rebasing, writes R32F iteration image
│  ├─ fullscreen.vert          # 3-vertex fullscreen triangle, no vertex buffer
│  └─ colorize.frag            # iteration image + 1D LUT → color
├─ res/
│  ├─ app.rc                   # icon, version, menu+accelerator tables
│  └─ app.manifest             # PerMonitorV2 DPI, comctl32 v6
└─ src/
   ├─ main.cpp                 # wWinMain → Application::run
   ├─ app/    Application.{h,cpp}  InputController.{h,cpp}
   ├─ platform/ MainWindow  ControlPanel  StatusBarView  FileDialogs  ImageEncoder
   ├─ math/   BigFloat  Viewport  ReferenceOrbit  OrbitWorker
   └─ render/ RenderEngine  VulkanContext  Swapchain  IterationPass
              ColorPass  TileScheduler  PaletteLut
```

Shader compilation: `add_custom_command` invoking `glslc -O --target-env=vulkan1.2` → `.spv` embedded via generated C array (keeps the exe self-contained, no runtime file loading).

## 7. Implementation milestones

1. **Skeleton** — CMake project, Win32 window + child fractal HWND, Vulkan init, swapchain, cleared frame. *Verify: window shows solid color, resize works, validation layers clean.*
2. **Direct-iteration pipeline** — compute pass iterating plain `double` (no perturbation yet), color pass, LUT, wheel/drag via double viewport. *Verify: recognizable Mandelbrot, pan/zoom to ~10^13.*
3. **UI chrome** — menu, accelerators, control panel (slider/edit/combo/buttons), status bar, DPI manifest. *Verify: controls drive iterations/palette/reset; coords in status bar.*
4. **Progressive tiles** — TileScheduler, low-res interaction mode, idle full-res tiles, progress display. *Verify: smooth interaction at 4K window, no message-pump stalls.*
5. **BigFloat + perturbation** — BigFloat with unit tests, OrbitWorker thread, orbit SSBO, perturbation shader with rebasing, orbit-reuse logic. *Verify: zoom to 10^30…10^100 at known deep locations matches references, no glitch artifacts.*
6. **Export + polish** — WIC PNG save, Esc cancel, About box, palette set, orbit extension for iteration increases. *Verify: saved PNG matches screen; long renders cancellable.*

## 8. Verification

- **BigFloat unit tests** (small CTest target): arithmetic vs known values, round-trips through decimal strings, precision growth — this is the highest-risk hand-rolled component.
- **Vulkan validation layers** enabled in Debug; zero errors through all workflows (resize, minimize, palette spam, rapid zoom).
- **Correctness spot-checks**: render classic deep-zoom coordinates (e.g. Seahorse Valley at 10^30, published 10^100 locations) and compare visually against known-good renders; shallow zooms must match the direct-iteration path from milestone 2 bit-for-visual-bit.
- **Responsiveness**: drag/wheel at 4K stays ≥ 60 fps preview; orbit computation never blocks the pump (verify by zooming while a 10^100 orbit computes).
- **Leak/robustness**: run under validation + Application Verifier basics; repeated resize/save cycles stable.

---

## 9. Concurrency model (what runs in parallel, and what cannot)

**Where the parallelism actually is: the GPU.** Every pixel's escape-time iteration is independent, so the compute shader runs thousands of pixels concurrently across the GPU's ALU lanes. This is >99% of the arithmetic in the application. "Multi-threaded rendering" here means GPU data parallelism, not CPU threads.

**CPU threads: exactly two, by design.**

| Thread | Work | Why |
|---|---|---|
| Main | Win32 message pump, all Vulkan calls (record, submit, present), all application state mutation | Vulkan queues/command pools are not thread-safe without external synchronization; keeping one thread avoids all of it. Submission is cheap — the GPU does the work. |
| `OrbitWorker` | The arbitrary-precision reference orbit only | It is the one CPU task long enough to stall the pump (tens of ms to seconds). Runs on a `std::jthread`, cancelled via `std::stop_token`, result handed back with `PostMessage(WM_APP_ORBIT_READY)`. |

**The reference orbit is inherently sequential and cannot be split across threads.** `Z_{n+1} = Z_n² + C_ref` is a strict data dependency: iteration *n+1* cannot start until *n* finishes. No amount of threads makes a single orbit faster. This is a property of the math, not the implementation.

Options if orbit computation ever becomes the bottleneck (all deferred):
- **SIMD within BigFloat** (AVX2 on limb arrays) — speeds up each sequential step; does not need threads.
- **Parallel across orbits** — only meaningful if multi-reference rendering is added later; each independent reference could take its own thread.
- **Chunked prefix publication** — publish the orbit's first *N* iterations to the GPU while the tail is still computing, so rendering starts sooner. This is a latency win, not a throughput win.

**Everything else stays on the main thread**: WIC PNG encoding (~10 ms), palette LUT rebuilds, tile bookkeeping. None are near the frame budget.

---

## 10. Design review findings (apply before/with implementation)

Reviewed 2026-07-25. Ordered by severity. Items P1–P2 are correctness/viability issues, not polish.

### P1 — GPU watchdog (TDR) will kill the device on deep-zoom tiles

Windows resets any GPU whose command takes longer than ~2 s (TDR default), which surfaces as `VK_ERROR_DEVICE_LOST` and, in practice, a dead application. A single 256×256 tile at 10⁶ iterations is roughly 6.5×10¹⁰ FP64 ops — around 1.4 s on a mid-range consumer GPU, and well past the limit on a slower one. Deep zoom is the flagship feature, so this is a *likely* failure, not a corner case.

Required: bound the work per dispatch rather than per tile. Either
1. **chunk the iteration range** — dispatch at most *K* iterations (e.g. 20 000) per submit, persisting per-pixel `δ`, reference index and iteration counter in a scratch buffer between chunks, or
2. **adaptively size tiles** from measured dispatch time (timestamp queries), shrinking until each submit lands under ~200 ms.

Option 1 is more robust and also gives finer progress reporting; it costs one extra RG64F+R32UI scratch image. Add explicit `VK_ERROR_DEVICE_LOST` handling regardless.

### P1 — FP64 throughput on consumer GPUs, and the `shaderFloat64` hard requirement

FP64 runs at 1/16 to 1/64 of FP32 rate on consumer parts (GeForce Ampere/Ada ≈ 1/64, RDNA ≈ 1/16), and Intel Arc A-series has no native FP64 at all — so S3's hard requirement may exclude that hardware entirely or fall into extremely slow driver emulation. Ballpark for the planned design: 4K at 10 000 iterations ≈ 1–2 s for a full-resolution pass, which progressive tiling absorbs; at 10⁶ iterations it is minutes.

Required: measure FP64 dispatch throughput at milestone 2 before committing further, and keep the delta type behind a shader define so the escape hatch stays open. The escape hatch is **scaled-`float32` deltas**: substituting `d = δ/s` gives `d_{n+1} = 2·Z_n·d_n + s·d_n² + dc`, which stays in float32 range for roughly 10³⁰ of zoom per scale factor and needs periodic renormalization of `d` beyond that. Perturbation is what makes this possible at all — it is the standard trick in fast deep-zoom renderers, and worth the complexity only if measurement shows FP64 is too slow.

Also soften S3: probe `shaderFloat64` and report the deficiency clearly rather than treating it as an install-blocker, since the fallback path is a shader variant rather than an architectural change.

### P2 — Preview and full-resolution results cannot share one iteration image

§2 has the ⅛-resolution preview and the full-resolution tiles both writing "the iteration image", and §5.5 relies on completed tiles persisting. Those are incompatible: a preview pass either overwrites full-res data or writes into a differently-shaped grid.

Required: allocate **two** storage images — `previewImage` at ⅛ resolution and `fullImage` at native resolution — and have `ColorPass` select between them via a push constant (nearest sampling for the preview, so it upscales as blocks). `TileScheduler` then owns which image is authoritative for the current generation, and full-res tiles accumulate into `fullImage` without ever being clobbered by a preview frame.

### P2 — Rebasing is undefined when the reference orbit is shorter than `maxIter`

The plan assumes the orbit array covers `maxIter` entries, which only holds when the reference itself never escapes. Centering on an exterior region — routine during a zoom-out or a pan across the boundary — produces a short orbit, and the shader would read past `orbitLen`.

Required: specify that reaching `m == orbitLen` forces a rebase (`δ ← Z_m + δ`, `m ← 0`), the same branch as the magnitude test. State `orbitLen` explicitly in `ViewParams` (already present) and make the shader's loop bound on it, so a truncated or still-growing orbit is always safe to render against.

### P2 — Deep zoom locations are unreachable a second time

The status bar truncates coordinates to about five digits, and there is no way to type, paste, or save a location. At 10¹⁰⁰ magnification a location needs ~100 significant digits to identify; five digits names a region roughly the size of the whole set. As designed, a user who finds something interesting can never get back to it, and cannot share it — which undercuts the feature the whole architecture exists to serve.

Required for v1: a **Go to location…** dialog that reads and writes full-precision decimal center + zoom + iteration count, plus copy-to-clipboard from the status bar. `BigFloat` already needs decimal parse/format for the status bar (§2), so the marginal cost is one dialog. Moved out of "Out of scope" below.

### P3 — Win32 details that will bite during bring-up

- **Modal resize loop.** `WM_ENTERSIZEMOVE` runs its own message loop, so the `PeekMessage` render loop stops and the window freezes mid-drag. Set a `WM_TIMER` (or render from `WM_SIZE`/`WM_PAINT`) for the duration of the modal loop.
- **`WM_MOUSEWHEEL` coordinates are screen-relative, not client-relative**, and the message goes to the *focused* window, not the one under the cursor. Call `ScreenToClient` and hit-test against the fractal child explicitly.
- **WIC requires COM initialization** — `CoInitializeEx` on the thread that encodes, with matching uninitialize.
- Set `WS_CLIPCHILDREN` on the parent so the Vulkan child does not flicker behind Win32 control repaints.

### P3 — Milestone 2's "double viewport" creates avoidable rework

The class diagram types `Viewport::centerX/centerY` as `BigFloat`, but milestone 2 builds a double-based viewport that milestone 5 then replaces, touching input handling, zoom math, and status formatting twice. `BigFloat` is pure CPU code with no Vulkan dependency and is the most test-friendly component in the project.

Recommended: build `BigFloat` + `Viewport` (with unit tests) as milestone 1.5, and have milestone 2's direct-iteration shader consume `centerX.toDouble()`. Same bring-up path, no rewrite, and the riskiest hand-rolled component gets exercised early.

### Minor

- Precision at 10¹⁰⁰ is ceil(log2 10¹⁰⁰) = 333 bits + 64 guard ≈ **7 limbs**, not the ~6 stated in §2.
- A 10⁶-iteration orbit is ~16 MB; stage uploads through a persistent host-visible buffer and only re-upload on actual orbit change, so rapid zooming does not thrash PCIe.
- Interior pixels always cost the full `maxIter` and dominate deep-zoom frames. Series approximation / BLA remains out of scope, but this is the reason full-res passes are slow — worth stating so the progressive-tiling budget is not mistaken for a bug.

---

## Addendum task: render the mermaid diagrams in this plan

Install a mermaid renderer and render all four mermaid diagrams above (§3 class diagram; §5.1, §5.2, §5.4 sequence diagrams) to image files.

**Steps:**
1. Install mermaid-cli: `npm install -g @mermaid-js/mermaid-cli` (Node 25.9/npm 10.8 already present). If puppeteer's Chromium download fails or is slow, fall back to a `puppeteer-config.json` with `executablePath` pointing at system Chrome (`C:/Program Files/Google/Chrome/Application/chrome.exe`).
2. Extract each ` ```mermaid ` block from this file into `docs/diagrams/src/*.mmd` in the repo (`01-class-diagram.mmd`, `02-seq-startup.mmd`, `03-seq-pan-zoom.mmd`, `04-seq-save-image.mmd`), via a small extraction script in the scratchpad.
   - Sanitize while extracting: literal `\n` inside sequence-diagram message text renders verbatim in mermaid — replace with `<br/>`. Verify the classDiagram's inline `//` comments render acceptably; strip if they break parsing.
3. Render each to both SVG and PNG (PNG at `--scale 2` for readability): `mmdc -i src/X.mmd -o X.svg` into `docs/diagrams/`.
4. Fix any mermaid syntax errors mmdc reports by adjusting the source blocks (and mirror fixes back into this plan file so its blocks stay valid).
5. Report the rendered file paths; open/verify one PNG to confirm diagrams rendered correctly (Read tool can display the PNGs).

**Verification:** all 4 diagrams exist as SVG+PNG under `docs/diagrams/`, each PNG visually checked (nodes/arrows/labels present, no raw `\n` text, no parse-error placeholder image).

## Out of scope (noted for future)

- Zoom beyond ~10^290 (needs floatexp/extended-exponent deltas), series approximation / BLA acceleration, Julia sets, multi-monitor DPI moves mid-render.
- Scaled-`float32` delta path: not built for v1, but kept viable behind a shader define (see §10, P1).
- No longer out of scope: the "go to coordinates" dialog is promoted into v1 — see §10, P2.
