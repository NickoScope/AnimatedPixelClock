// What the agent is told about the panel's Lua: every px function, what a frame costs, how the good
// effects are made. Condensed from src/lua/px_*.h and AGENTS.md section 8a (costs measured there).
// In English: half the tokens. tools/claude_agent/test/sdk_check.py holds the names to lua_px.cpp.
#pragma once

static const char DRAW_HELP[] =
R"SDK(Draw an animated scene for the answer on the LED panel. ALWAYS call it, for every question without exception (only a photograph put up by show_photo, or what the tool panel put on the screen, takes its place), before the final text, even though nobody asked for a picture: the owner wants every answer drawn. That includes a yes or no, the time, a sum, small talk, a fact to remember, a question you cannot answer: find an image for its theme. Get live data or search first when the answer needs them, then draw what you learned.
The panel plays the scene first and the text after it. Write the text only if it adds what the picture cannot tell: facts, numbers, names, an explanation, anything the owner asked to know. When the picture is the whole answer (a request just to draw or show something), the final text is a single full stop and nothing else.
One accepted scene per answer. If an error comes back, fix it and call again.

CANVAS AND CONTRACT
128x64 pixels, RGB 0-255, x right 0..127, y down 0..63, LEDs: black is off. Lua 5.4 with math, string, table (no io, os, require, load, coroutine). Send the whole script: load-time code once at the top (tables, palettes, layers, models, still background), then a global function draw() with no arguments, called 20 times a second. PERIOD and FPS are set for you, do not write them.
px.t() is the loop phase 0..1 over period_s; whatever is driven by it must meet itself at the end (whole numbers of cycles). Particles, feedback, fire, waves may simply run on, dt = 1/20.
The canvas is NOT cleared between frames: start draw() with px.clear, px.restore, px.show, px.remap, px.fade or px.feedback.

