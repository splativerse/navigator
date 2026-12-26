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
    parser.add_argument("node")
    parser.add_argument("--sample", type=Path, default=base / "bodies/build/bin/sample")
    parser.add_argument("--ray", type=Path, default=base / "ray/build/ray")
    parser.add_argument("--resources", type=Path, default=base / "splativerse/resources")
    parser.add_argument("--inspect", action="store_true", help="print the resolved file without opening a window")
    parser.add_argument("--screenshot", type=Path)
    args = parser.parse_args()
    result = subprocess.run([args.sample, args.node, "0", "0", "0", "0", "0", args.node],
                            stdin=sys.stdin.buffer, stdout=subprocess.PIPE, check=True)
    scene = json.loads(result.stdout)
    if "asset" not in scene:
        raise ValueError(f"{args.node} has no authored scene")
    ray = args.ray.resolve(strict=True)
    forms = subprocess.check_output([ray, "--forms"], text=True).splitlines()
    file = resolve(args.resources, scene["asset"], {line.split()[0] for line in forms if line.strip()})
    if args.inspect:
        print(json.dumps({"node": scene["frame"], "parent": scene["parent"], "asset": scene["asset"], "file": str(file)}))
        return 0
    options = ["--frames", "12", "--screenshot", args.screenshot] if args.screenshot else ["--view", "--stats", "live"]
    return subprocess.call([ray, "--scene", file, *options], stdin=subprocess.DEVNULL)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
