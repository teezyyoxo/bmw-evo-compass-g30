// SPDX-License-Identifier: MPL-2.0
/* Compass: the car's heading as a compass on the instrument cluster.
 *
 * The cluster draws its own middle display; the head unit tells it what to
 * draw over MOST, on the terminal the car's navigation uses for its arrows
 * (src/cluster.hpp). The package's background service does that, so the
 * compass stays while iDrive shows something else and comes with the car
 * (NBT Manager: Start with the car on). The application's screen shows what
 * the service does. Under a manager without services the screen process
 * draws on the cluster itself, while it is open. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "cluster.hpp"
#include "most_port.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/kit_text.hpp"
#include "nbt/ui/window.hpp"
#include "rose.hpp"
#include "screen_rose.hpp"
#include "instruments.hpp"
#include "nbt/ui/draw.hpp"
#include "nbt/ui/renderer.hpp"
#include "text.hpp"

/* src/fonts (make text): the Chinese and Japanese characters of text/, on the
 * kit's Latin fonts. */
extern "C" const nbt_ui_font_set compass_fonts;

namespace {

void engine_log(void*, bool debug, const char* line) {
  if (debug)
    nbt::app::log_debug("%s", line);
  else
    nbt::app::log_info("%s", line);
}

/* What the service tells the screen: one line in the data folder. */
struct Report {
  char state[24];
  char layout[8];
  unsigned width, height, host;
  int heading; /* -1: none yet */
  int live;
  unsigned sent, answered, refused, timeouts, frames, yields;
  char sizes[420]; /* the cluster's picture sizes by handle */
};

void path_in(const nbt::app::Lifecycle& lifecycle, const char* name, char* out, size_t size) {
  const char* dir = lifecycle.data_dir();
  snprintf(out, size, "%s/%s", *dir ? dir : ".", name);
}

/* A small file written whole: a neighbour, then a rename. */
void write_file(const char* path, const char* text) {
  char next[320];
  snprintf(next, sizeof(next), "%s.next", path);
  const int fd = open(next, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return;
  const size_t size = strlen(text);
  const bool ok = write(fd, text, size) == static_cast<ssize_t>(size);
  close(fd);
  if (ok)
    (void)rename(next, path);
  else
    (void)unlink(next);
}

bool read_file(const char* path, char* text, size_t size, time_t* written) {
  const int fd = open(path, O_RDONLY);
  if (fd < 0) return false;
  struct stat st;
  const bool have = fstat(fd, &st) == 0;
  const ssize_t got = read(fd, text, size - 1);
  close(fd);
  if (!have || got <= 0) return false;
  text[got] = 0;
  if (written) *written = st.st_mtime;
  return true;
}

/* Where the service's report is: in memory on the head unit (its disk is
 * slow and wears: nothing is written there once a second), in the data folder
 * elsewhere and as the fallback. */
void report_path(const nbt::app::Lifecycle& lifecycle, bool memory, char* out, size_t size) {
#ifdef __QNXNTO__
  if (memory) {
    snprintf(out, size, "/dev/shmem/tg-compass-report");
    return;
  }
#else
  (void)memory;
#endif
  path_in(lifecycle, "report", out, size);
}

/* Written in place, in one write: a reader that finds it empty keeps what it
 * had. */
bool write_in_place(const char* path, const char* text) {
  const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return false;
  const size_t size = strlen(text);
  const bool ok = write(fd, text, size) == static_cast<ssize_t>(size);
  close(fd);
  return ok;
}

/* The compass at work: the bridge's MOST channel, the cluster, the heading. */
class Compass {
 public:
  Compass()
      : lifecycle_(NULL),
        have_most_(false),
        demo_(false),
        memory_(true),
        saved_once_(false),
        saved_(-1),
        saved_at_(0),
        reported_at_(0),
        published_(-1),
        published_live_(false) {}

  void start(nbt::app::Lifecycle* lifecycle, uint64_t now_ms) {
    lifecycle_ = lifecycle;
    engine_.init(&port_, &engine_log, NULL);
    have_most_ = port_.open();
    if (!have_most_) nbt::app::log_info("no MOST channel (capability most not granted): nothing reaches the cluster");
    apply_settings(now_ms);
    char path[300], text[32];
    path_in(*lifecycle_, "heading", path, sizeof(path));
    if (read_file(path, text, sizeof(text), NULL)) {
      const int degrees = atoi(text);
      if (degrees >= 0 && degrees < 360) {
        saved_ = degrees;
        engine_.set_heading(degrees, false); /* as the car was parked */
      }
    }
  }

  void apply_settings(uint64_t now_ms) {
    const nbt::app::Settings& s = lifecycle_->settings();
    nbt::app::log_set_debug(!strcmp(s.get("debug_log", "off"), "on"));
    cluster::Config config;
    config.enabled = strcmp(s.get("cluster", "on"), "off") != 0;
    const char* layout = s.get("layout", "auto");
    config.layout = !strcmp(layout, "classic") ? cluster::kLayoutClassic
                                               : !strcmp(layout, "plane") ? cluster::kLayoutPlane : cluster::kLayoutAuto;
    /* The dial's labels: auto follows NBT Manager's language. */
    const char* labels = s.get("labels", "auto");
    config.chinese = !strcmp(labels, "zh") || (strcmp(labels, "en") && !strcmp(lifecycle_->language(), "zh"));
    const int colour = atoi(s.get("colour", "4"));
    config.colour = static_cast<uint8_t>(colour >= 0 && colour <= 31 ? colour : 4);
    config.scan = strcmp(s.get("scan", "on"), "off") != 0;
    config.large = strcmp(s.get("size", "large"), "small") != 0;
    const int line = atoi(s.get("ring", "4")); /* "off" reads as 0 */
    config.line = static_cast<uint8_t>(line >= 0 && line <= 24 ? line : 4);
    config.dial = strcmp(s.get("style", "dial"), "needle") != 0;
    config.north_up = strcmp(s.get("orientation", "north"), "heading") != 0;
    const int accent = atoi(s.get("accent", "11"));
    config.accent = static_cast<uint8_t>(accent >= 0 && accent <= 31 ? accent : 11);
    demo_ = !strcmp(s.get("demo", "off"), "on");
    engine_.set_config(config, now_ms);
  }

  int fd() const { return port_.fd(); }

  void step(uint64_t now_ms) {
    MostPort::Seen seen;
    port_.pump(&engine_, now_ms, &seen);
    if (demo_) {
      engine_.set_heading(static_cast<int>(now_ms / 100 % 360), false); /* a turn in 36 s */
    } else if (seen.heading) {
      engine_.set_heading(seen.degrees, true);
      const int moved = saved_ < 0 ? 360 : rose::turn(saved_, seen.degrees);
      /* The first heading at once, then at most once a minute (the head
       * unit's clock can be under a minute old when the car starts). */
      if ((moved >= 3 || moved <= -3) && (!saved_once_ || now_ms - saved_at_ > 60000)) {
        /* The head unit's disk can take seconds: the heartbeat is kept up. */
        nbt::app::Lifecycle::Beat beat(*lifecycle_);
        char path[300], text[16];
        path_in(*lifecycle_, "heading", path, sizeof(path));
        snprintf(text, sizeof(text), "%d\n", seen.degrees);
        write_file(path, text);
        saved_ = seen.degrees;
        saved_at_ = now_ms;
        saved_once_ = true;
      }
    }
    engine_.tick(now_ms);
  }

  void stop() { engine_.blank(); }

  void report(Report* r) const {
    memset(r, 0, sizeof(*r));
    snprintf(r->state, sizeof(r->state), "%s", have_most_ ? cluster::state_name(engine_.state()) : "no MOST channel");
    snprintf(r->layout, sizeof(r->layout), "%s",
             engine_.layout() == cluster::kLayoutPlane ? "plane" : engine_.layout() == cluster::kLayoutClassic ? "classic" : "-");
    r->width = engine_.buffer_width();
    r->height = engine_.buffer_height();
    r->host = engine_.terminal();
    r->heading = engine_.has_heading() ? engine_.heading() : -1;
    r->live = engine_.heading_live() ? 1 : 0;
    const cluster::Counters& c = engine_.counters();
    r->sent = c.sent;
    r->answered = c.answered;
    r->refused = c.refused;
    r->timeouts = c.timeouts;
    r->frames = c.frames;
    r->yields = c.yields;
    engine_.sizes_text(r->sizes, sizeof(r->sizes));
  }

  // Publish changes promptly in shared memory. Unchanged headings still have
  // a one-second heartbeat. Never increase the disk fallback's write rate.
  void publish(uint64_t now_ms) {
    const int current = engine_.has_heading() ? engine_.heading() : -1;
    const bool changed = current != published_ || engine_.heading_live() != published_live_;
    const unsigned interval = memory_ ? (changed ? 33u : 1000u) : 5000u;
    if (reported_at_ && now_ms - reported_at_ < interval) return;
    published_ = current;
    published_live_ = engine_.heading_live();
    reported_at_ = now_ms;
    Report r;
    report(&r);
    for (char* p = r.state; *p; ++p)
      if (*p == ' ') *p = '_';
    char path[300], text[700];
    snprintf(text, sizeof(text), "%llu %s %s %u %u %u %d %d %u %u %u %u %u %u %s\n", static_cast<unsigned long long>(now_ms),
             r.state, r.layout, r.width, r.height, r.host, r.heading, r.live, r.sent, r.answered, r.refused, r.timeouts,
             r.frames, r.yields, r.sizes);
    if (memory_) {
      report_path(*lifecycle_, true, path, sizeof(path));
      if (write_in_place(path, text)) return;
      memory_ = false;
      nbt::app::log_info("the report cannot be kept in memory: in the data folder, every 5 s");
    }
    nbt::app::Lifecycle::Beat beat(*lifecycle_);
    report_path(*lifecycle_, false, path, sizeof(path));
    (void)write_in_place(path, text);
  }

  void forget_report() {
    char path[300];
    report_path(*lifecycle_, true, path, sizeof(path));
    (void)unlink(path);
    report_path(*lifecycle_, false, path, sizeof(path));
    (void)unlink(path);
  }

 private:
  nbt::app::Lifecycle* lifecycle_;
  cluster::Engine engine_;
  MostPort port_;
  bool have_most_, demo_, memory_, saved_once_;
  int saved_;
  uint64_t saved_at_, reported_at_;
  int published_;
  bool published_live_;
};

/* The service's latest report; false when there is none or it is older
 * than 12 s (the service is not running, or is held up). */
bool read_report(const nbt::app::Lifecycle& lifecycle, uint64_t now_ms, Report* r, bool disk_due) {
  for (int memory = 1; memory >= 0; --memory) {
    if (!memory && !disk_due) break;
    char path[300], text[700];
    report_path(lifecycle, memory != 0, path, sizeof(path));
    if (!read_file(path, text, sizeof(text), NULL)) continue;
    unsigned long long stamp = 0;
    memset(r, 0, sizeof(*r));
    const int fields = sscanf(text, "%llu %23s %7s %u %u %u %d %d %u %u %u %u %u %u %419[^\n]", &stamp, r->state, r->layout,
                              &r->width, &r->height, &r->host, &r->heading, &r->live, &r->sent, &r->answered, &r->refused,
                              &r->timeouts, &r->frames, &r->yields, r->sizes);
    if (fields < 14 || r->heading < -1 || r->heading >= 360) continue;
    if (stamp > now_ms || now_ms - stamp > 12000) continue;
    for (char* p = r->state; *p; ++p)
      if (*p == '_') *p = ' ';
    return true;
  }
  return false;
}

/* A report's state in the language shown. */
const char* state_text(const char* state) {
  static const struct {
    const char* name;
    compass::TextId id;
  } kStates[] = {{"off", compass::T_ST_OFF},
                 {"no MOST channel", compass::T_ST_NO_CHANNEL},
                 {"no MOST link", compass::T_ST_NO_LINK},
                 {"no cluster terminal", compass::T_ST_NO_TERMINAL},
                 {"measuring", compass::T_ST_MEASURING},
                 {"layout unknown", compass::T_ST_NO_LAYOUT},
                 {"navigation draws", compass::T_ST_YIELDING},
                 {"cluster silent", compass::T_ST_SILENT},
                 {"drawing", compass::T_ST_DRAWING}};
  for (size_t i = 0; i < sizeof(kStates) / sizeof(kStates[0]); ++i)
    if (!strcmp(state, kStates[i].name)) return compass::tr(kStates[i].id);
  return state;
}

/* The page's lines from a report, in the language shown. */
struct Lines {
  char heading[128], cluster[160], calls[160], pictures[160], fields[2][128], status[64];
};

// LVGL retains the point arrays. Keep them alive through window.close().
struct ScreenRose : compass::Instruments {
  int position;
  Lines* lines;
  int heading;
  bool live, demo, details, about;
  lv_point_precise_t ring[rose::kRingPoints];

  static int draw(void* context, const nbt::ui::DrawContext& w) {
    namespace d = nbt::ui::draw;
    ScreenRose& v = *static_cast<ScreenRose*>(context);
    const int height = w.bottom - w.top;
    const int radius = height / 2 - d::px(10);
    if (radius < 16) return 0;
    const int cy = w.top + height / 2;
    const Lines& l = *v.lines;
    if (v.about) {
      const int x = (w.left + w.right) / 2;
      return label(w, "Compass Dev", w.fonts.title, w.colors.foreground, x, cy - d::px(48)) &&
             label(w, compass::tr(compass::T_MODS), w.fonts.line, w.colors.muted, x, cy - d::px(12)) &&
             label(w, "@teezyyoxo", w.fonts.item, v.prefs.accent(0x37c2ff), x, cy + d::px(8)) &&
             label(w, compass::tr(compass::T_ORIGINAL), w.fonts.line, w.colors.foreground, x, cy + d::px(47)) ? 0 : -1;
    }
    if (v.details) {
      const int x = w.left + d::px(10);
      const char* text[] = {l.heading, l.cluster, l.calls, l.pictures, l.fields[0], l.fields[1]};
      const int rows = l.fields[1][0] ? 6 : l.fields[0][0] ? 5 : l.pictures[0] ? 4 : l.calls[0] ? 3 : l.cluster[0] ? 2 : 1;
      int y = cy - (rows * d::px(22) + d::px(8)) / 2;
      for (int i = 0; i < rows; ++i) {
        if (*text[i] && !d::label(w.screen, text[i], i ? w.fonts.line : w.fonts.item,
                                 i ? w.colors.muted : w.colors.foreground, x, y, w.right - x)) return -1;
        y += d::px(i ? 22 : 30);
      }
      return 0;
    }

    const bool active = v.live || v.demo;
    const bool valid = compass::screen_heading(v.heading);
    if (valid && v.prefs.view == compass::kTape) return v.tape(w, v.position, active);
    if (valid && v.prefs.view >= compass::kRose) return v.nav(w, v.prefs.view, v.position, active);
    if (!valid && v.prefs.view != compass::kDial) {
      return d::paragraph(w.screen, l.heading, w.fonts.item, w.colors.muted,
                          w.left, cy - d::px(12), w.right - w.left, 2) ? 0 : -1;
    }
    const int gap = d::px(32);
    const int column = d::text_width("888", w.fonts.code) + d::px(24);
    const int free_space = w.right - w.left - height - gap - column;
    const int cx = w.left + height / 2 + (free_space > 0 ? free_space / 2 : 0);
    const rose::Box box = {cx, cy, radius};
    hud::Point marks[rose::kRingPoints];
    if (!rose::ring(box, 0, marks, rose::kRingPoints)) return -1;
    for (unsigned i = 0; i < rose::kRingPoints; ++i) {
      v.ring[i].x = marks[i].x;
      v.ring[i].y = marks[i].y;
    }
    if (!path(w.screen, v.ring, rose::kRingPoints, d::px(2), w.colors.muted)) return -1;
    for (int i = 0; i < 8; ++i) {
      const hud::Point p = compass::screen_point(radius * 96 / 100, i * 45);
      const char* name = rose::abbreviation(i);
      const int width = d::text_width(name, w.fonts.line);
      if (!d::label(w.screen, name, w.fonts.line, i == 0 ? 0xff673c : w.colors.foreground,
                    cx + p.x - width / 2, cy + p.y - d::px(9), width + d::px(3))) return -1;
    }
    if (valid && v.pointer(w, cx, cy, radius, v.position, active)) return -1;
    const int x = cx + height / 2 + gap;
    if (!valid) {
      return d::paragraph(w.screen, l.heading, w.fonts.item, w.colors.muted,
                          x, cy - d::px(24), w.right - x, 3) ? 0 : -1;
    }

    char degrees[8];
    snprintf(degrees, sizeof(degrees), "%03d", v.heading);
    const char* name = rose::abbreviation(rose::sector(v.heading));
    const int digits = d::text_width(degrees, w.fonts.code);
    const int unit = d::text_width("°", w.fonts.title);
    const int cardinal = d::text_width(name, w.fonts.title);
    const int mid = x + column / 2;
    const int start = mid - (digits + unit) / 2;
    const int top = cy - d::px(46);
    if (!d::label(w.screen, degrees, w.fonts.code, w.colors.foreground, start, top, digits + d::px(3)) ||
        !d::label(w.screen, "°", w.fonts.title, w.colors.foreground, start + digits, top + d::px(5), unit + d::px(3)) ||
        !d::label(w.screen, name, w.fonts.title, active ? v.prefs.accent(0x37c2ff) : w.colors.muted,
                  mid - cardinal / 2, cy + d::px(13), cardinal + d::px(3))) return -1;
    return 0;
  }
};

void fill_lines(const Report* r, bool service_missing, Lines* out) {
  memset(out, 0, sizeof(*out));
  if (!r) {
    nbt::ui::textf(out->heading, sizeof(out->heading), compass::tr(service_missing ? compass::T_NO_REPORT : compass::T_STARTING));
    snprintf(out->status, sizeof(out->status), "Waiting");
    return;
  }
  char a[64], b[64];
  if (r->heading >= 0) {
    const char* name = rose::abbreviation(rose::sector(r->heading));
    snprintf(a, sizeof(a), "%03d %s", r->heading, name);
    nbt::ui::textf(out->heading, sizeof(out->heading), compass::tr(r->live ? compass::T_HEADING_LIVE : compass::T_HEADING_SAVED), a);
    snprintf(out->status, sizeof(out->status), "%03d %s, %s", r->heading, name, r->state); /* ASCII: NBT Manager's */
  } else {
    nbt::ui::textf(out->heading, sizeof(out->heading), compass::tr(compass::T_HEADING_NONE));
    snprintf(out->status, sizeof(out->status), "%s", r->state);
  }
  if (r->host) {
    snprintf(b, sizeof(b), "%04x, %s %ux%u", r->host, r->layout, r->width, r->height);
    nbt::ui::textf(out->cluster, sizeof(out->cluster), compass::tr(compass::T_CLUSTER_AT), state_text(r->state), b);
  } else if (!strcmp(r->state, "no cluster terminal")) {
    nbt::ui::textf(out->cluster, sizeof(out->cluster), compass::tr(compass::T_NO_TERMINAL));
  } else {
    nbt::ui::textf(out->cluster, sizeof(out->cluster), compass::tr(compass::T_CLUSTER), state_text(r->state));
  }
  snprintf(a, sizeof(a), "%u/%u", r->sent, r->answered);
  snprintf(b, sizeof(b), "%u/%u", r->refused, r->timeouts);
  nbt::ui::textf(out->calls, sizeof(out->calls), compass::tr(compass::T_CALLS), a, b);
  snprintf(a, sizeof(a), "%u", r->frames);
  snprintf(b, sizeof(b), "%u", r->yields);
  nbt::ui::textf(out->pictures, sizeof(out->pictures), compass::tr(compass::T_PICTURES), a, b);
  /* The cluster's fields over two lines, cut between two of them. */
  const char* rest = r->sizes;
  for (int line = 0; line < 2 && *rest; ++line) {
    size_t length = strlen(rest), cut = length;
    const size_t room = line == 0 ? 72 : 84; /* the first line has the label */
    if (length > room) {
      cut = room;
      while (cut && rest[cut] != ' ') --cut;
      if (!cut) cut = room;
    }
    char part[100];
    snprintf(part, sizeof(part), "%.*s%s", static_cast<int>(cut), rest, line == 1 && cut < length ? " ..." : "");
    if (line == 0)
      nbt::ui::textf(out->fields[0], sizeof(out->fields[0]), compass::tr(compass::T_FIELDS), part);
    else
      snprintf(out->fields[1], sizeof(out->fields[1]), "%s", part);
    rest += cut;
    while (*rest == ' ') ++rest;
  }
}

/* The background service: no screen, no input. */
int run_service(nbt::app::Lifecycle& lifecycle) {
  Compass& compass = *new Compass; /* large (its queue of calls): not on the stack */
  compass.start(&lifecycle, nbt::app::monotonic_ms());
  nbt::app::log_info("ready, service, caps %s", lifecycle.bridge_caps());
  if (!lifecycle.send_ready()) return 1;
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    compass.step(now);
    bool changed = false;
    lifecycle.tick(now, NULL, &changed);
    if (changed) compass.apply_settings(now);
    compass.publish(now);
    struct pollfd p;
    p.fd = compass.fd();
    p.events = POLLIN;
    p.revents = 0;
    if (p.fd >= 0)
      (void)poll(&p, 1, 20);
    else
      usleep(200000);
  }
  compass.stop();
  compass.forget_report();
  lifecycle.close_fds();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  /* 1. The bridge: NBT Manager's descriptors, the launch mode, the settings. */
  nbt::app::log_init("compass");
  nbt::app::Lifecycle lifecycle;
  const int started = lifecycle.init(argc, argv);
  if (started != 0) return started;
  nbt::app::log_install_crash_handlers();
  nbt::app::log_set_debug(!strcmp(lifecycle.settings().get("debug_log", "off"), "on"));

  if (lifecycle.is_service()) return run_service(lifecycle);

  /* 2. The screen: the window on a user launch; a health check draws off
   * screen. */
  nbt::ui::Window window;
  const nbt::ui::WindowConfig look = {"Compass", 0, 0, false, &compass_fonts, 0};
  if (!window.open(lifecycle, look)) return 1;

  /* Without a service (an older manager) this process draws on the cluster
   * while it is open. */
  const bool own = lifecycle.is_user_mode() && !lifecycle.has_cap("service");
  Compass& compass = *new Compass;
  if (own) compass.start(&lifecycle, nbt::app::monotonic_ms());

  nbt::app::log_info("ready, %dx%d, caps %s%s", window.width(), window.height(), lifecycle.bridge_caps(),
                     own ? ", drawing on the cluster from the screen process" : "");
  if (!lifecycle.send_ready()) return 1;

  nbt::ui::Page page;
  Lines lines;
  ScreenRose dial = {};
  dial.position = dial.heading = -1;
  dial.lines = &lines;
  char pref_path[300], pref_text[64], header[96];
  const bool remember = lifecycle.is_user_mode() && *lifecycle.data_dir();
  path_in(lifecycle, "display-v1", pref_path, sizeof(pref_path));
  compass::Preferences stored = {};
  if (remember && read_file(pref_path, pref_text, sizeof(pref_text), NULL) &&
      sscanf(pref_text, "%1d %1d %1d %1d", &stored.view, &stored.color, &stored.motion, &stored.pointer) == 4 &&
      stored.valid()) dial.prefs = stored;
  const compass::Preferences original = dial.prefs;
  compass::Motion motion;
  nbt::ui::ItemList<6> settings;
  bool menu = false;
  size_t focus = 0;
  uint64_t disk_at = 0;
  nbt::app::log_info("view: %s, %s, %s, %s", compass::view_name(original.view), original.palette(),
                     original.motion ? "direct" : "smooth", compass::needle(original.pointer).name);
  nbt::ui::Custom custom = {&ScreenRose::draw, NULL, &dial, 1};
  fill_lines(NULL, false, &lines);
  Report latest;
  memset(&latest, 0, sizeof(latest));
  uint64_t filled_at = 0, latest_at = 0, started_at = nbt::app::monotonic_ms();
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    window.poll(now);
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
      const nbt::ui::Action action = window.handle(page, event);
      if (action.kind == nbt::ui::Action::kQuit) {
        nbt::app::log_info("BACK held: closing");
        lifecycle.request_stop();
      }
      if (dial.about) {
        if (event.key == nbt::ui::kNavBack || event.key == nbt::ui::kNavTap ||
            event.key == nbt::ui::kNavSelect || event.key == nbt::ui::kNavOption) {
          dial.about = false;
          menu = true;
          ++custom.key;
          nbt::app::log_info("about: closed");
        }
        continue;
      }
      if (event.key == nbt::ui::kNavOption || (!menu && event.key == nbt::ui::kNavHold)) {
        menu = !menu;
        focus = 0;
        ++custom.key;
        nbt::app::log_info("settings: %s", menu ? "open" : "closed");
        continue;
      }
      if (menu) {
        focus = page.focus;
        if (event.key == nbt::ui::kNavBack ||
            (action.kind == nbt::ui::Action::kChoose && action.index == 5)) {
          menu = false;
          nbt::app::log_info("settings: closed");
        } else if (action.kind == nbt::ui::Action::kChoose && action.index == 4) {
          dial.about = true;
          menu = false;
          focus = 4;
          nbt::app::log_info("about: open");
        } else if (action.kind == nbt::ui::Action::kChoose ||
                   event.key == nbt::ui::kNavLeft || event.key == nbt::ui::kNavRight) {
          if (action.kind == nbt::ui::Action::kChoose) focus = action.index;
          dial.prefs.change(focus, event.key == nbt::ui::kNavLeft ? -1 : 1);
          nbt::app::log_info("display: %s, %s, %s, %s", compass::view_name(dial.prefs.view),
                             dial.prefs.palette(), dial.prefs.motion ? "direct" : "smooth",
                             compass::needle(dial.prefs.pointer).name);
        }
        ++custom.key;
        continue;
      }
      bool details = dial.details;
      switch (event.key) {
        case nbt::ui::kNavSelect:
        case nbt::ui::kNavTap: details = !details; break;
        case nbt::ui::kNavNext:
        case nbt::ui::kNavRight:
        case nbt::ui::kNavPrev:
        case nbt::ui::kNavLeft:
          if (!details) {
            const bool next = event.key == nbt::ui::kNavNext || event.key == nbt::ui::kNavRight;
            dial.prefs.change(0, next ? 1 : -1);
            ++custom.key;
            nbt::app::log_info("view: %s", compass::view_name(dial.prefs.view));
          }
          break;
        case nbt::ui::kNavBack: details = false; break;
        default: break;
      }
      if (details != dial.details) {
        dial.details = details;
        ++custom.key;
        nbt::app::log_info("screen: %s", details ? "details" : "compass");
      }
    }
    if (own) compass.step(now);

