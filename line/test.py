"""The command line over a generated system, driven by text alone. Scripts stand in for Ray and the navigator's window, so it needs no display."""
import base64
import errno
import fcntl
import json
import os
import pty
import re
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
import zlib
from pathlib import Path

BUILD = Path(sys.argv[1] if len(sys.argv) > 1 else "build/bin").absolute()
ROOT = Path(__file__).resolve().parents[1]
BODIES = Path(os.environ.get("BODIES", ROOT.parent / "bodies")).absolute()  # splativerse/bodies, built in its folder build
KEPT = BODIES / "system/kept-190.jsonl"
OTHER = BODIES / "system/kept-1797.jsonl"
REMEMBERED = tempfile.TemporaryDirectory()  # never the folder of whoever runs this
os.environ["SPLATIVERSE_SETTINGS"] = REMEMBERED.name
for key in ("SPLATIVERSE_CLOCK_BLEND_MS", "RAY_LAND_MEMORY", "RAY_LAND_WAIT", "RAY_COVER_WAVELETS"):
    os.environ.pop(key, None)
STAND_IN = """#!/usr/bin/env python3
import json, os, sys, time
if sys.argv[1:] == ["--commands"]:  # what a real Ray has printed
    commands = open("{words}").read()
    if os.path.exists("{folder}/landing"):
        commands = commands.replace("  goto ADDRESS", "  goto ADDRESS [LANDING]")
    print(commands, end="")
    if os.path.exists("{folder}/survey"): print("  site-sample")
    if os.path.exists("{folder}/overlay"): print("  overlay LAYER on/off")
    if os.path.exists("{folder}/optics"): print("  optics PROFILE on/off\\n  windscreen on/off\\n  pointer-ease [MS]\\n      MS is a number from 0 to 20.")
    if os.path.exists("{folder}/epoch"): print("  view-sample\\n  restore-view TOKEN")
    if os.path.exists("{folder}/combined"): print("  scene-view FILE TOKEN")
    if os.path.exists("{folder}/rotating"):
        print("  record ACTION")
        print("  epoch-focus REQUEST SERIAL BEFORE AFTER ID X Y Z R M U V W TURN LX LY LZ STRENGTH")
    if os.path.exists("{folder}/spheres"): print("  epoch-spheres REQUEST SERIAL BEFORE AFTER TOKEN")
    if os.path.exists("{folder}/preview"): print("  epoch-sun REQUEST SERIAL BEFORE AFTER X Y Z R G B INTENSITY AMBIENT RADIUS")
    if os.path.exists("{folder}/pair") and not os.path.exists("{folder}/no-pair-command"):
        print("  epoch-lights REQUEST SERIAL BEFORE AFTER X Y Z R G B INTENSITY AMBIENT RADIUS U V W RED GREEN BLUE POWER")
    if os.path.exists("{folder}/tool-pose"): print("  barrier TOKEN")
    if os.path.exists("{folder}/crossing"): print("  pose X Y Z FX FY FZ UX UY UZ FOCAL [SECONDS]\\n  stop-flight")
    if os.path.exists("{folder}/flights"): print("  fly-to ADDRESS [LANDING]\\n  hud [MODE]")
    sys.exit()
here = "{folder}/{name}"
if "--help" in sys.argv:
    print("  --walk  Walk or fly from the start" if os.path.exists("{folder}/walks") else "  --view  Open just the scene viewer")
    sys.exit()
if "--forms" in sys.argv:  # what a scene can say, asked by the line itself
    if os.path.exists("{folder}/launch"): print("viewpoint launch")
    if os.path.exists("{folder}/pair"):
        print("planet ground height-map radius bare ice air cover-zero\\nsun toward\\ndistant light\\nfar-lights")
        print("directional toward color intensity shadow epoch-lights")
    elif os.path.exists("{folder}/focus"):
        rotation = " epoch-focus" if os.path.exists("{folder}/rotating") else ""
        print("planet ground\\nsun toward\\ndistant light track focus" + rotation + "\\nfar-lights")
    elif os.path.exists("{folder}/canonical"):
        print("planet ground frame-canonical\\nsun toward color intensity ambient radius\\ndistant at r color light focus\\ncamera launch-restore\\nviewpoint\\nphysics\\nrender")
    elif os.path.exists("{folder}/sky"):
        motion = " epoch-spheres" if os.path.exists("{folder}/spheres") else ""
        axes = " epoch-axes" if os.path.exists("{folder}/sky-axes") else ""
        ice = " radius-sea-full radius-sea-ice" if os.path.exists("{folder}/ice-radius") else ""
        print("planet seed landforms sea snow bare ice" + ice + "\\nsun azimuth elevation toward\\ndistant at r axis turn color light picture rings" + motion + "\\nfar-lights" + axes + "\\nsurface-gravity")
    if os.path.exists("{folder}/epoch"): print("epoch")
    sys.exit(0 if os.path.exists("{folder}/sky") else 1)
if "--control-stdin" in sys.argv:
    assert os.environ.get("QT_FORCE_STDERR_LOGGING") == "1"
    assert os.environ.get("QT_MESSAGE_PATTERN") == "%{{message}}"
    with open("{folder}/ray.terrain", "w") as f:
        print(*(os.environ.get("RAY_" + k, "-") for k in ("LAND_MEMORY", "LAND_WAIT", "COVER_WAVELETS")), file=f)
with open(here + ".pids", "a") as f: print(os.getpid(), file=f)
with open(here + ".args", "w") as f: print(*sys.argv[1:], sep="\\n", file=f)
if sys.argv[-1] == "no-such-scene":
    print("There is no scene file and no scene no-such-scene below here.", file=sys.stderr, flush=True)
    sys.exit(2)
scene = sys.argv[-1]
serial, preview = 41, None
restored = dict()
if "--restore-view" in sys.argv:
    assert os.path.exists("{folder}/canonical")
    print("Ray restored view", flush=True)
for line in sys.stdin:
    with open(here + ".in", "a") as f: f.write(line)
    if line.startswith('["scene-view",'):
        _, scene, token = json.loads(line)
        serial, preview = serial + 1, None
        line = json.dumps(["restore-view", token])
    if line.startswith('["scene",') and not os.path.exists("{folder}/refuses"):
        scene, serial, preview = json.loads(line)[1], serial + 1, None
    epoch = dict()
    if os.path.exists("{folder}/epoch"):
        import re
        match = re.search(r"\\(epoch ([^ )]+)\\)",open(scene).read())
        if match: epoch["epochSeconds"] = float(match[1])
        if line.startswith('["restore-view",') and os.path.exists("{folder}/focus"):
            import base64
            restored = json.loads(base64.urlsafe_b64decode(json.loads(line)[1] + "==="))
        if line.startswith('["restore-view",') and not os.path.exists("{folder}/silent"): print("Ray restored view", flush=True)
        advancing = line.startswith(('["epoch-spheres",', '["epoch-sun",', '["epoch-lights",', '["epoch-focus",'))
        if advancing:
            command = json.loads(line)
            if os.path.exists("{folder}/spheres"):
                import base64
                assert command[0] == "epoch-spheres" and len(command) == 6
                packet = json.loads(base64.urlsafe_b64decode(command[5]))
                assert packet["epochSeconds"] == command[4]
                spheres = packet["spheres"]
                command = ["epoch-sun", *command[1:5], *packet["lighting"]]
            pair = command[0] == "epoch-lights"
            size = 21 if pair else 19 if command[0] == "epoch-focus" else 14
            assert len(command) == size + (10 if os.path.exists("{folder}/sky-axes") else 0) and command[2] == serial
            assert pair == ("(directional " in open(scene).read())
            assert command[3] == (preview[4] if preview else epoch["epochSeconds"])
            preview = command
        if advancing or line.startswith('["view-sample"'):
            if os.path.exists("{folder}/stale"): epoch["epochSeconds"] = 17
            view = dict(sample="rendered", scene=scene, frame="world", timeSeconds=4.5, paused=False,
                  lastRecordedFrame=5, position=[1,2,3], target=[5,2,3], forward=[1,0,0], up=[0,0,1],
                  navigation="flight", rolled=True, focalLengthMm=48, filmScale=.5, distance=4,
                  exposureMode="fixed", exposureStops=-2.25, aperture=.1, focusDistance=3,
                  terrain=dict(cellM=2, **epoch), **epoch)
            if os.path.exists("{folder}/view.json"):
                view.update(json.load(open("{folder}/view.json")))
                if view.get("cartesian"): view.pop("terrain")
                else: view["terrain"].update(epoch)
            if os.path.exists("{folder}/preview"): view["sceneSerial"] = serial
            if os.path.exists("{folder}/focus"):
                view.update(restored)
                view.pop("terrain",None)
                row = next(v for v in open(scene) if v.startswith("(distant ") and "(focus " in v)
                def field(name):
                    return list(map(float,row.split("("+name+" ")[1].split(")")[0].split()))
                sphere = dict(id=row.split('"')[1], center=field("at"), radius=field("r")[0],
                              axis=field("axis"), turnDeg=field("turn")[0])
                if os.path.exists("{folder}/rotating"):
                    light = open(scene).read().split(row)[1].splitlines()[0]
                    def beam(key): return list(map(float,light.split("("+key+" ")[1].split(")")[0].split()))
                    sphere.update(lightTowardWorld=beam("toward"), lightStrength=beam("strength")[0])
                    if os.path.exists("{folder}/no-focus-light"): sphere.pop("lightStrength")
                scale = field("focus")[0]
                if os.path.exists("{folder}/wrong-turn"): sphere["turnDeg"] += 1
                view.update(scene=scene, sceneSerial=serial, body=sphere["id"], bodyCenter=sphere["center"],
                            bodyRadius=sphere["radius"], metresPerUnit=scale,
                            distant=dict(focusId=sphere["id"], focusSubmitted=True, spheres=[sphere], metresPerUnit=scale), **epoch)
            if preview and preview[0] == "epoch-focus":
                assert preview[5] == sphere["id"] and preview[6:9] == sphere["center"]
                assert preview[9:11] == [sphere["radius"], scale]
                sphere.update(axis=preview[11:14], turnDeg=preview[14],
                              lightTowardWorld=preview[15:18], lightStrength=preview[18])
                view.update(epochScope="focus-rotation-preview", sceneEpochSeconds=epoch["epochSeconds"],
                            epochSeconds=preview[4], lastRecordedFrame=5 + preview[1],
                            cartesian=True, rolled=True, position=[1, 2, 3+preview[1]], target=[5, 2, 3+preview[1]])
            elif preview:
                radius = view["terrain"].get("referenceRadiusM", 6371000)
                view.update(epochScope="primary-light-preview", sceneEpochSeconds=epoch["epochSeconds"],
                            epochSeconds=preview[4], lastRecordedFrame=5 + preview[1])
                view["terrain"].update(epochSeconds=preview[4], primaryEnabled=True, primaryTowardWorld=preview[5:8],
                    primaryColor=preview[8:11], primaryIntensity=preview[11], primaryAmbient=preview[12],
                    primaryRadiusDeg=preview[13], referenceRadiusM=radius)
                if os.path.exists("{folder}/spheres"):
                    view["distant"] = dict(epochSeconds=preview[4], count=len(spheres), units="scene", spheres=spheres)
                if os.path.exists("{folder}/sky-axes"):
                    view["farLights"] = dict(sceneEpochSeconds=preview[-10], epochSeconds=preview[4],
                                             loadedFromWorld=preview[-9:], submitted=True)
                if os.path.exists("{folder}/mid-blend"):
                    view["epochSeconds"] = view["terrain"]["epochSeconds"] = (preview[3] + preview[4]) / 2
                    view["epochInterval"] = {{"requestId":preview[1], "from":preview[3], "to":preview[4]}}
                if preview[0] == "epoch-lights":
                    view["epochScope"] = view["terrain"]["epochScope"] = "directional-light-preview"
                    view["terrain"]["sceneEpochSeconds"] = epoch["epochSeconds"]
                    view["terrain"]["directionalLights"] = [
                        dict(slot=0, enabled=True, towardWorld=preview[5:8], color=preview[8:11],
                             intensity=preview[11], shadow="primary"),
                        dict(slot=1, enabled=True, towardWorld=preview[14:17], color=preview[17:20],
                             intensity=preview[20], shadow="local-hard")]
            if advancing:
                if os.path.exists("{folder}/lost-focus"): continue
                if os.path.exists("{folder}/bad-light"): sphere["lightTowardWorld"][0] += .5
                if os.path.exists("{folder}/bad-strength"): sphere["lightStrength"] += 1
                if os.path.exists("{folder}/bad-turn"): sphere["turnDeg"] += 1
                if os.path.exists("{folder}/bad-serial"): view["sceneSerial"] += 1
                if os.path.exists("{folder}/bad-scene-epoch"): view["sceneEpochSeconds"] += 1
                if os.path.exists("{folder}/bad-shadow"):
                    view["terrain"]["directionalLights"][1]["shadow"] = "off"
                # A delayed rejection for another ticket cannot consume the pending reply.
                print("Ray epoch", json.dumps(dict(requestId=preview[1]+1000, ok=False, reason="stale ticket")), flush=True)
                if os.path.exists("{folder}/bad-ack"):
                    # The light actually advanced. Only the acknowledgment is wrong.
                    view["terrain"]["primaryIntensity"] += 1
                print("Ray epoch", json.dumps(dict(requestId=preview[1], ok=True, view=view)), flush=True)
            else:
                print(json.dumps(view), flush=True)
    if line.startswith('["barrier",') and os.path.exists("{folder}/tool-pose"):
        token = json.loads(line)[1]
        assert token.startswith("pose-")
        pose = dict(sample="live", scene=scene, frame="world", position=[11,12,13],
                    forward=[1,0,0], up=[0,0,1], focalLengthMm=42)
        print("Ray barrier", token, json.dumps(pose), flush=True)
    if line.startswith('["stop-flight"'):
        stopped = dict(scene=scene, arrived=False, **epoch, position=[21.25,4000000,-450000000],
                       forward=[1,0,0], up=[0,0,1], focalLengthMm=42)
        print("Ray coast " + json.dumps(stopped), flush=True)
    if line.startswith('["pose",') and os.path.exists("{folder}/finish"):
        args = json.loads(line)
        if len(args)==12:
            end = dict(scene=scene, arrived=True, position=args[1:4], forward=args[4:7],
                       up=args[7:10], focalLengthMm=args[10])
            print("Ray coast " + json.dumps(end), flush=True)
    if line.startswith('["site-sample"'):
        camera = dict(scene=sys.argv[-1], sample="live", latitudeDeg=1, longitudeDeg=2, heightM=15)
        if os.path.exists("{folder}/stale"): camera["scene"] = "other"
        terrain = dict(cellM=2, radiusM=100, referenceRadiusM=6371000, gravityMps2=9.81)
        if os.path.exists("{folder}/region.json"):
            with open("{folder}/region.json") as stream: terrain["surfaceStream"] = json.load(stream)
        for i, point in enumerate(["center","north","east","south","west"]):
            terrain[point] = dict(groundM=10+i, depthM=3 if not i else 0)
        print(json.dumps(dict(camera=camera,terrain=terrain)), flush=True)
    if line == '["screenshot"]\\n': print("Rejected scene command: for the test", file=sys.stderr, flush=True)
    if line.startswith('["exposure"'):  # the older Ray wants a number and true or false, a new one has three modes
        words = json.loads(line)
        if os.path.exists("{folder}/a-room"): print("Rejected scene command: exposure works only on a planet.", flush=True)
        elif isinstance(words[1], str) and not (os.path.exists("{folder}/new") and isinstance(words[2], (int, float))): print("Rejected scene command: STOPS must be a number from -10 to 10.", flush=True)
        elif len(words) > 2 and not isinstance(words[2], (bool, int, float)): print("Rejected scene command: ADAPTS must be on or off.", flush=True)
        elif isinstance(words[1], str): print("The exposure is " + words[1] + ", " + str(words[2]) + " stops.", flush=True)
    if line.startswith('["goto","1-plates') and len(json.loads(line)) == 2:  # west of longitude 0 all is sea, east of it 812.4 m high
        at = [float(v) for v in json.loads(line)[1].split("@")[1].split(",")]
        deep = (0 if at[1] < 0 else 812.4) - at[2]
        if deep > .05 and not os.path.exists("{folder}/says-no-height"): print("This address is %.*f m below the %s, so the view is from there." % (deep < 1000, deep, "surface of the sea" if at[1] < 0 else "ground"), flush=True)
    if line == '["is-this-the-ground"]\\n': print("Rejected scene command: There is no command is-this-the-ground.", flush=True)
    if line == '["copy-address"]\\n': print("The address is terra@1,2,3,4,5", flush=True)
    if line.startswith('["scene"') and (os.path.exists("{folder}/refuses") or "no-such-scene" in line): print("Rejected scene command: " + line.split('"')[3] + " did not open, and the scene stays as it was.", flush=True)
    if line.startswith('["scene"') and os.path.exists("{folder}/dies"): sys.exit(3)
    if line == '["is-the-scene-there"]\\n': time.sleep(2 if os.path.exists("{folder}/slow") else .3); print("Rejected scene command: There is no command is-the-scene-there.", flush=True)
while True: time.sleep(1)  # as Ray does when nobody can send commands any more
"""


def stand_in(folder, name):
    path = Path(folder, f"{name}.py")
    path.write_text(STAND_IN.format(folder=folder, name=name, words=Path(__file__).with_name("test_ray_commands.txt")))
    path.chmod(0o755)
    return path


def scenes():
    """A folder as Ray has it: the scene that looks needs, and two more names."""
    folder = Path(REMEMBERED.name, "scenes")
    for name, text in (("planet/continents", (BODIES / "looks/scenes/planet/continents.scene").read_text()), ("physics/pendant", ""), ("physics/pendant-tour", "")):
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / f"{name}.scene").write_text(text)
    return folder


