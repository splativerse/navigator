"""Browsing and paused simulation time are independent of Ray tracks and flight duration."""
import base64
import json
import math
import os
import re
import time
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
steps = script("clock step +1h\nclock step -60m\nclock step -0.5\nclock step +0.5s\nclock step 1d\n")
assert changed(steps, "session") == [dict(clock=clock(t)) for t in (3600, 0, -.5, 0, 86400)]
limits = script("clock set -1e12\nclock step -1\nclock step nan\nclock step 0\nclock step 1w\nclock step 1e-10\n", code=1)
assert len(all_of(limits, "refused")) == 5 and changed(limits, "session") == [dict(clock=clock(-1e12))]
legacy = script("clock set 123\n", "--looks", "/bin/false", code=1)
assert all_of(legacy, "refused") and not changed(legacy, "session")


def viewer(folder, *args, system=None, canonical=False, preview=False, sky_axes=False, spheres=False, pair=None, focus=False, wrong_turn=False, rotate=False, combined=False, ice=False):
    folder.mkdir()
    for name in ("sky", "epoch", "crossing", "tool-pose"):
        (folder / name).touch()
    if spheres:
        (folder / "spheres").touch()
    if sky_axes or spheres:
        (folder / "sky-axes").touch()
    if focus:
        (folder / "focus").touch()
    if combined:
        (folder / "combined").touch()
    if ice:
        (folder / "ice-radius").touch()
    if rotate:
        (folder / "rotating").touch()
    if wrong_turn:
        (folder / "wrong-turn").touch()
    if canonical:
        (folder / "canonical").touch()
    if pair:
        (folder / "pair").touch()
        (folder / pair).touch()
    if preview or pair:
        (folder / "preview").touch()
    return Whole(folder, "--settings", folder.parent / "profile", *args, system=system)


def loaded(client, count=1):
    until(lambda: len([v for v in changed(client.heard(), "loading") if v.get("done") == "shows"]) >= count,
          "no completed scene")


def finish(host, client, status=0):
    client.send("quit yes")
    assert host.run.wait(8) == status


def play_surface(host, client):
    loaded(client)
    scene = host.read("ray.args").splitlines()[-1]
    live = dict(sample="live", frame="world", scene=scene, sceneSerial=41, epochSeconds=0,
                position=[1,2,3], forward=[1,0,0], up=[0,0,1], focalLengthMm=48,
                terrain=dict(epochSeconds=0, referenceRadiusM=6371000))
    if (host.folder / "pair").exists():
        planet = next(line for line in Path(scene).read_text().splitlines() if line.startswith("(planet "))
        source, radius = re.search(r'\(height-map "[^"]+" "([^"]+)" .*?\(radius (\d+)\)', planet).groups()
        camera = dict(position=[0, 0, int(radius)+5000000], target=[4, 0, int(radius)+5000000],
                      heightM=5000000, address=f"1-map-{source}-r{radius}@0,0,5000000,0,0",
                      terrain=dict(referenceRadiusM=int(radius)))
        (host.folder / "view.json").write_text(json.dumps(camera))
        live.update(camera)
        live["terrain"]["epochSeconds"] = 0
    renderer = Visitor(host.folder / "s", "ray-viewer")
    renderer.send("@observer " + json.dumps(live))
    # A late pose from another load of the same scene must not replace the serial.
    renderer.send("@observer " + json.dumps(dict(live, sceneSerial=40)))
    until(lambda: any(s.get("pose", {}).get("sceneSerial") == 41 for s in changed(client.heard(), "session")),
          "no renderer serial")
    client.send("clock play")
    return scene


