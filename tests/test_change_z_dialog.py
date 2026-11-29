"""Promjena kote Z (etaz) dialog, 2026-11-29: Vrh/Osa/Dno keep the new level, smallest change hint, colours, sketch dimensions."""
import pathlib,unittest,math
ROOT=pathlib.Path(__file__).resolve().parents[1]
def text(p):return (ROOT/p).read_text(encoding='utf-8-sig')
class ChangeZ(unittest.TestCase):
 def test_reference_switch(self):
  s=text('TVS_Ventilation_ARX/dgChangeZ.cpp')
  self.assertIn('ON_BN_CLICKED(IDC_ZRefTop, OnReference)',s)
  self.assertIn('const int ref = lastRef; const double h = height / 2;',s)   # the field keeps the meaning it was typed with
  self.assertIn('SetDlgItemText(IDC_NextZ, mm((axis + (ref == 1 ? h : ref == 2 ? -h : 0)) * tvsUnits::factor()));',s)
 def test_minimum(self):
  o=text('TVS_Ventilation_ARX/OffsetIntegrationCommand.h')
  self.assertIn('rise=2*g.radius*(1-std::cos(a))+integrationPolicy().minimumStraightMm*std::sin(a);',o)
  self.assertEqual(o.count('dg.minimum=[&]'),2)
  # user's example: 150x150, Ri 75 (R 150), 45 deg, no straight -> 88 mm (2750 - 2662)
  self.assertEqual(math.ceil(2*150*(1-math.cos(math.radians(45)))),88)
  s=text('TVS_Ventilation_ARX/dgChangeZ.cpp');self.assertIn('Najmanja promjena kote sa dva koljena',s)
 def test_look(self):
  s=text('TVS_Ventilation_ARX/dgChangeZ.cpp')
  self.assertIn('ON_WM_CTLCOLOR()',s);self.assertIn('dc->Polygon(&body[0], int(body.size()));',s)
  self.assertIn('L"etaž %.0f mm"',s);self.assertIn('L"kosi %.0f mm"',s)
if __name__=='__main__':unittest.main()
