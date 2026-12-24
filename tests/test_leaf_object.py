"""Synthetic fixtures only. No CPU emulators, execution of ELF or game required."""
import unittest,sys,struct
from pathlib import Path
rt=Path(__file__).resolve().parents[1];sys.path[:0]=[str(rt/'tools'),str(rt/'vendor')]
from leafobject import *
class E(unittest.TestCase):
    def go(self,src):
        x=expr(bytes.fromhex(src),0x1000);code,spans=arm(x);obj=elf(code);y=decode_arm(elf_text(obj))
        self.assertEqual(y,{k:x[k] for k in ('offset','bit','invert','size')});return x,obj
    def test_synthetic_middle_bit(self):
        x,obj=self.go('8b 41 28 c1 e8 09 83 e0 01 c3');self.assertEqual((x['offset'],x['bit'],x['invert']),(40,9,False))
    def test_top_bit_alias(self):
        x,obj=self.go('8b 41 20 c1 e8 1f c3');self.assertEqual(x['bit'],31)
    def test_low_partial_reg(self):
        x,obj=self.go('8b 41 14 f6 d0 24 01 c3');self.assertEqual((x['bit'],x['invert']),(0,True))
    def test_long_form_address(self):
        x,obj=self.go('8b 81 01 20 00 00 c1 e8 06 83 e0 01 c3');self.assertEqual(x['offset'],8193)
    def test_reject_constant(self):
        with self.assertRaises(Unsupported):expr(bytes.fromhex('8b 01 83 e0 00 c3'),0)
    def test_reject_unknown_initial_acc(self):
        with self.assertRaises(Unsupported):expr(bytes.fromhex('83 e0 01 c3'),0)
    def test_reject_call(self):
        with self.assertRaises(Unsupported):expr(bytes.fromhex('e8 00 00 00 00 c3'),0)
    def test_reject_second_read(self):
        with self.assertRaises(Unsupported):expr(bytes.fromhex('8b 01 8b 41 04 83 e0 01 c3'),0)
    def test_reject_store_and_tls(self):
        for s in ('89 01 c3','65 8b 01 83 e0 01 c3'):
            with self.assertRaises(Unsupported):expr(bytes.fromhex(s),0)
    def test_reject_unbounded_return(self):
        with self.assertRaises(Unsupported):expr(bytes.fromhex('8b 01 c3'),0)
    def test_all_bit_positions_and_both_polarities(self):
        for k in range(32):
            for f in (False,True):
                for off in (0,8,508,16380,16387,65535):
                    x={'size':4,'offset':off,'bit':k,'invert':f}
                    self.assertEqual(decode_arm(elf_text(elf(arm(x)[0]))),x)
    def test_target_change_rejected(self):
        x={'size':4,'offset':12,'bit':5,'invert':True};code,_=arm(x)
        with self.assertRaises(Unsupported):decode_arm(code[:-4]+struct.pack('<I',0xd503201f)) # NOP instead of RET
        altered=struct.pack('<I',0xb9000c09)+code[4:] # STR rather than LDR
        with self.assertRaises(Unsupported):decode_arm(altered)
    def test_reject_wrong_machine(self):
        e=bytearray(elf(arm({'size':4,'offset':0,'bit':1,'invert':False})[0]));struct.pack_into('<H',e,18,62)
        with self.assertRaises(Unsupported):elf_text(e)
if __name__=='__main__':unittest.main()

