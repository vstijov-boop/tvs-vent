"""Etaz bez kosog dijela (2026-11-29): Lmin 0, koljena spojena direktno, bez zapisa sklopa."""
import pathlib,subprocess,tempfile,unittest
ROOT=pathlib.Path(__file__).resolve().parents[1]
def text(p):return (ROOT/p).read_text(encoding='utf-8-sig')
class Direct(unittest.TestCase):
 def test_plan(self):
  with tempfile.TemporaryDirectory() as d:
   exe=pathlib.Path(d)/'t';subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',str(ROOT/'tests/test_offset_direct.cpp'),'-o',str(exe)],check=True)
   self.assertIn('OK',subprocess.run([str(exe)],check=True,capture_output=True,text=True).stdout)
 def test_writer(self):
  s=text('TVS_Ventilation_ARX/OffsetService.h')
  self.assertIn('Policy():minimumStraightMm(0),minimumProjectionMm(.1){}',s)
  self.assertIn('if(!verified.direct){',s);self.assertIn('for(int j=0;j<3&&!verified.direct;++j){',s)
  self.assertTrue(text('geometry/OffsetOperation.h').isascii())
if __name__=='__main__':unittest.main()
