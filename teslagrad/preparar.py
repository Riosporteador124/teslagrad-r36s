#!/usr/bin/env python3
"""Preparador local APK/OBB/XAPK. El ZIP del adaptador no contiene datos del juego."""
import argparse
import contextlib
import hashlib
import json
import io
import os
from pathlib import Path, PurePosixPath
import shutil
import signal
import struct
import sys
import tempfile
import time
import re
import zipfile
import zlib

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cleanup_sources import android_install, pending as cleanup_pending
_progress_at=0

def progress(percent,title,detail='',final=0,force=False):
    global _progress_at
    if final > 0 and (globals().get('_cleanup_defer_complete') or os.environ.get('DANI_DEFER_INSTALL_SUCCESS')=='1'):
        percent=99;final=0
    destination=os.environ.get('DANI_PREP_STATUS')
    if not destination:return
    now=time.monotonic()
    if not (final or force) and now-_progress_at<0.25:return
    _progress_at=now
    import unicodedata
    def clean(value):
        return unicodedata.normalize('NFKD',str(value)).encode('ascii','ignore').decode().upper().replace('\n',' ')[:96]
    value='%d\n%s\n%s\n%d\n'%(max(0,min(100,int(percent))),clean(title),clean(detail),final)
    atomic(Path(destination),value.encode('ascii'))

def sha_file(path, update=None):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
            h.update(block)
            if update:
                update(stream.tell())
    return h.hexdigest()

def atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(path.name + '.preparando')
    with temp.open('wb') as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(str(temp), str(path))

def save_json(path, value):
    atomic(path, (json.dumps(value, ensure_ascii=False, indent=2) + '\n').encode('utf-8'))

def relative(name):
    p = PurePosixPath(name)
    if p.is_absolute() or '..' in p.parts or '\\' in name or ':' in name or '\x00' in name:
        raise ValueError('Ruta no segura dentro del archivo: ' + name)
    return p

def safe_target(root, name):
    p = root.joinpath(*relative(name).parts)
    if os.path.commonpath([str(root.resolve()), str(p.resolve())]) != str(root.resolve()):
        raise ValueError('Destino fuera del adaptador')
    return p

def load_json(path, default):
    try:
        return json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return default

def unchanged(path, record):
    try:
        s = path.stat()
        return s.st_size == record['bytes'] and abs(s.st_mtime_ns - record['mtime_ns']) <= 2_000_000_000
    except (OSError, KeyError, TypeError):
        return False

def identity(path, source_key=None, digest=None):
    s = path.stat()
    result = {'bytes': s.st_size, 'mtime_ns': s.st_mtime_ns, 'sha256': digest or sha_file(path)}
    if source_key is not None:
        result['source_key'] = source_key
    return result

def input_hint(config):
    if config.get('prepared_data_zip'):
        return 'Pon el ZIP o la carpeta de datos preparados de esta revisión en gamedata'
    if config.get('needs_obb'):
        return 'Pon tu APK y su OBB, o tu XAPK completo, en gamedata'
    return 'Pon tu APK o XAPK compatible en gamedata'

def check(root, config, quick=False):
    state = load_json(root / 'preparacion.json', {})
    if state.get('recipe_version') != config['recipe_version'] or state.get('config_sha256')!=sha_file(root/'adaptador.json') or state.get('complete') is not True:
        raise ValueError('Faltan datos preparados. ' + input_hint(config) + '; la primera apertura desde Ports debe instalarlos.')
    records = state.get('files', {})
    refreshed=False
    for name in config['required']:
        if name not in records or not safe_target(root, name).is_file():
            raise ValueError('Falta un dato necesario del juego: ' + name)
    for alternatives in config.get('required_any',[]):
        if not any(name in records and safe_target(root,name).is_file() for name in alternatives):
            raise ValueError('Faltan los datos principales de Unity. Revisa si debes añadir el OBB o el XAPK completo.')
    for name, record in records.items():
        p = safe_target(root, name)
        if quick and unchanged(p, record):
            continue
        if not p.is_file() or sha_file(p) != record['sha256']:
            raise ValueError('Archivo ausente o modificado: ' + name + '. Vuelve a ejecutar el preparador.')
        if quick:
            s=p.stat()
            if record.get('mtime_ns')!=s.st_mtime_ns:
                record['mtime_ns']=s.st_mtime_ns;record['bytes']=s.st_size;refreshed=True
    if refreshed:save_json(root/'preparacion.json',state)
    print('Datos completos y compatibles: ' + config['name'], flush=True)
    return state

