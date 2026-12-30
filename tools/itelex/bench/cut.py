"""A long telegram whose first call the road breaks off (road.py --cut-after 70). Twins on 127.0.0.1:8181 and :8281."""
import json,time,urllib.request as U
def c(p,b=None): return json.loads(U.urlopen(U.Request('http://127.0.0.1:%d/api/telex'%p,json.dumps(b).encode() if b else None,{'Content-Type':'application/json'}),timeout=9).read())
s=time.strftime('%M%S'); text='Обрыв %s. '%s+'Длинная телеграмма, которую оборвут на середине. '*4
print(c(8181,{'op':'send','to':10201,'text':text}).get('said')); seen=set(); t=time.time()
while time.time()-t<50:
    a=[x for x in c(8181)['box'] if x['mine'] and s in x['text']][0]; b=[x for x in c(8281)['box'] if not x['mine'] and s in x['text']]
    k=(a['word'],a['tries'],tuple((x['cut'],len(x['text'])) for x in b))
    if k not in seen: seen.add(k); print('%4.0f s'%(time.time()-t),'A:',a['word'],'tries',a['tries'],'| B copies (cut, letters):',k[2],flush=True)
    if a['word']=='ДОСТАВЛЕНО': break
    time.sleep(1)
print('whole and equal:',len(b)==1 and not b[0]['cut'] and b[0]['text']==a['text'])
