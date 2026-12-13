# Profiling and benchmarking in vrf

## GPU cost is measured with VRI's built-in profiler

All benchmark numbers go through `vrf::GpuProfiler` (`vrf/gpu/gpu_profiler.hpp`), which is built on
VRI timestamp queries (`vri_ext_query.h`). vrf has no profiling path through libvultra and Tracy,
and new work should not add or reference one.

vrf contains Tracy only as the optional CPU-side zone macro in `vrf/core/profiling.hpp`:
`VRF_ZONE("name")` compiles to nothing unless `vrf_with_tracy` / `VRF_WITH_TRACY` is enabled, which
it is not by default. This is a CPU timeline tool. It complements `GpuProfiler` and is not replaced
by it, so `VRF_ZONE` stays.

The two axes are:

| Axis | Tool | Measures |
| --- | --- | --- |
| GPU | `vrf::GpuProfiler`, `VRF_GPU_ZONE` | timestamp deltas on the device, nestable, results lag by `framesInFlight` |
| CPU | `VRF_ZONE` (opt-in Tracy) | wall time on the host: graph compile, pass setup, submission |

The two must not be combined into one number. Pass setup (the frame graph builder lambda) is
CPU-only work that runs at graph-compile time and does not belong in a GPU figure.

`GpuProfiler` resolves results only after the frame slot's fence, which `FrameStream::Begin` has
already waited on, so it adds no synchronization. On devices without timestamp queries it becomes a
no-op with `Enabled() == false`, so callers need no branch.

## Proposed: automatic pass instrumentation and a profiler panel

Each call site currently wraps its own work in `VRF_GPU_ZONE`. Every frame graph pass carries a name
(`addCallbackPass<T>("GBufferPass", ...)`), so the executor can open a GPU zone around each pass's
execute callback automatically, and the UI layer can render `GpuProfiler::Results()`, which is
ordered and carries `depth`, as a collapsible tree without per-pass code.

Automatic instrumentation is preferred over opt-in zones for completeness. Hand-placed zones measure
only what was instrumented. A pass without a zone appears to cost nothing, and the passes most likely
to lack one are the small ones: barriers, clears and resolves.

### Draw-call-only vs pass-inclusive timing

Both the draw or dispatch alone and the whole pass are timed, nested, with pass-inclusive timing as
the default. `GpuProfiler` supports nesting, so an outer zone per pass and an inner zone around the
draw cost one extra timestamp pair:

- **Inclusive (outer)** decides whether the frame is faster. It includes layout transitions, clears,
  descriptor writes and barrier stalls, which are GPU time that a draw-only figure omits.
- **Draw-only (inner)** is the figure for optimising one shader, where the surrounding overhead is
  noise.

Reporting only draw-only time is misleading when two pipeline shapes are compared and not two
shaders. A design that replaces one expensive dispatch with nine cheap passes that are heavy in
barriers and clears can show a lower total draw time while making the frame slower. Such a comparison
is decided by the sum of inclusive per-pass time across the whole chain, boundary to boundary, and
not by the ray dispatch alone.

This applies to the comparison of sparse or temporal ray tracing against a dense baseline, where the
sparse path has to be faster end to end.

### Sketch

```cpp
// executor, per pass
{
    VRF_GPU_ZONE(profiler, cmd, pass.name);          // inclusive
    pass.execute(resources, &renderContext);          // may open its own inner zone(s)
}

// UI
for (const auto& zone : profiler.Results())           // record order, `depth` gives the tree
    DrawRow(zone.depth, zone.name, zone.milliseconds);
```

`maxZonesPerFrame` (default 64) limits the zones recorded per frame. A frame graph can exceed it
when every pass is instrumented, and zones past the cap are dropped, which under-reports the total.
Size it from the pass count and report an overflow.

## Image quality metrics

`vrf/research/image_metrics.hpp` provides RMSE, PSNR, SSIM and MAE against a reference image. A
count of differing pixels cannot support a claim of visual losslessness: its threshold is arbitrary,
and it reports whether anything changed, not whether the images look the same. Compare at native
resolution: a UI-composited or rescaled capture measures the resampler together with the renderer,
and that error can exceed the difference under test.