def line(*options, system=None):
    """The program with the others that it asks."""
    return [str(word) for word in (BUILD / "ray_line", system or KEPT, "--generator", BODIES / "build/bin/system", "--looks", BODIES / "build/bin/looks", "--scenes", scenes(), "--systems", BODIES / "system", "--ray", stand_in(REMEMBERED.name, "nobody"), *options)]


def chunk(name, data):
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))


# A gray picture of 8 by 8 pixels, as PNG.
PICTURE = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 8, 8, 8, 0, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes([0] + [128] * 8) * 8)) + chunk(b"IEND", b"")


def until(ready, what, seconds=10):
    end = time.monotonic() + seconds
    while not (found := ready()):
        assert time.monotonic() < end, what
        time.sleep(.02)
    return found


def script(text, *options, code=0):
    """What a script gives, as the lines that everybody hears."""
    run = subprocess.run(line("--json", *options), input=text, capture_output=True, text=True, timeout=60)
    assert run.returncode == code, (run.returncode, run.stdout[-500:], run.stderr)
    return [json.loads(line) for line in run.stdout.splitlines()]


def all_of(lines, key):
    return [line[key] for line in lines if key in line]


def changed(lines, key):
    return [line["to"] for line in lines if line.get("changed") == key]


def value(lines, body, name):
    return next(b for b in changed(lines, "bodies")[-1] if b["id"] == body)[name]


def startup_pin():
    path = Path(REMEMBERED.name, "startup.json")
    assert not path.exists()
    assert all_of(script("pin orbit p12\n", code=1), "refused")
    events = script("seed 17305 p2\npin orbit p2\npin\n")
    assert changed(events, "pinnedOrbit")[-1] == "17305 / p2"
    assert changed(events, "at")[-1] == "p2"
    raw = path.read_bytes()
    saved = json.loads(raw)
    assert saved["seed"] == "17305" and saved["parts"] == [] and saved["view"] == "orbit"
    assert saved["body"] == "p2" and len(saved["generatorSha256"]) == 64
    assert path.stat().st_mode & 0o077 == 0
    rejected = script("seed 17305 p2\npin orbit p999\nnear s16-1\npin orbit p1\n", code=1)
    assert len(all_of(rejected,"refused")) == 2 and path.read_bytes() == raw
    assert "17305 / p2" in all_of(script("pin\npin clear\n"), "said")[0] and not path.exists()
    path.write_text('{"version":99}')
    assert all_of(script("pin clear\n", code=1), "refused") and path.read_text() == '{"version":99}'
    path.unlink()


def saved_search():
    def results(events):
        return [e["details"] for e in all_of(events, "entry") if "search" in e.get("details", {})]

    run = script("find 100 kind=planet gravity>0\nfind save control\nfind near 5 2 star.class=M kind=belt\nfind save belts\nfind near more\n")
    many, belts, next_belts = results(run)
    search = many["search"]
    assert search["examined"] == search["lastSeed"] == 100 and search["firstSeed"] == 1
    assert search["truncated"] and search["completed"] and len(search["results"]) == 200 < search["matches"]
    assert search["results"][0]["units"]["gravity"] == "m/s2" and len(search["generatorSha256"]) == 64
    assert all(r["id"] == r["frame"] for r in search["results"])
    assert belts["search"]["results"][0]["host"] == belts["rows"][0][0]
    assert next_belts["search"]["offset"] == 2
    folder = Path(REMEMBERED.name, "searches")
    path = folder / "control.json"
    assert path.stat().st_mode & 0o077 == 0
    reopened = script("find read control\nfind read belts\n")
    assert len(changed(reopened, "bodies")) == 1
    for live, saved in zip([many, belts], results(reopened), strict=True):
        assert live["search"] == saved["search"] and live["rows"] == saved["rows"] and "clicks" not in saved
    original = path.read_bytes()
    failures = script("find 1 kind=planet\nfind save control\nfind save ../escape\nfind read missing\n", code=1)
    assert len(all_of(failures, "refused")) == 3 and path.read_bytes() == original
    broken = json.loads(original)
    broken["rows"][0].append("extra")
    (folder / "broken.json").write_text(json.dumps(broken))
    assert all_of(script("find read broken\n", code=1), "refused")
    empty = results(script("find 1 gravity>100000\nfind save empty\nfind read empty\n"))
    assert len(empty) == 2 and empty[0]["search"]["matches"] == 0 and empty[1]["search"] == empty[0]["search"]


def nearby_search():
    def pages(events):
        return [e["details"] for e in all_of(events, "entry") if "search" in e.get("details", {})]

    # Scope follows the browsed host. The search never visits a result by itself.
    query = "find near 5 2 star.class=M kind=belt\n"
    events = script(query + "find near more\n" + query + "find near 1 16\nfind near 500 128 star.class=M\n")
    first, second, again, empty, distant = pages(events)
    assert first == again and len(changed(events, "bodies")) == 1
    assert first["search"]["generated"] == 2 and first["search"]["completeVolume"]
    assert first["search"]["more"] and second["search"]["offset"] == 2
    assert set(r[0] for r in first["rows"]).isdisjoint(r[0] for r in second["rows"])
    assert not empty["search"]["eligible"] and not empty["search"]["more"]
    assert not distant["search"]["completeVolume"] and distant["search"]["generated"] == 0
    # A system is identified by its catalogue host and stated stellar values.
    # A seed by itself would search unrelated worlds.
    assert {r[3] for r in first["rows"] if r[0] == "s16-1"} == {"b1","b2"}
    click = next(c for c in first["clicks"] if c.startswith("near s16-1 b2 "))
    visit = script(click + "\nfind near 5 1\n")
    assert changed(visit, "at")[-1] == "b2" and pages(visit)[0]["search"]["center"] == "s16-1"
    # Enter an actual host omitted from the 4096 display points.
    home = changed(events, "neighborhood")[0]
    outside = [(r[0], c) for r,c in zip(distant["rows"], distant["clicks"]) if r[0] not in home["hosts"]]
    (a, first_click), (b, second_click) = outside[:2]
    away, onward, back = changed(script(first_click + "\n" + second_click + "\nnear home\n"), "neighborhood")[1:]
    assert away["current"] == a and onward["current"] == b
    for sample in (away, onward, back):
        assert len(sample["points"]) == len(sample["hosts"]) == 4096
    assert back["points"][:2048] == home["points"][:2048]
    assert {"home", a} <= {p[0] for p in onward["points"]} and a in onward["hosts"]
    assert b in {p[0] for p in back["points"]} and b in back["hosts"]
    bad = script("find near 1 1 star.binary\nfind near 5 129\n" + query + "seed 5\nfind near more\n" + click + "\n", code=1)
    failures = all_of(bad, "refused")
    assert len(failures) == 4 and "star.binary" in failures[0] and "128" in failures[1]
    assert "changed" in failures[2] and "another neighborhood" in failures[3]


def typed_values():
    events = script("seed 16\nvalues p3 gas-scatter\nvalues p3 gas-absorb\nvalues p3\n")
    replies = {e["command"]:e for e in all_of(events, "entry") if e.get("done")}
    spectrum = value(events, "p3", "gas-scatter")["value"]
    assert len(spectrum) == 3 and max(spectrum) > 0
    assert json.loads(replies["values p3 gas-scatter"]["summary"].split(", ")[0]) == spectrum
    assert value(events, "p3", "gas-absorb")["none"] in replies["values p3 gas-absorb"]["summary"]
    table = {key:cell for key,cell,_ in replies["values p3"]["details"]["rows"]}
    assert json.loads(table["gas-scatter"]) == spectrum and table["gas-absorb"] == "unknown"


def statements():
    # Empty statements must never act like a blank Enter. A real blank
    # line still repeats the last command, not the entire paste.
    lines = script(";at p4.m1; ;up;;\n;;;\n")
    assert changed(lines, "at") == ["star", "p4.m1", "p4"]
    assert changed(script("at p4.m1; up\n\n"), "at") == ["star", "p4.m1", "p4", "star"]
    for label in ['"west;at p4"', "'west;at p4'", r"west\;at p4"]:
        lines = script(f"help {label};at p3;\n", code=1)
        assert changed(lines, "at") == ["star", "p3"]
        assert label in all_of(lines, "refused")[0]


def by_text():
    lines = script("at p4.m1\nup\nup\n")
    assert changed(lines, "at") == ["star", "p4.m1", "p4", "star"]
    assert len(changed(lines, "bodies")) == 1, "looking elsewhere has changed the bodies"

    # What is stated stays, what depends on it follows, and undo brings it back.
    before = script("")
    after = script("state p12.mass 2 jupiter\n")
    assert value(after, "p12", "mass")["origin"] == "stated" and 600 < value(after, "p12", "mass")["value"] < 700
    assert value(after, "p12", "radius") != value(before, "p12", "radius")
    assert changed(after, "stated")[-1] == {"p12.mass": "2 jupiter"} and "no longer follows" not in all_of(after, "said")[-1]
    assert "no longer follows from mass, iron" in all_of(script("state p12.radius 1\n"), "said")[-1]
    back = script("state p12.mass 2 jupiter\nundo\n")
    assert changed(back, "bodies")[-1] == changed(before, "bodies")[-1] and changed(back, "stated")[-1] == {}
    assert "p12.mass: 635.6 earth -> 1.089 earth" in all_of(back, "said")[-1] and "body" not in all_of(back, "said")[-1], "undo does not say what it brought back"
    assert "asked mass" in all_of(script("why p12.radius\n"), "said")[-1]

    # A belt is one of the bodies around its star, with its edges where others have one distance.
    said = "\n".join(all_of(script(f"load {BODIES}/system/kept-278.jsonl\nlist\ntree\ngrep belt\nat b2\nup\nfilter kind=belt\n"), "said"))
    assert "10 planets, 2 belts, 1 with air" in said and said.count("1.74 to 6.94 au") == 2 and '2 bodies for "belt"' in said and "2 of 30 bodies: b2, b1" in said, said

    # Bodies from many systems. Each row leads to one, and a kind is a name for conditions.
    lines = script("find 300 sea>.9 water=liquid\nfind 300 ocean\nfind 300 kinds\nfind 3 hot-giant\n")
    said = all_of(lines, "said")
    rows = lambda text: [row.split() for row in text.splitlines()[2:]]
    assert "of 300 systems" in said[0] and "seed" in said[0].splitlines()[1] and rows(said[0]), said[0]
    assert [r[:2] for r in rows(said[1])] == [r[:2] for r in rows(said[0])] and "of the kind ocean" in said[1], said[1]
    table = {r[0]: int(r[1].replace(",", "")) for r in rows(said[2])}
    assert len(table) == 13 and table["ocean"] == len(rows(said[1])) and table["ice"] > 500, table
    assert said[3].startswith("No body of the kind hot-giant in 3 systems"), said[3]
    seed, body = rows(said[1])[0][:2]
    lines = script(f"seed {seed} {body}\n")
    assert changed(lines, "at")[-1] == body and changed(lines, "seed")[-1] == seed and value(lines, body, "sea")["value"] >= .9 and "liquid" in value(lines, body, "water")["value"], lines
    refused = all_of(script("find hats>3\nfind 0 ocean\n", code=1), "refused")
    assert refused == ["There is no property hats.", "find looks through 1 to 20,000 systems."], refused

    # The generator says where the bodies stand, and nobody here makes it up.
    placed = changed(script("at star\n"), "bodies")[-1]
    assert all(len(b[name]["value"]) == 3 for b in placed if b["kind"] in ("planet", "moon") for name in ("to-nearest", "ahead", "place", "axis")), "the bodies come without their places"

    # Invented stars around an invented one, the same ones whatever somebody states. Nobody makes up those around the sun.
    events = script("seed 5\nstate star.mass 1.2\n")
    around = changed(events, "signs")
    fields = changed(events, "neighborhood")
    assert len(fields) == 2 and fields[0] != fields[1]
    nearby = fields[0]["points"][-1][0]  # Exercise a host from the expanded local volume.
    visit = script(f"near {nearby}\nnear home p4\n")
    home, away, returned = changed(visit, "neighborhood")
    assert away["current"] == nearby and returned == home
    assert "home" in {p[0] for p in away["points"]}
    assert changed(visit, "at")[-1] == "p4"
    star = changed(visit, "bodies")[1][0]
    assert abs(star["temperature"]["value"] - home["hosts"][nearby]["temperature"]) < .1
    for field in fields:
        points = field["points"]
        assert field["unit"] == "pc" and len(points) == min(field["count"], 4096)
        assert len({point[0] for point in points}) == len(points)
        assert {point[0] for point in points} == field["hosts"].keys()
        # Only the added tail is ordered by distance. Allow rounding of direction cosines.
        radii2 = [x*x + y*y + z*z for _, x, y, z in points[2048:]]
        assert all(a <= b * 1.00001 for a, b in zip(radii2, radii2[1:]))
    assert len(around) == 2 and around[0] != around[1], "the stars around change with something else than the system, or not with it"
    for signs in around:
        assert [s["kind"] for s in signs].count("galaxy") == 1 and 4 <= len(signs) <= 7 and len({s["name"] for s in signs}) == len(signs), signs
        assert all(s["origin"] == "made up" and s["distance"] > 0 and abs(sum(x * x for x in s["toward"]) - 1) < 1e-6 for s in signs)
    sun = subprocess.run([BUILD / "ray_line", BODIES / "system/sun.jsonl", "--json"], input="at star\n", capture_output=True, text=True, timeout=60)
    assert not any(changed([json.loads(line) for line in sun.stdout.splitlines()], "signs")), "the sun has invented neighbors"

    # A word that lacks something asks, takes the first letters, and ends with an empty line.
    lines = script("state\np12\nmas\n3\n")
    assert next(a["options"] for a in lines if a.get("asks") == "property")[:3] == ["class", "mass", "radius"]
    assert [a["asks"] for a in lines if "asks" in a] == ["body", "property", "value", ""], lines
    assert all_of(lines, "line") == ["state p12.mass 3"] and value(lines, "p12", "mass")["value"] == 3
    lines = script("state\n\nat p4\n")
    assert all_of(lines, "line") == ["at p4"]
    assert all_of(script("state\nat p4\n"), "line") == ["at p4"], "a whole command does not end one that asks"
    assert all_of(script("at p4\n\n"), "line") == ["at p4", "at p4"], "an empty line does not repeat"

    # A filter holds bodies back in the table, and changes nothing.
    lines = script("filter class=giant\nat p4\nat star\n")
    assert changed(lines, "passing")[-1] == ["p4"] and len(changed(lines, "bodies")) == 1
    rows = [row.split()[0] for row in all_of(lines, "said")[-1].splitlines()[4:]]
    assert rows == ["star", "p4"], rows
    some = {what: changed(script(f"filter {what}\n"), "passing")[-1] for what in ("class=rock", "class=ice", "mass>1", "mass>1 class=rock", "air", "kind=moon", "kind!=moon", "mass<=0")}
    masses = {b["id"]: b["mass"]["value"] for b in changed(lines, "bodies")[0]}
    assert some["mass>1"] == [i for i, m in masses.items() if m > 1] and some["mass<=0"] == []
    assert "p9" in some["class=rock"] and "p8" in some["class=ice"] and "p8" not in some["class=rock"]
    assert some["mass>1 class=rock"] == [i for i in some["mass>1"] if i in some["class=rock"]]
    assert "p12" in some["air"] and "p9" not in some["air"] and len(some["kind=moon"]) + len(some["kind!=moon"]) == len(masses)
    lines = script("state p12.mass 3\nfilter mass>2\npan 3.5\nundo\nfilter\n")
    assert changed(lines, "filter") == ["mass>2", ""] and changed(lines, "from") == [3.5], "undo has touched the view"
    assert "p12" in changed(lines, "passing")[0] and "p12" not in changed(lines, "passing")[1], "the filter does not follow a change"
    assert changed(script("pan 3\npan +2\npan -1\nat p4\n"), "from") == [3, 5, 4, 0]
    assert all_of(script("pan 3\npan 4\npan 5\n"), "line")[-1] == "pan 5"

    # What is wrong is refused with a reason, and changes nothing.
    for wrong, reason in {"at p99": "no body p99", "state p12.nothing 3": "has no nothing", "state p99.mass 3": "no body p99", "state p12.mass much": "wants a number and a unit, such as 1.1 earth", "seed x": "whole number",
                          "nonsense": "no word nonsense", "turn 90": "Ray is not here", "load no-such-file": "No such file", "go star coast": "", "picture p4": "Nothing here can draw a body", "undo": "nothing to take back",
                          "ray nonsense": "Ray has no word", "ray turn 90": "Ray is not here", "snapshot p99": "no body p99", "snapshot > a.txt": ".png",
                          "filter nothing=3": "No body has nothing", "filter mass>much": "needs a number", "filter =3": "no condition", "pan far": "no number"}.items():
        lines = script(wrong + "\n", code=1)
        assert reason in all_of(lines, "refused")[-1] and all_of(lines, "refused")[-1], (wrong, lines)
        assert len(changed(lines, "bodies")) == 1, wrong

    with tempfile.TemporaryDirectory() as folder:
        # The history is a script that leads to the same place.
        first = script("state\np12\nmass\n2\nat p4\nsort orbit\nseed 7\nundo\nstate p4.m1.mass .01\n")
        again = script("\n".join(all_of(first, "line")) + "\n")
        for key in ("bodies", "at", "seed", "stated", "sort"):
            assert changed(first, key)[-1:] == changed(again, key)[-1:], key
        # A snapshot stays as it was, and looks at another body without going there.
        lines = script(f"snapshot p12 > {folder}/before.png\nstate p12.mass 30\nsnapshot p12 > {folder}/after.png\n")
        assert all_of(lines, "of") == ["p12", "p12"] and changed(lines, "at") == ["star"], lines[-1]
        before, after = Path(folder, "before.png").read_bytes(), Path(folder, "after.png").read_bytes()
        assert before[:4] == after[:4] == b"\x89PNG" and before != after
        assert "7,783" not in all_of(lines, "text")[0] and all_of(lines, "text")[0] != all_of(lines, "text")[1]
        assert "exists" in all_of(script(f"snapshot > {folder}/before.png\n", code=1), "refused")[-1]
        assert Path(folder, "before.png").read_bytes() == before, "a snapshot has written over a file"

        kept = Path(folder, "kept.jsonl")
        first = script(f"state p12.mass 2\nkeep {kept}\nload {kept}\n")
        assert value(first, "p12", "mass")["value"] == 2 and changed(first, "stated")[-1] == {}
        size = kept.stat().st_size
        assert "exists" in all_of(script(f"keep {kept}\n", code=1), "refused")[-1] and kept.stat().st_size == size, "keep has written over a file"


