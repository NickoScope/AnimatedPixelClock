-- @name under_water
-- @ru Под водой
-- @en Under water
PERIOD = 1.7
local change = {
  kind = "warp", wave = 12, freq = 0.18
}
function draw()
  tr.run(change)
end