def resolve_surface(host, client):
    client.send("clock pause")
    loaded(client, 2)
    commands = list(map(json.loads, host.read("ray.in").splitlines()))
    scene, = [c[1] for c in commands if c[0] == "scene"]
    token = [c[1] for c in commands if c[0] == "restore-view"][-1]
    camera = json.loads(base64.urlsafe_b64decode(token + "==="))
    expected = json.loads(host.read("view.json") or "{}").get("position", [1,2,3])
    assert camera["position"] == expected and camera["rolled"] and camera["timeSeconds"] == 4.5
    assert camera["forward"] == [1, 0, 0] and camera["up"] == [0, 0, 1] and camera["focalLengthMm"] == 48
    assert len(token) <= 32768
    assert not {"scene", "sceneSerial", "epochSeconds", "epochScope", "sceneEpochSeconds",
                "distant", "farLights", "epochInterval", "epochSegment"}.intersection(camera)
    return scene


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    with viewer(root / "baseline", "--restore", preview=True) as host:
        client = Visitor(host.folder / "s", "one")
        client.send("clock set 0")
        client.send("go p12 orbit")
        loaded(client)
        finish(host, client)
    path, = (root / "profile").glob("sessions/*/session.json")
    baseline = path.read_bytes()
    assert json.loads(baseline)["clock"] == clock(0)

    # A legacy provider still returns a renderer binding for every surface.
    # Preserve the visible one and avoid forwarding all the other skies.
    legacy_provider = root / "unscoped"
    legacy_provider.write_text(f"""#!/usr/bin/env python3
import os, sys
if '--help' in sys.argv:
    print('--ray-forms')
    sys.exit()
assert '--preview-only' not in sys.argv
provider = {str(BODIES / 'build/bin/looks')!r}
os.execv(provider, [provider, *sys.argv[1:]])
""")
    legacy_provider.chmod(0o700)
    with viewer(root / "interrupted", "--restore", "--looks", legacy_provider, preview=True, sky_axes=True) as host:
        client = Visitor(host.folder / "s", "two")
        play_surface(host, client)
        tick = until(lambda: changed(client.heard(), "motion"), "no acknowledged light")[0]
        sky = tick["illumination"]["p12"][0]["previewSky"]
        assert sky["body"] == "p12" and "spheres" not in sky
        assert "previewSky" not in tick["illumination"]["p5"][0]
        finish(host, client)
    assert path.read_bytes() == baseline

    # Ray applied a light but returned mismatched photometry on the first tick.
    # Restore even though the last confirmed epoch names the original scene.
    with viewer(root / "unconfirmed", "--restore", preview=True) as host:
        client = Visitor(host.folder / "s", "three")
        (host.folder / "bad-ack").touch()
        original = play_surface(host, client)
        until(lambda: any(e.get("from") == "clock" and "refused" in e for e in client.heard()),
              "mismatched light did not stop playback")
        assert not changed(client.heard(), "motion")
        stopped = changed(client.heard(), "session")[-1]["clock"]
        assert stopped["paused"] and stopped["seconds"] == 0 and stopped["scope"] == "primary-light-preview"
        assert resolve_surface(host, client) == original
        assert changed(client.heard(), "session")[-1]["clock"] == clock(0)
        finish(host, client, status=1)

    def blends(host):
        return [json.loads(base64.urlsafe_b64decode(json.loads(cmd)[5]))["blendMs"]
                for cmd in host.read("ray.in").splitlines() if cmd.startswith('["epoch-spheres",')]

    # A lens change aborted a validated segment halfway through. Its camera
    # can cross the scene reload but its timestamp cannot become a checkpoint.
    with viewer(root / "partial", "--restore", preview=True, spheres=True) as host:
        client = Visitor(host.folder / "s", "mid")
        (host.folder / "mid-blend").touch()
        original = play_surface(host, client)
        until(lambda: any(e.get("from") == "clock" and "refused" in e for e in client.heard()),
              "an intermediate view was confirmed as a provider endpoint")
        assert blends(host) == [148]
        assert not changed(client.heard(), "motion")
        assert resolve_surface(host, client) == original
        assert changed(client.heard(), "session")[-1]["clock"] == clock(0)
        finish(host, client, status=1)

    os.environ["SPLATIVERSE_CLOCK_BLEND_MS"] = "75"
    with viewer(root / "confirmed", "--restore", preview=True, spheres=True) as host:
        del os.environ["SPLATIVERSE_CLOCK_BLEND_MS"]
        client = Visitor(host.folder / "s", "four")
        original = play_surface(host, client)
        until(lambda: len(changed(client.heard(), "motion")) >= 2, "no successive acknowledged lights")
        assert set(blends(host)) == {75}
        client.send("set clock-blend 0")
        until(lambda: blends(host)[-1] == 0, "zero did not disable blending")
        client.send("set clock-blend none")
        until(lambda: blends(host)[-1] == 75, "environment override was not restored")
        assert not all_of(client.heard(), "refused"), "stale ticket consumed a pending reply"
        client.send("tool")
        client.send("site p12 3 -4")
        client.send("survey")
        client.send("go p4 orbit")
        until(lambda: len([s for s in all_of(client.heard(), "refused") if "clock pause" in s]) == 2,
              "live measurement or travel escaped preview")
        assert "No tools registered." in all_of(client.heard(), "said")
        observed, = [e["details"]["site"] for e in all_of(client.heard(), "entry") if "site" in e.get("details", {})]
        assert observed["clock"]["seconds"] == observed["sample"]["seconds"]
        assert '["scene",' not in host.read("ray.in") and '["site-sample"' not in host.read("ray.in")
        assert resolve_surface(host, client) != original
        snapshots = changed(client.heard(), "motion")
        for motion in snapshots:
            stamp, view = motion["clock"], motion["applied"]
            assert view["epochScope"] == stamp["scope"] == "primary-light-preview" and not stamp["paused"]
            assert view["sceneSerial"] == 41 and view["sceneEpochSeconds"] == 0
            light, = motion["illumination"]["p12"]
            assert motion["illumination"]["p5"][0]["epochSeconds"] == stamp["seconds"]
            assert {body for body,sources in motion["illumination"].items()
                    if any("previewSky" in s or "previewSun" in s for s in sources)} == {"p12"}
            assert view["epochSeconds"] == light["epochSeconds"] == stamp["seconds"] > 0
            assert view["terrain"]["primaryTowardWorld"] == light["previewSun"]["towardWorld"]
            assert view["distant"]["epochSeconds"] == stamp["seconds"]
            assert view["distant"]["spheres"] == light["previewSky"]["spheres"]
            sky = view["farLights"]
            assert sky["submitted"] and sky["sceneEpochSeconds"] == 0 and sky["epochSeconds"] == stamp["seconds"]
            assert len(sky["loadedFromWorld"]) == 9 and light["previewSky"]["body"] == "p12"
        paused = clock(snapshots[-1]["clock"]["seconds"])
        assert changed(client.heard(), "session")[-1]["clock"] == paused
        finish(host, client, status=1)
    saved = json.loads(path.read_bytes())
    assert saved["clock"] == paused and "epochScope" not in saved["camera"]


