-- @name curtain
-- @ru Театральный занавес
-- @en Theater curtain
PERIOD = 2.9
MOOD = "paper"
local F = [[
  e = t < .48 ? smooth(0, .42, t) : 1 - smooth(.56, 1, t)
  L = e * 65 - (1 - e) * (5 * sin(y * .035 + 1.2) + 1.5 * sin(y * .2 + t * 14))
  d = min(x, 127 - x)
  f = .5 + .5 * sin(d / (L + .01) * 65 * .62 + .7 * sin(y * .05))       // folds: they draw together as it opens
  velvet = rgb(.82, .09, .19) * (.22 + .78 * f * f) + rgb(.12, 0, 0) * f * f * f
  velvet = L - d < 2.2 ? rgb(.98, .75, .27) * (.6 + .4 * f) : velvet
  rail = y < 7 && y > 5 ? rgb(.98, .75, .27) : rgb(.65, .07, .15)
  velvet = y < 7 ? mix(velvet, rail, .9) : velvet
  out = d < L ? velvet : pick(t >= .48, x, y) * (1 - .55 * clamp(1 - (d - L) / 4, 0, 1))
]]
function draw() tr.field(F) end