def without_the_others():
    """What the program says when one of those that it asks is not there, or an older one."""
    lines = script("turn 90\nhelp ray\nray turn 90\nat p4\n", "--ray", "/nowhere/ray", code=1)
    assert all("/nowhere/ray" in why and "--ray names" in why for why in all_of(lines, "refused")[:1] + [a for a in all_of(lines, "said") if "Ray" in a]), lines
    assert "Ray is not here" in all_of(lines, "refused")[1] and changed(lines, "at")[-1] == "p4", all_of(lines, "refused")
    assert "An older Ray" in all_of(script("turn 90\n", "--ray", "/bin/true", code=1), "refused")[0]
    lines = script("go p12 coast\nstate p12.mass 2\n", "--looks", "/nowhere/looks", code=1)
    assert "looks does not answer: /nowhere/looks" in all_of(lines, "refused")[0] and changed(lines, "stated")[-1] == {"p12.mass": "2"}
    assert "/nowhere" in all_of(script("go p12 coast\n", "--scenes", "/nowhere", code=1), "refused")[0]


def scenes_by_name(folder):
    """Ray knows its scenes, and the line hears whether there is one."""
    with Whole(folder) as whole:
        one = Visitor(folder / "s", "one")
        said = lambda: [a["said"] for a in one.heard() if "said" in a]
        shown = lambda: [a["to"] for a in one.heard() if a.get("changed") == "shown"]
        whole.type("scene no-such-scene")
        until(lambda: any("code 2. It said: There is no scene file" in a for a in said()), f"nobody says why Ray has ended: {said()}")
        whole.type("turn 90")
        until(lambda: any("Ray is not here" in a.get("refused", "") for a in one.heard()), "a wrong name is tried again")
        whole.type("go p12 coast")
        until(lambda: "Ray shows p12." in said(), "Ray does not start after a wrong name")
        (folder / "refuses").touch()
        whole.type("scene pendant")
        until(lambda: any("pendant did not open" in a.get("refused", "") for a in one.heard()), "nobody hears that there is no such scene")
        until(lambda: shown() == ["p12", "", "p12"], f"Ray still shows p12: {shown()}")
        (folder / "refuses").unlink()
        whole.type("scene pendant")
        whole.type("scene no-such-scene")
        until(lambda: any(a.get("to", {}).get("of") == "no-such-scene" and a["to"].get("done") == "refused"
                          for a in one.heard() if a.get("changed") == "loading"), "no reply for the second scene")
        whole.type("turn 1")
        until(lambda: any(a.get("line") == "turn 1" for a in one.heard()), "no command after the two probes")
        assert shown()[-1] == "", "Ray stayed in pendant, not on p12"
        one.send("\tscene cont")
        until(lambda: any(a.get("completed") == "scene continents" for a in one.heard()), "Tab does not know the scenes")


def names_from_here():
    """Short names go from the body that one looks at, and the history has the whole ones."""
    lines = script("at p4\nat m1\nwhy mass\nwhy ../mass\nat ..\nwhy m1.mass\nstate m1 mass 2\nat p12\nwhy water\nstate mass 2 earth\nat p4/m1\nat ../m2\nat .\nat /p12\nwhy ..\nmass\n")
    whole = ["at p4", "at p4.m1", "why p4.m1.mass", "why p4.mass", "at p4", "why p4.m1.mass", "state p4.m1.mass 2", "at p12", "why p12.water", "state p12.mass 2 earth", "at p4.m1", "at p4.m2", "at p4.m2", "at p12", "why star.mass"]
    assert all_of(lines, "line") == whole, all_of(lines, "line")
    typed = [e.get("typed") for e in ended(lines)]
    assert typed[:4] == [None, "at m1", "why mass", "why ../mass"] and typed[-1] is None, typed
    # The same script says the same again, from wherever one begins.
    assert changed(script("at p8\n" + "\n".join(whole) + "\n"), "bodies")[-1] == changed(lines, "bodies")[-1]
    # A whole name comes before a short one.
    assert all_of(script("at p12\nwhy p4.mass\nat p4.m1\nat p4\n"), "line")[1:] == ["why p4.mass", "at p4.m1", "at p4"]
    for wrong, reason in {"at m1": "no body m1", "at p12\nwhy watr": "no body watr, and p12 has no value", "at ..": "star circles nothing", "at p4\ngo coast": "p4 is none", "at p4\nat m9": "no body m9"}.items():
        assert reason in all_of(script(wrong + "\n", code=1), "refused")[-1], wrong
    with tempfile.TemporaryDirectory() as folder:
        twice = Path(folder, "twice.jsonl")
        twice.write_text((BODIES / "system/sun.jsonl").read_text() + '{"id":"earth.mass","parent":"earth","mass":0.001,"orbit":"200000 km"}\n')
        run = subprocess.run(line("--json", system=twice), input="at earth\nstate mass 3\n", capture_output=True, text=True, timeout=60)
        lines = [json.loads(line) for line in run.stdout.splitlines()]
        assert "earth.mass" in (why := all_of(lines, "refused")[-1]) and " or " in why and len(changed(lines, "bodies")) == 1, why


def names_from_unix():
    """Each does what a word of ours does, and none hides a word of Ray's."""
    lines = script("ls\nls -la\ncd p4\npwd\nls\ncd m1\ncat\ncd ..\ncd\ncd p4/m2\ncd /\ncat p12\nls p4/\nman cd\nman\n")
    whole = ["list", "list", "at p4", "where", "list", "at p4.m1", "values", "at p4", "at star", "at p4.m2", "at star", "values p12", "list p4", "help cd", "help"]
    assert all_of(lines, "line") == whole, all_of(lines, "line")
    same = script("\n".join(whole) + "\n")
    assert all_of(lines, "said") == all_of(same, "said"), "a name from Unix does something else than its word"
    assert [e.get("typed", e["command"]) for e in ended(lines)][:4] == ["ls", "ls -la", "cd p4", "pwd"]
    where = next(e["summary"] for e in ended(lines) if e["command"] == "where")
    assert where == "/p4   p4, giant planet, kept-190.jsonl", where
    values = next(e for e in ended(lines) if e["command"] == "values p12")["details"]
    assert ["mass", "1.089 earth", "drawn"] in values["rows"] and values["clicks"][0].startswith("why p12."), values["rows"][:3]
    words = next(e for e in ended(script("list commands\n")))["details"]["rows"]
    also = {name.split()[0] for _, _, says in words if "Also: " in says for name in says.split("Also: ")[1].rstrip(".").split(", ")}
    assert also == {"ls", "cd", "pwd", "cat", "man", "history", "exit"} and not also & {row[0] for row in words}, "a name hides a word"
    assert not {"clear", "find"} & also, "Ray has these, and one of them takes away all bodies"
    assert all(word in all_of(lines, "said")[-1] for word in ("Also: ls", "Also: cat"))
    # The end, from wherever somebody asks for it, and the history before it.
    lines = script("ls\nat p4\nhistory\nexit\n")
    assert all_of(lines, "line")[-1] == "quit" and ended(lines)[2]["details"]["rows"] == [["list"], ["at p4"]], ended(lines)[2]


def from_here_down():
    """A tree of what circles what, and a search that hides nothing."""
    def rows(text):
        return [row for row in ended(script(text))[-1]["details"]["rows"]]

    tree = [row[0] for row in rows("tree\n")]
    assert tree[0] == "star" and tree[1:5] == ["   p9", "   p13", "      1 small moon", "   p5"] and tree[-5:] == ["   p4", "      m1", "      m2", "      1 small moon", "   p8"], tree
    every = [row[0].strip() for row in rows("tree -a\n")]
    assert len(every) == 16 and every[-5:] == ["p4", "m1", "m3", "m2", "p8"]
    last = lambda text: ended(script(text))[-1]
    assert last("tree\n")["summary"] == "16 bodies, 3 of them small and only counted"
    assert last("tree\n")["details"]["clicks"][3] == "tree -a p13", "a click on small ones does not spell them out"
    assert [r[0] for r in rows("at p4\ntree\n")] == ["p4", "   m1", "   m2", "   1 small moon"] and last("at p4\ntree -a m1\n")["command"] == "tree -a p4.m1"
    assert "p8" in [r[0].strip() for r in rows("filter class=ice\ntree\n")] and "p12" not in [r[0].strip() for r in rows("filter class=ice\ntree\n")]
    assert "takes -a" in all_of(script("tree -b\n", code=1), "refused")[0]
    load = f"load {OTHER}\n"
    big = [r[0].strip() for r in rows(load + "tree\n")]
    assert "r1" in big and "3 small moons, 1 thin ring" in big and "5 small moons" in big, big

    found = lambda text, before="": {r[0]: r[2] for r in rows(f"{before}grep {text}\n")}
    assert found("LIQUID") == dict.fromkeys(("p12", "p6", "p3"), "water: may be liquid") and "p8" in found("water")
    assert set(found("ice")) == {"p4.m1", "p4.m3", "p4.m2", "p8"} and found("can stay")["p12"] == "air: can stay"
    assert found("p1")["p13.m1"] == "name" and all(where == "kind" for where in found("moon").values()) and "p12" in found("sea")
    assert found("ring", load) == {"p16": "ring: p16.r1", "p16.r1": "kind", "p1": "ring: p1.r1", "p1.r1": "kind"}
    assert found("liquid", "filter class=ice\n"), "the search holds back what the filter does"
    assert last("grep ice\n")["details"]["clicks"][0] == "at p4.m1" and not any(changed(script("grep ice\n"), "passing"))
    assert last("grep nothing\n")["summary"].startswith("Nothing here has") and [a["asks"] for a in script("grep\nice\n") if "asks" in a][:1] == [""]


class Visitor:
    def __init__(self, path, name):
        self.link = socket.socket(socket.AF_UNIX)
        self.link.connect(str(path))
        self.link.setblocking(False)
        self.data = b""
        self.send(f"hello {name}")

    def send(self, text):
        self.link.sendall((text + "\n").encode())

    def heard(self):
        try:
            while more := self.link.recv(1 << 20):
                self.data += more
        except BlockingIOError:
            pass
        return [json.loads(line) for line in self.data.split(b"\n")[:-1]]


class Whole:
    """The program with a script in the place of each window."""

    def __init__(self, folder, *options, system=None):
        self.folder = folder
        self.log = open(folder / "log", "w+")
        self.run = subprocess.Popen(line("--socket", folder / "s", "--shown", "p12", "--ray", stand_in(folder, "ray"), "--window", stand_in(folder, "window"), *options, system=system),
                                    stdin=subprocess.PIPE, stdout=self.log, stderr=subprocess.STDOUT, text=True)
        until((folder / "s").exists, "no socket")

    def __enter__(self):
        return self

    def __exit__(self, *_):  # nothing stays behind when a check fails
        self.run.kill()
        self.run.wait()
        for pid in filter(alive, self.pids("ray") + self.pids("window")):
            os.kill(pid, signal.SIGKILL)
        self.log.close()

    def read(self, name):
        path = self.folder / name
        return path.read_text() if path.exists() else ""

    def pids(self, name):
        return [int(p) for p in self.read(f"{name}.pids").split()]

    def type(self, text):
        self.run.stdin.write(text + "\n")
        self.run.stdin.flush()


def alive(pid):
    try:
        return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0] != "Z"
    except (FileNotFoundError, ProcessLookupError):
        return False


def replaced_source(folder):
    source = folder / "current.jsonl"
    source.write_bytes(KEPT.read_bytes())
    with Whole(folder):
        client = Visitor(folder / "s", "picker")
        client.send("load " + str(source))
        client.send("@selection p4 32 S 150 W")
        until(lambda: any(e.get("spot") == "32 S 150 W" for e in client.heard()), "missing point")
        source.write_bytes(OTHER.read_bytes())
        client.send("load " + str(source))
        client.send("cat $selection.mass")
        until(lambda: any("Select a body" in e.get("refused","") for e in client.heard()), "file replacement retained the old pick")
        late = Visitor(folder / "s","late")
        now = until(late.heard,"no snapshot")[0]["now"]
        assert not now["selection"] and not now["spot"]


def observing(folder):
    clock = {"clock": {"seconds": 0, "paused": True}}
    with Whole(folder, "--watch-socket", folder / "watch", "--neighborhood", BODIES / "build/bin/neighborhood") as whole:
        until((folder / "watch").exists, "no observation socket")
        with socket.socket(socket.AF_UNIX) as watch:
            watch.settimeout(5)
            watch.connect(str(folder / "watch"))
            with watch.makefile("rb") as events:
                now = json.loads(events.readline())["now"]
                assert now["at"] == "star" and now["session"] == clock
                watch.sendall(b"frame\n")
                assert "no view" in json.loads(events.readline())["frameError"]
                whole.type("at p12")
                while json.loads(events.readline()).get("to") != "p12":
                    pass
                watch.sendall(b"quit\n")
                try:
                    events.read()  # the server closes rather than executing input
                except ConnectionResetError:
                    pass
        late = Visitor(folder / "s", "late")
        assert until(late.heard, "session ended")[0]["now"]["at"] == "p12"
        late.send("set follow off")
        late.send("go p12 coast")
        until(lambda: any(v.get("done") == "shows" for v in changed(late.heard(), "loading")), "no coast")
        scene = whole.read("ray.args").splitlines()[-1]
        viewer = Visitor(folder / "s", "ray-viewer")
        live = dict(sample="live", frame="world", scene=scene, navigation="walk", position=[1,2,3],
                    forward=[1,0,0], up=[0,0,1], focalLengthMm=42, latitudeDeg=1, longitudeDeg=2)
        def send(pose):
            viewer.send("@observer " + json.dumps(pose))

        def sessions():
            return changed(late.heard(), "session")

        send(dict(live, sample="rendered"))
        send(dict(live, scene="old.scene"))
        send(dict(live, position=[1]))
        send(dict(live, timeSeconds=99, paused=False, lastRecordedFrame=99))
        expected = dict(clock, system=KEPT.name, host="home", body="p12", pose=live)
        assert until(sessions, "no live pose") == [expected]
        # Follow and checkpoint saving are disabled. Read-only clients
        # still see the actual camera while browsing another system.
        late.send("near s16-1")
        until(lambda: any(n.get("current") == "s16-1" for n in changed(late.heard(), "neighborhood")), "no neighbor")
        moved = dict(live, position=[7,8,9])
        send(moved)
        send(moved)
        until(lambda: len(sessions()) == 2, "lost moving camera")
        with socket.socket(socket.AF_UNIX) as watch:
            watch.settimeout(5)
            watch.connect(str(folder / "watch"))
            with watch.makefile("rb") as events:
                now = json.loads(events.readline())["now"]
                assert now["session"] == dict(expected, pose=moved)
                assert now["at"] == "star" and not now["observer"] and not now.get("checkpoint")
        late.send("scene pendant")
        until(lambda: sum(v.get("done") == "shows" for v in changed(late.heard(), "loading")) == 2, "no room")
        assert sessions()[-1] == clock
        send(live)  # a delayed packet from the previous scene
        room = dict(sample="live", frame="scene", scene=str(scenes() / "physics/pendant.scene"),
                    position=[4,5,6], forward=[0,1,0], up=[0,0,1], focalLengthMm=35)
        send(room)
        until(lambda: sessions()[-1] == dict(clock, pose=room), "geometry gained a body or lost its pose")
        viewer.link.close()
        until(lambda: sessions()[-1] == clock, "disconnected viewer left a stale pose")
        assert len(sessions()) == 5 and not changed(late.heard(), "observer")


def by_socket(folder):
    with Whole(folder) as whole:
        one, two = Visitor(folder / "s", "one"), Visitor(folder / "s", "two")
        now = until(lambda: one.heard(), "nothing to begin with")[0]["now"]
        assert now["at"] == "star" and len(now["bodies"]) > 10
        one.send("state")
        until(lambda: any(a.get("asks") == "body" for a in two.heard()), "the question does not reach the others")
        two.send("p12")  # a click answers
        until(lambda: any(a.get("asks") == "property" for a in one.heard()), "the answer of another does not count")
        one.send("mass 2")
        until(lambda: {"line": "state p12.mass 2", "from": "one"} in one.heard() and {"line": "state p12.mass 2", "from": "one"} in two.heard(), "the two do not hear the same")
        whole.type("at p4")
        until(lambda: {"changed": "at", "to": "p4"} in one.heard() and {"line": "at p4", "from": "terminal"} in two.heard(), "typing does not reach the visitors")
        two.send("\tat p4.m")
        done = until(lambda: next((a for a in two.heard() if "completed" in a), None), "Tab has no answer over the socket")
        assert done == {"completed": "at p4.m", "of": "at p4.m", "offers": ["p4.m1", "p4.m3", "p4.m2"]} and not any("completed" in a for a in one.heard()), done
        late = Visitor(folder / "s", "late")
        now = until(lambda: late.heard(), "nothing for somebody who comes late")[0]["now"]
        assert now["at"] == "p4" and now["stated"] == {"p12.mass": "2"} and now["history"] == ["state p12.mass 2", "at p4"], now["history"]
        # A hotkey is resolved against the selection at execution time, in
        # either window. A clicked location stays attached to that body.
        one.send("bind F8 cat $selection.latitude")
        until(lambda: any(a.get("changed") == "bindings" and a["to"].get("F8") == "cat $selection.latitude"
                          for a in two.heard()), "binding did not reach the second window")
        two.send("@selection p12 7.5 S 179.9 E")
        two.send("@key F8")
        until(lambda: any(a.get("said") == "-7.5" for a in one.heard()), "bound command lost the selected latitude")
        two.send("cat $selection.gas-scatter")
        until(lambda: any(a.get("said","").startswith("[") and a["said"].endswith(", follows")
                          for a in one.heard()), "vector read lost its components")
        two.send("ray goto $selection")
        until(lambda: any(a.get("line") == "go p12 7.5 S 179.9 E" for a in one.heard()), "travel lost the point")
        two.send("unbind F8")
        until(lambda: any(a.get("changed") == "bindings" and "F8" not in a["to"] for a in one.heard()), "unbind")
        two.send("@selection")
        two.send("cat $selection")
        until(lambda: any("Select a body" in a.get("refused","") for a in one.heard()), "stale selection")
        one.link.close()
        two.send("up")
        until(lambda: {"changed": "at", "to": "star"} in late.heard(), "one who leaves takes the others along")


