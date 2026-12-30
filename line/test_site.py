"""A selected site belongs to the browsed host. Only a travel command moves Ray."""
from hashlib import sha256
import base64
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory

from test import BODIES, KEPT, Visitor, Whole, all_of, changed, script, until


def sites(events):
    return [d["site"] for e in all_of(events, "entry") if "site" in (d := e.get("details", {}))]


def point(report):
    return report["sample"]["targets"][0]


os.environ.pop("SPLATIVERSE_TERRAIN_PROBE", None)
commands = ("site p12 31.1234567 N 14 W\nsite p12 1 2 within 100\nstate p12.sea 0\nsite p12 0 0\n"
            "seed 10\nsite p13 -12.25 29.5\nseed 685713\nsite p2 1 2\n")
events = script(commands)
coast, area, edited, ice, unknown = sites(events)
assert coast["host"] == "home" and coast["body"] == "p12"
assert coast["frame"]["latitude"] == 31.1234567 and coast["frame"]["longitude"] == -14
assert coast["frame"]["height"] == coast["sample"]["radius"] == 0
assert coast["sample"]["seconds"] == coast["clock"]["seconds"] == 0
assert "shoreline" in point(coast)["bodies.sea-covered"]["none"]
assert coast["properties"]["sea-phase"]["value"] == "liquid"
home = sha256(b"system:" + KEPT.read_bytes()).hexdigest()
assert all(s["sample"]["reality"] == home for s in (coast, area, edited))
assert coast["sample"]["revision"] == area["sample"]["revision"] != edited["sample"]["revision"]
assert coast["sample"]["resolutionM"] is None
for selected in (coast, area):
    assert selected["anchorStatus"] == "confirmed"
    assert selected["sample"]["anchor"] == dict(latitudeDeg=selected["frame"]["latitude"],
                                               longitudeDeg=selected["frame"]["longitude"], heightM=0)
east, west = sites(script("site p12 27.697865396337683 +180\nsite p12 -66.25 -180 within 100\n"))
assert east["sample"]["anchor"] == dict(latitudeDeg=27.697865396337683, longitudeDeg=180, heightM=0)
assert west["sample"]["anchor"] == dict(latitudeDeg=-66.25, longitudeDeg=-180, heightM=0)
assert area["sample"]["radius"] == 100 and area["sample"]["resolutionM"] == 2
assert point(area)["bodies.gravity"]["status"] == "unsupported"
assert "ray.terrain.wet-share" not in point(area)
assert any("No shoreline provider" in e.get("details", {}).get("text", "") for e in all_of(events, "entry"))
assert point(edited)["bodies.sea-covered"]["value"] == 0
assert point(ice)["bodies.sea-density"]["unit"] == "kg/m3"
assert point(ice)["bodies.sea-phase"]["value"] == "solid"
assert point(ice)["bodies.sea-tension"]["value"] is None
assert "methane" in point(unknown)["bodies.sea-covered"]["none"]
assert coast["mapCell"]["layer"] == "climate"
assert (coast["mapCell"]["column"], coast["mapCell"]["row"]) == (332, 242)
assert area["mapCell"]["status"] == "available" and "centre only" in area["mapCell"]["validity"]
assert ice["mapCell"]["words"] == "frozen sea" and ice["mapCell"]["color"] == "#baddeb"
assert unknown["mapCell"]["status"] == "missing" and unknown["mapCell"]["none"]
relief, = sites(script("seed 406\nsite p1.m1 0 105\n"))
assert relief["mapCell"]["layer"] == "relief" and relief["mapCell"]["words"].endswith(" m")
missing, = sites(script("site p12 31.1234567 N 14 W\n", "--regions", "/nowhere/regions"))
assert missing["mapCell"]["status"] == "missing" and missing["sample"] == coast["sample"]

# A selected map requests the sampler's own schema. Replies (even negative
# ones) are cached across clients. Delay the probe until navigation succeeds.
covered, share = "ray.terrain.sea-covered", "ray.terrain.wet-share"
for names, supported in (([], False), ([covered], False), ([share], False), ([covered, share], True)):
    with TemporaryDirectory() as directory:
        folder = Path(directory)
        provider = folder / "sample"
        provider.write_text(f"""#!/usr/bin/env python3
import json, sys, time
from pathlib import Path
assert sys.argv[1:] == ["--schema"]
with Path(__file__).with_name("calls").open("a") as log: print("probe", file=log)
while not Path(__file__).with_name("release").exists(): time.sleep(.01)
print(json.dumps(dict(providers=[dict(name=n) for n in {names!r}])))
""")
        provider.chmod(0o700)
        with Whole(folder, "--sampler", provider) as host:
            client = Visitor(folder / "s", "navigator")
            initial = until(lambda: client.heard(), "no session")[0]["now"]
            assert "canSampleShore" not in initial and not host.read("calls")
            client.send("@site-capabilities\n@site-capabilities")
            until(lambda: host.read("calls"), "no schema request")
            client.send("at p12")
            until(lambda: "p12" in changed(client.heard(), "at"), "probe blocked navigation")
            assert not changed(client.heard(), "canSampleShore")
            (folder / "release").touch()
            assert until(lambda: changed(client.heard(), "canSampleShore"), "no capability") == [supported]
            client.send("@site-capabilities")
            other = Visitor(folder / "s", "observer")
            assert until(lambda: other.heard(), "no snapshot")[0]["now"]["canSampleShore"] is supported
            assert host.read("calls").splitlines() == ["probe"]

# Read the bytes supplied to Ray at the explicit zero epoch. A new location
# or footprint in the same catalogue should reuse this chart.
with TemporaryDirectory() as directory:
    folder = Path(directory)
    for name in ("sky", "epoch", "overlay"):
        (folder / name).touch()
    regions = folder / "regions"
    regions.write_text(f"""#!/usr/bin/env python3
import os, sys
with open({str(folder / "calls")!r}, "a") as stream: print(sys.argv[1], file=stream)
os.execv({str(BODIES / "build/bin/regions")!r}, sys.argv)
""")
    regions.chmod(0o700)
    with Whole(folder, "--regions", regions) as host:
        client = Visitor(folder / "s", "one")
        client.send("clock set 0")
        client.send("go p12 orbit")
        until(lambda: '["viewpoint","orbit"]' in host.read("ray.in"), "no home orbit")
        scene = host.read("ray.args").splitlines()[-1]
        overlay = json.loads(Path(scene + ".standpoint.json").read_text())
        raster = overlay["regions"]
        indices = base64.b64decode(raster["indices"])
        for command in ("site p12 31.1234567 N 14 W", "site p12 90 180 within 100"):
            client.send(command)
        until(lambda: len(sites(client.heard())) == 2, "no site pair")
        assert host.read("calls").splitlines() == ["p12"]
        for site in sites(client.heard()):
            cell = site["mapCell"]
            assert overlay["body"] == site["body"] and overlay["layer"] == cell["layer"]
            assert overlay["epochSeconds"] == site["clock"]["seconds"] == 0
            assert (cell["width"], cell["height"]) == (raster["width"], raster["height"]) == (720, 360)
            index = indices[cell["column"] + cell["row"] * raster["width"]]
            assert index == cell["index"] and raster["palette"][index] == cell["color"]
            assert raster["classes"][index] == {key: cell[key] for key in ("letters", "words", "color")}
        assert (cell["column"], cell["row"]) == (719, 359)

# A global datum can be inspected without creating a geographic sample.
events = script("seed 278\nclock set 36000\nsite p7 column\n"
                "state p7.level-pressure 100000 Pa\nsite p7 column\n"
                "state p7.level-radius 64000000 m\nsite p7 column\n"
                "state p7.level-temperature-min 240 K\nstate p7.level-temperature-max 250 K\n"
                "state p7.level-water-fraction-min 0\nstate p7.level-water-fraction-max 0.002\n"
                "site p7 column\n")
columns = [e["details"]["column"] for e in all_of(events, "entry")
           if "column" in e.get("details", {})]
assert len(columns) == 4 and not sites(events)
assert len({c["revision"] for c in columns}) == 4
assert len({c["reality"] for c in columns}) == 1
envelope = columns[0]["envelope"]
assert set(envelope) == {"bodies.envelope-" + name for name in
                         ("level", "radius", "rotation", "latitude", "beta", "wind", "jet-spacing")}
wind = envelope["bodies.envelope-wind"]
spacing = envelope["bodies.envelope-jet-spacing"]
assert wind["origin"] == "drawn" and wind["unit"] == "m/s" and wind["value"] > 0
assert spacing["status"] == "available" and spacing["unit"] == "m" and spacing["value"] > 0
assert spacing["provider"] == "bodies.envelope-jet-spacing" and spacing["revision"] and spacing["method"]
for column in columns:
    assert column["frame"] == "p7" and column["seconds"] == 36000
    assert "anchor" not in column and "mapCell" not in column
    assert column["envelope"] == envelope and envelope.keys().isdisjoint(column["fields"])
for column in columns[:2]:
    assert column["fields"]["bodies.column-pressure"]["status"] == "unknown"
assert columns[2]["fields"]["bodies.column-temperature"]["status"] == "unknown"
fields = columns[-1]["fields"]
assert fields["bodies.column-pressure"]["value"] == 100000
assert fields["bodies.column-temperature"]["value"] == [240, 250]
assert fields["bodies.column-water-fraction"]["value"] == [0, 0.002]
assert fields["bodies.column-water-pressure"]["value"] == [0, 200]
ratio = fields["bodies.column-ice-ratio"]["value"]
assert ratio[0] == 0 and 7.33 < ratio[1] < 7.34
bad = script("site p4 column within 100\n", code=1)
assert "site BODY column" in next(iter(all_of(bad, "refused")))

