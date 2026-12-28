"""A selected site belongs to the browsed host. Only a travel command moves Ray."""
from pathlib import Path
from tempfile import TemporaryDirectory

from test import BODIES, Visitor, Whole, all_of, changed, script, until


def sites(events):
    return [d["site"] for e in all_of(events, "entry") if "site" in (d := e.get("details", {}))]


def point(report):
    return report["sample"]["targets"][0]


commands = ("site p12 31.1234567 N 14 W\nstate p12.sea 0\nsite p12 0 0\n"
            "seed 10\nsite p13 -12.25 29.5\nseed 685713\nsite p2 1 2\n")
coast, edited, ice, unknown = sites(script(commands))
assert coast["host"] == "home" and coast["body"] == "p12"
assert coast["frame"]["latitude"] == 31.1234567 and coast["frame"]["longitude"] == -14
assert coast["frame"]["height"] == coast["sample"]["radius"] == 0
assert coast["sample"]["seconds"] == coast["clock"]["seconds"] == 0
assert "shoreline" in point(coast)["bodies.sea-covered"]["none"]
assert coast["properties"]["sea-phase"]["value"] == "liquid"
assert point(edited)["bodies.sea-covered"]["value"] == 0
assert point(ice)["bodies.sea-density"]["unit"] == "kg/m3"
assert point(ice)["bodies.sea-phase"]["value"] == "solid"
assert point(ice)["bodies.sea-tension"]["value"] is None
assert "methane" in point(unknown)["bodies.sea-covered"]["none"]

bad = script("site p4 3 2\nsite p12 91 2\nsite p12 1 2\n", "--sampler", "/nowhere/sample", code=1)
assert not sites(bad)
for why, part in zip(all_of(bad, "refused"), ("ground", "LAT", "unavailable"), strict=True):
    assert part in why, why

with TemporaryDirectory() as directory:
    folder = Path(directory)
    with Whole(folder, "--neighborhood", BODIES / "build/bin/neighborhood") as host:
        client = Visitor(folder / "s", "one")
        client.send("go p12 orbit")
        until(lambda: '["viewpoint","orbit"]' in host.read("ray.in"), "no home orbit")
        original = host.read("ray.in")
        client.send("near s16-1")
        until(lambda: any(n.get("current") == "s16-1" for n in changed(client.heard(), "neighborhood")), "no neighbor")
        before = len(client.heard())
        client.send("@system site p4 31 S 32 E")
        there, = until(lambda: sites(client.heard()), "no site")
        assert there["host"] == "s16-1" and there["catalogue"] == "190"
        assert there["frame"]["latitude"] == -31 and there["frame"]["longitude"] == 32
        assert there["sample"]["parent"] == there["body"] == point(there)["id"] == "p4"
        assert not any(e.get("changed") in {"at", "selection", "session", "shown", "loading"}
                       for e in client.heard()[before:])
        assert original == host.read("ray.in")