def completes(folder):
    """Tab knows what each word takes."""
    with Whole(folder) as whole:
        one = Visitor(folder / "s", "one")
        worlds = until(lambda: one.heard(), "silence")[0]["now"]["worlds"]

        def tab(text):
            before = sum("completed" in a for a in one.heard())
            one.send("\t" + text)
            answer = until(lambda: [a for a in one.heard() if "completed" in a][before:], f"no answer to {text}")[0]
            assert answer["of"] == text, answer
            return answer["completed"], answer["offers"]

        assert tab("set ") == ("set ", ["mode", "size", "lines", "follow", "sync", "night", "atlas", "atlas-with-others", "exposure", "mapping", "optics", "wet-lens", "windscreen", "pointer-ease", "clock-blend", "land-memory", "land-wait", "cover-wavelets"]) and tab("set ex") == ("set exposure ", [])
        assert tab("cache set ") == ("cache set ", ["limit", "reserve", "target", "ram", "vram"])
        assert tab("get ")[1] == tab("unset ")[1] == tab("set ")[1]
        assert tab("at p3;set ex") == ("at p3;set exposure ", [])
        assert tab("help 'a;b'; set ex") == ("help 'a;b'; set exposure ", [])
        assert tab("set optics ")[1] == ["clear", "eye", "lens"]
        assert tab("set exposure c") == ("set exposure camera", []) and "vegetation" in tab("set mapping ")[1]
        assert tab("graph wa") == ("graph walk", [])
        assert "here" in tab("graph walk ")[1]
        assert "orbit" in tab("graph walk p12 ")[1]
        # Kept systems have short names, and any other file goes folder by folder.
        assert tab("load ") == ("load ", ["1797", "190", "278", "kinds", "sun"]) and tab("load 17") == ("load 1797", [])
        assert tab(f"load {BODIES}/sys") == (f"load {BODIES}/system/", [])
        assert tab(f"load {BODIES}/system/kept-1") == (f"load {BODIES}/system/kept-1", [f"{BODIES}/system/kept-{n}.jsonl" for n in (1797, 190)])
        # Only where one can go.
        there = tab("go ")[1]
        assert "p12" in there and not {"star", "p4"} & set(there) and set(there) == set(worlds), there
        assert tab("go p12 c") == ("go p12 coast", []) and tab("go sta") == ("go sta", [])
        assert tab("site p4 col") == ("site p4 column", [])
        assert tab("site p4 column z") == ("site p4 column zones", [])
        assert tab("site p12 1 2 ") == ("site p12 1 2 within ", [])
        assert tab("site p12 1 2 within 100 ")[1] == ["filter ", "landscape"]
        assert tab("site p12 1 N 2 W within 100 filter 4 l") == ("site p12 1 N 2 W within 100 filter 4 landscape", [])
        assert tab("site p12 1 2 within 0 ") == ("site p12 1 2 within 0 ", [])
        assert {"p4", "p12"} < set(tab("at p")[1]) and tab("at p12") == ("at p12", []) and tab("state p12.mas") == ("state p12.mass ", [])
        assert {"class", "mass", "water"} < set(tab("filter ")[1]) and tab("filter mass>1 wate")[0] == "filter mass>1 water"
        assert set(tab("filter class=")[1]) == {"class=G", "class=rock", "class=giant", "class=ice"} and tab("filter class!=r") == ("filter class!=rock", [])
        assert {"set", "state", "scene"} < set(tab("help s")[1]) and tab("help fil") == ("help filter", [])
        assert tab("loa") == ("load ", []) and tab("und") == ("undo", []) and tab("scen") == ("scene ", [])
        assert tab("scene pend") == ("scene pendant", ["pendant", "pendant-tour"]) and tab("ray scene pend")[0] == "ray scene pendant"
        # What a value offers, the filter understands, also for values of several words.
        for word, passing in (("air=stay", "p12"), ("class=ice", "p4.m1")):
            one.send("filter " + word)
            until(lambda: any(a.get("changed") == "passing" and passing in (a["to"] or []) for a in one.heard()), f"{word} finds nothing")
        # From a planet its moons and its values have short names, which come first.
        one.send("at p4")
        until(lambda: {"changed": "at", "to": "p4"} in one.heard(), "nobody goes to p4")
        assert tab("at ")[1][:4] == ["m1", "m3", "m2", "star"] and tab("at m1") == ("at m1", []) and tab("why m1.wat")[1] == ["m1.water", "m1.water-by-light"]
        assert "class" in tab("why ")[1] and tab("state rad") == ("state radius ", []) and tab("at ../p1")[1] == ["../p13", "../p1", "../p12"]
        assert "m1" in tab("go ")[1] and tab("go m1 su") == ("go m1 surface", [])
        one.send("at p12")
        until(lambda: {"changed": "at", "to": "p12"} in one.heard(), "nobody goes to p12")
        assert tab("go ")[1][:3] == ["coast", "orbit", "home"] and tab("go co") == ("go coast", [])
        one.send("at star")
        until(lambda: changed(one.heard(), "at")[-1:] == ["star"], "completion still at p12")
        assert tab("find nea")[0].strip() == "find near"
        assert tab("ls sys") == ("ls systems", []) and tab("cd p1")[1] == tab("at p1")[1] != []
        assert tab("cat p12") == ("cat p12", []) and tab("man filt") == ("man filter", []) and tab("hist") == ("history", []) and tab("cd") == ("cd ", [])
        # An answer goes on with the word that waits.
        one.send("go")
        until(lambda: any(a.get("asks") == "body" and set(a["options"]) == set(worlds) for a in one.heard()), "go asks for bodies where one cannot go")
        assert tab("p12 co") == ("p12 coast", []) and tab("undo") == ("undo", [])
        one.send("load"), one.send("1797")
        until(lambda: any(a.get("changed") == "seed" and a["to"].endswith("kept-1797.jsonl") for a in one.heard()), "a short name does not load")


def lists(folder):
    """What a list prints is what Tab offers, and what one can do with it."""
    # A delayed settings write must not change another session's starting values.
    with Whole(folder, "--settings", folder / "settings") as whole:
        one = Visitor(folder / "s", "one")
        until(lambda: one.heard(), "silence")

        def tab(text):
            before = sum("completed" in a for a in one.heard())
            one.send("\t" + text)
            return until(lambda: [a for a in one.heard() if "completed" in a][before:], f"no answer to {text}")[0]["offers"]

        def answer(text):
            before = len(ended(one.heard()))
            one.send(text)
            return until(lambda: ended(one.heard())[before:], f"no answer to {text}")[0]

        def names(text):
            return [row[0] for row in answer(text)["details"]["rows"]]

        assert tab("list ") == ["systems", "settings", "mappings", "scenes", "commands", "places", "changes", "history"], "the lists that fit do not come first"
        around = answer("list")
        assert around["summary"] == "10 planets, 4 with air" and around["open"] and around["details"]["columns"][0] == "body", around
        rows = {row[0]: row for row in around["details"]["rows"]}
        assert rows["p12"] == ["p12", "rock planet", "0.993 au", "can stay", "", "coast, orbit, home"] and rows["p4"][-2:] == ["3", ""], rows
        assert around["details"]["clicks"] == [f"at {name}" for name in rows]
        assert answer("filter class=giant") and names("list") == ["p4"] and "9 held back by the filter class=giant" in answer("list")["summary"]
        answer("filter"), answer("at p4")
        assert names("list") == ["m1", "m3", "m2"] == tab("at m") and names("list p4") == ["m1", "m3", "m2"] and names("list ..") == list(rows)
        assert "Ray cannot show p4" in answer("list places")["summary"] and answer("list m1")["summary"] == "Nothing circles p4.m1."
        answer("at p12"), answer("state mass 2 earth")
        assert tab("list ")[0] == "places" and tab("list ")[4] == "changes" and tab("list se") == [] and tab("list p")[:2] == ["places", "p9"]
        for what, asks in {"places": "go p12 ", "systems": "load ", "settings": "set ", "mappings": "set mapping ", "scenes": "scene ", "commands": "help "}.items():
            assert names("list " + what) == tab(asks) != [], f"list {what} and Tab differ"
        # A setting says what holds, also if nobody has chosen it.
        assert [row[1] for row in answer("list settings")["details"]["rows"]] == ["desktop (default)", "as the screen needs it (default)", "summary (default)", "off (default)", "off (default)", "on (default)", "open (default)", "closed (default)", "eye (default)", "eye (default)", "clear (default)", "off (default)", "off (default)", "local (default)", "148 (default)", "automatic (default)", "600 (default)", "on (default)"]
        answer("set mode dark")
        assert answer("list settings")["details"]["rows"][0][1] == "dark" and answer("set mode none")["summary"] == "Mode: desktop"
        answer("set size 2")
        assert answer("set size none")["summary"] == "Size: as the screen needs it"
        one.send("set exposure")
        until(lambda: any(a.get("prompt") == "set exposure, now eye. To what?" for a in one.heard()), "the question does not say what holds")
        one.send("")
        assert answer("list changes")["details"]["rows"] == [["p12.mass", "2 earth"]] and "no list of nothing" in answer("list nothing")["refused"]
        # Each row does what it says.
        for what in ("changes", "places", "mappings", "commands", "history", "scenes", "systems"):
            click = answer("list " + what)["details"]["clicks"][-1]
            assert "refused" not in answer(click), click


def ended(lines):
    """The entries for people, once their commands are done, each as it was last."""
    return list({e["id"]: e for e in all_of(lines, "entry") if e["done"]}.values())


def entries(folder):
    # Beside the whole answer, which a script needs, stand a summary and the values as data.
    lines = script("state star.mass 0.6 sun\nundo\nstate p12.mass\n2\nat p4\nnonsense\nhelp\nstate p5.mass 3000\n", "--shown", "p12", code=1)
    less, back, own, look, wrong, words, push = ended(lines)
    assert less["summary"] == "star G to K, p12 light 0.99 to 0.13, water frozen" and less["by"] == "" and less["command"] == "state star.mass 0.6 sun", less["summary"]
    assert "star.class: G -> K" in "\n".join(all_of(lines, "said")), "a script does not get the whole answer any more"
    table = less["details"]
    rows = table["rows"]
    assert table["columns"] == ["body", "value", "before", "after"] and ["star", "class", "G", "K"] in rows[:table["first"]] and ["p12", "water", "may be liquid", "frozen"] in rows[:table["first"]]
    assert {r[0] for r in rows[:table["first"]]} == {"star", "p12"} and len({tuple(r[:2]) for r in rows}) == len(rows) > 100
    assert ["star", "radius", "690,948 km", "461,804 km"] in rows
    # What the summary leaves out: all but the class, the light, the water, and the mass that was stated.
    assert less["more"] == len(rows) - 4 and table["bodies"] == len({r[0] for r in rows[table["first"]:]})
    first, second = changed(lines, "bodies")[:2]
    here = lambda bodies, id, name: next(b for b in bodies if b["id"] == id)[name]["value"]
    assert all(here(first, id, name) != here(second, id, name) for id, name, *_ in rows), "a value is told that did not change"
    assert back["summary"] == "star K to G, p12 light 0.13 to 0.99, water may be liquid", back["summary"]
    assert own["command"] == "state p12.mass 2" and "refused" not in own, own
    assert look["summary"] == "looks at p4, with 3 around it" and "view" not in look and "\nbody" in look["details"]["text"]
    assert "no word nonsense" in wrong["refused"] and "summary" not in wrong
    assert words["open"] and "state BODY.PROPERTY VALUE" in words["details"]["text"]
    assert "p5" in push["summary"], push["summary"]
    assert ended(script("state p12.mass 2\nundo\n"))[1]["summary"] == "p12 mass 2 earth to 1.089 earth"
    lines = script("state star.mass 0.6 sun\nshow 1\nshow\nshow 99\n", code=1)
    assert "may be liquid" in ended(lines)[1]["details"]["text"]
    assert all_of(lines, "said")[-1].count("\n") > 100 and "no answer 99" in all_of(lines, "refused")[-1]

    # A delayed settings write must not change another session's starting values.
    with Whole(folder, "--settings", folder / "settings") as whole:
        pane, other = Visitor(folder / "s", "navigator"), Visitor(folder / "s", "other")
        until(lambda: pane.heard(), "nothing to begin with")
        # What a hand drags is one entry that changes, from what was there before the hand came.
        for k in range(1, 6):
            pane.send(f"@light set exposure camera -{k}")
        until(lambda: any(e["command"] == "set exposure camera -5" for e in ended(other.heard())), "a pane's setting does not arrive")
        drag, = ended(other.heard())
        assert drag["by"] == "light" and drag["summary"] == "exposure camera, -5 stops" and drag["details"]["rows"] == [["exposure", "eye", "camera -5"]], drag
        assert drag["details"]["commands"] == ["set exposure camera -5"]
        assert {"line": "set exposure camera -5", "from": "navigator"} in other.heard(), "the mark of the pane stays in the command"
        # A moved view does not come between two settings. Another pane, or somebody who types, does.
        pane.send("@system pan 3"), pane.send("@system pan 4"), pane.send("@light set mapping vegetation")
        until(lambda: len(ended(other.heard())) == 2 and "mapping" in ended(other.heard())[0]["summary"], "two settings of one pane are not one entry")
        drag, view = ended(other.heard())
        assert drag["summary"] == "exposure camera, -5 stops, mapping vegetation" and view["view"] and view["summary"].startswith("strip moved to p") and view["command"] == "pan 4", (drag, view)
        whole.type("set exposure eye")
        until(lambda: len(ended(other.heard())) == 3, "typing does not begin another entry")
        pane.send("@light set exposure fixed")
        until(lambda: len(ended(other.heard())) == 4, "a pane goes on with an entry although somebody typed meanwhile")
        assert ended(other.heard())[3]["details"]["rows"] == [["exposure", "eye", "fixed"]]
        # An empty line repeats what somebody typed, and not what a pane did.
        whole.type("")
        until(lambda: len(ended(other.heard())) == 5 and ended(other.heard())[4]["command"] == "set exposure eye", "an empty line repeats what a pane did")
        # What Ray says to a command stands in its entry, once, and a script hears it as well.
        whole.type("go p12 coast"), whole.type("go p12 orbit")
        until(lambda: len(ended(other.heard())) == 7, "going somewhere is no entry")
        first, second = ended(other.heard())[5:]
        assert first["notes"].count("Ray starts.") == 1 and second["notes"].count("Ray does this once it has loaded.") == 1, (first, second)
        assert {"said": "Ray does this once it has loaded.", "from": "ray"} in other.heard()
        late = Visitor(folder / "s", "late")
        now = until(lambda: late.heard(), "nothing for somebody who comes late")[0]["now"]
        assert [e["id"] for e in now["entries"]] == [1, 2, 3, 4, 5, 6, 7] and now["entries"] == ended(other.heard()), "who comes late sees other entries"


def startup(folder):
    """A stalled provider must not stall the terminal or the Navigator."""
    def gate(name, option):
        path = folder / name
        path.write_text(f"""#!/usr/bin/env python3
import os, sys, time
from pathlib import Path
if {option!r} in sys.argv:
    while not Path(__file__).with_suffix('.ready').exists(): time.sleep(.02)
    if {name!r} == 'looks':
        import subprocess
        rows = sys.stdin.buffer.read()
        Path(__file__).with_suffix('.head').write_bytes(rows.splitlines()[0])
        sys.exit(subprocess.run([{str(BODIES / 'build/bin' / name)!r}, *sys.argv[1:]], input=rows).returncode)
os.execv({str(BODIES / 'build/bin' / name)!r}, sys.argv)
""")
        path.chmod(0o700)
        return path

    with Whole(folder, "--navigator", "--start-orbit", "--generator", gate("system", "--rules"),
               "--looks", gate("looks", "--place")) as whole:
        until(lambda: whole.pids("window"), "no Navigator while generating")
        click = Visitor(folder / "s", "navigator")
        now = until(click.heard, "no startup state")[0]["now"]
        assert now["startup"] == dict(phase="system", system=KEPT.name, target="p12")
        whole.type("at p8")
        whole.type("help")
        until(lambda: any(e.get("from") == "terminal" and "said" in e for e in click.heard()), "help stalled")
        (folder / "system.ready").touch()
        until(lambda: any(e.get("changed") == "startup" and e["to"]["phase"] == "scene"
                          for e in click.heard()), "no scene preparation")
        late = Visitor(folder / "s", "second")
        now = until(late.heard, "no system during preparation")[0]["now"]
        assert now["startup"]["phase"] == "scene" and "orbit" in now["worlds"]["p12"] and now["at"] == "p8"
        click.send("at p4")
        until(lambda: any(e.get("changed") == "at" and e["to"] == "p4" for e in click.heard()), "browsing stalled")
        assert not whole.pids("ray")
        (folder / "looks.ready").touch()
        until(lambda: whole.pids("ray"), "no orbit")
        assert json.loads((folder / "looks.head").read_bytes()) == json.loads(KEPT.read_bytes().splitlines()[0])
        assert [e.get("to") for e in click.heard() if e.get("changed") == "startup"][-1] == {}
        assert sum(e.get("line") == "go p12 orbit" for e in click.heard()) == 1
        click.send("quit yes")
        assert whole.run.wait(timeout=5) == 0



