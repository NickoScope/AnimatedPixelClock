-- @upload-only
-- SHOWREEL - a 15-second demoscene reel: plasma, a tunnel, 3D wireframe and moving type
-- @name.en Showreel
-- @name.ru Демо-ролик
-- @about.en A 15-second demoscene reel in a loop: rainbow plasma, a fiery tunnel, a spinning 3D
-- @about.en wireframe over a star field and a closing title, cut together through black.
-- @about.ru Пятнадцатисекундный ролик в духе демосцены по кругу: радужная плазма, огненный тоннель,
-- @about.ru вращающийся трёхмерный каркас на фоне звёзд и финальный титр, со склейкой через чёрное.
-- @control.en knob press: Nothing: this effect does not use the button.
-- @control.ru knob press: Ничего: этот эффект кнопку не использует.
-- @function.en Time bottom right
-- @function.en 15-second loop
-- @function.ru Время внизу справа
-- @function.ru Цикл 15 секунд
--
-- Everything procedural, sin-LUT + precomputed distance/angle fields keep the
-- per-pixel passes inside the frame budget. Hand-written on SDK 2.7.x.
FPS=20
PERIOD=15.0
local floor,sin,cos,pi,sqrt,atan,abs,max,min=math.floor,math.sin,math.cos,math.pi,math.sqrt,math.atan,math.abs,math.max,math.min
local W,H=px.size()
local TAU=2*pi
local CX,CY=W*0.5,H*0.5
local NP=W*H

-- ---- sin lookup (phase 0..1023 -> -1024..1024) ----
local NS=1024
local SN={}
for i=0,NS-1 do SN[i]=floor(sin(i/NS*TAU)*1024) end
local function isn(p) return SN[p&(NS-1)] end
local function ico(p) return SN[(p+256)&(NS-1)] end

-- ---- rainbow palette ----
local PAL={}
local function hsv(h,s,v)
 h=h%1; local i=floor(h*6); local f=h*6-i
 local p=v*(1-s); local q=v*(1-s*f); local t=v*(1-s*(1-f)); local r,g,b
 if i==0 then r,g,b=v,t,p elseif i==1 then r,g,b=q,v,p elseif i==2 then r,g,b=p,v,t
 elseif i==3 then r,g,b=p,q,v elseif i==4 then r,g,b=t,p,v else r,g,b=v,p,q end
 return floor(r*255),floor(g*255),floor(b*255)
end
for i=0,255 do local r,g,b=hsv(i/255,0.82,1.0); PAL[i]={r,g,b} end
-- fire palette for the tunnel
local FIRE={}
for i=0,255 do
 local t=i/255
 local r=min(255,floor(t*3*255)); local g=min(255,floor((t-0.33)*3*255)); local b=min(255,floor((t-0.66)*3*255))
 FIRE[i]={max(0,r),max(0,g),max(0,b)}
end

