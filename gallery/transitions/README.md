# Gallery of screen transitions

How one screen of the panel turns into the next: 83 of them, each a Lua file, as the screens are. The panel takes one by chance
and never repeats it until all have been shown. A transition knows nothing of screens: it is given two pictures, the old and the new,
so any of them works between any two screens. Its sound and its light on the LED strip come from the two pictures.

*Как один экран превращается в другой. Каждая смена это файл .lua, как экран. Она ничего не знает об экранах: ей дают две картинки,
старую и новую, поэтому любая смена работает между любыми экранами. Панель берёт их наугад и не повторяет, пока не показаны все.*

**Onto the panel, without flashing:** the page `/transit` of the panel lists this gallery; press "Поставить" or "Поставить все", and
"Удалить" to take one off. The panel tries a script first and refuses one with an error. Needs firmware 2.30.0, not released yet.

**Your own:** "Код" on that page opens any of them; change it and save it under a new name. Or ask the panel's agent: "invent a
transition as if the screen freezes over".

<details><summary>How to write one · Как написать свою</summary>

Пишется как экран: draw() на каждый кадр и все функции px из 11.2. Отличия: px.t() один раз идёт от 0 до 1, PERIOD это длина смены в секундах (1.5-4), и есть две готовые картинки, старая и новая. Какие это экраны, неизвестно: годиться должна для любых. В начале виден старый экран, в конце новый, без скачка.
Шапка: -- @name imya, -- @ru Название, -- @en Its name. Дальше PERIOD, MOOD (как звучит и светит: fire, ice, acid, spark, glass, wood, sand, wind, slide, cards, paper, magic, water, machine, tube, chime, thunder, sea, steps, airy, film, boom, blip, theremin, lens, shutter, bursts, jaws, jump), CLIMAX момент удара 0-1. SILENT = true, если звучишь сам через snd.
- tr.old([a]), tr.new([a]): картинка целиком, a прозрачность. tr.get("old", x, y) -> r, g, b. Новой картинки при загрузке ещё нет, старая есть.
- tr.card("old" или "new", {x=, y= середина, w=, h= размер, turn= обороты, lean= наклон в точках, round= 0-1 до шара, shine= блик 0-1, light=, a=, flip=true, sx=, sy=, sw=, sh= какой кусок}): картинка или её часть как карточка где угодно.
- tr.disc(x, y, радиус, r, g, b[, a]): мягкое пятно. tr.blur(q): не в фокусе, до 14. tr.noise(x, y): облачный шум 0-1. tr.rnd(n): случайное 0-1, своё в каждой смене, одно на всю смену.
- tr.field(F[, {имя=число}]): формула для всех точек сразу, так считай всё, что меняется в каждой точке; циклом по точкам в Lua не успеть. F это строка, до пяти разных. Строки имя = выражение; последняя out = цвет. Есть x, y, u и v от середины, r расстояние до неё, ang угол в оборотах, t 0-1, s секунды, seed, pi и твои числа. Функции: old(x,y), new(x,y), pick(k,x,y) новая при k, иначе старая (дешевле, чем условие с двумя), rgb(r,g,b) 0-1, hsv(h,s,v), mono(c), noise(x,y), rnd(a,b), sin cos abs floor fract sqrt min max clamp(v,a,b) mix(a,b,k) smooth(a,b,v) step(край,v) hypot atan(y,x) pow exp. Действия + - * / % < > <= >= == && || ! и условие ? :. У цвета есть .r .g .b. Циклов нет.
- tr.run(T): готовые тяжёлые приёмы, таблица T одна и сделана до draw(). kind="pieces": cut dust grid brick tri hex jigsaw shard columns rows rings sectors, size, who out in both, движение за всю дорогу dx dy gravity lift burst jitter spin swirl scale fade flip tornado, для both движение нового в then_={}: пиши ["then"]={}. "mask": край идёт по картинке, soft noise edge={"#FF4A00"} edgewidth lens via. "warp": swirl zoom shiftx shifty wave freq glitch split pixel squash. "morph": by light hue random, arc. "mosaic": size 8 или 16. "fold", "cube": angle. Общее: order together random left right up down corner center edge spiral noise checker blinds clock diamond heart star dark, ox oy 0-1, spread 0-0.9, ease linear in out inout back bounce.
Пример, портал: PERIOD = 2 MOOD = "magic" local F = [[ d = r + (noise(x, y) - .5) * 24 - t * 100
 glow = clamp(1 - abs(d) / 9, 0, 1)
 out = pick(d < 0, x, y) + rgb(.3, .5, 1) * glow * glow ]] function draw() tr.field(F) end
