
-- The first picture whole, then each next one as the patch that differs; the last patch leads back to the first.
local byte, pixel = string.byte, px.pixel
local A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
local V = {}
for i = 1, #A do V[A:byte(i)] = i - 1 end
local function put(rows, x0, y0, w)
  for y = 1, #rows do
    local row, i = rows[y], 1
    for x = x0, x0 + w - 1 do
      local a, b, c, d = byte(row, i, i + 3)
      pixel(x, y0 + y - 1, V[a] * 4 + (V[b] >> 4), (V[b] & 15) * 16 + (V[c] >> 2), (V[c] & 3) * 64 + V[d])
      i = i + 4
    end
  end
end
-- A tile is read from its letters once, then kept as a sprite: the second round of the loop costs a blit, not a reading.
-- (The studio sends no pixel quite black, so nothing of a sprite is taken for a hole.)
local SP = {}
local function tile(q)
  local s = SP[q[1]]
  if s then px.blit(s[1], q[2] + s[2], q[3] + s[3]) return end
  local rows = Q[q[1]]
  put(rows, q[2], q[3], q[4])
  local g, dx, dy = px.grab(q[2], q[3], q[4], #rows)
  if g then SP[q[1]] = {g, dx, dy} Q[q[1]] = nil end
end
local at, first, shown = 0, true, ""
-- A clock of the scene: the picture is kept in a snapshot, the time is written over it anew when it changes.
-- Over a moving picture too: the snapshot is the picture without the digits, each patch goes into it, the digits over it.
local function digits()
  local n = px.now()
  local s = CLOCK.sec and string.format("%02d:%02d:%02d", n.hour, n.min, n.sec) or string.format("%02d:%02d", n.hour, n.min)
  px.big(CLOCK.x, CLOCK.y, s, {h = CLOCK.h, r = CLOCK.c[1], g = CLOCK.c[2], b = CLOCK.c[3], outline = CLOCK.o, ow = 1.5, align = CLOCK.align})
  return s
end
local function clock()
  local n = px.now()
  local s = CLOCK.sec and string.format("%02d:%02d:%02d", n.hour, n.min, n.sec) or string.format("%02d:%02d", n.hour, n.min)
  if s == shown then return end
  px.restore(1)
  shown = digits()
end
function draw()
  if first then put(F1, 0, 0, 128) first = false if CLOCK then px.save(1) shown = digits() end return end
  if CLOCK then
    if #PATCH == 0 then clock() return end
    px.restore(1)
    at = at % #PATCH + 1
    local p = PATCH[at]
    if p then for i = 1, #p do tile(p[i]) end end
    px.save(1)
    shown = digits()
    return
  end
  if #PATCH == 0 then return end
  at = at % #PATCH + 1
  local p = PATCH[at]
  if p then for i = 1, #p do tile(p[i]) end end
end
