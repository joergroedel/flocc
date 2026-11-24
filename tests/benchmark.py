#!/usr/bin/env python3
"""Warm-cache end-to-end benchmarks; pass a pre-change flocc binary."""
import argparse
import statistics
import subprocess
import tempfile
import time
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('baseline', type=Path)
parser.add_argument('--jobs', default='4')
parser.add_argument('--tokei', action='store_true')
args = parser.parse_args()
current = str(Path(__file__).resolve().parents[1] / 'flocc')
commands = [('before', [str(args.baseline.resolve()), '-j', args.jobs]),
            ('after', [current, '-j', args.jobs])]
if args.tokei:
    commands.append(('tokei', ['tokei', '--no-ignore', '-t', 'C']))
with tempfile.TemporaryDirectory(prefix='flocc-benchmark-') as tmp:
    root = Path(tmp)
    for name, files, lines in [('large', 128, 20000), ('small', 10000, 16)]:
        tree = root / name
        tree.mkdir()
        for i in range(files):
            (tree / ('file%d.c' % i)).write_text(
                ('/* comment */\nint value%d;\n\n' % i) * lines)
        # Only recognized visible files, with unique contents, in each tree.
        # Both tools therefore scan the same files without ignore-rule effects.
        for _, command in commands:
            subprocess.run(command + [str(tree)], check=True, stdout=subprocess.DEVNULL)
        samples = {label: [] for label, _ in commands}
        for repeat in range(5):
            for label, command in (commands if repeat % 2 else commands[::-1]):
                start = time.monotonic()
                subprocess.run(command + [str(tree)], check=True, stdout=subprocess.DEVNULL)
                samples[label].append(time.monotonic() - start)
        for label, values in samples.items():
            print('%s %s: %.4fs median' % (name, label, statistics.median(values)), flush=True)
