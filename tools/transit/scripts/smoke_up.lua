-- @name smoke_up
-- @ru Уходит дымом
PERIOD = 1.9
local change = {
  kind = "pieces", cut = "dust", size = 2, order = "down", noise = 0.5, spread = 0.72, dy = -46,
  jitter = 24, swirl = 0.05, fade = true, ease = "out"
}
function draw()
  tr.run(change)
end
