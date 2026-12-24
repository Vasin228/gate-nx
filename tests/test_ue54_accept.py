"""Harness tests only, without any real or imitation Unreal executable being run."""
import contextlib,copy,importlib.util,io,json,os,shutil,subprocess,sys,tempfile,unittest
from pathlib import Path
from unittest import mock
SELF=Path(__file__).resolve().parents[1]; spec=importlib.util.spec_from_file_location('gate_ue54_accept',SELF/'tools/ue54_accept.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
class Entry(unittest.TestCase):
 def setUp(self):self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup);self.p=Path(self.tmp.name)
 def js(self,p,data):p.parent.mkdir(parents=True,exist_ok=True);p.write_text(json.dumps(data));return p
 def fix(self):
  path=self.p/'project';path.mkdir();
  for f in m.source_files(SELF):
   dest=path/f.relative_to(SELF);dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,dest)
  return path
 def report(self):return {'failed':0,'notRun':0,'inProcess':0,'tests':[{'fullTestPath':t,'state':'Success','errors':0,'warnings':0} for t in m.TESTS]}
 def test_shipped_layout(self):self.assertEqual(m.check_project(SELF)['known_headless_tests'],list(m.TESTS))
 def test_source_only_never_marks_native_execution(self):self.assertFalse(m.check_project(SELF)['native_ue_executed'])
 def test_dedicated_private_PIE_never_in_headless(self):self.assertNotIn(m.PRIVATE_TEST,m.TESTS);self.assertEqual(len(m.TESTS),7)
 def test_missing_game_target_fails(self):p=self.fix();(p/'Source/GateNXUE.Target.cs').unlink();self.assertRaises(OSError,m.check_project,p)
 def test_module_cannot_be_editor_only(self):p=self.fix();proj=p/'GateNXUE.uproject';d=json.loads(proj.read_text());d['Modules'][0]['Type']='Editor';self.js(proj,d);self.assertRaises(m.Rejected,m.check_project,p)
 def test_preserving_four_plugins_is_required(self):
  p=self.fix();proj=p/'GateNXUE.uproject';original=m.read_json(proj)
  for mod in m.PLUGINS:
   v=copy.deepcopy(original);next(q for q in v['Plugins'] if q['Name']==mod)['Enabled']=False;self.js(proj,v)
   with self.subTest(mod=mod),self.assertRaises(m.Rejected):m.check_project(p)
 def test_missing_real_automation_name_detected(self):p=self.fix();f=p/'Source/GateNXUE/Private/Tests/GateNXProjectBootTests.cpp';f.write_text(f.read_text().replace(m.TESTS[0],'GateNX.Boot.NotTheSame'));self.assertRaises(m.Rejected,m.check_project,p)
 def test_source_staging_skips_private_assets_and_compiled_output(self):
  p=self.fix();d=p/'Plugins'/m.PLUGINS[0]/'Source'
  for n in list(m.PRIVATE_INLINES)+['fake.uasset','fake.so','raw.tsv','Extra.private.inl']:(d/n).write_text('not a source input')
  f=m.source_files(p);self.assertTrue(all(x.name not in m.PRIVATE_INLINES and not x.name.endswith(".private.inl") and x.suffix not in ('.uasset','.so','.tsv') for x in f))
 def test_link_leaving_project_is_refused(self):p=self.fix();x=self.p/'foreign-source.h';x.write_text('');(p/'Source/L.h').symlink_to(x);self.assertRaises(m.Rejected,m.check_project,p)
 def test_refuse_missing_engine_instead_of_claiming_build(self):self.assertRaises(m.Rejected,m.check_engine,self.p)
 def test_reject_other_engine_versions(self):
  for triple in [(5,4,0),(5,4,3),(5,4,5),(5,5,4),(4,4,4)]:
   self.js(self.p/'Engine/Build/Build.version',dict(zip(('MajorVersion','MinorVersion','PatchVersion'),triple)))
   with self.subTest(triple=triple),self.assertRaisesRegex(m.Rejected,'not exactly'):m.check_engine(self.p)
 def test_version_without_actual_editor_refused(self):
  self.js(self.p/'Engine/Build/Build.version',dict(MajorVersion=5,MinorVersion=4,PatchVersion=4));b=self.p/'Engine/Build/BatchFiles/Linux/Build.sh';b.parent.mkdir(parents=True);b.write_text('');b.chmod(0o700);e=self.p/'Engine/Binaries/Linux/UnrealEditor';e.parent.mkdir(parents=True);e.write_text('DELIBERATE NON-ELF FIXTURE');e.chmod(0o700);self.assertRaises(m.Rejected,m.check_engine,self.p)
 def test_windows_and_wsl_both_refused_before_any_file_io(self):
  with mock.patch.object(sys,'platform','win32'),self.assertRaises(m.Rejected):m.host_guard()
  with mock.patch.object(m.platform,'release',return_value='5.15.0-microsoft-standard-WSL2'),self.assertRaises(m.Rejected):m.host_guard()
 def test_mounted_drive_refused(self):self.assertRaises(m.Rejected,m.located,'/mnt/d/UE/NoAccess')
 def test_explicit_command_plan(self):
  d=self.p/'path with spaces';p=m.plan(d/'Build.sh',d/'UnrealEditor',d,d/'report');self.assertEqual([x[1] for x in p[:2]],['GateNXUEEditor','GateNXUE']);self.assertEqual(p[2][1],str(d/'GateNXUE.uproject'));self.assertIn('-NoSound',p[2]);self.assertIn('-NullRHI',p[2]);self.assertNotIn('PrivateWorld',' '.join(p[2]));self.assertIn('-ReportExportPath='+str(d/'report'),p[2]);self.assertEqual(len(p),3)
 def test_missing_receipt_fails_closed(self):self.assertRaises(m.Rejected,m.verify_receipt,self.p,'GateNXUE')
 def test_receipt_identity_and_products(self):
  v={'TargetName':'GateNXUE','Platform':'Linux','Configuration':'Development','BuildProducts':[{'Path':'$(ProjectDir)/Binaries/Linux/GateNXUE','Type':'Executable'}]};p=self.js(self.p/'Binaries/Linux/GateNXUE.target',v);self.assertEqual(m.verify_receipt(self.p,'GateNXUE')['target'],'GateNXUE')
  for k,val in [('TargetName','UnrealEditor'),('Configuration','Shipping'),('Platform','Win64'),('BuildProducts',[])]:
   self.js(p,{**v,k:val});self.assertRaises(m.Rejected,m.verify_receipt,self.p,'GateNXUE')
 def test_report_exact_unambiguous_names(self):p=self.js(self.p/'index.json',self.report());self.assertEqual(m.parse_report(p)['passed'],len(m.TESTS))
 def test_report_impostors_truncated_or_duplicate_failed(self):
  for change in ['partial','duplicate','private','not-run','failed','errors','count','stale-empty']:
   v=self.report();ts=v['tests'];
   if change=='partial':ts.pop()
   if change=='duplicate':ts.append(ts[0])
   if change=='private':ts[0]['fullTestPath']=m.PRIVATE_TEST
   if change=='not-run':ts[0]['state']='NotRun'
   if change=='failed':ts[0]['state']='Fail'
   if change=='errors':ts[0]['errors']=1
   if change=='count':v['failed']=1
   if change=='stale-empty':ts.clear()
   p=self.js(self.p/'index.json',v)
   with self.subTest(change=change),self.assertRaises(m.Rejected):m.parse_report(p)
 def test_unknown_report_schema_or_duplicate_key_refused(self):
  p=self.p/'index.json';p.write_text('{"tests": [], "tests": []}');self.assertRaises(m.Rejected,m.parse_report,p);self.js(p,{'results':7});self.assertRaises(m.Rejected,m.parse_report,p)
 def test_existing_output_directory_must_survive(self):
  p=self.fix();d=self.p/'earlier';d.mkdir();f=d/'user-file.txt';f.write_text('KEEP');
  with mock.patch.object(m,'check_engine',return_value=('never-execute','never-execute')),mock.patch.object(subprocess,'run',side_effect=AssertionError),self.assertRaises(m.Rejected):m.run(p,self.p/'engine',d)
  self.assertEqual(f.read_text(),'KEEP')
 def test_commandline_read_only_preflight(self):
  r=subprocess.run([sys.executable,'-B',SELF/'tools/ue54_accept.py','--project',SELF],capture_output=True,check=True);s=json.loads(r.stdout);self.assertIsNone(s['verified_engine_version']);self.assertFalse(s['native_ue_executed']);self.assertEqual(s['targets'],['GateNXUEEditor','GateNXUE'])
 def test_commandline_nonexistent_editor_refused_without_writes(self):
  out=self.p/'never-created';r=subprocess.run([sys.executable,'-B',SELF/'tools/ue54_accept.py','--project',SELF,'--engine',self.p/'missing','--run','--output',out],capture_output=True);self.assertEqual(r.returncode,2);self.assertIn(b'no UBT/editor run',r.stderr);self.assertFalse(out.exists())
if __name__=='__main__':unittest.main(verbosity=2)
