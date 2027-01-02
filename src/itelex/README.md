# itelex: NickoTel, telegrams between panels

A module of its own, put in by `-DITELEX_ENABLED` and one library, [NickoScope-Telex](https://github.com/NickoScope/NickoScope-Telex)
(private; the plan is its `docs/PANEL-LINK.md`). The environments `matrix-waveshare-rgb-agent-telex` and `-telex-fake` have it; every
other builds as before.

| File | What |
|---|---|
| `telex_call.*` | one telegram over one call, either way. No socket, no Arduino |
| `telex.cpp` | the sockets, the box, the screen TELEX, `/telex` and `/api/telex` |
| `telex.html` | the page; `telex_page.h` is made of it by `tools/claude_agent/gen_embed.py` |

**A call**, in the order the family's other stations keep (the 3615 TELEX service for the Minitel, `station.py`). The panel dials
the address its book has for a number, TCP port 134, and asks WHO ARE YOU. Another number in the answer: it rings off and sends
nothing. Then its own number and name, and the text. The called side counts back what stands on its screen (30 letters a second).
At the end the caller asks WHO ARE YOU again; the same number in the answer is the receipt.

| Word | Means |
|---|---|
| В ОЧЕРЕДИ | it will be dialled: at once, then after 5 s, 15 s, 1, 5 and 15 min |
| ДОСТАВЛЕНО | all of it was shown there and the right number has signed |
| БЕЗ КВИТАНЦИИ | all of it was shown, nobody signed. Not sent again by itself |
| НЕ ДОСТАВЛЕНО | six calls in vain, or another number answered |

- One call at a time; a second caller hears "occ" and calls again.
- Between our panels the code is MTK-2: Russian and Latin capitals, figures. To a plain i-Telex station Russian goes in Latin letters.
- A telegram broken off is kept with a mark; the whole one takes its place when it comes.
- The box holds 40. Unread ones and those on their way are never thrown out; the oldest of the others is.
- Nothing here waits: sockets do not block, and there is no task. Telegrams are in PSRAM and in `/telex/*.json`, a file each.
- At night a telegram is kept without a banner or a sound.
- The number that calls is not proved: i-Telex has no such thing. Keep the port inside the home network and the tailnet.
- Off until it has a number and a name. The address is an IPv4 number, not a name.

**Certificates** (`telex_auth.*`, `telex_crypto.*`; the scheme is NickoScope-Telex `docs/SUBSCRIBERS.md`). A panel that has its
papers (the root's public key, its own certificate from the owner's `tools/ca/ca.py`, its key) says so in its Version, `nk02`. Two
such panels show each other their certificates before the text and prove that they hold the keys; the level of the other side
(family, friends, strangers) is kept with each telegram. To one that claims `nk02` and cannot prove itself nothing is sent.

- A sender that is not proved has a `?` after its name; with papers on the panel, such a one and a stranger may send 200 letters
  and ten telegrams a day.
- **A copy of a panel** shows itself by its memory of the calls: a counter that has not grown, or a chain the other has never seen.
  The telegram is marked КОПИЯ?, a banner says so, `/telex` lists the number until the owner has looked into it (`trust`).
- The key is a file for now, and only a test build takes one (`AGENT_TEST_HOST`): a real panel is to keep its key in its chip.
  Without a key a panel behaves as before.
- Signing runs in a task of its own, 0.4 s on a twin; checking takes 15-35 ms.

**A talk** (a voice, and a picture if both have one) is agreed on the same line, only between two that have proved themselves,
and never by a stranger's level. НОВАЯ, an addressee, then ПОЗВОНИТЬ or ВИДЕОЗВОНОК. The called panel brings the screen by
itself and rings: a click answers, a turn refuses, forty seconds without either is a missed call, kept as a telegram. By night
nothing rings and no screen changes: it is a missed call at once, and the caller reads НЕ БЕСПОКОИТЬ. In a talk a click opens
and closes the microphone (one talks at a time), ОТБОЙ rings off. API: `call {to, video}`, `answer {yes}`, `hangup`.

Who does what in a talk:
- **The panel listens** (it has the loudspeaker and the screen): UDP 4211, a task of its own while the talk lasts. Each side
  tells the other where to send: its own address, or `mediaHost`, `mediaPort` of `set` when the owner knows better.
- **Its Sense sends** (it has the microphone and the camera): `xiao/pending/call.cpp`, not yet in its firmware. The panel tells it where to and the key
  (`lnk::TALK_SET`, every two seconds; without it the Sense stops).
- **Every call has a secret of its own**, reckoned while the two prove themselves (X25519, signed by both). The packets are
  sealed with a key from it (AES-256-GCM, `src/link/call_media.h`); the panel takes nothing that is open, of another key, or
  its own side's sent back. The key is never shown by the page; a twin's build alone gives it as `testKey`, for the bench.

**The Sense's firmware in this branch is the released one, untouched** (`xiao/src`, `xiao/dist/xiao.img`, 0.14.0, as in main). The
panel's build makes a new Sense firmware whenever its sources change, and the panel then offers it to its Sense by itself;
the module of a talk has never run on a Sense, so it waits in `xiao/pending` (how to try it: the README there), and what
the panel says to it is in `src/link/talk_proto.h`, not in `link_proto.h`. Until the owner has tried it on a Sense, a real
Sense does not say it can talk, and the screen says НЕТ МОДУЛЯ SENSE to one who opens the microphone.

The voice the panel hears goes out by the path of its speech (`soundTalkPut` in `src/sound`): it holds back a third of a
second, which suits a talk where one speaks at a time. On a twin this was seen as "speech sounding", not heard by ear.

The other side's picture (a JPEG of 128 x 64) takes the screen of a talk; the knob's two words stay under it.

**Nobody on the way can say a word for the two.** Invite, answer and "not in my book" carry eight bytes reckoned from the
secret of the call (`Call::seal8`); a packet of voice or picture is taken once: the panel remembers those of the last half
second, takes nothing older, and never again a sender's run that has been followed by a new one (`nkcall::Fresh`).

**The page** `/telex` has a part for a talk: call, video call, answer, refuse, ring off, and how it stands.

**The owner's rule** (microphone and camera open by a click of the knob on that panel, by nothing else): the page and the API
can call, answer and ring off; only the knob opens the microphone, and the camera is to send only while it is open.

**Not there yet:** the Sense's module is written, compiled once and parked; it has never run on a Sense and sends no
pictures: on the bench they come from a stand-in.

**Memory.** A talk costs the chip's own memory twice 4 KB for a while (its task; the signing task). With the module the
twins stand at 15 KB free, 6.5 KB at the lowest for the largest piece. The signing task waits up to three seconds for room. Without a Sense one can listen, not talk: the screen says НЕТ МОДУЛЯ SENSE.

**The knob on the screen NICKOTEL.** A click enters the box, a turn goes to another telegram, a click opens the row ЯЩИК, ЧИТАТЬ, ОТВЕТ, НОВАЯ, ВЫХОД.
ОТВЕТ and НОВАЯ send one of the ready phrases; own words are written on `/telex`.

**API.** `GET /api/telex`; `POST` with `op`: `set {number, name, on}`, `book {number, name, host, port}`, `forget {number}`,
`phrases {list}`, `send {to, text}`, `read|again|remove {id}`, `papers {root, cert, key}`, `revoked {list}`, `trust {number}`; these three take the agent's `pin`. A talk: `call {to, video}`, `answer {yes}`, `hangup`.

**Levels** (the owner's table, accepted on 30 December 2026; the library's docs/SUBSCRIBERS.md, 3). Family writes and calls
everybody. Friends and strangers reach only a panel that has them in its book: the called says so (packet 0x15) as soon as
the caller has proved itself, keeps nothing, and the caller ends НЕТ В ЕГО КНИГЕ and does not try again. Strangers and the
unproved: 200 letters, ten telegrams a day, no calls.

**Keys.** A panel's key is RSA-2048; a subscriber may as well hold a P-256 key (a telephone's Secure Enclave): `ca.py
device-key DIR --p256` for a twin. Tried: host cases, and two twins, one of each kind, telegrams and a talk.

**Without the module** (any env that does not say `ITELEX_ENABLED`) nothing of `src/itelex` is compiled and the library is not
asked for: `pio run -e matrix-waveshare-rgb-agent` must build, and did on 30 December 2026 after two files that were
compiled always had been fenced in. The module costs 74 KB of flash and 5.4 KB of static RAM.

**The stack.** `Call` and `Auth` are 10 KB and live in PSRAM; nothing of them may be copied onto a stack. The build says so
itself (`-Wstack-usage=2048`): a warning that names `src/itelex` is a fault. One such took a twin down on 30 December 2026.

**Checks:** `tools/itelex/check_itelex.py`, two stations in one program, and 21 cases of certificates with OpenSSL in the chip's place; `tools/itelex/twins.py A B`, two running panels; `tools/itelex/bench/call.py`, a talk between them with two stand-ins for the Sense.
