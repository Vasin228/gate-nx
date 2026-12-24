"""Independent, synthetic format/control-flow tests. Fixtures are NOT from a game."""
from pathlib import Path
import tempfile,unittest,sys,struct,csv,io,uuid,importlib.util
root=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(root/'tools'),str(root/'vendor')]
from formats import *
from analysis import scan,rank_leaves,imp_class,dynamic_api
class Image:
    base=0x140000000
    def __init__(self,body,beg=0x1000):self.b=body;self.beg=beg;self.s={'rva':beg,'file':0,'raw':len(body),'virtual':len(body),'index':1,'perms':'rx'}
    def section(self,a):return self.s if self.beg<=a<self.beg+len(self.b) else None
    def off(self,a,n=1):return a-self.beg
def xscan(code,iat=None,known=()):
    im=Image(code+b'\x90'*32);a=im.beg;main,err=io.StringIO(),io.StringIO();s=Counter()
    scan(im,a,len(code),set(known),iat or {},csv.writer(main),csv.writer(err),s)
    return list(csv.reader(io.StringIO(main.getvalue()))),list(csv.reader(io.StringIO(err.getvalue()))),s
class Formats(unittest.TestCase):
    def test_hash_stream(self):
        with tempfile.TemporaryDirectory(dir=root/'tmp') as td:
            p=Path(td)/'sample';p.write_bytes(b'abc')
            self.assertEqual(sha_file(p),hashlib.sha256(b'abc').hexdigest())
    def test_msf_scattered(self):
        pg=512;buf=bytearray(pg*5);buf[:32]=b'Microsoft C/C++ MSF 7.00\r\n\x1aDS\x00\x00\x00'
        d=struct.pack('<4I',2,0xffffffff,28,4)
        struct.pack_into('<6I',buf,32,pg,1,5,len(d),0,2);struct.pack_into('<I',buf,pg*2,3);buf[pg*3:pg*3+len(d)]=d
        g=uuid.UUID('11112222-3333-4444-8888-0123456789ab')
        struct.pack_into('<3I',buf,pg*4,20000404,1,2);buf[pg*4+12:pg*4+28]=g.bytes_le
        with tempfile.TemporaryDirectory(dir=root/'tmp') as td:
            p=Path(td)/'sample.pdb';p.write_bytes(buf)
            m=MSF(p);self.assertEqual(m.identity(),(str(g),2));m.m.close()
            struct.pack_into('<I',buf,pg*3+12,99);p.write_bytes(buf)
            with self.assertRaises(FormatError):MSF(p)
    def test_cv_record_bounds(self):
        self.assertEqual(list(records(b'\x02\x00\x10\x11')),[(0x1110,4,4)])
        with self.assertRaises(FormatError):list(records(b'\x09\x00\x10\x11'))
    def test_short_pe_rejected(self):
        # Checks no executable is loaded: only a malformed synthetic file is parsed.
        with tempfile.TemporaryDirectory(dir=root/'tmp') as td:
            p=Path(td)/'bad.dat';p.write_bytes(b'not an MZ image')
            with self.assertRaises(FormatError):PE(p)