def gate(folder, name, argument=None):
    path = folder / name
    path.write_text(f"""#!/usr/bin/env python3
import os, sys, time
from pathlib import Path
gate = Path(__file__).with_suffix(".hold")
if gate.exists() and "--rules" not in sys.argv and (not {argument!r} or {argument!r} in sys.argv):
    gate.with_suffix(".waiting").touch()
    while gate.exists(): time.sleep(.01)
os.execv({str(BODIES / "build/bin" / name)!r}, sys.argv)
""")
    path.chmod(0o700)
    return path


def slow_export(folder):
    """Block the final copy after the drawing process has already exited."""
    draw = folder / "draw.py"
    draw.write_text("""import os, sys
from pathlib import Path
fifo = sys.argv[sys.argv.index("--draw") + 1] + "-dark.png"
os.mkfifo(fifo)
Path(__file__).with_suffix(".ready").write_text(fifo)
""")
    target = folder / "export.png"
    with Whole(folder, "--draw", draw):
        visitor = Visitor(folder / "s", "visitor")
        visitor.send(f"snapshot p12 > {target}")
        fifo = until(lambda: (folder / "draw.ready").exists() and (folder / "draw.ready").read_text(), "missing export")

        def writer():
            try:
                return os.fdopen(os.open(fifo, os.O_WRONLY | os.O_NONBLOCK), "wb", buffering=0)
            except OSError as error:
                if error.errno != errno.ENXIO:
                    raise

        with until(writer, "no export reader") as stream:
            stream.write(PICTURE)
            other = Visitor(folder / "s", "other")
            assert until(other.heard, "session blocked by export", 3)[0]["now"]["preparing"]["command"] == "snapshot"
            assert not target.exists(), "partial export visible"
            other.send("\x1b")
            other.send("help")
            until(lambda: any(e.get("entry", {}).get("command") == "help" and e["entry"].get("done")
                              for e in other.heard()), "help delayed by export", 3)
        until(lambda: any("cancelled" in e.get("refused", "") for e in visitor.heard()), "export not cancelled")
        assert not target.exists() and not list(folder.glob(".ray-export-*"))
        assert not all_of(visitor.heard(), "picture")


def providers(folder):
    """Slow external programs leave the command session and clients live."""
    with Whole(folder, "--generator", gate(folder, "system"), "--looks", gate(folder, "looks"), "--programs", folder) as whole:
        first = Visitor(folder / "s", "first")
        initial = until(first.heard, "no initial system")[0]["now"]
        (folder / "system.hold").touch()
        first.send("state p12.mass 2 jupiter")
        until((folder / "system.waiting").exists, "no blocked edit")
        first.link.close()
        visitor = Visitor(folder / "s", "visitor")
        now = until(visitor.heard, "no snapshot during edit", 3)[0]["now"]
        assert now["preparing"] == dict(command="state", **{"from": "first"})
        assert now["bodies"] == initial["bodies"] and not now["stated"]
        visitor.send("at p8")
        visitor.send("at p4")
        visitor.send("help")
        until(lambda: any(e.get("entry",{}).get("command") == "help" and e["entry"].get("done")
                          for e in visitor.heard()), "help delayed by edit", 3)
        assert not changed(visitor.heard(),"at")
        (folder / "system.hold").unlink()
        until(lambda: changed(visitor.heard(), "at") == ["p8","p4"], "lost or reordered input")
        assert changed(visitor.heard(), "stated")[-1] == {"p12.mass": "2 jupiter"}

        (folder / "looks.hold").touch()
        visitor.send("go p12 coast")
        until((folder / "looks.waiting").exists, "no blocked scene")
        late = Visitor(folder / "s", "late")
        assert until(late.heard, "no snapshot during scene", 3)[0]["now"]["preparing"]["command"] == "go"
        late.send("\x1b")
        until(lambda: any("cancelled" in e.get("refused","") for e in visitor.heard()), "no cancellation", 3)
        assert not whole.pids("ray"), "cancelled scene applied"

        (folder / "system.hold").touch()
        (folder / "system.waiting").unlink()
        (folder / "delayed.splat").write_text("mode async\ndefer at p8\nseed 278\nat p12\n")
        late.send("run delayed")
        until((folder / "system.waiting").exists, "no blocked script")
        late.send("run stop")
        until(lambda: any("cancelled" in e.get("refused","") and e.get("from") == "program"
                          for e in late.heard()), "script provider not interrupted", 3)
        (folder / "system.hold").unlink()
        until(lambda: any(e.get("programDone") for e in late.heard()), "program cleanup lost")
        assert changed(late.heard(), "at") == ["p8"] and not changed(late.heard(), "seed")
        # Cancel during generation, then retry the same page.
        def offsets():
            return [e["details"]["search"]["offset"] for e in all_of(late.heard(), "entry")
                    if "search" in e.get("details", {})]
        late.send("find near 5 1 kind=planet")
        until(lambda: offsets() == [0], "first page missing")
        (folder / "system.waiting").unlink()
        (folder / "system.hold").touch()
        late.send("find near more")
        until((folder / "system.waiting").exists, "no blocked search")
        seen = len(late.heard())
        late.send("\x1b")
        until(lambda: any("cancelled" in e.get("refused","") for e in late.heard()[seen:]), "search did not cancel", 3)
        (folder / "system.hold").unlink()
        late.send("find near more")
        until(lambda: offsets() == [0, 1], "cancellation skipped a page")
        assert not whole.pids("ray")
        (folder / "looks.waiting").unlink()
        late.send("go p4 orbit")
        until((folder / "looks.waiting").exists, "no scene during quit")
        late.send("quit yes")
        assert whole.run.wait(timeout=3) == 1  # piped session recorded the cancelled provider


def with_windows(folder):
    with Whole(folder, "--navigator", "--scene", "continents") as whole:
        until(lambda: whole.pids("ray") and whole.pids("window"), "the two did not start")
        until(lambda: "continents" in whole.read("ray.args").split() and str(folder / "s") in whole.read("window.args"), "wrong arguments")
        click = Visitor(folder / "s", "navigator")
        assert until(lambda: click.heard(), "silence")[0]["now"]["worlds"]["p12"] == ["coast", "orbit", "home"]
        click.send("go p12")
        until(lambda: click.heard()[-1].get("options") == ["coast", "orbit", "home"], "go does not ask for the place")
        click.send("coast")
        until(lambda: '["viewpoint","coast"]\n' in whole.read("ray.in"), "a click does not reach Ray")
        until(lambda: any(a.get("said") == "Ray shows continents." for a in click.heard()), "nobody hears that the scene is there")
        assert not any("is-the-scene" in str(a) for a in click.heard() if "ray" not in a), "the question to Ray is heard"
        until(lambda: any("stands in for p12" in a.get("said", "") for a in click.heard()), "nothing says that this is not p12")
        # A legacy renderer without camera samples returns to the named place.
        scene = lambda: [json.loads(a)[1] for a in whole.read("ray.in").splitlines() if a.startswith('["scene"')]
        until(lambda: any(a.get("said") == "Ray shows p12." for a in click.heard()), "the scene of p12 does not come")
        first = Path(scene()[0]).read_text()
        click.send("state star.mass 0.6 sun")
        until(lambda: whole.read("ray.in").count('["viewpoint","coast"]') == 2, "missing legacy viewpoint")
        sent = [json.loads(a)[0] for a in whole.read("ray.in").splitlines()]
        assert sent[-3:] == ["scene", "is-the-scene-there", "viewpoint"] and len(scene()) == 2 and Path(scene()[1]).read_text() != first, sent
        assert "copy-address" not in sent
        said = lambda: "\n".join(a.get("said", "") for a in click.heard())
        until(lambda: "p12.water: may be liquid -> frozen" in said(), "nothing says what the change did")
        assert "Ray loads it again." not in said(), "the line says what a window shows by itself"
        assert "star.class: G -> K\n" in said() and "p12.water: may be liquid -> frozen" in said(), said()
        # Several changes while Ray loads are one, and a change that p12 does not feel is none.
        click.send("undo")
        until(lambda: len(scene()) == 3, "undo does not reach Ray")
        click.send("state star.mass 0.7 sun"), click.send("state star.mass 0.8 sun"), click.send("undo")
        until(lambda: len(scene()) == 4, "a change while Ray loads gets lost")
        time.sleep(1), click.send("undo")
        until(lambda: len(scene()) == 5, "undo does not reach Ray")
        click.send("state p4.mass 200")
        time.sleep(1)
        assert len(scene()) == 5 and Path(scene()[4]).read_text() == first != Path(scene()[3]).read_text(), "Ray loads for nothing"
        whole.type("turn 90")
        until(lambda: '["turn",90]\n' in whole.read("ray.in"), "Ray's own words do not reach it")
        whole.type("ray turn 70")
        until(lambda: '["turn",70]\n' in whole.read("ray.in"), "Ray cannot be asked by name")
        whole.type("ray copy-address")
        until(lambda: any(a.get("said") == "terra@1,2,3,4,5" for a in click.heard()), "the address cannot be pasted directly into goto")
        click.send("go p4 coast")
        until(lambda: any(a.get("refused") for a in click.heard()), "one can go to a giant")
        whole.type("screenshot")
        until(lambda: any(a.get("refused") == "for the test" for a in click.heard()), "what Ray refuses is not heard")

        # The same name is another body in another system, and Ray does not follow there by itself.
        loads = len(scene())
        click.send(f"load {OTHER}"), click.send("state star.mass 0.7 sun")
        until(lambda: any("still shows p12 of the system before" in a.get("said", "") for a in click.heard()), "nothing says that Ray shows another system")
        click.send("go p4 orbit")
        until(lambda: len(scene()) == loads + 1 and scene()[-1].endswith("/p4.scene"), "one cannot go to a body of the other system")
        until(lambda: any(a.get("said") == "Ray shows p4." for a in click.heard()), "the scene of p4 does not come")
        for _ in range(3): click.send("undo")

        # Ray ends. The rest stays, and the next command starts Ray again.
        os.kill(whole.pids("ray")[0], signal.SIGKILL)
        until(lambda: {"changed": "running", "to": False} in click.heard(), "nobody hears that Ray has ended")
        assert alive(whole.pids("window")[0]) and whole.run.poll() is None
        click.send("go p12 orbit")
        until(lambda: any("Ray starts" in a.get("said", "") for a in click.heard()), "nothing says that Ray has to load first")
        until(lambda: len(whole.pids("ray")) == 2 and '["viewpoint","orbit"]\n' in whole.read("ray.in"), "Ray does not come back")

        # The window ends, and another one opens.
        os.kill(whole.pids("window")[0], signal.SIGKILL)
        until(lambda: any("The navigator has crashed" in a.get("said", "") for a in click.heard()), "nobody hears that the window has ended")
        whole.type("turn 80")
        until(lambda: '["turn",80]\n' in whole.read("ray.in"), "typing stops with the window")
        whole.type("navigator")
        until(lambda: len(whole.pids("window")) == 2, "no new window")

        click.send("exit")
        until(lambda: any("quit yes" in a.get("said", "") for a in click.heard()), "exit needs confirmation")
        click.send("quit yes")
        whole.run.wait(10)
        until(lambda: not any(alive(p) for p in whole.pids("ray") + whole.pids("window")), "something stays behind")


class Navigator:
    """The real window, on a display that nobody sees."""

    def __init__(self, folder, *options):
        self.log = open(folder / f"navigator-{time.monotonic_ns()}", "w+")
        self.run = subprocess.Popen([BUILD / "ray_navigator", "--socket", folder / "s", "--draw", ROOT / "figure/navigator.py", "--regions", BODIES / "build/bin/regions", "--tell", *options],
                                    stdout=self.log, stderr=subprocess.DEVNULL, env=dict(os.environ, QT_QPA_PLATFORM="offscreen"))

    def shows(self):
        return [told for line in Path(self.log.name).read_text().split("\n")[:-1] if "shows" in (told := json.loads(line))]

    def panes(self):
        return [told["panes"] for line in Path(self.log.name).read_text().split("\n")[:-1] if "panes" in (told := json.loads(line))][-1:]

    def width(self, pane):
        return [told[pane] for line in Path(self.log.name).read_text().split("\n")[:-1] if "panes" in (told := json.loads(line))][-1]

    def follows(self, body, **more):
        return until(lambda: (last := self.shows()[-1:]) and last[0]["shows"] == body and all(last[0][k] == v for k, v in more.items()) and last[0], f"a window does not show {body} {more}: {self.shows()[-1:]}", 20)

    def close(self):
        self.run.terminate()
        self.run.wait(10)


def two_navigators(folder):
    plates = folder / "plates"
    plates.mkdir()
    with Whole(folder, "--plates", str(plates)) as whole:
        one, two = Navigator(folder), Navigator(folder)
        try:
            one.follows("star", plates=0), two.follows("star", plates=0)
            until(lambda: one.shows()[-1]["places"] == two.shows()[-1]["places"] > 20, "two windows show different things")
            whole.type("at p4")
            one.follows("p4"), two.follows("p4")
            until(lambda: one.shows()[-1]["places"] == two.shows()[-1]["places"], "two windows show different things")
            # As wide as its place, next to the scroll bar, or as narrow as it can be.
            until(lambda: all(w.shows()[-1]["width"] in (960, w.shows()[-1]["room"]) for w in (one, two)), "the figure does not fit its window")
            one.close()
            whole.type("at p4.m1")
            two.follows("p4.m1")
            until(lambda: two.panes() == ["Figure Orbits Light Line"], "a new window does not look as it should")
            one = Navigator(folder, "--values")
            one.follows("p4.m1")
            until(lambda: '"inspect":"p4.m1"' in Path(one.log.name).read_text(), "the inspector does not open")
            one.close()
            one = Navigator(folder)
            until(lambda: one.panes() == ["Figure Orbits Light Line"], "inspection must not add a persistent dock")
            one.follows("p4.m1")
            assert one.shows()[0]["shows"] == "p4.m1", "a new window does not begin where the line stands"
            whole.type("snapshot p4")
            until(lambda: '"snapshot":"p4"' in Path(two.log.name).read_text(), "no snapshot in a window")
            assert two.shows()[-1]["shows"] == "p4.m1", "a snapshot has changed what the window looks at"
            # What the filter holds back steps back in both, but never the body at the left.
            whole.type("up")
            whole.type("filter class=rock")
            one.follows("p4", back=3), two.follows("p4", back=3)  # three moons. The star is in the window breadcrumb.
            whole.type("filter")
            one.follows("p4", back=0), two.follows("p4", back=0)
            whole.type("at p4.m1")
            one.follows("p4.m1"), two.follows("p4.m1")
            # A picture that arrives later comes into both.
            (folder / "p4.m1.png").write_bytes(PICTURE)
            (folder / "p4.m1.png").rename(plates / "p4.m1.png")
            one.follows("p4.m1", plates=1), two.follows("p4.m1", plates=1)
            # It shows the body as it was, so it goes when the body changes.
            whole.type("state p4.m1.mass .02")
            one.follows("p4.m1", plates=0), two.follows("p4.m1", plates=0)
            whole.type("undo")
            one.follows("p4.m1", plates=1), two.follows("p4.m1", plates=1)
            # The heading is that of the system which shows.
            named = Path(folder, "named.jsonl")
            contents = KEPT.read_text().splitlines()
            contents[0] = json.dumps({**json.loads(contents[0]), "title": "Meridian"})
            named.write_text("\n".join(contents) + "\n")
            for text, title in ((f"load {OTHER}", "System"), ("seed 5", "System"), (f"load {named}", "Meridian"), (f"load {OTHER}", "System")):
                whole.type(text)
                one.follows("star", title=title), two.follows("star", title=title)
        finally:
            one.close(), two.close()


def light(folder):
    """The pane for the light follows the body and its star, and what is set."""
    with Whole(folder) as whole:
        whole.type("set panes Light Line")  # alone, or it lies behind the figure and draws nothing
        until(lambda: (kept := Path(REMEMBERED.name) / "navigator").exists() and "panes Light Line\n" in kept.read_text(), "the line does not keep the panes")
        one = Navigator(folder)
        told = lambda: [t for line in Path(one.log.name).read_text().split("\n")[:-1] if "light" in (t := json.loads(line))]
        shows = lambda why, **those: until(lambda: (last := told()[-1:]) and all(last[0]["light"].get(k) == v for k, v in those.items()) and last[0], f"the light does not {why}: {[t['light'] for t in told()[-1:]]}", 20)
        try:
            star = shows("begin at the star", star="star", body="", air="none", mapping="eye", exposure="eye", stops=0)
            assert [t["active"] for line in Path(one.log.name).read_text().split("\n")[:-1] if "active" in (t := json.loads(line))] == ["Line"], "the keys do not go to the line at first"
            # As long as nobody has chosen a planet, it is the one that Ray shows.
            whole.type("go p12 coast")
            shows("take the body that Ray shows", star="star", body="p12", air=None)
            whole.type("at p4.m1")
            there = shows("follow the body", star="star", body="p4.m1")["light"]
            assert there["kelvin"] == star["light"]["kelvin"] and there["light"] > 0
            whole.type("state star.mass .6 sun")
            until(lambda: told()[-1]["light"]["kelvin"] < there["kelvin"] and told()[-1]["light"]["light"] < there["light"], "the light does not follow the star", 20)
            whole.type("undo")
            shows("follow undo", kelvin=there["kelvin"], light=there["light"])
            whole.type("set mapping vegetation")
            whole.type("set exposure camera -1.5")
            places = shows("follow the settings", mapping="vegetation", exposure="camera", stops=-1.5, drawn="")["places"]
            # What one can click is what the line takes.
            assert {p["to"] for p in places if p["what"] == "mapping"} == {"eye", "near-infrared", "vegetation", "titan", "h-alpha"}, places
            assert {p["to"] for p in places if p["what"] == "exposure"} == {"eye", "camera", "fixed"} and [(p["from"], p["to"]) for p in places if p["what"] == "stops"] == [(-10, 10)], places
            # And what somebody clicks there stands in the history under the name of the pane.
            Visitor(folder / "s", "navigator").send("@light set exposure camera 2")
            until(lambda: any("[>] light exposure camera, 2 stops" in json.loads(line).get("past", "") for line in Path(one.log.name).read_text().split("\n")[:-1]), "the history does not say what the light pane did")
            whole.type("set exposure camera -1.5")
            whole.type("set mode light")
            until(lambda: told()[-1]["mode"] == "light", "the light keeps its dark picture", 20)
            whole.type("set mode dark")
            until(lambda: told()[-1]["mode"] == "dark", "the light keeps its light picture", 20)
            assert not [line for line in Path(one.log.name).read_text().split("\n")[:-1] if "shows" in json.loads(line)], "a figure that nobody sees is drawn"
        finally:
            one.close()


