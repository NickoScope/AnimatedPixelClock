-- px_stamp.h and px_field.h's moving noise at their edges, for fx_parity:
-- px.stamp unturned against px.blit pixel for pixel; quarter turns; scales
-- from nothing to 64, mirrored; pivots off the sprite; NaN and infinity;
-- px.mask from an empty slot, inverted, with a share; noise shifted, stretched
-- to nothing, folded; a drift of 256 units closing its loop.
local nan, inf = 0 / 0, 1 / 0
math.randomseed(5)
px.clear()
for y = 0, 12 do for x = 0, 16 do if (x * 7 + y * 3) % 5 > 0 then px.pixel(x, y, 40 + x * 12, 255 - y * 15, 90) end end end
local s = px.grab(0, 0, 17, 13)
local function same(what, a, b)
  local A, B = px.layer(), px.layer()
  px.clear(9, 30, 60) a() px.capture(A) px.clear(9, 30, 60) b() px.capture(B)
  for y = 0, 63 do for x = 0, 127 do if A:get(x, y) ~= B:get(x, y) then error(what .. " differ at " .. x .. "," .. y) end end end
end
same("stamp and blit", function() px.stamp(s, 30, 20, { ox = 0, oy = 0 }) end, function() px.blit(s, 30, 20) end)
same("mirrored stamp and blit", function() px.stamp(s, 60, 20, { ox = 1, oy = 0, flip = true, }) end, function() px.blit(s, 60, 20, true) end)
same("two half turns", function() px.stamp(s, 60, 30, { sx = -1, sy = -1 }) end, function() px.stamp(s, 60, 30, { rot = math.pi }) end)
local M, L = px.layer(), px.layer()
if px.mask(3, M) then error("an empty slot masks") end
local N = { "noise", .05, .4, 1, 3, x = 0, kind = "fbm" }
same("a noise and itself 256 on", function() px.field(L, { { "noise", .05, .4, 1, 3 } }) px.show(L, px.palette{ { 0, 0, 0, 0 }, { 255, 255, 255, 255 } }) end,
  function() px.field(L, { { "noise", .05, .4, 1, 3, x = 256, y = -512, kind = "fbm" } }) px.show(L, px.palette{ { 0, 0, 0, 0 }, { 255, 255, 255, 255 } }) end)
for i = 0, 127 do for y = 0, 63 do M:set(i, y, i * 2) end end
local pal = px.palette{ { 0, 0, 0, 20 }, { 160, 20, 200, 120 }, { 255, 255, 240, 255 } }
local kinds = { "fbm", "ridge", "turb" }
local f = 0
function draw()
  f = f + 1
  N.x, N.y, N.sx, N.sy, N.kind = f * 1.7, -f * 900, f % 7 == 0 and 0 or 1, f % 5 == 0 and 1e9 or .3, kinds[f % 3 + 1]
  if f % 11 == 0 then N.x = nan N.y = -inf end
  px.field(L, { N, { "sin", .1, 0, 0, .2 } }, 100) px.show(L, pal) px.save(1)
  px.clear(60, 10, 0)
  px.mask(1, M, f % 4 == 0 and .5 or nil, f % 2 == 0)
  if f % 3 == 0 then px.mode("add") end
  px.stamp(s, 20 + f / 9, 20, { rot = f / 6, scale = f % 30 / 10 })
  px.stamp(s, 64, 32, { rot = -f / 5, sx = 3, sy = .2, a = .6, tint = .5, r = 255, mul = 4 })
  px.stamp(s, 100.5, 40.25, { scale = -.15, ox = 0, oy = 3 })
  px.stamp(s, nan, inf, { rot = nan, scale = inf })
  px.stamp(s, 64, 32, { scale = f % 40 == 0 and 64 or .0001 })
  px.mode("set")
end
