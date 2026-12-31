"""Copy confirmed SwitchLog clips to a separate directory, preserving the source card."""
from pathlib import Path
import argparse
import re
import shutil
import sys
import xml.etree.ElementTree as ET

S5 = '{urn:s5-copilot:duolog:1.0/}'
RDF = '{http://www.w3.org/1999/02/22-rdf-syntax-ns#}'
XMP = '{http://ns.adobe.com/xap/1.0/}'
CURVES = {
    '39B6DA0C': ('ARRI LogC3 EI 800', 'ARRI_LogC3_EI800'),
    'E097EEEC': ('ARRI LogC4', 'ARRI_LogC4'),
    '12F8E765': ('RED Log3G10', 'RED_Log3G10'),
    '3AC4D7AD': ('Sony S-Log3', 'Sony_S-Log3'),
    '2712609C': ('Canon C-Log3', 'Canon_C-Log3'),
    'D4A0AD7A': ('Nikon N-Log', 'Nikon_N-Log'),
    'A2F7720A': ('DJI D-Log', 'DJI_D-Log'),
}


def identify(movie, sidecar):
    if sidecar.stat().st_size > 4096:
        raise ValueError('XMP too large')
    xml = sidecar.read_bytes()
    if b'<!' in xml or b'\x00' in xml:
        raise ValueError('unexpected XMP markup')
    desc = ET.fromstring(xml).findall(f'./{RDF}RDF/{RDF}Description')
    if len(desc) != 1:
        raise ValueError('ambiguous XMP')
    attrs = desc[0].attrib
    curve = CURVES.get(attrs.get(S5+'G48'))
    if not curve or attrs.get(XMP+'Label') != curve[0] or attrs.get(S5+'Gamut') != 'V-Gamut':
        raise ValueError('unknown curve or label mismatch')
    if (attrs.get(S5+'File') != movie.name.upper() or
            attrs.get(S5+'BytesHex') != f'{movie.stat().st_size:016X}'):
        raise ValueError('source name or size mismatch')
    return curve[1], xml


def transfer(movie, sidecar, destination, dry_run=False):
    suffix, xml = identify(movie, sidecar)
    target = destination / f'{movie.stem}_{suffix}{movie.suffix}'
    xmp = target.with_suffix('.XMP')
    if target.exists() or xmp.exists():
        raise FileExistsError(target)
    if not dry_run:
        destination.mkdir(parents=True, exist_ok=True)
        created = []
        try:
            with movie.open('rb') as src, target.open('xb') as dst:
                created.append(target)
                shutil.copyfileobj(src, dst, 4*1024*1024)
            if target.stat().st_size != movie.stat().st_size or identify(movie, sidecar) != (suffix, xml):
                raise ValueError('source changed during transfer')
            with xmp.open('xb') as out:
                created.append(xmp)
                out.write(xml)
            shutil.copystat(movie, target)
        except BaseException:
            for path in reversed(created):
                path.unlink(missing_ok=True)
            raise
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='card root, DCIM or camera folder')
    parser.add_argument('destination', type=Path)
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    root = args.source.resolve()
    dest = args.destination.resolve()
    if not root.is_dir() or dest.is_relative_to(root):
        parser.error('Use an existing source and a separate destination outside it')
    if (root/'DCIM').is_dir():
        root /= 'DCIM'
    count = skipped = 0
    for movie in sorted(root.rglob('*')):
        if not re.fullmatch(r'[a-zA-Z0-9_]{4}[0-9]{4}\.(MOV|MP4)', movie.name, re.I):
            continue
        try:
            if movie.is_symlink() or not movie.is_file():
                raise ValueError('not a regular clip')
            sidecar = movie.with_suffix('.XMP')
            if not sidecar.exists():
                sidecar = movie.with_suffix('.xmp')
            if sidecar.is_symlink():
                raise ValueError('unexpected sidecar link')
            target = transfer(movie, sidecar, dest/movie.parent.relative_to(root), args.dry_run)
            print(movie, '->', target)
            count += 1
        except (OSError, ValueError, ET.ParseError) as exc:
            skipped += 1
            print('SKIP', movie, exc, file=sys.stderr)
    print('Preview' if args.dry_run else 'Copied', count, 'Skipped', skipped)
    return 1 if skipped or not count else 0


if __name__ == '__main__':
    sys.exit(main())
