-- @name honeycomb_grow
-- @ru Соты вырастают
-- @en Honeycombs grow
PERIOD = 1.7
local change = {
  kind = "pieces", cut = "hex", size = 14, order = "center", spread = 0.6, who = "in", scale = 0,
  ease = "back"
}
function draw()
  tr.run(change)
end
