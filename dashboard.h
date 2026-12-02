#pragma once
// Dashboard screen for the reTerminal E1003 (1872 x 1404, 16 grey levels).
// Layout follows the "01 · Dashboard" design: a 12-column grid with 32 px
// margins and gutters. Data parsing for Open-Meteo, Buienradar and OVapi
// lives here too, so the YAML only wires hardware and scheduling.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "esphome/components/display/display.h"
#include "esphome/components/font/font.h"
#include "esphome/components/json/json_util.h"
#include "esphome/core/color.h"
#include "esphome/core/log.h"
#include "esphome/core/time.h"

namespace dash {

using esphome::Color;
using esphome::display::BaseFont;
using esphome::display::BaseImage;
using esphome::display::Display;
using esphome::display::TextAlign;

static const char *const TAG = "dash";

// ---------------------------------------------------------------------------
// Colours: exact panel grey steps (multiples of 0x11).
inline Color grey(uint8_t v) { return Color(v, v, v, 0xFF); }
inline const Color BLACK = grey(0x00);
inline const Color WHITE = grey(0xFF);
inline const Color G44 = grey(0x44);
inline const Color G55 = grey(0x55);
inline const Color G99 = grey(0x99);
inline const Color GBB = grey(0xBB);

// ---------------------------------------------------------------------------
// Grid: 12 columns, 32 px margin and gutter.
constexpr int PAD = 32;
constexpr int GUTTER = 32;
constexpr float COLUMN = (1872 - 2 * PAD - 11 * GUTTER) / 12.0f;  // 121.33 px
inline int col_x(int column) { return PAD + static_cast<int>(lroundf(column * (COLUMN + GUTTER))); }
inline int span_w(int columns) { return static_cast<int>(lroundf(columns * COLUMN + (columns - 1) * GUTTER)); }

constexpr int ROW1_Y = 32, ROW1_H = 424;      // date and clock, outside now
constexpr int INSIDE_Y = 488, INSIDE_H = 94;  // inside row
constexpr int DAYS_Y = 614, DAYS_H = 160;     // next 7 days
constexpr int HOURS_Y = 806, HOURS_H = 284;   // next 24 hours
constexpr int RAIN_Y = 1122, RAIN_H = 250;    // rain next 2 hours
constexpr int ROW2_Y = INSIDE_Y;              // departures, right column, from here to the bottom

// ---------------------------------------------------------------------------
// State filled by the HTTP responses.
enum Icon : uint8_t {
  ICON_SUN,
  ICON_MOON,
  ICON_PARTLY_DAY,
  ICON_PARTLY_NIGHT,
  ICON_CLOUD,
  ICON_FOG,
  ICON_DRIZZLE,
  ICON_RAIN,
  ICON_SNOW,
  ICON_THUNDER,
  ICON_COUNT,
};

struct Hour {
  char time[6]{};
  float temp{NAN};
  Icon icon{ICON_CLOUD};
};

struct Day {
  int weekday{0};  // 0 = Sunday
  float t_max{NAN};
  float t_min{NAN};
  int code{3};
};

struct Weather {
  bool valid{false};
  time_t updated{0};  // last successful update (UTC epoch), 0 until the first
  float temp{NAN}, feels{NAN};
  int humidity{0}, code{3};
  bool is_day{true};
  float today_max{NAN}, today_min{NAN};
  char sunrise[6]{}, sunset[6]{};
  Hour hours[8];
  int hour_count{0};
  Day days[7];
  int day_count{0};
};

struct Rain {
  bool valid{false};
  time_t updated{0};  // when the newest frame arrived (UTC epoch), 0 until the first
  uint32_t frame{0};  // counts new frames; the block redraws for each
  std::vector<float> mm_per_hour;
  std::vector<std::string> times;
};

// One departure from either stop. Times are absolute, so the minutes shown can
// count down every minute between fetches.
struct Departure {
  char line[8]{};
  char dest[52]{};
  time_t when{0};
  uint8_t stop{0};  // 0 = first stop (filled badge), 1 = second stop (outlined badge)
};

struct Transit {
  bool valid{false};  // at least one successful fetch
  time_t updated{0};  // last successful update (UTC epoch), 0 until the first
  Departure deps[16];
  int count{0};
};

// Inside climate for the 24-hour lines: one sample every 10 minutes, kept in a
// ring buffer. It starts empty after a restart.
constexpr int HISTORY_LEN = 144;
struct History {
  float temp[HISTORY_LEN];
  float hum[HISTORY_LEN];
  int count{0};  // samples stored
  int next{0};   // slot for the next sample
};

// What a display update redraws. Only the drawn area is refreshed on the
// panel, so the clock tick and the departures, Inside and rain redraws leave
// the rest untouched.
enum class Region : uint8_t { FULL, CLOCK, RAIN, TRANSIT, INSIDE };

struct State {
  Weather weather;
  Rain rain;
  Transit transit;
  std::string transit_drawn;  // what the departures card shows now, see transit_signature()
  std::string inside_drawn;   // the same for the Inside row
  std::string rain_drawn;     // and the rain block
  History history;
  Region region{Region::FULL};  // what the next display update draws
  bool region_pending{false};   // set until the display lambda has drawn it
  uint8_t queue{0};             // regions waiting for their turn, a bit each
};

inline State state;

// Redraw queue, drained by the YAML "redraw" script. The panel keeps only one
// waiting update, and a newer request replaces it, so regions wait here and go
// to the panel one at a time. A full redraw covers all the others.
inline uint8_t region_bit(Region r) { return 1u << static_cast<uint8_t>(r); }

inline void request(Region r) {
  if (r == Region::FULL)
    state.queue = 0;
  else if (state.queue & region_bit(Region::FULL))
    return;
  state.queue |= region_bit(r);
}

inline bool queued() { return state.queue != 0; }

// Hands the next waiting region to the display lambda: a full redraw first,
// then the clock, departures, Inside and rain.
inline void take_next() {
  for (Region r : {Region::FULL, Region::CLOCK, Region::TRANSIT, Region::INSIDE, Region::RAIN}) {
    if (state.queue & region_bit(r)) {
      state.queue &= ~region_bit(r);
      state.region = r;
      state.region_pending = true;
      return;
    }
  }
}

inline void record_inside(float temp, float humidity) {
  if (std::isnan(temp) || std::isnan(humidity))
    return;
  History &h = state.history;
  h.temp[h.next] = temp;
  h.hum[h.next] = humidity;
  h.next = (h.next + 1) % HISTORY_LEN;
  if (h.count < HISTORY_LEN)
    h.count++;
}

inline bool history_empty() { return state.history.count == 0; }

// The i-th oldest stored sample of values (state.history.temp or .hum).
inline float history_at(const float *values, int i) {
  const History &h = state.history;
  return values[(h.next - h.count + i + 2 * HISTORY_LEN) % HISTORY_LEN];
}

struct Assets {
  esphome::font::Font *clock;  // glyph metrics are needed to place the colon
  BaseFont *date, *temp_big, *title, *cond, *body, *sun, *inside, *label, *hour, *hour_temp,
      *day_lo, *rain_bold, *stop, *minutes, *minutes_unit, *dest;
  BaseImage *icon_now[ICON_COUNT];   // outside now: 168 px icons trimmed to their ink
  BaseImage *icon_hour[ICON_COUNT];  // 80 px, next 24 hours
  BaseImage *icon_day[ICON_COUNT];   // 52 px, next 7 days
  BaseImage *sunrise, *sunset;
  const char *transit_names[3];  // per stop, shown under each destination
};

// ---------------------------------------------------------------------------
// Weather helpers.
inline Icon icon_for(int code, bool day) {
  switch (code) {
    case 0:
    case 1:
      return day ? ICON_SUN : ICON_MOON;
    case 2:
      return day ? ICON_PARTLY_DAY : ICON_PARTLY_NIGHT;
    case 45:
    case 48:
      return ICON_FOG;
    case 51:
    case 53:
    case 55:
    case 56:
    case 57:
      return ICON_DRIZZLE;
    case 61:
    case 63:
    case 65:
    case 66:
    case 67:
    case 80:
    case 81:
    case 82:
      return ICON_RAIN;
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
      return ICON_SNOW;
    case 95:
    case 96:
    case 99:
      return ICON_THUNDER;
    default:
      return ICON_CLOUD;
  }
}

inline const char *condition_text(int code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mainly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45:
    case 48: return "Fog";
    case 51: return "Light drizzle";
    case 53: return "Drizzle";
    case 55: return "Heavy drizzle";
    case 56:
    case 57: return "Freezing drizzle";
    case 61: return "Light rain";
    case 63: return "Rain";
    case 65: return "Heavy rain";
    case 66:
    case 67: return "Freezing rain";
    case 71: return "Light snow";
    case 73: return "Snow";
    case 75: return "Heavy snow";
    case 77: return "Snow grains";
    case 80: return "Light showers";
    case 81: return "Showers";
    case 82: return "Heavy showers";
    case 85:
    case 86: return "Snow showers";
    case 95: return "Thunderstorm";
    case 96:
    case 99: return "Thunder and hail";
    default: return "Cloudy";
  }
}

