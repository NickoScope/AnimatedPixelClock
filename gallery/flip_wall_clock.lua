-- @upload-only
-- FLIP WALL CLOCK - a calendar wall clock in a metal frame, with an analogue dial
-- @name.en Flip wall clock
-- @name.ru Настенные перекидные часы
-- @about.en A wall clock in a metal frame. On the left an analogue dial with a red second hand; on
-- @about.en the right the day of the month in big flip digits, with the year, the month, the day of the
-- @about.en week and AM or PM on small flaps round it.
-- @about.ru Настенные часы в металлической раме. Слева стрелочный циферблат с красной секундной стрелкой,
-- @about.ru справа число месяца крупными перекидными цифрами, а вокруг на маленьких табличках год, месяц,
-- @about.ru день недели и AM или PM.
-- @control.en knob press: Nothing: this effect does not use the button.
-- @control.ru knob press: Ничего: этот эффект кнопку не использует.
-- @function.en Time, day of the week, date
-- @function.en 10 frames a second
-- @function.ru Время, день недели, дата
-- @function.ru 10 кадров в секунду
PERIOD=60.0
FPS=10
local floor,sin,cos,pi=math.floor,math.sin,math.cos,math.pi
local TAU=2*pi
local WHITE={250,249,242}
local PAPER={225,224,214}
local FACE={3,7,12}
local TOP={27,33,39}
local MID={17,22,29}
local LOW={8,12,18}
local EDGE={62,67,70}
local SHADOW={0,1,3}
local RED={226,61,47}
local function colour(a,b,c)
 if type(a)=="table" then return a[1],a[2],a[3] end
 return a,b,c
end
local function P(x,y,a,b,c)
 local r,g,q=colour(a,b,c)
 px.pixel(floor(x),floor(y),floor(r),floor(g),floor(q))
end
local function L(x,y,xx,yy,a,b,c)
 local r,g,q=colour(a,b,c)
 px.line(floor(x),floor(y),floor(xx),floor(yy),floor(r),floor(g),floor(q))
end
local function R(x,y,w,h,a,b,c,f)
 local r,g,q
 if type(a)=="table" then r,g,q,f=a[1],a[2],a[3],b else r,g,q=a,b,c end
 px.rect(floor(x),floor(y),floor(w),floor(h),floor(r),floor(g),floor(q),f)
end
local function C(x,y,d,a,b,c,f)
 local r,g,q
 if type(a)=="table" then r,g,q,f=a[1],a[2],a[3],b else r,g,q=a,b,c end
 px.circle(floor(x),floor(y),floor(d),floor(r),floor(g),floor(q),f)
end
local function T(x,y,s,a,b,c)
 local r,g,q=colour(a,b,c)
 px.text(floor(x),floor(y),s,floor(r),floor(g),floor(q))
end
local function box(x,y,w,h,fill,edge)
 R(x+1,y,w-2,h,fill,true)
 R(x,y+1,w,h-2,fill,true)
 if edge then
  L(x+1,y,x+w-2,y,edge)
  L(x+1,y+h-1,x+w-2,y+h-1,edge)
  L(x,y+1,x,y+h-2,edge)
  L(x+w-1,y+1,x+w-1,y+h-2,edge)
 end
end
local function shell(x,y,w,h)
 L(x+2,y+h,x+w-1,y+h,SHADOW)
 P(x+w,y+h-1,SHADOW)
 box(x,y,w,h,MID,EDGE)
 local half=floor(h/2)
 for iy=1,h-2 do
  local ink=LOW
  if iy<half then
   if iy<floor(half/2)+1 then ink=TOP else ink=MID end
  end
  L(x+1,y+iy,x+w-2,y+iy,ink)
 end
 L(x+1,y+1,x+w-2,y+1,{2,4,8})
 L(x+1,y+1,x+1,y+h-2,{2,4,8})
 L(x+2,y+h-2,x+w-2,y+h-2,{78,82,82})
 L(x+w-2,y+2,x+w-2,y+h-2,{78,82,82})
 L(x+2,y+half-1,x+w-3,y+half-1,{1,3,6})
 L(x+2,y+half,x+w-3,y+half,{54,60,65})
end
local function cell(x,y,w,h,s)
 shell(x,y,w,h)
 local tx=x+floor((w-px.width(s))/2)
 local ty=y+floor((h-5)/2)-2
 T(tx+1,ty+1,s,SHADOW)
 T(tx,ty,s,WHITE)
end
local SEG={{3,0,13,4},{16,3,4,8},{16,14,4,8},{3,22,13,4},{0,14,4,8},{0,3,4,8},{3,11,13,4}}
local MASK={63,6,91,79,102,109,125,7,127,111}
local function digit_layer(n,x,y,ink)
 local mask=MASK[n+1]
 for i=1,7 do
  if (mask & (1 << (i-1)))~=0 then
   local s=SEG[i]
   R(x+s[1],y+s[2],s[3],s[4],ink,true)
  end
 end
end
local function digit(n,x,y)
 digit_layer(n,x+1,y+1,SHADOW)
 digit_layer(n,x-1,y-1,{110,114,112})
 digit_layer(n,x,y,WHITE)
end
local MONTH={"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"}
local WEEK={"SUN","MON","TUE","WED","THU","FRI","SAT"}
local function leap(y)
 return y%4==0 and (y%100~=0 or y%400==0)
end
local function calendar(year,yday)
 local lengths={31,28,31,30,31,30,31,31,30,31,30,31}
 if leap(year) then lengths[2]=29 end
 local day,month=yday+1,1
 while month<12 and day>lengths[month] do
  day=day-lengths[month]
  month=month+1
 end
 return month,day
