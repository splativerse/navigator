# Navigator

Navigator lets you explore [Splativerse](https://github.com/splativerse/splativerse) from a terminal or a desktop window. Use `play.py` to open a scene by ID. Use `ray_line` to explore a generated star system, inspect its planets, and choose a view to send to Ray.

## Playing an anchored scene

To open a scene, you need Python 3, the Latentverse scene resolver, Ray, and the Splativerse application resources. The [play.py](line/play.py) helper runs independently of Navigator’s Qt interface.

From the application checkout, run `./play gallery` to open the gallery. To inspect the studio without opening a window, run this command from the parent directory of the checkouts.

```sh
python3 navigator/line/play.py studio --inspect < splativerse/worlds/showcase.jsonl
```

The helper uses `latentverse/build/scene` by default. It asks Ray which rendering and simulation features it supports, registers them with the graph, and checks the selected catalog entry. Ray validates the scene itself. Replace the scene ID with `--schema` to see the combined declarations. Local playback works without Bodies.

Supply `--graph FILE`, `--ray FILE` or `--resources DIRECTORY` to select another resolver, engine or trusted catalog. Use `--world FILE` to read a different world. For example, try `./play studio --graph ../bodies/build/bin/atlas --world ../bodies/atlas/example.jsonl --inspect` from the application checkout to inspect a long placement path.

The helper rejects unknown assets, unsupported forms and files outside the selected directory. Trust the catalog and its scene files, including their transitive includes. The helper does not sandbox scene text.

Omit `--inspect` to open the scene or pass `--screenshot FILE` to save an image. The helper uses the selected scene’s camera and lighting. It neither composites the parent scene nor runs generators supplied by the world.

## Exploring a star system

The `ray_line` program asks Bodies to generate a system, manages your settings, and sends commands to a separate Ray process. Check the [build requirements](#building-the-line-window-and-figures) first. The following commands place Bodies and Navigator in sibling directories.

```sh
git clone https://github.com/splativerse/bodies && cmake -S bodies -B bodies/build && cmake --build bodies/build
git clone https://github.com/splativerse/navigator && cd navigator
cmake -B build && cmake --build build && ctest --test-dir build
./build/bin/ray_line 190 --navigator         # open seed 190 in the Navigator window
```

Follow the [seven-step walkthrough](line/WALK.md) to explore a system.

| Folder | What it is |
| --- | --- |
| [line](line/README.md) | The `ray_line` command line and `ray_navigator` desktop window |
| [figure](figure/README.md) | Python tools for drawing figures, also usable on their own |

## The other programs

`ray_line` exchanges text commands and results with these programs.

| Program | Repository | Purpose | Option |
| --- | --- | --- | --- |
| `system` | [bodies](https://github.com/splativerse/bodies) | Generate a system and explain how a property was calculated | `--generator`, and `--systems` for the folder with kept systems |
| `looks` | [bodies](https://github.com/splativerse/bodies) | Convert a body into a Ray scene | `--looks` |
| `regions` | [bodies](https://github.com/splativerse/bodies) | Map climate, coastlines, and snow on a globe or flat map | `--regions` |
| `plate` | [bodies](https://github.com/splativerse/bodies) | Render body thumbnails when enabled | `--plate` |
| `ray` | [splativerse/ray](https://github.com/splativerse/ray) | Display the scene in a separate window | `--ray`, and `--scenes` for its folder of scenes |

Only `system` is required to start a star-system session. By default, Navigator looks for `system`, `looks`, and `regions` next to `ray_line` or in `../bodies/build/bin`. It looks for Ray in `../ray/build`. If a tool is missing, Navigator tells you when you request a feature that needs it.

For landscape views, Navigator reads `ray --forms` once and passes the declarations to `looks --ray-forms`. Bodies chooses the matching adapters. Older versions of `looks` receive the existing `--can` list instead.

Navigator queries `ray --commands` once per session. With older versions of Ray, it falls back to `ray COMMAND`.

Navigator shares Ray’s [terminal prompt](line/prompt.cpp) and [figure lettering](figure/picture_text.h) so the two interfaces look consistent.

## Building the line, window and figures

Linux is the tested platform. Install CMake 3.16 or later, a C++20 compiler, spdlog (`libspdlog-dev` on Ubuntu), Qt 6 (Core, Gui, Network, Widgets, and Test), and Python 3 with Pillow and NumPy. The figures use Libertinus Serif. Light mode also needs `chromium` or `google-chrome`.

The tests run headlessly with a script standing in for Ray. Build `system`, `looks`, `regions`, and `neighborhood` in the sibling Bodies checkout or point CMake to it with `-DBODIES=FOLDER`. CMake warns and skips most tests if those programs are missing.

## License

MIT, see [LICENSE](LICENSE).
