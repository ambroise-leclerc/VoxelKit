# Working on VoxelKit

These rules hold for whoever changes the code, a person or a tool that a person directs.

- C++23 modules with `import std;`. No third-party library: the readers, deflate and PNG are written here. The viewer depends on
  WebFront, Vulkan and the system only.
- Warnings are errors, with MSVC (`/W4 /WX`) and with GCC and Clang (`-Wall -Wextra -Werror` and more, see
  `cmake/CompilerWarnings.cmake`). A change builds without a warning on Windows and on Linux. Sources are UTF-8.
- `viewer/src/Host.cpp` is the only unit that includes WebFront, and it is compiled without module scanning. It sees the engine
  through `viewer/src/Backend.hpp`; what it needs from the modules is defined in `viewer/src/Create.cpp`. What depends on the system
  of the window is in `viewer/src/DeskWin32.hpp` and `viewer/src/DeskGtk.hpp`.
- One thread draws and owns the scene (`Scene.cpp`); everything else posts commands to it.
- The page is in `viewer/ui`. After changing it: `wf check`, then `wf embed VoxelKitUI`, and commit `viewer/generated/VoxelKitUI.hpp`.
  A structure crosses the bridge as the array of its fields: `Host.cpp` and `ui/bridge.ts` must list them in the same order.
- Verify a change of the viewer by playing a scenario and looking at the images ([docs/CAPTURE.md](docs/CAPTURE.md)).
- Never commit acquisitions, nor anything that identifies a patient. The gallery fetches public volumes from their authors; they are
  not redistributed here.
- Comments and documents are in English, in plain sentences.
- Commits and pull requests are signed by the person who answers for them, and name no tool: no line of attribution, no link to a
  session, no co-author that is a program ([CONTRIBUTING.md](CONTRIBUTING.md)).
