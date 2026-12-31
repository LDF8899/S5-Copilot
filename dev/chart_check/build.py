"""Assemble a portable set of offline LP5/LP6 scripts and versioned curve data."""
import sys, csv, json, shutil, zipfile
from pathlib import Path
import numpy as np
HERE=Path(__file__).resolve().parent
DEV=HERE.parent
sys.path.insert(0,str(DEV))
from logcurve_fit import STOCK_D48, fnv_shadow, STOCK_W48
from resolve_switchlog import tables

BUILD=DEV.parent/'build'
OUT=BUILD/'SwitchLog-Check'
OUT.mkdir(exist_ok=True)
def build():
    cards={str(i):[] for i in (1,3,8)}
    with (BUILD/'SwitchLog-Charts/patches.csv').open(encoding='utf-8-sig') as f:
        for row in csv.DictReader(f):
            code=str(int(row['card'][:2]))
            if code in cards:cards[code].append([row['id'],*[int(row['roi_'+s]) for s in ('x0','y0','x1','y1')]])
    assert [len(v) for v in cards.values()]==[68,64,24]
    profiles={}
    for version,rows in [('原版',tables()),('R1',r1rows())]:
        for tag,name,slug,y in rows:
            codes=np.round(y*4092)/4
            assert fnv_shadow(STOCK_W48,(np.diff(codes)*4).astype(int))==int(tag,16)
            assert np.all(np.diff(codes[6:])>0)
            if tag in profiles:
                assert profiles[tag]['codes']==codes.tolist() and profiles[tag]['name']==name
                profiles[tag]['version']='两版共用'
            else:profiles[tag]=dict(name=name,codes=codes.tolist(),version=version)
    assert len(profiles)==12
    (OUT/'reference.json').write_text(json.dumps(dict(cards=cards,profiles=profiles,stock=(np.r_[0,np.cumsum(STOCK_D48)]/4).tolist()),ensure_ascii=False),encoding='utf8')
    for source in [DEV/'read-logprobe.py', HERE/'analyze.py',HERE/'使用说明.md',BUILD/'SwitchLog-Charts/SwitchLog电子色卡.html']:
        shutil.copy2(source,OUT/source.name)
    with zipfile.ZipFile(OUT.with_suffix('.zip'),'w',zipfile.ZIP_DEFLATED) as z:
        for p in OUT.iterdir():
            if p.is_file():z.write(p,p.name)

def r1rows():
    import importlib.util
    src=BUILD/'SwitchLog-R1/source/dev'
    spec=importlib.util.spec_from_file_location('r1tables',src/'resolve_switchlog.py')
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    spec=importlib.util.spec_from_file_location('r1import',src/'import_switchlog.py')
    other=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(other)
    module.CURVES=other.CURVES
    return list(module.tables())
if __name__=='__main__':build()
