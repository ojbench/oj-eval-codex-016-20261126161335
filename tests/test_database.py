"""Differential tests, including persistence, splits, merges, and page reuse."""
import pathlib
import random
import subprocess
import tempfile
import sys

binary = str(pathlib.Path(sys.argv[1]).resolve())
rng = random.Random(2697)
model = {}


def run(directory, commands):
    expected = []
    for command in commands:
        parts = command.split()
        op, key = parts[:2]
        if op == 'find':
            values = sorted(model.get(key, set()))
            expected.append(' '.join(map(str, values)) if values else 'null')
        elif op == 'insert':
            model.setdefault(key, set()).add(int(parts[2]))
        else:
            model.setdefault(key, set()).discard(int(parts[2]))
    result = subprocess.run([binary], cwd=directory,
                            input=str(len(commands)) + '\n' + '\n'.join(commands) + '\n',
                            text=True, capture_output=True, check=True)
    assert result.stdout.splitlines() == expected


with tempfile.TemporaryDirectory() as directory:
    keys = ['k' + str(i).zfill(6) for i in range(100000)]
    rng.shuffle(keys)
    run(directory, [f'insert {k} {i}' for i, k in enumerate(keys)] +
        [f'find {k}' for k in keys[::101]])
    run(directory, [f'insert same {i}' for i in range(20000)] +
        ['insert same -2147483648', 'insert same 2147483647', 'find same',
         'insert ' + 'z' * 64 + ' -1', 'find ' + 'z' * 64])
    commands = []
    for _ in range(80000):
        key = rng.choice(['same', 'a', 'b', 'c'])
        op = rng.choices(['insert', 'delete', 'find'], [49, 49, 2])[0]
        commands.append(f'{op} {key}' + (f' {rng.randrange(-1000, 21000)}' if op != 'find' else ''))
    run(directory, commands)
    entries = [(k, v) for k, values in model.items() for v in values]
    rng.shuffle(entries)
    for start in range(0, len(entries), 20000):
        run(directory, [f'delete {k} {v}' for k, v in entries[start:start + 20000]] +
            [f'find {k}' for k in keys[::997]] + ['find same'])
    run(directory, [f'insert {k} {i}' for i, k in enumerate(keys)] +
        [f'find {k}' for k in keys[::101]])
print('Passed differential tests across process restarts, full deletion, and reinsertion.')
