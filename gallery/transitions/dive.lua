-- @name dive
-- @ru Полёт сквозь экран
-- @en Flight through the screen
-- @plain
PERIOD = 1.3
local change = {
  kind = "warp", zoom = 5, split = 5, ease = "in"
}
function draw()
  tr.run(change)
end