class Edges(unittest.TestCase):
    def test_return_and_unreachable(self):
        c,e,s=xscan(bytes.fromhex('c3 e8 00 00 00 00'));self.assertFalse(c or e);self.assertEqual(s['decoded_instructions'],1)
    def test_direct_outside(self):
        c,e,s=xscan(bytes.fromhex('e8 0b 00 00 00 c3'),known=[0x1010]);self.assertEqual(c[0][2:5],['call',str(0x1010),'original']);self.assertFalse(e)
    def test_iat(self):
        c,e,s=xscan(bytes.fromhex('ff 15 0a 00 00 00 c3'),{0x1010:('kernel32.dll','GetProcAddress')})
        self.assertEqual(c[0][2:6],['iat_call',str(0x1010),'native_service_required','GetProcAddress']);self.assertEqual(s['dynamic_api_calls'],1);self.assertFalse(e)
    def test_indirect(self):
        c,e,s=xscan(bytes.fromhex('ff d0 c3'));self.assertFalse(c);self.assertEqual(e[0][2],'indirect_call')
    def test_unconditional_junk(self):
        c,e,s=xscan(bytes.fromhex('eb 05 e8 00 00 00 00 c3'));self.assertFalse(c or e);self.assertEqual(s['decoded_instructions'],2)
    def test_loop_terminates(self):
        c,e,s=xscan(bytes.fromhex('75 fe c3'));self.assertFalse(c or e);self.assertEqual(s['decoded_instructions'],2)
    def test_interior_target(self):
        c,e,s=xscan(bytes.fromhex('75 ff c3'));self.assertEqual(e[0][2],'entry_inside_instruction')
    def test_fallthrough_refused(self):
        c,e,s=xscan(bytes.fromhex('90'));self.assertEqual(e[0][2],'fallthrough_outside_proven_range')
    def test_direct_iat_is_not_indirect(self):
        c,e,s=xscan(bytes.fromhex('e8 0b 00 00 00 c3'),{0x1010:('kernel32.dll','Synthetic')});self.assertEqual(c[0][4],'blocked');self.assertEqual(e[0][2],'direct_execution_of_iat_data')
    def test_truncation(self):
        c,e,s=xscan(bytes.fromhex('0f'));self.assertEqual(e[0][2],'invalid_or_truncated')
    def test_unknown_dependency(self):
        c,e,s=xscan(bytes.fromhex('e9 0b 00 00 00'));self.assertEqual(c[0][4],'blocked')
        self.assertEqual(imp_class('unknown.dll'),'blocked_unverified_provider');self.assertTrue(dynamic_api('LoadLibraryW'))
class TypeStub:
    def __init__(self,r,args,this=0):self.r,self.a,self.t=r,args,this
    def func(self,n):return dict(ret=self.r,args=self.a,this=self.t,call=0,class_type=123 if self.t else 0)
    def record(self,i):return None,None
class Candidates(unittest.TestCase):
    def tryone(self,b,sig,part='integer'):
        im=Image(bytes.fromhex(b));procs={im.beg:[(len(im.b),0,0x1000,'TestOnly')]}
        return rank_leaves(im,procs,{}, {},{},sig,[('Module.AbioticFactor.Synthetic.cpp.obj','',0,0)])[0][part]
    def test_typed_identity(self):
        q=self.tryone('89 c8 c3',TypeStub(0x74,[0x74]));self.assertEqual(q['pattern'],'scalar_identity')
    def test_arg_changes(self):
        q=self.tryone('89 c8 83 c0 03 c3',TypeStub(0x74,[0x74]));self.assertEqual(q['pattern'],'scalar_arg_arithmetic');self.assertEqual(q['decoded_instructions'],3)
    def test_reject_uninitialized_read(self):
        self.assertIsNone(self.tryone('83 c0 01 c3',TypeStub(0x74,[])))
    def test_refuse_mutation(self):self.assertIsNone(self.tryone('89 01 c3',TypeStub(0x74,[0x74])))
    def test_refuse_wrong_width(self):self.assertIsNone(self.tryone('b0 01 c3',TypeStub(0x74,[])))
    def test_read_float(self):
        q=self.tryone('f3 0f 10 41 08 c3',TypeStub(0x40,[],123),'float');self.assertEqual(q['dependencies'][0]['bytes'],4)
    def test_field_write(self):
        q=self.tryone('89 51 08 c3',TypeStub(3,[0x74],123),'stateful');self.assertEqual(q['dependencies'][0]['access'],'write')
if __name__=='__main__':
    if sys.platform=='win32' and root.drive.lower()!='d:':raise SystemExit('D: only')
    scratch=root/'tmp'
    if scratch.is_symlink() or getattr(scratch,'is_junction',lambda:False)():raise SystemExit('refuse linked test scratch')
    scratch.mkdir(exist_ok=True)
    unittest.main()

