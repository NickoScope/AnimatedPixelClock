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

**The knob on the screen NICKOTEL.** A click enters the box, a turn goes to another telegram, a click opens the row ЯЩИК, ЧИТАТЬ, ОТВЕТ, НОВАЯ, ВЫХОД.
ОТВЕТ and НОВАЯ send one of the ready phrases; own words are written on `/telex`.

**API.** `GET /api/telex`; `POST` with `op`: `set {number, name, on}`, `book {number, name, host, port}`, `forget {number}`,
`phrases {list}`, `send {to, text}`, `read|again|remove {id}`, `papers {root, cert, key}`, `revoked {list}`, `trust {number}`; these three take the agent's `pin`.

**Checks:** `tools/itelex/check_itelex.py`, two stations in one program, and 21 cases of certificates with OpenSSL in the chip's place; `tools/itelex/twins.py A B`, two running panels.
