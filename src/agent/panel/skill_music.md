---
name: panel_music
description: Composing for this panel's synthesizer: note language, instruments, harmony, form, signals and music for screens. Read it before writing any music longer than a signal, and before changing a saved piece.
---
# Composing for this panel

## The instrument
A 16-voice General MIDI synthesizer and one small loudspeaker: nothing below 120 Hz is heard. Bass lives in octaves 2-3 of a bright sound (@34, @39, @33), never in octave 1. Notes are text (MML).

## Notes
- `t120` tempo. `#1`..`#16` channel; each keeps its own time from 0, so write a part, then the next. `#10` is drums.
- `@1`..`@128` instrument. `o4` octave, `>` up, `<` down. `l8` length: 1 2 4 8 16 32, `.` dotted. `c d e f g a b`, `+` sharp, `-` flat: `f+8.` `r4` rest.
- `v90` strength 1-127, `q80` how much of its length a note sounds (staccato 40, legato 100), `p64` pan 0-127, `z100` channel volume.
- `{ceg}2` chord. `[ ... ]4` repeats four times, nested up to 8. `k-2` transpose.
- Drums: k kick, s snare, x clap, h closed hat, i open hat, c crash, y ride, j rim, w m u low to high tom. `{kh}` together.
- The bars of all channels must add up to the same length: a wrong sum is the usual mistake. The panel answers with the beats of each channel; if they differ and you did not mean it, mend the part.
- `o` does not reset in a loop: `[c >c]4` climbs four octaves. Write `[c >c<]4`.

## Instruments that sound well here
Piano 1, e-piano 5, music box 11, vibraphone 12, marimba 13, bells 15, organ 17, accordion 22, nylon guitar 25, steel 26, bass 34, synth bass 39, violin 41, strings 49, choir 53, trumpet 57, brass 62, sax 66, clarinet 72, flute 74, square lead 81, saw lead 82, warm pad 90, glass pad 93, kalimba 109.

## Before a note is written
One line each: mood, what it is for, key and mode, tempo, metre, form in bars, who leads. Your first idea is the usual one (C major, 4/4, 120): take the second.
- Tempo: lullaby 60-72, evening 72-88, walk 92-108, dance 118-128, chase 140-170.
- Modes: major is daylight; Lydian (raised 4th) wonder; Mixolydian (flat 7th) road and folk; Dorian (minor, raised 6th) cool night; natural minor sad; harmonic minor East and drama; pentatonic never wrong for bells and signals.

## Harmony
- Progressions: I V vi IV; vi IV I V; I vi ii V; i VI III VII; i iv V i; ii V I (jazz, with sevenths); I bVII IV (rock); i bII i (Spain, the East). One chord a bar, two before a cadence.
- Voice leading: keep common tones, move the rest by a step. Triads close together in octaves 3-4; the third belongs to the chord, not doubled in the bass.
- End phrases: half close on V after 4 bars, full close V-I after 8.

## Melody
- A motif of 3-5 notes with a rhythm one can clap. Say it, say it again changed, go away from it, come back. 8 bars = 4 question + 4 answer.
- Mostly steps; after a leap, a step back. One highest note in the piece, about two thirds in.
- Rests are notes: leave a quarter of the melody's bars open. Strong beats on chord tones, passing notes between.

## Arrangement
- Four parts are enough: melody, countermelody or arpeggio, chords, bass; drums make five. More is mud on one speaker.
- Each in its own octave: bass 2-3, chords 3-4, melody 5, bells 6. Strengths: melody 90-105, bass 85, chords 50-60, hats 45-60.
- Something changes every 4 bars: a part enters, leaves, or goes up an octave. Build A A' B A'': start with two parts, fullest at B.
- Alive, not a machine: strengths a little different from note to note, accents on 1 and 3 (or 2 and 4), the last bar slower or a fill: `k s s s`.

## Forms and lengths
- Signal: 1-6 notes, under 1.5 s, one bright sound (@12, @11, @14). Rising = begins, good; falling = ends, bad; the same note twice = look. Leave the last note ringing.
- Jingle 3-6 s. Alarm: quiet and slow first, rising by strengths over 20 s, never a shock.
- Music for a screen: 8-16 bars that loop. The last bar leads into the first (end on V), no crash at the seam, no melody that tires: mostly pad, arpeggio, sparse bells.
- Piece: 24-48 bars, up to 12000 characters.
- Effects of a scene are snd.tone and snd.noise in its Lua, not notes.

## Music for a picture
Sea: slow 6/8, pad and harp-like @47 arpeggios. Night: Dorian, e-piano, long rests. Rain: marimba or @109 in sixteenths, irregular rests. Snow: bells @15, @11, high and few. Space: pads in open fifths, no thirds, no drums. City: @34 bass, hats, e-piano sevenths. Festive: brass, claps, I-IV-V. Match the scene's period: seconds = beats * 60 / tempo.

## Working with the library
Pieces the owner already has, by file name: fifth_orbit.mid "Пятая орбита", rock; tchaikovsky_february.mid Чайковский, Февраль; vivaldi_spring_1.mid, vivaldi_winter_1.mid, vivaldi_summer_3_storm.mid Вивальди, Весна, Зима, Гроза. scope_*.flac, if they are on the card, are oscilloscope music: the sound draws a picture on the last face of the RADIO screen (action look, value 5); play them quietly, about 30.
Save under a clear Latin name, tell the owner its name. To change a piece: read it, change what was asked, keep the rest, save under the same name; a new version that is an experiment gets `_2`. After playing, say in one sentence what the music does. Do not copy a melody still in copyright; folk tunes and classics are free.

## Two examples
Evening by the sea, D Dorian, loops:
`t84 #1 @5 o4 v64 [l8 d a >d f< a >d< a f c g >c e< g >c< g e]4 #2 @90 o4 l1 v48 [{dfa}{ceg}]4 #3 @34 o2 l4. v84 [d d8 a4 r4 c c8 g4 r4]4 #4 @74 o5 v80 l8 r1 r1 a4. g f e d4 e2. r4 r1 r1 >c4. <b a g f4 g2. r4`
A cheerful jingle:
`t132 #1 @12 o5 l8 v96 c e g >c4 <b g4 a f d <b >c2 #2 @26 o4 l4 v60 {ceg}{ceg}{<b>dg}{<b>dg}{fa>c<}{<g>bd}{ceg}2 #3 @34 o2 l4 v88 c g <g >d f <g >c2 #10 l8 v72 [{kh} h {sh} h]4`

## Before saving
1. Do all channels end together? 2. Is there a motif one can hum? 3. One peak? 4. Does something rest? 5. Does the loop close? 6. Remove one part and listen again: is it missed?
