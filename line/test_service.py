"""The session lives independently of stdin, displays and individual clients."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

line = Path(sys.argv[1]).absolute() / "ray_line"
bodies = Path(os.environ["BODIES"]).absolute()


def connect(endpoint):
    deadline = time.monotonic() + 15
    while True:
        client = socket.socket(socket.AF_UNIX)
        client.settimeout(10)
        try:
            client.connect(str(endpoint))
            return client
        except (FileNotFoundError, ConnectionRefusedError):
            client.close()
            if time.monotonic() >= deadline or service.poll() is not None:
                raise
            time.sleep(0.02)


def until(stream, key, value):
    for raw in stream:
        event = json.loads(raw)
        if event.get(key) == value:
            return event
    raise AssertionError(f"Disconnected before {key}={value}")


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    control, watch = root / "control", root / "watch"
    host = root / "host"
    # Keep the resolver busy until a new client proves the command loop still works.
    host.write_text("""#!/usr/bin/env python3
import sys, time
from pathlib import Path
assert sys.argv[1:] == ["graph", "--profile", "local", "--resolve", "cornell"]
while not Path(__file__).with_name("release").exists():
    time.sleep(.01)
print('{"id":"cornell"}')
""")
    host.chmod(0o700)
    args = [line, bodies / "system/kept-190.jsonl", "--headless", "--settings", root,
            "--generator", bodies / "build/bin/system", "--graph-host", host]
    for bad in ([], ["--socket", control, "--scene", "something"],
                ["--socket", control, "--watch-socket", control]):
        failure = subprocess.run(args + bad, capture_output=True, timeout=5, stdin=subprocess.DEVNULL)
        assert failure.returncode == 1 and failure.stderr and not control.exists()
    occupied = root / "existing"
    occupied.write_text("keep")
    failure = subprocess.run(args + ["--socket", control, "--watch-socket", occupied],
                             capture_output=True, timeout=5, stdin=subprocess.DEVNULL)
    assert failure.returncode == 1 and occupied.read_text() == "keep" and not control.exists()
    with subprocess.Popen(args + ["--socket", control, "--watch-socket", watch],
                          stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          env=dict(os.environ, DISPLAY="", WAYLAND_DISPLAY="")) as service:
        try:
            with connect(control) as user, user.makefile("rb") as commands:
                original = json.loads(commands.readline())["now"]
                with connect(watch) as viewer, viewer.makefile("rb") as events:
                    assert json.loads(events.readline())["now"] == original
                    viewer.sendall(b"quit yes\n")
                    assert not events.readline()
                user.sendall(b"hello first\nat p12\ngraph resolve cornell\n")
                assert until(commands, "changed", "graph")["to"]["pending"]
            with connect(control) as user, user.makefile("rb") as commands:
                now = json.loads(commands.readline())["now"]
                assert now["at"] == "p12" and now["graph"]["pending"]
                # A live walk must remain usable while the external graph host
                # is busy. Both clients see the same typed, completed entry.
                with connect(watch) as viewer, viewer.makefile("rb") as events:
                    assert json.loads(events.readline())["now"]["at"] == "p12"
                    user.sendall(b"graph walk star\ngraph walk p12 orbit\ngraph walk\n")
                    for expected in ("star", "p12", "p12"):
                        for raw in commands:
                            entry = json.loads(raw).get("entry", {})
                            if entry.get("done"):
                                break
                        walk = entry["details"]["walk"]
                        assert walk["id"] == expected and walk["at"] == "p12"
                        assert entry == until(events, "entry", entry)["entry"]
                        if expected == "star":
                            assert "p12" in walk["children"]
                        else:
                            assert walk["path"] == ["star","p12"]
                            assert walk["properties"]["orbit"] == dict(value=.993024, unit="au", origin="drawn")
                            if entry["command"].endswith("orbit"):
                                assert list(walk["properties"]) == ["orbit"]
                    with connect(control) as other, other.makefile("rb") as snapshot:
                        after = json.loads(snapshot.readline())["now"]
                        for key in ("at", "selection", "shown", "graph", "stated"):
                            assert after.get(key) == now.get(key)
                user.sendall(b"quit\n")
                until(commands, "confirm", True)
                (root / "release").touch()
                result = until(commands, "changed", "graph")["to"]
                assert result["result"]["id"] == "cornell" and not result["pending"]
                with connect(watch) as viewer, viewer.makefile("rb") as events:
                    assert json.loads(events.readline())["now"]["graph"] == result
                user.sendall(b"quit yes\n")
                assert service.wait(timeout=5) == 0 and not service.stdout.read()
        finally:
            if service.poll() is None:
                service.terminate()