Хорошая смена: одна ясная мысль, крупно и ярко, с началом, ударом и концом. Живое лучше технического. Сначала посмотри код похожей: to code.

</details>


## Little scenes · Сценки

| ![balloon](preview/balloon.webp) | ![butterfly](preview/butterfly.webp) | ![campfire](preview/campfire.webp) |
|---|---|---|
| [`balloon`](balloon.lua)<br>Blown up and gone like a balloon<br>*Надувается и улетает шариком* | [`butterfly`](butterfly.lua)<br>Flies off as a butterfly<br>*Улетает бабочкой* | [`campfire`](campfire.lua)<br>Burnt in a campfire<br>*Сгорает в костре* |
| ![cloud](preview/cloud.webp) | ![cloud_rose](preview/cloud_rose.webp) | ![curtain](preview/curtain.webp) |
| [`cloud`](cloud.lua)<br>A cloud rolls in<br>*Набегает облако* | [`cloud_rose`](cloud_rose.lua)<br>A sunset cloud<br>*Закатное облако* | [`curtain`](curtain.lua)<br>Theater curtain<br>*Театральный занавес* |
| ![dragon](preview/dragon.webp) | ![film_melt](preview/film_melt.webp) | ![film_run](preview/film_run.webp) |
| [`dragon`](dragon.lua)<br>Fire-breathing dragon<br>*Огнедышащий дракон* | [`film_melt`](film_melt.lua)<br>Film melts in the lamp<br>*Плёнка плавится от лампы* | [`film_run`](film_run.lua)<br>Film runs away<br>*Плёнка убегает* |
| ![film_speed](preview/film_speed.webp) | ![film_tear](preview/film_tear.webp) | ![focus](preview/focus.webp) |
| [`film_speed`](film_speed.lua)<br>The projector loses its pace<br>*Проектор сбился со скорости* | [`film_tear`](film_tear.lua)<br>Film tears<br>*Плёнка рвётся* | [`focus`](focus.lua)<br>Loses focus and finds it again<br>*Теряет резкость и наводится заново* |
| ![gold_rain](preview/gold_rain.webp) | ![hyperspace](preview/hyperspace.webp) | ![iris](preview/iris.webp) |
| [`gold_rain`](gold_rain.lua)<br>Golden rain<br>*Золотой дождь* | [`hyperspace`](hyperspace.lua)<br>Jump to hyperspace<br>*Прыжок в гиперпространство* | [`iris`](iris.lua)<br>Camera iris<br>*Диафрагма фотоаппарата* |
| ![jaws](preview/jaws.webp) | ![kaleidoscope](preview/kaleidoscope.webp) | ![meteor](preview/meteor.webp) |
| [`jaws`](jaws.lua)<br>Toothy jaws<br>*Зубастая пасть* | [`kaleidoscope`](kaleidoscope.lua)<br>Kaleidoscope<br>*Калейдоскоп* | [`meteor`](meteor.lua)<br>Meteor strike<br>*Удар метеорита* |
| ![munch](preview/munch.webp) | ![runs_away](preview/runs_away.webp) | ![sakura](preview/sakura.webp) |
| [`munch`](munch.lua)<br>The muncher and the ghosts<br>*Обжора и привидения* | [`runs_away`](runs_away.lua)<br>Comes alive and runs away<br>*Оживает и убегает* | [`sakura`](sakura.lua)<br>Cherry blossom petals<br>*Лепестки сакуры* |
| ![salute](preview/salute.webp) | ![sea_wave](preview/sea_wave.webp) | ![snowfall](preview/snowfall.webp) |
| [`salute`](salute.lua)<br>Fireworks<br>*Праздничный салют* | [`sea_wave`](sea_wave.lua)<br>Washed away by a wave<br>*Смывает волной* | [`snowfall`](snowfall.lua)<br>Buried in snow<br>*Засыпает снегом* |
| ![storm_cut](preview/storm_cut.webp) | ![to_smoke](preview/to_smoke.webp) | ![tornado](preview/tornado.webp) |
| [`storm_cut`](storm_cut.lua)<br>Lightning cuts the screen<br>*Молния разрезает экран* | [`to_smoke`](to_smoke.lua)<br>Turns into smoke<br>*Превращается в дым* | [`tornado`](tornado.lua)<br>Carried off by a tornado<br>*Уносит торнадо* |
| ![tv_testcard](preview/tv_testcard.webp) | ![tv_vhold](preview/tv_vhold.webp) | ![ufo](preview/ufo.webp) |
| [`tv_testcard`](tv_testcard.lua)<br>TV test card<br>*Испытательная таблица* | [`tv_vhold`](tv_vhold.lua)<br>Vertical hold lost<br>*Срыв развёртки* | [`ufo`](ufo.lua)<br>Taken by a flying saucer<br>*Похищает летающая тарелка* |
| ![wand](preview/wand.webp) |  |  |
| [`wand`](wand.lua)<br>Magic wand<br>*Волшебная палочка* |  |  |