# Both stars use one receipt. Keep the old epoch on a wrong shadow, even
# when the primary is correct and Ray has advanced its rendered camera.
for mode in ("paired", "bad-shadow", "no-pair-command"):
    with TemporaryDirectory() as tmp:
        folder = Path(tmp) / "test"
        with viewer(folder, "--with", "companions", "--plate", "unused", system="406", pair=mode) as host:
            client = Visitor(folder / "s", mode)
            client.send("clock set 0")
            client.send("go p1.m1 orbit")
            original = play_surface(host, client)
            if mode == "no-pair-command":
                until(lambda: all_of(client.heard(), "refused"), "accepted a static-only pair")
                assert '["epoch-' not in host.read("ray.in")
                finish(host, client, status=1)
            elif mode == "bad-shadow":
                until(lambda: any(e.get("from") == "clock" and "refused" in e for e in client.heard()),
                      "an unconfirmed secondary shadow was published")
                assert not changed(client.heard(), "motion")
                assert resolve_surface(host, client) == original
                finish(host, client, status=1)
            else:
                until(lambda: len(changed(client.heard(), "motion")) >= 2, "no paired motion")
                late = Visitor(folder / "s", "late")
                now = until(late.heard, "no preview snapshot")[0]["now"]
                lights = now["illumination"]["p1.m1"]
                assert all(light["epochSeconds"] == now["session"]["clock"]["seconds"] > 0 for light in lights)
                assert '["scene",' not in host.read("ray.in")
                assert resolve_surface(host, client) != original
                motion = changed(client.heard(), "motion")
                for tick in motion:
                    frame, stamp = tick["applied"], tick["clock"]
                    assert frame["epochScope"] == stamp["scope"] == "directional-light-preview"
                    assert frame["epochSeconds"] == stamp["seconds"] > 0
                    lights = tick["illumination"]["p1.m1"]
                    assert [v["id"] for v in lights] == ["star", "s1"]
                    for slot, light in enumerate(lights):
                        actual = frame["terrain"]["directionalLights"][slot]
                        assert actual["slot"] == slot and actual["shadow"] == ("primary", "local-hard")[slot]
                        assert math.dist(light["toward"], actual["towardWorld"]) < 2e-6
                assert changed(client.heard(), "session")[-1]["clock"] == clock(motion[-1]["clock"]["seconds"])
                finish(host, client)


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    with viewer(root / "start", "--restore") as host:
        client = Visitor(host.folder / "s", "one")
        client.send("go p12 orbit")
        loaded(client)
        client.send("clock play")
        until(lambda: any("without Ray" in r for r in all_of(client.heard(), "refused")), "play started with Ray")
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
        finish(host, client, 1)  # Play was refused while Ray was running.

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

    for failure, outcome in [("stale", "refused"), ("serial", "refused"), ("refuses", "refused"), ("silent", "restore failed")]:
        with viewer(root / failure, "--restore") as host:
            client = Visitor(host.folder / "s", "test")
            loaded(client)
            if failure == "serial":
                # Same path and epoch, but the rendered sample belongs to an older load.
                renderer = Visitor(host.folder / "s", "ray-viewer")
                current = dict(sample, scene=host.read("ray.args").splitlines()[-1], sceneSerial=42, epochSeconds=-321)
                renderer.send("@observer " + json.dumps(current))
                until(lambda: any(s.get("pose", {}).get("sceneSerial") == 42 for s in changed(client.heard(), "session")),
                      "no live scene serial")
                (host.folder / "view.json").write_text(json.dumps({"sceneSerial": 41}))
            else:
                (host.folder / failure).touch()
            client.send("clock set 42")
            until(lambda: any(v.get("done") == outcome for v in changed(client.heard(), "loading")),
                  "failed camera transfer reported success")
            commands = [json.loads(v) for v in host.read("ray.in").splitlines()]
            assert sum(c[0] == "scene" for c in commands) == (failure not in ("stale", "serial"))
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
    # The session's belt and the camera's focus member are distinct.
    root = Path(tmp)
    focus = dict(cartesian=True, body="b2.d1", bodyCenter=[5,2,3], bodyRadius=1.5, metresPerUnit=.125)
    with viewer(root / "start", "--restore", system="3", canonical=True) as host:
        (host.folder / "view.json").write_text(json.dumps(focus))
        client = Visitor(host.folder / "s", "one")
        client.send("clock set 0")
        client.send("go b2 orbit")
        loaded(client)
        client.send("clock set 123")
        loaded(client, 2)
        commands = [json.loads(v) for v in host.read("ray.in").splitlines()]
        scene, = [c[1] for c in commands if c[0] == "scene"]
        token, = [c[1] for c in commands if c[0] == "restore-view"]
        transfer = json.loads(base64.urlsafe_b64decode(token + "==="))
        assert "address" not in transfer and "heightM" not in transfer
        assert transfer["cartesian"] and transfer["position"] == [1,2,3]
        ray = Visitor(host.folder / "s", "ray-viewer")
        ray.send("@observer " + json.dumps(dict(focus, sample="live", scene=scene, frame="world",
                 epochSeconds=123, position=[1,2,3], forward=[1,0,0], up=[0,0,1], focalLengthMm=48)))
        poses = until(lambda: [s for s in changed(client.heard(), "session") if "pose" in s], "missing belt pose")
        assert poses[-1]["body"] == "b2" and focus.items() <= poses[-1]["pose"].items()
        finish(host, client)
    path, = (root / "profile").glob("sessions/*/session.json")
    saved = json.loads(path.read_bytes())
    assert saved["anchor"]["body"] == "b2" and saved["clock"] == clock(123)
    assert focus.items() <= saved["camera"].items() and "address" not in saved["camera"]
    with viewer(root / "restart", "--restore", system="3", canonical=True) as host:
        loaded(Visitor(host.folder / "s", "two"))
        args = host.read("ray.args").splitlines()
        assert args.count("--restore-view") == 1 and "--viewpoint" not in args
        token = args[args.index("--restore-view") + 1]
        assert json.loads(base64.urlsafe_b64decode(token + "===")) == saved["camera"]
        assert '["restore-view",' not in host.read("ray.in")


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

