#!/usr/bin/env python3
"""Exercise the upstream v0.6.6 repository parser and icon loader with one JSON document."""
import pathlib
import subprocess
import sys
import os

root = pathlib.Path(sys.argv[1]).resolve()
fixture = pathlib.Path(sys.argv[2]).resolve()
test = root / "tests/run_repository_icons_tests.py"
source = test.read_text()
anchor = "    run('concurrent')\n"
if source.count(anchor) != 1:
    raise ValueError("Unexpected upstream test structure")
extra = """
    run('clear')
    unified = json.loads(Path(os.environ['PS5SAVEPLUS_FIXTURE']).read_text())
    unified['icons_url'] = source
    catalog.write_text(json.dumps(unified))
    listing = run('list', 'force')['sources'][0]
    assert len(listing['payloads']) == 1
    assert listing['payloads'][0]['name'] == 'PS5Save+'
    assert listing['payloads'][0]['version'] == 'v0.2b'
    assert listing['payloads'][0]['icon_key'] == 'ps5saveplus'
    assert len(listing['icons_revision']) == 64
    assert run('icons')['icons'] == unified['icons']
    print('PASS unified PS5Save+ catalog and self-referencing icon map')
"""
test.write_text(source.replace(anchor,anchor+extra))
subprocess.run([sys.executable,str(test)],cwd=root,env=dict(os.environ,PS5SAVEPLUS_FIXTURE=str(fixture)),check=True)