def active_guard(root):
    if os.name == 'nt' or not Path('/proc').is_dir():
        return
    for p in Path('/proc').iterdir():
        if not p.name.isdigit() or int(p.name) == os.getpid():
            continue
        try:
            words = (p / 'cmdline').read_bytes().split(b'\0')
            if any(w.endswith((b'unity6-gles3', b'unity2017-loader', b'gmloadernext.aarch64', b'fifa14-host')) for w in words) and (p/'cwd').resolve() == root.resolve():
                raise ValueError('Cierra el juego antes de preparar sus datos.')
        except OSError:
            continue

class JoinedReader(io.RawIOBase):
    """Read Unity .splitN entries in numeric order, validating each ZIP CRC."""
    def __init__(self, parts):
        super().__init__()
        self.parts=iter(parts)
        self.current=None

    def readable(self):
        return True

    def readinto(self, buffer):
        data=self.read(len(buffer));buffer[:len(data)]=data
        return len(data)

    def read(self, size=-1):
        if self.closed:raise ValueError('Lectura de un archivo cerrado')
        if size==0:return b''
        result=[]
        remaining=size
        while remaining!=0:
            if self.current is None:
                try:z,info,key=next(self.parts)
                except StopIteration:break
                self.current=z.open(info)
            chunk=self.current.read(remaining)
            if not chunk:
                self.current.close();self.current=None
                continue
            result.append(chunk)
            if remaining>0:remaining-=len(chunk)
        return b''.join(result)

    def close(self):
        if self.current is not None:self.current.close();self.current=None
        super().close()


class JoinedSource:
    def __init__(self, parts):self.parts=parts
    def open(self, info):return JoinedReader(self.parts)


class ExtentReader:
    def __init__(self,source,extents):
        self.source=source
        self.extents=iter(extents)
        self.remaining=0

    def read(self,size):
        output=bytearray()
        while len(output)<size:
            if not self.remaining:
                extent=next(self.extents,None)
                if extent is None:
                    break
                offset,self.remaining=extent
                self.source.seek(offset)
            length=min(self.remaining,size-len(output))
            data=self.source.read(length)
            if len(data)!=length:
                raise ValueError('Expansion OBB incompleta')
            output.extend(data)
            self.remaining-=length
        return output


class ExtentSource:
    def __init__(self,path,extents):
        self.path=path
        self.extents=extents

    @contextlib.contextmanager
    def open(self,info):
        with self.path.open('rb') as source:
            yield ExtentReader(source,self.extents)


class DirectorySource:
    def __init__(self, path):
        self.path = path

    @contextlib.contextmanager
    def open(self, info):
        with self.path.open('rb') as stream:
            yield stream


