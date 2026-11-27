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

constexpr int ROW1_Y = 32, ROW1_H = 424;   // date, clock, outside now
constexpr int ROW2_Y = 488, ROW2_H = 256;  // inside, wind & air, departures
constexpr int ROW3_Y = 776, ROW3_H = 284;  // next 24 hours, next 4 days
constexpr int ROW4_Y = 1092, ROW4_H = 280; // rain next 2 hours, word of the day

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
  float temp{NAN}, feels{NAN}, wind_kmh{NAN}, gust_kmh{NAN}, pressure{NAN};
  int humidity{0}, wind_dir{0}, code{3};
  bool is_day{true};
  float today_max{NAN}, today_min{NAN};
  char sunrise[6]{}, sunset[6]{};
  Hour hours[8];
  int hour_count{0};
  Day days[4];
  int day_count{0};
};

struct Rain {
  bool valid{false};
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
  Departure deps[16];
  int count{0};
};

// What the next display update redraws. Only the drawn area is refreshed on
// the panel, so the clock tick and the rain and departure refreshes leave the
// rest untouched.
enum class Region : uint8_t { FULL, CLOCK, RAIN, TRANSIT };

struct State {
  Weather weather;
  Rain rain;
  Transit transit;
  std::string transit_drawn;  // what the departures card shows now, see transit_signature()
  Region region{Region::FULL};
};

inline State state;

struct Assets {
  esphome::font::Font *clock;  // glyph metrics are needed to place the colon
  BaseFont *date, *temp_big, *title, *cond, *body, *sun, *inside, *label, *value, *unit, *hour, *hour_temp,
      *day_hi, *small, *rain_bold, *legend, *minutes, *minutes_unit, *word;
  BaseImage *icon_now[ICON_COUNT];   // outside now: 168 px icons trimmed to their ink
  BaseImage *icon_hour[ICON_COUNT];  // 80 px, next 24 hours
  BaseImage *icon_day[ICON_COUNT];   // 38 px, next 4 days
  BaseImage *sunrise, *sunset;
  const char *transit_title;      // shared part of both stop names, may be empty
  const char *transit_labels[2];  // legend label per stop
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

inline int beaufort(float kmh) {
  static const float LIMITS[] = {1, 6, 12, 20, 29, 39, 50, 62, 75, 89, 103, 118};
  int force = 0;
  while (force < 12 && kmh >= LIMITS[force])
    force++;
  return force;
}

inline const char *compass(int degrees) {
  static const char *const NAMES[] = {"north", "north-east", "east", "south-east",
                                      "south", "south-west", "west", "north-west"};
  int index = static_cast<int>(lroundf(((degrees % 360) + 360) % 360 / 45.0f)) % 8;
  return NAMES[index];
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
    w.pressure = cur["pressure_msl"] | NAN;
    w.wind_kmh = cur["wind_speed_10m"] | NAN;
    w.wind_dir = cur["wind_direction_10m"] | 0;
    w.gust_kmh = cur["wind_gusts_10m"] | NAN;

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
    for (size_t i = 1; i < d_time.size() && w.day_count < 4; i++) {
      Day &d = w.days[w.day_count++];
      int y = 0, m = 0, dd = 0;
      sscanf(d_time[i] | "", "%d-%d-%d", &y, &m, &dd);
      d.weekday = (y > 0 && m > 0 && dd > 0) ? weekday(y, m, dd) : 0;
      d.code = d_code[i] | 3;
      d.t_max = d_max[i] | NAN;
      d.t_min = d_min[i] | NAN;
    }
    w.valid = !std::isnan(w.temp);
    if (w.valid)
      state.weather = w;
    return w.valid;
  });
}

