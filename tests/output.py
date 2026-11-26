#!/usr/bin/env python3
"""Check summary styling through a terminal and through a pipe."""
import errno
import json
import os
from pathlib import Path
import pty
import re
import subprocess
import tempfile

binary = os.getenv('FLOCC_TEST_BINARY', str(Path(__file__).resolve().parents[1] / 'flocc'))
ansi = re.compile(r'\x1b(?:\[[0-?]*[ -/]*[@-~]|\([0-9A-Za-z])')


def terminal_output(env, *args):
    master, slave = pty.openpty()
    try:
        # The fixture produces less than one PTY buffer of output.
        result = subprocess.run([binary, '-j', '1', *args], stdout=slave,
                                stderr=subprocess.PIPE, env=env, timeout=10)
        os.close(slave)
        slave = None
        chunks = []
        while True:
            try:
                chunk = os.read(master, 4096)
            except OSError as exc:
                if exc.errno != errno.EIO:
                    raise
                break
            if not chunk:
                break
            chunks.append(chunk)
        assert result.returncode == 0, result.stderr
        assert not result.stderr, result.stderr
        return b''.join(chunks).decode().replace('\r\n', '\n')
    finally:
        if slave is not None:
            os.close(slave)
        os.close(master)


def stable(text):
    return re.sub(r'^  T=.*\n', '', text, flags=re.MULTILINE)


with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp, 'sample.c')
    source.write_text('/* comment */\nint x;\n\n')
    env = dict(os.environ, TERM='xterm-256color')
    for name in ('NO_COLOR', 'CLICOLOR_FORCE', 'FORCE_COLOR'):
        env.pop(name, None)
    plain = subprocess.check_output([binary, '-j', '1', str(source)],
                                    env=env, text=True)
    assert '\x1b' not in plain
    colored = terminal_output(env, str(source))
    assert '\x1b[34m' in colored and '\x1b[35m' in colored
    assert '\x1b[1m' in colored
    assert stable(ansi.sub('', colored)) == stable(plain)
    assert '\x1b' not in ansi.sub('', colored)

    # NO_COLOR takes precedence over color-capable TERM and force variables.
    for overrides in ({'NO_COLOR': '1'}, {'NO_COLOR': '0'},
                      {'NO_COLOR': '1', 'FORCE_COLOR': '1'},
                      {'TERM': 'dumb'}, {'TERM': 'vt100'},
                      {'TERM': 'flocc-unknown-terminal'}, {'TERM': ''}):
        text = terminal_output(dict(env, **overrides), str(source))
        assert stable(text) == stable(plain), overrides
    no_term = env.copy()
    no_term.pop('TERM')
    assert stable(terminal_output(no_term, str(source))) == stable(plain)
    assert '\x1b[34m' in terminal_output(dict(env, NO_COLOR=''), str(source))

    output = Path(tmp, 'result.json')
    assert terminal_output(env, '--json', str(output), str(source)) == ''
    assert '\x1b' not in output.read_text()
    assert json.loads(output.read_text())[0]['Results'][0]['Code'] == 1
    assert terminal_output(env, str(Path(tmp)))  # A directory also gets styling.
    empty = Path(tmp, 'empty')
    empty.mkdir()
    assert terminal_output(env, str(empty)) == 'Nothing found.\n'

print('Output styling checks passed')