def sizes(folder):
    """Letters and figures get larger while the window is open, and the next window has them so too."""
    with Whole(folder) as whole:
        one = Navigator(folder)
        told = lambda n: [t["size"] for line in Path(n.log.name).read_text().split("\n")[:-1] if "size" in (t := json.loads(line))]
        try:
            before = one.follows("star")["width"]
            whole.type("set size 1.5")
            until(lambda: told(one)[-1:] == [1.5] and one.shows()[-1]["width"] >= 1.5 * 960 > before * .9, f"the figure does not get larger: {before}, {one.shows()[-1:]}", 20)
            whole.type("set size 1.3")
            until(lambda: any("size: it takes" in line for line in Path(one.log.name).read_text().split("\n")[:-1]), "a size between the quarters is not refused")
            assert told(one)[-1] == 1.5
            two = Navigator(folder)
            try:
                until(lambda: two.shows() and two.shows()[-1]["width"] >= 1.5 * 960, "the next window forgets the size", 20)
                assert all(s["width"] >= 1.5 * 960 for s in two.shows()) and not told(two), "the next window begins with another size"
            finally:
                two.close()
            whole.type("set size none")
            until(lambda: told(one)[-1] == 1 and one.shows()[-1]["width"] < 1.5 * 960, "the size does not go back", 20)
        finally:
            one.close()


def orbits(folder):
    """The pane with the orbits goes where the line goes. orbits_test.cpp clicks into it."""
    with Whole(folder) as whole:
        whole.type("set panes Orbits Line")  # alone, or it lies behind the figure and draws nothing
        until(lambda: (kept := Path(REMEMBERED.name) / "navigator").exists() and "panes Orbits Line\n" in kept.read_text(), "the line does not keep the panes")
        one = Navigator(folder)
        told = lambda: [t for line in Path(one.log.name).read_text().split("\n")[:-1] if "orbits" in (t := json.loads(line))]
        shows = lambda at, *bodies: until(lambda: (last := told()[-1:]) and last[0]["orbits"] == at and not last[0]["moving"] and {*bodies} <= {p.get("body") for p in last[0]["places"]}, f"the orbits do not show {at} with {bodies}", 20)
        try:
            shows("star", "p12", "p4")
            whole.type("at p4")
            shows("p4", "p4.m1")
            whole.type(f"load {OTHER}")
            shows("star", "p16")
        finally:
            one.close()
        whole.type("set panes none"), whole.type("set arrangement none")
        until(lambda: "panes" not in (Path(REMEMBERED.name) / "navigator").read_text(), "the line does not forget the panes")


def surfaces(folder):
    """The window asks what is known of the surface of the body one looks at, and again when its climate changes."""
    with Whole(folder) as whole:
        one = Navigator(folder)
        told = lambda: [t for line in Path(one.log.name).read_text().split("\n")[:-1] if "surface" in (t := json.loads(line))]
        regions = lambda body, why: until(lambda: (last := told()[-1:]) and last[0]["surface"] == body and last[0], why, 20)["regions"]
        try:
            whole.type("at p12")
            before = regions("p12", "nothing is known of p12")
            assert before[0] == "sea" and len(before) > 2, before
            whole.type("state star.mass .6 sun")
            until(lambda: told()[-1]["regions"] == ["sea", "EF"], "a colder star does not change the regions", 20)
            whole.type("at p1")
            assert regions("p1", "p1 says nothing") and told()[-1]["layer"] == "relief", told()[-1]
            assert any("no air" in reason for reason in told()[-1]["says"]), told()[-1]
        finally:
            one.close()


def crossing(folder):
    """Browse, stop in flight, restart and continue using real neighborhood and route data."""
    from hashlib import sha256

    profile = folder / "profile"

    def slot(home):
        reality = sha256(home).hexdigest()
        key = sha256(b"local\0" + reality.encode()).hexdigest()
        return profile / "sessions" / key / "crossing.json"

    checkpoint = slot(b"system:" + KEPT.read_bytes())
    other = slot(b"seed:278")
    options = ("--settings", profile, "--neighborhood", BODIES / "build/bin/neighborhood")
    departure, arrival, alternate = folder / "departure", folder / "arrival", folder / "alternate"
    for here in (departure, arrival, alternate):
        here.mkdir()
        (here / "crossing").touch()

    def poses(whole):
        return [json.loads(row) for row in whole.read("ray.in").splitlines() if row.startswith('["pose",')]

    def pose(view):
        return ["pose", *view["position"], *view["forward"], *view["up"], view["focalLengthMm"]]

    def loaded(client, name):
        return any(x.get("of")==name and x.get("done")=="shows" for x in changed(client.heard(), "loading"))

    with Whole(departure, *options, "--looks", gate(departure, "looks", "--crossing")) as whole:
        visitor = Visitor(departure / "s", "one")
        visitor.send("go p12 orbit")
        until(lambda: loaded(visitor, "p12") and '["viewpoint","orbit"]' in whole.read("ray.in"), "no home orbit")
        original = whole.read("ray.in")
        visitor.send("near s16-1")
        until(lambda: any(n.get("current")=="s16-1" for n in changed(visitor.heard(), "neighborhood")), "no host")
        assert original == whole.read("ray.in"), "browsing moved Ray"
        visitor.send("cross start 15")
        until(lambda: loaded(visitor, "passage") and len(poses(whole))==2, "no passage")
        flight = changed(visitor.heard(), "passage")[-1]
        assert flight["state"]=="flying" and flight["host"]=="s16-1" and not checkpoint.exists()
        assert poses(whole)==[pose(flight["start"]), pose(flight["end"])+[15]]
        visitor.send("cross stop")
        until(lambda: any(p.get("state")=="held" for p in changed(visitor.heard(), "passage")), "no checkpoint")
        saved = json.loads(checkpoint.read_text())
        assert saved["profile"] == "local"
        assert dict(saved, state="held") == changed(visitor.heard(), "passage")[-1]
        assert "scene" not in saved["camera"]
        assert pose(saved["camera"])==["pose",21.25,4000000,-450000000,1,0,0,0,0,1,42]
        (departure / "looks.hold").touch()
        visitor.send("cross resume")
        until((departure / "looks.waiting").exists, "missing explicit restore")
        visitor.send("\x1b")
        until(lambda: any("cancelled" in e.get("refused", "") for e in visitor.heard()), "restore not cancelled", 3)
        assert len(poses(whole))==2 and json.loads(checkpoint.read_text())==saved

    # Reuse one settings directory. The same host label can exist in both
    # catalogues without either interrupted flight replacing the other.
    with Whole(alternate, *options) as whole:
        visitor = Visitor(alternate / "s", "other")
        visitor.send("seed 278")
        until(lambda: "278" in changed(visitor.heard(), "seed"), "missing second home")
        visitor.send("go p1 orbit")
        until(lambda: loaded(visitor, "p1"), "missing second orbit")
        visitor.send("near s16-1")
        until(lambda: any(n.get("current")=="s16-1" for n in changed(visitor.heard(), "neighborhood")), "missing second host")
        visitor.send("cross start 15")
        until(lambda: loaded(visitor, "passage") and len(poses(whole))==2, "missing second passage")
        visitor.send("cross stop")
        until(other.exists, "missing independent save")
        second = json.loads(other.read_text())
        assert second["catalogue"] == "278" and second["reality"] != saved["reality"]
        assert second["host"] == saved["host"] and second["provider"] != saved["provider"]
        assert json.loads(checkpoint.read_text()) == saved

    # A pre-profile save is readable in the original home. Keep it on
    # disk to exercise precedence after completion and after a failed read.
    legacy = profile / "crossing.json"
    old = dict(saved, reality=sha256(KEPT.read_bytes()).hexdigest())
    del old["profile"]
    legacy.write_text(json.dumps(old))
    (folder / "crossing").touch()
    def refused(reason, *args):
        events = script("", *options, *args, "--ray", stand_in(folder, "ray"), "--resume", code=1)
        assert any(reason in x for x in all_of(events, "refused")), events[-1]
        assert not (folder / "ray.pids").exists(), "invalid checkpoint started the renderer"

    refused("No crossing saved", "--profile", "another")
    original = folder / "legacy"
    original.mkdir()
    (original / "crossing").touch()
    previous = original / "crossing.json"
    previous.write_text(json.dumps(dict(old, reality="different")))
    refused("different home", "--settings", original)
    previous.write_text(json.dumps(old))
    with Whole(original, *options, "--settings", original, "--resume") as whole:
        until(lambda: poses(whole), "legacy resume did not restore the pose")
        assert poses(whole) == [pose(saved["camera"])] and previous.read_text() == json.dumps(old)
        assert not list(original.glob("sessions/*/crossing.json"))

    (arrival / "finish").touch()
    (arrival / "looks.hold").touch()
    (arrival / "onload.splat").write_text("wait 10ms\n")
    with Whole(arrival, *options, "--looks", gate(arrival, "looks", "--crossing"),
               "--resume", "--programs", arrival, "--run", "onload") as whole:
        until((arrival / "looks.waiting").exists, "restore did not validate the saved route")
        pending = Visitor(arrival / "s", "waiting")
        now = until(pending.heard, "session blocked by restore", 3)[0]["now"]
        assert now["preparing"] == {"command":"cross", "from":"start"} and not now.get("passage")
        pending.send("help")
        until(lambda: any(e.get("entry", {}).get("command") == "help" and e["entry"].get("done")
                          for e in pending.heard()), "help delayed by restore", 3)
        assert not poses(whole) and not all_of(pending.heard(), "programDone")
        (arrival / "looks.hold").unlink()
        until(lambda: all_of(pending.heard(), "programDone"), "no startup program")
        assert changed(pending.heard(), "passage")[-1]["state"]=="held"
        visitor = Visitor(arrival / "s", "two")
        now = until(visitor.heard, "no session after restart")[0]["now"]
        assert now["neighborhood"]["current"]=="s16-1" and now["passage"]["state"]=="held"
        assert now["passage"]["camera"]==saved["camera"]
        if now["loading"]:
            until(lambda: loaded(visitor, "passage"), "restored scene unavailable")
        until(lambda: poses(whole), "missing restore command")
        assert poses(whole)==[pose(saved["camera"])]
        visitor.send("cross continue 3")
        until(lambda: any(p.get("state")=="arrived" for p in changed(visitor.heard(), "passage")), "no arrival")
        assert poses(whole)==[pose(saved["camera"]), pose(flight["end"])+[3]]
        visitor.send("seed 278")
        until(lambda: "278" in changed(visitor.heard(), "seed"), "second home unavailable after restart")
        visitor.send("cross resume")
        until(lambda: dict(second, state="held") in changed(visitor.heard(), "passage"),
              "arrival in the first home lost the second stop")

    assert json.loads(checkpoint.read_text()) == dict(saved, completed=True)
    assert json.loads(other.read_text()) == second
    assert legacy.read_text() == json.dumps(old)
    refused("crossing is complete")
    for mismatch, reason in ((dict(profile="other"), "Invalid crossing"),
                             (dict(provider="other"), "different sky"),
                             (dict(camera=dict(saved["camera"], position=[0, "quit", 0])), "Invalid crossing")):
        checkpoint.write_text(json.dumps(dict(saved, **mismatch)))
        refused(reason)


def survey(folder):
    from unittest.mock import patch
    (folder / "survey").touch()
    (folder / "field.splat").write_text("survey\n")
    with patch.dict(os.environ, SPLATIVERSE_OUTPUT=str(folder)), Whole(folder, "--programs", folder) as whole:
        visitor = Visitor(folder / "s", "one")
        whole.type("go p12 coast")
        until(lambda: any(a["to"].get("done")=="shows" for a in visitor.heard()
                          if a.get("changed")=="loading"), "no coast")
        visitor.send("run field")
        done = until(lambda: next((e for e in visitor.heard() if e.get("programDone")), None), "survey stuck")
        assert "refused" not in done, done
        sample = until(lambda: next(iter(all_of(visitor.heard(), "survey")), None), "no field report")
        assert any("survey radius" in e.get("said","") for e in visitor.heard() if "survey" in e)
        assert visitor.heard().index(done) > next(i for i,e in enumerate(visitor.heard()) if "survey" in e)
        assert sample["body"]=="p12" and sample["reliefM"]==4 and sample["clearanceM"]==2, sample
        assert "gravity" in sample["properties"] and sample["camera"]["latitudeDeg"]==1
        saved = Path(sample["report"])
        assert saved.parent == folder / "reports" and "4.00 m sampled relief" in saved.read_text()
        assert "Surface entities" not in saved.read_text()
        assert visitor.heard()[0]["now"]["canSurvey"]

        def walk(form=""):
            count = len(all_of(visitor.heard(), "walk"))
            visitor.send(("graph walk here " + form).strip())
            until(lambda: len(all_of(visitor.heard(), "walk")) > count, "missing live walk")
            return [e for e in visitor.heard() if "walk" in e][-1]

        assert "No placement stream" in walk()["said"]
        assert list((folder / "reports").iterdir()) == [saved]

        def inspect_region(**fields):
            data = dict(home=[1, 20, 40], firstId="never-use-first", **fields)
            (folder / "region.json").write_text(json.dumps(data))
            count = len(all_of(visitor.heard(), "survey"))
            visitor.send("survey")
            until(lambda: len(all_of(visitor.heard(), "survey")) > count, "missing regional survey")
            result = [e for e in visitor.heard() if "survey" in e][-1]
            assert result["survey"]["terrain"]["surfaceStream"] == data
            html = Path(result["survey"]["report"]).read_text()
            assert "never-use-first" not in html + result["said"]
            assert "level-zero region" in html
            return result["said"], html

        plant = dict(id="shoot-1", revision="land.population/1", parentId="external<&>",
                     nominalXZ=[0, 1.3], groundM=-8, turnDeg=0,
                     properties=dict(form="grass\x1b[31m", stratum="ground", lineageId="<script>", heightM=0.26))
        nav = Navigator(folder)
        try:
            nav.follows("star")
            summary, html = inspect_region(support="rooted", accepted=2, supplied=3, nearest=plant, failures=1)
            assert all(text in summary for text in ("Nearest in current region", "shoot-1", "grass", "0.26 m tall"))
            assert "\x1b" not in summary and "<script>" not in html
            assert all(text in html for text in ("&lt;script&gt;", "external&lt;&amp;&gt;", "0°", "-8 m", "0, 1.3"))
            until(lambda: any("shoot-1" in line and "Open report in browser" in line
                              for line in Path(nav.log.name).read_text().splitlines()), "missing Navigator result")
        finally:
            nav.close()
        root = dict(id="root-2", revision="land.population/1",
                    properties=dict(form="tuft", morphology="flowering-herb", stratum="ground", heightM=.72))
        summary, html = inspect_region(support="rooted", accepted=1, supplied=1, nearest=root)
        assert "tuft · flowering-herb · ground" in summary
        assert "Morphology" in html and "flowering-herb" in html
        fragment = dict(id="chip-2", revision="substrate.fragments/1",
                        properties=dict(material="water", phase="solid", layer="chip",
                                        majorM=0.003, minorM=0.002, thicknessM=0.001, burialM=0))
        summary, html = inspect_region(support="frozen-sea", accepted=1, supplied=1, nearest=fragment)
        assert "water · solid · chip · 0.003 m long" in summary
        assert "frozen-sea" in html and "0.001 m" in html and "Burial</td><td>0 m" in html
        assert "Parent</td>" not in html and "Nominal X, Z" not in html
        # The closest entity belongs to an adjacent chart. A legacy
        # region result must never override a bounded search or its gaps.
        adjacent = dict(fragment, home=[1,19,40], distanceNominalM=.34)
        here = dict(plant, home=[1,20,40], distanceNominalM=2)
        query = dict(complete=True, radiusNominalM=16, required=2, searched=2,
                     nearest=adjacent, groups=[adjacent, here])
        flower = dict(decisions=dict(admitted=2, canopy_shade=4), representedByStand=1,
                      tapered=0, budgetOmitted=0, supplied=1)
        stream = dict(home=[1,20,40], accepted=1, supplied=2, nearest=plant,
                      nearby=dict(query, complete=False, groupsOmitted=3),
                      detail=dict(provider="ground.layers",forms=dict(flower=flower)))
        (folder / "region.json").write_text(json.dumps(stream))
        result = walk("flower")
        assert result["walk"]["detail"] == stream["detail"]
        assert "canopy_shade 4" in result["said"] and "incomplete" in result["said"]
        assert "No matching proposals" in walk("shrub")["said"]
        assert "chip-2" in walk()["said"]
        assert "shoot-1" not in walk("chip")["said"]
        summary, html = inspect_region(support="rooted", accepted=1, nearest=plant, nearby=query)
        assert "0.34 m on the chart" in summary and "chip-2" in summary and "shoot-1" not in summary
        assert "2 of 2" in html and "16.00 m" in html and "Neighbouring regions are excluded" not in html
        assert html.count("<details>") == 1 and "&lt;script&gt;" in html
        assert "shoot-1" in html and "[1,19,40]" in html and "[1,20,40]" in html
        summary, html = inspect_region(accepted=0, nearby=dict(query, complete=False, searched=1))
        assert "Closest found" in summary and "Incomplete search" in summary and "1 of 2" in html
        summary, html = inspect_region(accepted=1, nearest=plant, nearby=dict(query, groupsOmitted=3))
        assert "Incomplete search" in summary and "3 additional groups omitted" in html
        empty = dict(query, groups=[], nearest=None)
        summary, html = inspect_region(accepted=1, nearest=plant, nearby=empty)
        assert "No accepted placements within 16.00 m" in summary and "shoot-1" not in html
        summary, html = inspect_region(accepted=1, nearest=plant, nearby=dict(empty, cubeVertex=True))
        assert "Incomplete search" in summary and "cube corner" in html and "shoot-1" not in html
        # Three pages meet at a corner. Earlier Ray versions could visit
        # all three without certifying the distance through the third face.
        corner = dict(query, cubeVertex=True, required=3, searched=3)
        summary, html = inspect_region(nearby=corner)
        assert "Nearest" in summary and "chip-2" in summary and "Incomplete search" not in summary
        assert "3 of 3" in html and "cube corner" in html and "may be missing" not in html
        summary, html = inspect_region(nearby=dict(corner, groups=[], nearest=None))
        assert "No accepted placements within 16.00 m" in summary and "may be missing" not in html
        for change in (dict(complete=False), dict(searched=2), dict(required=4, searched=4)):
            summary, html = inspect_region(nearby={**corner, **change})
            assert "Closest found" in summary and "Incomplete search" in summary
            assert "cube corner" in html and "may be missing" in html
        summary, html = inspect_region(nearby=dict(corner, complete=False, groupsOmitted=2))
        assert "Incomplete search" in summary and "2 additional groups omitted" in html
        assert "No supported entities" in inspect_region(support="ground", accepted=0, supplied=4)[0]
        assert "details unavailable" in inspect_region(support="ground", accepted=2)[0]
        assert "Current region unavailable" in inspect_region(support="rooted", failures=1)[0]
        before = len(all_of(visitor.heard(), "survey"))
        (folder / "stale").touch()
        whole.type("survey")
        until(lambda: any("does not match" in why for why in all_of(visitor.heard(), "refused")), "stale sample")
        assert len(all_of(visitor.heard(), "survey")) == before


