"""Observe selection, registration and lazy loads without altering JSON output."""
import json
from pathlib import Path
import subprocess

from test import REMEMBERED, line


def session(mode, registry, graph, commands=''):
    proc = subprocess.run(line('--json', '--no-session', '--tools', registry, '--graph-host', graph,
                               '--profile', 'test-profile', '--startup-report', mode),
                          input=commands, text=True, capture_output=True, timeout=20)
    assert proc.returncode == 0, proc.stderr
    events = [json.loads(row) for row in proc.stdout.splitlines()]
    assert events and all(isinstance(event, dict) for event in events)
    return proc.stderr


def main():
    root = Path(REMEMBERED.name)
    registry = root / 'tools.py'
    registry.write_text('print(\'{"tools":[{"name":"survey","usage":"survey","summary":"Test"}]}\')\n')
    graph = root / 'graph'
    calls = root / 'calls'
    graph.write_text('#!/usr/bin/env python3\n'
                     'import pathlib, sys\n'
                     'assert sys.argv[1:] == ["graph", "--profile", "test-profile", "--schema"]\n'
                     f'with pathlib.Path({str(calls)!r}).open("a") as log: print("schema", file=log)\n'
                     'print(\'{"module":"example","version":3,"extensions":[],"providers":[{"name":"sky","revision":2}]}\')\n')
    graph.chmod(0o700)
    for mode in ('quiet', 'auto'):
        text = session(mode, registry, graph)
        assert 'Graph profile' not in text and 'Tools ·' not in text and 'System loaded' not in text
    text = session('verbose', registry, graph)
    assert 'Graph profile · test-profile' in text and 'Tools · 1 registered · survey' in text, text
    assert not calls.exists() and 'Ray · loaded' not in text
    text = session('verbose', registry, graph, 'graph schema\n')
    assert 'example r3 · registered extensions 0, observation providers 1' in text, text
    assert 'provider · sky · 2' in text and calls.read_text().splitlines() == ['schema']
    registry.write_text('print(\'{"tools":[{}]}\')\n')
    text = session('verbose', registry, graph)
    assert 'Tool registration failed' in text and 'Tools ·' not in text, text


if __name__ == '__main__':
    main()
