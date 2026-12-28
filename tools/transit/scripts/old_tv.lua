-- @name old_tv
-- @ru Старый телевизор выключается
PERIOD = 1.3
local change = {
  kind = "warp", squash = true
}
function draw()
  tr.run(change)
end
