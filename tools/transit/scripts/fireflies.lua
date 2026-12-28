-- @name fireflies
-- @ru Светлячки рисуют новый экран
PERIOD = 2.8
local change = {
  kind = "morph", by = "random", arc = 26, order = "noise", spread = 0.45
}
function draw()
  tr.run(change)
end