with TemporaryDirectory() as tmp:
    # A newer renderer can project the same terrain on a different sphere.
    # The old recipe is still available when just that capability is absent.
    root = Path(tmp)
    adapter = root / "looks"
    adapter.write_text("""#!/usr/bin/env python3
import json, sys
from pathlib import Path
if '--help' in sys.argv:
    print('--ray-forms')
    sys.exit()
forms = sys.argv[sys.argv.index('--ray-forms')+1].split()
assert 'ice' in forms and 'toward' in forms
if Path(__file__).with_name('upgraded').exists():
    assert 'radius-sea-full' in forms
physical = 'radius-sea-ice' in forms
epoch = next((float(v.split('=')[1]) for v in sys.argv if v.startswith('--epoch=')), None)
for body in ('p12','p4'):
    if '--quick' not in sys.argv and body not in sys.argv:
        continue
    view = dict(id=body, places=['orbit'], ground='continuous sea')
    if physical:
        view.update(ground='1-plates-sea1-r3500000', terrain=dict(radiusExplicit=True, referenceRadiusM=3500000))
    if epoch is not None:
        view.update(epochBound=True, epochSeconds=epoch)
    view['scene'] = body + ' ' + view['ground'] + ('' if epoch is None else f' (epoch {epoch})')
    if Path(__file__).with_name('change').exists():
        view['scene'] += ' changed'
    print(json.dumps(view))
""")
    adapter.chmod(0o755)
    options = ("--restore", "--looks", adapter)

    def sea_camera(radius, explicit):
        token = "1-plates-sea1" + (f"-r{radius}" if explicit else "")
        return dict(address=token+"@0,0,100,0,0", heightM=100,
                    position=[0,0,radius+100], target=[4,0,radius+100],
                    terrain=dict(referenceRadiusM=radius, radiusExplicit=explicit))

    old = sea_camera(6371000, False)
    with viewer(root / "old", *options) as host:
        client = Visitor(host.folder / "s", "old")
        (host.folder / "view.json").write_text(json.dumps(old))
        client.send("go p12 orbit")
        loaded(client)
        finish(host, client)
    path, = (root / "profile").glob("sessions/*/session.json")
    saved = path.read_bytes()
    (root / "upgraded").touch()
    (root / "change").touch()
    with viewer(root / "reject", *options, ice=True) as host:
        client = Visitor(host.folder / "s", "reject")
        until(lambda: "Saved observer is incompatible" in host.read("log"), "changed recipe accepted")
        assert not host.pids("ray")
        finish(host, client)
    assert path.read_bytes() == saved
    (root / "change").unlink()
    with viewer(root / "legacy", *options, ice=True) as host:
        client = Visitor(host.folder / "s", "legacy")
        loaded(client)
        assert '["restore-view",' in host.read("ray.in")
        (host.folder / "view.json").write_text(json.dumps(old))
        client.send("go p4 orbit")
        loaded(client, 2)
        client.send("go p12 orbit")
        loaded(client, 3)
        client.send("clock set 12")
        loaded(client, 4)
        scene = [json.loads(v)[1] for v in host.read("ray.in").splitlines() if v.startswith('["scene",')][-1]
        assert Path(scene).read_text() == "p12 continuous sea (epoch 12.0)"
        finish(host, client)
    assert json.loads(path.read_bytes())["clock"] == clock(12)
    with viewer(root / "restart", *options, ice=True) as host:
        client = Visitor(host.folder / "s", "again")
        loaded(client)
        assert '["restore-view",' in host.read("ray.in")
        (host.folder / "view.json").write_text(json.dumps(old))
        finish(host, client)
    path.rename(root / "legacy.json")
    with viewer(root / "new", *options, ice=True) as host:
        client = Visitor(host.folder / "s", "new")
        (host.folder / "view.json").write_text(json.dumps(sea_camera(3500000, True)))
        client.send("go p12 orbit")
        loaded(client)
        finish(host, client)
    assert json.loads(path.read_bytes())["camera"]["address"].startswith("1-plates-sea1-r3500000@")
    with viewer(root / "physical", *options, ice=True) as host:
        client = Visitor(host.folder / "s", "physical")
        loaded(client)
        assert '["restore-view",' in host.read("ray.in")
        finish(host, client)

