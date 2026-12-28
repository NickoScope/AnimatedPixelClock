# Gallery of screen transitions

How one screen of the panel turns into the next: 82 of them. When the screen changes the panel takes one by chance and never
repeats it until all have been shown. Each has its own sound and its own light on the LED strip, made up from the two pictures.

*Как один экран превращается в другой. Панель берёт смену наугад и не повторяет, пока не показаны все. Звук и свет ленты
складываются сами, по смене и цветам обоих экранов.*

A transition is not a program but a recipe of a few lines of JSON. All of these come with the firmware from 2.29.0 on; the page
`/transit` of the panel switches them, shows them and takes new ones: press "Рецепт", change the numbers, save. Or ask the panel's
agent: "invent a transition as if the screen freezes over".

Firmware 2.29.0 is not released yet.

<details><summary>The words of a recipe · Слова рецепта</summary>

Рецепт: {"name":"a_z09","ru":"По-русски","kind":"...","ms":300-4000, ...}. Возьми похожую через code и меняй. kind:
- pieces: куски. cut dust, grid, brick, tri, hex, jigsaw, shard, columns, rows, rings, sectors; size; who out (улетает старый), in (слетается новый), both, для both движение нового в then:{...}. Движение за всю дорогу: dx, dy, gravity, lift, burst от центра (минус: к центру), jitter, spin и swirl в оборотах, scale в конце, fade, flip (карты), tornado.
- mask: край проходит по картинке. order, soft 0-1, noise 0-1 рваность, edge до пяти цветов края, edgewidth, lens стекло, via цвет посередине.
- warp: гнётся сам экран: swirl, zoom, shiftx и shifty -1..1, wave и freq, glitch, split, pixel, squash.
- morph: точки перелетают в новый: by light, hue, random; arc. mosaic: пиксели крупнеют и перекрашиваются, size 8 или 16.
- fold и cube: angle.
- scene: сценка, в scene: cloud, storm, wave, campfire, snow, balloon, runs, butterfly, smoke, wand, curtain, twister, vhold, testcard, film_run, film_speed, film_melt, film_tear, focus, meteor, hyper, ufo, jaws, salute, kaleido, munch, dragon. У cloud, snow и curtain edge задаёт цвет.
Общее: order together, random, left, right, up, down, corner, center, edge, spiral, noise, checker, blinds, clock, diamond, heart, star, dark; ox, oy центр 0-1; spread 0 все сразу, 0.9 по очереди; ease linear, in, out, inout, back, bounce. mood меняет звук и свет: fire, ice, acid, spark, glass, wood, sand, wind, slide, cards, paper, magic, water, machine, tube, chime, thunder, sea, steps, airy, film, boom, blip, theremin, lens.
Живое лучше технического: крупно, ярко, с одной ясной мыслью.

</details>


## Little scenes · Сценки