// Day of week for a Gregorian date, 0 = Sunday.
inline int weekday(int y, int m, int d) {
  static const int T[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3)
    y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + T[m - 1] + d) % 7;
}

// Temperature with a true minus sign; "−0" is shown as "0".
inline std::string temp_text(float t, bool one_decimal = false) {
  if (std::isnan(t))
    return "—";
  char buf[16];
  float r = one_decimal ? roundf(t * 10) / 10 : roundf(t);
  bool negative = r < 0 && fabsf(r) > 0.0f;
  if (one_decimal)
    snprintf(buf, sizeof(buf), "%s%.1f°", negative ? "−" : "", fabsf(r));
  else
    snprintf(buf, sizeof(buf), "%s%d°", negative ? "−" : "", static_cast<int>(fabsf(r)));
  return buf;
}

inline void copy_hhmm(char *out, const char *iso) {
  // "2026-11-26T17:00" -> "17:00"
  if (iso != nullptr && strlen(iso) >= 16) {
    memcpy(out, iso + 11, 5);
    out[5] = '\0';
  } else {
    strcpy(out, "--:--");
  }
}

// ---------------------------------------------------------------------------
// Parsers. Each returns true when the response held usable data.
inline bool parse_open_meteo(const std::string &body) {
  return esphome::json::parse_json(body, [](JsonObject root) -> bool {
    JsonObject cur = root["current"];
    if (cur.isNull())
      return false;
    Weather w;
    w.temp = cur["temperature_2m"] | NAN;
    w.feels = cur["apparent_temperature"] | NAN;
    w.humidity = cur["relative_humidity_2m"] | 0;
    w.code = cur["weather_code"] | 3;
    w.is_day = (cur["is_day"] | 1) == 1;

    JsonObject hourly = root["hourly"];
    JsonArray h_time = hourly["time"];
    JsonArray h_temp = hourly["temperature_2m"];
    JsonArray h_code = hourly["weather_code"];
    JsonArray h_day = hourly["is_day"];
    // The hourly list starts at the current hour; show every 3 hours from the next one.
    for (size_t i = 1; i < h_time.size() && w.hour_count < 8; i += 3) {
      Hour &h = w.hours[w.hour_count++];
      copy_hhmm(h.time, h_time[i] | "");
      h.temp = h_temp[i] | NAN;
      h.icon = icon_for(h_code[i] | 3, (h_day[i] | 1) == 1);
    }

    JsonObject daily = root["daily"];
    JsonArray d_time = daily["time"];
    JsonArray d_code = daily["weather_code"];
    JsonArray d_max = daily["temperature_2m_max"];
    JsonArray d_min = daily["temperature_2m_min"];
    if (d_time.size() > 0) {
      w.today_max = d_max[0] | NAN;
      w.today_min = d_min[0] | NAN;
      copy_hhmm(w.sunrise, daily["sunrise"][0] | "");
      copy_hhmm(w.sunset, daily["sunset"][0] | "");
    }
    for (size_t i = 1; i < d_time.size() && w.day_count < 7; i++) {
      Day &d = w.days[w.day_count++];
      int y = 0, m = 0, dd = 0;
      sscanf(d_time[i] | "", "%d-%d-%d", &y, &m, &dd);
      d.weekday = (y > 0 && m > 0 && dd > 0) ? weekday(y, m, dd) : 0;
      d.code = d_code[i] | 3;
      d.t_max = d_max[i] | NAN;
      d.t_min = d_min[i] | NAN;
    }
    w.valid = !std::isnan(w.temp);
    if (w.valid) {
      w.updated = ::time(nullptr);
      state.weather = w;
    }
    return w.valid;
  });
}