# Active browsing shares only completed snapshots. A second client can join
# mid-play and pause. The next site query runs at that exact physical epoch.
invalid = script("clock speed nan\nclock speed 0\nclock speed -1000001\nclock speed 1000001\n", code=1)
assert len(all_of(invalid, "refused")) == 4 and not changed(invalid, "session")
with TemporaryDirectory() as tmp:
    with viewer(Path(tmp) / "browse", "--no-session", system="3") as host:
        client = Visitor(host.folder / "s", "owner")
        client.send("clock speed 2000")
        client.send("clock play")
        until(lambda: len(changed(client.heard(), "motion")) >= 2, "no browsing samples")
        samples = changed(client.heard(), "motion")
        a, b = samples[:2]
        assert 0 < a["clock"]["seconds"] < b["clock"]["seconds"]
        assert a["positions"]["p1"] != b["positions"]["p1"]
        assert a["debris"]["b2"]["members"][0] != b["debris"]["b2"]["members"][0]
        for sample in samples:
            stamp = sample["clock"]
            assert stamp["explicit"] and not stamp["paused"] and stamp["speed"] == 2000
            assert stamp["seconds"] == sample["illumination"]["p1"][0]["epochSeconds"] == sample["debris"]["b2"]["seconds"]
            assert all("previewSky" not in s and "previewSun" not in s
                       for sources in sample["illumination"].values() for s in sources)
        # Only the initial switch to physical time sends whole catalogue rows.
        assert len(changed(client.heard(), "bodies")) <= 1
        late = Visitor(host.folder / "s", "second")
        now = until(late.heard, "second client did not connect")[0]["now"]
        assert now["session"]["clock"]["seconds"] == now["debris"]["b2"]["seconds"] >= b["clock"]["seconds"]
        client.link.close()
        late.send("go p1 orbit")
        late.send("seed 190")
        until(lambda: len([r for r in all_of(late.heard(), "refused") if "clock pause" in r]) == 2, "unguarded transition")
        late.send("clock step -1h")
        until(lambda: len([r for r in all_of(late.heard(), "refused") if "clock pause" in r]) == 3, "unguarded step")
        late.send("clock speed -2000")
        def rewinding():
            times = [m["clock"]["seconds"] for m in changed(late.heard(), "motion") if m["clock"]["speed"] == -2000]
            return len(times) >= 2 and times[-1] < times[-2]
        until(rewinding, "reverse clock did not move the shared epoch backwards")
        late.send("clock speed 50")
        late.send("clock pause")
        late.send("site p1 3 -4")
        site = until(lambda: next((e["details"]["site"] for e in all_of(late.heard(), "entry")
                                   if "site" in e.get("details", {})), None), "missing site")
        last = changed(late.heard(), "session")[-1]["clock"]
        assert last["paused"] and last["speed"] == 50
        assert last == site["clock"] and last["seconds"] == site["sample"]["seconds"]
        time.sleep(.35)
        assert changed(late.heard(), "session")[-1]["clock"] == last and not host.pids("ray")
        finish(host, late, 1)

