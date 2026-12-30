"""N telegrams each way at once: many.py N. Twins on 127.0.0.1:8181 and :8281."""
import json,time,sys,urllib.request as U
def c(p,b=None):
    for _ in range(6):
        try: return json.loads(U.urlopen(U.Request('http://127.0.0.1:%d/api/telex'%p,json.dumps(b).encode() if b else None,{'Content-Type':'application/json'}),timeout=9).read())
        except OSError: time.sleep(1)
n=int(sys.argv[1]); s=time.strftime('%M%S')
for i in range(n):
    c(8181,{'op':'send','to':10201,'text':'Туда %d, %s, чайник!'%(i,s)}); c(8281,{'op':'send','to':10101,'text':'Обратно %d, %s, щука'%(i,s)})
t=time.time(); sent={}; got=set(); tries=0      # a full box lets old telegrams go: remember what was seen
while time.time()-t<400:      # with certificates a call on a twin takes about 15 s
    for p in (8181,8281):
        for x in c(p)['box']:
            if s not in x['text']: continue
            if x['mine']: sent[x['text']]=x['word']; tries+=x['tries']>0 and x['word']=='ДОСТАВЛЕНО'
            else: got.add(x['text'])
    if len(sent)==2*n and all(w=='ДОСТАВЛЕНО' for w in sent.values()) and len(got)==2*n: break
    time.sleep(1.5)
good=len(sent)==2*n and all(w=='ДОСТАВЛЕНО' for w in sent.values()) and len(got)==2*n
print('%.0f s'%(time.time()-t),'sent and signed %d of %d, arrived %d of %d'%(sum(w=='ДОСТАВЛЕНО' for w in sent.values()),2*n,len(got),2*n))
print('many:','all well' if good else 'failed'); sys.exit(not good)