    if (!filled_at || now - filled_at >= 32) {
      filled_at = now;
      /* A report read while it is written is empty: the last one stays for
       * a few seconds. */
      Report fresh;
      const bool disk_due = !disk_at || now - disk_at >= 500;
      if (disk_due) disk_at = now;
      if (own) {
        compass.report(&latest);
        latest_at = now;
      } else if (lifecycle.is_user_mode() && read_report(lifecycle, now, &fresh, disk_due)) {
        latest = fresh;
        latest_at = now;
      }
      const bool have = latest_at && now - latest_at < 4000;
      Lines next;
      fill_lines(have ? &latest : NULL, !have && now - started_at > 12000, &next);
      const int heading = have ? latest.heading : -1;
      const bool live = have && latest.live;
      if ((dial.details || heading < 0) && memcmp(&lines, &next, sizeof(lines))) ++custom.key;
      if (live != dial.live) ++custom.key;
      const bool demo = !strcmp(lifecycle.settings().get("demo", "off"), "on");
      if (dial.demo != demo) ++custom.key;
      dial.demo = demo;
      motion.follow(heading, !dial.prefs.motion && ((live && dial.live) || demo), now);
      lines = next;
      dial.live = live;
    }
    const int position = motion.position(now);
    const int shown = position < 0 ? -1 : ((position + 50) / 100) % 360;
    if (!dial.about && !dial.details && dial.position != position) ++custom.key;
    dial.position = position;
    dial.heading = shown;
    page = nbt::ui::Page();
    if (menu) {
      settings.clear();
      settings.add(compass::tr(compass::T_STYLE), nbt::ui::kItemEntry, compass::view_name(dial.prefs.view));
      settings.add(compass::tr(compass::T_COLOR), nbt::ui::kItemEntry, dial.prefs.palette());
      settings.add(compass::tr(compass::T_MOTION), nbt::ui::kItemEntry,
                   dial.prefs.motion ? compass::tr(compass::T_DIRECT) : compass::tr(compass::T_SMOOTH));
      settings.add(compass::tr(compass::T_NEEDLE), nbt::ui::kItemEntry, compass::needle(dial.prefs.pointer).name);
      settings.add(compass::tr(compass::T_ABOUT), nbt::ui::kItemAction);
      settings.add(compass::tr(compass::T_DONE), nbt::ui::kItemAction);
      page.title = compass::tr(compass::T_SETTINGS);
      page.items = &settings;
      page.focus = focus;
      page.hint = compass::tr(compass::T_MENU_HINT);
    } else if (dial.about) {
      page.title = compass::tr(compass::T_ABOUT);
      page.hint = compass::tr(compass::T_ABOUT_HINT);
      page.custom = &custom;
    } else {
      page.title = compass::tr(dial.details ? compass::T_DETAILS : compass::T_TITLE);
      if (dial.details) {
        page.status = compass::tr(own ? compass::T_ROLE_SCREEN : compass::T_ROLE_SERVICE);
      } else {
        const char* state = dial.demo ? compass::tr(compass::T_DEMO) :
            dial.live || dial.heading < 0 ? "" : compass::tr(compass::T_SAVED);
        snprintf(header, sizeof(header), "%s%s%s   %d/%d", state, *state ? "   " : "",
                 compass::view_name(dial.prefs.view), dial.prefs.view + 1, compass::kViews);
        page.status = header;
      }
      page.custom = &custom;
      page.hint = compass::tr(dial.details ? compass::T_DETAILS_HINT : compass::T_DIAL_HINT);
    }

    bool changed = false;
    lifecycle.tick(now, lines.status, &changed);
    if (changed && own) compass.apply_settings(now);
    if (changed) nbt::app::log_set_debug(!strcmp(lifecycle.settings().get("debug_log", "off"), "on"));
    (void)lifecycle.consume_show_requested();

    window.show(page, now);
    const unsigned interval = own ? 20 : (menu || dial.details || dial.about ? 100 : 33);
    const uint64_t took = nbt::app::monotonic_ms() - now;
    window.wait(took < interval ? interval - static_cast<unsigned>(took) : 1);
  }

  if (own) compass.stop();
  window.close();
  if (remember && dial.prefs.differs(original)) {
    snprintf(pref_text, sizeof(pref_text), "%d %d %d %d\n", dial.prefs.view, dial.prefs.color,
             dial.prefs.motion, dial.prefs.pointer);
    write_file(pref_path, pref_text);
  }
  lifecycle.close_fds();
  return 0;
}
