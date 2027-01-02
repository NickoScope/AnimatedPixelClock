-- @name slide_left
-- @ru Сдвиг влево
-- @en Slides left
-- @plain
PERIOD = 1
local change = {
  kind = "warp", shiftx = -1, ease = "inout"
}
function draw()
  tr.run(change)
end
