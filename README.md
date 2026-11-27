# reTerminal E1003 dashboard

ESPHome firmware for the Seeed reTerminal E1003 (10.3" e-paper, 1872 × 1404, 16 greys). It shows the time and date, outside weather, the on-board SHT4x indoor temperature and humidity, wind and air, live departures from two public transport stops, the next 24 hours, the next 4 days, rain for the next 2 hours and a Dutch word of the day.

The design handoff (screen, grid, type, colours, data mapping) is [design/dashboard-handoff.html](design/dashboard-handoff.html).

## Setup

1. Install ESPHome 2026.7 or later (the E1003 display driver needs it): `brew install esphome`.
2. Copy `secrets.example.yaml` to `secrets.yaml` and fill in Wi-Fi, latitude/longitude, the two passwords and your stops (see Departures).
3. First flash over USB-C: `esphome run reterminal-e1003.yaml --device /dev/cu.wchusbserial*`. Later updates can go over Wi-Fi: `esphome run reterminal-e1003.yaml`.

If Wi-Fi can't connect, the device opens a "reTerminal E1003 Setup" hotspot (password: `fallback_ap_password`) to enter another network.

## Behaviour

- The clock redraws every minute with the fast DU waveform, touching only the clock area.
- Departures are fetched every 2 minutes. The card counts down every minute and redraws with the GL16 waveform (greys, no flash) only when what it shows changes.
- Rain refreshes every 5 minutes (only the rain block redraws).
- Weather refreshes every 15 minutes with a full GC16 redraw, which also clears e-paper ghosting. The screen also fully redraws at midnight, which brings the next word of the day.
- Any of the three buttons fetches fresh data and redraws everything.

## Departures

The card lists the next four departures from two stops, sorted by time: filled line badges are the first stop, outlined badges the second. Vehicles that end their trip at the stop are left out. When both stops are on one route, a trip that calls at both (the same tram, say) is listed once, at the stop it reaches first, going by its stop order.

Each stop is one or more OVapi platform codes (`transit_stop_1`, `transit_stop_2` in `secrets.yaml`). A platform serves one direction, so pick the one you board from. To check a code, open `http://v0.ovapi.nl/tpc/<code>`: it shows the stop name and the lines and destinations leaving from it. GVB codes are `3000` followed by the 5-digit stop number; `http://v0.ovapi.nl/stopareacode` lists stop areas by name, though not every platform belongs to one.

The legend shows `transit_title` (the part both stop names share; may be empty) followed by `transit_label_1` and `transit_label_2`. Keep it short: the legend line is 507 px wide.

## Data sources

- Weather: [Open-Meteo](https://open-meteo.com/), free for non-commercial use, no key.
- Rain next 2 hours: Buienradar `raintext`. Free for non-commercial use; their terms ask for a "Buienradar.nl" credit where the data is shown.
- Departures: [OVapi](http://v0.ovapi.nl/), unofficial and free, no key, with live delays from the operators' feeds. Plain HTTP, because its HTTPS certificate doesn't match the host name. It can change or go offline without notice.
- Word of the day: 87 everyday Dutch words with an English meaning and an example, built into `dashboard.h`. Letters the fonts don't include need adding to the glyphs of `font_word`, `font_unit` and `font_label`.

## Icons

`icons/*.svg` are the source. The firmware uses the greyscale PNGs in `icons/png/`; regenerate them with `icons/render.sh` after editing an SVG.
