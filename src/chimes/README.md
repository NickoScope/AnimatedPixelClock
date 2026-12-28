# Clocks that strike

Fourteen clocks, each with its own order at :15, :30, :45 and :00, struck on bells made up from their partials.

| File | What |
|---|---|
| `bells.h`, `bells.cpp` | The metal: every partial with its loudness and its own time to die away. A bell struck again goes on from where it was |
| `chimes_score.h` | Who strikes what and when, and how long before the hour it has to begin |
| `tools/chimes/chimes_host.cpp` | The orders held against the sources, and any of them into a WAV file |

Where it comes from:

- **Westminster.** The five changes and which quarter has which: en.wikipedia, Westminster Quarters. The Great Bell's partials with
  their decay, 4.115 s from blow to blow, and the nominals of the four quarter bells: measured on the BBC's recordings of 1953 and
  1969 (Z. Zhang, *The Chords Inside Big Ben*, 2026) and by W. Hibbert (Open University, 2008). The first blow is the hour, so the
  quarters begin 21 s before.
- **The Kremlin.** Nine quarter bells one after another, 1, 2, 3 and 4 times, then the hour on the bell of 1769, 2,160 kg
  (booksite.ru, spasstower.ru). **No published pitches were found**: they are reckoned from the bells' weights. A recording would settle it.
- **Mayak.** *Moscow Nights* on a vibraphone, the first line at the hour, the second at the half; six pips of 1000 Hz, five of 0.1 s,
  the sixth 100 + 20 ms for each hour of the day (ru.wikipedia).
- **Ship's bells.** Every half hour of a watch, in pairs; the second dog watch counts 1, 2, 3 and then eight.
- **The repeater.** Hours low, quarters double, minutes high: 32 blows at 12:59 (patek.com). The gongs' pitch is a typical one.
- **The cuckoo.** As many calls as hours, each with the gong; one at half past; the quarters silent, as in the Black Forest.
- **Whittington, St Michael, Trinity, Canterbury, Winchester.** clockguy.com, the versions of Herschede and Jacques.
- **Japan's schools**, **BBC** (five of 0.1 s and one of 0.5 s at 1 kHz), **NHK** (three of 440 Hz, then 880 Hz).

What a synthesizer does not give: the tower, the square, the traffic, and the one crack in the one bell.