end
local function before(y)
 local z=y-1
 return 365*z+floor(z/4)-floor(z/100)+floor(z/400)
end
local ANCHOR=before(2026)+267
local function weekday(y,d)
 return WEEK[((before(y)+d-ANCHOR+5)%7)+1]
end
local function bezel()
 px.clear(0,0,0)
 box(1,1,126,62,{150,156,163},nil)
 L(2,1,125,1,{247,250,253})
 L(2,2,125,2,{212,218,224})
 L(3,3,124,3,{176,183,190})
 L(1,2,1,61,{232,238,244})
 L(2,3,2,60,{198,205,212})
 L(2,62,125,62,{66,70,75})
 L(3,61,124,61,{92,98,104})
 L(126,2,126,61,{66,70,75})
 L(125,3,125,60,{92,98,104})
 P(1,1,{255,255,255}); P(126,1,{224,230,236}); P(1,62,{120,126,132}); P(126,62,{40,44,48})
 box(4,4,120,56,FACE,{79,80,77})
 L(6,5,121,5,SHADOW)
 L(5,6,5,57,SHADOW)
 L(7,6,120,6,{8,13,19})
 L(6,7,6,56,{8,13,19})
 L(8,8,42,19,{10,16,23})
 L(87,7,121,18,{9,15,22})
 L(52,48,70,54,{7,12,18})
end
local function date_cells(n)
 local month,day=calendar(n.year,n.yday)
 cell(7,7,56,10,tostring(n.year))
 cell(66,7,55,10,MONTH[month])
 shell(56,20,65,27)
 digit(floor(day/10),65,20)
 digit(day%10,92,20)
 cell(56,50,37,9,weekday(n.year,n.yday))
end
local function meridiem(h)
 cell(96,50,25,9,h>=12 and "PM" or "AM")
end
local DX,DY,DR=31,37,19
local FR=DR-4
local function tick(ang,inn,out,col) L(DX+cos(ang)*inn,DY+sin(ang)*inn,DX+cos(ang)*out,DY+sin(ang)*out,col) end
local function dial_face()
 C(DX,DY,FR,{232,229,216},true)
 C(DX,DY,FR-2,{242,240,228},true)
 C(DX,DY,FR-5,{250,248,238},true)
 C(DX,DY,FR,{206,204,192},false)
 for i=0,11 do
  local a=i*TAU/12-pi/2
  if i%3==0 then tick(a,FR-4,FR-1,{34,38,42}) else tick(a,FR-2,FR-1,{92,96,100}) end
 end
 L(DX-5,DY-8,DX-2,DY-10,{255,255,248})
 L(DX-8,DY-4,DX-9,DY-1,{252,252,244})
end
local function dial_static()
 C(DX+2,DY+3,DR,SHADOW,true)
 C(DX+2,DY+3,DR-1,{4,6,10},true)
 C(DX,DY,DR,{28,31,34},true)
 C(DX,DY,DR-1,{96,101,106},true)
 C(DX,DY,DR-2,{158,164,168},true)
 C(DX,DY,DR-3,{214,219,223},true)
 for i=0,47 do
  local a=i*TAU/48
  local d=cos(a)+sin(a)
  if d<-0.5 then
   P(DX+cos(a)*(DR-2),DY+sin(a)*(DR-2),{244,247,250})
   P(DX+cos(a)*(DR-3),DY+sin(a)*(DR-3),{236,240,244})
  elseif d>0.6 then
   P(DX+cos(a)*(DR-2),DY+sin(a)*(DR-2),{54,58,62})
  end
 end
 dial_face()
end
local function hands(n)
 dial_face()
 local sec=n.sec
 local mn=n.min+sec/60
 local hr=(n.hour%12)+mn/60
 local ha=hr*TAU/12-pi/2
 local ma=mn*TAU/60-pi/2
 local sa=sec*TAU/60-pi/2
 L(DX+1,DY+1,DX+1+cos(ha)*(FR-8),DY+1+sin(ha)*(FR-8),{150,148,138})
 L(DX+1,DY+1,DX+1+cos(ma)*(FR-3),DY+1+sin(ma)*(FR-3),{150,148,138})
 local ox,oy=cos(ha+pi/2),sin(ha+pi/2)
 L(DX,DY,DX+cos(ha)*(FR-8),DY+sin(ha)*(FR-8),{40,44,50})
 L(DX+ox,DY+oy,DX+ox+cos(ha)*(FR-8),DY+oy+sin(ha)*(FR-8),{40,44,50})
 L(DX,DY,DX+cos(ma)*(FR-3),DY+sin(ma)*(FR-3),{54,58,64})
 L(DX,DY,DX+cos(sa)*(FR-2),DY+sin(sa)*(FR-2),RED)
 L(DX,DY,DX-cos(sa)*4,DY-sin(sa)*4,RED)
 C(DX,DY,2,{36,40,46},true)
 C(DX,DY,1,{170,176,182},true)
 P(DX-1,DY-1,{240,244,248})
 P(DX,DY,RED)
end
local first=true
local last_day=-1
local last_pm=-1
function draw()
 local n=px.now()
 if first then
  bezel()
  dial_static()
  first=false
 end
 local key=n.year*400+n.yday
 if key~=last_day then
  date_cells(n)
  last_day=key
 end
 local pm=n.hour>=12 and 1 or 0
 if pm~=last_pm then
  meridiem(n.hour)
  last_pm=pm
 end
 hands(n)
end
