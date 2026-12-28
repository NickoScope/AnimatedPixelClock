-- @name cube_side
-- @ru Куб вбок
-- @en A cube, sideways
-- @plain
PERIOD = 1.4
local change = {
  kind = "cube", angle = 0
}
function draw()
  tr.run(change)
end
