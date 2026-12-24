"""Gate NX native entry: default is read-only. Actual build is opt-in and limited to a separately provisioned native Linux UE 5.4.4 host. No install or media output."""
import argparse,hashlib,json,os,platform,re,shutil,subprocess,sys
from pathlib import Path
PROJECT='GateNXUE'; PLUGINS=('GateNXVIntroProgress','GateNXOfficeInventory','GateNXCareer','GateNXOfficeCareerBridge')
TESTS=('GateNX.Boot.Project.Modules','GateNX.VIntro.Replay.Defaults','GateNX.Office.Inventory.Backpack','GateNX.Office.Workbench.MakeshiftBackpack','GateNX.Office.Continue.SlotProtocol','GateNX.Office.Continue.RejectUnboundWorld','GateNX.Office.Career.ReviewCancelNeeds')
PRIVATE_TEST='GateNX.VIntro.Replay.PrivateWorld'
PRIVATE_INLINES={'GateNXVIntroPrivateData.inl','GateNXVIntroContinuationPrivate.inl','GateNXVIntroCaptionsPrivate.inl'}
class Rejected(ValueError): pass
def check(ok,msg):
    if not ok: raise Rejected(msg)
def read_json(p):
    def strict(pairs):
        d={}
        for k,v in pairs:
            check(k not in d,'Duplicate JSON key '+k); d[k]=v
        return d
    return json.loads(p.read_text(encoding='utf-8-sig'),object_pairs_hook=strict)
def host_guard():
    check(sys.platform.startswith('linux') and 'microsoft' not in platform.release().lower() and 'WSL_INTEROP' not in os.environ,'This native Linux entry is not intended for Windows or WSL.')
def located(p):
    p=Path(p); blocked=r'^/(mnt|media)/(?:[a-z]/|[a-z]$)'; check(not re.match(blocked,str(p.absolute()).lower()),'Mounted Windows volumes are out of scope. Use a native Linux disk.'); p=p.resolve();check(not re.match(blocked,str(p).lower()),'Linked Windows volumes are out of scope.');return p
def source_files(root):
    root=located(root); out=[root/(PROJECT+'.uproject')];dirs=[root/'Source']
    for mod in PLUGINS:
        d=root/'Plugins'/mod;out.append(d/(mod+'.uplugin'));dirs.append(d/'Source')
    for d in dirs:
        check(d.is_dir() and not d.is_symlink(),'Missing/linked source directory '+str(d));
        for p in sorted(d.rglob('*')):
            check(not p.is_symlink() and p.resolve().is_relative_to(root),'Linked path refused: '+str(p));
            if p.is_file() and p.suffix.lower() in ('.h','.hpp','.cpp','.inl','.cs') and p.name not in PRIVATE_INLINES and not p.name.endswith(".private.inl"):out.append(p)
    for p in out:check(p.is_file() and not p.is_symlink() and p.resolve().is_relative_to(root),'Missing/outside project source: '+str(p))
    return out

