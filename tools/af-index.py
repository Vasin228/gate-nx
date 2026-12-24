"""af-index: validate and statically index the owner's pinned AMD64 shipping image. Never loads it."""
from pathlib import Path
import argparse, csv, json, os, sys, shutil, time
sys.dont_write_bytecode=True
HERE=Path(__file__).resolve().parent
sys.path[:0]=[str(HERE),str(HERE.parent/'vendor')]
from analysis import *
EXE='AbioticFactor/Binaries/Win64/AbioticFactor-Win64-Shipping.exe'
PDB=EXE[:-3]+'pdb'
PIN={'exe':'f42705a4e3e127a5e9e259dbb271b5323dcb940d39c7f067afa54bb1ef41f567','pdb':'da43cde4ec9901582db9d91ed9fc18586012e9acc08b9f6840696e94ec31f473','guid':'91fa700b-1976-d923-a4ee-074b27378ddb','age':1}
CAP=1_350_000_000
def j(v):return json.dumps(v,ensure_ascii=True,separators=(',',':'),sort_keys=True)
def require(cond,why):
    if not cond:raise ValueError(why)
class Streams:
    def __init__(self,outpath):
        self.p=outpath;self.items={};self.total=0;self.cap=CAP
    def output(self,name):
        s=Sink(self,name);self.items[name]=s;return s
    def csv(self,name,cols):
        w=csv.writer(self.output(name),lineterminator='\n');w.writerow(cols);return w
    def done(self):
        for f in self.items.values():f.close()
        return {k:{'bytes':f.n,'sha256':f.h.hexdigest(),'rows':f.rows} for k,f in sorted(self.items.items())}
class Sink:
    def __init__(self,owner,name):
        self.p=owner;self.h=hashlib.sha256();self.n=self.rows=0
        self.f=open(owner.p/name,'xb',buffering=1024*1024) if owner.p is not None else None
    def write(self,s):
        b=s.encode('utf8');self.n+=len(b);self.rows+=1;self.p.total+=len(b)
        if self.p.total>self.p.cap:raise ValueError('output size limit exceeded')
        self.h.update(b)
        if self.f:self.f.write(b)
        return len(s)
    def close(self):
        if self.f:self.f.close()
def acceptable_name(pub,name):
    if pub==name:return True
    c=name.split('::')
    return pub.startswith('?'+c[-1]+('@'+'@'.join(reversed(c[:-1])) if len(c)>1 else '')+'@@')
def phase(name):print(name,flush=True)
def safe_path(p):
    p=Path(p)
    require(p.is_absolute() and '..' not in p.parts,'an absolute path without parent traversal is required')
    if os.name=='nt':require(p.drive.lower()=='d:','D: only')
    for existing in [*reversed(p.parents),p]:
        try:st=existing.lstat()
        except FileNotFoundError:continue
        require(not existing.is_symlink() and not getattr(st,'st_file_attributes',0)&0x400,'no reparse points or symlinks in project/input paths')
    return p
def verify_stored(folder,manifest):
    for name,evidence in manifest.items():
        p=safe_path(folder/name)
        require(p.is_file() and p.stat().st_size==evidence['bytes'] and sha_file(p)==evidence['sha256'],'stored file missing, changed or truncated: '+name)
