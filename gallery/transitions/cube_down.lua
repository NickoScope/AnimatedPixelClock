-- @name cube_down
-- @ru Куб через верх
-- @en A cube, over the top
-- @plain
PERIOD = 1.4
local change = {
  kind = "cube", angle = 90
}
function draw()
  tr.run(change)
end
