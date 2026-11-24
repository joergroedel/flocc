#!/usr/bin/env python3
"""Integration checks against the serial counter's output."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

binary = str(Path(__file__).resolve().parents[1] / 'flocc')
fixtures = {
    'a.c': '/* comment */\nint a;\n\n',
    'b.py': '# comment\nx = 1\n',
    'duplicate.h': '/* comment */\nint a;\n\n',
    'empty.txt': '',
    'last.txt': 'last line',
    'unknown.xyz': 'unknown\n',
    'ignored.o': 'ignored\n',
    '.hidden.c': 'hidden\n',
}

def run(*args):
    return subprocess.check_output([binary, *args], text=True)

with tempfile.TemporaryDirectory() as tmp:
    os.chdir(tmp)
    Path('input').mkdir()
    for name, content in fixtures.items():
        Path('input', name).write_text(content)
    jobs = [[], ['-j', '1'], ['--jobs', '2'], ['-j', '4']] if os.getenv('CHECK_JOBS') else [[]]
    baseline = None
    for opts in jobs:
        run(*opts, '--json', 'result.json', 'input')
        result = json.loads(Path('result.json').read_text())
        if baseline is None:
            baseline = result
        assert result == baseline
        root = result[0]
        entries = root['Entries']
        assert '.hidden.c' not in entries and 'ignored.o' not in entries
        assert entries['empty.txt']['Results'][0]['Code'] == 0
        assert entries['last.txt']['Results'][0]['Code'] == 1
        assert entries['a.c']['Results'][0]['Code'] == 1
        assert entries['a.c']['Results'][0]['Comment'] == 1
        assert sum(r['Files'] for r in root['Results']) == 5
        text = run(*opts, '--dump-unknown', 'input')
        assert '4 unique files (5 total)' in text
        assert '[.xyz]: 1' in text
        run(*opts, '--json', 'result.json', 'input/a.c', 'input/empty.txt')
        assert len(json.loads(Path('result.json').read_text())) == 2
        assert 'Nothing found.' in run(*opts, 'input/ignored.o')
    subprocess.check_call(['git', 'init', '-q', 'repo'])
    for name in ('a.c', 'b.py', 'duplicate.h', 'empty.txt', 'last.txt'):
        Path('repo', name).write_text(fixtures[name])
    subprocess.check_call(['git', '-C', 'repo', 'add', '.'])
    subprocess.check_call(['git', '-C', 'repo', '-c', 'user.name=Test',
                           '-c', 'user.email=test@example.com', 'commit', '-qm', 'fixture'])
    baseline = None
    for opts in jobs:
        run(*opts, '--repo', 'repo', '--json', 'git.json', 'HEAD', 'HEAD')
        result = json.loads(Path('git.json').read_text())
        assert result[0] == result[1]
        if baseline is None:
            baseline = result
        assert result == baseline
        assert sum(r['Files'] for r in result[0]['Results']) == 4
        assert '4 unique files (5 total)' in run(*opts, '--repo', 'repo', 'HEAD')
print('Integration checks passed')