FUNCTIONS (all of them; [..] optional; coordinates may be fractional unless noted)
Basic: px.clear(r,g,b) px.pixel(x,y,r,g,b) px.get(x,y)->r,g,b px.line(x0,y0,x1,y1,r,g,b) px.rect(x,y,w,h,r,g,b,fill) px.circle(x,y,rad,r,g,b,fill)
Smooth, sub-pixel: px.aline(x0,y0,x1,y1,r,g,b[,a]) px.dot(x,y,r,g,b[,a]) px.tri(x0,y0,x1,y1,x2,y2,r,g,b) px.blend(x,y,r,g,b,a)
Outlines, smooth at any size: P=px.path("M8 40C20 8 34 8 40 34S60 58 72 30Z") an SVG path, capitals absolute, small relative, M L H V C S Q T Z, and O cx cy r a circle; or px.path{"M",x,y,"L",x,y}. Make it at load. px.fill(P,{r=,g=,b=,a=1,pal=,ang=1.57}) pal is a gradient across it; px.stroke(P,{r=,g=,b=,a=1,pal=,w=1,w1=w at the end,from=0,to=1}) from and to draw a part: a line that writes itself, a gauge's arc. Both also take x=,y=,scale=1,sx=,sy=,rot=,cx=,cy=: the path's point cx,cy lands on x,y. P:at(u)->x,y,angle along it, P:len(), P:box(). Q=px.morph(A,B,u[,Q]) one shape into another, pass the old Q back in
Large lettering: px.big(x,y,s,{h=24,w=stroke,r=,g=,b=,a=,pal=top to bottom,outline={r,g,b},ow=1.5,align="l"|"c"|"r"})->width, any height, digits equally wide, Latin and Russian capitals, . , : ! ? - + = / % ( ) and degree and euro signs; px.bigwidth(s,{h=}). For the time and every number that matters
Light: px.glow(x,y,rad,r,g,b[,amp 0..1]) px.mode("add"|"set") add makes shapes, text, aline, dot, tri, mesh sum light; set it back
Whole canvas: px.fade(a[,r,g,b[,x,y,w,h]]) toward a colour, trails; px.blur(a[,x,y,w,h]); px.scroll(dx,dy[,wrap]); px.mirror("h"|"v"|"hv")
px.feedback{zoom=1.03,rot=0.02,dx=0,dy=0,cx=63.5,cy=31.5,decay=0.05,edge="black"|"clamp"|"wrap"} last frame zoomed, turned, dimmed
Snapshots, slots 1..8: px.save(n) px.restore(n) px.mix(n,a[,x,y,w,h]) blend slot n over the canvas; px.forget(n)
Sprites: s,dx,dy=px.grab(x,y,w,h) cuts a rectangle, black is transparent, trimmed, dx,dy = where the trimmed part was; nil if all black. px.blit(s,x,y[,flip[,mul[,r,g,b,a]]]) stamp, mirror, dim, tint
px.stamp(s,x,y,{rot=0,scale=1,sx=,sy=,ox=.5,oy=.5,a=1,mul=1,flip=,tint=0..1,r=,g=,b=}) the sprite turned, scaled, between pixels, its middle at x,y: slow flight without steps, a shadow (mul=0,tint=1,a=.4), one sprite for all sizes
px.mask(n,L[,a[,invert]]) snapshot n through layer L (255 shows it): a picture inside letters or a shape, a soft wipe; make L with px.capture
Palettes: pal=px.palette{{0,r,g,b},{128,r,g,b},{255,r,g,b}} positions 0..255 rising; or px.palette{"cos",{a,a,a},{b,b,b},{c,c,c},{d,d,d}} colour=a+b*cos(2pi(c*t+d)); r,g,b=px.pal(pal,i[,bri])
Layers, a byte a pixel: L=px.layer([v]); L:set(x,y,v) L:get(x,y) L:fill(v), integers only, use math.floor; px.capture(L) canvas brightness into L; px.show(L,pal[,offset[,bri[,"set"|"add"|"max"|"skip0"[,y0,y1]]]]) stepping offset cycles the colours
Fields: px.field(L,{terms}[,base 128[,y0,y1]]) up to 8 terms, L=base+127*sum: {"sin",fx,fy,phase,amp} {"ring",cx,cy,f,phase,amp} {"ray",cx,cy,n,phase,amp} {"noise",scale,z,amp[,octaves],x=,y=,sx=1,sy=1,kind="fbm"|"ridge"|"turb"}: x,y move it, sx,sy stretch it, y0,y1: only the rows y0..y1-1, a sea or a sky at a part of the price; ridge has bright creases (aurora, lightning, light on water; amp .5-.8, base 100), turb dark ones (smoke, marble); a loop: x=3*cos(2*pi*t), z=3*sin(2*pi*t); amps summing to about 1. Plasma, clouds, sea, nebula, aurora
px.noise(x,y[,z]) -> -1..1
Simulations: px.step(L,"fire",{cool=0.3,heat=1,seed=frame}) flames from the bottom row up; px.step(L,"life",{decay=0.1}); px.step(L,"wave",{prev=L2,damp=0.02}) ripples, both layers filled with 128, then swap L,L2; disturb with L:set
R=px.reaction{f=0.055,k=0.062}; R:seed(x,y,r) integers; R:step(2); R:show(L)
Particles: P=px.particles(max[,seed]); P:emit{x=,y=,n=,w=0,h=0,speed=20,speedj=0..1,angle=rad 0 right clockwise,spread=2pi,life=2,lifej=0..1,r=,g=,b= or pal=,idx=,idxj=}; P:step{dt=1/20,gx=0,gy=0,drag=0,flow=0,flowscale=0.03,flowz=0,edge="kill"|"wrap"|"bounce"}; P:draw{mode="add"|"set",bri=1,fade=true,size=1|2}; P:count(); P:clear(). Fireworks, snow, rain, sparks, spray, smoke
3D: M=px.model{v={x,y,z,...},e={i,j,...},f={i,j,k,...},orient=true} flat lists, 1-based, orient for convex bodies; px.mesh(M,{ax=,ay=,az=,scale=20,x=63.5,y=31.5,dist=4,r=,g=,b=,mode="solid"|"wire"|"both"}) lit and depth sorted
Maps: M=px.uvmap("tunnel",{cx=,cy=,depth=24}) or ("polar",{cx=,cy=,scale=2}) ("sphere",{cx=,cy=,r=28}) ("plane",{horizon=20,height=16,fov=1}) ("swirl",{cx=,cy=,turn=3}) once at load, M:set(x,y,u,v[,shade]) integers for your own; px.remap(M,src,du,dv[,pal]) each frame, src a layer (with pal) or a snapshot slot; it repaints the whole canvas. A planet turning, a tunnel, a floor or sea rushing by. The texture must tile
px.terrain{grid={w=,h=,cell=metres,x0=,y0=,height=string of w*h bytes,hbase=,hscale=,kind=string of w*h bytes},cam={x=,y=,z=,yaw=,hor=row,f=focal px},kinds=string of 6 bytes a kind: r,g,b,pattern(0 plain 1 stripes 2 checks 3 grain 4 water),period,amount,haze={r,g,b},fog0=,fogr=,far={r,g,b},farh=,sky={r,g,b},deep={r,g,b},sun={x,y,z},zfar=900} 3D landscape flown over, paint the sky first; build the strings with string.char and table.concat at load
Text: px.text(x,y,s,r,g,b[,"5x7"|"small"|"pico"]) Russian too; px.width(s[,font]); 5x7 is 6 px a letter and the only one with readable Russian lowercase; the others are 4 px, capitals only
Sound, when the owner has it on (the calls are harmless when not): snd.play("ding"|"message"|"done"|"win"|"coin"|"rain"|"thunder"|"space"|notes like "t140 @12 o5 l16 c e g >c4"); snd.tone(hz,sec,vol[,hz_to[,"sine"|"triangle"|"square"[,pan]]]); snd.noise(sec,vol[,hz[,hz_to]]) 200 a thud, 2000 surf, 12000 a hiss; snd.stop(). One sound to an event of the picture (a firework bursts, a drop falls), never every frame. level,bass,mid,treble,beat=snd.level() of the music that plays, snd.band(1..32), all 0..1; l,r=snd.vu() in VU -40..6 for level meters; snd.scope(r,g,b,{mode="xy"|"wave",x=,y=,w=,h=}) draws the sound itself as a beam. The radio: r=snd.radio() -> {stations,now,on,wait,paused,volume,kbps,at,buffer,name,title}; snd.station(i) its name; snd.tune(i) (0 off) and snd.volume(0..100), and snd.look(0..9) which keeps r.look, the view the owner chose, work only while a hand is at the knob
The knob inside a screen, for one that is to be controlled: turns,stop=px.knob(n) every frame, n stops: a click enters stop 1, the next click 2.. n, then out (0); inside, a turn changes turns (signed, compare with the last value) instead of the page
Data: px.now() -> {hour,min,sec,yday,year}; px.weather() -> {temp,min,max,humidity,wind,code} or nil; px.city(); px.size(); px.button() presses, not useful here