| ![cloud](preview/cloud.webp) | ![cloud_rose](preview/cloud_rose.webp) | ![storm_cut](preview/storm_cut.webp) |
|---|---|---|
| [`cloud`](cloud.json)<br>Набегает облако | [`cloud_rose`](cloud_rose.json)<br>Закатное облако | [`storm_cut`](storm_cut.json)<br>Молния разрезает экран |
| ![sea_wave](preview/sea_wave.webp) | ![campfire](preview/campfire.webp) | ![snowfall](preview/snowfall.webp) |
| [`sea_wave`](sea_wave.json)<br>Смывает волной | [`campfire`](campfire.json)<br>Сгорает в костре | [`snowfall`](snowfall.json)<br>Засыпает снегом |
| ![sakura](preview/sakura.webp) | ![gold_rain](preview/gold_rain.webp) | ![balloon](preview/balloon.webp) |
| [`sakura`](sakura.json)<br>Лепестки сакуры | [`gold_rain`](gold_rain.json)<br>Золотой дождь | [`balloon`](balloon.json)<br>Надувается и улетает шариком |
| ![runs_away](preview/runs_away.webp) | ![butterfly](preview/butterfly.webp) | ![to_smoke](preview/to_smoke.webp) |
| [`runs_away`](runs_away.json)<br>Оживает и убегает | [`butterfly`](butterfly.json)<br>Улетает бабочкой | [`to_smoke`](to_smoke.json)<br>Превращается в дым |
| ![wand](preview/wand.webp) | ![curtain](preview/curtain.webp) | ![tornado](preview/tornado.webp) |
| [`wand`](wand.json)<br>Волшебная палочка | [`curtain`](curtain.json)<br>Театральный занавес | [`tornado`](tornado.json)<br>Уносит торнадо |
| ![portal](preview/portal.webp) | ![leaves](preview/leaves.webp) | ![fireflies](preview/fireflies.webp) |
| [`portal`](portal.json)<br>Портал | [`leaves`](leaves.json)<br>Сдувает ветром, как листья | [`fireflies`](fireflies.json)<br>Светлячки рисуют новый экран |
| ![meteor](preview/meteor.webp) | ![hyperspace](preview/hyperspace.webp) | ![ufo](preview/ufo.webp) |
| [`meteor`](meteor.json)<br>Удар метеорита | [`hyperspace`](hyperspace.json)<br>Прыжок в гиперпространство | [`ufo`](ufo.json)<br>Похищает летающая тарелка |
| ![jaws](preview/jaws.webp) | ![salute](preview/salute.webp) | ![kaleidoscope](preview/kaleidoscope.webp) |
| [`jaws`](jaws.json)<br>Зубастая пасть | [`salute`](salute.json)<br>Праздничный салют | [`kaleidoscope`](kaleidoscope.json)<br>Калейдоскоп |
| ![munch](preview/munch.webp) | ![dragon](preview/dragon.webp) | ![focus](preview/focus.webp) |
| [`munch`](munch.json)<br>Обжора и привидения | [`dragon`](dragon.json)<br>Огнедышащий дракон | [`focus`](focus.json)<br>Теряет резкость и наводится заново |
| ![tv_vhold](preview/tv_vhold.webp) | ![tv_testcard](preview/tv_testcard.webp) | ![film_run](preview/film_run.webp) |
| [`tv_vhold`](tv_vhold.json)<br>Срыв развёртки | [`tv_testcard`](tv_testcard.json)<br>Испытательная таблица | [`film_run`](film_run.json)<br>Плёнка убегает |
| ![film_speed](preview/film_speed.webp) | ![film_melt](preview/film_melt.webp) | ![film_tear](preview/film_tear.webp) |
| [`film_speed`](film_speed.json)<br>Проектор сбился со скорости | [`film_melt`](film_melt.json)<br>Плёнка плавится от лампы | [`film_tear`](film_tear.json)<br>Плёнка рвётся |

## Dust and sand · Пыль и песок

| ![dust_wind](preview/dust_wind.webp) | ![dust_both](preview/dust_both.webp) | ![sand_fall](preview/sand_fall.webp) |
|---|---|---|
| [`dust_wind`](dust_wind.json)<br>Пыль по ветру | [`dust_both`](dust_both.json)<br>В пыль и обратно | [`sand_fall`](sand_fall.json)<br>Осыпается песком |
| ![sand_rise](preview/sand_rise.webp) | ![smoke_up](preview/smoke_up.webp) | ![galaxy](preview/galaxy.webp) |
| [`sand_rise`](sand_rise.json)<br>Песок собирает новый экран | [`smoke_up`](smoke_up.json)<br>Уходит дымом | [`galaxy`](galaxy.json)<br>Галактика |
| ![black_hole](preview/black_hole.webp) |  |  |
| [`black_hole`](black_hole.json)<br>Чёрная дыра |  |  |

## Pieces · Кусочки

| ![puzzle_fall](preview/puzzle_fall.webp) | ![puzzle_rain](preview/puzzle_rain.webp) | ![puzzle_table](preview/puzzle_table.webp) |
|---|---|---|
| [`puzzle_fall`](puzzle_fall.json)<br>Пазлы осыпаются вниз | [`puzzle_rain`](puzzle_rain.json)<br>Пазлы слетаются сверху | [`puzzle_table`](puzzle_table.json)<br>Пазл со стола |
| ![glass_break](preview/glass_break.webp) | ![glass_heal](preview/glass_heal.webp) | ![brick_wall](preview/brick_wall.webp) |
| [`glass_break`](glass_break.json)<br>Разбитое стекло | [`glass_heal`](glass_heal.json)<br>Стекло срастается | [`brick_wall`](brick_wall.json)<br>Стена по кирпичику |
| ![honeycomb_grow](preview/honeycomb_grow.webp) | ![confetti](preview/confetti.webp) | ![tornado_dust](preview/tornado_dust.webp) |
| [`honeycomb_grow`](honeycomb_grow.json)<br>Соты вырастают | [`confetti`](confetti.json)<br>Хлопушка | [`tornado_dust`](tornado_dust.json)<br>Пыльный смерч |
| ![whirlpool](preview/whirlpool.webp) | ![melt](preview/melt.webp) | ![cards_wave](preview/cards_wave.webp) |
| [`whirlpool`](whirlpool.json)<br>Осколки в водоворот | [`melt`](melt.json)<br>Плавится | [`cards_wave`](cards_wave.json)<br>Плитки переворачиваются волной |

