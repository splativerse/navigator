"""Paused simulation time is independent of Ray tracks and flight duration."""
import base64
import json
from pathlib import Path
from tempfile import TemporaryDirectory

from test import BODIES, Visitor, Whole, all_of, changed, script, until


def clock(seconds):
    return dict(seconds=seconds, paused=True, explicit=True)


default = dict(seconds=0, paused=True)
events = script("clock\nclock set -123.25\nsite p12 5 -8\nclock set 0\nclock reset\n")
assert changed(events, "session") == [dict(clock=c) for c in (clock(-123.25), clock(0), default)]
site, = [e["details"]["site"] for e in all_of(events, "entry") if "site" in e.get("details", {})]
assert site["clock"] == clock(-123.25) and site["sample"]["seconds"] == -123.25
positions = [next(b for b in system if b["id"] == "p12")["place"]["value"] for system in changed(events, "bodies")]
assert positions[0] != positions[1] and positions[-1] == positions[0]
bad = script("clock set nan\nclock set 1e14\nclock reset 1\nclock set\n", code=1)
assert len(all_of(bad, "refused")) == 4 and not changed(bad, "session")
legacy = script("clock set 123\n", "--looks", "/bin/false", code=1)
assert all_of(legacy, "refused") and not changed(legacy, "session")


def viewer(folder, *args):
    folder.mkdir()
    for name in ("sky", "epoch", "crossing", "tool-pose"):
        (folder / name).touch()
    return Whole(folder, "--settings", folder.parent / "profile", *args)


def loaded(client, count=1):
    until(lambda: len([v for v in changed(client.heard(), "loading") if v.get("done") == "shows"]) >= count,
          "no completed scene")


def finish(host, client, status=0):
    client.send("quit yes")
    assert host.run.wait(8) == status


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    with viewer(root / "start", "--restore") as host:
        client = Visitor(host.folder / "s", "one")
        client.send("go p12 orbit")
        loaded(client)
        client.send("clock set -321")
        client.send("ray barrier pose-check")
        loaded(client, 2)
        until(lambda: "pose-check" in host.read("ray.in"), "script lost its barrier")
        scene = next(json.loads(v)[1] for v in host.read("ray.in").splitlines() if v.startswith('["scene",'))
        commands = [json.loads(v) for v in host.read("ray.in").splitlines()]
        assert [c[0] for c in commands][-6:] == ["view-sample", "scene", "is-the-scene-there",
                                                 "restore-view", "is-the-scene-there", "barrier"]
        assert all(c[0] not in ("goto", "copy-address") for c in commands)
        token = json.loads(base64.urlsafe_b64decode(commands[-3][1] + "==="))
        assert token["rolled"] and token["navigation"] == "flight" and token["position"] == [1, 2, 3]
        assert token["exposureStops"] == -2.25 and token["focalLengthMm"] == 48
        assert token["timeSeconds"] == 4.5 and not token["paused"]
        assert not {"scene","terrain","epochSeconds"}.intersection(token)
        ray = Visitor(host.folder / "s", "ray-viewer")
        sample = dict(sample="live", scene=scene, frame="world", position=[1,2,3], forward=[1,0,0],
                      up=[0,0,1], focalLengthMm=42)
        for seconds in (None, 0, -321):
            ray.send("@observer " + json.dumps(dict(sample, epochSeconds=seconds) if seconds is not None else sample))
        poses = until(lambda: [s for s in changed(client.heard(), "session") if "pose" in s], "missing pose")
        assert len(poses) == 1 and poses[0]["clock"] == clock(-321) and poses[0]["pose"]["epochSeconds"] == -321
        finish(host, client)

    path, = (root / "profile").glob("sessions/*/session.json")
    saved = json.loads(path.read_bytes())
    assert saved["format"] == 2 and saved["clock"] == clock(-321)
    assert saved["camera"]["timeSeconds"] == 4.5 and saved["camera"]["paused"] is False
    with viewer(root / "restart", "--restore") as host:
        client = Visitor(host.folder / "s", "two")
        loaded(client)
        assert '["restore-view",' in host.read("ray.in")
        late = Visitor(host.folder / "s", "late")
        assert until(late.heard, "no snapshot")[0]["now"]["session"] == dict(clock=clock(-321))
        (host.folder / "stale").touch()
        finish(host, client)
    assert json.loads(path.read_bytes()) == saved

    for failure, outcome in [("stale", "refused"), ("refuses", "refused"), ("silent", "restore failed")]:
        with viewer(root / failure, "--restore") as host:
            client = Visitor(host.folder / "s", "test")
            loaded(client)
            (host.folder / failure).touch()
            client.send("clock set 42")
            until(lambda: any(v.get("done") == outcome for v in changed(client.heard(), "loading")),
                  "failed camera transfer reported success")
            commands = [json.loads(v) for v in host.read("ray.in").splitlines()]
            assert sum(c[0] == "scene" for c in commands) == (failure != "stale")
            assert sum(c[0] == "restore-view" for c in commands) == (2 if failure == "silent" else 1)
            assert all(c[0] not in ("copy-address", "goto") for c in commands)
            finish(host, client, status=1)
        assert json.loads(path.read_bytes()) == saved


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    options = ("--neighborhood", BODIES / "build/bin/neighborhood")
    with viewer(root / "start", *options) as host:
        client = Visitor(host.folder / "s", "one")
        client.send("clock set 111")
        client.send("go p12 orbit")
        loaded(client)
        client.send("near s16-1")
        client.send("cross start")
        loaded(client, 2)
        client.send("clock set 112")
        until(lambda: any("crossing" in s for s in all_of(client.heard(), "refused")), "clock changed mid-flight")
        client.send("cross stop")
        until(lambda: any(p["state"] == "held" for p in changed(client.heard(), "passage")), "no stop")
    with viewer(root / "restart", *options) as host:
        client = Visitor(host.folder / "s", "two")
        client.send("cross resume")
        loaded(client)
        assert changed(client.heard(), "session")[-1]["clock"] == clock(111)
        assert changed(client.heard(), "passage")[-1]["clockSeconds"] == 111