// OVapi /tpc/<codes>: one object per platform code with its "Passes". Codes
// listed in first_stop belong to the first stop; the rest to the second. A trip
// that calls at both stops (same pass key) is listed only at the stop it
// reaches first, going by its stop order on that trip.
inline bool parse_ovapi(const std::string &body, const char *first_stop) {
  return esphome::json::parse_json(body, [first_stop](JsonObject root) -> bool {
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
      const uint8_t stop = strstr(first_stop, platform.key().c_str()) != nullptr ? 0 : 1;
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
  state.rain.valid = true;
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

inline void dashed_hline(Display &it, int x0, int x1, int y, Color color) {
  for (int x = x0; x < x1; x += 18)
    it.filled_rectangle(x, y - 1, std::min(8, x1 - x), 2, color);
}

// ASCII upper case (legend labels are capitals, like the card titles).
inline std::string upper(const char *text) {
  std::string s = text;
  for (char &c : s) {
    if (c >= 'a' && c <= 'z')
      c = static_cast<char>(c - 'a' + 'A');
  }
  return s;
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

  print_tracked(it, left, 256, a.temp_big, BLACK, WHITE, temp_text(w.temp).c_str(), -7.2f);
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

inline void draw_inside(Display &it, const Assets &a, float temp, float humidity) {
  const int x = col_x(0), width = span_w(4);
  card(it, x, ROW2_Y, width, ROW2_H);
  const int left = x + 37, right = x + width - 37;
  title(it, a, left, 540, "INSIDE");

  std::string t = temp_text(temp, true);
  char h[12];
  if (std::isnan(humidity))
    strcpy(h, "—");
  else
    snprintf(h, sizeof(h), "%d%%", static_cast<int>(lroundf(humidity)));
  int t_w = print_tracked(it, left, 676, a.inside, BLACK, WHITE, t.c_str(), -2.9f);
  // Humidity column ends at the card's right text edge.
  int h_col = std::max(tracked_width(it, a.inside, h, -2.9f), text_width(it, a.label, "Humidity"));
  int hx = std::max(right - h_col, left + t_w + 36);
  print_tracked(it, hx, 676, a.inside, BLACK, WHITE, h, -2.9f);
  it.print(left, 713, a.label, G55, TextAlign::BASELINE_LEFT, "Temperature", WHITE);
  it.print(hx, 713, a.label, G55, TextAlign::BASELINE_LEFT, "Humidity", WHITE);
}

inline void wind_cell(Display &it, const Assets &a, int x, int top, const char *label, const char *value,
                      const char *unit) {
  it.print(x, top + 24, a.label, G55, TextAlign::BASELINE_LEFT, label, WHITE);
  it.print(x, top + 71, a.value, BLACK, TextAlign::BASELINE_LEFT, value, WHITE);
  int vw = text_width(it, a.value, value);
  it.print(x + vw, top + 71, a.unit, BLACK, TextAlign::BASELINE_LEFT, unit, WHITE);
}

inline int wind_cell_width(Display &it, const Assets &a, const char *label, const char *value, const char *unit) {
  return std::max(text_width(it, a.label, label), text_width(it, a.value, value) + text_width(it, a.unit, unit));
}

inline void draw_wind(Display &it, const Assets &a) {
  const Weather &w = state.weather;
  const int x = col_x(4), width = span_w(4);
  card(it, x, ROW2_Y, width, ROW2_H);
  const int left = x + 37, right = x + width - 37;
  title(it, a, left, 540, "WIND & AIR");

  char label[32], bft[8], gust[8], hum[8], pres[8];
  snprintf(label, sizeof(label), "Wind · %s", w.valid ? compass(w.wind_dir) : "—");
  if (w.valid) {
    snprintf(bft, sizeof(bft), "%d", beaufort(w.wind_kmh));
    snprintf(gust, sizeof(gust), "%d", static_cast<int>(lroundf(w.gust_kmh)));
    snprintf(hum, sizeof(hum), "%d", w.humidity);
    snprintf(pres, sizeof(pres), "%d", static_cast<int>(lroundf(w.pressure)));
  } else {
    strcpy(bft, "—");
    strcpy(gust, "—");
    strcpy(hum, "—");
    strcpy(pres, "—");
  }
  // Second column ends at the card's right text edge.
  const int second = right - std::max(wind_cell_width(it, a, "Gusts", gust, " km/h"),
                                      wind_cell_width(it, a, "Pressure", pres, " hPa"));
  wind_cell(it, a, left, 555, label, bft, " Bft");
  wind_cell(it, a, second, 555, "Gusts", gust, " km/h");
  wind_cell(it, a, left, 641, "Humidity", hum, "%");
  wind_cell(it, a, second, 641, "Pressure", pres, " hPa");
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

// Everything the card shows; the minute tick redraws it only when this changes.
inline std::string transit_signature(const esphome::ESPTime &now) {
  Upcoming rows[4];
  const int n = upcoming(now, rows, 4);
  std::string s = state.transit.valid ? "ok" : "wait";
  for (int i = 0; i < n; i++) {
    s += '|';
    s += rows[i].dep->line;
    s += ' ';
    s += rows[i].dep->dest;
    s += ' ';
    s += std::to_string(rows[i].minutes);
  }
  return s;
}

inline bool transit_changed(const esphome::ESPTime &now) { return transit_signature(now) != state.transit_drawn; }

inline void badge(Display &it, const Assets &a, int x, int y, int w, int h, int r, bool filled, const char *text,
                  int baseline) {
  fill_round_rect(it, x, y, w, h, r, BLACK);
  if (!filled)
    fill_round_rect(it, x + 3, y + 3, w - 6, h - 6, std::max(1, r - 3), WHITE);
  it.print(x + w / 2, baseline, a.legend, filled ? WHITE : BLACK, TextAlign::BASELINE_CENTER, text,
           filled ? BLACK : WHITE);
}

inline void draw_transit(Display &it, const Assets &a, const esphome::ESPTime &now) {
  const int x = col_x(8), width = span_w(4);
  card(it, x, ROW2_Y, width, ROW2_H);
  const int left = x + 37, right = x + width - 37;

  // Legend: optional shared title, then a filled and an outlined swatch per stop.
  int cx = left;
  if (a.transit_title != nullptr && a.transit_title[0] != '\0')
    cx += print_tracked(it, cx, 532, a.legend, BLACK, WHITE, upper(a.transit_title).c_str(), 2.2f) + 28;
  for (int s = 0; s < 2; s++) {
    fill_round_rect(it, cx, 514, 20, 20, 5, BLACK);
    if (s == 1)
      fill_round_rect(it, cx + 3, 517, 14, 14, 2, WHITE);
    cx += 30;
    cx += print_tracked(it, cx, 532, a.legend, BLACK, WHITE, upper(a.transit_labels[s]).c_str(), 2.2f) + 28;
  }

  state.transit_drawn = transit_signature(now);
  Upcoming rows[4];
  const int n = upcoming(now, rows, 4);
  if (n == 0) {
    it.print(left, 640, a.body, BLACK, TextAlign::BASELINE_LEFT,
             state.transit.valid ? "No departures soon" : "Waiting for departures", WHITE);
    return;
  }
  // One badge width for all rows keeps the destinations aligned.
  int badge_w = 48;
  for (int i = 0; i < n; i++)
    badge_w = std::max(badge_w, text_width(it, a.legend, rows[i].dep->line) + 18);
  const int unit_w = text_width(it, a.minutes_unit, " min");
  for (int i = 0; i < n; i++) {
    const Departure &d = *rows[i].dep;
    const int top = 551 + i * 44;
    badge(it, a, left, top, badge_w, 36, 9, d.stop == 0, d.line, top + 26);

    char num[8];
    int minutes_w;
    if (rows[i].minutes == 0) {
      strcpy(num, "now");
      it.print(right, top + 29, a.minutes, BLACK, TextAlign::BASELINE_RIGHT, num, WHITE);
      minutes_w = text_width(it, a.minutes, num);
    } else {
      snprintf(num, sizeof(num), "%d", std::min(rows[i].minutes, 999));
      it.print(right, top + 29, a.minutes_unit, BLACK, TextAlign::BASELINE_RIGHT, " min", WHITE);
      it.print(right - unit_w, top + 29, a.minutes, BLACK, TextAlign::BASELINE_RIGHT, num, WHITE);
      minutes_w = unit_w + text_width(it, a.minutes, num);
    }

    const int dx = left + badge_w + 16;
    const std::string dest = fit_text(it, a.sun, d.dest, right - minutes_w - 16 - dx);
    it.print(dx, top + 27, a.sun, BLACK, TextAlign::BASELINE_LEFT, dest.c_str(), WHITE);
  }
}

inline void draw_hours(Display &it, const Assets &a) {
  const Weather &w = state.weather;
  const int x = col_x(0), width = span_w(8);
  card(it, x, ROW3_Y, width, ROW3_H);
  const int left = x + 33, right = x + width - 33;
  title(it, a, left, 826, "NEXT 24 HOURS");
  if (!w.valid || w.hour_count == 0)
    return;
  // Items spread edge to edge: the first starts at the title's left edge.
  const int item_w = std::max(80, text_width(it, a.hour, "00:00"));
  const int n = w.hour_count;
  const float gap = n > 1 ? (right - left - n * item_w) / float(n - 1) : 0;
  for (int i = 0; i < n; i++) {
    const Hour &h = w.hours[i];
    int cx = left + item_w / 2 + static_cast<int>(lroundf(i * (item_w + gap)));
    it.print(cx, 878, a.hour, G44, TextAlign::BASELINE_CENTER, h.time, WHITE);
    it.image(cx - 40, 893, a.icon_hour[h.icon]);
    it.print(cx, 1021, a.hour_temp, BLACK, TextAlign::BASELINE_CENTER, temp_text(h.temp).c_str(), WHITE);
  }
}

inline void draw_days(Display &it, const Assets &a) {
  static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  const Weather &w = state.weather;
  const int x = col_x(8), width = span_w(4);
  card(it, x, ROW3_Y, width, ROW3_H);
  const int left = x + 33, right = x + width - 33;
  title(it, a, left, 826, "NEXT 4 DAYS");
  if (!w.valid)
    return;
  for (int i = 0; i < w.day_count; i++) {
    const Day &d = w.days[i];
    int top = 841 + static_cast<int>(lroundf(i * 52.67f));
    it.print(left, top + 29, a.title, BLACK, TextAlign::BASELINE_LEFT, DAYS[d.weekday], WHITE);
    it.image(left + 80, top, a.icon_day[icon_for(d.code, true)]);
    it.print(left + 134, top + 28, a.body, G44, TextAlign::BASELINE_LEFT, condition_text(d.code), WHITE);
    it.print(right - 72, top + 30, a.day_hi, BLACK, TextAlign::BASELINE_RIGHT, temp_text(d.t_max).c_str(), WHITE);
    it.print(right, top + 28, a.body, G55, TextAlign::BASELINE_RIGHT, temp_text(d.t_min).c_str(), WHITE);
  }
}

inline void draw_rain(Display &it, const Assets &a) {
  const Rain &r = state.rain;
  card(it, col_x(0), ROW4_Y, span_w(8), ROW4_H);
  title(it, a, 69, 1142, "RAIN NEXT 2 HOURS");
  const int sx = 69, sy = 1169, sw = 1120;
  dashed_hline(it, sx, sx + sw, sy + 32, G99);
  dashed_hline(it, sx, sx + sw, sy + 97, G99);
  it.print(sx + sw - 4, sy + 26, a.small, G55, TextAlign::BASELINE_RIGHT, "heavy", WHITE);
  it.print(sx + sw - 4, sy + 91, a.small, G55, TextAlign::BASELINE_RIGHT, "moderate", WHITE);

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
      int h = std::max(6, static_cast<int>(lroundf(std::min(1.0f, v / 3.0f) * 130)));
      it.filled_rectangle(sx + static_cast<int>(i * step) + 4, sy + 140 - h, bar_w, h, BLACK);
    }
    // Every 15 minutes; the first and last labels sit flush with the chart edges.
    for (int i = 0; i < n; i += 3) {
      const char *t = r.times[i].c_str();
      if (i == 0)
        it.print(sx, sy + 172, a.rain_bold, BLACK, TextAlign::BASELINE_LEFT, t, WHITE);
      else if (i == n - 1)
        it.print(sx + sw, sy + 172, a.body, G44, TextAlign::BASELINE_RIGHT, t, WHITE);
      else
        it.print(sx + static_cast<int>(lroundf(i * step + step / 2)), sy + 172, a.body, G44,
                 TextAlign::BASELINE_CENTER, t, WHITE);
    }
    if (!any_rain)
      it.print(sx + sw / 2, sy + 110, a.body, G55, TextAlign::BASELINE_CENTER, "No rain expected", WHITE);
  } else {
    it.print(sx + sw / 2, sy + 110, a.body, G55, TextAlign::BASELINE_CENTER, "Waiting for Buienradar", WHITE);
  }
  it.filled_rectangle(sx, sy + 139, sw, 3, BLACK);
}

// Word of the day: a new word every day, rotating through this list. A word
// with letters the fonts lack needs those letters added to the glyphs of
// font_word, font_unit and font_label in the YAML.
struct Word {
  const char *word, *meaning, *example;
};

inline const Word WORDS[] = {
    {"gezellig", "cosy, convivial", "“Wat een gezellige avond!”"},
    {"uitwaaien", "to clear your head in the wind", "“Zullen we gaan uitwaaien op het strand?”"},
    {"lekker", "tasty; nice, pleasant", "“Lekker weertje vandaag!”"},
    {"gedoe", "hassle, fuss", "“Wat een gedoe met die verbouwing.”"},
    {"borrel", "after-work drinks", "“Kom je vrijdag ook naar de borrel?”"},
    {"hagelslag", "chocolate sprinkles", "“Een boterham met hagelslag, graag.”"},
    {"polderen", "to talk until everyone agrees", "“We moeten er even over polderen.”"},
    {"stamppot", "potato and vegetable mash", "“Vanavond eten we boerenkoolstamppot.”"},
    {"afspraak", "appointment", "“Ik heb om drie uur een afspraak.”"},
    {"uitslapen", "to sleep in", "“Zaterdag ga ik lekker uitslapen.”"},
    {"lekkerbekje", "battered fried fish", "“Een lekkerbekje met saus, alsjeblieft.”"},
    {"boodschappen", "groceries", "“Ik doe even boodschappen.”"},
    {"vergadering", "meeting", "“De vergadering duurt weer te lang.”"},
    {"smakelijk", "enjoy your meal", "“Eet smakelijk!”"},
    {"sowieso", "anyway, in any case", "“Ik kom sowieso morgen.”"},
    {"eigenlijk", "actually", "“Eigenlijk heb je gelijk.”"},
    {"overleggen", "to discuss, to consult", "“Laten we dat even overleggen.”"},
    {"regenbui", "rain shower", "“Er komt zo een regenbui aan.”"},
    {"tegenwind", "headwind", "“Fietsen met tegenwind is zwaar.”"},
    {"gracht", "canal", "“We wonen aan een gracht.”"},
    {"straks", "later, in a bit", "“Tot straks!”"},
    {"zometeen", "in a moment", "“Ik ben er zometeen.”"},
    {"alsjeblieft", "please; here you are", "“Twee koffie, alsjeblieft.”"},
    {"graag gedaan", "you’re welcome", "“Graag gedaan, hoor.”"},
    {"verjaardag", "birthday", "“Kom je naar mijn verjaardag?”"},
    {"terras", "café terrace", "“Lekker op het terras zitten.”"},
    {"uitje", "outing, day out", "“Het personeelsuitje was erg leuk.”"},
    {"kopje", "cup", "“Wil je een kopje thee?”"},
    {"koekje", "biscuit", "“Een koekje bij de koffie.”"},
    {"ontbijt", "breakfast", "“Het ontbijt staat klaar.”"},
    {"druk", "busy", "“Het is erg druk op de weg.”"},
    {"rustig", "calm, quiet", "“Doe maar rustig aan.”"},
    {"jammer", "a pity, too bad", "“Wat jammer dat je niet kunt.”"},
    {"handig", "handy, useful", "“Wat handig, dank je!”"},
    {"lastig", "tricky, awkward", "“Dat is best lastig.”"},
    {"vrolijk", "cheerful", "“Ze is altijd vrolijk.”"},
    {"zuinig", "thrifty, economical", "“Deze auto is erg zuinig.”"},
    {"nuchter", "down-to-earth; sober", "“Ze is heel nuchter.”"},
    {"fietspad", "cycle path", "“Blijf op het fietspad.”"},
    {"stoep", "pavement", "“Parkeer niet op de stoep.”"},
    {"buurt", "neighbourhood", "“Het is een rustige buurt.”"},
    {"zolder", "attic", "“De dozen staan op zolder.”"},
    {"bloembollen", "flower bulbs", "“Plant de bloembollen in de herfst.”"},
    {"tulp", "tulip", "“De tulpen bloeien in april.”"},
    {"herfst", "autumn", "“De herfst is begonnen.”"},
    {"schaatsen", "to ice-skate", "“Als het vriest, gaan we schaatsen.”"},
    {"ijsje", "ice cream", "“Wil je een ijsje?”"},
    {"strand", "beach", "“We fietsen naar het strand.”"},
    {"duinen", "dunes", "“Wandelen door de duinen.”"},
    {"haven", "harbour", "“De boot ligt in de haven.”"},
    {"vertraging", "delay", "“De trein heeft vertraging.”"},
    {"overstappen", "to change trains", "“U moet overstappen in Utrecht.”"},
    {"inchecken", "to check in", "“Vergeet niet in te checken.”"},
    {"spits", "rush hour", "“In de spits is het erg druk.”"},
    {"file", "traffic jam", "“We stonden een uur in de file.”"},
    {"paraplu", "umbrella", "“Neem een paraplu mee.”"},
    {"weerbericht", "weather forecast", "“Het weerbericht belooft zon.”"},
    {"motregen", "drizzle", "“Het motregent al de hele dag.”"},
    {"hoosbui", "downpour", "“Wat een hoosbui!”"},
    {"onweer", "thunderstorm", "“Er is onweer voorspeld.”"},
    {"benauwd", "muggy, stuffy", "“Het is benauwd vandaag.”"},
    {"fris", "fresh, chilly", "“Het is fris buiten.”"},
    {"knus", "snug, cosy", "“Wat een knus huisje.”"},
    {"kneuterig", "quaint, a bit twee", "“Wat een kneuterig dorpje.”"},
    {"mopperen", "to grumble", "“Niet zo mopperen!”"},
    {"dutje", "nap", "“Ik doe even een dutje.”"},
    {"luilak", "lazybones", "“Opstaan, luilak!”"},
    {"pannenkoek", "pancake", "“Een pannenkoek met stroop.”"},
    {"poffertjes", "mini pancakes", "“Poffertjes met poedersuiker.”"},
    {"stroopwafel", "syrup waffle", "“Een stroopwafel op je theeglas.”"},
    {"drop", "liquorice", "“Zoute drop is niet voor iedereen.”"},
    {"broodje", "bread roll", "“Een broodje kaas, graag.”"},
    {"snert", "thick pea soup", "“Snert is lekker in de winter.”"},
    {"oliebol", "Dutch doughnut", "“Oliebollen eten we met oud en nieuw.”"},
    {"hartstikke", "really, totally", "“Hartstikke bedankt!”"},
    {"inderdaad", "indeed", "“Ja, inderdaad.”"},
    {"misschien", "maybe", "“Misschien kom ik later.”"},
    {"gelukkig", "luckily; happy", "“Gelukkig is het droog.”"},
    {"trouwens", "by the way", "“Trouwens, waar zijn mijn sleutels?”"},
    {"ongeveer", "about, roughly", "“Het duurt ongeveer tien minuten.”"},
    {"binnenkort", "soon", "“Tot binnenkort!”"},
    {"voortaan", "from now on", "“Voortaan fiets ik naar mijn werk.”"},
    {"gewoon", "just; normal", "“Doe maar gewoon.”"},
    {"heerlijk", "lovely, delicious", "“Wat een heerlijk weer!”"},
    {"ingewikkeld", "complicated", "“Het is best ingewikkeld.”"},
    {"verrassing", "surprise", "“Wat een leuke verrassing!”"},
    {"vakantie", "holiday", "“Wij gaan op vakantie.”"},
};

inline void draw_word(Display &it, const Assets &a, const esphome::ESPTime &now) {
  const int x = col_x(8), width = span_w(4);
  card(it, x, ROW4_Y, width, ROW4_H);
  const int left = x + 37;
  title(it, a, left, 1142, "WORD OF THE DAY");
  const int count = sizeof(WORDS) / sizeof(WORDS[0]);
  const int day = now.is_valid() ? (now.year - 2000) * 366 + now.day_of_year : 0;
  const Word &w = WORDS[day % count];
  it.print(left, 1238, a.word, BLACK, TextAlign::BASELINE_LEFT, w.word, WHITE);
  it.print(left, 1278, a.unit, BLACK, TextAlign::BASELINE_LEFT, w.meaning, WHITE);
  it.print(left, 1341, a.label, G44, TextAlign::BASELINE_LEFT, w.example, WHITE);
}

// ---------------------------------------------------------------------------
// Entry point for the display lambda. Draws only the requested region so the
// panel refreshes just that area.
inline void draw(Display &it, const Assets &a, const esphome::ESPTime &now, float inside_temp,
                 float inside_humidity) {
  Region region = state.region;
  state.region = Region::FULL;
  switch (region) {
    case Region::CLOCK:
      it.filled_rectangle(16, 104, 1216, 356, WHITE);
      draw_clock(it, a, now);
      return;
    case Region::RAIN:
      it.filled_rectangle(col_x(0), ROW4_Y, span_w(8), ROW4_H, WHITE);
      draw_rain(it, a);
      return;
    case Region::TRANSIT:
      it.filled_rectangle(col_x(8), ROW2_Y, span_w(4), ROW2_H, WHITE);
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
  draw_wind(it, a);
  draw_transit(it, a, now);
  draw_hours(it, a);
  draw_days(it, a);
  draw_rain(it, a);
  draw_word(it, a, now);
}

}  // namespace dash
