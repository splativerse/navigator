# navigator

Navigator is the interface to [Splativerse](https://github.com/splativerse/splativerse). Choose a local scene by ID or explore a generated star system through the interactive line and window.

## Playing an anchored scene

The [play.py](line/play.py) helper needs Python 3, a built Latentverse scene resolver, a built Ray and the application resources. It runs independently of the Qt line and window. From the Splativerse application checkout, `./play gallery` selects a node from the example world. For a separate world, use the following from a directory containing the sibling checkouts.

```sh
python3 navigator/line/play.py studio --inspect < splativerse/worlds/showcase.jsonl
```

The default resolver is `latentverse/build/scene`. Local playback needs neither Bodies nor a generated system. The helper reads `ray --forms`, registers the engine with the graph, and checks the selected catalog record against the returned capabilities. Use `--schema` in place of the node name to see the combined vocabulary. The form list includes simulation as well as rendering. Ray validates the scene itself.

Supply `--graph FILE`, `--ray FILE` or `--resources DIRECTORY` to select another resolver, engine or trusted catalog. Use `--world FILE` to read a different world. For example, try `./play studio --graph ../bodies/build/bin/atlas --world ../bodies/atlas/example.jsonl --inspect` from the application checkout to inspect a long placement path.

The helper rejects unknown assets, unsupported forms and files outside the selected directory. Trust the catalog and its scene files, including their transitive includes. The helper does not sandbox scene text.

Omit `--inspect` to open a local view, or pass `--screenshot FILE` for a capture. No world-supplied generator is executed. The current helper plays the scene with its own camera and lighting. It does not composite it with its parent.

## Exploring a star system

The interactive `ray_line` program uses the Bodies system generator. It manages application settings and sends commands to a separate Ray process. Start with sibling checkouts.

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

The interactive line starts separate programs and exchanges text with them.

| Program | From | What for | Option |
| --- | --- | --- | --- |
| `system` | [bodies](https://github.com/splativerse/bodies) | makes the star system, and says why a value is what it is | `--generator`, and `--systems` for the folder with kept systems |
| `looks` | [bodies](https://github.com/splativerse/bodies) | turns a body into a scene for Ray | `--looks` |
| `regions` | [bodies](https://github.com/splativerse/bodies) | says where climates, coasts and snow lie on a body, for the ball and its map | `--regions` |
| `plate` | [bodies](https://github.com/splativerse/bodies) | draws small pictures of bodies, if you name it | `--plate` |
| `ray` | [splativerse/ray](https://github.com/splativerse/ray) | shows the scene in a window of its own | `--ray`, and `--scenes` for its folder of scenes |

Without an option, `system`, `looks` and `regions` are taken from beside `ray_line`, or from `../bodies/build/bin`, and Ray from `../ray/build`: the repositories lie beside each other, each built in its folder `build`. Only `system` is required for the interactive star-system session. Without the others, the line says what is missing once somebody asks for it.

For landscape views the line reads `ray --forms` once and passes the declarations to `looks --ray-forms`. Bodies chooses the matching adapters. Older versions of `looks` receive the existing `--can` list instead.

**Which commands Ray has, Ray says itself.** The line asks `ray --commands` once. An older Ray that cannot answer still takes `ray COMMAND`.

Two things are copies from Ray's sources, so that both feel the same: the prompt in a terminal ([prompt.cpp](line/prompt.cpp)) and the letters of the figures ([picture_text.h](figure/picture_text.h)).

## Building the line, window and figures

CMake 3.16, a compiler for C++20, spdlog (libspdlog-dev on Ubuntu), Qt 6 (Core, Gui, Network, Widgets, and Test for the tests), and Python 3 with Pillow and NumPy. The figures are laid out for the font Libertinus Serif, and the light mode needs `chromium` or `google-chrome`. It has been built on Linux only.

`ctest` tests the line, the window and the figures with the real `system`, `looks` and `regions`, and with a script in the place of Ray. So it needs no graphics card, and no display. If `bodies` is not built beside this folder, or where `-DBODIES=FOLDER` says, CMake leaves most of the tests out and says so.

## License

MIT, see [LICENSE](LICENSE).
