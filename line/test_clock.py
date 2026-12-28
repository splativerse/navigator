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


def viewer(folder, *args, system=None):
    folder.mkdir()
    for name in ("sky", "epoch", "crossing", "tool-pose"):
        (folder / name).touch()
    return Whole(folder, "--settings", folder.parent / "profile", *args, system=system)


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


with TemporaryDirectory() as tmp:
    # Identical seed and anchor, different provider selection. Each save
    # should remain readable only from the session that produced it.
    root = Path(tmp)
    profile = ("--with", "companions")
    with viewer(root / "binary", "--restore", *profile, system="406") as host:
        client = Visitor(host.folder / "s", "binary")
        client.send("clock set 7500")
        client.send("go p1.m1 orbit")
        loaded(client)
        finish(host, client)
    path, = (root / "profile").glob("sessions/*/session.json")
    saved = path.read_bytes()
    assert json.loads(saved)["systemParts"] == ["companions"]
    with viewer(root / "single", "--restore", "--with", "places", system="406") as host:
        client = Visitor(host.folder / "s", "single")
        client.send("go p1.m1 orbit")
        loaded(client)
        assert '["restore-view",' not in host.read("ray.in")
        finish(host, client)
    assert path.read_bytes() == saved and len(list((root / "profile").glob("sessions/*/session.json"))) == 2
    with viewer(root / "restart", "--restore", *profile, "--with", "climate", *profile, system="406") as host:
        client = Visitor(host.folder / "s", "back")
        loaded(client)
        assert '["restore-view",' in host.read("ray.in")
        late = Visitor(host.folder / "s", "reader")
        now = until(late.heard, "no snapshot")[0]["now"]
        assert now["systemParts"] == ["companions"] and now["session"]["clock"] == clock(7500)
        assert {s["id"] for s in now["illumination"]["p1.m1"]} == {"star", "s1"}
        finish(host, client)


with TemporaryDirectory() as tmp:
    # A separate adapter chooses a projection independently of both the
    # system's requested radius and the terrain probe footprint.
    root = Path(tmp)
    adapter = root / "looks"
    adapter.write_text(f"""#!/usr/bin/env python3
import json, subprocess, sys
provider = {str(BODIES / 'build/bin/looks')!r}
data = subprocess.check_output([provider, *sys.argv[1:]])
if '--quick' in sys.argv or '--help' in sys.argv:
    sys.stdout.buffer.write(data)
else:
    scene = json.loads(data)
    scene.update(json.load(open({str(root / 'projection')!r})))
    print(json.dumps(scene))
""")
    adapter.chmod(0o755)
    radius = 4444066
    token = f"mapped-site-r{radius}"
    options = ("--restore", "--looks", adapter)

    def supply(applied):
        terrain = dict(radiusM=4444065.566, referenceRadiusM=applied, radiusExplicit=True)
        (root / "projection").write_text(json.dumps(dict(terrain=terrain, ground=token)))

    height = 5000000
    position = radius + height
    sample = dict(address=token + "@0,0,5000000,0,-90", heightM=height,
                  position=[position,0,0], target=[position+4,0,0],
                  terrain=dict(referenceRadiusM=radius, radiusM=100))
    supply(radius)
    with viewer(root / "start", *options) as host:
        client = Visitor(host.folder / "s", "one")
        (host.folder / "view.json").write_text(json.dumps(sample))
        client.send("go p12 orbit")
        loaded(client)
        client.send("clock set 12")
        loaded(client, 2)
        token64, = [json.loads(v)[1] for v in host.read("ray.in").splitlines() if v.startswith('["restore-view",')]
        transferred = json.loads(base64.urlsafe_b64decode(token64 + "==="))
        assert transferred["terrain"] == dict(referenceRadiusM=radius)
        scene = next(json.loads(v)[1] for v in host.read("ray.in").splitlines() if v.startswith('["scene",'))
        ray = Visitor(host.folder / "s", "ray-viewer")
        live = dict(sample, sample="live", scene=scene, frame="world", epochSeconds=12,
                    forward=[1,0,0], up=[0,0,1], focalLengthMm=48)
        ray.send("@observer " + json.dumps(dict(live, terrain=dict(referenceRadiusM=radius+1))))
        ray.send("@observer " + json.dumps(live))
        poses = until(lambda: [s["pose"] for s in changed(client.heard(), "session") if "pose" in s], "missing pose")
        assert len(poses) == 1 and poses[0]["terrain"]["referenceRadiusM"] == radius
        finish(host, client)

    path, = (root / "profile").glob("sessions/*/session.json")
    saved = path.read_bytes()
    with viewer(root / "restore", *options) as host:
        client = Visitor(host.folder / "s", "two")
        loaded(client)
        assert '["restore-view",' in host.read("ray.in")
        supply(radius + 1)
        client.send("clock set 13")
        until(lambda: any("terrain reference" in s for s in all_of(client.heard(), "refused")), "datum changed")
        assert '["view-sample"]' not in host.read("ray.in")
        # A sample from another radius cannot overwrite the verified save.
        wrong = dict(sample, terrain=dict(referenceRadiusM=radius + 1))
        (host.folder / "view.json").write_text(json.dumps(wrong))
        finish(host, client, status=1)
    assert path.read_bytes() == saved

    # The scene bytes have not changed. Reject the adapter's new datum
    # before replaying any Cartesian coordinates from this checkpoint.
    with viewer(root / "other", *options) as host:
        client = Visitor(host.folder / "s", "three")
        until(lambda: "Saved observer is incompatible" in host.read("log"), "mismatched save accepted")
        assert not host.pids("ray")
        finish(host, client)
    assert path.read_bytes() == saved

    supply(radius)
    for case, patch in (("missing", dict(terrain={})), ("token", dict(address="other@0,0,5000000,0,-90")),
                        ("position", dict(position=[position+1,0,0]))):
        with viewer(root / case, *options) as host:
            client = Visitor(host.folder / "s", "viewer")
            loaded(client)
            (host.folder / "view.json").write_text(json.dumps(dict(sample, **patch)))
            client.send("clock set 13")
            until(lambda: any(v.get("done") == "refused" for v in changed(client.heard(), "loading")),
                  "transferred a camera outside its datum")
            assert '["scene",' not in host.read("ray.in")
            finish(host, client, status=1)
        assert path.read_bytes() == saved