def run(args):
    for p in (args.plan,args.game,args.game/EXE,args.game/PDB,args.plan/'snapshot.json',args.plan/'symbols.csv',HERE,args.out or args.verify):
        safe_path(p)
    folder=args.plan.resolve();game=args.game.resolve();snap=json.loads((folder/'snapshot.json').read_text('utf-8-sig'))
    with (folder/'symbols.csv').open(encoding='utf-8-sig',newline='') as f:land=list(csv.DictReader(f))
    require(len(land)==57 and len({(i['name_without_signature'],i['pc_rva']) for i in land})==57,'invalid or duplicate landmark list')
    require((snap['rsds_guid'],snap['age'])==(PIN['guid'],PIN['age']),'changed snapshot identity')
    for key,rel in [('exe',EXE),('pdb',PDB)]:
        path=game/rel
        require(not path.is_symlink() and path.is_file() and snap['files'][rel]['sha256']==PIN[key] and path.stat().st_size==snap['files'][rel]['bytes'],'size, link or snapshot digest mismatch: '+key)
        require(sha_file(path)==PIN[key],'actual SHA-256 mismatch: '+key)
    pe=PE(game/EXE);m=MSF(game/PDB); require(pe.rsds()==m.identity()==(PIN['guid'],PIN['age']),'PE and PDB identities differ')
    sec=next(s for s in pe.sections if s['name']=='.text')
    require((pe.base,pe.size,sec['rva'],sec['raw'],sec['perms'])==(0x140000000,157405184,4096,110581760,'rx'),'different image layout')
    imp,stat=pe.imports();require(stat=={'normal':(41,1032),'delay':(15,346)},'import counts differ')
    unw,handlers,nunw,du=pe.unwind();require(nunw==473043,'unwind count differs')
    rel=pe.relocs();relkeys=[a for a,_ in rel]
    sy,mods,_=m.dbi();phase('identity, section and import gates passed; reading CodeView')
    tpi=Types(m,2);ipi=Types(m,4)
    pubs,procs,sp,thunks,data,counter,unmapped=read_symbols(m,pe,sy,mods,ipi);del ipi
    require(counter['public_records']==896048,'unexpected PDB public record count')
    phase('symbols joined; reconciling landmarks')
    reconciled=[]
    for row in land:
        a=int(row['pc_rva'],16);name=row['name_without_signature']
        matching=[p for _,p in pubs.get(a,()) if acceptable_name(p,name)]
        matches=[n for l,mi,t,n in procs.get(a,()) if n==name]
        observed=a in unw; ok=bool(matching or matches) and (row['pdata_start']=='YES')==observed
        reconciled.append((name,a,row['pdata_start'],int(observed),len(matching),len(matches),int(ok)))
    require(all(i[-1] for i in reconciled),'landmark alias or unwind mismatch, no derived report produced')
    require(len({i[1] for i in reconciled})==56 and sum(i[3] for i in reconciled)==53,'landmark set coverage differs')
    candidates,ranked=rank_leaves(pe,procs,unw,sp,thunks,tpi,mods)
    phase('candidate counts '+str(ranked))
    out=args.out.resolve() if args.out else None;private=(HERE.parent/'private').resolve()
    if os.name=='nt':require(all(x.drive.lower()=='d:' for x in (game,folder,HERE,private)+((out,) if out else ())), 'all locations must be on D:')
    if out:
        require(out.is_relative_to(private) and out!=private and not out.exists(),'need a new output directory under private/')
        private.mkdir(exist_ok=True)
        require(shutil.disk_usage(private).free>CAP+300_000_000,'not enough disk headroom')
        prior=sum(p.stat().st_size for p in private.rglob('*') if p.is_file())
        require(prior<CAP-650_000_000,'insufficient remaining project byte budget; use --verify')
        out.mkdir()
    sink=Streams(out)
    if out:sink.cap=CAP-prior
    sink.csv('unmapped_publics.csv',['section','offset','flags','unmapped_public_name']).writerows(unmapped)
    w=sink.csv('imports.csv',['kind','dll','symbol','iat_rva','provider','delay_proves_optional','dynamic_resolver'])
    for k,d,n,a in imp:w.writerow([k,d,n,a,imp_class(d),'no',int(dynamic_api(n))])
    iat={a:(d,n) for k,d,n,a in imp}
    w=sink.csv('landmarks.csv',['name','rva','expected_pdata','actual_pdata','public_matches','procedure_matches','consistent'])
    w.writerows(reconciled)
    w=sink.csv('modules.csv',['module_id','compiland_basename','module_symbol_bytes'])
    for i,(name,_,_,n) in enumerate(mods):w.writerow([i,filepart(name),n])
    proc_types=sorted({t for items in procs.values() for _,_,t,_ in items})
    w=sink.csv('procedure_types.csv',['type_index','leaf_kind','signature_or_unresolved'])
    for ti in proc_types:w.writerow([ti,tpi.record(ti)[0],j(tpi.func(ti))])
    del tpi
    w=sink.csv('relocations.csv',['rva','pe_type']);w.writerows(rel)
    seps={}
    for parent,vs in sp.items():
        for a,l in vs:seps[a]=(l,parent)
    starts=set(procs)|set(unw)|set(thunks)|set(seps)|handlers|{a for a,items in pubs.items() if any(flag&3 for flag,_ in items)}
    everything=sorted(starts|set(pubs)|set(data))
    fs=sink.output('functions.jsonl');cs=sink.csv('calls.csv',['owner','site','kind','target_rva_or_iat','dependency_class','import_name'])
    unk=sink.csv('unknown_targets.csv',['owner','site','reason','target_or_flow'])
    stats=Counter();phase('index and CFG edges: '+str(len(everything))+' address groups')
    for no,a in enumerate(everything):
        pv=procs.get(a,());pb=pubs.get(a,());uw=unw.get(a);dv=data.get(a,());th=thunks.get(a,());scp=pe.section(a)
        size,method=code_size(a,procs,unw,thunks,seps)
        kind=('thunk' if th else 'exception_handler' if a in handlers else 'split_range' if a in seps else 'procedure' if pv else 'unwind_range_only' if uw else 'public_code_no_range' if a in starts else 'data_or_noncode')
        rec={'rva':a,'k':kind,'sec':scp['index'] if scp else 0,'perm':scp['perms'] if scp else '', 'evidence':method,'confidence':('exact_pdb_range' if method=='procedure' else 'range_only' if size else 'identity_only')}
        if pb:rec['pub']=pb
        if pv:rec['proc']=pv
        if dv:rec['data']=dv
        if th:rec['thunk']=th
        if uw:rec['unwind']=uw
        if a in sp:rec['split']=sp[a]
        if a in seps:rec['split_parent']=seps[a][1]
        if len(pv)>1 or len(pb)>1:rec['shared_address']=True
        if size:
            rec['scan_end']=a+size
            lo=bisect.bisect_left(relkeys,a);hi=bisect.bisect_left(relkeys,a+size)
            if hi>lo:rec['reloc_slice']=[lo,hi]
        if pv and len({p[0] for p in pv})>1:rec['range_conflict']=True;stats['range_conflicts']+=1
        fs.write(j(rec)+'\n');stats[kind]+=1
        if size:scan(pe,a,size,starts,iat,cs,unk,stats)
        elif a in starts:unk.writerow([a,a,'no_proven_range',''])
        if no and no%200000==0:phase('indexed groups '+str(no))
    sink.output('candidate.json').write(j({'schema':'af-native-p1-1','ranked':ranked,'selected':candidates,'no_execution':True})+'\n')
    passed=all(candidates.values())
    result=dict(schema=1,build='p001-f42705a4',machine=pe.machine,image_base=pe.base,image_size=pe.size,sections=pe.sections,
                pin=PIN,imports=stat,unwind_records=nunw,unwind_duplicate_starts=du,relocation_count=len(rel),symbols=dict(counter),
                address_groups=len(everything),estimated_game_compilands=sum(filepart(x[0]).lower().startswith('module.abioticfactor.') for x in mods),
                modules=len(mods),landmark_rows=57,landmark_distinct=56,landmark_exact_unwind=53,landmark_no_unwind=4,stats=dict(stats),
                candidates_present=passed,scope='static P1; no native compilation, execution or game launch; CFG unresolved indirect edges retained; no dependency has been deemed optional')
    sink.output('summary.json').write(j(result)+'\n');manifest=sink.done()
    rendered=j({'files':manifest,'all_bytes':sum(r['bytes'] for r in manifest.values()),'schema':1})+'\n'
    if out:(out/'manifest.json').write_bytes(rendered.encode())
    else:
        expected=args.verify.read_bytes()
        require(rendered.encode()==expected,'independently regenerated bytes or row counts differ')
        verify_stored(args.verify.parent,manifest)
    phase(j({'complete':passed,'files':len(manifest),'bytes':sink.total,'hash_only':not bool(out),'manifest_sha256':hashlib.sha256(rendered.encode()).hexdigest()}))
    return 0 if passed else 2
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--game',type=Path,required=True);p.add_argument('--plan',type=Path,required=True);g=p.add_mutually_exclusive_group(required=True);g.add_argument('--out',type=Path);g.add_argument('--verify',type=Path)
    try:sys.exit(run(p.parse_args()))
    except (ValueError,OSError,struct.error,StopIteration) as e:
        print('af-index refused input or output:',e,file=sys.stderr);sys.exit(1)