def check_project(root):
    f=source_files(root);d=read_json(root/(PROJECT+'.uproject'))
    mods=d.get('Modules',[]);check(d.get('EngineAssociation')=='5.4' and [m for m in mods if m.get('Name')==PROJECT]==[{'Name':PROJECT,'Type':'Runtime','LoadingPhase':'Default'}],'Missing exact primary Runtime module or wrong engine association')
    plugins=d.get('Plugins',[]);names=[x.get('Name') for x in plugins];check(len(names)==len(set(names)),'Duplicate project plugin')
    for mod in PLUGINS:
        check(any(x.get('Name')==mod and x.get('Enabled') is True for x in plugins),'Required runtime plugin disabled: '+mod)
        pd=read_json(root/'Plugins'/mod/(mod+'.uplugin'));check(any(x.get('Name')==mod and x.get('Type')=='Runtime' for x in pd.get('Modules',[])),'Missing runtime plugin module: '+mod)
    check(any(x.get('Name')=='PythonScriptPlugin' and x.get('TargetAllowList')==['Editor'] for x in plugins),'Editor-only Python restriction lost')
    for n,t in [('GateNXUE','Game'),('GateNXUEEditor','Editor')]:
        s=(root/'Source'/(n+'.Target.cs')).read_text();check(re.search(r'\bclass\s+'+n+r'Target\s*:\s*TargetRules\b',s) and 'TargetType.'+t in s and 'BuildSettingsVersion.V5' in s and 'EngineIncludeOrderVersion.Unreal5_4' in s and 'ExtraModuleNames.Add("GateNXUE")' in s,'Inconsistent target '+n)
    target=(root/'Source/GateNXUE/GateNXUE.Build.cs').read_text();check(all('"'+m+'"' in target for m in PLUGINS),'Plugin dependencies missing in primary game module');
    cpp='\n'.join(p.read_text(encoding='utf-8-sig') for p in f if p.suffix=='.cpp');primary=re.findall(r'IMPLEMENT_PRIMARY_GAME_MODULE\s*\(\s*FDefaultGameModuleImpl\s*,\s*([A-Za-z0-9_]+)\s*,\s*"([^"]+)"',cpp)
    check(primary==[(PROJECT,PROJECT)],'There must be exactly one matching primary game module');ids=re.findall(r'IMPLEMENT_\w+_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"([^"]+)"',cpp)
    for t in TESTS+(PRIVATE_TEST,):check(ids.count(t)==1,'Required UE automation must be registered exactly once: '+t)
    return {'native_ue_executed':False,'runtime_plugins':list(PLUGINS),'primary_project_module':PROJECT,'targets':['GateNXUEEditor','GateNXUE'],'checked_source_members':len(f),'known_headless_tests':list(TESTS),'private_PIE_test_not_run_headless':PRIVATE_TEST}

def check_engine(base):
    base=located(base); engine=base/'Engine';ver=engine/'Build/Build.version';check(ver.is_file(),'No locally installed Unreal Engine Build.version; no UBT/editor run.')
    v=read_json(ver);version=tuple(v.get(x) for x in ('MajorVersion','MinorVersion','PatchVersion'));check(version==(5,4,4),'Installed engine is not exactly 5.4.4; found '+str(version))
    build=engine/'Build/BatchFiles/Linux/Build.sh';check(build.is_file() and os.access(build,os.X_OK),'Linux Build.sh is missing or not executable')
    for n in ('UnrealEditor-Cmd','UnrealEditor'):
        ed=engine/'Binaries/Linux'/n
        if ed.is_file() and os.access(ed,os.X_OK):
            with ed.open('rb') as f:header=f.read(4)
            if header==b'\x7fELF':return build,ed
    raise Rejected('A real executable Linux UnrealEditor(-Cmd) ELF was not found')

def plan(build,editor,project,reports):
    p=str(project/('GateNXUE.uproject'));r=str(reports);opts=['Development','-Project='+p,'-WaitMutex','-NoHotReloadFromIDE']
    return [[str(build),'GateNXUEEditor','Linux',*opts],[str(build),'GateNXUE','Linux',*opts],[str(editor),p,'-Unattended','-NoSplash','-NoSound','-NullRHI','-NoP4','-stdout','-FullStdOutLogOutput','-ExecCmds=Automation RunTest '+'+'.join(TESTS)+';Quit','-ReportExportPath='+r]]

def verify_receipt(root,target):
    f=root/'Binaries/Linux'/(target+'.target');check(f.is_file(),'UBT did not produce the new receipt '+target);v=read_json(f)
    check(v.get('TargetName')==target and v.get('Platform')=='Linux' and v.get('Configuration')=='Development','UBT receipt does not match the requested target/configuration: '+target)
    products=v.get('BuildProducts',[]);check(isinstance(products,list) and any(isinstance(row,dict) and row.get('Type') in ('Executable','DynamicLibrary') for row in products),'No built module or executable in receipt '+target)
    return {'target':target,'sha256':hashlib.sha256(f.read_bytes()).hexdigest()}

