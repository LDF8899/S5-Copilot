"""Run with python3 dev/test-switchlog.py under WSL/Linux. No camera or SD card required."""
from pathlib import Path
import subprocess
import sys
import tempfile
from import_switchlog import CURVES, transfer

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    exe = work/'test'
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    '-no-pie','-I',str(root/'AIDIAG/Luminol/sdk/include'),
                    str(root/'dev/test_duolog.c'),'-o',str(exe)],check=True)
    samples = subprocess.check_output([exe]).splitlines()
    assert len(samples)==len(CURVES)==7
    src = work/'card/DCIM/100_PANA'
    src.mkdir(parents=True)
    out = work/'import'
    for i,xml in enumerate(samples,1):
        (src/f'PANA{i:04}.MOV').write_bytes(bytes([i])*2048)
        (src/f'PANA{i:04}.XMP').write_bytes(xml)
    command=[sys.executable,str(root/'dev/import_switchlog.py'),str(work/'card'),str(out)]
    subprocess.run([*command,'--dry-run'],check=True,stdout=subprocess.PIPE)
    assert not out.exists()
    subprocess.run(command,check=True)
    for i,(_,suffix) in enumerate(CURVES.values(),1):
        for ext in ['MOV','XMP']:
            target = out/'100_PANA'/f'PANA{i:04}_{suffix}.{ext}'
            assert target.read_bytes()==(src/f'PANA{i:04}.{ext}').read_bytes()
    assert len(list(src.iterdir()))==14
    conflict=out/'100_PANA/PANA0001_ARRI_LogC3_EI800.MOV'
    conflict.write_bytes(b'keep')
    assert subprocess.run(command,capture_output=True).returncode==1
    assert conflict.read_bytes()==b'keep'
    m=src/'PANA0001.MOV'
    x=m.with_suffix('.XMP')
    for bad in (samples[1],samples[0].replace(b'0800',b'0801'),
                samples[0].replace(b'39B6DA0C',b'00000000'),samples[0].replace(b'ARRI',b'Fake')):
        x.write_bytes(bad)
        try:
            transfer(m,x,work/'invalid')
        except ValueError:
            pass
        else:
            raise AssertionError('mismatched sidecar accepted')
    assert not (work/'invalid').exists()
    print('PASS: card simulation, seven XMP round trips, dry run, collisions and mismatches')
