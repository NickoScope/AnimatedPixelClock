-- px_field.h at its edges, for fx_parity: every kind of term, huge and NaN
-- parameters, centres far off the canvas, 0 and 8 terms, bases out of range,
-- noise at big and negative coordinates.
-- Not an effect: nothing here is meant to look like anything.
local nan, inf = 0 / 0, 1 / 0
local L = px.layer()
local P = px.palette{ "cos", {0.5,0.5,0.5}, {0.5,0.5,0.5}, {1,1,1}, {0,0.33,0.67} }
local SETS = {
  {}, { {"sin", 0.1, 0.05} }, { {"sin", 1e9, -1e9, nan, 70} }, { {"ring", -2000, 5000, 1e6, nan, 1} },
  { {"ring"} }, { {"ray", 64, 32, 1000, 7, -3} }, { {"ray", nan, nan} }, { {"noise"} },
  { {"noise", 99, 1e30, 1, 99} }, { {"noise", -0.1, -40000, 2, 6} },
  { {"sin", 0.2, 0, 0, 0.3}, {"sin", 0, 0.2, 0, 0.3}, {"ring", 10, 10, 0.5, 0, 0.3}, {"ray", 100, 50, 3, 0, 0.3},
    {"noise", 0.05, 1, 0.3, 2}, {"sin", 0.01, 0.02, 1, 0.3}, {"ring", 120, 60, 0.2, 1, 0.3}, {"noise", 0.2, 3, 0.3, 1} },
}
-- a band of rows is what the whole field has there, and the rest is let alone
local A, B = px.layer(), px.layer(7)
for i, s in ipairs(SETS) do
  for _, r in ipairs { { 0, 64 }, { 40, 64 }, { 13, 14 }, { -9, 21 }, { 50, 999 }, { 30, 30 }, { 40, 20 } } do
    px.field(A, s) B:fill(7) px.field(B, s, 128, r[1], r[2])
    for y = 0, 63 do for x = 0, 127, 9 do
      local want = y >= r[1] and y < r[2] and A:get(x, y) or 7
      if B:get(x, y) ~= want then error("set " .. i .. ", rows " .. r[1] .. "-" .. r[2] .. ": row " .. y) end
    end end
  end
end
px.clear(9, 9, 9) px.show(px.layer(255), P, 0, 1, "set", 20, 30)
if px.get(5, 19) ~= 9 or px.get(5, 30) ~= 9 or px.get(5, 20) == 9 or px.get(5, 29) == 9 then error "px.show's rows" end
local f = 0
function draw()
  f = f + 1
  local s = SETS[(f - 1) % #SETS + 1]
  local bases = { nil, 0, 255, -5000, 5000, nan }
  px.field(L, s, bases[f % #bases + 1])
  px.show(L, P, f)
  local n = px.noise(f * 1e4, -f * 3.3, inf)
  local m = px.noise(nan, 1e30)
  px.text(1, 1, string.format("%.3f %.3f", n, m), 255, 255, 255)
end
