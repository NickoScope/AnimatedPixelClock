-- @name slide_up
-- @ru Сдвиг вверх
-- @en Slides up
-- @plain
PERIOD = 1
local change = {
  kind = "warp", shifty = -1, ease = "back"
}
function draw()
  tr.run(change)
end
