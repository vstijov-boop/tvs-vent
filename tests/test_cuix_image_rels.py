# -*- coding: utf-8 -*-
"""Svaka slika u cuix paketu ima vezu (Relationship Type="Image") u _rels/.rels.
Bez nje AutoCAD 2018 ne prikazuje ikonu (prijava 7. 12.: nove PNG ikone nevidljive kod kolege, AutoCAD 2018)."""
import os, unittest, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
class CuixImageRels(unittest.TestCase):
    def test_all_images_related(self):
        for rel in ('Installer/TVS_VENT/TVS_VENT.cuix', 'Installer/TVS_TOOLS/TVS_TOOLS.cuix'):
            with zipfile.ZipFile(os.path.join(ROOT, rel)) as z:
                rels = z.read('_rels/.rels').decode('utf-8-sig')
                for n in z.namelist():
                    if '/' not in n and n.lower().endswith(('.png', '.bmp')):
                        self.assertIn('Target="/%s"' % n, rels, (rel, n))
    def test_tool_hooked(self):
        with open(os.path.join(ROOT, 'tools', 'add_new_commands_cuix.py'), encoding='utf-8') as f:
            self.assertIn('ir.fix(cuix)', f.read())
if __name__ == '__main__': unittest.main()