# A deliberately slow provider replies with an obsolete sample. The control
# socket remains responsive and the session never publishes the stale epoch.
with TemporaryDirectory() as tmp:
    folder = Path(tmp)
    provider = folder / "delayed"
    provider.write_text(f'''#!/usr/bin/env python3
import os, pathlib, sys, time
args = sys.argv[1:]
path = {str(BODIES / "build/bin/looks")!r}
epoch = next((a for a in args if a.startswith("--epoch=")), None)
if epoch and float(epoch.split("=")[1]) > 0:
    pathlib.Path(__file__).with_suffix(".wait").touch()
    time.sleep(.6)
    args[args.index(epoch)] = "--epoch=0"
os.execv(path, [path, *args])
''')
    provider.chmod(0o700)
    with viewer(folder / "stale", "--looks", provider) as host:
        client = Visitor(host.folder / "s", "owner")
        client.send("clock play")
        until(provider.with_suffix(".wait").exists, "sample did not start")
        client.send("clock")
        until(lambda: any("Clock paused" in reason for reason in all_of(client.heard(), "refused")), "stale reply accepted")
        events = client.heard()
        assert len([s for s in all_of(events, "said") if "playing" in s]) == 2
        assert not changed(events, "motion") and changed(events, "session")[-1]["clock"] == clock(0)
        finish(host, client, 1)


def distant_live(host, client, seconds):
    # The observer supplies the active serial independently of view-sample.
    ray = Visitor(host.folder / "s", "ray-viewer")
    ray.send("@observer " + json.dumps(dict(sample="live", scene=host.read("ray.args").splitlines()[-1],
             frame="world", epochSeconds=seconds, sceneSerial=41, position=[1, 2, 3], forward=[1, 0, 0],
             up=[0, 0, 1], focalLengthMm=48)))
    until(lambda: any(s.get("pose", {}).get("sceneSerial") == 41 for s in changed(client.heard(), "session")),
          "no distant scene serial")


def frame_clock(seconds):
    return dict(clock(seconds), frame="focus", focusId="p3")


# A direct change of epoch keeps the observer stationary. Submit its
# camera with the new scene when supported, even without clock frame focus.
with TemporaryDirectory() as tmp:
    for combined in (True, False):
        with viewer(Path(tmp) / str(combined), system="334", focus=True, combined=combined) as host:
            client = Visitor(host.folder / "s", "jump")
            client.send("clock set 0")
            client.send("go p3 orbit")
            loaded(client)
            distant_live(host, client, 0)
            client.send("clock set 87879.176")
            loaded(client, 2)
            commands = [json.loads(line) for line in host.read("ray.in").splitlines()]
            changes = [c for c in commands if c[0] in ("scene-view", "scene", "restore-view")]
            expected = ["scene-view"] if combined else ["scene", "restore-view"]
            assert [c[0] for c in changes] == expected, changes
            pose = json.loads(base64.urlsafe_b64decode(changes[-1][-1] + "==="))
            assert pose["focalLengthMm"] == 48 and pose["exposureStops"] == -2.25
            assert "epochSeconds" not in pose and "distant" not in pose
            finish(host, client)


