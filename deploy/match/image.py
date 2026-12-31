"""Build a deterministic OCI image archive from the static Linux x86_64 host."""
import gzip, hashlib, io, json, pathlib, shlex, struct, sys, tarfile
here = pathlib.Path(__file__).resolve().parent
exe = (here/'linux/openbg-host').read_bytes()
if exe[:6]!=b'\x7fELF\x02\x01' or exe[18:20]!=b'>\0':
    raise SystemExit('Expected Linux amd64 ELF')
start, = struct.unpack_from('<Q',exe,32)
size, count = struct.unpack_from('<HH',exe,54)
if any(struct.unpack_from('<I',exe,start+i*size)[0]==3 for i in range(count)):
    raise SystemExit('Build a static executable without a program interpreter first')

def packed(items):
    buf=io.BytesIO()
    with tarfile.open(fileobj=buf,mode='w',format=tarfile.USTAR_FORMAT) as t:
        for name,data,mode,user in items:
            info=tarfile.TarInfo(name)
            info.mode=mode
            info.uid=info.gid=user
            if data is None:
                info.type=tarfile.DIRTYPE
                t.addfile(info)
            else:
                info.size=len(data)
                t.addfile(info,io.BytesIO(data))
    return buf.getvalue()

def digest(b):
    return hashlib.sha256(b).hexdigest()
def encode(v):
    return json.dumps(v,sort_keys=True,separators=(',',':')).encode()
files=[]
def blob(b,kind):
    h=digest(b)
    files.append(('blobs/sha256/'+h,b,0o644,0))
    return dict(mediaType='application/vnd.oci.image.'+kind,digest='sha256:'+h,size=len(b))

layer=packed([(d,None,0o755,0) for d in ('usr','usr/bin','game','run')]+[
    ('run/openbg',None,0o750,65532),('usr/bin/openbg-host',exe,0o555,0)])
spec=dict(line.split(' ',1) for line in (here/'Dockerfile').read_text().splitlines() if line and not line.startswith('#'))
cfg=dict(User=spec['USER'],Env=shlex.split(spec['ENV']),WorkingDir=spec['WORKDIR'],
         ExposedPorts={spec['EXPOSE']:{}},StopSignal=spec['STOPSIGNAL'],
         Entrypoint=json.loads(spec['ENTRYPOINT']),Cmd=json.loads(spec['CMD']))
conf=blob(encode(dict(architecture='amd64',os='linux',config=cfg,rootfs=dict(
    type='layers',diff_ids=['sha256:'+digest(layer)]))),'config.v1+json')
archive=blob(gzip.compress(layer,compresslevel=9,mtime=0),'layer.v1.tar+gzip')
manifest=blob(encode(dict(schemaVersion=2,mediaType='application/vnd.oci.image.manifest.v1+json',
                          config=conf,layers=[archive])),'manifest.v1+json')
manifest.update(platform=dict(os='linux',architecture='amd64'),annotations={
    'org.opencontainers.image.ref.name':'openbg-match:proto4'})
files.append(('oci-layout',encode(dict(imageLayoutVersion='1.0.0')),0o644,0))
files.append(('index.json',encode(dict(schemaVersion=2,mediaType='application/vnd.oci.image.index.v1+json',
                                        manifests=[manifest])),0o644,0))
target = pathlib.Path(sys.argv[1]) if len(sys.argv)>1 else here/'openbg-match-4.oci.tar'
with target.open('xb') as out:
    out.write(packed(files))
print(target.name,manifest['digest'])