// OVapi /tpc/<codes>: one object per platform code with its "Passes".
// stops[i] holds the platform codes of stop i (comma-separated, or empty). A
// trip that calls at several of the stops (same pass key) is listed only at
// the stop it reaches first, going by its stop order on that trip.
inline bool parse_ovapi(const std::string &body, const char *const *stops, int stop_count) {
  return esphome::json::parse_json(body, [stops, stop_count](JsonObject root) -> bool {
    struct Pass {
      std::string trip;
      int order;
      bool boardable;
      Departure dep;
    };
    std::vector<Pass> passes;
    int platforms = 0;
    for (JsonPair platform : root) {
      platforms++;
      int stop = -1;
      for (int i = 0; i < stop_count && stop < 0; i++) {
        if (stops[i] != nullptr && stops[i][0] != '\0' && strstr(stops[i], platform.key().c_str()) != nullptr)
          stop = i;
      }
      if (stop < 0)
        continue;
      JsonObject platform_passes = platform.value()["Passes"];
      for (JsonPair pass : platform_passes) {
        JsonObject p = pass.value();
        const char *status = p["TripStopStatus"] | "";
        if (strcmp(status, "CANCEL") == 0)  // the stop isn't served on this trip
          continue;
        // OVapi times are local (Europe/Amsterdam) without an offset. ESPHome no
        // longer sets the C library's TZ, so mktime() would read them as UTC;
        // convert with ESPHome's own time zone instead.
        int year, month, day, hour, minute, second;
        if (sscanf(p["ExpectedDepartureTime"] | "", "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute,
                   &second) != 6)
          continue;
        esphome::ESPTime t{};
        t.year = year;
        t.month = month;
        t.day_of_month = day;
        t.hour = hour;
        t.minute = minute;
        t.second = second;
        t.recalc_timestamp_local();
        if (t.timestamp == -1)
          continue;
        Pass x;
        x.trip = pass.key().c_str();
        x.order = p["UserStopOrderNumber"] | 0;
        // A vehicle ending its trip here can't be boarded and a passed one has
        // gone, but both still tell which stop the trip reaches first.
        x.boardable = strcmp(p["JourneyStopType"] | "", "LAST") != 0 && strcmp(status, "PASSED") != 0;
        x.dep.when = t.timestamp;
        x.dep.stop = stop;
        strncpy(x.dep.line, p["LinePublicNumber"] | "?", sizeof(x.dep.line) - 1);
        strncpy(x.dep.dest, p["DestinationName50"] | "", sizeof(x.dep.dest) - 1);
        passes.push_back(x);
      }
    }
    if (platforms == 0)
      return false;
    std::vector<Departure> list;
    int repeats = 0;
    for (const Pass &x : passes) {
      if (!x.boardable)
        continue;
      bool first = true;
      for (const Pass &o : passes) {
        if (&o == &x || o.trip != x.trip)
          continue;
        if (o.order > 0 && x.order > 0 ? o.order < x.order : o.dep.when < x.dep.when) {
          first = false;
          break;
        }
      }
      if (first)
        list.push_back(x.dep);
      else
        repeats++;
    }
    std::sort(list.begin(), list.end(), [](const Departure &a, const Departure &b) { return a.when < b.when; });
    Transit t;
    t.valid = true;
    t.updated = ::time(nullptr);
    for (const Departure &d : list) {
      if (t.count == 16)
        break;
      t.deps[t.count++] = d;
    }
    state.transit = t;
    if (t.count > 0) {
      const long in_s = static_cast<long>(t.deps[0].when - ::time(nullptr));
      ESP_LOGI(TAG, "Departures: %d from %d platforms (%d repeats hidden); first %s to %s in %ld min %ld s",
               t.count, platforms, repeats, t.deps[0].line, t.deps[0].dest, in_s / 60, in_s % 60);
    } else {
      ESP_LOGI(TAG, "Departures: none from %d platforms", platforms);
    }
    return true;
  });
}

inline bool parse_buienradar(const std::string &body) {
  // Lines of "VVV|HH:MM": 0 = dry, 255 = heavy; mm/h = 10^((V - 109) / 32).
  std::vector<float> rain;
  std::vector<std::string> times;
  size_t pos = 0;
  while (pos < body.size()) {
    size_t end = body.find('\n', pos);
    if (end == std::string::npos)
      end = body.size();
    std::string line = body.substr(pos, end - pos);
    pos = end + 1;
    size_t bar = line.find('|');
    if (bar == std::string::npos || bar + 6 > line.size())
      continue;
    int value = atoi(line.substr(0, bar).c_str());
    rain.push_back(value <= 0 ? 0.0f : powf(10.0f, (value - 109) / 32.0f));
    times.push_back(line.substr(bar + 1, 5));
  }
  if (rain.empty())
    return false;
  // Buienradar makes a new frame every 5 minutes. Fetching the same one again
  // isn't an update, so the label keeps the time the frame arrived.
  if (state.rain.valid && rain == state.rain.mm_per_hour && times == state.rain.times)
    return true;
  state.rain.valid = true;
  state.rain.updated = ::time(nullptr);
  state.rain.frame++;
  state.rain.mm_per_hour = rain;
  state.rain.times = times;
  return true;
}

// ---------------------------------------------------------------------------
// Drawing helpers.
inline int text_width(Display &it, BaseFont *font, const char *text) {
  int x1, y1, w, h;
  it.get_text_bounds(0, 0, text, font, TextAlign::TOP_LEFT, &x1, &y1, &w, &h);
  return w;
}

inline int utf8_length(unsigned char lead) {
  if (lead < 0x80)
    return 1;
  if ((lead & 0xE0) == 0xC0)
    return 2;
  if ((lead & 0xF0) == 0xE0)
    return 3;
  return 4;
}

// Prints text one character at a time with extra tracking (letter-spacing).
inline int print_tracked(Display &it, int x, int baseline, BaseFont *font, Color color, Color background,
                         const char *text, float tracking) {
  char glyph[5];
  float cursor = x;
  for (const char *p = text; *p;) {
    int len = utf8_length(static_cast<unsigned char>(*p));
    memcpy(glyph, p, len);
    glyph[len] = '\0';
    it.print(static_cast<int>(lroundf(cursor)), baseline, font, color, TextAlign::BASELINE_LEFT, glyph, background);
    cursor += text_width(it, font, glyph) + tracking;
    p += len;
  }
  return static_cast<int>(lroundf(cursor - tracking)) - x;
}

