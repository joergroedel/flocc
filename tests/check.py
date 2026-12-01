#!/usr/bin/env python3
"""Integration checks against the serial counter's output."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

binary = os.getenv('FLOCC_TEST_BINARY', str(Path(__file__).resolve().parents[1] / 'flocc'))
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
    Path('input/.hidden/deep').mkdir(parents=True)
    Path('input/.hidden/deep/file.c').write_text('int hidden;\n')
    Path('Kconfig.test').write_text('config TEST\n')
    jobs = [[], ['-j', '1'], ['--jobs', '2'], ['-j', '4']] if os.getenv('CHECK_JOBS') else [[]]
    if os.getenv('CHECK_JOBS'):
        for value in ('0', '-1', 'no', '1x', '', '18446744073709551616'):
            bad = subprocess.run([binary, '--jobs', value, 'input'],
                                 capture_output=True, text=True)
            assert bad.returncode != 0 and 'Invalid worker count' in bad.stderr
    baseline = None
    baseline_text = None
    for opts in jobs:
        run(*opts, '--json', 'result.json', 'input')
        result = json.loads(Path('result.json').read_text())
        if baseline is None:
            baseline = result
        assert result == baseline
        root = result[0]
        entries = root['Entries']
        assert '.hidden' not in entries and '.hidden.c' not in entries and 'ignored.o' not in entries
        assert entries['empty.txt']['Results'][0]['Code'] == 0
        assert entries['last.txt']['Results'][0]['Code'] == 1
        assert entries['a.c']['Results'][0]['Code'] == 1
        assert entries['a.c']['Results'][0]['Comment'] == 1
        assert sum(r['Files'] for r in root['Results']) == 5
        run(*opts, '--json', 'hidden.json', 'input/.hidden')
        hidden = json.loads(Path('hidden.json').read_text())[0]
        assert hidden['Entries']['deep']['Entries']['file.c']['Results'][0]['Code'] == 1
        run(*opts, '--json', 'kconfig.json', 'Kconfig.test')
        kconfig = json.loads(Path('kconfig.json').read_text())[0]
        assert kconfig['Results'][0]['Type'] == 'Kconfig'
        assert kconfig['Results'][0]['Code'] == 1
        text = run(*opts, '--dump-unknown', 'input')
        assert '4 unique files (5 total)' in text
        assert '[.xyz]: 1' in text
        stable_text = re.sub(r'^  T=.*\n', '', text, flags=re.MULTILINE)
        if baseline_text is None:
            baseline_text = stable_text
        assert stable_text == baseline_text
        run(*opts, '--json', 'result.json', 'input/a.c', 'input/empty.txt')
        assert len(json.loads(Path('result.json').read_text())) == 2
        assert 'Nothing found.' in run(*opts, 'input/ignored.o')
        error = subprocess.run([binary, *opts, 'missing'], capture_output=True, text=True)
        assert error.returncode != 0
        assert 'Can not access path' in error.stderr
        recovered = subprocess.run([binary, *opts, '--json', 'recovered.json',
                                    'missing', 'input/a.c'], capture_output=True, text=True)
        assert recovered.returncode != 0
        assert len(json.loads(Path('recovered.json').read_text())) == 1
    special = '"\\' + ''.join(chr(c) for c in range(1, 32)) + 'é'
    source = Path('source' + special)
    directory = 'directory' + special
    filename = 'file' + special + '.c'
    (source / directory).mkdir(parents=True)
    (source / directory / filename).write_text('int escaped;\n')
    for opts in jobs:
        run(*opts, '--json', 'escaped.json', str(source))
        escaped = json.loads(Path('escaped.json').read_text())[0]
        assert escaped['Source'] == str(source)
        assert list(escaped['Entries']) == [directory]
        entries = escaped['Entries'][directory]['Entries']
        assert list(entries) == [filename]
        assert entries[filename]['Results'][0]['Code'] == 1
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
    Path('repo/b.py').write_text(fixtures['b.py'] + 'y = 2\n')
    subprocess.check_call(['git', '-C', 'repo', 'add', '.'])
    subprocess.check_call(['git', '-C', 'repo', '-c', 'user.name=Test',
                           '-c', 'user.email=test@example.com', 'commit', '-qm', 'second'])
    for opts in jobs:
        run(*opts, '--repo', 'repo', '--json', 'revisions.json', 'HEAD~1', 'HEAD')
        before, after = json.loads(Path('revisions.json').read_text())
        assert after['Entries']['b.py']['Results'][0]['Code'] == before['Entries']['b.py']['Results'][0]['Code'] + 1
    nested_files = {
        'same.c': 'int root_path;\n',
        'left/same.c': 'int left_path;\nint left_more;\n',
        'right/deep/same.c': 'int right_path;\nint right_more;\nint right_last;\n',
        'right/deep/copy.c': 'int left_path;\nint left_more;\n',
    }
    for name, content in nested_files.items():
        path = Path('repo', name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
    subprocess.check_call(['git', '-C', 'repo', 'add', '.'])
    subprocess.check_call(['git', '-C', 'repo', '-c', 'user.name=Test',
                           '-c', 'user.email=test@example.com', 'commit', '-qm', 'nested'])
    for opts in jobs:
        run(*opts, '--repo', 'repo', '--json', 'tree.json', 'HEAD')
        tree = json.loads(Path('tree.json').read_text())[0]
        entries = tree['Entries']
        assert entries['same.c']['Results'][0]['Code'] == 1
        left = entries['left']
        deep = entries['right']['Entries']['deep']
        assert left['Entries']['same.c']['Results'][0]['Code'] == 2
        assert deep['Entries']['same.c']['Results'][0]['Code'] == 3
        assert deep['Entries']['copy.c']['Results'][0]['Code'] == 2
        assert sum(r['Files'] for r in tree['Results']) == 7
        assert sum(r['Code'] for r in tree['Results']) == 10
        assert sum(r['Files'] for r in left['Results']) == 1
        assert sum(r['Code'] for r in left['Results']) == 2
        for node in (entries['right'], deep):
            assert sum(r['Files'] for r in node['Results']) == 1
            assert sum(r['Code'] for r in node['Results']) == 3
    Path('unknown-first').mkdir()
    Path('unknown-first/a.xyz').write_text('int known;\n')
    Path('unknown-first/b.c').write_text('int known;\n')
    for opts in jobs:
        text = run(*opts, '--dump-unknown', 'unknown-first')
        assert '1 unique files (1 total)' in text and '[.xyz]: 1' in text
        run(*opts, '--json', 'unknown.json', 'unknown-first')
        assert len(json.loads(Path('unknown.json').read_text())[0]['Entries']) == 2
    Path('input/nested').mkdir()
    Path('input/nested/child.c').write_text('int child;\n')
    for opts in jobs:
        run(*opts, '--json', 'nested.json', 'input/nested')
        nested = json.loads(Path('nested.json').read_text())[0]
        assert nested['Entries']['child.c']['Results'][0]['Code'] == 1
    error = subprocess.run([binary, '--repo', 'repo', 'not-a-revision'],
                           capture_output=True, text=True)
    assert error.returncode != 0
    assert 'Error:' in error.stderr
print('Integration checks passed')
