# -*- coding: utf-8 -*-
"""TVS_RESETKA: protoci poslije priključenja (korisnik 2026-12-07).
Ranije su oba komada podijeljenog kanala i T komad dobijali stari protok kanala (količina "na oba
kraja"). Sada: preračun mreže od ventilatora / zapamćenog kraja (tvsFlow::afterGrille), inače lokalno."""
import os,unittest
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
def text(p):
    with open(os.path.join(ROOT,p),encoding='utf-8-sig') as f:return f.read()
class GrilleFlows(unittest.TestCase):
    def test_after_grille(self):
        f=text('TVS_Ventilation_ARX/FlowCommand.h')
        self.assertIn('inline int afterGrille(AcDbDatabase* db,const AcDbObjectId& block,const wchar_t* command)',f)
        self.assertIn('equipmentFlows(side,el,r,fan,port,tol,command,true);',f)        # bez pitanja
        self.assertIn('equipmentFlows(net,el,r,start,port,tol,command,true);',f)
        self.assertIn('if(fanCut().port<0)unitEnd::save(db,net.nodes[root].id,el[root].ports[port]);',f)   # TVS_PROTOK pamti kraj
        self.assertIn('L"TVS_PROTOK_KORIJEN"',f)
        self.assertIn('if(fanIn(net,r.reached)>=0)return 0;',f)
    def test_grille_command(self):
        g=text('TVS_Ventilation_ARX/GrilleCommand.h')
        self.assertIn('#include "FlowCommand.h"',g)
        self.assertEqual(g.count('flowsAfter(db,blockId,'),3)                         # dno, kraj, lijevo / desno
        self.assertIn('s->Flow=qGrille;',g)
        self.assertIn('if(unitSide==0){d->Flow=F+qGrille;rest->Flow=F;}else{rest->Flow=F+qGrille;d->Flow=F;}',g)
        self.assertIn('if(atFirst>atLast+1e-6)unitSide=0;else if(atLast>atFirst+1e-6)unitSide=1;',g)
        self.assertNotIn('U vraća sve',g)
if __name__=='__main__':unittest.main()
