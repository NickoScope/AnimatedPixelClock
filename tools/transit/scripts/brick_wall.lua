-- @name brick_wall
-- @ru Стена по кирпичику
-- @en A wall, brick by brick
PERIOD = 2.1
local change = {
  kind = "pieces", cut = "brick", size = 18, order = "down", noise = 0.25, spread = 0.75, who = "in",
  dy = -74, ease = "in"
}
function draw()
  tr.run(change)
end
