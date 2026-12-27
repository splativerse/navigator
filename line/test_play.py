"""A graph ID selects only a trusted catalog entry understood by this engine."""
import json
from pathlib import Path
import tempfile
from play import resolve


def reject(*args):
    try:
        resolve(*args)
    except ValueError:
        return
    raise AssertionError("accepted invalid request")


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp) / "resources"
    root.mkdir()
    file = root / "shape.scene"
    file.touch()
    (root.parent / "other.scene").touch()
    catalog = {"format": "ray.scene/1", "assets": {
        "sample": {"file": "shape.scene", "forms": ["shape", "material"]},
        "escape": {"file": "../other.scene", "forms": []}}}
    manifest = root / "catalog.json"
    manifest.write_text(json.dumps(catalog))
    assert resolve(root, "sample", {"shape", "material"}) == file.resolve()
    reject(root, "sample", {"shape"})
    reject(root, "../other.scene", set())
    reject(root, "escape", set())
    catalog["format"] = "unknown"
    manifest.write_text(json.dumps(catalog))
    reject(root, "sample", {"shape", "material"})
