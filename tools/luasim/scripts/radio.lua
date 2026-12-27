-- Радио: six faces of classic hi-fi, tuned by the knob.
--   1 Янтарь      the lit glass scale of a tube receiver, amber columns below it
--   2 Неон        the same, the columns are tubes of green light
--   3 Дека        two warm level meters of a Japanese cassette deck
--   4 Синий       black glass, two blue meters and green letters, the American way
--   5 Тюнер       a Japanese tuner of the seventies: one long scale, a lamp for a needle
--   6 NickoScope-XY-Hi-Fi  a laboratory tube: the wave of the sound, and beside it left against right
-- Click: choose a station. Again: the volume. Again: the face. Once more: out. Far left on the scale is "off".
PERIOD=60 FPS=20 DITHER=true
local S,C,F,abs,max,min,rad=math.sin,math.cos,math.floor,math.abs,math.max,math.min,math.rad
local up={} do local a,b="абвгдеёжзийклмнопрстуфхцчшщъыьэюя","АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"
 local B={} for c in b:gmatch("[\xD0\xD1][\x80-\xBF]") do B[#B+1]=c end local i=0 for c in a:gmatch("[\xD0\xD1][\x80-\xBF]") do i=i+1 up[c]=B[i] end end
local function upper(s) return (s:upper():gsub("[\xD0\xD1][\x80-\xBF]",up)) end

-- the lit glass of the scale: 1 amber, 2 blue
local function glass(slot,r,g,b,lr,lg,lb)
 px.clear(F(r*.1),F(g*.1),F(b*.1)) px.mode("add") px.glow(30,37,44,r,g,b,.5) px.glow(98,37,44,r,g,b,.5) px.mode("set") px.rect(0,33,128,31,0,0,0,true)
 px.line(0,33,127,33,lr,lg,lb) px.line(0,34,127,34,F(lr*.27),F(lg*.27),F(lb*.27)) px.save(slot) end
glass(1,104,50,14,150,92,36) glass(2,10,46,92,60,130,170)

-- a pair of level meters, painted once: face, ink, red, frame
local PY,A0=61,45
local function dir(q) local a=rad(-A0+2*A0*q) return S(a),-C(a) end
local function vuq(v) return max(0,min(1.06,.71*10^(v/20))) end
local function faces(slot,fr,fg,fb,ir,ig,ib,rr,rg,rb,hr,hg,hb)
 for m=0,1 do local cx,x0=31.5+m*65,1+m*65          -- one lamp under each glass; what spills over is painted out
  px.rect(x0-1,15,63,37,F(fr*.5),F(fg*.5),F(fb*.5),true) px.mode("add") px.glow(cx,48,56,fr,fg,fb,.62) px.mode("set")
  if m==0 then px.rect(63,0,65,64,0,0,0,true) else px.rect(63,0,2,64,0,0,0,true) end end
 px.rect(0,0,128,15,0,0,0,true) px.rect(0,52,128,12,0,0,0,true)
 for m=0,1 do local cx,x0=31.5+m*65,1+m*65
  px.rect(x0,14,61,1,hr,hg,hb) px.rect(x0,52,61,1,hr,hg,hb) px.rect(x0-1,15,1,37,hr,hg,hb) px.rect(x0+61,15,1,37,hr,hg,hb)
  local ox,oy for i=0,48 do local q=i/48 local sx,sy=dir(q) local x,y=cx+sx*31,PY+sy*31 local red=q>.71
   if ox then px.aline(ox,oy,x,y,red and rr or ir,red and rg or ig,red and rb or ib,.95) if red then px.aline(ox,oy+1,x,y+1,rr,rg,rb,.8) end end ox,oy=x,y end
  for _,k in ipairs{{-20,"20"},{-10,"10"},{-7},{-5,"5"},{-3},{-2},{-1},{0,"0"},{1},{2},{3,"3"}} do local sx,sy=dir(vuq(k[1])) local red=k[1]>=0
   local e=k[2] and 35 or 33.4 px.aline(cx+sx*31,PY+sy*31,cx+sx*e,PY+sy*e,red and rr or ir,red and rg or ig,red and rb or ib,1)
   if k[2] then px.text(F(cx+sx*39.6-#k[2]*2+.9),F(PY+sy*39.6-2),k[2],red and rr or ir,red and rg or ig,red and rb or ib,"pico") end end
  px.text(F(cx)-3,40,"VU",ir,ig,ib,"pico") px.text(x0+3,43,m==0 and "L" or "R",ir,ig,ib,"pico") end
 px.save(slot) end
faces(3,238,178,94, 58,30,10, 196,18,8, 74,46,20)
faces(4,26,132,214, 2,14,34, 150,10,30, 30,44,52)

-- the colours of a face: big letters, what plays, the thin line, the needle, the glass of its scale
local face={
 {"Янтарь",   {255,236,196},{236,200,150},{96,44,12},{255,88,40},1,amber=true},
 {"Неон",     {255,236,196},{236,200,150},{10,84,36},{255,88,40},1},
 {"Дека",     {255,214,150},{236,200,150},{96,44,12},{255,88,40},1,amber=true,slot=3,ink={24,9,4},shade={120,76,34}},
 {"Синий",    {70,255,140},{60,214,120},{8,70,40},{120,220,255},2,slot=4,ink={226,240,255},shade={4,40,90}},
 {"Тюнер",    {214,236,255},{160,196,226},{20,50,80},{255,120,40},2},
 {"NickoScope-XY-Hi-Fi",{150,255,200},{70,220,140},{10,70,44},{150,255,200},2}}

local n0,pos,vpos,tuned,target,vol,last,rest,hold,look,fr=-1,0,4,0,0,40,nil,99,0,0,0
local names,w,h,cx={},{},{},{}
local peak={} for i=1,32 do peak[i]=0 end
local title,tw,tx,lit="",0,0,0
local at,sp,npos={0,0},{0,0},14
local function fit(s,most,q) local k=px.bigwidth(s,{h=q}) while k>most and q>7 do q=q-1 k=px.bigwidth(s,{h=q}) end return q,k end
local function name(i) if not names[i] then local s=i==0 and "ВЫКЛ" or upper(snd.station(i) or "?") names[i]=s h[i],w[i]=fit(s,108,14) end return names[i] end
-- a station played by its address, not one of the favourites: its own name stands where "off" is
local function shown(i,r) if i==0 and r.on and r.now==0 and target==tuned then local s=upper(r.name) local q,k=fit(s,108,14) return s,q,k end return name(i),h[i],w[i] end
local function where(i) if not cx[i] then name(i) if i==0 then cx[0]=0 else cx[i]=where(i-1)+max(70,(w[i-1]+w[i])/2+26) end end return cx[i] end
local function ticks(p,D,big,c) local a=F((p-66)/D) for k=a,a+F(134/D)+1 do local q=64+k*D-p local f=1-min(1,abs(q-64)/76)
  local m=k%big==0 px.aline(q,m and 24 or 27,q,31,c[1],c[2]*.92,c[3]*.8,(m and .9 or .45)*(.2+.8*f)*lit) end end
local function word(x,s,q,near,k,c) if near>.4 then px.mode("add") px.glow(64,12,k*.5+10,c[1]*.5,c[2]*.28,c[3]*.12+10,.35*near*lit) px.mode("set") end
 px.big(x,12-q/2,s,{h=q,w=max(1.3,q/8),r=c[1],g=c[2],b=c[3],a=(.16+.84*near*near)*lit,align="c"}) end
local function arrows(c) local b=.35+.65*(.5+.5*S(fr*.28))^2 local r,g,l=F(c[1]*b),F(c[2]*b*.8),F(c[3]*b*.6) px.tri(0,12,4,8,4,16,r,g,l) px.tri(127,12,123,8,123,16,r,g,l) end

local function columns(on,r,amber)      -- amber, or tubes of green light: lit rows, a dark thread between
 for i=1,32 do local v=0
  if on then v=snd.band(i)^.8 elseif r.on and not r.paused then v=.12+.25*(px.noise(i*.9,fr*.35)+1)*.5 end
  peak[i]=max(v,peak[i]-.035) local t,x=F(v*14+.5),(i-1)*4
  for k=0,t-1 do local g=(k+1)/14 if amber then px.rect(x,50-k,3,1,F(110+145*g),F(34+190*g*g),F(8+120*g*g*g)) else local e=k%2==0 and 1 or .42 px.rect(x,50-k,3,1,F((10+120*g*g)*e),F((150+105*g)*e),F((56+70*g)*e)) end end
  if t==0 then px.rect(x,50,3,1,amber and 44 or 4,amber and 20 or 44,amber and 8 or 20) end
  if peak[i]>.05 then px.rect(x,50-F(peak[i]*14+.5),3,1,amber and 255 or 190,amber and 226 or 255,amber and 170 or 205) end end end

local function meters(f,v)              -- needles with weight, a lamp for the peaks
 for m=0,1 do local cx,x0=31.5+m*65,1+m*65 local sx,sy=dir(at[m+1]) local k=(PY-51)/-sy local bx=cx+sx*k local i,z=f.ink,f.shade
  px.aline(bx+1.5,51,cx+sx*35+1.5,PY+sy*35+1,z[1],z[2],z[3],.55)
  px.aline(bx,51,cx+sx*36.5,PY+sy*36.5,i[1],i[2],i[3],1) px.aline(bx+.4,51,cx+sx*28,PY+sy*28,i[1],i[2],i[3],.7)
  local hot=v[m+1]>.88 local a=hot and 1 or .25 px.rect(x0+56,18,2,2,F(255*a),F(26*a),F(14*a),true)
  if hot then px.mode("add") px.glow(x0+57,19,6,255,30,10,.5) px.mode("set") end end end

local function tuner(f,r,c,moving)      -- the whole band at once, and a lamp that slides along it
 local a,b=14,121 local n=max(1,n0)
 px.rect(0,0,128,26,2,8,16,true) px.mode("add") px.glow(64,13,70,10,42,78,.55*lit) px.mode("set")
 px.text(2,5,"FM",F(90*lit),F(170*lit),F(226*lit),"pico") px.text(2,14,"MHZ",F(40*lit),F(80*lit),F(110*lit),"pico")
 for i=0,40 do local x=a+(b-a)*i/40 local m=i%5==0 px.aline(x,m and 8 or 10,x,13,150,206,240,(m and .8 or .4)*lit) end
 px.line(a,14,b,14,F(70*lit),F(120*lit),F(156*lit))
 for i=0,n0 do local x=a+(b-a)*i/n local z=i==target and 1 or .5 if i>0 then px.rect(F(x),15,1,2,F(230*z*lit),F(240*z*lit),F(255*z*lit)) local s=tostring(i) px.text(F(x-#s*2+1),17,s,F(120*z*lit),F(190*z*lit),F(236*z*lit),"pico") end end
 npos=npos+(a+(b-a)*target/n-npos)*.22 local q=moving and .6+.4*S(fr*.5) or 1
 px.mode("add") px.glow(npos,12,9,255,100,24,.75*q*lit) px.mode("set") px.aline(npos,2,npos,24,255,130,50,q) px.aline(npos+1,3,npos+1,23,140,50,12,q*.7)
 px.line(0,26,127,26,60,110,146)
 local s=r.on and r.now==0 and target==tuned and upper(r.name) or name(target) local k,ln=fit(s,122,12)
 px.big(64,29,s,{h=k,w=1.5,r=c[1],g=c[2],b=c[3],a=lit,align="c"})
 -- signal, stereo
 for i=0,9 do local on=r.on and r.buffer*10>i px.rect(2+i*4,46,3,3,on and (i>7 and 255 or 90) or 14,on and (i>7 and 120 or 200) or 26,on and (i>7 and 40 or 255) or 36,true) end
 local l=r.on and not r.wait and 1 or .18 px.text(52,44,"STEREO",F(255*l),F(50*l),F(30*l),"pico")
 if r.on and r.kbps>0 then local z=r.kbps.." KBPS" px.text(126-px.width(z,"pico"),44,z,90,150,190,"pico") end end

-- the tube: a ruled glass, two beams whose light lingers
local lingers=false
local function ruled() px.mode("add")
 local function c(m) if m then return 9,54,38 end return 5,32,23 end
 for i=0,6 do px.line(2+i*13,1,2+i*13,43,c(i==3)) px.line(2,1+i*7,80,1+i*7,c(i==3)) px.line(85+i*7,1,85+i*7,43,c(i==3)) px.line(85,1+i*7,127,1+i*7,c(i==3)) end
 for i=0,30 do px.pixel(2+F(i*2.6),21,14,84,60) px.pixel(2+F(i*2.6),23,14,84,60) end px.mode("set")
 px.text(26,45,"NICKOSCOPE-XY-HI-FI",34,120,84,"pico") end
local function tube(r,on,stop,moving)
 if lingers then px.restore(6) px.fade(.55,0,0,0,0,0,128,44) end lingers=true
 px.mode("add")
 if on then snd.scope(10,60,36,{mode="wave",x=41,y=22.9,w=78,h=42,n=512}) snd.scope(44,190,112,{mode="wave",x=41,y=22,w=78,h=42,n=512})
  snd.scope(44,190,112,{mode="xy",x=106,y=22,w=42,h=42,n=1400})
 else local z=moving and 3 or 0 local oy=22 for x=6,80,4 do local y=22+z*px.noise(x*.4,fr*.7) px.aline(x-4,oy,x,y,60,210,135,.9) oy=y end px.glow(106,22,3.5,90,255,165,.9) end
 px.mode("set") px.rect(0,44,128,20,0,0,0,true) px.save(6)
 ruled()
 if stop==1 then local s=name(target) local q,k=fit(s,108,14) px.rect(F(62-k/2),12,F(k)+5,20,0,12,8,true) px.big(64,22-q/2,s,{h=q,w=1.5,r=190,g=255,b=220,align="c"}) arrows{120,255,200}
 elseif stop==2 then px.rect(8,12,112,21,0,12,8,true) local e=13+F(1.02*vol) px.aline(13,22,115,22,14,90,62,1) for i=0,10 do px.aline(13+i*10.2,19,13+i*10.2,25,14,90,62,1) end
  px.aline(13,22,e,22,120,255,190,1) px.aline(e,15,e,30,220,255,236,1) px.mode("add") px.glow(e,22,7,60,220,140,.5) px.mode("set") end end

function draw()
 fr=fr+1 local r=snd.radio() local turns,stop=px.knob(3)
 local d=0 if last then d=(turns-last+32768)%65536-32768 end last=turns
 if r.stations~=n0 then n0=r.stations names,w,h,cx={},{},{},{} pos=0 end
 -- the hand
 if stop==1 and d~=0 then target=max(0,min(n0,target+d)) rest=0
 elseif stop==2 and d~=0 then vol=max(0,min(100,vol+d*4)) snd.volume(vol) hold=30
 elseif stop==3 and d~=0 then look=(look+d)%6 snd.look(look) hold=30 end
 rest=rest+1 if rest==14 and target~=tuned then if snd.tune(target) then tuned=target hold=80 end end
 if hold>0 then hold=hold-1 elseif rest>14 then tuned=r.on and r.now or 0 vol,look=r.volume,r.look%6 if stop~=1 or rest>120 then target=tuned end end
 pos=pos+(where(target)-pos)*.24 vpos=vpos+(vol/10-vpos)*.3
 lit=lit+((stop>0 and 1 or r.on and .92 or .6)-lit)*.15
 local f=face[look+1] local big,small,thin,needle=f[2],f[3],f[4],f[5]
 local on=r.on and not r.wait and not r.paused local moving=rest<14 or r.on and r.wait
 -- the needles: 0.3 s to where the sound is, a touch of overshoot
 local l,q=-40,-40 if on then l,q=snd.vu() end local v={vuq(l),vuq(q)}
 for i=1,2 do sp[i]=sp[i]*.55+(v[i]-at[i])*.22 at[i]=max(-.02,min(1.07,at[i]+sp[i])) end
 px.clear(0,0,0)
 if look==5 then tube(r,on,stop,moving)
 elseif look==4 and stop~=2 then tuner(f,r,big,moving)
 elseif f.slot and (stop==0 or stop==3) then
  px.restore(f.slot) if lit<.98 then px.fade((1-lit)*.8,0,0,0,0,14,128,39) end meters(f,v)
  local s=r.on and r.now==0 and target==tuned and upper(r.name) or name(target) local k=fit(s,122,11)
  px.big(64,1,s,{h=k,w=1.4,r=big[1],g=big[2],b=big[3],a=lit,align="c"})
 else
  px.restore(f[6]) if lit<.98 then px.fade((1-lit)*.8,0,0,0,0,0,128,35) end
  if stop==2 then ticks(vpos*46,9.2,5,big) for i=max(0,F(vpos-1)),min(10,F(vpos+2)) do word(64+(i-vpos)*46,tostring(i*10),14,max(0,1-abs(i-vpos)),20,big) end
  else ticks(pos,11.5,8,big) local _,_,k0=shown(0,r) for i=0,n0 do local x=64+where(i)-pos if i>0 then x=x+max(0,k0-w[0])/2 end if x>-70 and x<198 then local q,e,k=shown(i,r) word(x,q,e,max(0,1-abs(x-64)/60),k,big) end end end
  local z=moving and .55+.45*S(fr*.5) or 1
  px.mode("add") px.glow(64,30,13,needle[1],needle[2]*.7,needle[3]*.4,.5*z*lit) px.mode("set")
  px.aline(64,19,64,32,needle[1],needle[2],needle[3],z) px.aline(65,21,65,32,needle[1]*.5,needle[2]*.35,needle[3]*.25,z*.6)
  columns(on,r,f.amber) end
 if stop==1 or stop==2 then if look<4 or stop==2 then arrows(big) end end
 -- what plays
 local s=stop==2 and "Громкость "..vol or stop==3 and (look==5 and f[1] or "Вид: "..f[1]) or stop==1 and rest<14 and "Станция" or n0==0 and "Добавьте станции на странице «Звук»" or not r.on and (stop==1 and "Поверните ручку" or "Радио: щелчок") or r.wait and "Настройка…" or r.title~="" and (look==5 and shown(tuned,r).."  "..r.title or r.title) or r.name
 if s~=title then title,tw,tx=s,px.width(s,"5x7"),0 end
 local a,b,c=small[1],small[2],small[3]
 if tw<=126 then px.text(F(64-tw/2),54,s,a,b,c,"5x7") else
  tx=tx+.5 local span=tw+24 local x=4-F(max(0,tx-30))%span px.text(x,54,s,a,b,c,"5x7") if x+span<128 then px.text(x+span,54,s,a,b,c,"5x7") end end
 if r.on then px.line(1,63,1+F(126*r.buffer),63,thin[1],thin[2],thin[3]) if stop==2 then px.line(1,63,1+F(1.26*vol),63,big[1],big[2],big[3]) end end
end
