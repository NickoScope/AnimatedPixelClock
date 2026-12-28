-- @name cards_wave
-- @ru Плитки переворачиваются волной
-- @plain
PERIOD = 1.7
local change = {
  kind = "pieces", cut = "grid", size = 16, order = "corner", ox = 0, oy = 0, spread = 0.6,
  flip = true, ease = "inout"
}
function draw()
  tr.run(change)
end
