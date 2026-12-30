"""What both twins have in their boxes. Twins on 127.0.0.1:8181 and :8281."""
import json,urllib.request as U
for n,p in(('A',8181),('B',8281)):
    for t in json.loads(U.urlopen('http://127.0.0.1:%d/api/telex'%p,timeout=8).read())['box'][:9]: print(n,'→' if t['mine'] else '←',t['id'],t['number'],t['name'],t['word'],'tries',t['tries'],'CUT' if t['cut'] else '',repr(t['text'])[:60])
