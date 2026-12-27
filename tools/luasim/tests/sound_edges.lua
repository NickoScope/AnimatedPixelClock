-- px_sound.h at its edges, for fx_parity: tones with no number, no length and far too loud; a name that is no signal, a
-- text of notes that is wrong and a very long one; the scope outside the canvas and of no size. No sound is
-- made here: what is checked is that the script goes on, that both runtimes draw the same, and that levels stay in 0..1.
local nan, inf = 0 / 0, 1 / 0
for _, s in ipairs { "ding", "nothing", "t120 c d x", ("c"):rep(1900), "\0\255", "[[[[[[[[[[c]9]9" } do snd.play(s) end
for i = 1, 32 do local v = snd.band(i) if not (v >= 0 and v <= 1) then error("band " .. i) end end
local l = { snd.level() } if #l ~= 5 then error("levels: " .. #l) end
for _, v in ipairs(l) do if not (v >= 0 and v <= 1) then error "a level" end end
function draw()
  px.clear()
  for _, a in ipairs { 0, -1, 1e9, nan, inf, -inf, 440 } do
    snd.tone(a, a, a, a, "square", a) snd.tone(440, .1, .5, a) snd.noise(a, a, a, a, a)
  end
  for _, a in ipairs { 0, -1, -400, 900 } do
    snd.scope(255, 200, 40, { x = a, y = 3, w = 20, h = 20 })
    snd.scope(90, 255, 90, { mode = "wave", x = 3, y = a, w = 20, h = 20 })
  end
  snd.scope(90, 255, 90) snd.scope(255, 90, 90, { mode = "wave", x = 0, y = 40, w = 128, h = 20 })
  for i = 1, 32 do px.rect(i * 4 - 4, 63 - math.floor(snd.band(i) * 30), 3, 30, 60, 90, 200) end
  snd.stop()
end