inline int tracked_width(Display &it, BaseFont *font, const char *text, float tracking) {
  char glyph[5];
  float width = 0;
  int count = 0;
  for (const char *p = text; *p;) {
    int len = utf8_length(static_cast<unsigned char>(*p));
    memcpy(glyph, p, len);
    glyph[len] = '\0';
    width += text_width(it, font, glyph);
    count++;
    p += len;
  }
  return static_cast<int>(lroundf(width + tracking * std::max(0, count - 1)));
}

// A big tracked temperature: the digits keep their tracking and the degree sign
// gets degree_gap px instead, so it doesn't read as part of the number.
// Returns the drawn width.
inline int print_temperature(Display &it, int x, int baseline, BaseFont *font, const std::string &text,
                             float tracking, int degree_gap) {
  const size_t degree = text.rfind("°");
  if (degree == std::string::npos)
    return print_tracked(it, x, baseline, font, BLACK, WHITE, text.c_str(), tracking);
  const int digits_w = print_tracked(it, x, baseline, font, BLACK, WHITE, text.substr(0, degree).c_str(), tracking);
  const int dx = x + digits_w + degree_gap;
  it.print(dx, baseline, font, BLACK, TextAlign::BASELINE_LEFT, "°", WHITE);
  return dx + text_width(it, font, "°") - x;
}

inline int temperature_width(Display &it, BaseFont *font, const std::string &text, float tracking, int degree_gap) {
  const size_t degree = text.rfind("°");
  if (degree == std::string::npos)
    return tracked_width(it, font, text.c_str(), tracking);
  return tracked_width(it, font, text.substr(0, degree).c_str(), tracking) + degree_gap + text_width(it, font, "°");
}

// Card titles: 28 px bold capitals with 0.12 em tracking.
inline void title(Display &it, const Assets &a, int x, int baseline, const char *text, Color color = BLACK,
                  Color background = WHITE) {
  print_tracked(it, x, baseline, a.title, color, background, text, 3.36f);
}

inline void fill_round_rect(Display &it, int x, int y, int w, int h, int r, Color color) {
  it.filled_rectangle(x + r, y, w - 2 * r, h, color);
  it.filled_rectangle(x, y + r, r, h - 2 * r, color);
  it.filled_rectangle(x + w - r, y + r, r, h - 2 * r, color);
  it.filled_circle(x + r, y + r, r, color);
  it.filled_circle(x + w - r - 1, y + r, r, color);
  it.filled_circle(x + r, y + h - r - 1, r, color);
  it.filled_circle(x + w - r - 1, y + h - r - 1, r, color);
}

// Card outline: 5 px black border with 32 px corners. Only the border is drawn
// (the area underneath is already white), which keeps full redraws fast.
inline void card(Display &it, int x, int y, int w, int h) {
  constexpr int R = 32, B = 5;
  it.filled_rectangle(x + R, y, w - 2 * R, B, BLACK);
  it.filled_rectangle(x + R, y + h - B, w - 2 * R, B, BLACK);
  it.filled_rectangle(x, y + R, B, h - 2 * R, BLACK);
  it.filled_rectangle(x + w - B, y + R, B, h - 2 * R, BLACK);
  for (int right = 0; right < 2; right++) {
    for (int bottom = 0; bottom < 2; bottom++) {
      const int cx = right ? x + w - R - 1 : x + R;
      const int cy = bottom ? y + h - R - 1 : y + R;
      it.start_clipping(esphome::display::Rect(right ? x + w - R : x, bottom ? y + h - R : y, R, R));
      it.filled_circle(cx, cy, R, BLACK);
      it.filled_circle(cx, cy, R - B, WHITE);
      it.end_clipping();
    }
  }
}

inline void thick_line(Display &it, int x0, int y0, int x1, int y1, Color color) {
  for (int d = -2; d <= 1; d++) {
    it.line(x0, y0 + d, x1, y1 + d, color);
    it.line(x0 + d, y0, x1 + d, y1, color);
  }
}

inline void dashed_hline(Display &it, int x0, int x1, int y, Color color) {
  for (int x = x0; x < x1; x += 18)
    it.filled_rectangle(x, y - 1, std::min(8, x1 - x), 2, color);
}

// Text cut to max_w with a trailing ellipsis, the way CSS text-overflow does.
inline std::string fit_text(Display &it, BaseFont *font, const char *text, int max_w) {
  if (text_width(it, font, text) <= max_w)
    return text;
  std::string s = text;
  while (!s.empty()) {
    size_t cut = s.size() - 1;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
      cut--;
    s.erase(cut);
    while (!s.empty() && s.back() == ' ')
      s.pop_back();
    std::string candidate = s + "…";
    if (text_width(it, font, candidate.c_str()) <= max_w)
      return candidate;
  }
  return "…";
}

// ---------------------------------------------------------------------------
// Update labels: when a card's data last updated successfully; failed fetches
// don't change it. Once that update is older than the card's max age (seconds)
// the label turns into a black pill. Each age falls between two and three
// updates, so one missed update doesn't trip it.
constexpr int WEATHER_MAX_AGE = 40 * 60;  // Open-Meteo, fetched every 15 minutes
constexpr int RAIN_MAX_AGE = 12 * 60;     // Buienradar, a new frame every 5 minutes
constexpr int TRANSIT_MAX_AGE = 150;      // OVapi, fetched every minute

inline const char *const SHORT_DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// "Updated 16:34", or "Updated Wed 22:10" when it was on an earlier day. Returns
// false (no label) before the first update or while the clock isn't set.
inline bool updated_label(time_t updated, const esphome::ESPTime &now, int max_age, char *out, size_t size,
                          bool *stale) {
  if (updated == 0 || !now.is_valid())
    return false;
  const esphome::ESPTime t = esphome::ESPTime::from_epoch_local(updated);
  if (!t.is_valid())
    return false;
  if (t.year == now.year && t.day_of_year == now.day_of_year)
    snprintf(out, size, "Updated %02d:%02d", t.hour, t.minute);
  else
    snprintf(out, size, "Updated %s %02d:%02d", SHORT_DAYS[(t.day_of_week + 6) % 7], t.hour, t.minute);
  *stale = now.timestamp - updated > max_age;
  return true;
}

// The label on a card's title row, right-aligned to its text edge: 24 px grey,
// or white on a black pill (34 px high, 10 px corners, 12 px side padding) once
// it's past max_age.
inline void draw_updated(Display &it, const Assets &a, int right, int baseline, time_t updated,
                         const esphome::ESPTime &now, int max_age) {
  char text[32];
  bool stale = false;
  if (!updated_label(updated, now, max_age, text, sizeof(text), &stale))
    return;
  if (!stale) {
    it.print(right, baseline, a.label, G55, TextAlign::BASELINE_RIGHT, text, WHITE);
    return;
  }
  const int w = text_width(it, a.label, text) + 24;
  fill_round_rect(it, right - w, baseline - 25, w, 34, 10, BLACK);
  it.print(right - 12, baseline, a.label, WHITE, TextAlign::BASELINE_RIGHT, text, BLACK);
}