class Inputs:
    def __init__(self, paths, config, temp, root=None):
        self.stack = contextlib.ExitStack()
        self.jobs = {}
        self.apks = []
        self.obb = []
        self.config = config
        self.temp = Path(temp)
        self.inputs = []
        self.spooled = []
        self.root = root
        self.obbs = 0
        self.imported_zip = False
        self.flat_apk_targets=set()
        try:
            # GTA III loads overrides from the APK after its OBB base.
            for p in sorted(map(Path,paths),key=lambda path:path.suffix.lower()!='.obb'):
                self.add(Path(p))
            if not config.get('keep_unity_splits'):
                self.join_splits()
        except BaseException:
            self.stack.close()
            raise

    def close(self):
        self.stack.close()

    def join_splits(self):
        groups={}
        for name,job in self.jobs.items():
            match=re.fullmatch(r'(assets/.+)\.split(0|[1-9][0-9]*)',name)
            if match:groups.setdefault(match[1],{})[int(match[2])]=(name,job)
        for name,parts in groups.items():
            if name in self.jobs:
                raise ValueError('Recurso duplicado completo y dividido: '+name)
            if len(parts)>4096 or sorted(parts)!=list(range(len(parts))):
                raise ValueError('Faltan partes .split de '+name+'. Usa el APK/XAPK completo.')
            ordered=[parts[n][1] for n in range(len(parts))]
            signature='|'.join(job[2] for job in ordered)
            key='unity-split:'+hashlib.sha256(signature.encode()).hexdigest()
            info=zipfile.ZipInfo(name)
            info.file_size=sum(job[1].file_size for job in ordered)
            info.CRC=zlib.crc32(signature.encode())
            for part,job in parts.values():del self.jobs[part]
            self.jobs[name]=(JoinedSource(ordered),info,key)

    def zip_open(self, path):
        z = self.stack.enter_context(zipfile.ZipFile(path))
        names = set()
        total = 0
        for info in z.infolist():
            relative(info.filename)
            key = info.filename.casefold()
            if key in names:
                raise ValueError('Nombres duplicados dentro del archivo')
            names.add(key)
            total += info.file_size
            if (info.external_attr >> 16) & 0o170000 == 0o120000:
                raise ValueError('No se admiten enlaces dentro del archivo')
        if total > 32 * 1024**3 or len(names) > 100000:
            raise ValueError('Paquete demasiado grande para este preparador')
        return z

    def add_job(self, name, z, info, source_id):
        key = info.filename + ':' + str(info.CRC) + ':' + str(info.file_size)
        old = self.jobs.get(name)
        if old and (old[1].CRC, old[1].file_size) != (info.CRC, info.file_size):
            raise ValueError('Dos paquetes contienen datos distintos para ' + name + '. Usa una sola versión del juego.')
        self.jobs[name] = (z, info, key)

    def add(self, path, stable_id=None, original_name=None):
        s = path.stat()
        logical_name=original_name or path.name
        source_id = stable_id or logical_name + ':' + str(s.st_size) + ':' + str(s.st_mtime_ns)
        self.inputs.append({'name':logical_name, 'bytes':s.st_size, 'mtime_ns':s.st_mtime_ns})
        if self.config.get('prepared_data_zip'):
            if self.imported_zip or (not path.is_dir() and path.suffix.lower() != '.zip'):
                raise ValueError('Pon un solo ZIP o carpeta de datos de esta revisión en gamedata.')
            archive = None if path.is_dir() else self.zip_open(path)
            archive_members = None if archive is None else set(archive.namelist())
            for name, rule in self.config['prepared_data_zip'].items():
                if archive is None:
                    candidates = [safe_target(path, name), safe_target(path, rule['member'])]
                    target = next((p for p in candidates if p.is_file() and not p.is_symlink()), None)
                    if target is None:
                        raise ValueError('Falta en gamedata: ' + name)
                    info = zipfile.ZipInfo(name)
                    info.file_size = target.stat().st_size
                    info.CRC = zlib.crc32(rule['sha256'].encode())
                    self.add_job(name, DirectorySource(target), info, source_id)
                else:
                    info = next((archive.getinfo(n) for n in [rule['member'], name] if n in archive_members), None)
                    if info is None:
                        raise ValueError('Falta en el ZIP: ' + rule['member'])
                    self.add_job(name, archive, info, source_id)
                if info.file_size != rule['bytes']:
                    raise ValueError('El ZIP pertenece a otra revisión: ' + rule['member'])
            self.imported_zip = True
            return
        if path.suffix.lower() == '.xapk' or (path.suffix.lower() == '.zip' and self.config.get('obb_zip')):
            outer = self.zip_open(path)
            found = False
            for info in sorted(outer.infolist(),key=lambda item:PurePosixPath(item.filename).suffix.lower()!='.obb'):
                suffix = PurePosixPath(info.filename).suffix.lower()
                if info.is_dir() or suffix not in ('.apk', '.obb'):
                    continue
                if path.suffix.lower() == '.zip' and suffix != '.obb':
                    continue
                identity_key=source_id+':'+info.filename+':'+str(info.CRC)+':'+str(info.file_size)
                nested=self.temp/(hashlib.sha256(identity_key.encode()).hexdigest()+suffix)
                progress(2,'LEYENDO XAPK',PurePosixPath(info.filename).name)
                if not nested.is_file() or nested.stat().st_size!=info.file_size:
                    pending=nested.with_suffix(suffix+'.preparando')
                    with outer.open(info) as src,pending.open('wb') as dst:
                        for block in iter(lambda:src.read(4*1024*1024),b''):
                            dst.write(block)
                            progress(2+3*dst.tell()/max(1,info.file_size),'LEYENDO XAPK',PurePosixPath(info.filename).name)
                        dst.flush();os.fsync(dst.fileno())
                    os.replace(pending,nested)
                self.spooled.append(nested)
                self.add(nested, identity_key, PurePosixPath(info.filename).name)
                found = True
            if not found:
                raise ValueError('El XAPK no contiene APK ni OBB')
            return
        if path.suffix.lower() not in ('.apk', '.obb'):
            raise ValueError('Formato no admitido: ' + path.name)
        suffix=path.suffix.lower()
        if suffix in self.config.get('input_hashes',{}):
            expected=self.config['input_hashes'][suffix]
            if sha_file(path,lambda done:progress(6,'VERIFICANDO ARCHIVO ORIGINAL',
                    f'{done//1048576} DE {s.st_size//1048576} MIB'))!=expected:
                raise ValueError('Archivo incompatible: '+logical_name+'. Se requiere '+self.config['version']+'.')
        if suffix=='.obb':
            self.obbs+=1
            raw_obb=self.config.get('raw_obb')
            if raw_obb:
                self.obb.append((path, raw_obb, self.config.get('input_hashes',{}).get('.obb',source_id)))
                return
        if suffix=='.obb' and self.config.get('obb_extents'):
            extents=load_json(self.root/self.config['obb_extents'],{})
            for name,rule in extents.items():
                relative(name)
                info=zipfile.ZipInfo(name)
                info.file_size=rule['bytes']
                info.CRC=zlib.crc32(rule['sha256'].encode())
                self.jobs[name]=(ExtentSource(path,rule['extents']),info,rule['sha256'])
            return
        flat=self.config.get('flat_android')
        if suffix=='.obb' and flat and not flat.get('obb'):
            raise ValueError('Esta edición necesita un APK completo con sus recursos.')
        if suffix=='.obb' and not flat and not self.config.get('extract_obb_only'):
            target = 'storage/Android/obb/' + self.config['package'] + '/' + logical_name
            self.obb.append((path, target, source_id))
            if not zipfile.is_zipfile(path):
                return
        z = self.zip_open(path)
        if path.suffix.lower() == '.apk':
            self.apks.append(z)
        library_prefix='lib/'+self.config.get('native_abi','arm64-v8a')+'/'
        for info in z.infolist():
            if info.is_dir():
                continue
            name = info.filename
            target = None
            if flat:
                if suffix=='.obb':
                    if name in flat['resources']:
                        target=name
                elif name in flat['native']:
                    target=flat['native'][name]
                elif name in flat.get('renamed_resources', {}):
                    target=flat['renamed_resources'][name]
                elif name.startswith('assets/') and name[7:] in flat['resources']:
                    target=name[7:]
                if target and suffix=='.apk' and target not in self.flat_apk_targets:
                    self.jobs.pop(target,None)
                    self.flat_apk_targets.add(target)
                if target and suffix=='.obb' and target in self.flat_apk_targets:
                    continue
            elif name.startswith('assets/'):
                target = name
            elif path.suffix.lower() == '.obb' and name.startswith('bin/Data/'):
                target = 'assets/' + name
            elif name.startswith(library_prefix) and name.endswith('.so'):
                target = self.config.get('guest_directory','lib')+'/' + PurePosixPath(name).name
            if target and (not self.config.get('source_include') or target in self.config['source_include']):
                if self.config.get('apk_overrides_obb') and suffix == '.apk':
                    self.jobs.pop(target, None)
                self.add_job(target, z, info, source_id)

    def validate(self):
        progress(2,'COMPROBANDO ARCHIVOS','VERIFICANDO VERSION Y PARTES DE UNITY')
        if not self.apks and not self.imported_zip:
            raise ValueError('Falta el APK. Un OBB por sí solo no incluye el código Android ARM64.')
        if self.config.get('needs_obb') and self.obbs!=1:
            raise ValueError('Añade el OBB exacto de esta edición.')
        for alternatives in self.config.get('required_any',[]):
            if not any(n in self.jobs for n in alternatives):
                raise ValueError('Faltan los datos principales de Unity: añade también el OBB o el XAPK completo.')
        generated={'apk-assets.tsv',self.config.get('runtime_apk_name','runtime-assets.apk')}
        generated.update(self.config.get('data_aliases',{}))
        generated.update(self.config.get('generated_files',[]))
        copied_obb={name for _,name,_ in self.obb}
        for name in self.config['required']:
            if name not in generated and name not in self.jobs and name not in copied_obb:
                raise ValueError('Falta '+name+'. Añade todos los APK/splits y su OBB o usa el XAPK completo.')
        for name, accepted in self.config['critical'].items():
            progress(5,'COMPROBANDO VERSION',PurePosixPath(name).name)
            if name not in self.jobs:
                raise ValueError('No se encontró ' + name + '. Revisa APK, OBB y versión ARM64.')
            z, info, key = self.jobs[name]
            with z.open(info) as f:
                h = hashlib.sha256()
                for block in iter(lambda:f.read(4*1024*1024), b''):
                    h.update(block)
            if h.hexdigest() not in accepted:
                raise ValueError('Versión incompatible en ' + name + '. Se requiere ' + self.config['version'] + '.')
        for name in self.config.get('arm64_libraries',('lib/libmain.so', 'lib/libunity.so', 'lib/libil2cpp.so')):
            if name not in self.jobs:
                raise ValueError('Falta la biblioteca ARM64: ' + name)
            z, info, key = self.jobs[name]
            with z.open(info) as f:
                head = f.read(20)
            if head[:5] != b'\x7fELF\x02' or head[18:20] != b'\xb7\x00':
                raise ValueError('La biblioteca no es ARM64: ' + name)
        for name in self.config.get('armv7_libraries',[]):
            z,info,_=self.jobs[name]
            with z.open(info) as f:
                head=f.read(20)
            if head[:5]!=b'\x7fELF\x01' or head[18:20]!=b'\x28\x00':
                raise ValueError('La biblioteca no es ARMv7: '+name)