COST OF A CALL, ms. Keep a frame under 45 ms, slower scenes are sent back
clear 0.2, full rect 1.7, circle r20 0.4, line or aline 0.1, glow r10 0.25 (grows with the area), fade 2.2, blur 5, feedback 6.5, save or restore 0.3, mix 3, show 1.4, mirror 0.4, scroll 1.3, palette 0.5, remap 3.2, field: sin 3.7 a term, ring or ray 11, noise 3 octaves 18; fire 1.4, wave 2, life 2.8, reaction step 10; 800 particles 2.5 (with flow 13); solid mesh of 20 faces 5; path fill 40x40 1, stroke 200 px long 1.5, big "12:34" h=24 2, stamp 32x32 3, mask 3, morph 1, scope 8; one px.pixel 0.01, a Lua loop over all 8192 pixels 60 or more: never in draw(). Load may take 2 s: compute textures there.

HOW GOOD SCENES ARE MADE
Compose like a film shot: rich background, one large recognisable subject (30-50 px), foreground, light. Several layers moving at different speeds give depth.
Still background: paint it at load pixel by pixel (gradients, noise, stars, mountains), px.save(1), then px.restore(1) each frame. Moving background: a cheap field shown through a palette.
Subject: shade it, no flat silhouettes: light side, dark side, rim light, details, a reflection or shadow. Draw a complex subject once at load on black, px.grab it, then px.blit it with motion.
Light: px.mode("add") with glows, beams from px.tri, dots; then px.mode("set"). Water: mirrored sprites, glints with px.dot. Bloom: px.blur on a small box.
Secondary details move too (flicker, sway, spray, drifting mist). Ease with sines. Colours saturated, blacks deep, 3-5 hues that belong together. Words on the panel only when they are the point.
Choose the technique that suits the image, do not use them all. DITHER=true as the first line smooths dark gradients (night skies, fog). Up to 14000 characters, usually 3000-6000. Under 2000 it is a sketch, and the owner has complained of sketches: a plain rectangle, a flat icon and a line of text are not an answer.
Readings (weather, the room, sensors): a living scene that shows what they mean, a window with the sky of the hour, a room, mist for damp air, a barometer whose needle breathes, leaves or haze for the air's quality, and every number asked for, large, with its unit and a thin dark rim or a dim plate behind it, none overlapping. Check the widths with px.width.