// The label as part of a block's signature, so the block redraws when its
// label changes: "|Updated 16:34", "|stale Updated 16:34" past max_age, or
// nothing before the first update.
inline std::string label_signature(time_t updated, const esphome::ESPTime &now, int max_age) {
  char label[32];
  bool stale = false;
  if (!updated_label(updated, now, max_age, label, sizeof(label), &stale))
    return "";
  return std::string(stale ? "|stale " : "|") + label;
}

// ---------------------------------------------------------------------------
// Blocks.
inline void draw_clock(Display &it, const Assets &a, const esphome::ESPTime &now) {
  // Digits sit in fixed cells (widest digit advance with -0.05 em tracking),
  // each centred by its ink. The colon goes midway between the ink of the digits
  // beside it, raised to their vertical centre (Inter places it for lowercase).
  using esphome::font::Glyph;
  esphome::font::Font *font = a.clock;
  const int x0 = 22, baseline = 451, tracking = -22;
  static int cell = 0, colon_slot = 0, colon_raise = 0;
  if (cell == 0) {
    for (char d = '0'; d <= '9'; d++) {
      if (const Glyph *g = font->find_glyph(static_cast<uint32_t>(d)))
        cell = std::max(cell, g->advance);
    }
    cell += tracking;
    const Glyph *colon = font->find_glyph(':');
    const Glyph *zero = font->find_glyph('0');
    colon_slot = colon != nullptr ? colon->advance + tracking : cell / 2;
    if (colon != nullptr && zero != nullptr)
      colon_raise = (colon->offset_y + colon->height / 2) - (zero->offset_y + zero->height / 2);
  }

  char text[8];
  if (now.is_valid())
    snprintf(text, sizeof(text), "%02d:%02d", now.hour, now.minute);
  else
    strcpy(text, "--:--");
  const char digits[4] = {text[0], text[1], text[3], text[4]};
  const int centres[4] = {x0 + cell / 2, x0 + cell + cell / 2, x0 + 2 * cell + colon_slot + cell / 2,
                          x0 + 3 * cell + colon_slot + cell / 2};
  int hours_right = centres[1], minutes_left = centres[2];
  for (int i = 0; i < 4; i++) {
    const Glyph *g = font->find_glyph(static_cast<uint32_t>(static_cast<uint8_t>(digits[i])));
    if (g == nullptr)
      continue;
    const int ink_left = centres[i] - g->width / 2;
    const char s[2] = {digits[i], '\0'};
    it.print(ink_left - g->offset_x, baseline, font, BLACK, TextAlign::BASELINE_LEFT, s, WHITE);
    if (i == 1)
      hours_right = ink_left + g->width;
    if (i == 2)
      minutes_left = ink_left;
  }
  if (const Glyph *colon = font->find_glyph(':')) {
    const int centre = (hours_right + minutes_left) / 2;
    it.print(centre - colon->width / 2 - colon->offset_x, baseline - colon_raise, font, BLACK,
             TextAlign::BASELINE_LEFT, ":", WHITE);
  }
}

inline void draw_date(Display &it, const Assets &a, const esphome::ESPTime &now) {
  static const char *const DAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char *const MONTHS[] = {"January", "February", "March",     "April",   "May",      "June",
                                       "July",    "August",   "September", "October", "November", "December"};
  char text[48];
  if (now.is_valid())
    snprintf(text, sizeof(text), "%s %d %s", DAYS[(now.day_of_week + 6) % 7], now.day_of_month,
             MONTHS[(now.month + 11) % 12]);
  else
    strcpy(text, "—");
  it.print(32, 85, a.date, BLACK, TextAlign::BASELINE_LEFT, text, WHITE);
}

inline void draw_outside(Display &it, const Assets &a) {
  const Weather &w = state.weather;
  const int x = col_x(8), width = span_w(4);
  card(it, x, ROW1_Y, width, ROW1_H);
  const int left = x + 41, right = x + width - 41;
  title(it, a, left, 92, "OUTSIDE NOW");
  if (w.valid) {
    char humidity[20];
    snprintf(humidity, sizeof(humidity), "Humidity %d%%", w.humidity);
    it.print(right, 92, a.sun, BLACK, TextAlign::BASELINE_RIGHT, humidity, WHITE);
  }

  // -0.04 em tracking; the degree sign gets 0.06 em more (-7.2 + 10.8 px).
  print_temperature(it, left, 256, a.temp_big, temp_text(w.temp), -7.2f, 4);
  if (w.valid) {
    // Ink-trimmed icon: right edge on the text column, centred on the temperature row.
    BaseImage *icon = a.icon_now[icon_for(w.code, w.is_day)];
    it.image(right - icon->get_width(), 191 - icon->get_height() / 2, icon);
    it.print(left, 318, a.cond, BLACK, TextAlign::BASELINE_LEFT, condition_text(w.code), WHITE);
    char details[80];
    snprintf(details, sizeof(details), "Feels like %s · High %s · Low %s", temp_text(w.feels).c_str(),
             temp_text(w.today_max).c_str(), temp_text(w.today_min).c_str());
    it.print(left, 356, a.body, G44, TextAlign::BASELINE_LEFT, details, WHITE);
  } else {
    it.print(left, 318, a.cond, BLACK, TextAlign::BASELINE_LEFT, "Waiting for weather", WHITE);
  }

  it.filled_rectangle(left, 370, right - left, 3, BLACK);
  char sunrise[20], sunset[20];
  snprintf(sunrise, sizeof(sunrise), "Sunrise %s", w.valid ? w.sunrise : "--:--");
  snprintf(sunset, sizeof(sunset), "Sunset %s", w.valid ? w.sunset : "--:--");
  it.image(left, 391, a.sunrise);
  it.print(left + 42, 417, a.sun, BLACK, TextAlign::BASELINE_LEFT, sunrise, WHITE);
  int sunset_w = text_width(it, a.sun, sunset);
  it.image(right - sunset_w - 42, 391, a.sunset);
  it.print(right, 417, a.sun, BLACK, TextAlign::BASELINE_RIGHT, sunset, WHITE);
}