# A directed query keeps the global estimate. A zero eddy speed is a
# valid input even when the provider cannot resolve a jet spacing.
events = script("seed 278\nclock set 36000\nsite p7 column 0 0\n"
                "state p7.envelope-wind 0 m/s\nsite p7 column\nsite p2 column\nsite p1 column\n")
directed, still, unresolved, ground = [d for e in all_of(events, "entry")
                                      if "column" in (d := e.get("details", {}))]
assert directed["column"]["envelope"] == envelope
assert "Global envelope at the bulk radius" in directed["text"]
assert directed["text"].count(wind["validity"]) == 1 and wind["note"] in directed["text"]
assert "RMS eddy speed · " in directed["text"] and " · drawn" in directed["text"]
assert spacing["note"] in directed["text"] and directed["text"].startswith("Pressure · unknown")
assert still["column"]["envelope"]["bodies.envelope-wind"]["value"] == 0
assert "RMS eddy speed · 0 m/s · stated" in still["text"]
for details in (still, unresolved):
    missing = details["column"]["envelope"]["bodies.envelope-jet-spacing"]
    assert missing["status"] == "unknown" and missing["value"] is None
    assert "Jet spacing · unknown · " + missing["none"] in details["text"]
assert all(f["status"] == "inapplicable" and f["none"] for f in ground["column"]["envelope"].values())
assert "Global envelope" not in ground["text"]
for details in (directed, still, unresolved, ground):
    assert any(line.endswith(details["text"]) for line in all_of(events, "said"))

# The sampler can supply a subset of observations. Only the selected
# target can confirm them, even when the reply has a stale top-level group.
with TemporaryDirectory() as directory:
    provider = Path(directory) / "sample"
    provider.write_text(f"""#!/usr/bin/env python3
import json, subprocess, sys
reply = json.loads(subprocess.check_output([{str(BODIES / "build/bin/sample")!r}, *sys.argv[1:]]))
target = reply["targets"][0]
wind = target["bodies.envelope-wind"]
reply["envelope"] = {{"stale": True}}
for key in list(target):
    if key.startswith("bodies.envelope-"): del target[key]
epoch = reply["seconds"]
if epoch:
    if epoch == 2: wind["unit"] = "km/h"
    if epoch == 3: wind["value"] = -1
    if epoch == 4: wind.update(status="unknown", none="missing source")
    if epoch == 5: del wind["validity"]
    target["bodies.envelope-wind"] = wind
print(json.dumps(reply))
""")
    provider.chmod(0o700)
    events = script("seed 278\n" + "".join(f"clock set {i}\nsite p7 column\n" for i in range(6)),
                    "--sampler", provider, code=1)
    legacy, partial = [d for e in all_of(events, "entry") if "column" in (d := e.get("details", {}))]
    assert "envelope" not in legacy["column"] and "Global envelope" not in legacy["text"]
    assert partial["column"]["envelope"] == {"bodies.envelope-wind": wind}
    refused = all_of(events, "refused")
    assert len(refused) == 4 and all("bodies.envelope-wind" in error for error in refused)


# Vary one optional observation by epoch. Start with no pressure, then
# simulate a legacy provider and a provider with an explicit unknown.
def column_cases(directory, key, label, good, bad, directions=None, *, quiet_unknown=False, show_reason=False):
    provider = Path(directory) / "sample"
    directions = directions or {}
    regional = [i for i, suffix in directions.items() if suffix == " zones"]
    provider.with_suffix(".json").write_text(json.dumps(good + bad))
    provider.write_text(f"""#!/usr/bin/env python3
import json, subprocess, sys
from pathlib import Path
args = sys.argv[1:]
zones = args[0] == "--with=regional-ice"
if zones: args.pop(0)
assert "--with=regional-ice" not in args
reply = json.loads(subprocess.check_output([{str(BODIES / "build/bin/sample")!r}, *args]))
assert zones == (reply["seconds"] in {regional!r})
fact = json.loads(Path(__file__).with_suffix(".json").read_text())[int(reply["seconds"])]
target = reply["targets"][0]
for name in list(target):
    if name.startswith("bodies.envelope-"): del target[name]
target.pop("bodies.column-molar-mass", None)
target.pop("bodies.column-dry-exponent", None)
target.pop("bodies.column-ice-lift", None)
target.pop("bodies.column-ice-stock", None)
target.pop("bodies.column-ice-supply", None)
target.pop("bodies.column-ice-optics", None)
target.pop("bodies.column-ice-sheet", None)
target.pop("bodies.column-seasonal-ice", None)
target.pop("bodies.column-epoch-ice", None)
target.pop("bodies.column-band-ice", None)
target.pop("bodies.column-haze", None)
if fact is not None: target[{key!r}] = fact
print(json.dumps(reply))
""")
    provider.chmod(0o700)
    def query(i):
        return f"clock set {i}\nsite p7 column{directions.get(i, '')}\n"
    events = script("seed 278\n" + query(0)
                    + "state p7.level-pressure 100000 Pa\nstate p7.level-radius 64000000 m\n"
                    + "".join(query(i) for i in range(1, len(good + bad))),
                    "--sampler", provider, code=1)
    # Navigator opens the same report the terminal prints.
    entries = [e for e in all_of(events, "entry") if "column" in e.get("details", {})]
    said = all_of(events, "said")
    assert all(e["open"] and e["summary"] + "\n" + e["details"]["text"] in said for e in entries)
    results = [e["details"] for e in entries]
    assert all("envelope" not in d["column"] and "Global envelope" not in d["text"] for d in results)
    assert [d["column"]["fields"].get(key) for d in results] == good, (len(results), len(good), all_of(events, "refused"))
    assert len(results[0]["text"].splitlines()) == (2 if 0 in directions or show_reason else 1)
    assert key not in results[1]["column"]["fields"] and (not label or label not in results[1]["text"])
    if quiet_unknown:
        assert results[2]["text"] == results[1]["text"]
    elif show_reason:
        for i in (0, 2):
            assert results[i]["text"].endswith(label + " · unknown · " + good[i]["none"])
    elif label:
        assert results[2]["text"].endswith(label + " · unknown")
    else:
        assert all(r["text"] == results[1]["text"] for r in results[2:])
    refused = all_of(events, "refused")
    assert len(refused) == len(bad) and all(key in why for why in refused), (
        len(refused), len(bad), [why for why in refused if key not in why])
    if 0 in directions and 0 not in regional:
        assert results[0]["text"].splitlines()[-1] == results[3]["text"].splitlines()[-1]
    return results[1]["text"].splitlines(), results[3:]


# A reader can copy the generated value into a stated control without
# rounding it. The provider supplies the origin and limits of each reading.
def check_dry_gas(field, label, unit, value):
    unknown = dict(status="unknown", unit=unit, value=None, none="No supported dry mixture")
    derived = dict(status="available", unit=unit, value=value,
                   origin="follows", validity="Initial dry mixture")
    stated = dict(derived, origin="stated", validity="Supplied at this level")
    vacuum = dict(unknown, status="inapplicable", none="No retained gas")
    good = [dict(unknown, none="No pressure reference"), None, unknown, derived, stated, vacuum]
    bad = [dict(derived, unit="kg/mol"), dict(derived, value=0), dict(stated, value=-1),
           dict(derived, value=str(value)), dict(derived, origin="drawn"), dict(stated, validity=" "),
           dict(derived, none="Missing"), dict(unknown, origin="follows"), dict(unknown, none=" "),
           dict(unknown, value=value), dict(unknown, unit="Pa")]
    if field == "dry-exponent":
        bad.extend([dict(derived, value=1), dict(stated, value=1.01), dict(stated, value=True)])
    for key in ("origin", "validity", "unit"):
        bad.append({k: v for k, v in derived.items() if k != key})
    with TemporaryDirectory() as directory:
        base, results = column_cases(directory, "bodies.column-" + field, label, good, bad,
                                     {4: " 20 30"}, show_reason=True)
    reading = f"{value} {unit}".strip()
    for result, line in zip(results, [f"{reading} · derived · Initial dry mixture",
                                      f"{reading} · stated · Supplied at this level",
                                      "inapplicable · No retained gas"], strict=True):
        assert result["text"].splitlines() == base + [label + " · " + line]


check_dry_gas("molar-mass", "Dry gas molar mass", "g/mol", 28.013456789)
check_dry_gas("dry-exponent", "Dry gas exponent", "", 0.2857142857142857)


# An independent haze observation requires neither an ice profile nor a
# geographical anchor. A missing provider, an unknown depth and zero differ.
with TemporaryDirectory() as directory:
    unknown = dict(status="unknown", unit="", value=None, none="Need a haze fraction")
    clear = dict(status="available", unit="", value=0)
    haze = dict(referenceM=64000000, bodyRadiusM=63900000, baseM=1000, topM=2000,
                fraction=.0001, massKgM2=.01, extinctionM2Kg=16, albedo=[0, .1, 1])
    layer = dict(clear, value=.16, haze=haze)
    good = [unknown, None, unknown, unknown, clear, layer, dict(layer, haze=dict(haze, baseM=0))]
    bad = [dict(unknown, none=" "), dict(unknown, haze=haze), dict(clear, haze=haze),
           dict(clear, value=.1), dict(clear, value=-.1), dict(layer, unit="Pa"), dict(layer, none="Bad")]
    for key in haze:
        bad.append(dict(layer, haze={k: v for k, v in haze.items() if k != key}))
    for change in (dict(referenceM=0), dict(bodyRadiusM=-1), dict(fraction=1.01), dict(fraction=0),
                   dict(baseM=-10), dict(topM=1000), dict(baseM=3000), dict(massKgM2="1"),
                   dict(extinctionM2Kg=0), dict(albedo=[0, 0]), dict(albedo=[1, 1.01, 0]),
                   dict(albedo=[0, -.1, 1]), dict(albedo=[1, 1, "1"])):
        bad.append(dict(layer, haze=dict(haze, **change)))
    label = "Haze optical depth"
    base, results = column_cases(directory, "bodies.column-haze", label, good, bad,
                                 {0: " 0 0", 3: " 0 0", 6: " 80 0"}, quiet_unknown=True)
    for result, value in zip(results, ["unknown · Need a haze fraction", "0",
                                       "0.16 · 1000 to 2000 m above reference",
                                       "0.16 · 0 to 2000 m above reference"], strict=True):
        assert result["text"].splitlines() == base + [label + " · " + value]


