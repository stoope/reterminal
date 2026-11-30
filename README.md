# reTerminal E1003 dashboard

ESPHome firmware for the Seeed reTerminal E1003 (10.3" e-paper, 1872 × 1404, 16 greys). It shows the time and date, outside weather and humidity, the on-board SHT4x indoor temperature and humidity with 24-hour lines, live departures from up to three public transport stops, the next 24 hours, the next 7 days and rain for the next 2 hours.

The design handoff (screen, grid, type, colours, data mapping) is [design/dashboard-handoff.html](design/dashboard-handoff.html).

## Setup

1. Install ESPHome 2026.7 or later (the E1003 display driver needs it): `brew install esphome`.
2. Copy `secrets.example.yaml` to `secrets.yaml` and fill in Wi-Fi, latitude/longitude, the two passwords and your stops (see Departures).
3. First flash over USB-C: `esphome run reterminal-e1003.yaml --device /dev/cu.wchusbserial*`. Later updates can go over Wi-Fi: `esphome run reterminal-e1003.yaml`.

If Wi-Fi can't connect, the device opens a "reTerminal E1003 Setup" hotspot (password: `fallback_ap_password`) to enter another network.

## Behaviour

- The clock redraws every minute with the fast DU waveform, touching only the clock area.
- Departures are fetched every 2 minutes. The card counts down every minute and redraws with the GL16 waveform (greys, no flash) only when what it shows changes, its update time included.
- Rain refreshes every 5 minutes (only the rain block redraws).
- The Inside row's 24-hour lines use a sample every 10 minutes, kept in memory, so they start again after a restart.
- Weather refreshes every 15 minutes with a full GC16 redraw, which also clears e-paper ghosting. The screen also fully redraws at midnight.
- Next 7 days, Rain next 2 hours and Departures show on their title row when their data last updated successfully: "Updated 16:34", with the weekday if that was on an earlier day. The Next 7 days time also covers Next 24 hours and Outside now, which come from the same weather request. Failed fetches don't change it. When the last successful update is more than 40 minutes old for the weather, 12 for rain or 5 for departures, the label turns into a black pill.
- Any of the three buttons fetches fresh data and redraws everything.

## Departures

The card, three rows tall, lists the next eleven departures from up to three stops, sorted by time, with the stop's name under each destination. Line badges also mark the stop: white on black for the first, outlined for the second, light grey for the third. Vehicles that end their trip at the stop are left out. When stops are on one route, a trip that calls at several (the same tram, say) is listed once, at the stop it reaches first, going by its stop order.

Each stop is one or more OVapi platform codes (`transit_stop_1` to `transit_stop_3` in `secrets.yaml`; leave a stop `""` if you need fewer). A platform serves one direction, so pick the one you board from. To check a code, open `http://v0.ovapi.nl/tpc/<code>`: it shows the stop name and the lines and destinations leaving from it. GVB codes are `3000` followed by the 5-digit stop number; `http://v0.ovapi.nl/stopareacode` lists stop areas by name, though not every platform belongs to one.

The names under the destinations are `transit_name_1` to `transit_name_3`.

## Data sources

- Weather: [Open-Meteo](https://open-meteo.com/), free for non-commercial use, no key.
- Rain next 2 hours: Buienradar `raintext`. Free for non-commercial use; their terms ask for a "Buienradar.nl" credit where the data is shown.
- Departures: [OVapi](http://v0.ovapi.nl/), unofficial and free, no key, with live delays from the operators' feeds. Plain HTTP, because its HTTPS certificate doesn't match the host name. It can change or go offline without notice.

## Icons

`icons/*.svg` are the source. The firmware uses the greyscale PNGs in `icons/png/`; regenerate them with `icons/render.sh` after editing an SVG.
