"""All three twins get the build and their papers; then the true panel and its copy call the first one."""
import json,subprocess,sys,time,urllib.request as U,urllib.error
import os
PIN=os.environ.get('TWIN_PIN','')
S=os.environ.get('TWINS','.')+'/'; CA=S+'benchca/'      # the engine, the image fw.bin and the test office made by ca.py
def c(p,b=None,tries=40):
    for _ in range(tries):
        try: return json.loads(U.urlopen(U.Request('http://127.0.0.1:%d/api/telex'%p,json.dumps(b).encode() if b else None,{'Content-Type':'application/json'}),timeout=30).read())
        except urllib.error.HTTPError as e: return json.loads(e.read())
        except OSError: time.sleep(3)
    return {}
def info(p):
    try: return json.loads(U.urlopen('http://127.0.0.1:%d/api/info'%p,timeout=8).read().decode(errors='replace'),strict=False)
    except Exception: return {}
if 'push' in sys.argv:
    ps=[subprocess.Popen([sys.executable,S+'tw/push.py','127.0.0.1:%d'%p,S+'tw/fw.bin'],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL) for p in (8181,8281,8381)]
    [x.wait() for x in ps]; time.sleep(20)
for p in (8181,8281,8381):
    t=time.time()
    while time.time()-t<240:
        d=c(p,tries=3)
        if 'auth' in d and d.get('listens') and d.get('proof')==2: break      # proof: a twin that started anew may have gone back to an older build
        time.sleep(4)
    print(p,'version',info(p).get('version'),'ready' if 'auth' in d and d.get('proof')==2 else 'NOT READY (an older build runs)','papers',d.get('auth',{}).get('on'),flush=True)
for p,w in ((8181,'a'),(8281,'b'),(8381,'b')):
    if not c(p)['auth']['on']:
        r=c(p,{'op':'papers','pin':PIN,'root':open(CA+'ca/root.pub').read().strip(),'cert':open(CA+w+'.nkc').read(),'key':open(CA+w+'/device.key').read()}); print(p,'papers:',r.get('said') or r.get('error'),flush=True)
def send(frm,what):
    s=time.strftime('%M%S'); text='%s %s'%(what,s); c(frm,{'op':'send','to':10101,'text':text}); t=time.time(); a={}
    while time.time()-t<90:
        a=next((x for x in c(frm)['box'] if x['mine'] and s in x['text']),{})
        if a.get('st') in (5,6,7): break
        time.sleep(2)
    g=next((x for x in c(8181)['box'] if not x['mine'] and s in x['text']),None)
    print('%-22s %s, %2.0f s; the first panel has it: %s'%(what,a.get('word'),time.time()-t,g and {'level':g['lvl'],'COPY?':g['alert']}),flush=True)
send(8281,'НАСТОЯЩАЯ ПИШЕТ'); send(8381,'КОПИЯ ПИШЕТ'); send(8281,'НАСТОЯЩАЯ СНОВА')
print('the first panel warns of:',c(8181)['auth']['alerts'])
i=info(8181); print('memory of the first:',{k:i.get(k) for k in ('freeInternalHeap','dmaMin','allocFails')})