## Pieces, dust, sand · Кусочки, пыль, песок

| ![black_hole](preview/black_hole.webp) | ![brick_wall](preview/brick_wall.webp) | ![cards_wave](preview/cards_wave.webp) |
|---|---|---|
| [`black_hole`](black_hole.lua)<br>Black hole<br>*Чёрная дыра* | [`brick_wall`](brick_wall.lua)<br>A wall, brick by brick<br>*Стена по кирпичику* | [`cards_wave`](cards_wave.lua)<br>Tiles turn over in a wave<br>*Плитки переворачиваются волной* |
| ![confetti](preview/confetti.webp) | ![dust_both](preview/dust_both.webp) | ![dust_wind](preview/dust_wind.webp) |
| [`confetti`](confetti.lua)<br>Party popper<br>*Хлопушка* | [`dust_both`](dust_both.lua)<br>To dust and back<br>*В пыль и обратно* | [`dust_wind`](dust_wind.lua)<br>Dust in the wind<br>*Пыль по ветру* |
| ![galaxy](preview/galaxy.webp) | ![glass_break](preview/glass_break.webp) | ![glass_heal](preview/glass_heal.webp) |
| [`galaxy`](galaxy.lua)<br>Galaxy<br>*Галактика* | [`glass_break`](glass_break.lua)<br>Broken glass<br>*Разбитое стекло* | [`glass_heal`](glass_heal.lua)<br>Glass grows whole<br>*Стекло срастается* |
| ![honeycomb_grow](preview/honeycomb_grow.webp) | ![leaves](preview/leaves.webp) | ![melt](preview/melt.webp) |
| [`honeycomb_grow`](honeycomb_grow.lua)<br>Honeycombs grow<br>*Соты вырастают* | [`leaves`](leaves.lua)<br>Blown away like leaves<br>*Сдувает ветром, как листья* | [`melt`](melt.lua)<br>Melts<br>*Плавится* |
| ![puzzle_fall](preview/puzzle_fall.webp) | ![puzzle_rain](preview/puzzle_rain.webp) | ![puzzle_table](preview/puzzle_table.webp) |
| [`puzzle_fall`](puzzle_fall.lua)<br>Jigsaw pieces fall<br>*Пазлы осыпаются вниз* | [`puzzle_rain`](puzzle_rain.lua)<br>Jigsaw pieces fly in from above<br>*Пазлы слетаются сверху* | [`puzzle_table`](puzzle_table.lua)<br>A jigsaw on the table<br>*Пазл со стола* |
| ![sand_fall](preview/sand_fall.webp) | ![sand_rise](preview/sand_rise.webp) | ![smoke_up](preview/smoke_up.webp) |
| [`sand_fall`](sand_fall.lua)<br>Crumbles to sand<br>*Осыпается песком* | [`sand_rise`](sand_rise.lua)<br>Sand builds the next screen<br>*Песок собирает новый экран* | [`smoke_up`](smoke_up.lua)<br>Goes up in smoke<br>*Уходит дымом* |
| ![tornado_dust](preview/tornado_dust.webp) | ![whirlpool](preview/whirlpool.webp) |  |
| [`tornado_dust`](tornado_dust.lua)<br>Dust devil<br>*Пыльный смерч* | [`whirlpool`](whirlpool.lua)<br>Shards in a whirlpool<br>*Осколки в водоворот* |  |

## Fire, light, water · Огонь, свет, вода