with TemporaryDirectory() as tmp:
    # Use an actual generated distant sphere, including its quantized axis
    # and turn. The stand-in reads geometry from the scene, not the adapter.
    root = Path(tmp)
    with viewer(root / "first", "--restore", system="334", focus=True) as host:
        client = Visitor(host.folder / "s", "one")
        client.send("clock set 0")
        client.send("go p3 orbit")
        loaded(client)
        distant_live(host, client, 0)
        client.send("clock frame focus")
        loaded(client, 2)
        assert changed(client.heard(), "session")[-1]["clock"] == frame_clock(0)
        client.send("clock step +40m")
        loaded(client, 3)
        assert changed(client.heard(), "session")[-1]["clock"] == frame_clock(2400)
        finish(host, client)
    path, = (root / "profile").glob("sessions/*/session.json")
    saved = json.loads(path.read_bytes())
    assert saved["clock"] == frame_clock(2400)
    moving = saved["camera"]
    assert moving["position"] != [1, 2, 3] and moving["cartesian"] and moving["rolled"]
    assert moving["focalLengthMm"] == 48 and moving["exposureStops"] == -2.25
    with viewer(root / "resume", "--restore", system="334", focus=True) as host:
        client = Visitor(host.folder / "s", "two")
        loaded(client)
        assert changed(client.heard(), "session")[-1]["clock"] == frame_clock(2400)
        distant_live(host, client, 2400)
        client.send("clock step -40m")
        loaded(client, 2)
        token = [json.loads(s)[1] for s in host.read("ray.in").splitlines() if s.startswith('["restore-view"')][-1]
        back = json.loads(base64.urlsafe_b64decode(token + "==="))
        for k, v in dict(position=[1, 2, 3], target=[5, 2, 3], forward=[1, 0, 0], up=[0, 0, 1]).items():
            assert max(abs(x-y) for x, y in zip(back[k], v)) < 1e-6, back
        client.send("clock frame world")
        until(lambda: changed(client.heard(), "session")[-1]["clock"] == clock(0), "still attached")
        client.send("clock frame focus")
        loaded(client, 3)
        (host.folder / "wrong-turn").touch()
        client.send("clock set 4800")
        until(lambda: any(v.get("done") == "refused" for v in changed(client.heard(), "loading")),
              "a different orientation was accepted")
        assert changed(client.heard(), "session")[-1]["clock"] == frame_clock(0)
        assert host.read("ray.in").count('["scene",') == 1
        finish(host, client, status=1)
    with viewer(root / "mismatch", "--restore", system="334", focus=True, wrong_turn=True) as host:
        client = Visitor(host.folder / "s", "three")
        until(lambda: any(s["status"] == "restore failed" for s in changed(client.heard(), "checkpoint")),
              "restart accepted a different rendered orientation")
        finish(host, client, status=1)
    assert json.loads(path.read_bytes()) == saved
    with viewer(root / "detach", "--restore", system="334", focus=True) as host:
        client = Visitor(host.folder / "s", "four")
        loaded(client)
        client.send("go p5 orbit")
        loaded(client, 2)
        assert changed(client.heard(), "session")[-1]["clock"] == clock(2400)