def flights(folder):
    """Flying keeps the active scene and lens. No height probes move the camera first."""
    (folder / "flights").touch()
    (folder / "landing").touch()
    with Whole(folder) as whole:
        one = Visitor(folder / "s", "one")
        inside = lambda: [json.loads(line) for line in whole.read("ray.in").splitlines()]
        whole.type("go p12 coast")
        until(lambda: any(a.get("to", {}).get("done") == "shows" for a in one.heard() if a.get("changed") == "loading"), "no coast")
        one.send("\tray hud max")
        until(lambda: any(a.get("completed") == "ray hud maximum" for a in one.heard()), "no HUD completion")
        before = len(inside())
        whole.type("go p12 31.5 N 14 E fly")
        until(lambda: any(a[0] == "fly-to" for a in inside()), "no route to the selected surface")
        flight, = inside()[before:]
        assert flight[1].startswith("1-plates-sea0.11@31.5000000,14.0000000,") and flight[2] == "surface", flight
        whole.type("go p12 31.5 S 14 W orbit fly")
        until(lambda: len(inside()) > before + 1, "no route to orbit")
        orbit = inside()[-1]
        assert orbit[0] == "fly-to" and len(orbit) == 2 and orbit[1].endswith(",5000000.00,0.00,-90.00"), orbit
        # Direct placement asks Ray for the surface in one command. The
        # viewpoint still provides the lens, and orbit keeps its height.
        whole.type("go p12 31.5 N 14 E")
        jumps = lambda: [args for args in inside() if args[0] == "goto"]
        ground, = until(jumps, "missing surface jump")
        assert ground == ["goto", flight[1], "surface"], ground
        assert inside()[inside().index(ground)-1] == ["viewpoint", "there"]
        whole.type("go p12 31.5 S 14 W orbit")
        until(lambda: len(jumps()) == 2, "missing orbital jump")
        assert jumps()[-1] == ["goto", orbit[1]]
        assert ["is-this-the-ground"] not in inside()
        address = "1-map-dry-v1-" + "1234abcd"*8 + "@-89.0000001,179.1234567,-10000.00,330.00,-15.00"
        one.send("ray goto " + address)
        until(lambda: len(jumps()) == 3, "missing long signed address")
        assert jumps()[-1] == ["goto", address]
        # One socket paste crosses a provider job before reaching Ray.
        first = "1-plates-sea0.11@-1.7747275,-169.9358368,0,85,-6"
        last = "1-plates-sea0.11@-1.7743606,-169.9354110,0,270,-31"
        one.send(f"at p12;go p12 -1.7747275 -169.9358368;ray goto {first} surface;ray goto {last} surface;")
        until(lambda: len(jumps()) >= 6, "missing pasted surface jumps")
        assert jumps()[4:] == [["goto", first, "surface"], ["goto", last, "surface"]]
        whole.type("set exposure fixed 2")
        (folder / "refuses").touch()
        whole.type("go p4.m1 surface")
        until(lambda: any(a["to"].get("done") == "refused" for a in one.heard() if a.get("changed") == "loading"), "no refusal")
        whole.type("go p4.m1 32 N 89 W fly")
        until(lambda: any("Open this planet" in a.get("refused", "") for a in one.heard()), "flight to a refused body")
        assert len([a for a in inside() if a[0] == "fly-to"]) == 2


def standpoints():
    events = script("why star.map\nwhy p4.map\nwhy p12.map\n")
    info = {e["command"]: e["details"]["standpoint"] for e in ended(events)
            if e["command"].startswith("why ")}
    assert info["why star.map"]["profile"] == "photosphere"
    assert info["why p4.map"]["profile"] == "envelope"
    assert info["why p4.map"]["surface"] == "absent"
    assert "climate" in info["why p12.map"]["layers"]
    assert not changed(events, "loading") and not all_of(events, "ray")


def anywhere(folder):
    """go takes any latitude and longitude, and finds the ground there by what Ray says."""
    refused = all_of(script("go p12 31.5 N\ngo p12 95 N 14 W\ngo 31.5 N 14 W\ngo p12 3 N 4 E high\ngo p12 3 N 4 S\ngo p12 31,5 14 7\ngo p4 3 N 4 E\n", code=1), "refused")
    assert [r.split()[0] for r in refused] == ["A", "Latitude", "go", "Behind", "A", "A", "p4"], refused
    with Whole(folder) as whole:
        one = Visitor(folder / "s", "one")
        until(lambda: one.heard(), "silence")
        inside = lambda: [json.loads(line) for line in whole.read("ray.in").splitlines()]
        gone = lambda: [a[1] for a in inside() if a[0] == "goto"]
        lands = lambda count, where: until(lambda: len(gone()) == count and gone()[-1], f"Ray does not come to {where}: {gone()}")
        said = lambda: "\n".join(a.get("said", "") for a in one.heard())
        whole.type("go p12 31.5n, 14 E"), whole.type("stats")  # what somebody says meanwhile leaves the camera on its way
        assert lands(3, "land").startswith("1-plates-sea0.11@31.5000000,14.0000000,814.40,"), gone()
        # Once deep, once closer for another digit, and then on the ground.
        assert [float(a.split(",")[2]) for a in gone()] == [-1000, 312, 814.4], gone()
        assert ["viewpoint", "there"] in inside() and "(viewpoint there " in Path(whole.read("ray.args").splitlines()[-1]).read_text()
        assert "--viewpoint" not in whole.read("ray.args").splitlines()
        assert {"line": "go p12 31.5 N 14 E", "from": "terminal"} in one.heard() and "the sun stands 10 degrees high" in said(), said()
        assert "below the ground" not in said() and "is-this" not in str([a for a in one.heard() if "ray" not in a]), "what the line asks for itself is heard"
        whole.type("go p12 31.5 S 14 W")
        assert float(lands(6, "the sea").split(",")[2]) == 30 and gone()[-1].startswith("1-plates-sea0.11@-31.5000000,-14.0000000,"), gone()
        until(lambda: "There is sea. The camera is 30 m above the water." in said(), "nobody says that this is the sea")
        whole.type("go p12 31.5 S 14 W orbit")
        assert lands(7, "the orbit").endswith(",5000000.00,0.00,-90.00"), gone()
        # Without camera transfer the session replays the requested
        # destination after a light change. Leave the clipboard alone.
        whole.type("state star.mass 0.6 sun")
        assert lands(8, "where it was") == gone()[6], gone()
        assert ["copy-address"] not in inside()
        # A Ray that says nothing about heights gets a camera above all mountains.
        (folder / "says-no-height").touch()
        whole.type("go p12 10 N 20 E")
        assert float(lands(10, "above it").split(",")[2]) == 9000 and until(lambda: "does not say how high" in said(), "no word about it")
        # These places are among the others: in the list, and for Tab.
        whole.type("at p12"), whole.type("list places")
        rows = until(lambda: [e["details"]["rows"] for e in ended(one.heard()) if e["command"] == "list places"], "no list")[0]
        assert [r[0] for r in rows][-4:] == ["10 N 20 E", "31.5 S 14 W orbit", "31.5 S 14 W", "31.5 N 14 E"], rows

        def tab(text):
            before = sum("completed" in a for a in one.heard())
            one.send("\t" + text)
            answer = until(lambda: [a for a in one.heard() if "completed" in a][before:], f"no answer to {text}")[0]
            return answer["completed"], answer["offers"]

        assert tab("go p12 10") == ("go p12 10 N 20 E", []) and tab("go 10") == ("go 10 N 20 E", []) and tab("go p12 31.5 N ") == ("go p12 31.5 N 14 E", [])
        assert tab("go p12 10 N 20 E o") == ("go p12 10 N 20 E orbit", []) and tab("go p12 7 S 8 W ") == ("go p12 7 S 8 W orbit", [])
        assert "31.5 N 14 E" in tab("go p12 ")[1] and tab("why map") == ("why map", []) and tab("why p12.ma") == ("why p12.ma", ["p12.mass", "p12.map"])
        # The next system has another p12.
        whole.type("seed 5"), whole.type("undo"), whole.type("why p12.map")
        until(lambda: "poles get more light" in said() and "How dry a place is" in said(), "nothing says what the map is based on")


def draws_what_is_missing(folder):
    """A program draws the bodies without a picture, the focused one first, and again after a change."""
    drawer = folder / "drawer.py"
    drawer.write_text(f"""#!/usr/bin/env python3
import json, sys
mass = {{b["id"]: b["mass"]["value"] for b in map(json.loads, sys.stdin) if "mass" in b}}
if sys.argv[1] != "--fill":  # one body large, as `picture` wants it
    if sys.argv[1] == "p9": sys.exit("no light")
    if sys.argv[1] == "p8": import time; time.sleep(60)
    print("guessed: wind", file=sys.stderr), print(sys.argv[1:], mass[sys.argv[1]], end=""), sys.exit()
with open("{folder}/drawn", "a") as f: print(*sys.argv[3:], file=f)
for body in sys.argv[3:]: open(sys.argv[2] + "/" + body + ".png", "w").write(str(mass.get(body))), print(body, flush=True)
""")
    drawer.chmod(0o755)
    with Whole(folder, "--plate", drawer) as whole:
        one = Visitor(folder / "s", "one")
        plates = Path(until(lambda: one.heard(), "silence")[0]["now"]["plates"])
        drawn = lambda: [line.split() for line in whole.read("drawn").splitlines()]
        until(lambda: (plates / "p4.m1.png").exists() and len(list(plates.iterdir())) == 16, "not all bodies are drawn")
        assert drawn()[0][0] == "p12" and len(drawn()[0]) == 16
        one.send("at p4"), one.send("state p12.mass 3")
        until(lambda: (plates / "p12.png").exists() and (plates / "p12.png").read_text() == "3", "a changed body keeps its old picture")
        assert len(drawn()) == 2, "looking elsewhere draws anew"
        assert drawn()[1][0] == "p4", drawn()
        assert {"changed": "plates", "to": str(plates)} in one.heard(), "nobody hears that pictures have come"
        # One body large comes when it is ready, and shows what is stated now.
        one.send("picture p12"), one.send("picture"), one.send("picture m1"), one.send("picture p9"), one.send("picture p99")
        large = lambda: {a["of"]: a for a in one.heard() if "picture" in a}
        until(lambda: large().keys() == {"p12", "p4", "p4.m1"}, "no large picture")
        assert Path(large()["p12"]["picture"]).read_text() == "['p12', '900'] 3" and large()["p12"]["text"] == "p12 guessed: wind", large()
        refused = lambda: [a["refused"] for a in one.heard() if "refused" in a]
        until(lambda: sorted(refused()) == ["The picture of p9 cannot be drawn. no light", "There is no body p99."], f"a picture that fails: {refused()}")
        one.send("go p4 orbit")
        until(lambda: refused()[-1:] == ["p4 is a giant. This Ray draws only bodies with ground."], f"why Ray has no p4: {refused()}")
        # The end does not wait for one that is being drawn, and calls it no fault.
        one.send("picture p8")
        until(lambda: any("picture of p8" in a.get("said", "") for a in one.heard()), "nothing says that a picture comes")
        whole.type("quit"), whole.run.wait(5)
        assert not any("p8" in text for text in refused()) and "p8 cannot" not in whole.read("log"), whole.read("log")[-300:]


def loading(folder):
    """Everybody hears that Ray loads, and how that ends, and the window shows it."""
    with Whole(folder) as whole:
        one, other = Navigator(folder), Visitor(folder / "s", "other")
        heard = lambda: [a["to"] for a in other.heard() if a.get("changed") == "loading"]
        ends = lambda: [a for a in heard() if "done" in a]
        strip = lambda: [t["strip"] for line in Path(one.log.name).read_text().split("\n")[:-1] if "strip" in (t := json.loads(line))]
        said = lambda: sum(a.get("said") == "Ray shows p12." for a in other.heard())
        try:
            one.follows("star")
            whole.type("go p12 coast")
            until(lambda: ends() == [{"of": "p12", "done": "shows"}], "nobody hears that Ray shows")
            assert len(heard()) == 2 and heard()[0]["of"] == "p12" and heard()[0]["for"] < 300, heard()
            until(lambda: strip() == ["Ray is loading p12", ""], f"the strip: {strip()}")
            # Two changes in a row are one load that goes on.
            (folder / "slow").touch()
            whole.type("state star.mass .6 sun")
            until(lambda: len(heard()) == 3, "nobody hears that it loads again")
            whole.type("state star.mass .7 sun")
            late = Visitor(folder / "s", "late")
            now = until(lambda: late.heard(), "nothing for somebody who comes late")[0]["now"]["loading"]
            assert now["of"] == "p12" and "done" not in now, now
            until(lambda: len(ends()) == 2, "the second load does not end")
            assert len(heard()) == 5 and heard()[3]["for"] > 1500, f"two loads: {heard()}"
            (folder / "slow").unlink()
            # Ray refuses the scene, and shows the one before.
            (folder / "refuses").touch()
            shown = said()
            whole.type("undo")
            until(lambda: len(ends()) == 3, "a refused scene loads for ever")
            assert ends()[-1]["done"] == "refused" and said() == shown, ends()
            (folder / "refuses").unlink()
            until(lambda: strip()[-1] == "Ray did not open p12.", f"the strip: {strip()}")
            (folder / "dies").touch()
            whole.type("undo")
            until(lambda: len(ends()) == 4, "Ray has ended and still loads")
            until(lambda: strip()[-1] == "Ray has ended with code 3 while it was loading p12.", f"the strip: {strip()}")
        finally:
            one.close()
        # Without a window the line says it in words.
        (folder / "dies").unlink()
        whole.type("go p12 coast")
        until(lambda: len(ends()) == 5, "Ray does not start again")
        whole.type("state star.mass .6 sun")
        until(lambda: any("Ray loads it again." in str(a) for a in other.heard()), "nobody says that Ray loads")