# Vary just the optional lift observation. Navigator preserves the provider's
# classification and evidence, even with only one line of human-readable text.
with TemporaryDirectory() as directory:
    key = "bodies.column-ice-lift"
    levels = [dict(pressurePa=100000 - 6250*i, riseM=[90*i, 100*i],
                   temperatureK=[240-i, 250-i], iceRatio=[0, 2]) for i in range(9)]
    lift = dict(status="available", unit="", value="possible", levels=levels, validity="Trial")
    unknown = dict(status="unknown", unit="", value=None, none="Need a reference")
    states = ["dry", "below", "possible", "above"]
    ratios = [[0, 0], [0, 0.5], [0, 2], [1.1, 2]]
    good = [unknown, None, unknown] + [
        dict(lift, value=state, levels=[dict(row, iceRatio=ratio) for row in levels])
        for state, ratio in zip(states, ratios, strict=True)]
    bad = [dict(lift, unit="Pa"), dict(lift, value="cloud"), dict(unknown, none=""), dict(unknown, levels=levels),
           dict(lift, levels=levels[:-1]), dict(lift, levels=levels + [levels[-1]])]
    bad.append(dict(lift, levels=[dict(levels[0], riseM=[0, 1])] + levels[1:]))
    for change in (dict(riseM=[1, 2]), dict(pressurePa=0), dict(pressurePa=levels[3]["pressurePa"]),
                   dict(riseM=[-1, 50]), dict(riseM=[50]), dict(temperatureK=[0, 200]),
                   dict(temperatureK=[200, 199]), dict(iceRatio=[-1, 1]), dict(iceRatio=[0, "1"])):
        bad.append(dict(lift, levels=levels[:4] + [dict(levels[4], **change)] + levels[5:]))
    base, results = column_cases(directory, key, "Ice saturation on lift", good, bad)
    for result, state in zip(results, states, strict=True):
        assert result["text"].splitlines() == base + [
            f"Ice saturation on lift · {state} · top 720 to 800 m above reference at 50000 Pa"]

with TemporaryDirectory() as directory:
    dry = dict(waterKgM2=0, vapourKgM2=0, iceKgM2=0, topK=205, startK=250, startMoleFraction=0)
    wet = dict(waterKgM2=0.03, vapourKgM2=0.01, iceKgM2=0.02, topK=202, startK=240, startMoleFraction=0.002)
    stock = dict(status="available", unit="kg/m2", value=[0, 0.02], cases=[dry, wet], validity="Trial")
    unknown = dict(status="unknown", unit="kg/m2", value=None, none="Need a reference")
    good = [unknown, None, unknown, stock, dict(stock, value=[0, 0], cases=[dry, dry]),
            dict(stock, cases=[dry, dict(wet, iceKgM2=0.020000000001)])]
    bad = [dict(stock, unit="kg"), dict(stock, value=[-1, 0.02]), dict(stock, value=[0.02, 0]),
           dict(stock, cases=[dry]), dict(stock, cases=[wet, dry]), dict(unknown, cases=[]),
           dict(stock, cases=[dict(dry, waterKgM2=1e-15), wet])]
    for change in (dict(topK=0), dict(startK=-1), dict(startMoleFraction=1.1), dict(waterKgM2="0.03"),
                   dict(vapourKgM2=-1), dict(iceKgM2=None), dict(waterKgM2=0.03000000001),
                   dict(iceKgM2=0.02000000001, waterKgM2=0.03000000001)):
        bad.append(dict(stock, cases=[dry, dict(wet, **change)]))
    profile = [dict(pressurePa=100000-6250*i, riseM=100*i, temperatureK=245-5*i,
                    iceMassFraction=0, iceKgM2=0) for i in range(9)]
    cold = dict(wet, levels=profile[:-1]+[dict(profile[-1], temperatureK=202, iceMassFraction=.001, iceKgM2=.02)])
    warm = dict(dry, levels=profile)
    good.append(dict(stock, revision="2", cases=[warm, cold]))
    bad += [dict(stock, revision="2"), dict(stock, cases=[dry, cold]),
            dict(stock, cases=[warm, dict(cold, levels=profile)])]
    for change in (dict(pressurePa=60000), dict(riseM=700), dict(temperatureK=210),
                   dict(iceMassFraction=1.2), dict(iceMassFraction=0), dict(iceKgM2=.01)):
        altered = cold["levels"][:-1]+[dict(cold["levels"][-1], **change)]
        bad.append(dict(stock, cases=[warm, dict(cold, levels=altered)]))
    base, results = column_cases(directory, "bodies.column-ice-stock", "Suspended ice estimate", good, bad)
    for result, high in zip(results, [0.02, 0, 0.02, 0.02], strict=True):
        assert result["text"].splitlines() == base + [f"Suspended ice estimate · 0 to {high} kg/m2"]

    # A selected seasonal band can supply the layer even without a main
    # pressure reference. Both sources keep the complete adjusted parcel.
    parcel = dict(cold, centroidM=800)
    common = dict(status="available", unit="kg/m2", value=.02, referenceM=6100000, parcel=parcel)
    supply = dict(common, source="bodies.column-ice-stock", otherIceKgM2=.03)
    band = dict(latitudeDeg=80, step=9, iceKgM2=.02)
    seasonal = dict(common, source="bodies.column-band-ice", band=band)
    clear = dict(supply, value=0, parcel=dict(warm, centroidM=0), otherIceKgM2=0)
    good = [seasonal, None, unknown, seasonal, supply, clear,
            dict(unknown, status="unsupported", none="Missing inventory")]
    bad = [dict(supply, unit="kg"), dict(supply, value=-1), dict(supply, value=True),
           dict(supply, value=.03), dict(supply, none="Rejected"), dict(supply, referenceM=0),
           dict(supply, source="unknown"), dict(supply, otherIceKgM2=.01), dict(supply, band=band),
           dict(seasonal, otherIceKgM2=0), dict(unknown, none=" ")]
    for key in ("source", "referenceM", "parcel", "otherIceKgM2"):
        bad.extend([{k: v for k, v in supply.items() if k != key}, {**unknown, key: supply[key]}])
    bad.append(dict(unknown, band=band))
    for change in (dict(centroidM=-1), dict(centroidM=None), dict(levels=[]), dict(waterKgM2=.01)):
        bad.append(dict(supply, parcel=dict(parcel, **change)))
    for change in (dict(latitudeDeg=95), dict(latitudeDeg=45), dict(step=24), dict(iceKgM2=0)):
        bad.append(dict(seasonal, band=dict(band, **change)))
    label = "Modelled ice supply"
    base, results = column_cases(directory, "bodies.column-ice-supply", label, good, bad,
                                 {0: " 0 0", 3: " 0 0", 6: " 80 0"})
    for result, value in zip(results, ["0.02 kg/m2 · source band 80° latitude · step 10/24",
                                       "0.02 kg/m2 · lower of two trials", "0 kg/m2 · lower of two trials",
                                       "unsupported · Missing inventory"], strict=True):
        assert result["text"].splitlines() == base + [label + " · " + value]

with TemporaryDirectory() as directory:
    unknown = dict(status="unknown", unit="", value=None, none="Need particle count", revision="1")
    clear = dict(status="available", unit="", value=0, validity="Complete loss")
    stated = dict(method="stated", retainedKgM2=.02, lostKgM2=0, extinctionM2Kg=2)
    spheres = dict(method="spheres", retainedKgM2=.01, lostKgM2=.01, extinctionM2Kg=16,
                   radiusM=.0001, particlesPerM2=2500000)
    trial = dict(status="available", unit="", value=.16, optics=spheres)
    good = [trial, None, unknown, trial, clear, dict(trial, value=.04, optics=stated),
            dict(trial, value=0, optics=dict(stated, extinctionM2Kg=0)),
            dict(unknown, status="inapplicable")]
    bad = [dict(trial, unit="m2/kg"), dict(trial, value=-1), dict(trial, value="0"),
           dict(trial, none="Rejected"), dict(clear, value=.1), dict(clear, optics=None),
           dict(unknown, optics=stated), dict(unknown, none=" "), dict(unknown, value=0),
           dict(trial, optics=dict(stated, radiusM=.1)), dict(trial, optics=dict(stated, particlesPerM2=1))]
    for key in spheres:
        bad.append(dict(trial, optics={k: v for k, v in spheres.items() if k != key}))
    for change in (dict(method="other"), dict(retainedKgM2=0), dict(lostKgM2=-.1),
                   dict(extinctionM2Kg=-1), dict(radiusM=0), dict(particlesPerM2="10")):
        bad.append(dict(trial, optics=dict(spheres, **change)))
    label = "Reference vertical optical depth"
    base, results = column_cases(directory, "bodies.column-ice-optics", label, good, bad,
                                 {0: " 0 0", 3: " 0 0", 7: " 80 0"})
    for result, value in zip(results, [
            "0.16 · spheres · 0.01 kg/m² retained · 0.01 kg/m² lost · 16 m²/kg · radius 0.0001 m · 2.5e+06 particles/m²",
            "0", "0.04 · stated · 0.02 kg/m² retained · 0 kg/m² lost · 2 m²/kg",
            "0 · stated · 0.02 kg/m² retained · 0 kg/m² lost · 0 m²/kg",
            "inapplicable · Need particle count"], strict=True):
        assert result["text"].splitlines() == base + [label + " · " + value]

