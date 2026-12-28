-- @name dream
-- @ru Сон: светлое уходит первым
PERIOD = 1.8
local change = {
  kind = "mask", order = "dark", soft = 0.35, via = "#FFF4E0"
}
function draw()
  tr.run(change)
end
