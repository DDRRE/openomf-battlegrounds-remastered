"""Local functional check of the shipped host. Needs only Python 3.10+, an installed game and loopback UDP."""
import argparse,json,os,signal,socket,subprocess as sp,tempfile,time
from pathlib import Path
def check(b,why):
    if not b:raise RuntimeError(why)
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('host',type=Path)
p.add_argument('data',type=Path)
p.add_argument('--quick',action='store_true')
p.add_argument('--report',type=Path)
a=p.parse_args()
exe=str(a.host.resolve())
data=str(a.data.resolve())
env={k:v for k,v in os.environ.items() if not k.startswith('OPENBG_') and k not in ('MOUSE','HOLD','DISPLAY','WAYLAND_DISPLAY')}
env.update(OPENBG_NO_MUSIC='1')
proof={}
def run(*args,expect=True,extra=None):
    r=sp.run([exe,*map(str,args)],env={**env,**(extra or {})},timeout=90,capture_output=True,text=True)
    check((r.returncode==0)==expect,f"unexpected result {r.returncode}\n{r.stdout[-500:]}\n{r.stderr[-500:]}")
    return r
def verify():
    proof['version']=run('--version').stdout.strip()
    check('--probe' in run('--help').stdout,'missing probe documentation')
    bad=[['--typo','1'],['--port','0'],['--port','70000'],['--port','4.5'],['--max-players','17'],['--bind','localhost'],
         ['--bind','12.3.4.256'],['--frames','-1'],['--drain-seconds','-1'],['--log-format','csv'],['--probe','unsupported','--status-file',status],
         ['--launch','Practice'],['--listen'],['--choose','One Win,'],['--host','Demolition','--join','127.0.0.1']]
    for case in bad:run('--data',data,*case,expect=False)
    proof['invalid_invocations']=len(bad)
    for content in ('', '{','{"ready":true}', '{"schema":1,"unix_ms":1000,"live":true,"ready":true,"available":true,"phase":"ready"}\n'):
        status.write_text(content)
        run('--probe','ready','--status-file',status,expect=False)
    proof['invalid_heartbeats']=4
    if a.quick:return
    options=json.loads(run(data,'--list','--log-format=json').stdout)
    check('Last Man Standing' in options['modes'] and 'The Desert' in options['arenas'],'multiplayer list')
    proof.update(options)
    secret=base/'match-password.txt'
    fixture='temporary-functional-test-only'
    secret.write_text(fixture+'\n')
    cfg={'OPENBG_HOST_DATA':data+os.sep,'OPENBG_HOST_LOG_FORMAT':'json','OPENBG_HOST_PORT':'0','OPENBG_HOST_BIND':'127.0.0.1'}
    r=run('--port','21004','--validate','--password-file',secret,extra=cfg)
    v=json.loads(r.stdout)
    check(v['phase']=='validated' and v['port']==21004 and fixture not in r.stdout+r.stderr, 'precedence, secrets or validation')
    proof['cli_over_env']=True
    check('unknown multiplayer' in run(data,'--arena','No such venue','--validate',expect=False).stderr,'invalid venue')
    # A occupied UDP port must never silently change. This socket accepts no traffic.
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as reserved:
        reserved.bind(('127.0.0.1',0));port=str(reserved.getsockname()[1])
        busy=run(data,'--port',port,'--status-file',status,'--frames',4,expect=False)
        check('Cannot bind' in busy.stderr and json.loads(status.read_bytes())['phase']=='failed','port retry or missing failure')
        proof['busy_port_rejected']=True
    status.unlink()
    args=[exe,'--data',data,'--status-file',str(status),'--port',port,'--log-format','json','--frames','198',
          '--host','Last Man Standing','--arena','The Desert','--password-file',str(secret),'--drain-seconds','1']
    proc=sp.Popen(args,env=env,stdout=sp.PIPE,stderr=sp.PIPE,text=True)
    try:
        deadline=time.monotonic()+90
        ticks=[]
        while time.monotonic()<deadline and proc.poll() is None:
            if status.exists():
                try:
                    v=json.loads(status.read_bytes())
                except (FileNotFoundError,PermissionError):
                    # A Windows reader can overlap replacement of an earlier heartbeat.
                    time.sleep(.01)
                    continue
                if v['ready']:
                    ticks.append(v['tick'])
                    if len(set(ticks))>=2:break
            time.sleep(.05)
        check(len(set(ticks))>=2,'failed to reach two full ready heartbeats')
        for probe in ('live','ready','available'):
            run('--probe',probe,'--status-file',status)
        if os.name=='posix':proc.send_signal(signal.SIGTERM)
        out,err=proc.communicate(timeout=20)
        check(proc.returncode==0 and fixture not in out+err, 'unexpected shutdown or secret in log')
        phases=[json.loads(x)['phase'] for x in out.splitlines()]
        check(phases[:2]==['starting','ready'] and phases[-1]=='stopped','phase sequence')
        if os.name=='posix':check('draining' in phases,'missing drain phase')
        proof.update(phases=phases,first_tick=ticks[0],last_tick=ticks[-1],password_not_logged=True)
        for probe in ('live','ready','available'):
            run('--probe',probe,'--status-file',status,expect=False)
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
    proof['terminal_probes_failed']=True
with tempfile.TemporaryDirectory(prefix='openbg-check-') as d:
    base=Path(d)
    env.update(OPENBG_PROFILE_DIR=d,HOME=d)
    status=base/'status.json'
    verify()
proof['result']='pass'
print(json.dumps(proof))
if a.report:a.report.write_text(json.dumps(proof,indent=2)+'\n')