with TemporaryDirectory() as directory:
    unknown = dict(status="unknown", unit="", value=None, none="Need a reference")
    clear = dict(status="available", unit="", value=0)
    probe = dict(latitudeDeg=0, longitudeDeg=0, opticalDepth=0.25)
    sheet = dict(clear, value=0.5, radiusRatio=1.01, driftRadPerSec=-0.01, phaseRad=-3.14,
                 width=512, height=256, rgbaSha256="A3fe" * 16, probe=probe)
    good = [unknown, None, unknown, clear, sheet, dict(sheet, probe=dict(probe, opticalDepth=0)),
            dict(sheet, precision=16)]
    thick = dict(sheet, thicknessRatio=0.001)
    good.append(thick)
    tile = dict(width=512, height=512, rgbaSha256="abcd"*16, repeats=128)
    resolved = dict(thick, detail=tile, probe=dict(probe, resolvedDepth=0.4))
    band = dict(latitudeDeg=-80, step=9, iceKgM2=.331)
    good.extend([resolved, dict(resolved, band=band, height=1024)])
    # The four equal-height bins can occupy a different span from the
    # uniform fallback. A clear probe still has a whole-layer profile.
    profile = dict(radiusRatio=1.012, thicknessRatio=0.003, fractions=[0, 0.15, 0.65, 0.2])
    good.extend([dict(thick, profile=profile, probe=dict(probe, opticalDepth=0)),
                 dict(good[-1], profile=dict(profile, radiusRatio=1.75, thicknessRatio=0.5))])
    split = dict(resolved, profile=profile, upperDriftRadPerSec=0.02, upperPhaseRad=1.25)
    halves = dict(resolved["probe"], lowerOpticalDepth=.42, upperOpticalDepth=.22,
                  lowerResolvedDepth=.57, upperResolvedDepth=.37)
    good.extend([dict(split, probe=halves), dict(split, upperDriftRadPerSec=0, upperPhaseRad=0)])
    flow = dict(phaseRad=-.25, sineRad=.01, cosineRad=-.005)
    good.append(dict(split, flow=flow))
    momentum = dict(slip=1, spinRadPerSec=.0002, lowerRadiusM=6100000, upperRadiusM=6110000, profiles=1)
    good.extend([dict(split, momentum=momentum),
                 dict(split, momentum=dict(momentum, slip=0), upperDriftRadPerSec=-.01, upperPhaseRad=-3.14),
                 dict(split, height=1024, band=band, momentum=dict(momentum, slip=.5, profiles=12))])
    good.append(dict(unknown, status="unsupported", none="Choose one wind model"))
    bad = [dict(unknown, probe=probe), dict(clear, width=512), dict(clear, value=-1),
           dict(unknown, precision=16), dict(clear, precision=16),
           dict(sheet, precision=8), dict(sheet, precision="16"), dict(sheet, precision=None),
           dict(clear, thicknessRatio=0.001), dict(sheet, thicknessRatio=0),
           dict(sheet, thicknessRatio=-0.01), dict(sheet, thicknessRatio=0.03),
           dict(sheet, radiusRatio=2, thicknessRatio=0.01), dict(resolved, probe=probe),
           dict(resolved, detail=dict(tile, repeats=5)), dict(resolved, detail=dict(tile, width=0)),
           dict(resolved, probe=dict(probe, resolvedDepth=0.51))]
    for change in (dict(unit="m"), dict(value=0), dict(value="1"), dict(radiusRatio=0.99),
                   dict(radiusRatio=2.1), dict(driftRadPerSec=-1.1), dict(phaseRad=3.15),
                   dict(width=256), dict(height=512), dict(rgbaSha256="z"*64), dict(rgbaSha256="0"*63),
                   dict(probe=None), dict(probe=dict(probe, latitudeDeg=1)), dict(probe=dict(probe, longitudeDeg=1)),
                   dict(probe=dict(probe, opticalDepth=-0.1)), dict(probe=dict(probe, opticalDepth=0.51))):
        bad.append(dict(sheet, **change))
    bad.extend([dict(unknown, band=band), dict(clear, band=band), dict(sheet, band=None)])
    bad.extend(dict(fact, profile=profile) for fact in (unknown, clear, sheet))
    bad.extend(dict(fact, upperDriftRadPerSec=0, upperPhaseRad=0) for fact in (unknown, clear, thick))
    for key in ("upperDriftRadPerSec", "upperPhaseRad"):
        bad.append({k: v for k, v in split.items() if k != key})
        bad.append(dict(split, **{key: "0"}))
    bad.extend([dict(split, upperDriftRadPerSec=1.1), dict(split, upperPhaseRad=-3.15)])
    bad.extend(dict(fact, momentum=momentum) for fact in (unknown, clear, dict(thick, profile=profile)))
    bad.extend([dict(split, momentum=None), dict(unknown, none=" ")])
    for key in momentum:
        bad.append(dict(split, momentum={k: v for k, v in momentum.items() if k != key}))
    for change in (dict(slip=-.1), dict(slip=1.1), dict(slip="0"), dict(spinRadPerSec=0),
                   dict(lowerRadiusM=0), dict(upperRadiusM=6100000), dict(upperRadiusM=6000000),
                   dict(profiles=0), dict(profiles=1.5)):
        bad.append(dict(split, momentum=dict(momentum, **change)))
    bad.append(dict(resolved, profile=profile, probe=halves))
    for key in ("lowerOpticalDepth", "upperOpticalDepth", "lowerResolvedDepth", "upperResolvedDepth"):
        bad.append(dict(split, probe={k: v for k, v in halves.items() if k != key}))
    for change in (dict(lowerOpticalDepth=.51), dict(upperOpticalDepth=-.01),
                   dict(lowerResolvedDepth=None), dict(upperResolvedDepth=.45)):
        bad.append(dict(split, probe=dict(halves, **change)))
    bad.extend([dict(thick, profile=None), dict(thick, profile=[]),
                dict(thick, profile=dict(radiusRatio=1.012, thicknessRatio=0.003))])
    for change in (dict(radiusRatio=None), dict(radiusRatio="1.012"), dict(thicknessRatio=0),
                   dict(thicknessRatio=-0.001), dict(radiusRatio=1.25, thicknessRatio=0.5),
                   dict(radiusRatio=1.76, thicknessRatio=0.5)):
        bad.append(dict(thick, profile=dict(profile, **change)))
    for fractions in ([1, 0, 0], [1, 0, 0, 0, 0], [0, 0, 0, 0], [0.5, 0.5, 0, 0.1],
                      [-0.1, 0.3, 0.4, 0.4], [None, 1, 0, 0], ["0", 1, 0, 0], [True, 0, 0, 0]):
        bad.append(dict(thick, profile=dict(profile, fractions=fractions)))
    for change in [dict(latitudeDeg=110), dict(latitudeDeg=65), dict(step=24),
                   dict(step=1.5), dict(iceKgM2=-1), dict(iceKgM2="0")]:
        bad.append(dict(sheet, height=1024, band=dict(band, **change)))
    bad.extend([dict(clear, flow=flow), dict(resolved, flow=flow), dict(split, flow=None),
                dict(split, flow=dict(flow, phaseRad=4)), dict(split, flow=dict(flow, sineRad="0"))])
    label = "Ice sheet peak optical depth"
    base, results = column_cases(directory, "bodies.column-ice-sheet", label, good, bad, {len(good)-1: " 80 0"})
    assert results.pop()["text"].endswith("unsupported · Choose one wind model")
    for model in ["0.5 · annual mean radii (12 profiles)", "0 (rigid)", "1 (torque-free)"]:
        assert results.pop()["text"].endswith("modelled upper wind · slip " + model)
    assert results.pop()["text"].endswith("shared outline, phase -0.25 rad")
    for drift, phase in [(0, 0), (0.02, 1.25)]:
        assert results.pop()["text"].endswith(
            f"lower drift -0.01 rad/s, phase -3.14 rad · upper drift {drift} rad/s, phase {phase} rad")
    assert results.pop()["text"].endswith("profile thickness 0.5 body radii")
    assert results.pop()["text"].endswith("profile thickness 0.003 body radii")
    assert results[0]["text"].splitlines() == base + [label + " · 0"]
    assert "source band -80° latitude · step 10/24 · 0.331 kg/m²" in results.pop()["text"]
    assert "with local detail 0.4" in results[-1]["text"]
    assert results[-2]["text"].endswith("thickness 0.001 body radii")
    assert results[-3]["text"].endswith("probe at 0°N 0°E 0.25 · 16-bit optical map")
    for result, depth in zip(results[1:-3], [0.25, 0], strict=True):
        assert result["text"].splitlines() == base + [f"{label} · 0.5 · probe at 0°N 0°E {depth}"]

    # Use a separate session so the commands fit the foreground input queue.
    local = dict(resolved["probe"], insetFraction=.15, baseRadiusRatio=1.010786875, topRadiusRatio=1.013336875)
    tapered = dict(resolved, profile=profile, taper=.75, probe=local)
    original = dict(local, insetFraction=0, baseRadiusRatio=1.0105, topRadiusRatio=1.0135)
    good = [unknown, None, unknown, tapered, dict(tapered, taper=0, probe=original)]
    bad = [dict(clear, taper=0), dict(unknown, taper=0), dict(split, taper=.75, probe=local)]
    for key in ("taper", "detail", "profile"):
        bad.append({k: v for k, v in tapered.items() if k != key})
    for key in ("insetFraction", "baseRadiusRatio", "topRadiusRatio"):
        bad.append(dict(tapered, probe={k: v for k, v in local.items() if k != key}))
    for amount in ("0", -.1, .1, .76):
        bad.append(dict(tapered, taper=amount))
    for change in (dict(insetFraction=-.1), dict(insetFraction=.2), dict(baseRadiusRatio=1.01),
                   dict(topRadiusRatio=1.014), dict(topRadiusRatio=1.0105)):
        bad.append(dict(tapered, probe=dict(local, **change)))
    _, (shaped, zero) = column_cases(directory, "bodies.column-ice-sheet", label, good, bad)
    assert zero["text"].endswith("taper 0 · local inset 0 · base 1.0105, top 1.0135 body radii")
    assert shaped["text"].endswith("taper 0.75 · local inset 0.15 · base 1.010786875, top 1.013336875 body radii")

    # Lower drift may come from ascent even when a different upper speed is supplied.
    ascent = dict(method="ascent", spinRadPerSec=.0002, referenceRadiusM=6000000,
                  centroidRadiusM=6015000, speedRadiusM=6015000, profiles=1, speedMps=-6)
    estimate = dict(sheet, revision="12", ascentWind=ascent, driftRadPerSec=-6/6015000)
    two = dict(split, revision="12", ascentWind=dict(ascent, profiles=12, speedRadiusM=6000000),
               driftRadPerSec=-1e-6, height=1024, band=band)
    good = [unknown, None, unknown, dict(sheet, revision="11"), dict(sheet, revision="12"), estimate, two]
    bad = [dict(unknown, ascentWind=ascent), dict(clear, ascentWind=ascent), dict(sheet, ascentWind=None),
           dict(estimate, driftRadPerSec=0), dict(estimate, driftRadPerSec=-1e-6),
           dict(two, driftRadPerSec=two["upperDriftRadPerSec"])]
    for key in ascent:
        bad.append(dict(estimate, ascentWind={k: v for k, v in ascent.items() if k != key}))
    for change in (dict(method="unknown"), dict(spinRadPerSec=0), dict(referenceRadiusM=-1),
                   dict(centroidRadiusM=6000000), dict(speedRadiusM=0), dict(speedMps="-6"),
                   dict(speedMps=0), dict(speedMps=6), dict(profiles=0), dict(profiles=1.5)):
        bad.append(dict(estimate, ascentWind=dict(ascent, **change)))
    _, (old, stated, one, pair) = column_cases(directory, "bodies.column-ice-sheet", label, good, bad)
    assert old["text"] == stated["text"] and "ascent" not in stated["text"]
    assert one["text"].endswith("wind from ascent · 6 m/s westward (1 profile)")
    assert "lower wind from ascent · 6 m/s westward (12 profiles)" in pair["text"]
    assert "upper drift 0.02 rad/s" in pair["text"]

    # Regional supply describes the supported area, without a single parcel.
    regional = dict(available=12, areaFraction=.42, step=9, centroidM=800)
    source = dict(status="available", unit="kg/m2", value=.02, referenceM=6100000,
                  source="bodies.column-regional-ice", regional=regional)
    absent = dict(unknown, unit="kg/m2")
    dry = dict(source, value=0, regional=dict(available=19, areaFraction=1, step=23, centroidM=0))
    good = [source, None, absent, source, dry]
    bad = [dict(source, parcel=parcel), dict(source, band=band), dict(source, otherIceKgM2=.01),
           dict(source, referenceM=0), dict(source, value=-1), dict(supply, regional=regional),
           dict(absent, regional=regional), dict(source, regional=None)]
    for k in regional:
        bad.append(dict(source, regional={name: v for name, v in regional.items() if name != k}))
    for change in (dict(step=-1), dict(step=24), dict(step=1.5), dict(available=0), dict(available=20),
                   dict(available=1.5), dict(areaFraction=0), dict(areaFraction=1.1), dict(centroidM=-1)):
        bad.append(dict(source, regional=dict(regional, **change)))
    label = "Modelled ice supply"
    base, results = column_cases(directory, "bodies.column-ice-supply", label, good, bad, {0: " 0 0"})
    for result, ice, support in zip(results, [0.02, 0], [
            "12/19 zones · 42% of surface · step 10/24 · centroid 800 m",
            "19/19 zones · 100% of surface · step 24/24 · centroid 0 m"], strict=True):
        assert result["text"].splitlines() == base + [
            f"{label} · {ice} kg/m2 · regional mean over supported area · {support}"]

    # The default equatorial probe can have no physical estimate even
    # with a positive map peak. A supported zero is a separate result.
    missing = dict(probe, supplyStatus="unsupported", none="Lift exceeds limit", opticalDepth=0, resolvedDepth=0)
    layer = dict(resolved, width=1024, height=512, regional=regional, probe=missing)
    known = dict(probe, supplyStatus="available", resolvedDepth=.4)
    coarse = dict(sheet, width=1024, height=512, regional=regional,
                  probe=dict(probe, supplyStatus="available", opticalDepth=0))
    good = [layer, None, unknown, layer, coarse, dict(layer, precision=16, probe=dict(known, latitudeDeg=80))]
    bad = [dict(unknown, regional=regional), dict(clear, regional=regional), dict(resolved, probe=known),
           dict(layer, width=512), dict(layer, height=1024), dict(layer, band=band), dict(layer, profile=profile),
           dict(layer, regional=dict(regional, step=24)), dict(layer, probe=resolved["probe"]),
           dict(layer, probe=dict(known, none="Rejected")), dict(layer, probe=dict(missing, none=" ")),
           dict(layer, probe=dict(missing, supplyStatus="unknown")), dict(layer, probe=dict(missing, opticalDepth=.1)),
           dict(layer, probe=dict(missing, resolvedDepth=.1))]
    label = "Ice sheet peak optical depth"
    base, results = column_cases(directory, "bodies.column-ice-sheet", label, good, bad, {0: " 0 0", 5: " 80 0"})
    assert ("probe at 0°N 0°E 0 · regional layer · local supply unsupported · Lift exceeds limit"
            " · with local detail 0") in results[0]["text"]
    assert results[1]["text"].endswith("probe at 0°N 0°E 0 · regional layer · local supply available")
    assert "local supply available · with local detail 0.4" in results[2]["text"]
    assert results[2]["text"].endswith("16-bit optical map")

