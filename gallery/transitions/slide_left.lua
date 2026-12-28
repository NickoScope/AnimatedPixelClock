-- @name slide_left
-- @ru Сдвиг влево
-- @plain
PERIOD = 1
local change = {
  kind = "warp", shiftx = -1, ease = "inout"
}
function draw()
  tr.run(change)
end
