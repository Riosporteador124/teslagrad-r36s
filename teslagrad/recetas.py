"""Transformaciones de datos aportados por el usuario; no contiene píxeles ni código del juego."""
import gc
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import struct
import sys
import types
import zipfile

_CONTEXTS={}
_CACHE_DIR=None
_CACHE_HITS=0

def dependencies():
    # El preparador conserva el audio sin decodificarlo. No distribuir FMOD.dll
    # para una función de exportación de sonido que este programa no utiliza.
    if 'fmod_toolkit' not in sys.modules:
        stub=types.ModuleType('fmod_toolkit')
        def no_audio(*args,**kwargs):
            raise RuntimeError('El preparador no convierte audio; conserva los bancos originales.')
        stub.raw_to_wav=no_audio
        sys.modules['fmod_toolkit']=stub
    import UnityPy
    import astc_encoder
    from PIL import Image
    return UnityPy,astc_encoder,Image

def digest(data):
    return hashlib.sha256(data).hexdigest()

def encode(raw,width,height,channels,mips,block,quality,mip_filter='BOX'):
    global _CACHE_HITS
    cache=None
    if _CACHE_DIR is not None:
        h=hashlib.sha256(struct.pack('<7I',width,height,channels,mips,block,quality,1 if mip_filter=='BOX' else 2));h.update(raw)
        cache=_CACHE_DIR/(h.hexdigest()+'.astc')
        record=cache.with_suffix('.json')
        try:
            info=json.loads(record.read_text());value=cache.read_bytes()
            if len(value)==info['bytes'] and digest(value)==info['sha256']:
                _CACHE_HITS+=1
                return value
        except (OSError,ValueError,KeyError):pass
    _,astc,Image=dependencies()
    try:threads=max(1,min(32,int(os.environ.get('DANI_PREP_THREADS',str(min(16,os.cpu_count() or 1))))))
    except ValueError:threads=min(16,os.cpu_count() or 1)
    key=(block,quality,threads)
    if key not in _CONTEXTS:
        _CONTEXTS[key]=astc.ASTCContext(astc.ASTCConfig(astc.ASTCProfile.LDR,block,block,1,quality=quality,
            flags=astc.ASTCConfigFlags.USE_DECODE_UNORM8|astc.ASTCConfigFlags.USE_APLHA_WEIGHT),threads=threads)
    ctx=_CONTEXTS[key]
    sw=astc.ASTCSwizzle.from_str('RGBA')
    from UnityPy.export.Texture2DConverter import pad_image
    mode='RGBA' if channels==4 else 'RGB'
    image=Image.frombytes(mode,(width,height),raw[:width*height*channels]).convert('RGBA')
    parts=[]
    for level in range(mips):
        pw=(image.width+block-1)//block*block
        ph=(image.height+block-1)//block*block
        padded=pad_image(image,pw,ph)
        parts.append(ctx.compress(astc.ASTCImage(astc.ASTCType.U8,pw,ph,1,padded.tobytes('raw','RGBA')),sw))
        if level+1<mips:
            image=image.resize((max(1,image.width//2),max(1,image.height//2)),getattr(Image.Resampling,mip_filter))
    result=b''.join(parts)
    if cache is not None:
        temp=cache.with_suffix('.writing');temp.write_bytes(result);os.replace(str(temp),str(cache))
        temp=record.with_suffix('.writing');temp.write_text(json.dumps({'bytes':len(result),'sha256':digest(result)}));os.replace(str(temp),str(record))
    return result

def checkpoint(root,state,path,known_sha=None):
    from preparar import sha_file, save_json
    target=root/path;s=target.stat();record=state['files'][path]
    if known_sha is None:
        known_sha=sha_file(target)
    record.update(bytes=s.st_size,mtime_ns=s.st_mtime_ns,sha256=known_sha)
    state['recipe'].setdefault('done',{})[path]=known_sha
    save_json(root/'preparacion.json',state)

def cuphead(root,state,changed):
    from preparar import progress
    recipe=json.loads((root/'recursos/cuphead-atlas.json').read_text(encoding='utf-8'))
    # Optional input: a local release already prepared by the user. The
    # distributed adapter supplies only expected hashes, never its contents.
    optimized=root/'entrada-optimizada/Cuphead-R27.zip'
    if optimized.is_file():
        with zipfile.ZipFile(optimized) as archive:
            ready=[]
            done=state['recipe'].setdefault('done',{})
            for name,rule in recipe.items():
                path='assets/AssetBundles/'+name
                record=state['files'][path]
                if record['sha256']==rule['target_sha256'] or done.get(path)==record['sha256']:continue
                if record['sha256']!=rule['source_sha256']:raise ValueError('Atlas de otra versión: '+name)
                member=archive.getinfo('cuphead/'+path)
                if member.file_size>128*1024*1024:raise ValueError('Atlas optimizado demasiado grande: '+name)
                ready.append((path,member,rule))
            for index,(path,member,rule) in enumerate(ready):
                progress(40+55*index/max(1,len(ready)),'COPIANDO ATLAS YA OPTIMIZADOS',f'{index+1} DE {len(ready)}')
                dest=root/path;temp=dest.with_name(dest.name+'.preparando')
                digest_copy=hashlib.sha256()
                with archive.open(member) as src,temp.open('wb') as dst:
                    for block in iter(lambda:src.read(4*1024*1024),b''):
                        digest_copy.update(block);dst.write(block)
                    dst.flush();os.fsync(dst.fileno())
                if digest_copy.hexdigest()!=rule['target_sha256']:
                    temp.unlink()
                    raise ValueError('Atlas optimizado no coincide: '+member.filename)
                os.replace(temp,dest)
                checkpoint(root,state,path,rule['target_sha256'])
                changed.add(path)
            print(f'Atlas optimizados reutilizados: {len(ready)}',flush=True)
    completed=0
    modified=set()
    done=state['recipe'].setdefault('done',{})
    for index,(name,rule) in enumerate(recipe.items()):
        path='assets/AssetBundles/'+name
        known=state['files'][path]['sha256']
        if known not in (rule['source_sha256'],rule['target_sha256']) and done.get(path)!=known:
            raise ValueError('Atlas de otra versión de Cuphead: '+name)
    for index,(name,rule) in enumerate(recipe.items()):
        progress(40+55*index/max(1,len(recipe)),'PREPARANDO TEXTURAS %d DE %d'%(index+1,len(recipe)),name)
        path='assets/AssetBundles/'+name
        known=state['files'][path]['sha256']
        if done.get(path)==known:
            continue
        target=root/path
        original=target.read_bytes()
        h=digest(original)
        if h==rule['target_sha256']:
            done[path]=h
            continue
        if h!=rule['source_sha256']:
            raise ValueError('Atlas de otra versión de Cuphead: '+name)
        UnityPy,astc,Image=dependencies()
        from UnityPy.streams import EndianBinaryReader
        env=UnityPy.load(original)
        bundle=env.file
        before={o.path_id:digest(o.get_raw_data()) for o in env.objects}
        selected={int(v) for v in rule['ids']}
        altered=set()
        groups={}
        for obj in env.objects:
            if obj.path_id not in selected:
                continue
            t=obj.read()
            sd=t.m_StreamData
            if int(t.m_TextureFormat)!=47 or t.m_IsReadable or t.m_MipCount!=1 or not sd or not sd.path:
                raise ValueError('Cambió el formato de textura de '+name)
            block=rule['block']
            image=t.image.convert('RGBA').transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            payload=encode(image.tobytes(),t.m_Width,t.m_Height,4,1,block,0)
            stream=sd.path.rsplit('/',1)[-1]
            groups.setdefault(stream,[]).append((sd.offset,sd.size,obj,t,payload))
        for stream,items in groups.items():
            old=bundle.files[stream].bytes
            items.sort(key=lambda item:item[0])
            if sum(v[1] for v in items)!=len(old):
                raise ValueError('El atlas contiene un flujo mixto desconocido: '+name)
            output=bytearray()
            cursor=0
            for at,size,obj,t,payload in items:
                if at!=cursor:
                    raise ValueError('Intervalos inesperados en '+name)
                cursor+=size
                t.m_StreamData.offset=len(output)
                t.m_StreamData.size=len(payload)
                t.m_TextureFormat={6:56,8:57,12:59}[rule['block']]
                t.m_CompleteImageSize=len(payload)
                t.save()
                altered.add(obj.path_id)
                output.extend(payload)
            reader=EndianBinaryReader(bytes(output))
            reader.flags=bundle.files[stream].flags
            bundle.files[stream]=reader
        if altered!=selected:
            raise ValueError('No se encontraron todas las texturas de '+name)
        packed=bundle.save(packer='lz4')
        checked=UnityPy.load(packed)
        for obj in checked.objects:
            if obj.path_id not in altered and digest(obj.get_raw_data())!=before[obj.path_id]:
                raise ValueError('Cambió un objeto ajeno a texturas en '+name)
        temp=target.with_name(target.name+'.texturas')
        temp.write_bytes(packed)
        os.replace(str(temp),str(target))
        checkpoint(root,state,path,digest(packed))
        completed+=1
        modified.add(path)
        print('Texturas Cuphead: '+name+' ('+str(completed)+')',flush=True)
        del env,bundle,checked,packed,groups,original
        gc.collect()
    state['recipe']['atlas_converted_this_run']=completed
    boot_path='assets/bin/Data/boot.config'
    if boot_path in state['files'] and done.get(boot_path)!=state['files'][boot_path]['sha256']:
        boot=root/boot_path
        values=dict(line.split('=',1) for line in boot.read_text(encoding='utf-8').splitlines() if '=' in line)
        values.update({'wait-for-native-debugger':'0','job-worker-count':'3','gfx-threading-mode':'0',
                       'gfx-enable-gfx-jobs':'0','gfx-enable-native-gfx-jobs':'0','gfx-disable-mt-rendering':'1',
                       'memorysetup-main-allocator-block-size':'4194304','memorysetup-thread-allocator-block-size':'4194304'})
        updated=''.join(k+'='+v+'\n' for k,v in values.items()).encode()
        temp=boot.with_name(boot.name+'.preparando');temp.write_bytes(updated);os.replace(str(temp),str(boot))
        checkpoint(root,state,boot_path,digest(updated));modified.add(boot_path)
    return modified

def load_module(path,name):
    spec=importlib.util.spec_from_file_location(name,path)
    module=importlib.util.module_from_spec(spec)
    sys.modules[name]=module
    spec.loader.exec_module(module)
    return module

def serialized(env,data,name):
    value=env.Environment()
    value.load_file(data,name=name)
    return value,next(iter(value.files.values()))

def patch_level(patch,level):
    targets,actions=patch._discover_unity(level)
    if patch._overall(targets) in ('unsupported','ambiguous'):
        raise ValueError('No se reconoció el lienzo 4:3 de Blasphemous')
    originals={}
    for action in actions:
        if action['state']!='original':
            continue
        reader=action['reader']
        originals[reader.path_id]=reader.get_raw_data()
        if action['kind']=='raw':
            raw=bytearray(reader.get_raw_data());at=int(action['offset'])
            if raw[at:at+4]!=struct.pack('<f',patch.SOURCE_HEIGHT):
                raise ValueError('El lienzo cambió durante la conversión')
            raw[at:at+4]=struct.pack('<f',patch.TARGET_HEIGHT)
            reader.set_raw_data(bytes(raw))
        else:
            tree=reader.read_typetree()
            original=reader.get_raw_data()
            reader.save_typetree(tree);baseline=bytes(reader.data)
            if original[:len(baseline)]!=baseline:raise ValueError('El objeto 4:3 contiene un esquema no reconocido')
            mutation=action['mutation']
            if mutation=='camera':tree['orthographic size']=patch.TARGET_CAMERA_SIZE
            elif mutation in ('ui_quad','game_quad'):tree['m_LocalScale']['y']=patch.TARGET_HEIGHT
            elif mutation=='popup':tree['m_AnchoredPosition']['y']=patch.TARGET_POPUP_Y
            else:raise ValueError('Mutación 4:3 no reconocida')
            reader.save_typetree(tree)
            updated=bytes(reader.data)
            if len(updated)!=len(baseline):raise ValueError('El objeto 4:3 cambió de tamaño')
            reader.set_raw_data(updated+original[len(baseline):])
    return originals

def overlay_objects(original,sf,changes):
    output=bytearray(original)
    for path_id,prior in changes.items():
        reader=sf.objects[path_id];updated=bytes(reader.data);at=reader.byte_start
        if len(updated)!=len(prior) or original[at:at+len(prior)]!=prior:
            raise ValueError('El objeto serializado cambió fuera de sus campos conocidos')
        output[at:at+len(prior)]=updated
    return bytes(output)

def rebuild_patched_bundle(index,target,patches,appended=None,source_sha=None):
    """Copy unchanged UnityFS blocks and insert font mips at node boundaries."""
    from bisect import bisect_right
    from preparar import load_json, progress, save_json, sha_file
    from UnityPy.streams import EndianBinaryWriter
    from UnityPy.helpers.CompressionHelper import DECOMPRESSION_MAP,compress_lz4

    patches.sort(key=lambda patch:patch['at'])
    for before,after in zip(patches,patches[1:]):
        if before['at']+before['size']>after['at']:
            raise ValueError('Parches de textura solapados')

    nodes=[]
    inserts=[]
    shift=0
    for name,node in sorted(index.nodes.items(),key=lambda item:item[1]['at']):
        original_size=node['size']
        new_size=original_size
        extras=[]
        for extra in sorted((appended or {}).get(name,[]),key=lambda item:item['offset']):
            offset=extra['offset']
            if offset<new_size:
                raise ValueError('Mipmaps de fuentes solapados')
            extras.append((offset-new_size,extra['file']))
            new_size=offset+extra['file'].stat().st_size
        nodes.append((name,node['flags'],node['at']+shift,new_size))
        if extras:
            inserts.append((node['at']+original_size,extras))
            shift+=new_size-original_size

    # Checkpoints bind both the original bundle and the generated patch bytes.
    # The temporary archive has a fixed header until the final block table.
    journal=target.with_suffix(target.suffix+'.json')
    key=None
    if source_sha:
        key=digest(json.dumps([
            'unityfs-blocks-v1',source_sha,
            [(p['at'],p['size'],sha_file(p['file'])) for p in patches],
            [(at,[(pad,sha_file(path)) for pad,path in extras]) for at,extras in inserts],
        ]).encode())
    saved=load_json(journal,{}) if key and target.is_file() else {}
    blocks=[]
    first=0
    payload_hash=hashlib.sha256()
    total=index.blocks[-1][0]+index.blocks[-1][1]
    with target.open('r+b' if target.is_file() else 'w+b') as out:
        w=EndianBinaryWriter(out)
        w.write_string_to_null('UnityFS');w.write_u_int(8)
        w.write_string_to_null('5.x.x');w.write_string_to_null('2022.3.62f2')
        size_at=w.Position;w.write_long(0);w.write_u_int(0);w.write_u_int(0);w.write_u_int(194);w.align_stream(16)
        body=out.tell()
        previous=saved.get('blocks')
        saved_index=saved.get('next')
        if (key and saved.get('key')==key and isinstance(previous,list) and previous and
                isinstance(saved_index,int) and 0<saved_index<=len(index.blocks) and
                all(isinstance(row,list) and len(row)==3 and all(isinstance(v,int) and v>=0 for v in row)
                    for row in previous)):
            remaining=sum(row[1] for row in previous)
            for part in iter(lambda:out.read(min(4*1024*1024,remaining)),b''):
                payload_hash.update(part)
                remaining-=len(part)
            if remaining==0 and payload_hash.hexdigest()==saved['sha256']:
                blocks=previous
                first=saved_index
                print(f'Reconstrucción reanudada en el bloque {first} de {len(index.blocks)}.',flush=True)
            else:
                payload_hash=hashlib.sha256()
                out.seek(body)
        out.truncate()
        next_save=out.tell()+16*1024*1024
        starts=[patch['at'] for patch in patches]

        def emit(encoded,length,kind):
            out.write(encoded)
            blocks.append((length,len(encoded),kind))
            if key:
                payload_hash.update(encoded)

        def emit_raw(raw):
            if not raw:
                return
            encoded=compress_lz4(raw)
            if len(encoded)<len(raw):
                emit(encoded,len(raw),2)
            else:
                emit(raw,len(raw),0)

        def emit_mips(extras):
            for padding,path in extras:
                while padding:
                    size=min(131072,padding)
                    emit_raw(bytes(size))
                    padding-=size
                with path.open('rb') as src:
                    for raw in iter(lambda:src.read(131072),b''):
                        emit_raw(raw)

        insertion=bisect_right([at for at,_ in inserts],index.blocks[first-1][0]+index.blocks[first-1][1]) if first else 0
        zero_blocks={}
        for i in range(first,len(index.blocks)):
            at,length,packed_at,packed,kind=index.blocks[i]
            end=at+length
            progress(84+9*at/total,'RECONSTRUYENDO RECURSOS',
                     f'{at//1048576} DE {total//1048576} MIB')
            patch_number=max(0,bisect_right(starts,at)-1)
            use=[]
            while patch_number<len(patches) and patches[patch_number]['at']<end:
                patch=patches[patch_number]
                if patch['at']+patch['size']>at:
                    use.append(patch)
                patch_number+=1
            split=insertion<len(inserts) and inserts[insertion][0]<end
            zero_patch=use[0] if len(use)==1 else {}
            entirely_zero=(not split and zero_patch.get('zero_tail') and
                           zero_patch['at']+zero_patch['payload_size']<=at and
                           end<=zero_patch['at']+zero_patch['size'])
            if entirely_zero:
                if length not in zero_blocks:
                    zero_blocks[length]=compress_lz4(bytes(length))
                emit(zero_blocks[length],length,2)
            else:
                index.file.seek(packed_at)
                encoded=index.file.read(packed)
                if len(encoded)!=packed:
                    raise ValueError('Bloque original incompleto')
            if not entirely_zero and (use or split):
                raw=bytearray(DECOMPRESSION_MAP[kind&63](encoded,length))
                for patch in use:
                    start=max(at,patch['at']);stop=min(end,patch['at']+patch['size'])
                    offset=start-patch['at'];count=stop-start
                    read_size=min(count,max(0,patch.get('payload_size',patch['size'])-offset))
                    with patch['file'].open('rb') as src:
                        src.seek(offset)
                        data=src.read(read_size)
                    if len(data)!=read_size:
                        raise ValueError('Parche de datos incompleto')
                    raw[start-at:stop-at]=data+bytes(count-read_size)
                cursor=at
                while insertion<len(inserts) and inserts[insertion][0]<end:
                    position,extras=inserts[insertion]
                    emit_raw(raw[cursor-at:position-at])
                    emit_mips(extras)
                    cursor=position
                    insertion+=1
                emit_raw(raw[cursor-at:])
            elif not entirely_zero:
                emit(encoded,length,kind)
            while insertion<len(inserts) and inserts[insertion][0]==end:
                emit_mips(inserts[insertion][1])
                insertion+=1
            if key and (out.tell()>=next_save or i+1==len(index.blocks)):
                out.flush()
                os.fsync(out.fileno())
                save_json(journal,{'key':key,'next':i+1,'blocks':blocks,'sha256':payload_hash.hexdigest()})
                next_save=out.tell()+16*1024*1024

        if insertion!=len(inserts):
            raise ValueError('Fuentes fuera del archivo UnityFS')
        progress(93,'FINALIZANDO ARCHIVO UNITY','ESCRIBIENDO INDICE DE BLOQUES',force=True)
        meta=EndianBinaryWriter(bytes(16));meta.write_int(len(blocks))
        for length,packed,kind in blocks:
            meta.write_u_int(length);meta.write_u_int(packed);meta.write_u_short(kind)
        meta.write_int(len(nodes))
        for name,flags,at,size in nodes:
            meta.write_long(at);meta.write_long(size);meta.write_u_int(flags);meta.write_string_to_null(name)
        raw=meta.bytes;encoded=compress_lz4(raw);out.write(encoded);size=out.tell()
        out.seek(size_at);out.write(size.to_bytes(8,'big'));out.write(len(encoded).to_bytes(4,'big'));out.write(len(raw).to_bytes(4,'big'))
        out.flush()
        os.fsync(out.fileno())

def blasphemous(root,state,changed):
    from preparar import progress, sha_file
    progress(40,'APLICANDO PARCHE 4:3','COMPROBANDO CODIGO Y TEXTURAS')
    UnityPy,astc,Image=dependencies()
    sys.path.insert(0,str(root/'recursos'))
    from bundle_index import BundleIndex
    import tempfile
    patch=load_module(root/'recursos/blasphemous_4x3.py','blasphemous_4x3')
    native=root/'lib/libil2cpp.so'
    modified=set()
    ready=json.loads((root/'recursos/ready-outputs.json').read_text())
    done=state['recipe'].setdefault('done',{})
    def pending(path):
        known=state['files'][path]['sha256']
        if known==ready.get(path,{}).get('target_sha256'):done[path]=known
        return done.get(path)!=known
    if pending('lib/libil2cpp.so'):
        temp=native.with_name('libil2cpp.so.4x3')
        if patch._patch_native(native,temp):
            os.replace(str(temp),str(native));modified.add('lib/libil2cpp.so')
        checkpoint(root,state,'lib/libil2cpp.so')
    rule=json.loads((root/'recursos/blasphemous-textures.json').read_text())
    datapack=root/'assets/bin/Data/datapack.unity3d'
    if pending('assets/bin/Data/datapack.unity3d'):
        index=BundleIndex(datapack)
        recipes={}
        for row in rule['astc']:
            recipes.setdefault(row['file'],{})[row['id']]=('astc',row)
        for row in rule['palette']:
            recipes.setdefault(row['file'],{})[row['id']]=('palette',row)
        for row in rule.get('fonts',[]):
            recipes.setdefault(row['file'],{})[row['id']]=('font',row)
        for row in rule['keep']:
            recipes.get(row['file'],{}).pop(row['id'],None)
        replacements=[]
        appended={}
        converted=0
        total_textures=sum(len(items) for items in recipes.values())
        with tempfile.TemporaryDirectory(prefix='.texturas-',dir=str(root)) as temp:
            temp=Path(temp)
            try:
                for file_name,items in recipes.items():
                    original_node=index.node(file_name)
                    env,sf=serialized(UnityPy,original_node,file_name)
                    originals={o.path_id:digest(o.get_raw_data()) for o in env.objects}
                    altered=set()
                    object_originals={}
                    for path_id,(kind,row) in items.items():
                        progress(41+42*converted/max(1,total_textures),'TEXTURAS %d DE %d'%(converted+1,total_textures),row['name'])
                        obj=sf.objects[path_id];t=obj.read();sd=t.m_StreamData
                        original_object=obj.get_raw_data()
                        if not sd or not sd.path or not sd.size or int(t.m_TextureFormat) not in ((1,) if kind=='font' else (3,4)):
                            raise ValueError('Textura original no reconocida: '+row['name'])
                        stream=sd.path.rsplit('/',1)[-1]
                        raw=index.read(index.nodes[stream]['at']+sd.offset,sd.size)
                        if kind=='font':
                            if t.m_MipCount!=1 or len(raw)!=t.m_Width*t.m_Height:raise ValueError('Fuente no reconocida')
                            im=Image.frombytes('L',(t.m_Width,t.m_Height),raw)
                            half=im.resize((max(1,t.m_Width//2),max(1,t.m_Height//2)),Image.Resampling.BOX)
                            payload=raw+half.tobytes();fmt=1
                        elif kind=='palette':
                            if digest(raw)!=row['original_sha256'] or len(raw)%4:
                                raise ValueError('La paleta original no coincide: '+row['name'])
                            result=bytearray(len(raw)//2);result[0::2]=raw[2::4];result[1::2]=raw[3::4]
                            payload=bytes(result);fmt=62
                            if digest(payload)!=row['sha256']:
                                raise ValueError('La paleta convertida no conserva los bytes verificados')
                        else:
                            payload=encode(raw,t.m_Width,t.m_Height,4 if int(t.m_TextureFormat)==4 else 3,t.m_MipCount or 1,4,10)
                            fmt=48
                        if kind!='font' and len(payload)>sd.size:
                            raise ValueError('La textura convertida crece fuera de su intervalo')
                        t.save();baseline=bytes(obj.data)
                        if original_object[:len(baseline)]!=baseline:
                            raise ValueError('La textura contiene campos no reconocidos: '+row['name'])
                        p=temp/('texture-%d.bin'%converted);p.write_bytes(payload)
                        if kind=='font':
                            offset=index.nodes[stream]['size']
                            for e in appended.get(stream,[]):offset=max(offset,e['offset']+e['file'].stat().st_size)
                            offset=(offset+15)//16*16
                            appended.setdefault(stream,[]).append({'offset':offset,'file':p})
                            sd.offset=offset;t.m_MipCount=2
                            if hasattr(t,'m_IgnoreMipmapLimit'):t.m_IgnoreMipmapLimit=False
                        else:
                            replacements.append({'at':index.nodes[stream]['at']+sd.offset,'size':sd.size,
                                'file':p,'zero_tail':True,'payload_size':len(payload)})
                        sd.size=len(payload);t.m_TextureFormat=fmt;t.m_CompleteImageSize=len(payload);t.save()
                        updated=bytes(obj.data)
                        if len(updated)!=len(baseline):raise ValueError('La textura cambió de tamaño serializado')
                        obj.set_raw_data(updated+original_object[len(baseline):])
                        object_originals[path_id]=original_object
                        altered.add(path_id);converted+=1
                        if converted%25==0:print('Texturas Blasphemous: '+str(converted),flush=True)
                    node=overlay_objects(original_node,sf,object_originals)
                    if len(node)!=index.nodes[file_name]['size']:
                        raise ValueError('Cambió el tamaño del índice serializado: '+file_name)
                    check_env,check_file=serialized(UnityPy,node,file_name)
                    for obj in check_env.objects:
                        if obj.path_id not in altered and digest(obj.get_raw_data())!=originals[obj.path_id]:
                            raise ValueError('Cambió un objeto ajeno a texturas en '+file_name)
                    p=temp/('node-'+file_name);p.write_bytes(node)
                    replacements.append({'at':index.nodes[file_name]['at'],'size':len(node),'file':p})
                    del env,sf,check_env,check_file,node
                    gc.collect()
                original_node=index.node('level1')
                env,level=serialized(UnityPy,original_node,'level1')
                level_originals=patch_level(patch,level)
                node=overlay_objects(original_node,level,level_originals)
                if len(node)!=index.nodes['level1']['size']:raise ValueError('El nivel 4:3 cambió de tamaño')
                p=temp/'level1';p.write_bytes(node)
                replacements.append({'at':index.nodes['level1']['at'],'size':len(node),'file':p})
                output=datapack.with_name('datapack.unity3d.preparando')
                rebuild_patched_bundle(index,output,replacements,appended,
                                       state['files']['assets/bin/Data/datapack.unity3d']['sha256'])
                progress(94,'VERIFICANDO RECURSOS UNITY','COMPROBANDO TEXTURAS Y FORMATO 4:3',force=True)
                # Comprobar de nuevo el nivel y muestras de cada intervalo antes de publicar.
                check_index=BundleIndex(output)
                verified_env,verified_level=serialized(UnityPy,check_index.node('level1'),'level1')
                if patch._overall(patch._discover_unity(verified_level)[0])!='patched':
                    raise ValueError('El 4:3 no pasó la comprobación final')
                for i,p in enumerate(replacements,1):
                    progress(94,'VERIFICANDO RECURSOS UNITY',f'COMPROBACION {i} DE {len(replacements)}')
                    with p['file'].open('rb') as src:sample=src.read(min(64,p.get('payload_size',p['size'])))
                    # Appended mipmaps can move later nodes in the logical archive.
                    node_name=next(name for name,n in index.nodes.items() if n['at']<=p['at']<n['at']+n['size'])
                    new_at=check_index.nodes[node_name]['at']+p['at']-index.nodes[node_name]['at']
                    if check_index.read(new_at,len(sample))!=sample:raise ValueError('Falló la verificación del bundle')
                check_index.file.close()
                state['recipe']['textures_converted']=converted
            finally:
                index.file.close()
        output_size=output.stat().st_size
        progress(94,'VERIFICANDO RECURSOS UNITY','COMPROBANDO ARCHIVO ESCRITO',force=True)
        output_hash=sha_file(output,lambda done: progress(94,'VERIFICANDO RECURSOS UNITY',
                            f'{done//1048576} DE {output_size//1048576} MIB'))
        os.replace(str(output),str(datapack))
        modified.add('assets/bin/Data/datapack.unity3d')
        checkpoint(root,state,'assets/bin/Data/datapack.unity3d',output_hash)
        output.with_suffix(output.suffix+'.json').unlink(missing_ok=True)
    data=root/'assets/bin/Data/data.unity3d'
    if pending('assets/bin/Data/data.unity3d'):
        progress(94,'AJUSTANDO PANTALLA Y CALIDAD','APLICANDO FORMATO 4:3',force=True)
        # The small settings bundle can be kept in memory. Leaving its file
        # reader open blocks an atomic replacement on Windows.
        env=UnityPy.load(data.read_bytes())
        unchanged_objects={(o.assets_file.name,o.path_id):digest(o.get_raw_data()) for o in env.objects if o.type.name not in ('PlayerSettings','QualitySettings')}
        for obj in env.objects:
            if obj.type.name=='PlayerSettings':
                raw=obj.get_raw_data();tree=obj.read_typetree()
                obj.save_typetree(tree);baseline=bytes(obj.data)
                if raw[:len(baseline)]!=baseline:raise ValueError('PlayerSettings contiene un esquema no reconocido')
                tree.update(defaultScreenWidth=640,defaultScreenHeight=480,defaultIsNativeResolution=False)
                if 'm_StackTraceTypes' in tree:tree['m_StackTraceTypes']=[1,1,0,0,1,1]
                obj.save_typetree(tree)
                updated=bytes(obj.data)
                if len(updated)!=len(baseline):raise ValueError('PlayerSettings cambió de tamaño')
                obj.set_raw_data(updated+raw[len(baseline):])
            elif obj.type.name=='QualitySettings':
                raw=obj.get_raw_data();tree=obj.read_typetree()
                obj.save_typetree(tree);baseline=bytes(obj.data)
                if raw[:len(baseline)]!=baseline:raise ValueError('QualitySettings contiene un esquema no reconocido')
                for q in tree.get('m_QualitySettings',[]):
                    q['globalTextureMipmapLimit']=1;q['streamingMipmapsMemoryBudget']=96.0
                obj.save_typetree(tree)
                updated=bytes(obj.data)
                if len(updated)!=len(baseline):raise ValueError('QualitySettings cambió de tamaño')
                obj.set_raw_data(updated+raw[len(baseline):])
        value=env.file.save(packer='lz4')
        checked=UnityPy.load(value)
        for obj in checked.objects:
            key=(obj.assets_file.name,obj.path_id)
            if key in unchanged_objects and digest(obj.get_raw_data())!=unchanged_objects[key]:
                raise ValueError('Cambió un objeto ajeno al perfil de pantalla y calidad')
        temp=data.with_name(data.name+'.preparando');temp.write_bytes(value);os.replace(str(temp),str(data))
        del env,value;gc.collect()
        modified.add('assets/bin/Data/data.unity3d')
        checkpoint(root,state,'assets/bin/Data/data.unity3d')
    boot=root/'assets/bin/Data/boot.config'
    if pending('assets/bin/Data/boot.config'):
        text=boot.read_text(encoding='utf-8')
        values=dict(line.split('=',1) for line in text.splitlines() if '=' in line)
        values.update({'wait-for-native-debugger':'0','gfx-enable-gfx-jobs':'0','gfx-enable-native-gfx-jobs':'0',
            'job-worker-count':'2','force-gfx-mt':'1','background-job-worker-count':'2','gc-max-time-slice':'3'})
        boot.write_text(''.join(k+'='+v+'\n' for k,v in values.items()),encoding='utf-8',newline='\n')
        modified.add('assets/bin/Data/boot.config')
        checkpoint(root,state,'assets/bin/Data/boot.config')
    return modified

def unity_settings(root,state,rules):
    """Reapply the verified resolution, quality and input settings for a port."""
    from preparar import atomic, progress
    modified=set()
    done=state['recipe'].setdefault('done',{})
    name='assets/bin/Data/'+rules['file']
    if done.get(name)!=state['files'][name]['sha256']:
        progress(40,'AJUSTANDO PANTALLA Y MANDO',rules['file'],force=True)
        streaming_plan=root/'unity-settings-stream.json'
        if streaming_plan.is_file():
            from unity_settings_stream import patch
            plan=json.loads(streaming_plan.read_text(encoding='utf8'))
            if plan['file']!=name:raise ValueError('Receta de ajustes para otro archivo.')
            patch(root/name,plan)
            checkpoint(root,state,name)
            modified.add(name)
            return modified | unity_settings(root,state,rules)
        unity,_,_=dependencies()
        env=unity.load((root/name).read_bytes())
        player=False
        for obj in env.objects:
            kind=obj.type.name
            if kind not in rules:
                continue
            original=obj.get_raw_data()
            tree=obj.read_typetree(check_read=False)
            obj.save_typetree(tree)
            baseline=bytes(obj.data)
            if not original.startswith(baseline):
                raise ValueError('Datos de ajustes Unity incompatibles en '+kind)
            if kind=='PlayerSettings':
                tree.update(rules[kind]);player=True
            elif kind=='QualitySettings':
                for quality in tree['m_QualitySettings']:
                    quality.update(rules[kind])
            elif kind=='InputManager':
                for axis in tree['m_Axes']:
                    if axis['m_Name'] in rules[kind]:
                        axis['altPositiveButton']=rules[kind][axis['m_Name']]
            obj.save_typetree(tree)
            output=bytes(obj.data)
            obj.set_raw_data(output+original[len(baseline):])
        if not player:
            raise ValueError('Faltan los ajustes de pantalla de esta edición.')
        value=env.file.save(packer='original') if rules['file'].endswith('.unity3d') else env.file.save()
        atomic(root/name,value)
        checkpoint(root,state,name,digest(value))
        modified.add(name)
    name='assets/bin/Data/boot.config'
    if done.get(name)!=state['files'][name]['sha256']:
        values=dict(line.split('=',1) for line in (root/name).read_text(encoding='utf-8').splitlines() if '=' in line)
        values.update(rules['boot'])
        value=''.join(key+'='+value+'\n' for key,value in values.items()).encode()
        atomic(root/name,value)
        checkpoint(root,state,name,digest(value))
        modified.add(name)
    return modified


def apply_game_data_delta(root, state, rule):
    from preparar import atomic, progress, sha_file
    name = rule['path']
    base_path = root / name
    actual = state['files'][name]['sha256']
    if actual == rule['target']:
        return set()
    if actual != rule['source'] or sha_file(base_path) != actual:
        raise ValueError('El archivo GameMaker no coincide con la revisión del parche.')
    progress(43, 'APLICANDO AJUSTES DEL PORT', 'MANDO, FUENTES Y PANTALLA', force=True)
    base = base_path.read_bytes()
    import zlib
    patch = zlib.decompress((root / rule['patch']).read_bytes())
    result = bytearray()
    cursor = 0
    while cursor < len(patch):
        if len(patch) - cursor < 8:
            raise ValueError('El parche GameMaker está incompleto.')
        offset, count = struct.unpack_from('<II', patch, cursor)
        cursor += 8
        if offset == 0xffffffff:
            part = patch[cursor:cursor + count]
            cursor += count
        else:
            part = base[offset:offset + count]
        if not count or len(part) != count:
            raise ValueError('Bloque inválido en el parche GameMaker.')
        result.extend(part)
    if digest(result) != rule['target']:
        raise ValueError('No se pudo verificar el resultado del parche GameMaker.')
    atomic(base_path, result)
    checkpoint(root, state, name, rule['target'])
    return {name}


def configure_boot(root, state, rules):
    from preparar import atomic, progress
    name = 'assets/bin/Data/boot.config'
    if state['recipe'].get('done', {}).get(name) == state['files'][name]['sha256']:
        return set()
    progress(42, 'AJUSTANDO UNITY', 'HILOS DE CARGA Y RENDERIZADO', force=True)
    boot = root / name
    lines = [line for line in boot.read_text(encoding='utf-8').splitlines()
             if not line.startswith(tuple(rules['remove_prefixes']))]
    lines.extend(key + '=' + value for key, value in rules['values'].items())
    value = ('\n'.join(lines) + '\n').encode()
    atomic(boot, value)
    checkpoint(root, state, name, digest(value))
    return {name}


def prepare_aliases(root, state, rules):
    from preparar import progress, identity, save_json
    modified=set()
    for target, source in rules.items():
        original=root/source
        destination=root/target
        if target in state['files'] and state['recipe'].get('done',{}).get(target)==state['files'][target]['sha256'] and destination.is_file():
            continue
        progress(43,'PREPARANDO RECURSOS LOCALES',target.rsplit('/',1)[-1],force=True)
        destination.parent.mkdir(parents=True,exist_ok=True)
        temporary=destination.with_name(destination.name+'.preparando')
        temporary.unlink(missing_ok=True)
        try:
            os.link(original,temporary)
        except OSError:
            with original.open('rb') as src,temporary.open('wb') as dst:
                for block in iter(lambda:src.read(4*1024*1024),b''):dst.write(block)
                dst.flush();os.fsync(dst.fileno())
        os.replace(temporary,destination)
        state['files'][target]=identity(destination,digest=state['files'][source]['sha256'])
        state['recipe'].setdefault('done',{})[target]=state['files'][source]['sha256']
        save_json(root/'preparacion.json',state)
        modified.add(target)
    return modified


def apply_recipe(root,config,state,changed):
    global _CACHE_DIR
    if config.get('prepared_data_zip'):
        return set()
    if config.get('elderand_recipe'):
        _CACHE_DIR=root/'.cache-texturas'
        _CACHE_DIR.mkdir(exist_ok=True)
        module=load_module(root/'recursos/elderand_data.py','elderand_data')
        return module.prepare(root,config,state)
    if config.get('boot_rules') or config.get('data_aliases'):
        modified=configure_boot(root,state,config['boot_rules']) if config.get('boot_rules') else set()
        if config.get('data_aliases'):modified.update(prepare_aliases(root,state,config['data_aliases']))
        return modified
    if config.get('game_data_delta'):
        return apply_game_data_delta(root, state, config['game_data_delta'])
    if config.get('flat_android'):
        return set()
    if config.get('unity_settings'):
        return unity_settings(root,state,config['unity_settings'])
    if config.get('repack_bundles'):
        from preparar import atomic, progress
        recipe=load_module(root/'recursos/repack_bundles.py','darkraider_bundles')
        modified=set()
        done=state['recipe'].setdefault('done',{})
        for i,rule in enumerate(config['repack_bundles'],1):
            name=rule['path']
            known=state['files'][name]['sha256']
            if done.get(name)==known:
                continue
            if known!=rule['source_sha256']:
                raise ValueError('Recurso de Dark Raider incompatible: '+name)
            progress(40+5*i/len(config['repack_bundles']),'OPTIMIZANDO CARGA DE NIVELES',
                     f'{i} DE {len(config["repack_bundles"])}',force=True)
            payload,result=recipe.repack((root/name).read_bytes())
            if result['payload_sha256']!=rule['payload_sha256']:
                raise ValueError('Cambió un recurso del nivel: '+name)
            atomic(root/name,payload)
            checkpoint(root,state,name,result['installed_sha256'])
            modified.add(name)
        return modified
    _CACHE_DIR=root/'.cache-texturas'
    if config['id']!='nineyears':_CACHE_DIR.mkdir(exist_ok=True)
    if config['id']=='cuphead':return cuphead(root,state,changed)
    elif config['id']=='blasphemous':return blasphemous(root,state,changed)
    elif config['id']=='nineyears':
        from preparar import progress
        progress(42,'PREPARANDO DATOS ANDROID','CONSERVANDO LOS RECURSOS ORIGINALES')
        # El perfil Android validado usa datos originales; no mezcla la reconstrucción de PC.
        state['recipe']['android_data_unchanged']=True
        return set()
    else:raise ValueError('Juego no admitido por este preparador')