with TemporaryDirectory() as directory:
    # The seasonal source may have pressure even when the column does not.
    omitted = dict(none="Carrier freezes")
    clear = dict(waterKgM2=.5, iceKgM2=0, startK=250, waterPa=45)
    dry = dict(clear, waterKgM2=0, waterPa=0)
    icy = dict(clear, iceKgM2=.5)
    trials = [omitted, icy] + [clear]*22
    seasonal = dict(unit="kg/m2", status="available", value=.5, latitudeDeg=-20,
                    pressurePa=90000, trials=trials, validity="Sea-level scenario")
    unknown = dict(unit="kg/m2", status="unknown", value=None, none="No supported trials")
    good = [seasonal, None, unknown, seasonal,
            dict(seasonal, latitudeDeg=20, trials=[dry]*24, value=0),
            dict(seasonal, latitudeDeg=0, trials=[omitted]*23+[icy]),
            dict(unknown, status="unsupported")]
    equator = dict(seasonal, latitudeDeg=0)
    bad = [dict(equator, unit="kg"), dict(equator, latitudeDeg=10), dict(equator, latitudeDeg="0"),
           dict(equator, pressurePa=0), dict(equator, pressurePa="1"), dict(equator, value=.4),
           dict(equator, value=.6), dict(equator, trials=trials[:-1]), dict(equator, trials=trials+[dry]),
           dict(equator, trials=[omitted]*24, value=0), dict(unknown, latitudeDeg=0),
           dict(unknown, pressurePa=90000), dict(unknown, trials=[])]
    for invalid in (None, {}, dict(none=" "), dict(dry, none="Rejected"), dict(dry, startK=0),
                    dict(dry, waterPa=-1), dict(clear, waterKgM2=0), dict(clear, waterPa=0),
                    dict(dry, iceKgM2=True), dict(dry, iceKgM2=.01), dict(dry, iceKgM2=-.1),
                    dict(icy, waterKgM2=.49), dict(icy, iceKgM2="0.5")):
        bad.append(dict(equator, trials=trials[:-1]+[invalid]))
    label = "Seasonal ice trial"
    base, results = column_cases(directory, "bodies.column-seasonal-ice", label, good, bad,
                                 {0: " -15 90", 3: " -15 90", 4: " 15 -90", 5: " 4.9 0", 6: " 80 0"})
    for result, lat, count, peak in zip(results[:-1], [-20, 20, 0], [23, 24, 1], [.5, 0, .5], strict=True):
        assert result["text"].splitlines() == base + [
            f"{label} · sea-level climate at {lat}° latitude · {count}/24 accepted · peak {peak} kg/m² · no clock mapping"]
    assert results[-1]["text"].endswith(label + " · unsupported · No supported trials")