// 24-hour line in a w x h box: oldest sample on the left, the newest marked
// with a dot. min_span stops a flat history from stretching noise to full height.
inline void sparkline(Display &it, int x, int y, int w, int h, const float *values, float min_span) {
  const int n = state.history.count;
  if (n == 0)
    return;
  float lo = INFINITY, hi = -INFINITY;
  for (int i = 0; i < n; i++) {
    lo = std::min(lo, history_at(values, i));
    hi = std::max(hi, history_at(values, i));
  }
  if (hi - lo < min_span) {
    const float mid = (hi + lo) / 2;
    lo = mid - min_span / 2;
    hi = mid + min_span / 2;
  }
  auto px = [&](int i) { return x + 6 + (n > 1 ? static_cast<int>(lroundf(i * (w - 12) / float(n - 1))) : w - 12); };
  auto py = [&](int i) { return y + 6 + static_cast<int>(lroundf((hi - history_at(values, i)) / (hi - lo) * (h - 12))); };
  for (int i = 1; i < n; i++)
    thick_line(it, px(i - 1), py(i - 1), px(i), py(i), BLACK);
  it.filled_circle(px(n - 1), py(n - 1), 5, BLACK);
}

// "19.6–21.8°" or "41–52%".
inline std::string range_text(float lo, float hi, bool temperature) {
  char buf[32];
  if (temperature) {
    std::string from = temp_text(lo, true);
    from.resize(from.size() - strlen("°"));
    snprintf(buf, sizeof(buf), "%s–%s", from.c_str(), temp_text(hi, true).c_str());
  } else {
    snprintf(buf, sizeof(buf), "%d–%d%%", static_cast<int>(lroundf(lo)), static_cast<int>(lroundf(hi)));
  }
  return buf;
}

// Everything the Inside row shows: the readings as printed and the 24-hour
// lines, which move on with each new sample. The row redraws when this changes.
inline std::string inside_signature(float temp, float humidity) {
  const History &h = state.history;
  std::string s = temp_text(temp, true) + '|';
  s += std::isnan(humidity) ? std::string("—") : std::to_string(static_cast<int>(lroundf(humidity)));
  s += '|' + std::to_string(h.count) + '|' + std::to_string(h.next);
  return s;
}

inline bool inside_changed(float temp, float humidity) {
  return inside_signature(temp, humidity) != state.inside_drawn;
}

// Inside row: the title, then temperature and humidity, each with its 24-hour
// line and range. The title and the two groups sit SPACE apart, the same as the
// card's side padding, and the two lines stretch to share the rest equally.
inline void draw_inside(Display &it, const Assets &a, float temp, float humidity) {
  constexpr int SPARK_H = 40, GAP = 20, SPACE = 32;
  const int x = col_x(0), width = span_w(8);
  card(it, x, INSIDE_Y, width, INSIDE_H);
  state.inside_drawn = inside_signature(temp, humidity);
  const int left = x + 37, right = x + width - 37;

  const History &h = state.history;
  std::string t_range = "—", h_range = "—";
  if (h.count > 0) {
    float tlo = INFINITY, thi = -INFINITY, hlo = INFINITY, hhi = -INFINITY;
    for (int i = 0; i < h.count; i++) {
      tlo = std::min(tlo, history_at(h.temp, i));
      thi = std::max(thi, history_at(h.temp, i));
      hlo = std::min(hlo, history_at(h.hum, i));
      hhi = std::max(hhi, history_at(h.hum, i));
    }
    t_range = range_text(tlo, thi, true);
    h_range = range_text(hlo, hhi, false);
  }
  const std::string t = temp_text(temp, true);
  char hum[12];
  if (std::isnan(humidity))
    strcpy(hum, "—");
  else
    snprintf(hum, sizeof(hum), "%d%%", static_cast<int>(lroundf(humidity)));

  // -0.03 em tracking at 48 px; the degree sign gets 0.05 em more (-1.44 + 2.4 px).
  const int title_w = tracked_width(it, a.title, "INSIDE", 3.36f);
  const int t_w = temperature_width(it, a.inside, t, -1.44f, 1);
  const int h_w = tracked_width(it, a.inside, hum, -1.44f);
  const int t_range_w = text_width(it, a.label, t_range.c_str());
  const int h_range_w = text_width(it, a.label, h_range.c_str());
  const int fixed = title_w + 2 * SPACE + t_w + h_w + 4 * GAP + t_range_w + h_range_w;
  const int spark_w = std::max(SPARK_H, (right - left - fixed) / 2);

  title(it, a, left, INSIDE_Y + 57, "INSIDE");
  int gx = left + title_w + SPACE;
  print_temperature(it, gx, INSIDE_Y + 64, a.inside, t, -1.44f, 1);
  sparkline(it, gx + t_w + GAP, INSIDE_Y + 27, spark_w, SPARK_H, h.temp, 0.6f);
  it.print(gx + t_w + GAP + spark_w + GAP, INSIDE_Y + 56, a.label, G55, TextAlign::BASELINE_LEFT, t_range.c_str(),
           WHITE);
  // The humidity group ends on the right text edge; an odd pixel goes to the gap before it.
  gx = right - (h_w + GAP + spark_w + GAP + h_range_w);
  print_tracked(it, gx, INSIDE_Y + 64, a.inside, BLACK, WHITE, hum, -1.44f);
  sparkline(it, gx + h_w + GAP, INSIDE_Y + 27, spark_w, SPARK_H, h.hum, 4.0f);
  it.print(gx + h_w + GAP + spark_w + GAP, INSIDE_Y + 56, a.label, G55, TextAlign::BASELINE_LEFT, h_range.c_str(),
           WHITE);
}

// Departures card ("C · One list, by time"): both stops in one list sorted by
// departure. Filled badges are the first stop, outlined badges the second.
struct Upcoming {
  const Departure *dep;
  int minutes;
};

inline int upcoming(const esphome::ESPTime &now, Upcoming *out, int max_rows) {
  int n = 0;
  if (!now.is_valid())
    return 0;
  for (int i = 0; i < state.transit.count && n < max_rows; i++) {
    const Departure &d = state.transit.deps[i];
    const long left = static_cast<long>(d.when - now.timestamp);
    if (left < -30)  // gone (or about to be)
      continue;
    out[n++] = {&d, left <= 0 ? 0 : static_cast<int>(left / 60)};
  }
  return n;
}

// The departures card runs from the inside row to the bottom and lists this
// many departures.
constexpr int TRANSIT_H = RAIN_Y + RAIN_H - ROW2_Y;  // 884 px
constexpr int TRANSIT_ROWS = 11;

