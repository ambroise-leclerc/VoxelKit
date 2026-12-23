# Contributing to VoxelKit

## Who signs

Every commit and every pull request is signed by a natural person who can be reached.

- **Commits.** The author of a commit is a person, under their own name, and the message ends with a line
  `Signed-off-by: Full Name <address>`, as `git commit -s` writes it. The address is one at which that person answers: their own
  mail, or the address GitHub gives their account when they keep their mail private. The name and the address of the line are those
  of the author of the commit.
- **Pull requests.** The description ends with the same line, written by the person who opens the pull request and answers for it.
- **A person, not a tool.** A program, a robot account or an automated assistant is never the author, a co-author or a signatory of
  a commit or of a pull request, and neither names one. Whoever signs has read the change, understands it and answers for it,
  whatever was used to write it.
- **What the signature says.** That you wrote the change or have the right to submit it under the licence of the project
  ([LICENSE](LICENSE)), and that you can be asked about it.

A commit or a pull request without this signature is not merged.

## Working on the code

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
