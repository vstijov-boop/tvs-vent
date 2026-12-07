# -*- coding: utf-8 -*-
"""Build za AutoCAD 2018: cuix sa BMP ikonama (tools/cuix_png_to_bmp.py; prijava 7. 12.: PNG ikone nevidljive u 2018)."""
import os, shutil, sys, tempfile, unittest, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
try:
    import PIL  # noqa: F401
except ImportError:
    PIL = None
class CuixPngToBmp(unittest.TestCase):
    def test_workflow_uses_it(self):
        with open(os.path.join(ROOT, '.github', 'workflows', 'build-autocad-2018.yml'), encoding='utf-8') as f:
            self.assertIn('python tools/cuix_png_to_bmp.py Installer/TVS_VENT/TVS_VENT.cuix Installer/TVS_TOOLS/TVS_TOOLS.cuix', f.read())
    @unittest.skipIf(PIL is None, 'PIL nije instaliran')
    def test_convert(self):
        sys.path.insert(0, os.path.join(ROOT, 'tools'))
        import cuix_png_to_bmp
        d = tempfile.mkdtemp()
        try:
            for rel in ('Installer/TVS_VENT/TVS_VENT.cuix', 'Installer/TVS_TOOLS/TVS_TOOLS.cuix'):
                p = os.path.join(d, os.path.basename(rel)); shutil.copy(os.path.join(ROOT, rel), p)
                self.assertGreater(cuix_png_to_bmp.convert(p), 0)
                with zipfile.ZipFile(p) as z:
                    self.assertIsNone(z.testzip())
                    self.assertFalse([n for n in z.namelist() if n.lower().endswith('.png')])
                    for n in z.namelist():
                        if n.endswith('.cui'): self.assertNotIn('.png"', z.read(n).decode('utf-8-sig'))
        finally:
            shutil.rmtree(d)
if __name__ == '__main__': unittest.main()
