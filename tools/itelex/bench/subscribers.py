"""Two twins and the virtual subscribers of NickoScope-Telex (services/telex3615/tools/bench/virtual_subscribers.py): a Minitel's office
and a plain telex. subscribers.py ADDRESS-OF-THIS-COMPUTER"""
import os,json,time,urllib.request as U
def c(p,b=None,path='/api/telex'):
    for _ in range(6):
        try: return json.loads(U.urlopen(U.Request('http://127.0.0.1:%d%s'%(p,path),json.dumps(b).encode() if b else None,{'Content-Type':'application/json'}),timeout=40).read())
        except OSError as e: err=e; time.sleep(1)
    raise err
import sys
H=sys.argv[1]            # this computer's address, as the twins see it
s=time.strftime('%M%S'); bad=[]
def ok(x,w): print(('ok   ' if x else 'FAIL ')+w,flush=True); x or bad.append(w)
for p in (8181,8281):
    c(p,{'op':'book','number':10401,'name':'Телекс','host':H,'port':1401}); c(p,{'op':'book','number':10301,'name':'Минитель','host':H,'port':1301})
def wait(f,sec):
    t=time.time()
    while time.time()-t<sec:
        r=f()
        if r: return r
        time.sleep(1)
def word(p,text): return next((x['word'] for x in c(p)['box'] if x['mine'] and text in x['text']),None)
def came(p,part): return next((x for x in c(p)['box'] if not x['mine'] and part in x['text']),None)
# panel -> Minitel's office, Russian
t1='МИНИТЕЛЮ ПРИВЕТ %s'%s; c(8181,{'op':'send','to':10301,'text':t1}); ok(wait(lambda: word(8181,t1)=='ДОСТАВЛЕНО',30),'panel -> Minitel: delivered, signed')
m=c(8616,path='/'); ok(any(t1 in x['text'] for x in m['minitel_inbox']),'it is in the Minitel inbox, in Russian: %s'%[ (x['peer'],x['trusted']) for x in m['minitel_inbox'] if t1 in x['text']])
# Minitel -> panel
t2='ОТ МИНИТЕЛЯ %s. ЧАЙ ГОТОВ'%s; r=c(8616,{'from':10301,'to':10201,'text':t2},path='/'); ok(r.get('status')=='delivered','Minitel -> panel: %s %s, code %s'%(r.get('status'),r.get('reason'),r.get('coding')))
g=wait(lambda: came(8281,t2),10); ok(g and g['number']==10301 and g['text']==t2,'the panel has it from 10301: %s'%repr(g and (g['number'],g['name'],g['text'])))
if os.environ.get('OFFICE_PAPERS'):      # the office was started with --papers: the panel has it proved, of its certificate's level
    ok(g and g.get('lvl')==3 and not g.get('alert'),'the office proved itself to the panel: level %s'%(g and g.get('lvl')))
    m=c(8616,path='/'); ok(any(t1 in x['text'] and x['trusted'] for x in m['minitel_inbox']),'and the office trusts the panel by its certificate')
# panel -> plain telex (ITA2) and its echo back
t3='ТЕЛЕКСУ ПРИВЕТ %s'%s; c(8181,{'op':'send','to':10401,'text':t3}); ok(wait(lambda: word(8181,t3)=='ДОСТАВЛЕНО',30),'panel -> telex: delivered, signed')
m=c(8616,path='/'); print('     the telex printed:',[x for x in m['telex'] if s in x][-1:])
g=wait(lambda: came(8181,'PRIVET %s'%s),40); ok(g and g['number']==10401 and 'ECHO 10401' in g['text'],      # this run's own, not an echo left from another
 'its echo came back to the panel: %s'%repr(g and (g['number'],g['name'],g['text'])))
print('subscribers:','failed' if bad else 'all well')
