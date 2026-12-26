-- px_path.h at its edges, for fx_parity: every letter of px.big; strokes of no
-- width, huge, tapering, closed, wrapped past the seam, with from > to; sharp
-- turns and doubling back; coordinates and scales far off, NaN and infinity;
-- single points, relative commands, S and T after the wrong command; morphs of
-- open, closed and unequal paths. And sums that must hold, checked at load.
local nan, inf = 0 / 0, 1 / 0
local pal = px.palette{ { 0, 255, 40, 20 }, { 255, 20, 90, 255 } }
local function light()                       -- the canvas's red, in whole pixels
  local s = 0
  for y = 0, 63 do for x = 0, 127 do s = s + px.get(x, y) end end
  return s / 255
end
local function near(what, got, want, tol)
  if not (got > want - tol and got < want + tol) then error(what .. ": " .. got .. ", not " .. want) end
end
local disc = px.path{ "O", 0, 0, 20 }
px.clear() px.fill(disc, { x = 64, y = 32 }) near("a disc's area", light(), math.pi * 400, 8)
px.clear() px.stroke(disc, { x = 64, y = 32, w = 4 }) near("a ring's area", light(), 2 * math.pi * 20 * 4, 8)
px.clear() px.stroke(disc, { x = 64, y = 32, w = 1, from = .75, to = 1.25 }) near("half a ring", light(), math.pi * 20, 4)
near("a circle's length", disc:len(), 2 * math.pi * 20, .3)
local x, y, a = disc:at(.25) near("at x", x, 20, .1) near("at y", y, 0, .1) near("at angle", a, math.pi / 2, .1)
local sq = px.path("M10 10h20v20h-20z")
px.clear() px.fill(sq) near("a square", light(), 400, .01)
px.clear() px.fill(px.path("M10 10h20v20h-20zM15 15h10v10h-10z"), { even = true }) near("even-odd", light(), 300, .01)
px.clear() px.stroke(px.path("M10 10.5H30M20 0V20"), { w = 1 }) near("a cross counts once", light(), 20 + 20 - 1, .2)
local b0, b1, b2, b3 = sq:box() near("box", b0 + b1 + b2 + b3, 80, .01)
px.clear() px.stroke(sq, { w = 2 }) near("a square's outline, round corners", light(), 160 + math.pi - 4, .5)
local odd = {
  px.path("M0 0ZM5 5L5 5"), px.path("m5,5 10,0 0,10-10,0z m20 0t10 10 10-10s5-5 10 10 q 1e1 -.5 2E-1.5"),
  px.path("M0 0L30 0L0 .5L30 1L0 1.5"), px.path{ "M", nan, inf, "L", -inf, 1e30, "L", 60, 30, "Z" },
  px.path("M-9e9 0L9e9 40"), px.path("M8 40C20 8 34 8 40 34S60 58 72 30S104 12 120 36"), px.path{ "O", 40, 20, 0, "O", 60, 20, -9 },
  px.path("M0 0C500 60 -400 60 100 0"),
}
local letters = "0123456789:.,!?-+=/'()%°€ABCDEFGHIJKLMNOPQRSTUVWXYZабвгдеёжзийклмнопрстуфхцчшщъыьэюя—\xff\xd0"
local star = px.path("M0 -12L3 -4 11 -4 5 1 7 9 0 4 -7 9 -5 1 -11 -4 -3 -4Z")
local Q
local f = 0
function draw()
  f = f + 1
  px.clear(0, 0, 30)
  px.mode(f % 2 == 0 and "add" or "set")
  local p = odd[f % #odd + 1]
  px.stroke(p, { w = f % 9, w1 = 9 - f % 9, pal = f % 3 == 0 and pal or nil, r = 200, from = f / 40 - 1, to = f / 30, rot = f / 7, x = f % 50, a = .8 })
  px.fill(p, { x = 60, y = 20, scale = f % 5 - 2, sx = 1.5, pal = pal, ang = f / 5, even = f % 4 == 0, cx = 5, cy = 5 })
  px.stroke(disc, { x = 100, y = 40, w = 1.5, from = f / 20, to = f / 20 + .6, pal = pal })
  px.stroke(star, { x = 20, y = 50, w = f % 7 == 0 and 300 or 1, scale = f % 11 == 0 and 256 or 1, rot = nan })
  px.stroke(star, { x = inf, y = nan, w = inf })
  Q = px.morph(f % 2 == 0 and star or odd[2], f % 3 == 0 and disc or odd[6], f / 30, Q)
  px.fill(Q, { x = 90, y = 14, scale = .7, r = 40, g = 255 })
  px.big(f % 200 - 30, 1 + f % 40, letters:sub(f * 2 % 100 + 1, f * 2 % 100 + 24), { h = 6 + f % 40, w = f % 5 == 0 and .5 or nil, r = 255, g = 220,
    align = f % 3 == 0 and "c" or f % 3 == 1 and "r" or "l", outline = f % 4 == 0 and { 60, 0, 90 } or nil, pal = f % 5 == 1 and pal or nil })
  px.big(-1e9, inf, "8", { h = 1e9 })
  px.mode("set")
end
