-- @name leaves
-- @ru Сдувает ветром, как листья
-- @en Blown away like leaves
PERIOD = 2.3
MOOD = "wind"
local change = {
  kind = "pieces", cut = "shard", size = 9, order = "left", noise = 0.3, spread = 0.55, dx = 150,
  dy = -22, jitter = 34, lift = 12, spin = 1.6, scale = 0.7
}
function draw()
  tr.run(change)
end
