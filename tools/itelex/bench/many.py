"""N telegrams each way at once: many.py N. Twins on 127.0.0.1:8181 and :8281."""
import json,time,sys,urllib.request as U
def c(p,b=None):
    for _ in range(6):
        try: return json.loads(U.urlopen(U.Request('http://127.0.0.1:%d/api/telex'%p,json.dumps(b).encode() if b else None,{'Content-Type':'application/json'}),timeout=9).read())
        except OSError: time.sleep(1)
n=int(sys.argv[1]); s=time.strftime('%M%S')
for i in range(n):
    c(8181,{'op':'send','to':10201,'text':'Туда %d, %s, чайник!'%(i,s)}); c(8281,{'op':'send','to':10101,'text':'Обратно %d, %s, щука'%(i,s)})
t=time.time()
while time.time()-t<55:
    a=[x for p in(8181,8281) for x in c(p)['box'] if x['mine'] and s in x['text']]
    if all(x['word']=='ДОСТАВЛЕНО' for x in a): break
    time.sleep(1.5)
print('%.0f s'%(time.time()-t),{w:sum(x['word']==w for x in a) for w in {x['word'] for x in a}},'more than one call:',sum(x['tries']>0 for x in a))
