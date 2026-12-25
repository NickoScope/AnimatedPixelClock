-- @upload-only
-- WATERFRONT DUSK - a city waterfront at dusk, neon signs and glints on the water
-- @name.en Waterfront dusk
-- @name.ru Набережная в сумерках
-- @about.en A city on the water at dusk: a violet and orange sky, a crescent moon, lit windows, the neon
-- @about.en signs LUX and BAR, and their reflections. Only the glints on the water and a few stars move.
-- @about.ru Город у воды в сумерках: фиолетово-оранжевое небо, серп луны, светящиеся окна, неоновые
-- @about.ru вывески LUX и BAR и их отражения. Движутся только блики на воде и несколько звёзд.
-- @control.en knob press: Nothing: this effect does not use the button.
-- @control.ru knob press: Ничего: этот эффект кнопку не использует.
-- @function.en Time bottom right
-- @function.en 15 frames a second
-- @function.ru Время внизу справа
-- @function.ru 15 кадров в секунду
FPS=15
PERIOD=60.0
local floor,min,max=math.floor,math.min,math.max
local W,H=px.size()
local function col(a,b,c)if type(a)=="table" then return a[1],a[2],a[3] end return a,b,c end
local function Pixel(x,y,a,b,c)local r,g,q=col(a,b,c);px.pixel(floor(x),floor(y),floor(r),floor(g),floor(q))end
local function Line(x,y,u,v,a,b,c)local r,g,q=col(a,b,c);px.line(floor(x),floor(y),floor(u),floor(v),floor(r),floor(g),floor(q))end
local function Rect(x,y,w,h,a,b,c,f)local r,g,q=col(a,b,c);px.rect(floor(x),floor(y),floor(w),floor(h),floor(r),floor(g),floor(q),f)end
local function Circle(x,y,z,a,b,c,f)local r,g,q=col(a,b,c);px.circle(floor(x),floor(y),floor(z),floor(r),floor(g),floor(q),f)end
local function Text(x,y,s,a,b,c)local r,g,q=col(a,b,c);px.text(floor(x),floor(y),s,floor(r),floor(g),floor(q))end
local seed=0x3923A17
local function rnd()seed=seed~(seed<<13);seed=seed~(seed>>17);seed=seed~(seed<<5);return(seed&0x7fffffff)/2147483648.0 end
local function mix(a,b,t)return floor(a+(b-a)*t+.5)end
local SKY={{28,31,105},{52,39,136},{91,46,151},{146,54,151},{205,68,130},{247,94,103},{255,142,74},{255,196,91},{255,226,143}}
local function sky()
 for y=0,42 do local p=y/42*8;local i=min(8,floor(p)+1);local a,b=SKY[i],SKY[i+1];local t=p-floor(p);Rect(0,y,W,1,mix(a[1],b[1],t),mix(a[2],b[2],t),mix(a[3],b[3],t),true)end
 Line(0,38,127,38,255,194,92);Line(0,39,127,39,255,174,76)
end
local function heavens()
 Circle(104,12,8,112,78,164,true);Circle(104,12,6,202,142,180,true);Circle(104,12,4,255,230,177,true);Circle(106,10,4,55,43,130,true)
 local s={{12,7},{21,14},{35,5},{46,17},{58,9},{70,4},{80,15},{91,7},{116,18},{123,9}}
 for i=1,#s do Pixel(s[i][1],s[i][2],236,218,255)end
 local c={{3,18,29,153,92,169},{30,24,34,205,104,157},{70,20,25,177,88,163},{91,28,31,238,125,137}}
 for i=1,#c do local a=c[i];Line(a[1],a[2],a[1]+a[3],a[2],a[4],a[5],a[6]);Line(a[1]+5,a[2]-1,a[1]+a[3]-7,a[2]-1,a[4],a[5],a[6]);Line(a[1]+10,a[2]-2,a[1]+a[3]-13,a[2]-2,min(255,a[4]+30),min(255,a[5]+24),min(255,a[6]+18))end
