-- @name slide_right
-- @ru Сдвиг вправо
-- @en Slides right
-- @plain
PERIOD = 1
local change = {
  kind = "warp", shiftx = 1, ease = "inout"
}
function draw()
  tr.run(change)
end
