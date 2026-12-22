
import os
import pathlib
import re
import resource
import shutil
import signal
import subprocess
import sys
import tempfile
import time
ROOT = pathlib.Path(__file__).resolve().parents[2]
os.chdir(ROOT)

def require(*names):
    missing = [name for name in names if shutil.which(name) is None]
    if missing:
        raise SystemExit('Missing tools: ' + ', '.join(missing))

def number(value):
    if not re.fullmatch('[1-9][0-9]{0,3}', value):
        raise SystemExit('Invalid count or duration')
    return int(value)

def output(mode):
    results_root = ROOT / 'results' / 'lab3'
    results_root.mkdir(parents=True, exist_ok=True)
    path = pathlib.Path(tempfile.mkdtemp(prefix=mode + '.', dir=results_root))
    print('Results:', path, flush=True)
    return path

def log_command(command, path, **kwargs):
    with path.open('w') as log_file:
        process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **kwargs)
        for line in process.stdout:
            print(line, end='', flush=True)
            log_file.write(line)
        return process.wait()

def tools():
    names = ('g++', 'make', 'python3', 'zzuf', 'afl-fuzz', 'afl-clang-fast++', 'gdb')
    for name in names:
        print(shutil.which(name) or 'MISSING ' + name)
    return int(any((shutil.which(name) is None for name in names)))


def zzuf(count):
    require('zzuf')
    results_dir = output('zzuf')
    seed = ROOT / 'Лабораторные/ЛР3/seeds_config/valid.conf'
    source = seed.read_bytes()
    target = ROOT / 'raw_debug'
    subprocess.run([target, '--check-config', seed], check=True)
    accepted = rejected = unexpected = changed = 0
    with (results_dir / 'status.csv').open('w') as report:
        report.write('seed,exit,changed\n')
        for seed_number in range(count):
            data = subprocess.run(['zzuf', '-s', str(seed_number), '-r', '0.001:0.038'],
                input=source,
                stdout=subprocess.PIPE,
                check=True).stdout
            mutated = data != source
            changed += mutated
            sample = results_dir / 'input.conf'
            sample.write_bytes(data)
            try:
                result = subprocess.run([target, '--check-config', sample],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    timeout=2)
                exit_code = result.returncode
                log = result.stdout
            except subprocess.TimeoutExpired as e:
                exit_code = 124
                log = error.stdout or b''
            report.write(f'{seed_number},{exit_code},{int(mutated)}\n')
            if exit_code == 0:
                accepted += 1
            elif exit_code == 1:
                rejected += 1
            else:
                unexpected += 1
                (results_dir / f'failure_{seed_number}.conf').write_bytes(data)
                (results_dir / f'failure_{seed_number}.log').write_bytes(log)
    summary = f'cases={count} mutated={changed} accepted={accepted} rejected={rejected} unexpected={unexpected}'
    print(summary)
    (results_dir / 'summary.txt').write_text(summary + '\n')
    return int(unexpected != 0 or changed == 0)


def afl(kind, seconds):
    require('afl-fuzz', 'afl-clang-fast++')
    if kind not in ('config', 'frame'):
        raise SystemExit('Use config or frame')
    results_dir = output('afl')
    defines = ['-DFUZZ_CONFIG'] if kind == 'config' else []
    source = 'config.cpp' if kind == 'config' else 'packet.cpp'
    target = results_dir / 'target'
    subprocess.run(['afl-clang-fast++', '-std=c++17', '-O1', '-g', '-DCS_RAW', '-I.', *defines, 'Лабораторные/ЛР3/fuzz.cpp', source, '-o', target],
        check=True)
    seeds = ROOT / f'Лабораторные/ЛР3/seeds_{kind}'
    exit_code = log_command(['afl-fuzz', '-i', seeds, '-o', results_dir / 'findings', '-V', str(seconds), '-t', '2000', '--', target],
        results_dir / 'afl.log',
        env={**os.environ, 'AFL_NO_UI': '1'})
    stats = list((results_dir / 'findings').rglob('fuzzer_stats'))
    (results_dir / 'summary.txt').write_text('\n'.join((stats_file.read_text() for stats_file in stats)))
    return exit_code or int(not stats)


def core():
    require('gdb')
    results_dir = output('core')
    binary = ROOT / 'raw_debug'
    _, hard = resource.getrlimit(resource.RLIMIT_CORE)
    resource.setrlimit(resource.RLIMIT_CORE, (hard, hard))
    pattern = pathlib.Path('/proc/sys/kernel/core_pattern').read_text()
    (results_dir / 'core_pattern.txt').write_text(pattern)
    with (results_dir / 'crash.log').open('wb') as log_file:
        child = subprocess.Popen([binary, '--crash-test'], cwd=results_dir, stdout=log_file, stderr=subprocess.STDOUT)
        exit_code = child.wait()
    status = f'PID={child.pid} exit={exit_code}'
    (results_dir / 'status.txt').write_text(status + '\n')
    print(status)
    if exit_code != -signal.SIGSEGV:
        return 2
    cores = [core_file for core_file in results_dir.iterdir() if core_file.is_file() and (core_file.name == 'core' or core_file.name.startswith('core.') or core_file.suffix == '.dmp') and (core_file.stat().st_size > 0)]
    if not cores and shutil.which('coredumpctl'):
        dump = results_dir / 'core.dump'
        for _ in range(5):
            subprocess.run(['coredumpctl', 'dump', str(child.pid), '--output', dump],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL)
            if dump.is_file() and dump.stat().st_size > 0:
                cores = [dump]
                break
            time.sleep(1)
    if not cores:
        print('Real core unavailable; check core_pattern and limits')
        return 2
    exit_code = log_command(['gdb', '-q', '-batch', '-ex', 'set pagination off', '-ex', 'bt', binary, cores[0]],
        results_dir / 'gdb_bt.txt')
    return exit_code or int('crash_test' not in (results_dir / 'gdb_bt.txt').read_text())
args = sys.argv[1:]
if args == ['tools']:
    sys.exit(tools())
if len(args) == 2 and args[0] == 'zzuf':
    sys.exit(zzuf(number(args[1])))
if len(args) == 3 and args[0] == 'afl':
    sys.exit(afl(args[1], number(args[2])))
if args == ['core']:
    sys.exit(core())
raise SystemExit('Invalid mode')
