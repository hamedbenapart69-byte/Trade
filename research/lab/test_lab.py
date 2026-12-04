"""FIXTURE tests (synthetic arrays, NOT market data) verifying engine mechanics: next-open entry, costs, stop, no look-ahead."""
import sys, numpy as np, pandas as pd, unittest
sys.path.insert(0, __file__.rsplit("/",1)[0]); import lab
class T(unittest.TestCase):
    def test_entry_next_open_and_cost(self):
        o=np.array([100,100,110,110,110.]); h=o+1; l=o-1; c=np.array([100,105,110,110,110.])
        pos=np.array([0,1,1,0,0]); a=np.ones(5)
        br,tr=lab.run_pos(o,h,l,c,pos,a,None)
        self.assertEqual(len(tr),1); self.assertEqual((tr[0][0],tr[0][1]),(2,4))       # signal at close 1 -> fill open 2; exit signal close 3 -> open 4
        self.assertAlmostEqual(tr[0][3], 110/110-1-2*lab.COST, places=9)
    def test_stop_gap_aware(self):
        o=np.array([100,100,100,90,90.]); h=o+0.5; l=o-0.5; c=o.copy()
        pos=np.array([0,1,1,1,1]); a=np.full(5,2.0)
        br,tr=lab.run_pos(o,h,l,c,pos,a,2.0)   # stop = 100-4 = 96; bar 3 opens 90 (gap) -> fill at 90, not 96
        self.assertAlmostEqual(tr[0][3], 90/100-1-2*lab.COST, places=9)
    def test_costs_both_sides_in_bar_returns(self):
        o=np.full(6,100.); h=o+1; l=o-1; c=o.copy(); pos=np.array([0,1,1,0,0,0]); a=np.ones(6)
        br,tr=lab.run_pos(o,h,l,c,pos,a,None); self.assertAlmostEqual(br.sum(), -2*lab.COST, places=9)
    def test_pbo_random_is_near_half(self):
        rng=np.random.default_rng(0); M=rng.normal(0,0.01,(480,24)); self.assertTrue(0.3<lab.pbo_cscv(M)<0.7)
if __name__=="__main__": unittest.main()
