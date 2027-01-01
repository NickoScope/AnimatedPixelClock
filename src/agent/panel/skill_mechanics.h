#pragma once
// A built-in skill of the agent: mechanisms, little men at work, clocks with hands. Read on demand (panel skill),
// so it costs nothing until a task of this kind comes. Under 6000 bytes: an answer of a tool holds 6144.
// Its code is the screen MEN AT THE CLOCK of 2027-01-01, tried on the panel: 24 ms a frame.
namespace nc {
const char kSkillMechanics[] = R"SK(---
name: mechanics
description: Механизмы, шестерни, человечки за работой, кинетические и стрелочные часы, всё, что живёт по настоящему времени. Прочти до draw_scene.
---
# Механизмы и кинетические часы

Такое пиши программой: draw_scene, потом keep_screen. Студия (studio, picture) тут не годится: её кадры сняты заранее и времени не знают.

Правила:
- Кинетические часы показывают время СТРЕЛКАМИ на циферблате, цифр нет. Циферблат крупный, радиус 20-26, одно главное на экране.
- Не ставь одинаковые фигурки в ряд. У каждого своё дело и своя поза: рукоятка, рычаг, цепь гири, молот, лестница. 3-4 фигурки лучше шести: каждую должно быть видно, дело понятно без подписи.
- Всё связано: шестерни сцеплены (расстояние центров = r1+r2+2, соседи крутятся в разные стороны, скорость обратна числу зубьев), от рукоятки идёт тяга к шестерне, от шестерни цепь к гире.
- Время: n=px.now(). Секундная стрелка плавная: запомни секунду, внутри неё прибавляй 1/20 за кадр. Работа людей по своему счётчику T=T+1/20.
- Фон нарисуй один раз при загрузке, px.save(1); в draw() сначала px.restore(1).
- Линии px.aline, точки px.dot: они между пикселями, движение без рывков. px.circle берёт только целые x, y, r.
- Цвета: медь {240,160,80} и тёмная {138,74,24} для дальней руки и ноги, латунь {230,194,90}, сталь {143,166,191}, стрелки почти белые, секундная красная. Фон тёмно-синий градиент, пол и балка коричневые.

Готовые части (бери как есть):

```lua
local sin,cos,max,min,pi,floor,sqrt,acos,atan=math.sin,math.cos,math.max,math.min,math.pi,math.floor,math.sqrt,math.acos,math.atan
local TAU=2*pi
local function ln(x1,y1,x2,y2,c,a) px.aline(x1,y1,x2,y2,c[1],c[2],c[3],a or 1) end
-- рука или нога из двух костей от (ax,ay) к цели (bx,by); bend 1 или -1: куда гнётся сустав
local function limb(ax,ay,bx,by,l1,l2,bend,c)
  local dx,dy=bx-ax,by-ay local d,m=sqrt(dx*dx+dy*dy),l1+l2-0.01
  if d>m then dx,dy,d=dx*m/d,dy*m/d,m end if d<0.01 then d=0.01 end
  local a=atan(dy,dx) local k=acos(max(-1,min(1,(l1*l1+d*d-l2*l2)/(2*l1*d))))*bend
  local jx,jy=ax+cos(a+k)*l1,ay+sin(a+k)*l1
  ln(ax,ay,jx,jy,c) ln(jx,jy,ax+dx,ay+dy,c)
end
-- человечек: таз (x,y), наклон lean -0.3..0.3, руки и ноги тянутся к своим точкам, face 1 смотрит вправо
local CO,DK={240,160,80},{138,74,24}
local function man(x,y,lean,h1x,h1y,h2x,h2y,f1x,f1y,f2x,f2y,face)
  local sx,sy=x+lean*6,y-7.2 local hx,hy=sx+lean*2.2+face*0.5,sy-2.9
  limb(x,y,f2x,f2y,3.6,3.6,-face,DK) limb(sx,sy+0.6,h2x,h2y,3,3,face,DK)
  ln(x,y,sx,sy,CO) ln(x+0.5,y,sx+0.5,sy,CO,0.6)
  limb(x,y,f1x,f1y,3.6,3.6,-face,CO) limb(sx,sy+0.6,h1x,h1y,3,3,face,CO)
  px.circle(floor(hx+0.5),floor(hy+0.5),2,CO[1],CO[2],CO[3],true)
end
-- шестерня: n зубьев, угол a
local function gear(x,y,r,n,a,c)
  for i=0,n-1 do local t=a+i/n*TAU px.aline(x+cos(t)*(r-0.6),y+sin(t)*(r-0.6),x+cos(t)*(r+1.6),y+sin(t)*(r+1.6),c[1],c[2],c[3],1) end
  local s=max(12,floor(r*3))
  for i=0,s-1 do local t1,t2=i/s*TAU,(i+1)/s*TAU px.aline(x+cos(t1)*(r-0.8),y+sin(t1)*(r-0.8),x+cos(t2)*(r-0.8),y+sin(t2)*(r-0.8),c[1],c[2],c[3],1) end
  for i=0,3 do local t=a+i/4*TAU px.aline(x,y,x+cos(t)*(r-1),y+sin(t)*(r-1),c[1],c[2],c[3],0.75) end
end
-- стрелка циферблата с центром CX,CY: угол a, длина, хвост
local function hand(CX,CY,a,len,back,c) ln(CX-cos(a)*back,CY-sin(a)*back,CX+cos(a)*len,CY+sin(a)*len,c) end
```

В draw(): час = ((n.hour%12)+n.min/60)/12*TAU-pi/2; минута = (n.min+sec/60)/60*TAU-pi/2; секунда = sec/60*TAU-pi/2. Колесо за циферблатом крутится раз в минуту (угол sec/60*TAU), сосед с n зубьями: -угол*N/n+pi/n.

Человек у рукоятки: p=T*pi; рука в точке колеса (cx+cos(p)*4.2, cy+sin(p)*4.2), наклон -0.3+cos(p)*0.1, ноги на полу y=61, таз y=52.5. У рычага: верх рычага качается sin(p)*0.42, таз ходит на sin(p)*1.6. У цепи: руки по очереди вверх и вниз на sin(p)*2.6. Кузнец: удар max(0,sin(p-1.2)), в момент удара px.glow и искры px.dot.

Проверь перед отправкой: все ли заняты делом, сцеплены ли шестерни, читается ли время со стрелок за секунду, нет ли цифр.
)SK";
}  // namespace nc
