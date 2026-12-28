# Yacht Radar

The vessels in six ports of the Riviera, by AIS: Monaco, Villefranche, Nice, Antibes, Cannes, St Tropez. Left 64x64 is the plot
over a chart of the port, right 64x64 the vessel table. The visual design is NickoScope32's fx34 (H743 v46.78.0): fx34 floats a
badge over each hull as the sweep crosses it, 128x64 has no room for that, so the badges are a standing table on the right.

## The knob

A click goes in, a turn changes the port; a second click, and a turn changes which vessels are shown (`kKinds`: all, yachts, from
24 m, from 60 m, sail, passenger, cargo, military, police, rescue, work, fishing, under way); the third comes out. Both are kept over
a restart (`/yr_port`). The table walks by itself. The kind is the type a vessel gives of itself, and its length: of 608 vessels on
2026-12-28, 579 were pleasure and sailing craft, 261 motor yachts from 24 m, not one police or navy.
The portal and the agent ("YACHTS MONACO mega") choose them too; what the table is sorted by is the portal's.

## Where the vessels come from

[Pelyr](https://pelyr.com)'s HTTPS API, `GET /v1/vessels?bbox=`, with the owner's own free key (begins with `pk_`, typed in the
portal, NVS `yr/ais`, never shown again). Non-commercial use, two questions a minute, and Pelyr has to be named. The panel asks
about the port on the screen every 32 s, only while the page is up, through the network broker (`NB_SHIPS`, 128 KB of PSRAM):
no connection that stays, no task, no stack. A port only passed by the knob is not asked about, and a third one within a minute
shows the seconds until it may be. Between two answers a vessel goes on by its course and speed. Measured 2026-12-28:
36 (Nice) to 171 (Antibes) vessels, 450 B each, nearly all with a name and a length; half the positions younger than 3 minutes.
The panel keeps all of a port, 250 at the most.

Until 2.24.0 it was a websocket to aisstream.io. That service ends on 2026-12-31 and had given nothing for Cannes since
2 October; its key, if one is still there, is not sent to Pelyr.

## The charts are baked, not drawn

Sea coloured by its depth, land by its height with the sun in the north-west, the shore on top. None of it changes, so none of it
runs on the panel: `tools/yr_ports.py` makes `ports.h`, 8 KB of flash a port, out of `tools/yr_data/<port>.json` (OpenStreetMap's
shore, EU-DEM, SRTM, GEBCO; `yr_ports.py fetch` gets them anew). To add a port: a line in `PORTS`, `fetch`, run it, and the
name in `PANEL.md` and `agent.cpp`. The map is held dim on purpose: the vessels must be the brightest thing on the page, and a
bright 64x64 fill is real current.
