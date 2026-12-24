"""Emit one strictly validated, game-specific offline AArch64 ET_REL from a passed P1 integer candidate."""
import argparse,hashlib,importlib.util,json,struct,sys
from pathlib import Path
HERE=Path(__file__).resolve().parent
sys.path[:0]=[str(HERE),str(HERE.parent/'vendor')]
spec=importlib.util.spec_from_file_location('afindex',HERE/'af-index.py');idx=importlib.util.module_from_spec(spec);spec.loader.exec_module(idx)
from leafobject import expr,arm,decode_arm,elf,elf_text,insist
from formats import PE,MSF,sha_file

def run(a):
    for p in (a.game,a.game/idx.EXE,a.game/idx.PDB,a.manifest,a.manifest.parent/'candidate.json',a.out,HERE):idx.safe_path(p)
    pr=(HERE.parent/'private').resolve();insist(a.out.resolve().is_relative_to(pr) and a.out!=pr and not a.out.exists(),'private new output required')
    insist(sha_file(a.manifest)==a.receipt,'P1 manifest digest differs from accepted receipt')
    manifest=json.loads(a.manifest.read_bytes())['files'];candfile=a.manifest.parent/'candidate.json'
    for f in ('candidate.json','summary.json'):
        p=a.manifest.parent/f;idx.safe_path(p);insist(p.stat().st_size==manifest[f]['bytes'] and sha_file(p)==manifest[f]['sha256'],'P1 report changed')
    summary=json.loads((a.manifest.parent/'summary.json').read_bytes())
    insist(summary['candidates_present'] and summary['landmark_rows']==57 and summary['pin']==idx.PIN,'P1 gate metadata mismatch')
    p=a.game/idx.EXE;q=a.game/idx.PDB
    insist(sha_file(p)==idx.PIN['exe'] and sha_file(q)==idx.PIN['pdb'],'refuse different EXE/PDB')
    pe=PE(p);msf=MSF(q);insist(pe.rsds()==msf.identity()==(idx.PIN['guid'],idx.PIN['age']),'refuse mismatched symbols')
    c=json.loads(candfile.read_bytes())['selected']['integer'];sig=c['signature']
    insist(c['pattern']=='scalar_field_arithmetic' and c['kind']=='integer' and sig['return_type']=='bool' and sig['return_bytes']==1 and sig['this_type_index'] and sig['argument_type_indices']==[],'requires Win64 instance method bool with only this')
    a0,z=c['rva'],c['end'];n=z-a0;insist(0<n<=32 and pe.section(a0)==pe.section(z-1) and pe.section(a0)['perms']=='rx','source outside narrow executable range')
    o=pe.off(a0,n);guest=pe.b[o:o+n];insist(hashlib.sha256(guest).hexdigest()==c['code_sha256'],'source span mismatch')
    x=expr(guest,pe.base+a0)
    insist(c['dependencies']==[{'access':'read','base':'this','offset':x['offset'],'bytes':x['size']}] and not c['tls'] and not c['external_calls'] and not c['global_writes'],'dependency proof disagrees')
    text,spans=arm(x);obj=elf(text);target=decode_arm(elf_text(obj))
    insist(all(x[k]==v for k,v in target.items()),'decoded ARM64 projection does not match independent source expression')
    a.out.mkdir();(a.out/'leaf.aarch64.o').write_bytes(obj)
    stored=(a.out/'leaf.aarch64.o').read_bytes()
    insist(obj==stored and elf_text(stored)==text and decode_arm(elf_text(stored))==target,'on-disk verification failed')
    result={'build':'p002-f42705a4','scope':'one offline integer leaf; static ABI projection only; P2 NOT passed','input_manifest_sha256':a.receipt,'source_span_sha256':c['code_sha256'],'source_rva':a0,'source_end':z,'target_function':'af_port_leaf','target_format':'ELF64 little endian ET_REL EM_AARCH64, AAPCS64, no relocations','target_text_bytes':len(text),'target_object_bytes':len(stored),'target_object_sha256':hashlib.sha256(stored).hexdigest(),'source_instruction_count':len(x['sites']),'target_instruction_count':len(text)//4,'input_contract':'valid naturally aligned live this object in x0; one 32-bit little-endian readable field at the listed offset; concurrent mutation excluded','observable':target,'writes_memory':False,'external_calls':0,'unwind_or_tls':False,'x86_flag_writers':x['x86_flag_writers'],'flags_status':'not materialized; equivalence is limited to ABI scalar return and field accesses, not full x86 machine state','undefined_or_clobbered':'non-result caller-saved registers, padding bits and flags outside scalar signature not compared','exact_map_kind':'range-to-range, many-to-one optimized transforms; no program-counter equivalence implied','map':[{'source_rva':a0+d,'source_bytes':ln,'role':role,'target_text_range':spans[role]} for d,ln,role in x['sites']],'pc_reference_executed':False,'switch_executed':False,'runtime_translation':False,'deko3d_initialized':False,'status':'OBJECT_VALIDATED_NO_RUNTIME_EQUIVALENCE'}
    (a.out/'leaf-proof.json').write_bytes((idx.j(result)+'\n').encode())
    print(idx.j({k:result[k] for k in ('status','target_format','target_text_bytes','target_object_bytes','target_object_sha256','source_instruction_count','target_instruction_count','pc_reference_executed','switch_executed')}))
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--game',type=Path,required=True);p.add_argument('--manifest',type=Path,required=True);p.add_argument('--receipt',required=True);p.add_argument('--out',type=Path,required=True)
    try:run(p.parse_args())
    except (ValueError,OSError,KeyError,struct.error) as e:print('af-leaf-object refused:',e,file=sys.stderr);sys.exit(1)