| ![burn_center](preview/burn_center.webp) | ![burn_corner](preview/burn_corner.webp) | ![burn_side](preview/burn_side.webp) |
|---|---|---|
| [`burn_center`](burn_center.lua)<br>Burnt through from the middle<br>*Прогорает от середины* | [`burn_corner`](burn_corner.lua)<br>Fire from a corner<br>*Горит с угла* | [`burn_side`](burn_side.lua)<br>Fire from the side<br>*Огонь сбоку* |
| ![dissolve](preview/dissolve.webp) | ![dream](preview/dream.webp) | ![drop](preview/drop.webp) |
| [`dissolve`](dissolve.lua)<br>Dissolves like a cloud<br>*Растворяется облаком* | [`dream`](dream.lua)<br>A dream: the bright goes first<br>*Сон: светлое уходит первым* | [`drop`](drop.lua)<br>A drop<br>*Капля* |
| ![electric](preview/electric.webp) | ![frost](preview/frost.webp) | ![heart](preview/heart.webp) |
| [`electric`](electric.lua)<br>Electric discharge<br>*Электрический разряд* | [`frost`](frost.lua)<br>Frost<br>*Иней* | [`heart`](heart.lua)<br>Heart<br>*Сердце* |
| ![portal](preview/portal.webp) | ![spiral_draw](preview/spiral_draw.webp) | ![star](preview/star.webp) |
| [`portal`](portal.lua)<br>Portal<br>*Портал* | [`spiral_draw`](spiral_draw.lua)<br>Spiral<br>*Спираль* | [`star`](star.lua)<br>Star<br>*Звезда* |
| ![to_black](preview/to_black.webp) | ![to_white](preview/to_white.webp) |  |
| [`to_black`](to_black.lua)<br>Through the dark<br>*Через темноту* | [`to_white`](to_white.lua)<br>Through white light<br>*Через белый свет* |  |

## Magic · Волшебство

| ![fireflies](preview/fireflies.webp) | ![magic_hue](preview/magic_hue.webp) | ![magic_light](preview/magic_light.webp) |
|---|---|---|
| [`fireflies`](fireflies.lua)<br>Fireflies draw the next screen<br>*Светлячки рисуют новый экран* | [`magic_hue`](magic_hue.lua)<br>Magic by color<br>*Волшебство по цветам* | [`magic_light`](magic_light.lua)<br>Magic: the dots become the next screen<br>*Волшебство: точки становятся новым экраном* |
| ![magic_pixels](preview/magic_pixels.webp) | ![pixel_rain](preview/pixel_rain.webp) | ![pixel_wave](preview/pixel_wave.webp) |
| [`magic_pixels`](magic_pixels.lua)<br>Magic pixels<br>*Волшебные пиксели* | [`pixel_rain`](pixel_rain.lua)<br>Pixels change color from the top down<br>*Пиксели перекрашиваются сверху вниз* | [`pixel_wave`](pixel_wave.lua)<br>A wave of pixels from the middle<br>*Волна пикселей от середины* |

## The picture bends · Гнётся сам экран

| ![dive](preview/dive.webp) | ![old_tv](preview/old_tv.webp) | ![slide_down](preview/slide_down.webp) |
|---|---|---|
| [`dive`](dive.lua)<br>Flight through the screen<br>*Полёт сквозь экран* | [`old_tv`](old_tv.lua)<br>An old TV switches off<br>*Старый телевизор выключается* | [`slide_down`](slide_down.lua)<br>Slides down with a bounce<br>*Сдвиг вниз с отскоком* |
| ![slide_left](preview/slide_left.webp) | ![slide_right](preview/slide_right.webp) | ![slide_up](preview/slide_up.webp) |
| [`slide_left`](slide_left.lua)<br>Slides left<br>*Сдвиг влево* | [`slide_right`](slide_right.lua)<br>Slides right<br>*Сдвиг вправо* | [`slide_up`](slide_up.lua)<br>Slides up<br>*Сдвиг вверх* |
| ![twirl](preview/twirl.webp) | ![under_water](preview/under_water.webp) |  |
| [`twirl`](twirl.lua)<br>Twirls<br>*Скручивается* | [`under_water`](under_water.lua)<br>Under water<br>*Под водой* |  |

## Paper and cube · Бумага и куб

| ![cube_down](preview/cube_down.webp) | ![cube_side](preview/cube_side.webp) | ![page_turn](preview/page_turn.webp) |
|---|---|---|
| [`cube_down`](cube_down.lua)<br>A cube, over the top<br>*Куб через верх* | [`cube_side`](cube_side.lua)<br>A cube, sideways<br>*Куб вбок* | [`page_turn`](page_turn.lua)<br>A page turns<br>*Страница перелистывается* |
| ![page_up](preview/page_up.webp) |  |  |
| [`page_up`](page_up.lua)<br>A leaf of a tear-off calendar<br>*Лист отрывного календаря* |  |  |