// Everything the card shows, its update label included; it redraws only when
// this changes.
inline std::string transit_signature(const esphome::ESPTime &now) {
  Upcoming rows[TRANSIT_ROWS];
  const int n = upcoming(now, rows, TRANSIT_ROWS);
  std::string s = state.transit.valid ? "ok" : "wait";
  s += label_signature(state.transit.updated, now, TRANSIT_MAX_AGE);
  for (int i = 0; i < n; i++) {
    s += '|';
    s += static_cast<char>('0' + rows[i].dep->stop);
    s += rows[i].dep->line;
    s += ' ';
    s += rows[i].dep->dest;
    s += ' ';
    s += std::to_string(rows[i].minutes);
  }
  return s;
}

inline bool transit_changed(const esphome::ESPTime &now) { return transit_signature(now) != state.transit_drawn; }

// Line badge per stop: 0 = white on black, 1 = black with a 3 px outline,
// 2 = black on light grey.
inline void badge(Display &it, BaseFont *font, int x, int y, int w, int h, int r, int style, const char *text,
                  int baseline) {
  fill_round_rect(it, x, y, w, h, r, style == 2 ? GBB : BLACK);
  if (style == 1)
    fill_round_rect(it, x + 3, y + 3, w - 6, h - 6, std::max(1, r - 3), WHITE);
  const Color paper = style == 0 ? BLACK : (style == 1 ? WHITE : GBB);
  it.print(x + w / 2, baseline, font, style == 0 ? WHITE : BLACK, TextAlign::BASELINE_CENTER, text, paper);
}

inline void draw_transit(Display &it, const Assets &a, const esphome::ESPTime &now) {
  const int x = col_x(8), width = span_w(4);
  card(it, x, ROW2_Y, width, TRANSIT_H);
  const int left = x + 37, right = x + width - 37;
  title(it, a, left, 540, "DEPARTURES");
  draw_updated(it, a, right, 540, state.transit.updated, now, TRANSIT_MAX_AGE);

  state.transit_drawn = transit_signature(now);
  Upcoming rows[TRANSIT_ROWS];
  const int n = upcoming(now, rows, TRANSIT_ROWS);
  // Rows are 58 px high and 14 px apart, the list ending at the card's bottom text edge.
  const int list_top = ROW2_Y + TRANSIT_H - 25 - (TRANSIT_ROWS * 58 + (TRANSIT_ROWS - 1) * 14);
  if (n == 0) {
    it.print(left, list_top + 26, a.dest, BLACK, TextAlign::BASELINE_LEFT,
             state.transit.valid ? "No departures soon" : "Waiting for departures", WHITE);
    return;
  }
  // One badge width for all rows keeps the destinations aligned.
  int badge_w = 60;
  for (int i = 0; i < n; i++)
    badge_w = std::max(badge_w, text_width(it, a.title, rows[i].dep->line) + 24);
  const int unit_w = text_width(it, a.minutes_unit, " min");
  for (int i = 0; i < n; i++) {
    const Departure &d = *rows[i].dep;
    const int top = list_top + i * 72;
    badge(it, a.title, left, top + 7, badge_w, 44, 11, d.stop, d.line, top + 39);

    char num[8];
    int minutes_w;
    if (rows[i].minutes == 0) {
      strcpy(num, "now");
      it.print(right, top + 42, a.minutes, BLACK, TextAlign::BASELINE_RIGHT, num, WHITE);
      minutes_w = text_width(it, a.minutes, num);
    } else {
      snprintf(num, sizeof(num), "%d", std::min(rows[i].minutes, 999));
      it.print(right, top + 42, a.minutes_unit, BLACK, TextAlign::BASELINE_RIGHT, " min", WHITE);
      it.print(right - unit_w, top + 42, a.minutes, BLACK, TextAlign::BASELINE_RIGHT, num, WHITE);
      minutes_w = unit_w + text_width(it, a.minutes, num);
    }

    // Destination, with the stop it leaves from underneath.
    const int dx = left + badge_w + 18, max_w = right - minutes_w - 18 - dx;
    it.print(dx, top + 26, a.dest, BLACK, TextAlign::BASELINE_LEFT, fit_text(it, a.dest, d.dest, max_w).c_str(),
             WHITE);
    const char *stop = d.stop < 3 && a.transit_names[d.stop] != nullptr ? a.transit_names[d.stop] : "";
    it.print(dx, top + 53, a.stop, G55, TextAlign::BASELINE_LEFT, fit_text(it, a.stop, stop, max_w).c_str(), WHITE);
  }
}

inline void draw_hours(Display &it, const Assets &a) {
  const Weather &w = state.weather;
  const int x = col_x(0), width = span_w(8);
  card(it, x, HOURS_Y, width, HOURS_H);
  const int left = x + 33, right = x + width - 33;
  title(it, a, left, HOURS_Y + 50, "NEXT 24 HOURS");
  if (!w.valid || w.hour_count == 0)
    return;
  // Items spread edge to edge: the first starts at the title's left edge.
  const int item_w = std::max(80, text_width(it, a.hour, "00:00"));
  const int n = w.hour_count;
  const float gap = n > 1 ? (right - left - n * item_w) / float(n - 1) : 0;
  for (int i = 0; i < n; i++) {
    const Hour &h = w.hours[i];
    int cx = left + item_w / 2 + static_cast<int>(lroundf(i * (item_w + gap)));
    it.print(cx, HOURS_Y + 102, a.hour, G44, TextAlign::BASELINE_CENTER, h.time, WHITE);
    it.image(cx - 40, HOURS_Y + 117, a.icon_hour[h.icon]);
    it.print(cx, HOURS_Y + 245, a.hour_temp, BLACK, TextAlign::BASELINE_CENTER, temp_text(h.temp).c_str(), WHITE);
  }
}

