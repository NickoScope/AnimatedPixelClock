-- @upload-only
-- TERRAIN LAND - a slow flight round a green river valley in 3D
-- @name.en Terrain land
-- @name.ru Долина в 3D
-- @about.en The camera slowly circles a green valley in 3D: rolling hills, a winding river with sand
-- @about.en banks, distant woods, the sun and haze on the horizon.
-- @about.ru Камера медленно облетает зелёную долину в 3D: пологие холмы, извилистая река с песчаными
-- @about.ru берегами, дальние леса, солнце и дымка на горизонте.
-- @control.en knob press: Nothing: this effect does not use the button.
-- @control.ru knob press: Ничего: этот эффект кнопку не использует.
-- @function.en Time bottom left
-- @function.en Needs firmware 2.7.0 or later
-- @function.ru Время внизу слева
-- @function.ru Нужна прошивка 2.7.0 или новее
PERIOD=60.0
FPS=18
local floor,sin,cos,atan,abs,max,min=math.floor,math.sin,math.cos,math.atan,math.abs,math.max,math.min
local sqrt=math.sqrt
local TAU=2*math.pi
local W,H=px.size()

-- ---- build the height field once ----
local NX,NY,CELL=96,72,4
local HB,HS=-1.0,0.05      -- byte -> metres: HB + byte*HS
local function hbyte(h) return floor(max(0,min(255,(h-HB)/HS))) end
local rowsH,rowsK,rowsL={},{},{}
local hh,kk,ll={},{}
for j=0,NY-1 do
 local hrow,krow,lrow={},{},{}
 local y=(j-NY/2)*CELL
 for i=0,NX-1 do
  local x=i*CELL
  local rp=40*sin(x*0.015)+14*cos(x*0.006)     -- river meander
  local d=abs(y-rp)
  local base=2.4 + 1.5*sin(x*0.028)*cos(y*0.035) + 0.9*sin(x*0.012+y*0.02)
  base=base + 0.006*abs(y)                       -- valley walls rise at the edges
  local h,k
  if d<11 then
   h=0.35; k=4                                    -- river water
  elseif d<16 then
   h=0.6+(d-11)*0.12; k=3                         -- sand bank
  else
   h=base; k=(i*5+j*3)%11==0 and 2 or ((i+j)%2==0 and 0 or 1)
  end
  -- a couple of hills
  if (x-300)^2+(y+40)^2<2600 then h=h+3.2*(1-((x-300)^2+(y+40)^2)/2600); k=0 end
  if (x-120)^2+(y-70)^2<2000 then h=h+2.6*(1-((x-120)^2+(y-70)^2)/2000); k=2 end
  hrow[i+1]=hbyte(h); krow[i+1]=k
  lrow[i+1]=((i*7+j*3)%9==0) and 150 or ((i*3+j)%13==0 and 108 or 128)
 end
 rowsH[j+1]=string.char(table.unpack(hrow,1,NX))
 rowsK[j+1]=string.char(table.unpack(krow,1,NX))
 rowsL[j+1]=string.char(table.unpack(lrow,1,NX))
end
local GRID={w=NX,h=NY,cell=CELL,x0=0,y0=-NY/2*CELL,hbase=HB,hscale=HS,
            height=table.concat(rowsH),kind=table.concat(rowsK),light=table.concat(rowsL)}
local function K(r,g,b,pat,per,amt) return string.char(r,g,b,pat,per,amt) end
-- 0 grass  1 grass2  2 meadow(checks)  3 sand  4 water
local KINDS=K(78,120,52,3,1,9)..K(96,140,58,0,1,0)..K(112,168,64,2,3,6)..K(224,206,166,3,1,5)..K(40,98,138,4,1,0)

-- sky, drawn once (dithered) and kept with px.save
local BAY={ {0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5} }
local function dith(x,y) return (BAY[(y%4)+1][(x%4)+1]/16)-0.5 end
local SKY={{40,70,120},{92,132,180},{150,186,214},{210,224,232}}
local function skycol(t)
 if t<0 then t=0 elseif t>1 then t=1 end
 t=t*(#SKY-1); local i=floor(t)+1
 if i>=#SKY then local c=SKY[#SKY]; return c[1],c[2],c[3] end
 local f=t-i+1; local a,b=SKY[i],SKY[i+1]
 return a[1]+(b[1]-a[1])*f,a[2]+(b[2]-a[2])*f,a[3]+(b[3]-a[3])*f
end

local HOR=26
local started=false
local function paint_sky()
 for y=0,HOR+6 do
  local r,g,b=skycol(y/(HOR+6))
  for x=0,W-1 do local d=dith(x,y)*10; px.pixel(x,y,floor(r+d),floor(g+d),floor(b+d)) end
 end
 px.circle(96,10,4,255,244,214,true)      -- sun disc, baked into the sky
end
function draw()
 if not started then paint_sky(); px.save(); started=true end
 px.restore()                              -- clean dithered sky + sun, cheap
 local t=px.t()*TAU
 px.glow(96,10,9,255,226,150,0.7+0.2*sin(px.t()*TAU))
 -- camera slowly orbits the valley, looking inward
 local cx,cy=196,0
 local R=150
 local camx=cx+cos(t)*R
 local camy=cy+sin(t)*R
 local camz=24+6*sin(t*2)
 local yaw=atan(cy-camy, cx-camx)
 px.terrain{grid=GRID, cam={x=camx,y=camy,z=camz,yaw=yaw,hor=HOR,f=104}, kinds=KINDS,
            haze={186,204,220}, fog0=50, fogr=420, far={54,82,50}, farh=5,
            sky={120,170,214}, deep={30,70,104}, sun={-0.5,-0.3,0.8},
            colw=1, step=1.03, zfar=800, grass=64}
 -- real-time clock, bottom-left over a soft plate
 local n=px.now()
 local s=string.format("%02d:%02d",n.hour,n.min)
 px.rect(1,55,27,9,8,12,20,true)
 px.text(4,55,s,240,246,220)
end
