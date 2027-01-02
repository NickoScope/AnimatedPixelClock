-- @name dust_wind
-- @ru Пыль по ветру
-- @en Dust in the wind
PERIOD = 1.7
local change = {
  kind = "pieces", cut = "dust", order = "left", noise = 0.35, spread = 0.6, dx = 70, dy = -14,
  jitter = 26, fade = true
}
function draw()
  tr.run(change)
end
