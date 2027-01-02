-- @name page_up
-- @ru Лист отрывного календаря
-- @en A leaf of a tear-off calendar
PERIOD = 1.5
local change = {
  kind = "fold", angle = 80
}
function draw()
  tr.run(change)
end
