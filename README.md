# VoxelKit

**Volumes over time, cut any way you like.** An open-source viewer for 4D medical and scientific images: a Vulkan engine in native
windows, under an interface made with [WebFront](https://github.com/BareNative/WebFront). C++23 modules, no third-party library to
read the files.

![A beating heart: a length and a region are measured, the volume is turned, and the beat plays](docs/images/heart.gif)

*A heart through one beat (gated CT, ten instants): a length is measured on a cut, then a region, whose area, mean and curve over
the beat are read; the volume is turned in space, and the beat plays. The film of [docs/heart.txt](docs/heart.txt).*

## What it does

- **4D.** A volume at every instant: play it, scrub it, step through it. Two instants are blended on the card, so that a slow
  sequence still moves smoothly.
- **Cuts in any direction, of any thickness.** Three linked cuts turn together around a point you move. Each has its own thickness
  and shows the mean (as a scanner does), the brightest sample (as an angiography does) or the darkest. Drag a line of a cut to turn
  the two others; shift and the wheel thicken it.
- **A cut held like a probe.** In the probe layout the volume takes most of the window and one cut is placed in it by hand, as an
  ultrasound probe on a body: drag its centre to slide it, its white handle to tilt it, its ring to turn it. The slab it takes is
  drawn in the volume, and what it sees is beside it.
- **Colormaps.** The standard ones of scientific and medical imaging (Gray, Bone, Hot, Hot Iron, Viridis, Magma, Inferno, Plasma,
  Cividis, Turbo, Jet, Cool to warm, Doppler), chosen separately for the volume in space and for the cuts.
- **The volume in space.** Density, brightest sample or surface, with the cuts drawn in it, cut open by them if you wish. The image
  is coarse while you move and refines when you stop, so that an integrated card stays fluid.
- **Annotations.** Marks, distances, notes with an arrow, ellipses and free outlines, drawn on the cuts and kept in the space of the
  volume. A region gives its area, its mean, its deviation, its extremes, and the curve of its mean over time. They are exported as
  JSON.
- **Scan sectors.** Ultrasound volumes stored beam by beam are redrawn in space by the engine itself, at every frame, without a
  resampled copy.
- **A gallery** of public volumes, fetched once from their authors when you ask for them, and two that the program computes itself.
- **An interface you arrange.** Each panel moves by its handle and, near an edge of the window, takes its place there while the
  views make room. On Windows the inspector and the help leave for a window of their own, to sit on another screen. The interface
  speaks English or French and takes the colour you choose; the language, the colour and the places of the panels are kept from
  one session to the next.

![The probe in the vessels of a rat brain: one thick cut, tilted, slid and turned by hand](docs/images/probe.gif)

*The probe in the vessels of a rat brain (570 × 502 × 548 samples): one cut held by hand in space, tilted, thickened to 350 units to
show its brightest sample as an angiography does, then slid and turned. The film of [docs/probe.txt](docs/probe.txt).*

![The gallery](docs/images/gallery.jpg)

![A tour of a volume: it is turned, a cut is thickened, a region is drawn](docs/images/tour.gif)

*[docs/tour.txt](docs/tour.txt), played by the program itself: the volume is turned, a cut thickened, a region drawn, and its curve
over time read.*

![The interface arranged: the tools taken to the right edge, the language and the colour changed](docs/images/panels.gif)

*[docs/panels.txt](docs/panels.txt): the tools are taken to the other edge and the views make room, then the language and the colour
change, and the panels go back.*

## Formats

Read without any library, by the code in [`src`](src):

| Format | What is read |
|---|---|
| HDF5 (`.h5`, `.hdf5`) | contiguous and chunked datasets, deflate and shuffle filters, 3D and 4D, several volumes in a file |
| NIfTI-1 and NIfTI-2 (`.nii`, `.nii.gz`) | 3D and 4D, orientation, units, slope and intercept |
| NRRD (`.nrrd`, `.nhdr`) | raw and gzip, 3D and sequences (time first, as 3D Slicer writes them, or last) |
| MetaImage (`.mha`, `.mhd`) | raw and compressed, local or separate data |
| Raw | named after its shape, as `foot_256x256x256_uint8.raw`, or with `--size` and `--type` |

Several files named with `*` make the instants of one volume. Volumes are written as NRRD, pictures as PNG.

## Build

It needs CMake 4.2 or later, Ninja, and a compiler that knows C++23 modules and `import std;`: MSVC 19.50 (Visual Studio 2026),
GCC 16.1, or Clang 20 with libc++. The viewer is built by default, with the native window of the system. It also needs `glslc` and
the Vulkan headers to compile its shaders, and on Linux WebKitGTK 6.0; it fetches WebFront by itself.
[cppmcache](https://github.com/ambroise-leclerc/cppmcache) is used as the compiler cache when it is installed.

| System | To install for the viewer |
|---|---|
| Windows | the [Vulkan SDK](https://vulkan.lunarg.com); the WebView2 runtime comes with Windows |
| Ubuntu, Debian | `glslc libvulkan-dev libwebkitgtk-6.0-dev` |
| Fedora | `glslc vulkan-headers vulkan-loader-devel webkitgtk6.0-devel` |

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

The viewer runs on Windows (Win32 and WebView2: the engine presents into the window with a Vulkan swapchain) and on Linux (GTK 4
and WebKitGTK 6, under Wayland or X11: the window shows the images of the engine, shared with it as DMA-BUF without a copy, or
copied where the display cannot import them). When what it needs is missing, CMake says what to install and builds the rest. The
library and the command line are written to be portable, and `-DVOXELKIT_BUILD_VIEWER=OFF` builds them alone: they are built and
tested with MSVC on Windows and with GCC 16.1 on Linux.

## Use

```
voxelkit                          the gallery
voxelkit brain.nii.gz             a volume
voxelkit scan.h5 --dataset /doppler4d
voxelkit "frames/t_*.mha"         files as instants
voxelkit demo:vortex              a 4D volume computed by the program
voxelkit brain.nrrd --info        what the file holds, without a window
voxelkit brain.h5 -o brain.nrrd   convert
voxelkit brain.h5 --picture p.png the brightest sample along each column
```

| Gesture | Effect |
|---|---|
| Drag in space | turn the volume |
| Wheel in space | come closer |
| Wheel on a cut | go through the volume |
| Shift + wheel on a cut | thicken the cut |
| Ctrl + wheel on a cut | magnify |
| Click on a cut | bring the three cuts there |
| Drag where the lines meet | move the three cuts |
| Drag a line of a cut | turn the two other cuts |
| Shift + drag in space | turn the cuts |
| Probe: drag its centre, its white handle, its ring | slide, tilt, turn the cut |
| Probe: click on the volume | bring the cut there |
| Probe: Shift + wheel in space | thicken the cut |
| Right button | brightness and contrast |

`V W M D N E O R` choose the tools, `Space` plays, `←` `→` step an instant, `1 2 3` change the views, `P` saves a picture,
`F` is full screen, `H` shows the help.

## How it is made

- [`src`](src) is the library `voxelkit`: volumes, the readers, deflate and inflate, PNG. Modules, and nothing but the standard
  library.
- [`viewer/src`](viewer/src) is the engine: `Engine` holds Vulkan (compute shaders only, loaded without the SDK at run time),
  `Scene` holds what is shown and every gesture, `Grid` maps the space of a volume to its samples, `Data` holds the gallery.
  `Host.cpp` is the only unit that includes WebFront; it sees the engine through `Backend.hpp`, a plain header.
- [`viewer/shaders`](viewer/shaders): one compute shader marches the volume, one makes the cuts, the others compose the views, draw
  the strokes of the annotations and make the glass of the panels. The page never draws the volume: it says where the views and its
  panels are, and the engine draws them.
- [`viewer/ui`](viewer/ui) is the page, in TypeScript with React and Motion. `wf check` verifies it and `wf embed VoxelKitUI`
  writes [`viewer/generated/VoxelKitUI.hpp`](viewer/generated), which is compiled in: the program is one file.

[`docs/CAPTURE.md`](docs/CAPTURE.md) explains how to play a scenario and record the window.

## The volumes of the gallery

They are not in this repository and not redistributed: the program fetches each from its authors when you open it, and keeps it in
`%LOCALAPPDATA%\VoxelKit\data` on Windows and in `~/.cache/voxelkit` on Linux, where it is fetched with the `curl` program. Their
authors ask to be acknowledged:

- **3D Slicer sample data** (cardiac CT in ten phases, CT perfusion, CT angiographies, MRI of a head): [slicer.org](https://www.slicer.org),
  Fedorov et al., *Magnetic Resonance Imaging* 2012.
- **studyforrest** 7 T angiography: Hanke et al., *Scientific Data* 2014, doi:10.1038/sdata.2014.3 (PDDL).
- **OpenNeuro ds000001** functional MRI: Schonberg et al. 2012, doi:10.3389/fnins.2012.00080 (CC0).
- **Open SciVis Datasets** ([klacansky.com/open-scivis-datasets](https://klacansky.com/open-scivis-datasets/)): the aneurysm and the
  foot (volvis.org and Philips Research, Hamburg), the stag beetle (Gröller, Glaeser, Kastner, TU Wien), the bonsai (S. Roettger,
  University of Stuttgart), the engine block (General Electric), the Christmas tree (Kanitsar et al., TU Wien), the carp (University
  of Erlangen), the heptane fire (University of Utah), the turbulence (Donzis and Yeung; TACC).

The rat brain of the pictures above is an acquisition of the author of this project and is not distributed.

**VoxelKit is not a medical device.** It is made to look at volumes and to understand them, not to diagnose.

## Licence

MIT: see [LICENSE](LICENSE). What the program embeds from others is listed in [THIRD-PARTY.md](THIRD-PARTY.md).
