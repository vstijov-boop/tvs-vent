"""Diacritics in L"..." literals need a UTF-8 BOM (or /utf-8 for that file), else AutoCAD prints
mojibake (user 2026-11-30: "zavrÅ¡eni"). Files compiled with /utf-8 in the vcxproj are listed there."""
import pathlib,re,unittest
ROOT=pathlib.Path(__file__).resolve().parents[1]
class Encoding(unittest.TestCase):
 def test_bom(self):
  utf8=set()
  for proj in ROOT.glob('TVS_Ventilation_*/*.vcxproj'):
   for m in re.finditer(r'<ClCompile Include="([^"]+)"[^>]*>(?:(?!</ClCompile>).)*?/utf-8',proj.read_text(encoding='utf-8-sig'),re.S):utf8.add(pathlib.Path(m.group(1)).name)
  bad=[]
  for f in list(ROOT.glob('TVS_Ventilation_ARX/**/*'))+list(ROOT.glob('TVS_Ventilation_DBX/**/*')):
   if f.suffix not in('.h','.cpp','.inl')or f.name in utf8:continue
   b=f.read_bytes()
   if b.startswith(b'\xef\xbb\xbf'):continue
   t=b.decode('utf-8',errors='replace')
   for line in t.split('\n'):
    s=line.strip()
    if s.startswith('//'):continue
    if re.search(r'L"[^"]*[^\x00-\x7f]',line) or re.search(r'_T\("[^"]*[^\x00-\x7f]',line):bad.append(f.name);break
  self.assertEqual(bad,[])
if __name__=='__main__':unittest.main()
class Clone(unittest.TestCase):
 """COPY / copy to another DWG of etaz and obilazak (2026-11-30)."""
 def test_clone(self):
  d=(ROOT/'TVS_Ventilation_DBX/OffsetAssemblyData.cpp').read_text(encoding='utf-8-sig')
  self.assertIn('if(es!=Acad::eOk&&es!=Acad::eAlreadyInDb)return es;',d)
  self.assertIn('if(bypass||status!=Valid){if(strip(dest.object())==Acad::eOk)',d)
  e=(ROOT/'TVS_Ventilation_DBX/TVS_Entity.cpp').read_text(encoding='utf-8-sig')
  self.assertNotIn('obilazak se ne prenosi kroz WBLOCK/INSERT',e);self.assertNotIn('obilazak se ne kopira kao sklop',e)
