"""Сравнение старой и новой программ на одинаковых искусственных пакетах и часах."""
import itertools
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BACKEND = ROOT / 'tests/network_scripted.cpp'


def build(source, destination, mode, revised):
    modules = ['main.cpp', 'config.cpp', 'packet.cpp']
    if revised:
        modules += ['runtime.cpp', 'exchange.cpp']
        modules += (
            ['fixed_cycles.cpp', 'results.cpp'] if mode == 'cycles'
            else ['timed_run.cpp', 'timed_results.cpp']
        )
    define = '-DCS_FIXED_CYCLES' if mode == 'cycles' else '-DCS_TIMED_CSV'
    subprocess.run([
        os.environ.get('CXX', 'g++'), '-std=c++17', '-O3', '-flto',
        '-DCS_RAW', define, '-I' + str(source),
        *(str(source / module) for module in modules),
        str(BACKEND), '-o', str(destination),
    ], check=True)


def run(binary, folder, mode, size, mixed, nodes, node):
    folder.mkdir(parents=True, exist_ok=True)
    output = folder / 'node.bin'
    env = {**os.environ, 'CS_SECONDS': '1', 'CS_EVIDENCE_MIB': '1',
           'CS_WORK_ROUNDS': '3', 'CS_ORDER': 'sequential'}
    env.pop('SCRIPT_MIXED', None)
    env.pop('SCRIPT_TIMED', None)
    if mixed:
        env['SCRIPT_MIXED'] = '1'
    if mode == 'timed':
        env['SCRIPT_TIMED'] = '1'
    command = [
        str(binary), '--id', str(node), '--nodes', str(nodes), '--interface', 'sim',
        '--iterations', '14', '--size', str(size), '--run', '123',
        '--timeout-us', '5000', '--idle-ms', '100', '--spin-batch', '8',
        '--output', str(output),
    ]
    completed = subprocess.run(command, env=env, capture_output=True, timeout=30)
    
    log = completed.stdout.decode().replace(str(output), 'OUTPUT')
    log = '\n'.join(line for line in log.splitlines() if not line.startswith('Runtime:'))
    files = {path.name: path.read_bytes() for path in folder.iterdir()}
    return completed.returncode, log, completed.stderr, files


def main():
    if len(sys.argv) != 2 or not (Path(sys.argv[1]) / 'main.cpp').is_file():
        raise SystemExit('Usage: python3 tests/compare_versions.py /path/to/old/MAXRAW')

    original = Path(sys.argv[1]).resolve()
    tested = 0
    with tempfile.TemporaryDirectory(prefix='maxraw-regression-') as directory:
        work = Path(directory)
        binaries = {}
        for label, source in (('original', original), ('revised', ROOT)):
            for mode in ('cycles', 'timed'):
                binary = work / f'{label}_{mode}'
                build(source, binary, mode, label == 'revised')
                binaries[label, mode] = binary

        scenarios = itertools.chain(
            itertools.product(['cycles'], [1000, 1401, 50000], [False, True], [3, 4]),
            itertools.product(['timed'], [1000, 1401], [False, True], [3]),
        )
        for mode, size, mixed, nodes in scenarios:
            for node in range(1, nodes + 1):
                name = f'{mode}-{size}-{int(mixed)}-{nodes}-{node}'
                old = run(binaries['original', mode], work / name / 'old',
                          mode, size, mixed, nodes, node)
                new = run(binaries['revised', mode], work / name / 'new',
                          mode, size, mixed, nodes, node)
                assert old == new, f'Outputs differ: {name}'
                assert old[0] == 0, f'Scripted experiment failed: {name}'
                tested += 1
                print('IDENTICAL', name, flush=True)

    print(f'TOTAL {tested} scenarios: identical data, logs and exit codes')


if __name__ == '__main__':
    main()
