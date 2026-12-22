import pathlib, subprocess, tempfile, resource, signal
root=pathlib.Path(__file__).resolve().parents[2]
bin=root/'raw_debug';base=(root/'Лабораторные/ЛР3/seeds_config/valid.conf').read_bytes().strip()
cases=[(base,0),(b'# note\n'+base,0),(base.replace(b'--id 1',b'--id 0'),1),(base.replace(b'--nodes 3',b'--nodes 12'),1),(base.replace(b'--size 1000',b'--size 999'),1),(base+b' --port',1),(base+b' --unknown 1',1),(base+b'\0',1),(b' '*65537,1),(base+b' --local',1)]
with tempfile.TemporaryDirectory() as d:
 p=pathlib.Path(d)/'input.conf'
 for i,(data,expected) in enumerate(cases,1):
  p.write_bytes(data);r=subprocess.run([bin,'--check-config',p],capture_output=True,timeout=2);assert r.returncode==expected,(i,r.returncode,r.stderr);print(f'config {i}: PASS (exit {expected})')
 def no_core():resource.setrlimit(resource.RLIMIT_CORE,(0,0))
 r=subprocess.run([bin,'--crash-test'],preexec_fn=no_core,capture_output=True,timeout=2);assert r.returncode==-signal.SIGSEGV,r.returncode;print('Debug SIGSEGV: PASS (core disabled for this check only)')
 r=subprocess.run([root/'raw_cycles','--crash-test'],capture_output=True,timeout=2);assert r.returncode==1;print('Release crash flag rejected: PASS')
print('12 checks passed')
