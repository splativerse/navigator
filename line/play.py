#!/usr/bin/env python3
"""Open the local view of an anchored scene. Read the world as JSON lines on stdin."""
import argparse
import json
from pathlib import Path
import subprocess
import sys


def resolve(root, asset, forms):
    # Only the operator selects a trusted resource tree. No input from the
    # world becomes a filename, an executable or an argument to a shell.
    root = root.resolve(strict=True)
    catalog = json.loads((root / "catalog.json").read_text(encoding="utf-8"))
    if catalog["format"] != "ray.scene/1":
        raise ValueError("unsupported resource catalog")
    record = catalog["assets"].get(asset)
    if not record:
        raise ValueError(f"unregistered scene {asset}")
    missing = set(record["forms"]) - forms
    if missing:
        raise ValueError("Ray lacks " + ", ".join(sorted(missing)))
    file = (root / record["file"]).resolve(strict=True)
    if root not in file.parents or file.suffix != ".scene" or not file.is_file():
        raise ValueError("invalid scene resource")
    return file


def main():
    base = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("node", nargs="?")
    parser.add_argument("--schema", action="store_true", help="export the graph with this engine registered")
    parser.add_argument("--graph", type=Path, default=base / "latentverse/build/scene")
    parser.add_argument("--world", type=Path, help="read this world instead of standard input")
    parser.add_argument("--ray", type=Path, default=base / "ray/build/ray")
    parser.add_argument("--resources", type=Path, default=base / "splativerse/resources")
    parser.add_argument("--inspect", action="store_true", help="print the resolved file without opening a window")
    parser.add_argument("--screenshot", type=Path)
    args = parser.parse_args()
    if args.schema == bool(args.node):
        parser.error("choose a scene node or --schema")
    ray = args.ray.resolve(strict=True)
    forms = subprocess.check_output([ray, "--forms"], text=True)
    command = [args.graph, "--register", "ray", forms]
    if args.schema:
        return subprocess.call([*command, "--schema"], stdin=subprocess.DEVNULL)
    if args.world:
        with args.world.open("rb") as world:
            result = subprocess.check_output([*command, "--resolve", args.node], stdin=world)
    else:
        result = subprocess.check_output([*command, "--resolve", args.node], stdin=sys.stdin.buffer)
    request = json.loads(result)
    source = request["source"]
    if source["property"] != "asset":
        raise ValueError(f"{args.node} has no authored scene")
    registered = {form["name"] for engine in request["capabilities"] if engine["provider"] == "ray"
                  for form in engine["forms"]}
    file = resolve(args.resources, source["value"], registered)
    if args.inspect:
        print(json.dumps({"node": source["id"], "parent": source["parent"], "asset": source["value"],
                          "path": request["path"], "file": str(file)}))
        return 0
    options = ["--frames", "12", "--screenshot", args.screenshot] if args.screenshot else ["--view", "--stats", "live"]
    return subprocess.call([ray, "--scene", file, *options], stdin=subprocess.DEVNULL)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
    except (OSError, ValueError, KeyError) as error:
        sys.exit(str(error))