def play_focus(host, client):
    client.send("clock set 0")
    client.send("go p3 orbit")
    loaded(client)
    distant_live(host, client, 0)
    client.send("clock frame focus")
    loaded(client, 2)
    client.send("clock speed 2400")
    client.send("clock play")


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    with viewer(root / "no-rotation", system="334", focus=True) as host:
        client = Visitor(host.folder / "s", "legacy")
        play_focus(host, client)
        until(lambda: any("rotation preview" in s for s in all_of(client.heard(), "refused")), "legacy preview allowed")
        assert '["epoch-focus",' not in host.read("ray.in")
        finish(host, client, 1)

    with viewer(root / "rotation", "--restore", system="334", focus=True, rotate=True, combined=True) as host:
        client = Visitor(host.folder / "s", "spin")
        play_focus(host, client)
        until(lambda: len(changed(client.heard(), "motion")) >= 2, "no focus receipts")
        assert not all_of(client.heard(), "refused")
        client.send("ray record stop")
        until(lambda: '["record","stop"]' in host.read("ray.in"), "film could not stop during playback")
        client.send("ray record start")
        client.send("clock frame world")
        client.send("survey")
        until(lambda: len([s for s in all_of(client.heard(), "refused") if "clock pause" in s]) == 3,
              "preview allowed survey or frame switch")
        assert '["scene",' not in host.read("ray.in")
        client.send("clock pause")
        loaded(client, 4)
        motion = changed(client.heard(), "motion")
        for event in motion:
            stamp, view, focus = event["clock"], event["applied"], event["focusFrame"]
            assert stamp["scope"] == view["epochScope"] == "focus-rotation-preview" and not stamp["paused"]
            assert stamp["frame"] == "focus" and stamp["focusId"] == view["body"] == focus["id"] == "p3"
            assert stamp["seconds"] == view["epochSeconds"] == focus["epochSeconds"] > 0
            assert view["sceneEpochSeconds"] == 0 and view["sceneSerial"] == 41
            sphere, = view["distant"]["spheres"]
            assert all(focus[key] == sphere[key] for key in
                       ("center","radius","axis","turnDeg","lightTowardWorld","lightStrength"))
        assert motion[0]["focusFrame"]["turnDeg"] != focus["turnDeg"]
        commands = [json.loads(s) for s in host.read("ray.in").splitlines()]
        assert not any(c[0] in ("scene", "restore-view") for c in commands)
        index, = [i for i,c in enumerate(commands) if c[0] == "scene-view"]
        assert [c[0] for c in commands[index+1:index+3]] == ["is-the-scene-there", "view-sample"]
        paused = frame_clock(stamp["seconds"])
        assert changed(client.heard(), "session")[-1]["clock"] == dict(paused,speed=2400)
        finish(host, client, 1)
    path, = (root / "profile").glob("sessions/*/session.json")
    saved = json.loads(path.read_bytes())
    assert saved["clock"] == paused and saved["anchor"]["focusFrame"] == focus
    assert "epochScope" not in saved["camera"] and saved["camera"]["sceneSerial"] == 42
    assert math.dist(saved["camera"]["position"], view["position"]) < 1e-6
    assert saved["camera"]["focalLengthMm"] == 48 and saved["camera"]["exposureStops"] == -2.25

    with viewer(root / "resume-spin", "--restore", system="334", focus=True, rotate=True) as host:
        client = Visitor(host.folder / "s", "again")
        loaded(client)
        assert changed(client.heard(), "session")[-1]["clock"] == paused
        client.send("clock play")
        until(lambda: changed(client.heard(), "motion"), "restart lost the attached frame")
        finish(host, client)
    assert json.loads(path.read_bytes()) == saved

    # A paused attachment still works without light telemetry, but a fresh
    # preview must not start without the loaded sphere's light.
    with viewer(root / "absent-light", system="334", focus=True, rotate=True) as host:
        (host.folder / "no-focus-light").touch()
        client = Visitor(host.folder / "s", "missing")
        play_focus(host, client)
        until(lambda: any(s.get("done") == "refused" for s in changed(client.heard(), "loading")),
              "missing light accepted")
        assert '["epoch-focus",' not in host.read("ray.in")
        finish(host, client, 1)

    # The renderer advanced and moved its camera. A bad first receipt must
    # never become the source for a reload of the original scene.
    for bad in ("bad-turn", "bad-serial", "bad-scene-epoch", "lost-focus", "bad-light", "bad-strength"):
        with viewer(root / bad, system="334", focus=True, rotate=True) as host:
            (host.folder / bad).touch()
            client = Visitor(host.folder / "s", "stop")
            play_focus(host, client)
            if bad == "lost-focus":
                until(lambda: '["epoch-focus",' in host.read("ray.in"), "no outstanding rotation")
                client.send("\x1b")
            until(lambda: any("Clock paused" in r for r in all_of(client.heard(), "refused")), bad)
            assert not changed(client.heard(), "motion")
            assert changed(client.heard(), "session")[-1]["clock"] == dict(
                frame_clock(0), scope="focus-rotation-preview", speed=2400)
            client.send("clock pause")
            loaded(client, 4)
            commands = [json.loads(s) for s in host.read("ray.in").splitlines()]
            assert [c[1] for c in commands if c[0] == "scene"] == [host.read("ray.args").splitlines()[-1]]
            token, = [c[1] for c in commands if c[0] == "restore-view"]
            restored = json.loads(base64.urlsafe_b64decode(token + "==="))
            assert math.dist(restored["position"], [1,2,3]) < 1e-6
            assert not {"epochSeconds","epochScope","sceneEpochSeconds","sceneSerial","distant"}.intersection(restored)
            assert changed(client.heard(), "session")[-1]["clock"] == dict(frame_clock(0),speed=2400)
            finish(host, client, 1)