with TemporaryDirectory() as directory:
    # The model step shown to a visitor is one-based. Keep the provider's
    # zero-based index and evidence intact, including an accepted dry step.
    epoch = dict(unit="kg/m2", status="available", value=.25, validity="Sea-level scenario",
                 latitudeDeg=-20, step=12, yearFraction=.5, yearSeconds=1000000,
                 solarDeclinationDeg=-23.5, startK=250, waterKgM2=.25, pressurePa=90000)
    unknown = dict(unit="kg/m2", status="unknown", value=None, none="Need a year")
    good = [epoch, None, unknown, epoch,
            dict(epoch, latitudeDeg=20, step=0, yearFraction=0, solarDeclinationDeg=0, value=0, waterKgM2=0),
            dict(epoch, latitudeDeg=0, step=23, yearFraction=.99999, solarDeclinationDeg=90),
            dict(unknown, status="unsupported", none="Carrier freezes")]
    equator = dict(epoch, latitudeDeg=0)
    bad = [dict(equator, unit="kg"), dict(equator, latitudeDeg=-10), dict(equator, latitudeDeg="0"),
           dict(equator, step=11), dict(equator, step=12.5), dict(equator, step="12"),
           dict(equator, step=24, yearFraction=1), dict(equator, step=-1, yearFraction=-.01),
           dict(equator, yearSeconds=0), dict(equator, solarDeclinationDeg=-90.1),
           dict(equator, solarDeclinationDeg="0"), dict(equator, pressurePa=0),
           dict(equator, startK=-1), dict(equator, waterKgM2=.24), dict(equator, value=-.01),
           dict(equator, value=False), dict(equator, none="Rejected"), dict(unknown, none=" ")]
    for key in ("latitudeDeg", "step", "yearFraction", "yearSeconds", "solarDeclinationDeg",
                "startK", "waterKgM2", "pressurePa"):
        bad.append({k: v for k, v in equator.items() if k != key})
        bad.append({**unknown, key: equator[key]})
    label = "Epoch ice"
    base, results = column_cases(directory, "bodies.column-epoch-ice", label, good, bad,
                                 {0: " -15 90", 3: " -15 90", 4: " 15 -90", 5: " 4.9 0", 6: " 80 0"})
    for result, step, lat, ice, declination in zip(results[:-1], [13, 1, 24], [-20, 20, 0],
                                                  [.25, 0, .25], [-23.5, 0, 90], strict=True):
        assert result["text"].splitlines() == base + [
            f"{label} · model step {step}/24 at {lat}° latitude · {ice} kg/m² · solar declination {declination}°"]
    assert results[-1]["text"].endswith(label + " · unsupported · Carrier freezes")

    # The source can be at -20° even though the query is at the centre.
    # Keep its complete record in JSON without adding a second summary.
    column_cases(directory, "bodies.column-band-ice", None, [epoch, None, unknown, epoch],
                 [dict(epoch, latitudeDeg=-21), dict(epoch, latitudeDeg=100),
                  dict(epoch, step=11), dict(unknown, step=0)])

with TemporaryDirectory() as directory:
    # A regional request has no direction. Its count includes supported
    # zeros and may itself be zero when all 19 rows have a reason.
    unavailable = dict(unit="", status="unknown", value=None, none="Need a year")
    absent = [dict(latitudeDeg=lat, status="unsupported", none="Carrier freezes") for lat in range(-90, 91, 10)]
    rows = absent.copy()
    rows[0] = dict(latitudeDeg=-90, status="available", iceKgM2=5.56e-10, waterKgM2=.25, startK=225)
    rows[1] = dict(rows[0], latitudeDeg=-80, iceKgM2=0, waterKgM2=0)
    rows[2] = dict(rows[2], status="unknown", none="No humidity")
    rows[-1] = dict(rows[-1], status="inapplicable", none="No air")
    regional = dict(unit="", status="available", value=2, validity="Sea-level model", resolutionM=10000,
                    pressurePa=90000, yearSeconds=1000000, yearFraction=.5, step=12,
                    solarDeclinationDeg=-23.5, zones=rows)
    good = [unavailable, None, unavailable, regional, dict(regional, value=0, zones=absent),
            dict(unavailable, status="inapplicable", none="No atmosphere")]
    bad = [None, dict(regional, unit="kg/m2"), dict(regional, value=1), dict(regional, value=2.5),
           dict(regional, validity=" "), dict(regional, resolutionM=0), dict(regional, pressurePa=-1),
           dict(regional, yearSeconds="1"), dict(regional, yearFraction=1), dict(regional, step=12.5),
           dict(regional, step=13), dict(regional, solarDeclinationDeg=-91), dict(regional, none="Missing"),
           dict(regional, zones=rows[:-1]), dict(regional, zones=rows[::-1]), dict(regional, zones=rows+[rows[0]]),
           dict(unavailable, zones=[]), dict(unavailable, step=0), dict(unavailable, none=" "), dict(unavailable, value=0)]
    for key in regional:
        bad.append({k: v for k, v in regional.items() if k != key})
    for invalid in (dict(rows[0], latitudeDeg=-80), dict(rows[0], iceKgM2=-1), dict(rows[0], waterKgM2=0),
                    dict(rows[0], iceKgM2=False), dict(rows[0], startK=0), dict(rows[0], none="No ice")):
        bad.append(dict(regional, zones=[invalid]+rows[1:]))
    for invalid in (dict(rows[-1], status="missing"), dict(rows[-1], none=" "), dict(rows[-1], iceKgM2=0)):
        bad.append(dict(regional, zones=rows[:-1]+[invalid]))
    base, results = column_cases(directory, "bodies.column-regional-ice", "Regional ice", good, bad,
                                 {i: " zones" for i in range(len(good + bad)) if i != 1}, show_reason=True)
    for result in results:
        column = result["column"]
        assert column["metres"] == [0, 0, 0] and "direction" not in column and "anchor" not in column
    report = results[0]["text"].splitlines()[len(base):]
    assert len(report) == 21 and report[:2] == [
        "Regional ice · 2/19 zones available · model step 13/24 · solar declination -23.5°", "Sea-level model"]
    assert report[2:6] == ["-90° · available · ice 5.56e-10 kg/m² · water 0.25 kg/m² · start 225 K",
                           "-80° · available · ice 0 kg/m² · water 0 kg/m² · start 225 K",
                           "-70° · unknown · No humidity", "-60° · unsupported · Carrier freezes"]
    assert report[-1].strip() == "90° · inapplicable · No air"
    assert "0/19 zones available" in results[1]["text"] and results[1]["text"].count("Carrier freezes") == 19
    assert results[2]["text"].endswith("Regional ice · inapplicable · No atmosphere")

# The text property reaches the real sampler through the ordinary column
# request. Only an explicit zones query adds the full latitude table.
events = script("seed 704\nclock set 36000\nstate p2.level-ice-source regional\n"
                "state p2.level-east-wind 25 m/s\nstate p2.level-ice-extinction 0.25 m2/kg\n"
                "site p2 column 80 0\nsite p2 column\nsite p2 column zones\n"
                "state p2.level-ice-extinction 0 m2/kg\nsite p2 column\n")
north, default, zones, clear = [d["column"]["fields"] for e in all_of(events, "entry")
                               if "column" in (d := e.get("details", {}))]
source = north["bodies.column-ice-supply"]
assert source["source"] == "bodies.column-regional-ice"
assert source == default["bodies.column-ice-supply"] == clear["bodies.column-ice-supply"]
assert source["source"] not in north and source["source"] not in default
assert zones[source["source"]]["value"] == source["regional"]["available"]
assert zones["bodies.column-ice-sheet"] == default["bodies.column-ice-sheet"]
assert north["bodies.column-ice-sheet"]["probe"]["supplyStatus"] == "available"
probe = default["bodies.column-ice-sheet"]["probe"]
assert probe["supplyStatus"] == "unsupported" and probe["none"] and probe["opticalDepth"] == 0
assert clear["bodies.column-ice-sheet"]["value"] == clear["bodies.column-ice-optics"]["value"] == 0

# A cloud direction requires no solid surface or landing scene.
events = script("seed 278\nclock set 0\nsite p7 column 30 S 90 E\n")
column, = [e["details"]["column"] for e in all_of(events, "entry") if "column" in e.get("details", {})]
assert column["direction"] == {"latitudeDeg": -30, "longitudeDeg": 90}
assert "anchor" not in column and not sites(events)
assert all(abs(a-b) < 1e-12 for a,b in zip(column["metres"], [0.75**0.5,-0.5,0], strict=True))
bad = script("site p4 column 91 0\nsite p4 column 0 0 orbit\nsite p4 column 0 0 surface\n"
             "site p4 column zones 80 0\nsite p4 column 80 0 zones\n", code=1)
assert len(all_of(bad,"refused")) == 5

bad = script("site p4 3 2\nsite p12 91 2\nsite p12 1 2\n", "--sampler", "/nowhere/sample", code=1)
assert not sites(bad)
for why, part in zip(all_of(bad, "refused"), ("ground", "LAT", "unavailable"), strict=True):
    assert part in why, why

