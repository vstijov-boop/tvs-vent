"""Relationship (Type="Image") u _rels/.rels za svaku sliku u korijenu cuix paketa.
Ikone novih komandi (PNG, tools/add_new_commands_cuix.py) su bile u paketu bez veze u .rels; AutoCAD 2020
ih je ipak prikazivao, AutoCAD 2018 (tamna tema, kolega 7. 12.) nije. Slike koje je dodao AutoCAD imaju vezu.
   python3 tools/cuix_image_rels.py [putanja.cuix ...]   (bez argumenata: oba cuix-a iz Installer/)
Idempotentno: postojeće veze se ne diraju; Id nove veze je izveden iz imena slike (isti pri svakom pokretanju)."""
import hashlib, io, pathlib, re, sys, zipfile
ROOT = pathlib.Path(__file__).resolve().parents[1]
DEFAULT = [ROOT/'Installer'/'TVS_VENT'/'TVS_VENT.cuix', ROOT/'Installer'/'TVS_TOOLS'/'TVS_TOOLS.cuix']
IMAGE = ('.png', '.bmp')

def missing(names, rels):
    have = set(re.findall(r'Target="/([^"]+)"', rels))
    return [n for n in names if '/' not in n and n.lower().endswith(IMAGE) and n not in have]

def fix(path):
    path = pathlib.Path(path)
    with zipfile.ZipFile(path) as z:
        entries = [(i, z.read(i.filename)) for i in z.infolist()]
    names = [i.filename for i, _ in entries]
    k = names.index('_rels/.rels')
    raw = entries[k][1]
    bom = raw.startswith(b'\xef\xbb\xbf')
    rels = raw.decode('utf-8-sig')
    add = missing(names, rels)
    if not add:
        return 0
    new = ''.join('<Relationship Type="Image" Target="/%s" Id="R%s" />' % (n, hashlib.md5(n.encode('utf-8')).hexdigest()[:16]) for n in add)
    rels = rels.replace('</Relationships>', new + '</Relationships>')
    entries[k] = (entries[k][0], (b'\xef\xbb\xbf' if bom else b'') + rels.encode('utf-8'))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w') as z:
        for info, data in entries:
            z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)
    path.write_bytes(buf.getvalue())
    return len(add)

def main(argv):
    for p in (argv or DEFAULT):
        print('%s: dodato veza %d' % (pathlib.Path(p).name, fix(p)))

if __name__ == '__main__':
    main(sys.argv[1:])
