-- @name spiral_draw
-- @ru Спираль
-- @plain
PERIOD = 1.8
local change = {
  kind = "mask", order = "spiral", soft = 0.05, edge = {"#FFD060"}, edgewidth = 0.03
}
function draw()
  tr.run(change)
end