with TemporaryDirectory() as directory:
    folder = Path(directory)
    # Verify the request independently of a Ray installation. The sampler
    # echoes the digest of its actual input excluding the temporary anchor.
    provider = folder / "sample"
    provider.write_text("""#!/usr/bin/env python3
import hashlib, json, sys
args = sys.argv[1:]
if args == ["--schema"]:
    print("{}")
    sys.exit()
landscape = args[0] == "--with=landscape"
if landscape: args.pop(0)
frame, x, y, z, seconds, radius, *options, body = args
assert frame == "site.point"
settings = dict(word[2:].split("=",1) for word in options)
rows = sys.stdin.buffer.readlines()
anchor = json.loads(rows.pop())
revision = hashlib.sha256(b''.join(rows)).hexdigest()
assert settings["revision"] == revision
cell = float(settings["resolution"])
points = [dict(name=name, seaCovered=i==0, cellM=cell)
          for i,name in enumerate(("center","east","west","north","south"))]
shore = dict(radiusM=float(radius), cellM=cell, points=points, seconds=float(seconds), body=body,
             latitudeDeg=anchor["latitude"], longitudeDeg=anchor["longitude"])
fact = dict(status="available", value=.2, resolutionM=cell)
reply = dict(frame=frame, parent=body, metres=[0,0,0], seconds=float(seconds), radius=float(radius),
             reality=settings["reality"], revision=revision, resolutionM=cell, shoreline=shore,
             targets=[{"id":body,"ray.terrain.wet-share":fact}])
if cell == 3: reply["revision"] = "stale"
if cell == 4: reply["resolutionM"] = 2
if cell == 5: reply["radius"] = 0
if cell == 6: points.pop()
if cell == 7:
    fact.update(status="unsupported", value=None, none="unsupported radius")
    shore["radiusM"] = 0
target = reply["targets"][0]
if cell in (8, 9):
    members = [dict(id=i, stratum=s, form=f, fraction=n) for i,s,f,n in (
        ("c3","canopy","pole",.3), ("g2","ground","tuft",.2),
        ("c4","canopy","branching",.14), ("g5","ground","mat",.04),
        ("g7","ground","tuft",.01))]
    target["life.cover"] = dict(status="available", unit="1", value=[.25,.44], members=members)
    # Heights must match by lineage and form, independently of array order.
    target["life.growth"] = dict(status="available" if cell == 8 else "unknown",
        shapes=[dict(members[2], heightM=5.5), dict(members[1], heightM=.18),
                dict(members[3], form="pole", heightM=19)])
if cell == 10: target["life.cover"] = dict(status="available", unit="1", value=[0,0], members=[])
if cell == 11: target["life.cover"] = dict(status="unknown", value=None, none="No climate data")
if landscape and cell != 13:
    if cell == 18: sys.exit("sample [--register PROVIDER FORMS] --schema")
    def field(name, unit, value):
        target["bodies." + name] = dict(status="available", unit=unit, value=value)
    field("landscape-spacing", "m", 20)
    field("sky-view", "1", .81)
    field("slope-incidence", "1", 0)
    if cell == 12:
        target["bodies.slope-incidence"]["primary"] = dict(visibility="terrain")
    field("catchment-area", "m2", 800)
    field("catchment-edge", "1", int(cell == 12))
    field("drain-outlet", "", "boundary" if cell == 12 else "sea")
    field("spill-depth", "m", 1.5 if cell == 12 else 0)
    if cell == 14:
        target["bodies.landscape-spacing"].update(status="unsupported", value=None, none="Grid too small")
    if cell == 15: target["bodies.catchment-area"]["unit"] = "m"
    if cell == 16: target["bodies.sky-view"]["value"] = 1.01
    if cell == 17:
        target["bodies.slope-incidence"].update(status="unsupported", value=None, none="Missing primary offset")
    if 19 <= cell <= 27 or cell == 29:
        field("liquid-depth", "m", 12.5)
        field("bed-grade", "1", 1.25)
        if cell == 20:
            field("liquid-depth", "m", 0)
            target["bodies.bed-grade"].update(status="inapplicable", value=None, none="Zero liquid thickness")
        if cell == 21:
            target["bodies.liquid-depth"].update(status="inapplicable", value=None, none="Dry centre")
        if cell == 22: field("liquid-depth", "m", -1)
        if cell == 23: field("liquid-depth", "km", 1)
        if cell == 24: field("bed-grade", "1", "0.1")
        if cell == 25: field("bed-grade", "m", .1)
        if cell in (26, 27): target["gridData"] = "a" * (80000 if cell == 26 else 131072)
    if cell >= 28:
        field("regolith-depth", "m", .5)
        layer = target["bodies.regolith-depth"]
        layer.update(provider="test.layer", validity="Scenario only")
        if cell == 28: layer["uncertainty"] = .02
        if cell == 29: layer.update(value=0, uncertainty=None)
        if cell == 30: layer["uncertainty"] = 0
        # An older provider omits uncertainty at 31.
        if 32 <= cell <= 35:
            state = ("inapplicable", "unknown", "unsupported", "missing")[int(cell)-32]
            layer.update(status=state, value=None, none="No estimate", uncertainty=None)
        if 36 <= cell <= 39: layer["uncertainty"] = (-.2, ".02", False, [0, .02])[int(cell)-36]
        if cell == 40: layer.update(status="unknown", value=None, none="No estimate", uncertainty=0)
        if cell == 41: layer["value"] = -.1
        if cell == 42: layer["unit"] = "km"
    if cell >= 43:
        field("loose-depth", "m", .25)
        field("slope-excess", "m/s2", .1)
        field("loose-active", "1", 1)
        if cell in (43, 46):
            for name in ("loose-depth", "slope-excess", "loose-active"):
                target["bodies." + name].update(status="unknown" if cell == 43 else "unsupported",
                    value=None, none="Undeclared" if cell == 43 else "Outside survey")
        if cell == 45:
            field("loose-depth", "m", 0)
            field("loose-active", "1", 0)
            target["bodies.slope-excess"].update(status="unknown", value=None, none="No friction")
        if cell == 47: field("loose-active", "1", 2)
        if cell == 48: field("slope-excess", "m/s", .1)
        if cell == 49: field("loose-depth", "m", -.25)
print(json.dumps(reply))
""")
    provider.chmod(0o700)
    cases = ("100 filter 16", "100 filter 3", "100 filter 4", "100 filter 5", "100 filter 6", "0", "1 filter nan")
    events = script("".join("site p12 1 N 2 W within " + tail + "\n" for tail in cases), "--sampler", provider, code=1)
    measured, = sites(events)
    assert measured["sample"]["resolutionM"] == 16 and point(measured)["ray.terrain.wet-share"]["value"] == .2
    assert len(all_of(events, "refused")) == len(cases) - 1
    unsupported, = sites(script("site p12 1 N 2 W within 100 filter 7\n", "--sampler", provider))
    assert point(unsupported)[share]["status"] == "unsupported" and "shoreline" not in unsupported["sample"]
    assert unsupported["properties"]["sea"] and unsupported["sample"]["radius"] == 100

    events = script("".join(f"site p12 1 N 2 W within 100 filter {n}\n" for n in range(8,12)),
                    "--sampler", provider)
    mixed, unscaled, empty, unknown = [d["text"] for e in all_of(events, "entry")
                                       if "site" in (d := e.get("details", {}))]
    assert mixed.splitlines()[-4:] == [
        "ground dominant · tuft 20% · 0.18 m tall · g2", "ground secondary · mat 4% · g5",
        "canopy dominant · pole 30% · c3", "canopy secondary · branching 14% · 5.5 m tall · c4"]
    assert "g7" not in mixed and point(sites(events)[0])["life.cover"]["members"][-1]["id"] == "g7"
    assert "dominant" in unscaled and "m tall" not in unscaled
    assert "0 lineages" in empty and "dominant" not in empty
    assert "No climate data" in unknown and "0 lineages" not in unknown

    events = script("site p12 1 N 2 W within 100\nsite p12 1 N 2 W within 100 landscape\n"
                    + "".join(f"site p12 1 N 2 W within 100 filter {n} landscape\n" for n in (12,14,17)),
                    "--sampler", provider)
    plain, coast_grid, edge_grid, unsupported_grid, no_light = sites(events)
    assert "bodies.landscape-spacing" not in point(plain)
    assert coast_grid["sample"]["revision"] == plain["sample"]["revision"]
    assert coast_grid["sample"]["resolutionM"] == 2 and edge_grid["sample"]["resolutionM"] == 12
    assert point(unsupported_grid)["bodies.landscape-spacing"]["status"] == "unsupported"
    assert point(no_light)["bodies.slope-incidence"]["none"] == "Missing primary offset"
    plain, coast_text, edge_text, unsupported_text, partial = [d["text"] for e in all_of(events, "entry")
        if "site" in (d := e.get("details", {}))]
    assert "Landscape" not in plain
    assert "grid 20 m · sky view 0.81 · primary incidence 0" in coast_text
    assert "Loose layer depth" not in coast_text and "bodies.regolith-depth" not in point(coast_grid)
    assert "Potential drainage · catchment 800 m2 (interior) · outlet sea · spill depth 0 m" in coast_text
    assert "(truncated) · outlet boundary · spill depth 1.5 m" in edge_text
    assert "primary incidence 0 (blocked by terrain)" in edge_text
    assert "Landscape · unsupported · Grid too small" in unsupported_text
    assert "primary incidence unsupported" in partial and "catchment 800 m2" in partial
    # A full landscape with Life can exceed the reply limit. Return only
    # the received size to prove the larger request arrived intact.
    runner = folder / "measure.py"
    runner.write_text("""import json, sys
if "--list" in sys.argv:
    print(json.dumps({"tools":[dict(name="measure",usage="measure",summary="Measure a grid")]}))
else:
    grid = json.load(sys.stdin)["session"]["site"]["sample"]["targets"][0]["gridData"]
    print(json.dumps(dict(summary="Measured",details=dict(received=len(grid)))))
""")
    large = script("site p12 1 2 within 100 filter 26 landscape\ntool measure\n"
                   "site p12 1 2 within 100 filter 27 landscape\ntool measure\n",
                   "--sampler", provider, "--tools", runner, code=1)
    assert all_of(large, "refused") == ["Tool request exceeds 128 KiB."]
    assert any(e.get("details", {}).get("received") == 80000 for e in all_of(large, "entry"))

    events = script("".join(f"site p12 1 2 within 100 filter {n} landscape\n" for n in range(19,26)),
                    "--sampler", provider, code=1)
    shelf, shore, dry = [d["text"] for e in all_of(events, "entry") if "site" in (d := e.get("details", {}))]
    assert "Landscape · grid 20 m · liquid depth 12.5 m · bed grade 1.25" in shelf
    assert "liquid depth 0 m · bed grade inapplicable" in shore
    assert all("sky view" not in text and "Potential drainage" not in text for text in (shelf, shore))
    assert point(sites(events)[1])["bodies.bed-grade"]["none"] == "Zero liquid thickness"
    assert "sky view 0.81" in dry and "Potential drainage" in dry
    for why, part in zip(all_of(events, "refused"), ["liquid-depth"] * 2 + ["bed-grade"] * 2, strict=True):
        assert "bodies." + part in why, why

    events = script("".join(f"site p12 1 2 within 100 filter {n} landscape\n" for n in range(28,43)),
                    "--sampler", provider, code=1)
    descriptions = [line for e in all_of(events, "entry")
                    for line in e.get("details", {}).get("text", "").splitlines()
                    if line.startswith("Loose layer depth")]
    assert descriptions == [
        "Loose layer depth · 0.5 m · uncertainty 0.02 m",
        "Loose layer depth · 0 m · uncertainty unknown",
        "Loose layer depth · 0.5 m · uncertainty 0 m",
        "Loose layer depth · 0.5 m · uncertainty unknown",
        "Loose layer depth · inapplicable", "Loose layer depth · unknown",
        "Loose layer depth · unsupported", "Loose layer depth · missing"]
    layers = [point(site)["bodies.regolith-depth"] for site in sites(events)]
    assert len(layers) == 8
    assert layers[0] == dict(status="available", value=.5, unit="m", uncertainty=.02,
                             provider="test.layer", validity="Scenario only")
    assert layers[1]["uncertainty"] is None and layers[2]["uncertainty"] == 0
    assert "uncertainty" not in layers[3] and layers[4]["none"] == "No estimate"
    refused = all_of(events, "refused")
    assert len(refused) == 7 and all("bodies.regolith-depth" in why for why in refused)
    assert all("uncertainty" in why for why in refused[:5])
    events = script("site p12 1 2 within 100 filter 43 landscape\n"
                    "state p12.loose-latitude 1 degree\nstate p12.loose-longitude 2 degree\n"
                    "state p12.loose-radius 125 m\n" +
                    "".join(f"site p12 1 2 within 100 filter {n} landscape\n" for n in range(44,50)),
                    "--sampler", provider, code=1)
    ordinary, mobile, empty, outside = [d["text"] for e in all_of(events, "entry")
                                        if "site" in (d := e.get("details", {}))]
    assert "Stated material" not in ordinary
    assert "Stated material · depth 0.25 m · excess acceleration 0.1 m/s2 · onset possible" in mobile
    assert "Stated material · depth 0 m · excess acceleration unknown · onset not indicated" in empty
    assert "Stated material · depth unsupported · excess acceleration unsupported · onset unsupported" in outside
    assert point(sites(events)[0])["bodies.loose-depth"]["status"] == "unknown"
    assert point(sites(events)[3])["bodies.loose-active"]["none"] == "Outside survey"
    for why, part in zip(all_of(events, "refused"), ["loose-active", "slope-excess", "loose-depth"], strict=True):
        assert "bodies." + part in why, why

    cases = ("landscape", "within 0 landscape", "within 100 landscape filter 12", "within 100 filter 13 landscape",
             "within 100 filter 15 landscape", "within 100 filter 16 landscape", "within 100 filter 18 landscape")
    bad = script("".join("site p12 1 2 " + tail + "\n" for tail in cases), "--sampler", provider, code=1)
    assert not sites(bad)
    for why, part in zip(all_of(bad, "refused"), ("positive", "positive", "within", "bodies.landscape-spacing",
                                                  "bodies.catchment-area", "bodies.sky-view", "--with=landscape"), strict=True):
        assert part in why, why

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
        assert there["sample"]["reality"] == home and there["sample"]["revision"] != coast["sample"]["revision"]
        assert there["frame"]["latitude"] == -31 and there["frame"]["longitude"] == 32
        assert there["sample"]["parent"] == there["body"] == point(there)["id"] == "p4"
        assert not any(e.get("changed") in {"at", "selection", "session", "shown", "loading"}
                       for e in client.heard()[before:])
        assert original == host.read("ray.in")

