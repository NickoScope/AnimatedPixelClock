#!/usr/bin/env python3
"""A test station: station.py DIR. /mp3 /aac /aac128 /flac at the pace of real radio, with titles between the bytes; /pls and
/move lead to /mp3; /silent answers and says nothing; ?hang=4 hangs up after four seconds; POST /tts answers say.wav, POST /inference the words of heard.txt.
DIR holds 128.mp3 she.aac s.aac elochka.flac say.wav heard.txt; what a recogniser was sent is left there as heard.wav."""
import http.server,threading,time,sys,json
D=sys.argv[1].rstrip('/')+'/'; F={'/mp3':('128.mp3','audio/mpeg',16000),'/aac':('she.aac','audio/aacp',8000),'/aac128':('s.aac','audio/aac',16000),'/flac':('elochka.flac','audio/flac',170000)}
class H(http.server.BaseHTTPRequestHandler):
    def log_message(s,*a): print(time.strftime('%X'),s.path,s.headers.get('User-Agent'),flush=True)
    def do_POST(s):
        if s.path=='/inference':
            b=s.rfile.read(int(s.headers['Content-Length'])); i=b.index(b'RIFF'); print('STT',len(b),'WAV',len(b)-i,b[:60],flush=True); open(D+'heard.wav','wb').write(b[i:]); r=json.dumps({'text':open(D+'heard.txt').read()},ensure_ascii=False).encode(); s.send_response(200); s.send_header('Content-Type','application/json'); s.end_headers(); s.wfile.write(r); return
        b=json.loads(s.rfile.read(int(s.headers['Content-Length']))); print('TTS',b,s.headers.get('Authorization'),flush=True); d=open(D+'say.wav','rb').read(); s.send_response(200); s.send_header('Content-Type','audio/wav'); s.end_headers(); s.wfile.write(d)
    def do_GET(s):
        p,_,q=s.path.partition('?'); s.log_message()
        if p=='/pls': s.send_response(200); s.send_header('Content-Type','audio/x-scpls'); s.end_headers(); s.wfile.write(b'[playlist]\nFile1=/move\nTitle1=x\n'); return
        if p=='/move': s.send_response(302); s.send_header('Location','/mp3'); s.end_headers(); return
        if p=='/silent': s.send_response(200); s.send_header('Content-Type','audio/mpeg'); s.end_headers(); time.sleep(90); return
        if p not in F: s.send_error(404); return
        f,t,bps=F[p]; d=open(D+f,'rb').read(); s.send_response(200); s.send_header('Content-Type',t); s.send_header('icy-name','Test '+p); s.send_header('icy-metaint','8000'); s.end_headers(); at=0; n=0; t0=time.time(); left=8000; hang=float(q[5:]) if q.startswith('hang=') else 1e9
        try:
            while time.time()-t0<hang:
                k=min(1000,left); c=d[at:at+k]
                if len(c)<k: c+=d[:k-len(c)]; at=k-len(c) if False else (at+k)%len(d)
                else: at+=k
                s.wfile.write(c); left-=k; n+=k
                if not left:
                    m=("StreamTitle='Песня %d - Тест';"%(n//80000+1)).encode(); m+=b'\0'*(-len(m)%16); s.wfile.write(bytes([len(m)//16])+m); left=8000
                w=n/bps-3-(time.time()-t0)
                if w>0: time.sleep(w)
        except OSError: pass
http.server.ThreadingHTTPServer.daemon_threads=True; http.server.ThreadingHTTPServer(('0.0.0.0',8790),H).serve_forever()