def prepare(root, config, paths, force=False):
    active_guard(root)
    config_sha = sha_file(root/'adaptador.json')
    prior = load_json(root/'preparacion.json', {})
    signature = input_signature(paths)
    if not force and prior.get('config_sha256') == config_sha and prior.get('input_signature') == signature:
        try:
            check(root, config, quick=True)
            print('Sin cambios: no se ha repetido la extracción ni la conversión.', flush=True)
            return
        except ValueError:
            pass
    compatible_state=prior.get('config_sha256')==config_sha or prior.get('config_sha256') in config.get('compatible_state_hashes',[])
    old_files = prior.get('files', {}) if compatible_state else {}
    ready_outputs=load_json(root/'recursos/ready-outputs.json',{})
    # No respaldos ni partidas: solo datos comerciales identificados y archivos de estado.
    state = {'complete':False, 'recipe_version':config['recipe_version'], 'config_sha256':config_sha,
             'input_signature':signature, 'files':{},
             'recipe':prior.get('recipe', {}) if compatible_state else {}}
    # Reuse verified complete nested APK/OBB entries after an interrupted XAPK.
    if any(path.suffix.lower() in ('.xapk','.zip') for path in paths):
        spool=safe_target(root,'.preparador-entradas');spool.mkdir(exist_ok=True)
        temporary_dir=contextlib.nullcontext(spool)
    else:
        temporary_dir=tempfile.TemporaryDirectory(prefix='.preparador-',dir=str(root))
    with temporary_dir as temp:
        source = Inputs(paths, config, temp, root)
        try:
            source.validate()
            total = sum(i.file_size for z,i,key in source.jobs.values())
            if shutil.disk_usage(root).free < min(total, 512*1024*1024) + 128*1024*1024:
                raise ValueError('No hay espacio suficiente para preparar los datos.')
            # Preserve earlier checkpoints if the user cancels during an
            # early retry, even before this run reaches the first file.
            inputs=set(source.jobs)|{name for _,name,_ in source.obb}
            state['files'].update((name,record) for name,record in old_files.items() if name in inputs)
            save_json(root/'preparacion.json', state)
            changed = set()
            done = 0
            visited = 0
            last = time.monotonic()
            last_checkpoint=last
            for name, (z, info, source_key) in sorted(source.jobs.items()):
                dest = safe_target(root, name)
                old = old_files.get(name, {})
                if not force and old.get('source_key') == source_key and unchanged(dest, old):
                    state['files'][name] = old
                    visited+=info.file_size
                    continue
                # Recover known, already converted outputs even if the state
                # file was lost/interrupted. Verify both sides; never guess.
                ready=ready_outputs.get(name)
                if not force and ready and dest.is_file() and sha_file(dest)==ready['target_sha256']:
                    h=hashlib.sha256()
                    with z.open(info) as src:
                        for block in iter(lambda:src.read(4*1024*1024),b''):h.update(block)
                    if h.hexdigest()==ready['source_sha256']:
                        state['files'][name]=identity(dest,source_key,ready['target_sha256'])
                        visited+=info.file_size
                        continue
                dest.parent.mkdir(parents=True, exist_ok=True)
                temp_file = dest.with_name(dest.name+'.preparando')
                h = hashlib.sha256()
                with z.open(info) as src, temp_file.open('wb') as dst:
                    for block in iter(lambda:src.read(4*1024*1024), b''):
                        h.update(block)
                        dst.write(block)
                        done += len(block)
                        progress(10+30*(visited+dst.tell())/max(1,total),'EXTRAYENDO DATOS',PurePosixPath(name).name)
                    dst.flush()
                    os.fsync(dst.fileno())
                expected = config.get('prepared_data_zip', {}).get(name, {}).get('sha256')
                if expected and h.hexdigest() != expected:
                    raise ValueError('Los datos no corresponden a esta revisión: ' + name)
                if isinstance(z,ExtentSource) and h.hexdigest()!=source_key:
                    raise ValueError('No coincide el recurso OBB '+name)
                os.replace(str(temp_file), str(dest))
                state['files'][name] = identity(dest, source_key, h.hexdigest())
                changed.add(name)
                visited+=info.file_size
                if time.monotonic() - last > 2:
                    print('Extrayendo: %.0f MiB' % (done/1048576), flush=True)
                    last = time.monotonic()
                if time.monotonic()-last_checkpoint>3:
                    save_json(root/'preparacion.json',state)
                    last_checkpoint=time.monotonic()
            save_json(root/'preparacion.json',state)
            for path, name, source_key in source.obb:
                dest = safe_target(root, name)
                old = old_files.get(name, {})
                if not force and old.get('source_key') == source_key and unchanged(dest, old):
                    state['files'][name] = old
                    continue
                dest.parent.mkdir(parents=True, exist_ok=True)
                temporary = dest.with_name(dest.name+'.preparando')
                h=hashlib.sha256()
                length=path.stat().st_size
                with path.open('rb') as src, temporary.open('wb') as dst:
                    for block in iter(lambda:src.read(4*1024*1024),b''):
                        dst.write(block);h.update(block)
                        progress(40,'COPIANDO EXPANSION OBB',
                                 f'{dst.tell()//1048576} DE {length//1048576} MIB')
                    dst.flush();os.fsync(dst.fileno())
                os.replace(str(temporary),str(dest))
                state['files'][name] = identity(dest,source_key,h.hexdigest())
                save_json(root/'preparacion.json',state)
            print('Aplicando la receta compatible de ' + config['name'] + '...', flush=True)
            from recetas import apply_recipe
            transformed=apply_recipe(root, config, state, changed)
            if config.get('post_il2cpp') and sha_file(root/'lib/libil2cpp.so')!=config['post_il2cpp']:
                raise ValueError('La biblioteca del juego no coincide con el parche de esta versión.')
            if config.get('runtime_apk'):
                apk_name=config.get('runtime_apk_name','runtime-assets.apk')
                apk = root/apk_name
                # Almacenar sin compresión evita descompresión del APK al jugar.
                old = old_files.get(apk_name, {})
                if force or changed or transformed or not unchanged(apk,old):
                    temporary = apk.with_name(apk.name+'.preparando')
                    pack_start=95 if config['id']=='blasphemous' else 90 if config.get('elderand_recipe') else 45
                    members=config.get('runtime_apk_members')
                    if members is None:
                        excluded=set(config.get('runtime_apk_exclude',[]))
                        members=sorted(n for n in state['files'] if n.startswith('assets/') and n not in excluded)
                    pack_total=sum(state['files'][n]['bytes'] for n in members)
                    pack_done=0
                    progress(pack_start,'EMPAQUETANDO RECURSOS','COPIANDO DATOS PARA EL CARGADOR',force=True)
                    with zipfile.ZipFile(temporary,'w',compression=zipfile.ZIP_STORED,allowZip64=True) as out:
                        written = set()
                        for z in source.apks:
                            for info in z.infolist():
                                n=info.filename
                                if config.get('runtime_apk_members') is not None or info.is_dir() or n.startswith(('assets/','lib/','META-INF/')) or n in written:
                                    continue
                                if 'runtime_apk_metadata' in config and n not in config['runtime_apk_metadata']:
                                    continue
                                written.add(n)
                                with z.open(info) as src,out.open(n,'w') as dst:
                                    shutil.copyfileobj(src,dst,4*1024*1024)
                        for name in sorted(members):
                            info=zipfile.ZipInfo(name);info.file_size=(root/name).stat().st_size
                            info.compress_type=zipfile.ZIP_STORED
                            with (root/name).open('rb') as src,out.open(info,'w',force_zip64=info.file_size>zipfile.ZIP64_LIMIT) as dst:
                                for block in iter(lambda:src.read(4*1024*1024),b''):
                                    dst.write(block);pack_done+=len(block)
                                    progress(pack_start+(98-pack_start)*pack_done/max(1,pack_total),
                                             'EMPAQUETANDO RECURSOS',f'{pack_done//1048576} DE {pack_total//1048576} MIB')
                    size=temporary.stat().st_size
                    progress(98,'VERIFICANDO APK DE RECURSOS','COMPROBANDO ARCHIVO ESCRITO',force=True)
                    with temporary.open('r+b') as stream:
                        os.fsync(stream.fileno())
                    apk_hash=sha_file(temporary,lambda done: progress(98,'VERIFICANDO APK DE RECURSOS',
                                       f'{done//1048576} DE {size//1048576} MIB'))
                    os.replace(str(temporary),str(apk))
                    state['files'][apk_name]=identity(apk,digest=apk_hash)
                    save_json(root/'preparacion.json',state)
                else:
                    state['files'][apk_name]=old
                if config.get('asset_index'):
                    rows=[]
                    with zipfile.ZipFile(apk) as archive, apk.open('rb') as raw:
                        for item in archive.infolist():
                            if not item.filename.startswith('assets/'):
                                continue
                            raw.seek(item.header_offset+26)
                            name_size,extra_size=struct.unpack('<HH',raw.read(4))
                            rows.append(f'{item.header_offset+30+name_size+extra_size}\t{item.file_size}\t{item.filename[7:]}\n')
                    value=''.join(rows).encode()
                    atomic(root/'apk-assets.tsv',value)
                    state['files']['apk-assets.tsv']=identity(root/'apk-assets.tsv',digest=hashlib.sha256(value).hexdigest())
            progress(99,'VERIFICANDO INSTALACION','COMPROBANDO REQUISITOS DEL JUEGO',force=True)
            for name in config['required']:
                if name not in state['files'] or not (root/name).is_file():
                    raise ValueError('La preparación no produjo ' + name)
            for alternatives in config.get('required_any',[]):
                if not any(name in state['files'] and safe_target(root,name).is_file() for name in alternatives):
                    raise ValueError('Faltan los datos principales de Unity. Revisa si debes añadir el OBB o el XAPK completo.')
            state['complete']=True
            state['completed_at']=time.strftime('%Y-%m-%dT%H:%M:%S')
            atomic(root/'game-data.sha256', ''.join(r['sha256']+'  '+n+'\n' for n,r in sorted(state['files'].items())).encode())
            if config['id']=='blasphemous':
                marker=state['files']['runtime-assets.apk']['sha256'].encode()
                atomic(root/'data-ready',marker)
                atomic(root/'.assets-ready-4x3',marker)
            if config.get('ready_marker'):
                atomic(root/config['ready_marker'],b'{"complete":true}\n')
            save_json(root/'preparacion.json',state)
            # Only disposable encoder cache generated by this preparer. Never
            # remove input archives, user saves or an unknown directory/link.
            cache=root/'.cache-texturas'
            if cache.is_dir() and not cache.is_symlink() and cache.resolve().parent==root.resolve():
                for item in cache.iterdir():
                    if item.is_file() and len(item.stem)==64 and all(c in '0123456789abcdef' for c in item.stem) and item.suffix in ('.astc','.json','.writing'):
                        item.unlink()
                if not any(cache.iterdir()):cache.rmdir()
            progress(100,'INSTALACION COMPLETA','INICIANDO EL JUEGO',final=1)
            print('LISTO: todos los datos están instalados y extraídos.'+(' Copia el adaptador y su lanzador juntos a ports.' if os.name=='nt' else ' Iniciando el juego.'),flush=True)
            print('Las próximas aperturas no extraen ni convierten los datos.',flush=True)
        finally:
            source.close()
        if state['complete']:
            for item in source.spooled:
                item.unlink(missing_ok=True)
            temp_path = Path(temp)
            if temp_path.is_dir() and not temp_path.is_symlink() and temp_path.resolve().parent == root.resolve() and not any(temp_path.iterdir()):
                temp_path.rmdir()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs',nargs='*',type=Path)
    parser.add_argument('--root',type=Path,default=ROOT)
    parser.add_argument('--check',action='store_true')
    parser.add_argument('--quick',action='store_true')
    parser.add_argument('--inputs-unchanged',action='store_true')
    parser.add_argument('--force',action='store_true')
    parser.add_argument('--self-test',action='store_true')
    args=parser.parse_args()
    root=args.root.resolve()
    config=load_json(root/'adaptador.json',None)
    if not config:
        raise ValueError('Falta adaptador.json')
    if args.self_test:
        from recetas import dependencies
        dependencies()
        print('Preparador y módulos de textura disponibles.')
    elif args.check:
        check(root,config,args.quick)
        if args.inputs_unchanged:
            if cleanup_pending(root):
                raise ValueError('Falta finalizar la liberacion de originales; abre el instalador.')
            paths=discover_inputs(root)
            signature=input_signature(paths)
            if paths and signature!=load_json(root/'preparacion.json',{}).get('input_signature'):
                raise ValueError('Hay nuevos archivos de entrada; se prepararan antes de iniciar.')
    else:
        paths=args.inputs or discover_inputs(root)
        if not paths and not cleanup_pending(root):
            raise ValueError(input_hint(config) + ' y vuelve a ejecutar el preparador.')
        android_install(root,config,paths,args.force,prepare,check,load_json,save_json,progress)