def parse_report(path,expected=TESTS):
    check(path.is_file(),'Real Unreal automation index.json is missing');v=read_json(path);tests=v.get('tests');check(isinstance(tests,list),'Unrecognized Unreal automation report; no tests array')
    found={}
    for t in tests:
        check(isinstance(t,dict),'Malformed test in automation index');n=t.get('fullTestPath');check(n in expected and n not in found,'Unexpected or duplicate automation result: '+str(n));check(t.get('state')=='Success' and t.get('errors',0)==0,'A requested test was not successful: '+str(n));found[n]=t.get('warnings',0)
    check(set(found)==set(expected),'Missing native automation result(s): '+', '.join(sorted(set(expected)-set(found))))
    for k in ('failed','notRun','inProcess'):check(v.get(k,0)==0,'Unreal did not finish cleanly: '+k)
    return {'passed':len(found),'reported_warnings':sum(found.values()),'names':sorted(found),'report_sha256':hashlib.sha256(path.read_bytes()).hexdigest()}

def run(root,engine,out):
    b,ed=check_engine(engine);out=located(out);check(not out.exists() and not out.is_relative_to(root) and not out.is_relative_to(engine) and out.parent.is_dir(),'Choose a new, empty, outside-of-project-and-engine output on a Linux disk; its parent must exist')
    out.mkdir();stage=out/'source';stage.mkdir();
    for p in source_files(root):
        dst=stage/p.relative_to(root);dst.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(p,dst)
    environment=dict(os.environ);home=out/'profile';tmp=out/'tmp';home.mkdir();tmp.mkdir();environment.update(HOME=str(home),XDG_CACHE_HOME=str(home/'cache'),XDG_CONFIG_HOME=str(home/'config'),XDG_DATA_HOME=str(home/'data'),XDG_STATE_HOME=str(home/'state'),DOTNET_CLI_HOME=str(home/'dotnet'),TMPDIR=str(tmp),DOTNET_CLI_TELEMETRY_OPTOUT='1',DOTNET_SKIP_FIRST_TIME_EXPERIENCE='1',PYTHONDONTWRITEBYTECODE='1');reports=out/'automation-report';receipt=[]
    for i,cmd in enumerate(plan(b,ed,stage,reports)):
        log=out/(['UBT-Editor.log','UBT-Game.log','Automation.log'][i]);
        with log.open('xb') as f:p=subprocess.run(cmd,cwd=stage,env=environment,stdout=f,stderr=subprocess.STDOUT,timeout=3600)
        check(p.returncode==0,'Native command failed; read '+str(log));
        if i<2:receipt.append(verify_receipt(stage,cmd[1]))
    verified={'native_linux_UE54_4_editor_and_game_built':True,'linux_automation':parse_report(reports/'index.json'),'receipts':receipt,'private_PIE_ran':False,'cooked_content_or_Win64_or_Switch_tested':False}
    (out/'native-verified.json').write_text(json.dumps(verified,indent=2)+'\n');return verified

def main():
    a=argparse.ArgumentParser(description=__doc__);a.add_argument('--project',type=Path,default=Path(__file__).resolve().parents[1]);a.add_argument('--engine',type=Path,help='Existing native Linux installation root (contains Engine/)');a.add_argument('--run',action='store_true',help='Opt in to actual UBT and Editor automation; no install');a.add_argument('--output',type=Path,help='New separate Linux run directory; required for --run');v=a.parse_args()
    try:
        host_guard();root=located(v.project);s=check_project(root)
        if v.run:
            check(v.engine and v.output,'Real build requires --engine and a new --output');s=run(root,located(v.engine),v.output)
        elif v.engine:
            b,e=check_engine(v.engine);s.update(verified_engine_version='5.4.4',native_run_requested=False,command_plan=plan(b,e,Path('<new-run>/source'),Path('<new-run>/automation-report')))
        else: s.update(verified_engine_version=None,note='Read-only source layout check. No engine was supplied, compiled or launched.')
        print(json.dumps(s,indent=2));return 0
    except (OSError,ValueError,TypeError,subprocess.TimeoutExpired) as e:
        print('REFUSED: '+str(e),file=sys.stderr);return 2
if __name__=='__main__':raise SystemExit(main())
