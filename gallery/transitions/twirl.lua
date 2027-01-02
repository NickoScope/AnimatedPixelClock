-- @name twirl
-- @ru Скручивается
-- @en Twirls
PERIOD = 1.7
local change = {
  kind = "warp", swirl = 1.4, zoom = -0.8
}
function draw()
  tr.run(change)
end