end
local B={{0,31,9,12},{8,27,10,16},{17,34,7,9},{23,25,12,18},{34,30,8,13},{41,21,10,22},{50,29,8,14},{57,24,13,19},{69,32,7,11},{75,26,11,17},{85,19,13,24},{97,29,8,14},{104,23,9,20},{112,31,7,12},{118,26,10,17}}
local function city()
 local walls={{38,29,58},{46,31,70},{54,34,79},{34,27,54}}
 for i=1,#B do local b=B[i];local c=walls[1+(i*3)%4];Rect(b[1],b[2],b[3],b[4],c,nil,nil,true);Line(b[1],b[2],b[1]+b[3]-1,b[2],c[1]+20,c[2]+15,c[3]+20)
  if i%3==0 then Rect(b[1]+2,b[2]-2,max(1,b[3]-4),2,c,nil,nil,true)elseif i%4==0 then Line(b[1]+floor(b[3]/2),b[2]-4,b[1]+floor(b[3]/2),b[2]-1,110,74,112);Pixel(b[1]+floor(b[3]/2),b[2]-5,255,157,105)end
  for y=b[2]+3,40,4 do for x=b[1]+2,b[1]+b[3]-2,3 do if rnd()>.34 then if rnd()>.24 then Pixel(x,y,255,201+floor(rnd()*38),91+floor(rnd()*37))else Pixel(x,y,155,218,255)end end end end
 end
 Rect(0,42,128,2,20,20,42,true);Line(0,42,127,42,255,151,80)
 Rect(43,27,15,7,18,15,39,true);Rect(44,28,13,5,99,20,116,false);Text(45,26,"LUX",255,91,246)
 Rect(88,25,16,7,14,18,38,true);Rect(89,26,14,5,13,114,125,false);Text(90,24,"BAR",58,255,227)
end
local function water()
 for y=44,63 do local t=(y-44)/20;local r,g,b=mix(34,8,t),mix(45,30,t),mix(91,75,t);Rect(0,y,128,1,r,g,b,true);if y%3==0 then Line(0,y,127,y,r+8,g+7,b+13)end end
 for i=1,#B do local b=B[i];local x=b[1]+floor(b[3]/2);local dmax=3+floor((43-b[2])*.65);for d=1,dmax do local y=43+d;local h=floor(d*.34);if i%4==0 then Line(x-h,y,x+h+1,y,178,79,119)else Line(x-h,y,x+h+1,y,52,74,124)end end end
 local s={{49,45,54,255,81,229},{47,47,57,226,66,211},{48,50,55,166,54,181},{94,45,99,55,255,221},{92,48,102,34,212,205},{94,52,100,27,143,171},{18,45,26,255,192,77},{15,48,30,242,134,72},{19,52,27,171,76,105},{108,46,119,255,151,75},{111,50,116,202,86,104}}
 for i=1,#s do local a=s[i];Line(a[1],a[2],a[3],a[2],a[4],a[5],a[6])end
 Line(0,44,127,44,255,179,82)
end
local D={[0]={7,5,5,5,7},[1]={2,6,2,2,7},[2]={7,1,7,4,7},[3]={7,1,7,1,7},[4]={5,5,7,1,1},[5]={7,4,7,1,7},[6]={7,4,7,5,7},[7]={7,1,2,2,2},[8]={7,5,7,5,7},[9]={7,5,7,1,7}}
local function digit(n,x,y,c)local rows=D[n];for yy=1,5 do local bits=rows[yy];for xx=0,2 do local mask=2^(2-xx);if bits%(mask*2)>=mask then Pixel(x+xx,y+yy-1,c)end end end end
local last=-1
local function clock(n)
 if n.min==last then return end last=n.min;Rect(94,55,34,9,5,13,31,true);Line(94,55,127,55,99,73,119);local g={255,211,105}
 digit(floor(n.hour/10)%10,97,57,g);digit(n.hour%10,102,57,g);Pixel(107,58,255,126,103);Pixel(107,61,255,126,103);digit(floor(n.min/10)%10,110,57,g);digit(n.min%10,115,57,g)
end
local G={}
for i=1,24 do local y=46+floor(rnd()*16);local span=78+floor(rnd()*12);G[i]={y=y,span=span,speed=1+floor(rnd()*3),phase=floor(rnd()*span)}end
local T={{12,7},{46,17},{80,15},{116,18}}
local function restore()
 for i=1,#G do local g=G[i];if g.old then Pixel(g.old,g.y,g.a);Pixel(g.old+1,g.y,g.b)end end
 for i=1,#T do local s=T[i];if s.bg then Pixel(s[1],s[2],s.bg)end end
end
local function motion(tick)
 -- Capture every destination before drawing any, so overlaps never enter saved backgrounds.
 for i=1,#G do local g=G[i];local x=(g.phase+tick*g.speed)%g.span;g.old=x;g.a={px.get(x,g.y)};g.b={px.get(x+1,g.y)}end
 for i=1,#T do local s=T[i];s.bg={px.get(s[1],s[2])}end
 for i=1,#G do local g=G[i];if i%3==0 then Pixel(g.old,g.y,255,112,214);Pixel(g.old+1,g.y,255,188,232)elseif i%3==1 then Pixel(g.old,g.y,255,184,76);Pixel(g.old+1,g.y,255,226,132)else Pixel(g.old,g.y,72,224,255);Pixel(g.old+1,g.y,151,243,255)end end
 for i=1,#T do local s=T[i];local v=((tick+i*3)%9<3)and 255 or 206;Pixel(s[1],s[2],v,floor(v*.91),255)end
end
local init=false
function draw()
 if not init then px.clear(0,0,0);sky();heavens();city();water();init=true end
 restore();clock(px.now());motion(floor(px.t()*FPS))
end
