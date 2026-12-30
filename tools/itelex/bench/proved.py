import json,sys,time,urllib.request as U
def c(p,b=None): return json.loads(U.urlopen(U.Request('http://127.0.0.1:%d/api/telex'%p,json.dumps(b).encode() if b else None,{'Content-Type':'application/json'}),timeout=30).read())
frm,to,num=int(sys.argv[1]),int(sys.argv[2]),int(sys.argv[3]); s=time.strftime('%M%S'); text='ПОДПИСАНО %s'%s
c(frm,{'op':'send','to':num,'text':text}); t=time.time(); w=None
while time.time()-t<70:
    a=[x for x in c(frm)['box'] if x['mine'] and s in x['text']][0]
    if a['word']!=w: w=a['word']; print('%3.0f s'%(time.time()-t),w,'lvl',a['lvl'],'alert',a['alert'],flush=True)
    if a['st'] in (5,6,7): break
    time.sleep(1)
b=[x for x in c(to)['box'] if not x['mine'] and s in x['text']]
print('there:',[(x['number'],x['name'],'lvl',x['lvl'],'alert',x['alert']) for x in b],'alerts there:',c(to)['auth']['alerts'])
