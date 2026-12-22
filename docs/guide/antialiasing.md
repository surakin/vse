# Anti-aliasing

A picture is made of square pixels, and a pixel is drawn from what its centre sees. A slanted edge therefore comes out as a staircase, a wire thinner than a pixel breaks into dots, and both crawl when the camera moves.
That is *aliasing*. The renderer has four ways to reduce it, on Vulkan, Direct3D 12 and Metal. This page says what each one fixes, what it costs and how to choose.
The tutorial [Smoothing the Edges](../tutorials/smoothing-the-edges.md) switches between them in a running program.

## Choosing

Start with the default, `taa`. Change it when you see the problem in the last column.

| `renderer.antialiasing` | How it works | Smooths | Does not fix, or breaks |
|---|---|---|---|
| `taa` (default) | each frame is drawn shifted by a fraction of a pixel and blended with the frames before | edges, thin wires, shimmer inside surfaces | a little soft; fast or unpredictable changes can leave faint trails |
| `smaa` | a filter over the finished picture finds edges and blends along them | edges, in one frame, cheaply | thin wires stay broken, shimmer stays |
| `msaa2x`, `msaa4x`, `msaa8x` | the geometry is drawn with 2, 4 or 8 samples a pixel | geometry edges, sharply, with no history | shading inside a surface and edges inside a texture; the most memory |
| `off` | nothing | | everything above |

`renderer.render_scale` is separate and works with any method. It is the size the scene is drawn at, as a fraction of the output, from 0.25 to 2. Above 1 is *supersampling*: it smooths everything and costs the most
time. Below 1 trades sharpness for speed. Text and the UI are always drawn at the output's size and are never filtered.

## Setting it

From the command line, for any program on the engine:

```text
--set renderer.antialiasing=msaa4x --set renderer.render_scale=1.5
```

While a program runs, give the scene frame the settings you want. Nothing is rebuilt; the next frame draws with them:

```cpp
renderer::RenderSettings wanted = frame.GetRenderer()->Settings();
wanted.SetEnum(renderer::settings::kAntiAliasing, static_cast<u32>(renderer::AntiAliasing::Smaa));
frame.FollowSettings(wanted);
```

A host that uses the C interface calls `setting_set`; every surface takes the new value at its next frame.

A device may not have what you ask for. A sample count it lacks draws with the next lower one, then with `smaa`, and the log says so. This sample asks what a device with 4 samples does with a request for 8:

```cpp compile run standalone
#include "log/output.h"
#include "renderer/antialiasing.h"

using namespace vse;

int main()
{
    rhi::DeviceCaps caps;
    caps.shader_format = rhi::ShaderFormat::Spirv;
    caps.sample_counts = 1 | 2 | 4;
    caps.max_color_attachments = 8;
    const renderer::AntiAliasing drawn = renderer::ResolveAntiAliasing(renderer::AntiAliasing::Msaa8x, caps);
    out::Print("%u samples\n", renderer::SamplesOf(drawn));
    return 0;
}
```

```text
4 samples
```

## Cameras that jump

The temporal filter assumes that this frame shows nearly what the last one did. When you move the camera a long way at once (a teleport, a switch between two views, a cut in a sequence), call `CutHistory` in the same frame, or
the old picture is smeared over the new one:

```cpp
camera.position = new_position;
frame.CutHistory();
```

You do not need it for a window resize, a change of method or render scale, or a lost device: the history starts again by itself. Ordinary movement, however fast, is not a jump: the renderer follows it through motion vectors.

The first frame of a history is drawn without the filter, so a program that renders one frame and saves it gets an unfiltered picture. Render a few dozen frames first.

## What each method costs

`renderer_bench --section antialiasing --rhi vulkan` draws 1000 objects and 300 point lights at 1920x1080 and prints the GPU time of every pass. On an NVIDIA GeForce RTX 3060 (Linux):

| Method | GPU frame | Passes it adds or makes dearer | Device memory beside `off` |
|---|---|---|---|
| `off` | 0.70 ms | | |
| `smaa` | 0.91 ms | three passes, 0.22 ms together | 4 MiB |
| `taa` | 0.94 ms | motion target in the G-buffer (+0.08 ms), resolve 0.13 ms | 44 MiB |
| `msaa2x` | 1.20 ms | lighting 0.34 to 0.71 ms | 68 MiB |
| `msaa4x` | 2.1 ms | lighting 1.4 ms, G-buffer 0.65 ms | 188 MiB |
| `msaa8x` | 4.2 ms | lighting 2.8 ms, G-buffer 1.2 ms | 443 MiB |
| `off`, `render_scale` 2 | 2.5 ms | every pass at four times the pixels | 188 MiB |

The times are one machine's: compare the methods with each other and measure your own scene. `--set renderer.gpu_timings=true` makes the renderer report the time of each pass in any program.

## When the picture is wrong

| You see | Likely cause | Do |
|---|---|---|
| the old view smeared after a camera switch | the camera jumped | call `CutHistory` |
| trails behind something that moves | it gives no motion of its own (a morphed mesh, a single instance) | use `msaa4x` or `smaa` |
| the picture is soft | `taa`, or `render_scale` below 1 | raise the scale, or use `msaa4x` |
| thin lines still flicker | `smaa` or `off` | `taa`, `msaa4x`, or a render scale above 1 |
| no difference after asking for multisampling | the device lacks the count | read the log for the method drawn |

## See also

- [The Renderer](renderer.md), "Anti-aliasing": how each method is built into the frame.
- [Render settings](render-settings.md): the other settings and what a change of each costs.
- [Glossary](glossary.md): aliasing, motion vector, multisampling, supersampling, temporal anti-aliasing.
