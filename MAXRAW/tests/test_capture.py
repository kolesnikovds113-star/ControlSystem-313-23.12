#!/usr/bin/env python3
import os, signal, subprocess, sys, tempfile, time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    p=Path(d); raw=p/'raw_timed'
    raw.write_text('#!/usr/bin/env python3\nimport signal,time,sys\ndef stop(*args):\n print("INTERRUPTED evidence saved",flush=True);sys.exit(1)\nsignal.signal(signal.SIGTERM,stop)\nprint("READY node 1",flush=True)\nwhile True:time.sleep(.1)\n');raw.chmod(0o755)
    log=p/'node1.log'
    c=subprocess.Popen([sys.executable,str(ROOT/'tools/capture.py'),str(log),'1','999','10','0','no-such-iface','1000','sequential','1','1'],cwd=p,stdout=subprocess.DEVNULL)
    try:
        until=time.monotonic()+10
        while not log.exists() or 'READY node 1' not in log.read_text():
            assert c.poll() is None and time.monotonic()<until
            time.sleep(.025)
        c.send_signal(signal.SIGTERM);assert c.wait(timeout=5)==130
        assert 'INTERRUPTED evidence saved' in log.read_text()
        print('CAPTURE PASS: signal forwarded to child and final output retained')
    finally:
        if c.poll() is None:c.kill();c.wait()
