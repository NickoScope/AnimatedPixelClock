-- @name puzzle_fall
-- @ru Пазлы осыпаются вниз
-- @en Jigsaw pieces fall
PERIOD = 1.9
local change = {
  kind = "pieces", cut = "jigsaw", size = 16, order = "random", spread = 0.6, gravity = 120,
  lift = 5, spin = 0.4, jitter = 8
}
function draw()
  tr.run(change)
end