def sky(folder):
    (folder / "launch").touch()
    """A Ray that can draw other bodies gets them, and a night of its own."""
    (folder / "sky").touch()
    (folder / "walks").touch()
    plate = folder / "plate.py"
    plate.write_text(f"""#!/usr/bin/env python3
import json, sys
bodies = [json.loads(line) for line in sys.stdin]
# Current Looks requests surface relief. Older adapters request a colour map.
if sys.argv[1] in ("--surface-map", "--map"):
    with open("{folder}/maps", "a") as f: print(*sys.argv[2:], *(b["id"] for b in bodies), file=f)
    # The adapter validates both format and dimensions before caching a plate.
    import struct, zlib
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    w = int(sys.argv[3])
    header = struct.pack(">IIBBBBB", w, w//2, 8, 0, 0, 0, 0)
    pixels = zlib.compress(bytes((w+1)*(w//2)))
    sys.stdout.buffer.write(bytes.fromhex("89504e470d0a1a0a") + chunk(b"IHDR", header) + chunk(b"IDAT", pixels) + chunk(b"IEND", b""))
""")
    plate.chmod(0o755)
    with Whole(folder, "--plate", plate) as whole:
        one = Visitor(folder / "s", "one")
        assert until(lambda: one.heard(), "silence")[0]["now"]["worlds"]["p4.m1"] == ["surface", "orbit", "night", "home"]
        scene = lambda: Path(whole.read("ray.args").splitlines()[-1]).read_text()
        whole.type("go p4.m1 surface")
        until(lambda: whole.read("ray.args"), "Ray does not start")
        day = scene()
        # CI also exercises the previous adapter, which only takes --can.
        help_text = subprocess.check_output([BODIES / "build/bin/looks", "--help"], text=True)
        assert ("(surface-gravity " in day) == ("--ray-forms" in help_text)
        assert "--walk" in whole.read("ray.args").splitlines(), "nobody can fly from the start"
        assert whole.read("ray.args").splitlines()[-3:-1] == ["--viewpoint", "surface"]
        assert '(distant "p4" ' in day and '(distant "p4.m1" ' not in day
        maps = lambda: [line.split() for line in whole.read("maps").splitlines()]
        assert [m[:2] for m in maps()] == [["p4", "2048"], ["p4.m2", "512"]] and maps()[0][2:] == ["star", "p4"], maps()
        directory = Path(whole.read("ray.args").splitlines()[-1]).parent
        face = directory / re.search(r'"p4" [^\n]*\(picture "(.*?)"\)', day)[1]
        assert struct.unpack(">II", face.read_bytes()[16:24]) == (2048, 1024) and re.search(r'"p6" [^\n]*\(color ', day), day[-3000:]
        stars = Path(whole.read("ray.args").splitlines()[-1]).with_name("sky.lights").read_text().splitlines()
        assert '(far-lights "sky.lights")' in day and len(stars) > 5000 and len(stars[1].split()) == 7
        until(lambda: '["viewpoint","surface"]\n' in whole.read("ray.in"), "no surface")
        assert "(bare 0.3500 0.3500 0.3500)" in day and "(sea " not in day and "(ice " not in day, "a moon of ice has a sea, or plants"
        whole.type("go p4.m1 orbit")  # the same hour, so the same scene
        until(lambda: '["viewpoint","orbit"]\n' in whole.read("ray.in"), "no orbit")
        assert '["scene"' not in whole.read("ray.in"), "the orbit loads another scene"
        whole.type("go p4.m1 night")
        other = until(lambda: [json.loads(line)[1] for line in whole.read("ray.in").splitlines() if line.startswith('["scene"')], "the night is no scene of its own")
        assert '["viewpoint","night"]' in until(lambda: '["viewpoint","night"]' in whole.read("ray.in") and whole.read("ray.in"), "no night")
        assert re.search(r"\(sun .*?\)\)?", Path(other[0]).read_text())[0] != re.search(r"\(sun .*?\)\)?", day)[0], "the sun stands where it stood"
        preview = one.heard()[0]["now"]["illumination"].get("p4.m1")
        if preview:
            until(lambda: any(e.get("changed") == "illumination" and e["to"].get("p4.m1") and
                              e["to"]["p4.m1"] != preview for e in one.heard()),
                  "night on the same body did not refresh the map")
        # A change keeps the night, and goes back to where one stood.
        whole.type("state star.mass 0.6 sun")
        until(lambda: whole.read("ray.in").count('["scene"') == 2, "the change does not reach Ray")
        assert len(maps()) == 4, "only a change of its own star or of the body draws a map anew"
        assert "at night" in " ".join(a.get("said", "") for a in one.heard())
        # A giant has one place, out in space.
        assert one.heard()[0]["now"]["worlds"]["p4"] == ["orbit"], one.heard()[0]["now"]["worlds"]
        whole.type("go p4 orbit")
        far = until(lambda: whole.read("ray.in").count('["scene"') == 3 and [json.loads(line)[1] for line in whole.read("ray.in").splitlines() if line.startswith('["scene"')][-1], "one cannot go to a giant")
        assert '(distant "p4" ' in Path(far).read_text() and "(viewpoint coast" not in Path(far).read_text()
        until(lambda: any("p4 from space, 200,000 km" in a.get("said", "") for a in one.heard()), "nobody says where one is")
        until(lambda: '["viewpoint","orbit"]' in whole.read("ray.in").split('["scene"')[-1], "the camera does not go there")
        whole.type("go p4 coast")
        until(lambda: any("coast" in a.get("refused", "") for a in one.heard()), "a giant has a coast")


def killed(folder):
    with Whole(folder, "--navigator", "--scene", "continents") as whole:
        until(lambda: whole.pids("ray") and whole.pids("window"), "the two did not start")
        whole.run.kill()
        whole.run.wait(10)
        until(lambda: not any(alive(p) for p in whole.pids("ray") + whole.pids("window")), "windows outlive a killed parent")


def in_a_terminal(pictures):
    pid, screen = pty.fork()
    if not pid:
        os.environ.update(TERM="xterm", NO_COLOR="" if pictures else "1")
        os.execv(BUILD / "ray_line", line())
    os.set_blocking(screen, False)
    seen = b""

    def look():
        nonlocal seen
        try:
            seen += os.read(screen, 1 << 16)
        except BlockingIOError:
            pass

    def shows(text, what):
        nonlocal seen
        until(lambda: look() or text in seen, what)
        seen = seen[seen.index(text) + len(text):]

    fcntl.ioctl(screen, termios.TIOCSWINSZ, struct.pack("HHHH", 50, 150, 1500, 1000))
    shows(b"\x1b[c", "it does not ask what the terminal can")
    os.write(screen, (b"\x1b_Gi=31;OK\x1b\\" if pictures else b"") + b"\x1b[?62;c")
    shows(b"ype a command", "no prompt")
    os.write(screen, b"snapshot p4\r")
    if pictures:
        shows(b"\x1b_Ga=T,f=100", "no picture")
        until(lambda: look() or b"m=0;" in seen and b"\x1b\\" in seen[seen.index(b"m=0;"):], "the picture does not end")
        whole = seen[:seen.index(b"\x1b\\", seen.index(b"m=0;"))]
        parts = [part.split(b";", 1)[1] for part in whole.split(b"\x1b\\")]
        picture = base64.b64decode(b"".join(parts))
        assert picture[:4] == b"\x89PNG" and struct.unpack(">I", picture[16:20])[0] == 1500, "the picture is not as wide as the terminal"
        shows(b"ype a command", "no prompt after a picture")
    else:
        shows(b"-dark.png", "no file for a terminal without pictures")
    os.write(screen, b"at p4.m\t")
    shows(b"p4.m1", "Tab shows no names")
    os.write(screen, b"1\r")
    shows(b"> at p4.m1\r\n", "the line is not run")
    os.write(screen, b"cd ..\r")
    shows(b"> cd ..\r\n", "it does not show what was typed")
    until(lambda: look() or b"p4 > " in seen, "the prompt does not say where one is")
    assert (b"\x1b[36mp4 > " in seen) == pictures, "the prompt ignores NO_COLOR"
    shows(b"p4 > ", "no context")
    os.write(screen, b"\x0c")
    shows(b"\x1b[H\x1b[2J", "Ctrl+L does not empty the terminal")
    shows(b"p4 > ", "no prompt after that")
    # An answer is short here, and says how one gets all of it.
    os.write(screen, b"state star.mass 0.6 sun\r")
    shows(b"star G to K", "no summary")
    shows(b"more   show 4", "it does not say how to see the rest")
    assert b"-> K" not in seen, "the whole answer stands there as well"
    os.write(screen, b"show 4\r")
    shows(b"luminosity", "show does not show the values")
    os.write(screen, b"undo\r")
    shows(b"star K to G", "undo has no summary")
    os.write(screen, b"state\r")
    shows(b"state which body?", "no question")
    os.write(screen, b"\x1b")
    shows(b"nothing changed", "Escape does not end the question")
    os.write(screen, b"quit\r")
    shows(b"quit yes", "quit needs explicit confirmation")
    os.write(screen, b"state\r")
    shows(b"state which body?", "no question after quit")
    os.write(screen, b"p12\x03")
    shows(b"nothing changed", "Ctrl+C does not cancel the question")
    os.write(screen, b"quit yes\r")
    assert os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1]) == 0
    os.close(screen)


def session_output(folder):
    log = folder / "events.jsonl"
    run = subprocess.run(line("--log", log), input="at p4\nlist nothing\n", text=True, capture_output=True, timeout=20)
    assert run.returncode == 1 and "no list of nothing" in run.stderr, run.stderr
    assert "no list of nothing" not in run.stdout and "p4" in run.stdout, run.stdout
    events = [json.loads(row) for row in log.read_text().splitlines()]
    assert "p4" in changed(events, "at") and "no list of nothing" in all_of(events, "refused")[-1]
    other = folder / "other.jsonl"
    assert script("at p12\n", "--log", other) == [json.loads(row) for row in other.read_text().splitlines()]


def spectral_profiles(folder):
    files = folder / "mappings"
    files.mkdir()
    (files / "manual.mapping").write_text(
        '(mapping manual "Manual" (band (at 720) (width 30) (falloff 5) (to 600)))')
    (files / "broken.mapping").write_text('(mapping broken')
    (files / "ranges.mapping").write_text(
        '(mapping reverse "Reverse" (range (from 700 1000) (to 640 450)))\n'
        '(mapping partial "Partial" (range (from 700 1000) (to 480 640)))\n'
        '(mapping outside "Outside" (range (from 700 2600) (to 450 640)))')
    events = script("""set mapping vegetation
mapping copy vegetation forest
mapping forest band 1 at 860
mapping save forest
mapping forest band 1 at 870
set mapping manual
set mapping near-infrared
set mapping reverse
set mapping partial
set mapping outside
set mapping eye
""", "--settings", folder)
    saved = changed(events, "spectralProfile")
    assert [m["name"] for m in saved] == ["eye", "vegetation", "forest", "manual",
                                          "near-infrared", "reverse", "partial", "outside", "eye"], saved
    assert [m["name"] for m in saved if "emissionWavelengthNm" in m] == ["near-infrared", "reverse"]
    for m, start, width in ((saved[4], 450, 190), (saved[5], 640, -190)):
        assert all(abs(nm - (700 + 300 * (display - start) / width)) < 1e-8
                   for nm, display in zip(m["emissionWavelengthNm"], (610, 549, 465), strict=True))
    assert saved[2]["bands"][0]["at"] == 860 and saved[3]["bands"][0]["at"] == 720
    assert all("file" not in m and "unsaved" not in m for m in saved)
    assert "broken" not in [m["name"] for m in changed(events, "mappings")[-1]]


def session_tools(folder):
    """Tools share script completion, live session snapshots and cancellation."""
    runner = folder / "trusted.py"
    runner.write_text("""import json, subprocess, sys, time
from pathlib import Path
root = Path(__file__).parent
assert sys.flags.isolated
if sys.argv[1:] == ["--list"]:
    print(json.dumps(dict(tools=[dict(name="inspect", usage="inspect MODE", summary="Test a sample.")])))
    sys.exit()
assert sys.argv[1:] == ["--run"]
data = json.load(sys.stdin)
assert data["name"] == "inspect"
with (root / "calls").open("a") as log: print(json.dumps(data), file=log)
mode = data["args"][0]
if mode == "fail":
    print("private stderr", file=sys.stderr)
    print(json.dumps(dict(error="Missing data.")))
    sys.exit(1)
if mode == "large":
    print("x"*70000)
    sys.exit()
if mode == "hold":
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(15)"])
    (root / "child").write_text(str(child.pid))
    child.wait()
if mode == "wait":
    while not (root / "release").exists(): time.sleep(.02)
print(json.dumps(dict(summary="Sampled.", details=dict(reports=["sample.html"], data="measurements.json"))))
""")
    assert "No tools registered." in all_of(script("tool\n"), "said")
    assert "Unregistered" in all_of(script("cache status\n", code=1), "refused")[0]
    assert "cache set limit 8GiB" in all_of(script("help cache\n"), "said")[0]
    bad = script("tool ../trusted\ntool python3\ntool inspect fail\ntool inspect large\n", "--tools", runner, code=1)
    refused = all_of(bad, "refused")
    assert len(refused) == 4 and all("Unregistered" in why for why in refused[:2])
    assert refused[2:] == ["Missing data.", "Tool response exceeds 64 KiB."] and "private stderr" not in str(bad)
    assert len((folder / "calls").read_text().splitlines()) == 2
    (folder / "tool-pose").touch()
    (folder / "check.splat").write_text("mode async\ngo p12 coast\ntool inspect wait 42 -3\nat p4\n")
    (folder / "cancel.splat").write_text("mode async\ntool inspect hold\nat p8\n")
    with Whole(folder, "--tools", runner, "--programs", folder) as whole:
        visitor = Visitor(folder / "s", "tester")
        visitor.send("tool")
        visitor.send("\ttool ins")
        until(lambda: "tool inspect" in all_of(visitor.heard(), "completed"), "no tool completion")
        assert "tool inspect MODE  Test a sample." in all_of(visitor.heard(), "said")
        assert all_of(visitor.heard(), "entry")[-1]["details"]["tools"] == [
            dict(name="inspect", usage="inspect MODE", summary="Test a sample.")]
        visitor.send("run check")
        until(lambda: len(whole.read("calls").splitlines()) == 3, "tool did not run")
        call = json.loads(whole.read("calls").splitlines()[-1])
        assert call["args"] == ["wait","42","-3"]
        assert call["session"]["body"] == "p12" and call["session"]["pose"]["position"] == [11,12,13]
        visitor.send("help tool inspect")
        until(lambda: all_of(visitor.heard(), "said").count("tool inspect MODE  Test a sample.") == 2, "help blocked", 3)
        assert "p4" not in changed(visitor.heard(), "at")
        (folder / "release").touch()
        until(lambda: all_of(visitor.heard(), "programDone"), "tool stalled")
        assert changed(visitor.heard(), "at")[-1] == "p4"
        result, = [e for e in all_of(visitor.heard(), "entry") if e.get("details", {}).get("reports") == ["sample.html"]]
        assert result["summary"] == "Sampled." and "sample.html" in whole.read("log")
        visitor.send("show " + str(result["id"]))
        until(lambda: sum("sample.html" in s and "measurements.json" in s for s in all_of(visitor.heard(), "said")) == 2,
              "report paths missing from show")
        visitor.send("run cancel")
        child = int(until(lambda: whole.read("child"), "no tool subprocess"))
        visitor.send("run stop")
        until(lambda: len(all_of(visitor.heard(), "programDone")) == 2 and not alive(child), "sampler still running", 3)
        assert "p8" not in changed(visitor.heard(), "at")


def programs(folder):
    def run(commands, text="", code=0, *extra):
        (folder / "trip.splat").write_text(commands)
        return script(text, "--programs", folder, "--run", "trip", *extra, code=code)

    commands = "at p4\nwait 20ms\nat p12\n"
    assert changed(run("mode sync\n"+commands, "at p1\n"), "at") == ["star", "p4", "p12", "p1"]
    assert changed(run("mode async\n"+commands, "at p1\n"), "at") == ["star", "p1", "p4", "p12"]
    stopped = run("mode async\nwait 60s\nat p12\n", "run status\nrun stop\n", 1)
    assert "Stopped." in all_of(stopped, "refused")[-1] and changed(stopped,"at")==["star"]
    done = run("defer at p1\ndefer at p4\nwait ready\nwait idle\nat p12\n", "", 0, "--exit-after")
    assert changed(done, "at")==["star", "p12", "p4", "p1"]
    bad = run("defer at p4\nunknown-command\nat p12\n", "", 1, "--exit-after")
    assert changed(bad, "at")==["star", "p4"]
    for bad in ("at p4\nwait -2s", "at p4\nquit yes", "run trip"):
        assert changed(run(bad, "", 1), "at")==["star"]
    (folder/"alias.splat").symlink_to(folder/"trip.splat")
    for name in ("alias", "../trip", "missing"):
        assert all_of(script("run "+name+"\n", "--programs", folder, code=1), "refused")


def logs(folder):
    from unittest.mock import patch
    with patch.dict(os.environ, SPLATIVERSE_OUTPUT=str(folder)):
        path = folder / "logs" / "flight.log"
        events = script("log level debug\nlog file flight info session\nat p12\nlog console off\nat star\nlog off\nat p12\n")
        live = all_of(events, "diagnostic")
        assert "[debug] [session] Command at" in live and "[info] [session] Selected p12" in live, live
        assert not any("Selected star" in line for line in live), live
        lines = path.read_text().splitlines()
        assert len(lines) == 2 and lines[0].endswith("Selected p12") and lines[1].endswith("Selected star"), lines
        events = script("log file flight info session\nlog console on shaders\nat p12\nlog file off\n")
        assert not all_of(events, "diagnostic")
        assert path.read_text().splitlines()[:2] == lines and len(path.read_text().splitlines()) == 3
        (folder / "logs" / "alias.log").symlink_to(path)
        errors = script("log level error\nlog file ../escape\nlog file alias\nlog level bogus\nlog console on bogus\n", code=1)
        assert len(all_of(errors, "refused")) == len(all_of(errors, "diagnostic")) == 4
        assert not (folder / "escape.log").exists()


def main():
    with tempfile.TemporaryDirectory() as folder:
        session_output(Path(folder))
    typed_values()
    statements()
    by_text()
    nearby_search()
    saved_search()
    startup_pin()
    without_the_others()
    names_from_here()
    names_from_unix()
    from_here_down()
    in_a_terminal(True)
    in_a_terminal(False)
    standpoints()
    for part in (logs, spectral_profiles, programs, session_tools, by_socket, replaced_source, observing, scenes_by_name, completes, lists, entries, startup, providers, slow_export, with_windows, two_navigators, loading, light, orbits, sizes, surfaces, crossing, survey, flights, anywhere, draws_what_is_missing, sky, killed):
        with tempfile.TemporaryDirectory() as folder:
            part(Path(folder))
    print("The command line works by text, over its socket, in a terminal and with windows that show what it says.")


if __name__ == "__main__":
    main()
