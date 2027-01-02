-- @name glass_break
-- @ru Разбитое стекло
-- @en Broken glass
PERIOD = 1.7
local change = {
  kind = "pieces", cut = "shard", size = 13, order = "center", ox = 0.4, oy = 0.4, spread = 0.3,
  burst = 34, gravity = 105, spin = 0.7
}
function draw()
  tr.run(change)
end
