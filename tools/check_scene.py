"""Inventory a private self-contained GLB before importing it into a UE Level; never run game content."""
import argparse, hashlib, json, struct, sys
from pathlib import Path
def ok(x,message):
    if not x: raise ValueError(message)
def read_scene(p):
    p=Path(p)
    ok(p.is_file() and not p.is_symlink() and 28<=p.stat().st_size<=96*1024*1024,"plain GLB within 96 MiB required")
    with p.open("rb") as f:
        header=f.read(12); magic,v,total=struct.unpack("<4sII",header)
        ok(magic==b"glTF" and v==2 and total==p.stat().st_size,"bad GLB signature/version/length")
        length,tag=struct.unpack("<I4s",f.read(8))
        ok(tag==b"JSON" and length%4==0 and 0<length<=min(total-28,32*1024*1024),"unexpected JSON chunk")
        d=json.loads(f.read(length).decode("utf8"))
        length,tag=struct.unpack("<I4s",f.read(8)); start=f.tell()
        ok(tag==b"BIN\0" and length%4==0 and start+length==total,"unexpected/missing binary chunk")
        def ref(xs,i):
            ok(type(i) is int and 0<=i<len(xs),"array reference out of bounds"); return xs[i]
        ok(d["asset"]["version"]=="2.0" and len(d["buffers"])==1 and "uri" not in d["buffers"][0],"expected 1 embedded glTF 2 buffer")
        binary=d["buffers"][0]["byteLength"]; ok(type(binary) is int and 0<binary<=length<=binary+3,"declared buffer does not match binary")
        views=d.get("bufferViews",[]); images=d.get("images",[]); meshes=d["meshes"]; nodes=d["nodes"]; accessors=d["accessors"]
        for q in views:
            a=q.get("byteOffset",0); size=q["byteLength"]
            ok(q["buffer"]==0 and type(a) is int and type(size) is int and a>=0 and size>0 and a+size<=binary,"invalid view")
        for im in images:
            ok("uri" not in im and im.get("mimeType") in ["image/png","image/jpeg","image/webp","image/ktx2"],"external/unknown image (not followed)")
            ref(views,im["bufferView"])
        for tex in d.get("textures",[]):
            if "source" in tex: ref(images,tex["source"])
        for q in accessors:
            if "bufferView" in q: ref(views,q["bufferView"])
        def texture_ref(info): ref(d.get("textures",[]),info["index"])
        active_slots=set(); slots_with_base_image=set()
        for i,ma in enumerate(d.get("materials",[])):
            pbr=ma.get("pbrMetallicRoughness",{})
            for k in ["baseColorTexture","metallicRoughnessTexture"]:
                if k in pbr: texture_ref(pbr[k])
            if "baseColorTexture" in pbr: slots_with_base_image.add(i)
            for k in ["normalTexture","occlusionTexture","emissiveTexture"]:
                if k in ma: texture_ref(ma[k])
        primitive_count=0
        for mesh in meshes:
            ok(mesh["primitives"],"mesh with no primitive")
            for prim in mesh["primitives"]:
                primitive_count+=1
                ref(accessors,prim["attributes"]["POSITION"])
                for ai in prim["attributes"].values(): ref(accessors,ai)
                if "indices" in prim: ref(accessors,prim["indices"])
                if "material" in prim: ref(d.get("materials",[]),prim["material"]); active_slots.add(prim["material"])
        si=d.get("scene",0); scene=ref(d["scenes"],si); seen=set(); mesh_nodes=0; used_mesh=set()
        stack=list(scene.get("nodes",[]))
        while stack:
            idx=stack.pop()
            node=ref(nodes,idx); ok(idx not in seen,"cycle or node shared by more than one parent in selected scene"); seen.add(idx)
            if "mesh" in node: ref(meshes,node["mesh"]); mesh_nodes+=1; used_mesh.add(node["mesh"])
            stack.extend(node.get("children",[]))
        ok(mesh_nodes,"selected scene contains no mesh instances")
        f.seek(0); h=hashlib.sha256()
        for block in iter(lambda:f.read(1024*1024),b""): h.update(block)
    return dict(filename=p.name,sha256=h.hexdigest(),bytes=total,scene_index=si,scene_nodes=len(seen),mesh_nodes=mesh_nodes,
                distinct_meshes_used=len(used_mesh),stored_meshes=len(meshes),stored_primitives=primitive_count,stored_material_slots=len(d.get("materials",[])),referenced_material_slots=len(active_slots),
                referenced_slots_with_base_color_texture=len(active_slots & slots_with_base_image),embedded_images=len(images),required_extensions=d.get("extensionsRequired",[]),
                scope="container, references and selected scene; not image decode, full glTF conformance, Unreal import or gameplay")
def main():
    arg=argparse.ArgumentParser(description=__doc__); arg.add_argument("glb"); a=arg.parse_args()
    try: print(json.dumps(read_scene(a.glb),ensure_ascii=False)); return 0
    except (OSError,ValueError,TypeError,KeyError,struct.error) as e:
        print("check_scene:",e,file=sys.stderr); return 2
if __name__=="__main__": raise SystemExit(main())
