-- @name puzzle_rain
-- @ru Пазлы слетаются сверху
-- @en Jigsaw pieces fly in from above
PERIOD = 2.1
local change = {
  kind = "pieces", cut = "jigsaw", size = 16, order = "down", noise = 0.4, spread = 0.65, who = "in",
  dy = -90, spin = 0.5, ease = "in"
}
function draw()
  tr.run(change)
end