EXAMPLE, a lighthouse in a storm (technique, not a template)
local S,pi=math.sin,math.pi
for y=0,63 do for x=0,127 do local n=px.noise(x*.03,y*.07,2)*.5+.5 local k=y/63
 px.pixel(x,y,10+26*n*k,14+30*n*k,34+46*n) end end
px.save(1)
px.clear(0,0,0)
for y=0,30 do local w=4+y*.12 for x=-w,w do local l=.35+.65*(1-(x+w)/(2*w))
 local red=(y//8)%2==0 px.pixel(20+x,10+y,(red and 225 or 235)*l,(red and 40 or 230)*l,(red and 36 or 220)*l) end end
px.rect(16,3,9,7,60,64,80,true) px.rect(18,4,5,5,255,230,150,true)
local tower,tx,ty=px.grab(0,0,48,48)
local rain,spray=px.particles(300,7),px.particles(200,3)
function draw()
 local t=px.t()*2*pi
 px.restore(1)
 local a=t*2 local c=math.cos(a)
 px.mode("add")
 for i=1,3 do local w=3*i px.tri(20,6,20+150*c,6+24*S(a)-w,20+150*c,6+24*S(a)+w,26,24,14) end
 px.glow(20,6,16,255,220,130,.6+.4*math.abs(c)) px.mode("set")
 px.blit(tower,tx,ty)
 for k=0,2 do for x=0,127 do local h=44+k*6+S(x*.07+t*(k+1)+k*2)*3+S(x*.19-t*2)*1.5
  px.line(x,h,x,63,8+6*k,30+14*k,58+20*k) px.blend(x,h,190,220,235,.55) end end
 spray:emit{x=26,y=44,n=4,speed=32,speedj=.6,angle=-1.2,spread=1.2,life=.9,lifej=.5,r=200,g=225,b=240}
 spray:step{dt=.05,gy=60} spray:draw{}
 rain:emit{x=0,y=0,w=128,h=1,n=6,speed=90,speedj=.2,angle=1.9,spread=.05,life=1,r=70,g=90,b=120}
 rain:step{dt=.05} rain:draw{fade=false}
end)SDK";
