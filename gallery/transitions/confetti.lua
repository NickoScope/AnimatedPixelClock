-- @name confetti
-- @ru Хлопушка
-- @en Party popper
PERIOD = 1.8
local change = {
  kind = "pieces", cut = "grid", size = 8, order = "together", burst = 70, gravity = 60, lift = 26,
  jitter = 30, spin = 1.6, scale = 0.4, ease = "out"
}
function draw()
  tr.run(change)
end
