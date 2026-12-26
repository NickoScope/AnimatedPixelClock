---
name: panel_design
description: Graphic design on this 128x64 LED panel: composition, light, colour, motion, type, with numbers. Read it before a picture the owner asked to be beautiful, a poster, a clock or a screen that stays.
---
# Graphic design on a 128x64 LED panel

Decide first, in one line each: subject, light, depth, motion, palette. Then code.

## Composition
- One subject, 30-50 px tall, readable as a black silhouette. If the outline is unclear, change the pose, not the detail.
- Put it near x 42 or 85, not dead centre, unless symmetry is the idea. Leave 25-40% of the canvas quiet.
- Three planes: far (dim, cool, low contrast), subject (full contrast), near (dark shape cropped by the edge). Parallax about 1:2:4.
- Detail under 2 px is noise. Eyes, windows, stars: 1-2 px, few, placed on purpose.

## Light
- The panel is a lamp: black is off. Keep 30-60% of the canvas near black, and under 10% near white.
- Codes 1-4 look black. Dark steps become visible only at 5, 14, 23, 31, 37, 42, 47, 51. Separate dark planes by 15 or more; do not build a scene inside 0-20.
- One key light with a stated direction. Lit side 100%, body 60%, shadow 25% shifted to blue or violet, a 1 px rim of 120% on the light side.
- Glow: a hot core of 1-2 px, then a coloured halo. px.mode("add") for light only, then back to "set". If the core turns white everywhere, halve the amps.

## Colour
- 3 hues: dominant 70%, support 25%, accent 5%. The accent belongs to the subject.
- Shift hue along a ramp: shadows toward blue/violet, lights toward yellow. Never scale one RGB triple from dark to light.
- Avoid equal R, G, B greys: tint them. Pure 255,255,255 only for a spark or a digit.
- Build ramps with px.palette, 4-6 stops, the first near black.

## Motion
- Something always moves, one thing leads. Speeds: background 1-4 px/s, subject 6-20, sparks 40-90.
- Under 10 px/s use px.dot, px.aline, px.glow (sub-pixel). px.blit moves in whole pixels: hide the steps with a bob or feed it 1 px per frame.
- Ease: u*u*(3-2*u). Moves 0.3-0.8 s, holds 1.5 s or more. Anticipate: 10-15% the opposite way first; overshoot 5-10%, then settle.
- Offset phases: hair, flags, smoke follow 0.1-0.2 s late. Never let two loops share a period, but each must fit a whole number of times into PERIOD.
- Change scenes with px.save and px.mix over 1-3 s.

## Type
- 5x7 is 14 mm tall: good to about 2 m, readable to 4-5 m. "small" and "pico" are captions for about 1-2 m.
- The number that matters: 16-24 px tall, drawn with px.rect. Strokes 3 px or wider, gaps 2 px or wider.
- Text over a picture: px.fade a plate to 60-70% dark, or a 1 px dark outline. Contrast of 100+ in the brightest channel.
- Two sizes and two colours at most. Margins 2 px. Measure with px.width; never scroll what fits.
- Digits keep fixed columns, so a clock does not jump.

## Texture
- Break flat areas with px.noise at 5-10% of the value. Dither big dark gradients at load: add ((x+y)%2)*6.
- Smooth curves with px.aline; leave horizontals, verticals and 45 degrees hard.
- Do not outline everything: separate by value first, line last.

## Before sending
1. Squint: is the subject clear in 1 s? 2. Is there one brightest point, and is it the right one? 3. Does the first frame already look finished? 4. Does the loop close? 5. Is the frame under 45 ms? 6. Remove one thing.
