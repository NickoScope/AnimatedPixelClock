-- @name whirlpool
-- @ru Осколки в водоворот
-- @en Shards in a whirlpool
PERIOD = 2
local change = {
  kind = "pieces", cut = "shard", size = 12, order = "center", spread = 0.5, swirl = 1.2,
  burst = -100, scale = 0.1
}
function draw()
  tr.run(change)
end
