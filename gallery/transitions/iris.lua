-- @name iris
-- @ru Диафрагма фотоаппарата
-- @en Camera iris
PERIOD = 2.3
MOOD = "shutter"
-- seven steel blades close with a turn, the shutter snaps, they open on the next picture
local F = [[
  a = (ang - turn) * 7
  k = floor(a + .5)
  g = (k / 7 + turn) * 2 * pi                                           // the nearest blade looks this way
  h = ang * 2 * pi - g
  far = r * cos(h)
  along = r * sin(h)
  d = far - R
  e = turn / .183
  pic = pick(t >= .5, x, y) * (.35 + .65 * (1 - e)) * clamp(.45 - d / 7, 0, 1) + snap
  lit = .5 - .5 * cos(g - .985)                         // each at its own angle to the lamp
  s1 = .18 + .38 * lit + (noise(x * 2, y) - .5) * .09 - d * .0014
  s1 = s1 + (d < 1.4) * .37
  seam = far - r * cos(.8976 - abs(h))
  s1 = seam < 1.6 ? s1 * .28 : seam < 3.4 && along > 0 ? s1 + .13 : s1
  q = max(abs(d - 26), abs(along))                                         // its rivet
  s1 = q < 1.2 ? .82 : q < 2.4 ? .14 : s1
  out = d < 0 ? pic : rgb(s1 * .94, s1 * .98, s1 * 1.08)
]]
local function smooth(x) x = math.max(0, math.min(1, x)) return x * x * (3 - 2 * x) end
function draw()
  local t = px.t()
  local e = t < .46 and smooth(t / .38) or 1 - smooth((t - .54) / .42)
  tr.field(F, {R = 76 * (1 - e) - 1.5, turn = e * .183, snap = t > .44 and t < .60 and 1 - (t - .44) / .16 or 0})
end
