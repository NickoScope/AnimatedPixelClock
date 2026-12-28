-- @name electric
-- @ru Электрический разряд
-- @en Electric discharge
PERIOD = 1.5
local change = {
  kind = "mask", order = "diamond", noise = 0.6, soft = 0.01,
  edge = {"#1020A0", "#60C0FF", "#FFFFFF", "#8040FF"}, edgewidth = 0.06
}
function draw()
  tr.run(change)
end
