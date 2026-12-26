# navigator

The application of [Splativerse](https://github.com/splativerse/splativerse): figures, a command line and windows, for the graph, the engine and every plugin.

- Everything it does is a line of text that anybody can type, a click as well. So a session is also a script.
- It sends commands to the engine and hears events from it. The engine is a program of its own.
- It keeps the settings. The engine keeps nothing that lasts.

```sh
git clone https://github.com/splativerse/bodies && cmake -S bodies -B bodies/build && cmake --build bodies/build
git clone https://github.com/splativerse/navigator && cd navigator
cmake -B build && cmake --build build && ctest --test-dir build
./build/bin/ray_line 190 --navigator         # a star system from a number, with the window
```

[A walk of seven steps](line/WALK.md) shows what one can do.

| Folder | What it is |
| --- | --- |
| [line](line/README.md) | The command line `ray_line`, and the window `ray_navigator` |
| [figure](figure/README.md) | The figures, drawn in Python. They work without the line as well |

## The other programs

It includes no file of the others. It starts them, sends text and reads text:

| Program | From | What for | Option |
| --- | --- | --- | --- |
| `system` | [bodies](https://github.com/splativerse/bodies) | makes the star system, and says why a value is what it is | `--generator`, and `--systems` for the folder with kept systems |
| `looks` | [bodies](https://github.com/splativerse/bodies) | turns a body into a scene for Ray | `--looks` |
| `regions` | [bodies](https://github.com/splativerse/bodies) | says where climates, coasts and snow lie on a body, for the ball and its map | `--regions` |
| `plate` | [bodies](https://github.com/splativerse/bodies) | draws small pictures of bodies, if you name it | `--plate` |
| `ray` | [aaronsb/ray](https://github.com/aaronsb/ray) | shows the scene in a window of its own | `--ray`, and `--scenes` for its folder of scenes |

Without an option, `system`, `looks` and `regions` are taken from beside `ray_line`, or from `../bodies/build/bin`, and Ray from `../ray/build`: the repositories lie beside each other, each built in its folder `build`. Only `system` is needed. Without the others, the line says what is missing once somebody asks for it.

**Which commands Ray has, Ray says itself.** The line asks `ray --commands` once. An older Ray that cannot answer still takes `ray COMMAND`.

Two things are copies from Ray's sources, so that both feel the same: the prompt in a terminal ([prompt.cpp](line/prompt.cpp)) and the letters of the figures ([picture_text.h](figure/picture_text.h)).

## What it needs

CMake 3.16, a compiler for C++20, Qt 6 (Core, Gui, Network, Widgets, and Test for the tests), and Python 3 with Pillow and NumPy. The figures are laid out for the font Libertinus Serif, and the light mode needs `chromium` or `google-chrome`. It has been built on Linux only.

`ctest` tests the line, the window and the figures with the real `system`, `looks` and `regions`, and with a script in the place of Ray. So it needs no graphics card, and no display. If `bodies` is not built beside this folder, or where `-DBODIES=FOLDER` says, CMake leaves most of the tests out and says so.

## License

MIT, see [LICENSE](LICENSE).
