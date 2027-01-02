-- @name puzzle_table
-- @ru Пазл со стола
-- @en A jigsaw on the table
PERIOD = 2.4
local change = {
  kind = "pieces", cut = "jigsaw", size = 21, order = "random", spread = 0.5, who = "both",
  burst = 100, spin = 0.7
}
function draw()
  tr.run(change)
end
