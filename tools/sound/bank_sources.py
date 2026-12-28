# Picks the CC0 files of synth.bank out of the three repositories' lists. The tenor saxophone for the card: sgossner/VCSL, Tenor Saxophone/Non-Vibrato, *_vl3_rr1.wav
import re,urllib.parse
def rd(f): return [(int(a),b) for a,b in (l.rstrip('\n').split('\t') for l in open(f))]
out=[];tot=0
def take(repo,rows,pat):
    global tot; n=0
    for s,p in rows:
        if re.search(pat,p): out.append((repo,p)); tot+=s; n+=1
    print(n,pat)
v,d,g=rd('vsco.txt'),rd('vd.txt'),rd('gtr.txt')
V,D,G='sgossner/VSCO-2-CE','sfzinstruments/virtuosity_drums','freepats/spanish-classical-guitar'
take(V,v,r'Solo Violin/Arco Vib/.*_(G3|C4|E4|G4|C5|E5|G5|C6|E6|A6)_f\.wav$')
take(V,v,r'Violin Section/susVib/.*_v2\.wav$')
take(V,v,r'Cello Section/susvib/susvib_(C1|G1|D2|A2|E3|B3)_v3_1\.wav$')
take(V,v,r'Trumpet/sus/.*_v3_rr1\.wav$')
take(G,g,r'^samples/.*flac$')
take(D,d,r'Samples/(kickmic|mid)/kick/.*_snon_vl[24]_rr[12]\.flac$')
take(D,d,r'Samples/mid/snare/mid_snare_center_vl(8|18|28|36)\.flac$')
take(D,d,r'Samples/mid/(htom|ltom)/mid_[hl]tom_center_vl(6|14)\.flac$')
take(D,d,r'Samples/oh/hh/oh_hh_(closed|open)_vl[24]_rr[12]\.flac$')
take(D,d,r'Samples/oh/hh/oh_hh_(pedal|foot|chick|splash)[^/]*rr1\.flac$')
take(D,d,r'Samples/oh/crash/oh_crash_(crash|sizzle)_vl3_rr1\.flac$|oh_crash_crash_vl2_rr2\.flac$')
take(D,d,r'Samples/oh/ride/oh_ride_(ride|bell)_vl[13]_rr1\.flac$')
take(D,d,r'Samples/mid/snare/mid_snare_(rim|cross|side)[^/]*vl(5|8)\.flac$')
take(D,d,r'perc/close/.*(Agogo_(High|Low)_v2_rr1|Bongo[HL]_Hit1_v2_rr1|Cabasa1_Rub_v2_rr1|Claves1_Hit_v2_rr1|Cowbell1_Normal_v2_rr1|LShaker_Shake1D_rr1|Tamb1_Shake_rr1|Triangle1_Hit(M)?_v[12]_rr1)_Close')
for x in sorted(set(re.sub(r'_vl\d+.*','',p.split('/')[-1]) for s,p in d if '/oh/hh/' in p or '/mid/snare/' in p or '/tumba/' in p or '/conga/' in p)): print(x,end=' ')
print('\nвсего',len(out),'файлов',tot/1e6,'МБ')
with open('urls.cfg','w') as f:
    for r,p in out:
        f.write('url = "https://raw.githubusercontent.com/%s/HEAD/%s"\noutput = "raw/%s/%s"\n'%(r,urllib.parse.quote(p),r.split('/')[1],p.replace('"','')))
