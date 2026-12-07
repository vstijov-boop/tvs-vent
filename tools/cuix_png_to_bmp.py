"""Cuix za AutoCAD 2018: PNG ikone pretvorene u BMP (kao stare ikone menija, koje 2018 prikazuje).
Kolega sa AutoCAD 2018 (tamna tema) ne vidi nove PNG ikone ni kad imaju vezu u _rels/.rels (7. 12.).
Svaka slika X.png -> X.bmp (24 bit, prozirni pikseli na pozadinu 252,252,252 kao stare BMP ikone);
reference Name="X.png" u .cui dijelovima i Target="/X.png" u _rels/.rels se preusmjeravaju.
Koristi ga samo build za AutoCAD 2018 (radni folder buildа); cuix u repou ostaje sa PNG.
   python tools/cuix_png_to_bmp.py putanja.cuix [...]"""
import io, pathlib, re, sys, zipfile
from PIL import Image
BACK = (252, 252, 252)

def to_bmp(data):
    im = Image.open(io.BytesIO(data)).convert('RGBA')
    flat = Image.new('RGB', im.size, BACK)
    flat.paste(im, (0, 0), im)
    out = io.BytesIO(); flat.save(out, format='BMP'); return out.getvalue()

def convert(path):
    path = pathlib.Path(path)
    with zipfile.ZipFile(path) as z:
        entries = [(i, z.read(i.filename)) for i in z.infolist()]
    pngs = {i.filename for i, _ in entries if '/' not in i.filename and i.filename.lower().endswith('.png')}
    if not pngs:
        return 0
    ren = {n: n[:-4] + '.bmp' for n in pngs}
    names = {i.filename for i, _ in entries}
    clash = [b for b in ren.values() if b in names]
    if clash:
        raise SystemExit('BMP vec postoji: %s' % ', '.join(sorted(clash)))
    out = []
    for info, data in entries:
        n = info.filename
        if n in pngs:
            info = zipfile.ZipInfo(ren[n], info.date_time); data = to_bmp(data)
        elif n.endswith(('.cui', '.rels', '.xml')):
            text = data.decode('utf-8-sig'); bom = data.startswith(b'\xef\xbb\xbf')
            for p, b in ren.items():
                text = text.replace('Name="%s"' % p, 'Name="%s"' % b).replace('Target="/%s"' % p, 'Target="/%s"' % b)
            data = (b'\xef\xbb\xbf' if bom else b'') + text.encode('utf-8')
        out.append((info, data))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w') as z:
        for info, data in out:
            z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)
    path.write_bytes(buf.getvalue())
    # provjera: nijedna referenca na .png, svaka slika ima vezu
    with zipfile.ZipFile(path) as z:
        rels = z.read('_rels/.rels').decode('utf-8-sig')
        for n in z.namelist():
            if n.endswith('.cui'):
                assert not re.search(r'Name="[^"]+\.png"', z.read(n).decode('utf-8-sig')), n
            if '/' not in n and n.lower().endswith('.bmp'):
                assert 'Target="/%s"' % n in rels, n
    return len(pngs)

if __name__ == '__main__':
    for p in sys.argv[1:]:
        print('%s: PNG -> BMP %d' % (pathlib.Path(p).name, convert(p)))
