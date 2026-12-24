# Playing a scenario and recording the window

`voxelkit [volume] --script file --record directory` plays a scenario in the window and writes what the screen shows of it, page
included, as PNG. On Windows the window must stay visible and uncovered: the images are read from the screen. On Linux they are
what the renderer of the window composes, without its title bar. Under Wayland GTK paints a window only while the compositor asks
it to: when the window is covered or the session is locked, the scenario ends with "the window drew nothing to check" or with a
refusal of the display. `GDK_BACKEND=x11` plays it through Xwayland, which was seen to paint in that case. The pictures of the
README were made this way.

```
voxelkit demo:vortex --script docs/tour.txt --record captures --window 1400x900
```

A scenario is a text, one command a line; `#` starts a comment. Positions are in CSS pixels of the window.

| Command | Effect |
|---|---|
| `open <path or gallery id>` | opens a volume |
| `wait <seconds>` | lets the window live |
| `settle <seconds>` | waits until the image no longer changes, at most that long (a volume that plays never settles) |
| `shot <name>` | writes `<name>.png` |
| `begin <name> <images per second>` … `end` | records the images of a film in `<name>/00000.png`…, with a ring where the pointer is |
| `hover <x> <y>`, `click <x> <y>` | the pointer |
| `drag <x0> <y0> <x1> <y1> <seconds> [buttons]` | a drag; `2` is the right button |
| `wheel <x> <y> <amount> <seconds>` | the wheel, spread over the duration |
| `js <statements>` | runs JavaScript in the page |
| `print <expression>` | prints what an expression of the page is worth |
| `expect <expression>` | fails the scenario, and the program, when the expression is not true |

The page offers a scenario `voxelkit.state()`, `voxelkit.set({...})` and `voxelkit.frame()`, and every command of the engine through
`webFront.cppFunction('viewer.…')`, for instance:

```
js webFront.cppFunction('viewer.preset')('angio'); voxelkit.set({layout: 'space'})
js webFront.cppFunction('viewer.modifiers')(1)
wheel 1000 300 -900 0.8
expect voxelkit.state().settings.thicknessA > 0
```

A scenario starts with the panels where they are at first and the language of the system, whatever the user kept: what it keeps
itself goes to `state/` in the folder of the images, or in the current folder without `--record`. `voxelkit.set({language: 'en'})`
makes the images independent of the system.

The pointer of a scenario goes to the engine, not to the page: a button of the page is pressed with `js`, as
[panels.txt](panels.txt) does, and `hover` shows where. The animations of the README are the films of [heart.txt](heart.txt),
[probe.txt](probe.txt), [tour.txt](tour.txt) and
`panels.txt`, their images reduced and put together as GIF.

A command of the engine sent by `js` is not yet applied when the next line starts: put a short `wait` before a gesture that depends
on it.