## Fire, light, water · Огонь, свет, вода

| ![burn_corner](preview/burn_corner.webp) | ![burn_center](preview/burn_center.webp) | ![burn_side](preview/burn_side.webp) |
|---|---|---|
| [`burn_corner`](burn_corner.json)<br>Горит с угла | [`burn_center`](burn_center.json)<br>Прогорает от середины | [`burn_side`](burn_side.json)<br>Огонь сбоку |
| ![frost](preview/frost.webp) | ![electric](preview/electric.webp) | ![to_white](preview/to_white.webp) |
| [`frost`](frost.json)<br>Иней | [`electric`](electric.json)<br>Электрический разряд | [`to_white`](to_white.json)<br>Через белый свет |
| ![to_black](preview/to_black.webp) | ![dream](preview/dream.webp) | ![drop](preview/drop.webp) |
| [`to_black`](to_black.json)<br>Через темноту | [`dream`](dream.json)<br>Сон: светлое уходит первым | [`drop`](drop.json)<br>Капля |
| ![heart](preview/heart.webp) | ![star](preview/star.webp) | ![spiral_draw](preview/spiral_draw.webp) |
| [`heart`](heart.json)<br>Сердце | [`star`](star.json)<br>Звезда | [`spiral_draw`](spiral_draw.json)<br>Спираль |
| ![dissolve](preview/dissolve.webp) |  |  |
| [`dissolve`](dissolve.json)<br>Растворяется облаком |  |  |

## The picture bends · Гнётся сам экран

| ![slide_left](preview/slide_left.webp) | ![slide_right](preview/slide_right.webp) | ![slide_up](preview/slide_up.webp) |
|---|---|---|
| [`slide_left`](slide_left.json)<br>Сдвиг влево | [`slide_right`](slide_right.json)<br>Сдвиг вправо | [`slide_up`](slide_up.json)<br>Сдвиг вверх |
| ![slide_down](preview/slide_down.webp) | ![twirl](preview/twirl.webp) | ![under_water](preview/under_water.webp) |
| [`slide_down`](slide_down.json)<br>Сдвиг вниз с отскоком | [`twirl`](twirl.json)<br>Скручивается | [`under_water`](under_water.json)<br>Под водой |
| ![old_tv](preview/old_tv.webp) | ![dive](preview/dive.webp) |  |
| [`old_tv`](old_tv.json)<br>Старый телевизор выключается | [`dive`](dive.json)<br>Полёт сквозь экран |  |

## Paper, cube, magic · Бумага, куб, волшебство

| ![page_turn](preview/page_turn.webp) | ![page_up](preview/page_up.webp) | ![cube_side](preview/cube_side.webp) |
|---|---|---|
| [`page_turn`](page_turn.json)<br>Страница перелистывается | [`page_up`](page_up.json)<br>Лист отрывного календаря | [`cube_side`](cube_side.json)<br>Куб вбок |
| ![cube_down](preview/cube_down.webp) | ![magic_light](preview/magic_light.webp) | ![magic_pixels](preview/magic_pixels.webp) |
| [`cube_down`](cube_down.json)<br>Куб через верх | [`magic_light`](magic_light.json)<br>Волшебство: точки становятся новым экраном | [`magic_pixels`](magic_pixels.json)<br>Волшебные пиксели |
| ![pixel_wave](preview/pixel_wave.webp) | ![pixel_rain](preview/pixel_rain.webp) | ![magic_hue](preview/magic_hue.webp) |
| [`pixel_wave`](pixel_wave.json)<br>Волна пикселей от середины | [`pixel_rain`](pixel_rain.json)<br>Пиксели перекрашиваются сверху вниз | [`magic_hue`](magic_hue.json)<br>Волшебство по цветам |