# A tool receives the last successful selection, even without a live viewer.
# Failed samples and subsequent clock changes cannot rewrite that selection.
with TemporaryDirectory() as tmp:
    runner = Path(tmp) / "inspect.py"
    runner.write_text('''import json, sys
if "--list" in sys.argv:
    print(json.dumps({"tools":[dict(name="inspect",usage="inspect",summary="Read the previous site")]}))
else:
    session = json.load(sys.stdin)["session"]
    print(json.dumps(dict(summary="Inspected",details=dict(snapshot=session))))
''')
    provider = Path(tmp) / "sample"
    provider.write_text(f"""#!/usr/bin/env python3
import json, os, subprocess, sys
sampler = {str(BODIES / "build/bin/sample")!r}
if sys.argv[1] == "--with=regional-ice":
    reply = json.loads(subprocess.check_output([sampler, *sys.argv[2:]]))
    reply["targets"][0]["bodies.column-regional-ice"] = {regional!r}
elif sys.argv[1] == "p4":
    reply = json.loads(subprocess.check_output([sampler, *sys.argv[1:]]))
    reply["targets"][0]["bodies.column-ice-sheet"] = dict(
        status="missing", value=None, unit="", none="No observation",
        profile=dict(radiusRatio=1.01, thicknessRatio=0.001, fractions=[0, 1, 0, 0]))
else:
    os.execv(sampler, sys.argv)
print(json.dumps(reply))
""")
    provider.chmod(0o700)
    events = script("tool inspect\nsite p12 15 -20\nsite absent 10 30\nclock set 50\n"
                    "site p4 column\nsite p4 column zones\ntool inspect\n",
                    "--sampler", provider, "--tools", runner, code=1)
    assert "bodies.column-ice-sheet" in all_of(events, "refused")[-1]
    assert any("Regional ice · 2/19" in line for line in all_of(events, "said"))
    before, after = [d["snapshot"] for e in all_of(events, "entry") if "snapshot" in (d := e.get("details", {}))]
    assert "site" not in before and "pose" not in after
    assert after["site"] == sites(events)[0] and after["site"]["clock"]["seconds"] == 0
    assert after["clock"]["seconds"] == 50 and all("site" not in s for s in changed(events, "session"))

# Source selection belongs to the sampler. It remains available when
# looks has no preview assets and when only one source illuminates the site.
assert [s["id"] for s in coast["sources"]] == ["star"] and "sources" not in area
single, = sites(script("clock set 43\nsite p12 0 0\n", "--scenes", "/missing-scenes"))
assert single["sources"][0]["bodies.irradiance"]["unit"] == "W/m2"
binary, = sites(script("seed 406\nclock set 43\nsite p1.m1 0 105\n", "--with", "companions",
                       "--scenes", "/missing-scenes"))
assert [s["id"] for s in binary["sources"]] == ["star", "s1"]
assert all(s["bodies.irradiance"]["status"] == "available" for s in binary["sources"])

with TemporaryDirectory() as directory:
    provider = Path(directory) / "legacy"
    provider.write_text(f'''#!/usr/bin/env python3
import json, subprocess, sys
args = sys.argv[1:]
if "--with=regional-ice" in args:
    sys.exit("Unknown or duplicate sample profile")
result = json.loads(subprocess.check_output([{str(BODIES / 'build/bin/sample')!r}, *args]))
if sys.argv[0].endswith("legacy"):
    if args == ["--schema"]:
        result["extensions"] = []
    elif "--sources=irradiance" in args:
        sys.exit(1)
    else:
        result.pop("anchor", None)
elif sys.argv[0].endswith("missing-anchor"):
    if args != ["--schema"]: result.pop("anchor")
elif "--sources=irradiance" in args:
    result["sources"][0]["bodies.irradiance"]["unit"] = "W"
print(json.dumps(result))
''')
    provider.chmod(0o700)
    old, = sites(script("site p12 0 0\n", "--sampler", provider))
    assert "sources" not in old and point(old)["bodies.gravity"]["status"] == "available"
    assert old["anchorStatus"] == "unconfirmed"
    legacy = script("site p12 column zones\nsite p12 column\n", "--sampler", provider, code=1)
    reason, = all_of(legacy, "refused")
    assert "--with=regional-ice" in reason
    assert any("column" in e.get("details", {}) for e in all_of(legacy, "entry"))
    missing = provider.rename(Path(directory) / "missing-anchor")
    refused = script("site p12 0 0 within 100\n", "--sampler", missing, code=1)
    assert not sites(refused) and any("geographic anchor" in e for e in all_of(refused, "refused"))
    wrong = missing.rename(Path(directory) / "wrong-unit")
    refused = script("site p12 0 0\n", "--sampler", wrong, code=1)
    assert not sites(refused) and any("invalid irradiance" in e for e in all_of(refused, "refused"))