def discover_inputs(root):
    config=load_json(root/'adaptador.json',{})
    generated=config.get('runtime_apk_name','runtime-assets.apk')
    extensions=('.apk','.obb','.xapk','.zip') if config.get('obb_zip') or config.get('prepared_data_zip') else ('.apk','.obb','.xapk')
    gamedata=root/'gamedata'
    preferred=sorted(p for p in gamedata.iterdir() if p.is_file() and p.suffix.lower() in extensions) if gamedata.is_dir() else []
    if config.get('prepared_data_zip') and gamedata.is_dir():
        first_name, first_rule = next(iter(config['prepared_data_zip'].items()))
        subdirs = sorted(p for p in gamedata.iterdir() if p.is_dir() and not p.is_symlink())
        matches = [c for c in [gamedata, *subdirs] if (c/first_name).is_file() or (c/first_rule['member']).is_file()]
        if matches:
            return [*preferred, *matches]
    if preferred:
        return preferred
    return sorted(p for directory in [root/'entrada',root] if directory.is_dir() for p in directory.iterdir()
                  if p.is_file() and p.suffix.lower() in extensions and
                     not (p.parent==root and p.name==generated))

def input_signature(paths):
    result=[]
    for path in paths:
        info=path.stat()
        if path.is_dir():
            for child in sorted(p for p in path.rglob('*') if p.is_file()):
                current=child.stat()
                result.append({'name':path.name+'/'+child.relative_to(path).as_posix(),
                               'bytes':current.st_size,'mtime_ns':current.st_mtime_ns})
            continue
        result.append({'name':path.name,'bytes':info.st_size,'mtime_ns':info.st_mtime_ns})
    return result

if __name__=='__main__':
    def cancel_preparation(signum,frame):
        raise KeyboardInterrupt
    if os.name!='nt':signal.signal(signal.SIGTERM,cancel_preparation)
    try:
        main()
    except KeyboardInterrupt:
        print('Preparación cancelada. Puedes continuar desde Ports.',file=sys.stderr,flush=True)
        sys.exit(125)
    except Exception as error:
        progress(0,'NO SE PUDO INSTALAR',str(error),final=-1)
        print('\nERROR: '+str(error),file=sys.stderr,flush=True)
        sys.exit(1)
