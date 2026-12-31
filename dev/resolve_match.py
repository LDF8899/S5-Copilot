"""Resolve 19 Studio utility. Set a technical LUT only on opt-in SWITCHLOG nodes."""
from pathlib import Path
import re
import xml.etree.ElementTree as ET

# Standalone Resolve script. Verify this mapping against import_switchlog in tests.
PROFILES = {
    '39B6DA0C': 'ARRI_LogC3_EI800', 'E097EEEC': 'ARRI_LogC4',
    '12F8E765': 'RED_Log3G10', '3AC4D7AD': 'Sony_S-Log3',
    '2712609C': 'Canon_C-Log3', 'D4A0AD7A': 'Nikon_N-Log', 'A2F7720A': 'DJI_D-Log',
}
S5 = '{urn:s5-copilot:duolog:1.0/}'
RDF = '{http://www.w3.org/1999/02/22-rdf-syntax-ns#}'


def matching_lut(movie):
    if movie.suffix.lower() not in ('.mp4','.mov') or not movie.is_file():
        return None
    side = movie.with_suffix('.XMP')
    if not side.exists():
        side = movie.with_suffix('.xmp')
    if not side.is_file() or side.stat().st_size>4096:
        return None
    xml=side.read_bytes()
    if b'<!' in xml or b'\x00' in xml:
        return None
    desc=ET.fromstring(xml).findall(f'./{RDF}RDF/{RDF}Description')
    if len(desc)!=1:
        return None
    a=desc[0].attrib
    slug=PROFILES.get(a.get(S5+'G48'))
    original=a.get(S5+'File','')
    if not slug or not re.fullmatch(r'[A-Z0-9_]{4}[0-9]{4}\.(MOV|MP4)',original):
        return None
    named=original[:-4]+'_'+slug+original[-4:]
    label=a.get('{http://ns.adobe.com/xap/1.0/}Label','')
    if (movie.name.upper() not in (original,named.upper()) or
            a.get(S5+'BytesHex')!=f'{movie.stat().st_size:016X}' or
            a.get(S5+'Gamut')!='V-Gamut' or label.replace(' ','').lower()!=slug.replace('_','').lower()):
        return None
    return f'SwitchLog_G48/S5_{slug}_to_VLog.cube'


def process(item,apply):
    media=item.GetMediaPoolItem()
    if not media:
        return 'SKIP no source'
    path=Path(media.GetClipProperty('File Path') or '')
    lut=matching_lut(path)
    if not lut:
        return 'SKIP no verified SwitchLog pair'
    graph=item.GetNodeGraph()
    if not graph or not graph.GetNumNodes() or graph.GetNodeLabel(1)!='SWITCHLOG':
        return 'SKIP label node 01 SWITCHLOG first'
    old=graph.GetLUT(1)
    if old is None:
        return 'SKIP unavailable LUT state'
    if old:
        return 'OK already set' if old.replace(chr(92),'/').endswith(lut) else 'SKIP existing LUT'
    tools=graph.GetToolsInNode(1)
    if tools is None or tools:
        return 'SKIP node contains tools or cannot inspect'
    if not apply:
        return 'PREVIEW '+lut
    if not graph.SetLUT(1,lut):
        return 'ERROR LUT not loaded '+lut
    actual=(graph.GetLUT(1) or '').replace(chr(92),'/')
    return ('SET ' if actual.endswith(lut) else 'CHECK readback ')+lut


def run(resolve,apply=False):
    project=resolve.GetProjectManager().GetCurrentProject()
    timeline=project and project.GetCurrentTimeline()
    if not timeline:
        raise RuntimeError('Open a timeline first')
    mode=project.GetSetting('colorScienceMode')
    if mode!='davinciYRGB':
        raise RuntimeError('Requires non-managed DaVinci YRGB. Project setting: '+str(mode))
    if apply:
        project.RefreshLUTList()
    for n in range(1,timeline.GetTrackCount('video')+1):
        for item in timeline.GetItemListInTrack('video',n) or []:
            try:
                result=process(item,apply)
            except (OSError,ValueError,ET.ParseError,TypeError,AttributeError) as exc:
                result='SKIP '+str(exc)
            print('V'+str(n),item.GetName(),result)


if __name__=='__main__':
    app=globals().get('resolve')
    if not app:
        import DaVinciResolveScript as dvr
        app=dvr.scriptapp('Resolve')
    run(app,apply=Path(__file__).stem=='SwitchLog_Apply')
