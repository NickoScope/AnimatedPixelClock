"""The screen TELEX of a twin under the knob, as a picture: shots.py WEB-PORT WS-PORT "ok/cw/ok" out.png; needs grab.py of the twin tools and Pillow. Twins on 127.0.0.1:8181 and :8281."""
import os,sys,json,time,urllib.request as U
sys.path.insert(0,os.environ.get('TWIN_TOOLS','.'))
from grab import frames,picture
from PIL import Image
web,ws,steps,out=sys.argv[1],int(sys.argv[2]),sys.argv[3],sys.argv[4]
def g(p,d=None): return json.loads(U.urlopen(U.Request('http://127.0.0.1:%s%s'%(web,p),None if d is None else json.dumps(d).encode(),{'Content-Type':'application/json'}),timeout=10).read().decode(errors='replace'),strict=False)
pg=[p['i'] for p in g('/api/panel')['pages'] if p['name']=='NICKOTEL'][0]; g('/api/panel',{'show':{'page':pg}}); time.sleep(2.5)
pics=[]
def shot(): f=list(frames(port=ws,seconds=.5)); pics.append(picture(f[-1]))
shot()
for st in steps.split('/'):
    for k in st.split(','):
        if k: g('/api/ir/do?fn='+k); time.sleep(.6)
    time.sleep(1.2); shot()
w=Image.new('RGB',(394*2-10,200*((len(pics)+1)//2)),(40,40,48))
for i,m in enumerate(pics): w.paste(m.resize((384,192),0),((i%2)*394,(i//2)*200))
w.save(out); print(len(pics),'shots')
