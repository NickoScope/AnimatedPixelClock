-- @name slide_down
-- @ru Сдвиг вниз с отскоком
-- @en Slides down with a bounce
-- @plain
PERIOD = 1.5
local change = {
  kind = "warp", shifty = 1, ease = "bounce"
}
function draw()
  tr.run(change)
end
