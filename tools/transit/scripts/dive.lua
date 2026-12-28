-- @name dive
-- @ru Полёт сквозь экран
-- @plain
PERIOD = 1.3
local change = {
  kind = "warp", zoom = 5, split = 5, ease = "in"
}
function draw()
  tr.run(change)
end
