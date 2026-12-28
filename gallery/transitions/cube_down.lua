-- @name cube_down
-- @ru Куб через верх
-- @plain
PERIOD = 1.4
local change = {
  kind = "cube", angle = 90
}
function draw()
  tr.run(change)
end
