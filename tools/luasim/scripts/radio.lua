-- Радио: the glass scale of an old receiver. Stations run under the needle, the sound glows below it.
-- Click: choose a station. Click again: the volume. Once more: out. Far left on the scale is "off".
PERIOD=60 FPS=20 DITHER=true
local S,F,abs,max,min=math.sin,math.floor,math.abs,math.max,math.min
local up={} do local a,b="абвгдеёжзийклмнопрстуфхцчшщъыьэюя","АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"
 local B={} for c in b:gmatch("[\xD0\xD1][\x80-\xBF]") do B[#B+1]=c end local i=0 for c in a:gmatch("[\xD0\xD1][\x80-\xBF]") do i=i+1 up[c]=B[i] end end
local function upper(s) return (s:upper():gsub("[\xD0\xD1][\x80-\xBF]",up)) end
-- the glass, lit from below by two lamps; and the wood under it
local lamp=px.palette{{0,10,5,3},{120,54,24,6},{200,120,58,14},{255,190,104,34}}
for y=0,33 do for x=0,127 do local d=min(1,((x-30)/46)^2+((y-36)/30)^2) local e=min(1,((x-98)/46)^2+((y-36)/30)^2)
 local v=.10+.42*(1-d)+.42*(1-e) px.pixel(x,y,F(12+92*v),F(6+44*v),F(4+10*v)) end end
px.line(0,33,127,33,150,92,36) px.line(0,34,127,34,40,20,8) px.save(1)
local bars=px.palette{{0,70,22,6},{110,230,96,18},{190,255,186,70},{255,255,244,210}}
local n0,pos,vpos,tuned,target,vol,last,rest,hold=-1,0,4,0,0,40,nil,99,0
local names,w,h={},{},{}
local peak={} for i=1,32 do peak[i]=0 end
local title,tw,tx,wait,lit="",0,0,0,0
local fr=0
local function name(i)
 if not names[i] then local s=i==0 and "ВЫКЛ" or upper(snd.station(i) or "?") local q=14 local k=px.bigwidth(s,{h=q})
  while k>108 and q>8 do q=q-1 k=px.bigwidth(s,{h=q}) end names[i],w[i],h[i]=s,k,q end
 return names[i] end
-- where each name stands on the scale: as far apart as their lengths ask
local cx={} local function at(i) if not cx[i] then name(i) if i==0 then cx[0]=0 else cx[i]=at(i-1)+max(70,(w[i-1]+w[i])/2+26) end end return cx[i] end
local function ticks(p,D,big) local a=F((p-66)/D) for k=a,a+F(134/D)+1 do local q=64+k*D-p local f=1-min(1,abs(q-64)/76)
  local m=k%big==0 px.aline(q,m and 24 or 27,q,31,255,214,150,(m and .9 or .45)*(.2+.8*f)*lit) end end
local function word(x,s,h,near,w) if near>.4 then px.mode("add") px.glow(64,12,w*.5+10,140,66,16,.4*near*lit) px.mode("set") end
 px.big(x,12-h/2,s,{h=h,w=max(1.3,h/8),r=255,g=236,b=196,a=(.16+.84*near*near)*lit,align="c"}) end
function draw()
 fr=fr+1 local r=snd.radio() local turns,stop=px.knob(2)
 local d=0 if last then d=(turns-last+32768)%65536-32768 end last=turns
 if r.stations~=n0 then n0=r.stations names,w,h,cx={},{},{},{} pos=0 end
 -- the hand
 if stop==1 and d~=0 then target=max(0,min(n0,target+d)) rest=0 elseif stop==2 and d~=0 then vol=max(0,min(100,vol+d*4)) snd.volume(vol) hold=30 end
 rest=rest+1 if rest==14 and target~=tuned then if snd.tune(target) then tuned=target hold=80 end end
 if hold>0 then hold=hold-1 elseif rest>14 then tuned=r.on and r.now or 0 vol=r.volume if stop~=1 or rest>120 then target=tuned end end
 pos=pos+(at(target)-pos)*.24 vpos=vpos+(vol/10-vpos)*.3
 lit=lit+((stop>0 and 1 or r.on and .9 or .6)-lit)*.15
 local own=r.on and r.now==0 and r.name or nil
 -- the glass
 px.clear(0,0,0) px.restore(1) if lit<.98 then px.fade((1-lit)*.8,0,0,0,0,0,128,35) end
 if stop==2 then ticks(vpos*46,9.2,5) for i=max(0,F(vpos-1)),min(10,F(vpos+2)) do word(64+(i-vpos)*46,tostring(i*10),14,max(0,1-abs(i-vpos)),20) end
 else ticks(pos,11.5,8) for i=0,n0 do local x=64+at(i)-pos if x>-70 and x<198 then word(x,name(i),h[i],max(0,1-abs(x-64)/60),w[i]) end end end
 local tune=rest<14 or r.wait local q=tune and .55+.45*S(fr*.5) or 1
 px.mode("add") px.glow(64,30,13,255,60,16,.5*q*lit) px.mode("set")
 px.aline(64,19,64,32,255,88,40,q) px.aline(65,21,65,32,150,30,10,q*.6)
 if stop>0 then local b=.35+.65*(.5+.5*S(fr*.28))^2 local r,g,l=F(255*b),F(180*b),F(80*b) px.tri(0,12,4,8,4,16,r,g,l) px.tri(127,12,123,8,123,16,r,g,l) end
 -- the sound
 local on=r.on and not r.paused
 for i=1,32 do local v=0
  if on and not r.wait then v=snd.band(i)^.8 elseif r.on then v=.12+.25*(px.noise(i*.9,fr*.35)+1)*.5 end
  peak[i]=max(v,peak[i]-.035) local t=F(v*14+.5) local x=(i-1)*4
  for k=0,t-1 do local g=(k+1)/14 px.rect(x,50-k,3,1,F(110+145*g),F(34+190*g*g),F(8+120*g*g*g)) end
  if peak[i]>.05 then px.rect(x,50-F(peak[i]*14+.5),3,1,255,226,170) end
  if t==0 then px.rect(x,50,3,1,44,20,8) end end
 -- what plays
 local s=stop==2 and "Громкость "..vol or stop==1 and rest<14 and "Станция" or n0==0 and "Добавьте станции на странице «Звук»" or not r.on and (stop==1 and "Поверните ручку" or "Радио: щелчок") or r.wait and "Настройка…" or r.title~="" and r.title or r.name
 if s~=title then title,tw,tx=s,px.width(s,"5x7"),0 end
 if tw<=126 then px.text(F(64-tw/2),54,s,236,200,150,"5x7") else
  tx=tx+.5 local span=tw+24 local x=4-F(max(0,tx-30))%span px.text(x,54,s,236,200,150,"5x7") if x+span<128 then px.text(x+span,54,s,236,200,150,"5x7") end end
 if r.on then local b=F(126*r.buffer) px.line(1,63,1+b,63,96,44,12) if stop==2 then px.line(1,63,1+F(1.26*vol),63,255,170,60) end end
end