inline void draw_days(Display &it, const Assets &a, const esphome::ESPTime &now) {
  const Weather &w = state.weather;
  const int x = col_x(0), width = span_w(8);
  card(it, x, DAYS_Y, width, DAYS_H);
  const int left = x + 33, right = x + width - 33;
  title(it, a, left, DAYS_Y + 50, "NEXT 7 DAYS");
  // The only weather label: Next 24 hours and Outside now come from the same request.
  draw_updated(it, a, right, DAYS_Y + 50, w.updated, now, WEATHER_MAX_AGE);
  if (!w.valid || w.day_count == 0)
    return;
  // Each day: 52 px icon, then the day over high and low. The first day starts
  // at the left text edge and the last ends at the right one, equal gaps between.
  const int n = w.day_count, mid = DAYS_Y + 101;
  std::string hi[7], lo[7];
  int item_w[7], total = 0;
  for (int i = 0; i < n; i++) {
    hi[i] = temp_text(w.days[i].t_max);
    lo[i] = temp_text(w.days[i].t_min);
    const int temps_w = text_width(it, a.rain_bold, hi[i].c_str()) + 8 + text_width(it, a.day_lo, lo[i].c_str());
    item_w[i] = 52 + 10 + std::max(text_width(it, a.rain_bold, SHORT_DAYS[w.days[i].weekday]), temps_w);
    total += item_w[i];
  }
  const float gap = n > 1 ? (right - left - total) / float(n - 1) : 0;
  float cx = left;
  for (int i = 0; i < n; i++) {
    const Day &d = w.days[i];
    const int ix = static_cast<int>(lroundf(cx));
    const int tx = ix + 62;
    it.image(ix, mid - 26, a.icon_day[icon_for(d.code, true)]);
    it.print(tx, mid - 7, a.rain_bold, BLACK, TextAlign::BASELINE_LEFT, SHORT_DAYS[d.weekday], WHITE);
    it.print(tx, mid + 26, a.rain_bold, BLACK, TextAlign::BASELINE_LEFT, hi[i].c_str(), WHITE);
    it.print(tx + text_width(it, a.rain_bold, hi[i].c_str()) + 8, mid + 26, a.day_lo, G55, TextAlign::BASELINE_LEFT,
             lo[i].c_str(), WHITE);
    cx += item_w[i] + gap;
  }
}

// What the rain block shows: the frame and its update label. The block
// redraws when this changes.
inline std::string rain_signature(const esphome::ESPTime &now) {
  return std::to_string(state.rain.frame) + label_signature(state.rain.updated, now, RAIN_MAX_AGE);
}

inline bool rain_changed(const esphome::ESPTime &now) { return rain_signature(now) != state.rain_drawn; }

// Rain bar height for a rate, on a log scale the way radar maps show
// intensity, so light rain stays visible: 55 px per tenfold rate, which makes
// 0.1 mm/h 17 px, 1 mm/h 72 px and 5 mm/h or more the full 110 px.
inline int rain_bar_height(float mm_per_hour) {
  const int h = static_cast<int>(lroundf(55.0f * log10f(mm_per_hour / 0.05f)));
  return std::max(6, std::min(110, h));
}

inline void draw_rain(Display &it, const Assets &a, const esphome::ESPTime &now) {
  const Rain &r = state.rain;
  card(it, col_x(0), RAIN_Y, span_w(8), RAIN_H);
  state.rain_drawn = rain_signature(now);
  title(it, a, 69, RAIN_Y + 50, "RAIN NEXT 2 HOURS");
  // Chart: bars stand on a baseline 122 px down. Dashed guides, without labels,
  // mark 1 mm/h (moderate) and 2.5 mm/h (heavy).
  const int sx = 69, sy = RAIN_Y + 67, sw = 1120, base = sy + 122;
  draw_updated(it, a, sx + sw, RAIN_Y + 50, r.updated, now, RAIN_MAX_AGE);
  dashed_hline(it, sx, sx + sw, base - rain_bar_height(1.0f), G99);
  dashed_hline(it, sx, sx + sw, base - rain_bar_height(2.5f), G99);

  if (r.valid) {
    const int n = r.mm_per_hour.size();
    const float step = sw / float(n);
    const int bar_w = static_cast<int>(step) - 8;
    bool any_rain = false;
    for (int i = 0; i < n; i++) {
      float v = r.mm_per_hour[i];
      if (v <= 0)
        continue;
      any_rain = true;
      const int h = rain_bar_height(v);
      it.filled_rectangle(sx + static_cast<int>(i * step) + 4, base - h, bar_w, h, BLACK);
    }
    // Every 15 minutes; the first and last labels sit flush with the chart edges.
    for (int i = 0; i < n; i += 3) {
      const char *t = r.times[i].c_str();
      if (i == 0)
        it.print(sx, sy + 152, a.rain_bold, BLACK, TextAlign::BASELINE_LEFT, t, WHITE);
      else if (i == n - 1)
        it.print(sx + sw, sy + 152, a.body, G44, TextAlign::BASELINE_RIGHT, t, WHITE);
      else
        it.print(sx + static_cast<int>(lroundf(i * step + step / 2)), sy + 152, a.body, G44,
                 TextAlign::BASELINE_CENTER, t, WHITE);
    }
    if (!any_rain)
      it.print(sx + sw / 2, sy + 80, a.body, G55, TextAlign::BASELINE_CENTER, "No rain expected", WHITE);
  } else {
    it.print(sx + sw / 2, sy + 80, a.body, G55, TextAlign::BASELINE_CENTER, "Waiting for Buienradar", WHITE);
  }
  it.filled_rectangle(sx, sy + 121, sw, 3, BLACK);
}

// ---------------------------------------------------------------------------
// Entry point for the display lambda. Draws only the requested region so the
// panel refreshes just that area.
inline void draw(Display &it, const Assets &a, const esphome::ESPTime &now, float inside_temp,
                 float inside_humidity) {
  const Region region = state.region;
  state.region = Region::FULL;
  state.region_pending = false;
  switch (region) {
    case Region::CLOCK:
      it.filled_rectangle(16, 104, 1216, 356, WHITE);
      draw_clock(it, a, now);
      return;
    case Region::INSIDE:
      it.filled_rectangle(col_x(0), INSIDE_Y, span_w(8), INSIDE_H, WHITE);
      draw_inside(it, a, inside_temp, inside_humidity);
      return;
    case Region::RAIN:
      it.filled_rectangle(col_x(0), RAIN_Y, span_w(8), RAIN_H, WHITE);
      draw_rain(it, a, now);
      return;
    case Region::TRANSIT:
      it.filled_rectangle(col_x(8), ROW2_Y, span_w(4), TRANSIT_H, WHITE);
      draw_transit(it, a, now);
      return;
    case Region::FULL:
      break;
  }
  it.fill(WHITE);
  draw_date(it, a, now);
  draw_clock(it, a, now);
  draw_outside(it, a);
  draw_inside(it, a, inside_temp, inside_humidity);
  draw_transit(it, a, now);
  draw_hours(it, a);
  draw_days(it, a, now);
  draw_rain(it, a, now);
}

}  // namespace dash