-- ---- precomputed fields at HALF resolution (2x2 blocks) ----
-- Full-res per-pixel passes overrun the shared-core frame budget on hardware
-- (the sim doesn't measure it); 64x32 blocks are 1/4 the work and read as
-- crisp chunky demoscene pixels on a 2:1 panel.
local BW,BH=W//2,H//2
local DIST={}   -- radial distance (int)
local TANG={}   -- tunnel angle 0..511
local TDEP={}   -- tunnel depth
for by=0,BH-1 do
 for bx=0,BW-1 do
  local x,y=bx*2+1,by*2+1
  local dx,dy=x-CX,y-CY
  local d=sqrt(dx*dx+dy*dy)
  local i=by*BW+bx
  DIST[i]=floor(d)
  TDEP[i]=floor(1400/(d+1.2))
  TANG[i]=floor((atan(dy,dx)/TAU+0.5)*512)&511
 end
end

local function clampf(c,m) return floor(max(0,min(255,c*m))) end

-- ================= SCENES =================
-- plasma: four summed sines mapped through the rainbow palette, block-filled
local function plasma(tt,fade)
 local ph=floor(tt*260)
 local full=fade>=0.999
 local i=0
 for by=0,BH-1 do
  local sy=isn(by*34-ph)
  local py=by*2
  for bx=0,BW-1 do
   local v=isn(bx*22+ph)+sy+isn((bx+by)*14+ph)+isn(DIST[i]*15-ph)
   local c=PAL[(floor(v*0.028)+ph)&255]
   if full then px.rect(bx*2,py,2,2,c[1],c[2],c[3],true)
   else px.rect(bx*2,py,2,2,floor(c[1]*fade),floor(c[2]*fade),floor(c[3]*fade),true) end
   i=i+1
  end
 end
end

-- tunnel: scroll the precomputed (angle,depth) field through a fire palette,
-- with a rotating checker twist and dark vanishing point, block-filled
local function tunnel(tt,fade)
 local off=floor(tt*150)
 local rot=floor(tt*90)
 local i=0
 for by=0,BH-1 do
  local py=by*2
  for bx=0,BW-1 do
   local u=(TANG[i]+rot)&511
   local v=(TDEP[i]+off)&511
   local chk=((u>>6)~(v>>6))&1
   local c=FIRE[(v*3+off)&255]
   local m=(chk==1 and 1.0 or 0.5)*fade
   local dd=DIST[i]; if dd<8 then m=m*(dd*0.125) end
   px.rect(bx*2,py,2,2,floor(c[1]*m),floor(c[2]*m),floor(c[3]*m),true)
   i=i+1
  end
 end
end

-- 3D wireframe: a cube + inner cube (star) rotating on two axes, glowing verts
local CUBE={{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}}
local EDG={{1,2},{2,3},{3,4},{4,1},{5,6},{6,7},{7,8},{8,5},{1,5},{2,6},{3,7},{4,8}}
local function wire(tt,fade)
 -- background: faint moving starfield dots
 local ph=floor(tt*200)
 for k=0,44 do
  local x=(isn(k*97+ph)//24+CX)//1; local y=(ico(k*61-ph)//48+CY)//1
  px.pixel(floor(x),floor(y),clampf(70,fade),clampf(80,fade),clampf(110,fade))
 end
 local ax,ay=floor(tt*180),floor(tt*130)
 local sa,ca=isn(ax)/1024,ico(ax)/1024
 local sb,cb=isn(ay)/1024,ico(ay)/1024
 local scl=18+isn(floor(tt*260))/120
 local P={}
 for n=1,8 do
  local v=CUBE[n]; local x,y,z=v[1],v[2],v[3]
  local x1=x*ca-z*sa; local z1=x*sa+z*ca            -- yaw
  local y1=y*cb-z1*sb; local z2=y*sb+z1*cb          -- pitch
  local zz=z2+3.2
  local f=scl/zz
  P[n]={CX+x1*f, CY+y1*f, zz}
 end
 for e=1,#EDG do
  local a=P[EDG[e][1]]; local b=P[EDG[e][2]]
  local hue=(e*20+floor(tt*255))&255; local c=PAL[hue]
  px.line(floor(a[1]),floor(a[2]),floor(b[1]),floor(b[2]),clampf(c[1],fade),clampf(c[2],fade),clampf(c[3],fade))
 end
 for n=1,8 do local p=P[n]
  if rawget(px,"glow") then px.glow(floor(p[1]),floor(p[2]),3,clampf(255,fade),clampf(240,fade),clampf(180,fade),0.8) end
 end
end

-- outro: converging light rays + logo lockup
local function outro(tt,fade)
 local n=24
 local col=1-tt   -- rays retract inward as it ends
 for k=0,n-1 do
  local a=k*NS//n + floor(tt*120)
  local r0=6+col*70
  local x0=CX+isn(a)/1024*r0; local y0=CY+ico(a)/1024*r0
  local x1=CX+isn(a)/1024*6; local y1=CY+ico(a)/1024*6
  local c=PAL[(k*10+floor(tt*255))&255]
  px.line(floor(x0),floor(y0),floor(x1),floor(y1),clampf(c[1],fade),clampf(c[2],fade),clampf(c[3],fade))
 end
end

-- ---- kinetic text helpers ----
local function txt(x,y,s,r,g,b,f) px.text(floor(x),floor(y),s,floor(r),floor(g),floor(b),f) end
local function ease(t) return t<0 and 0 or (t>1 and 1 or t*t*(3-2*t)) end

-- ================= SCHEDULE =================
-- each scene: {t0, t1, render, overlay}. Dip-to-black in the 0.35s overlaps.
local function scene_overlay(id,lt,fade)
 -- lt = local 0..1 within scene
 if id==1 then
  local e=ease(min(1,lt*3)); local y=-8+e*29
  txt(CX-33,y,"SHOWREEL",clampf(255,fade),clampf(255,fade),clampf(255,fade),"5x7")
  if lt>0.5 then local a=ease((lt-0.5)*2)*fade; txt(CX-30,y+10,"a motion reel",clampf(210,a),clampf(225,a),clampf(255,a),"pico") end
 elseif id==2 then
  local words={"px.plasma","sin LUT","256 colours"}
  local wi=1+floor(lt*3)%3; local a=ease(min(1,(lt*3)%1*2))*fade
  txt(4,3,words[wi],clampf(255,a),clampf(255,a),clampf(255,a),"pico")
  txt(4,H-9,"TUNNEL",clampf(255,fade),clampf(200,fade),clampf(120,fade),"5x7")
 elseif id==3 then
  txt(4,3,"real-time 3D",clampf(200,fade),clampf(230,fade),clampf(255,fade),"pico")
  local e=ease(min(1,lt*2)); local x=W-e*70
  txt(x,H-9,"NIKOSCOPE",clampf(255,fade),clampf(230,fade),clampf(90,fade),"5x7")
 elseif id==4 then
  local a=ease(min(1,lt*2))*fade
  txt(CX-27,CY-7,"NIKOSCOPE",clampf(255,a),clampf(235,a),clampf(120,a),"5x7")
  txt(CX-30,CY+2,"showreel 2026",clampf(200,a),clampf(210,a),clampf(230,a),"pico")
 end
end

local SC={
 {0.00,0.30,plasma,1},
 {0.30,0.58,tunnel,2},
 {0.58,0.84,wire,3},
 {0.84,1.00,outro,4},
}
local FADE=0.022   -- dip length in t units (snappy cuts)

function draw()
 local t=px.t()
 -- find active scene + fade (dip-to-black at edges)
 for s=1,#SC do
  local sc=SC[s]; local t0,t1=sc[1],sc[2]
  if t>=t0 and t<t1 then
   local span=t1-t0; local lt=(t-t0)/span
   local fade=1.0
   local fin=FADE/span; local fout=FADE/span
   if lt<fin then fade=lt/fin elseif lt>1-fout then fade=(1-lt)/fout end
   fade=ease(fade)
   px.clear(0,0,0)
   sc[3](t, fade)
   scene_overlay(sc[4], lt, fade)
   break
  end
 end
 -- persistent tiny clock, bottom-right, out of the way
 local n=px.now(); local s=string.format("%02d:%02d",n.hour,n.min)
 px.text(W-23,H-6,s,150,160,180,"pico")
end
