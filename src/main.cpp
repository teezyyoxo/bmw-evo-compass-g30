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
    snprintf(out, size, "/dev/shmem/nbt-compass-report");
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
        reported_at_(0) {}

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

  /* The service's report for the screen, once a second (in the data folder:
   * every 5 s, with the heartbeat kept up). */
  void publish(uint64_t now_ms) {
    if (reported_at_ && now_ms - reported_at_ < (memory_ ? 1000u : 5000u)) return;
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
};

/* The service's latest report; false when there is none or it is older
 * than 12 s (the service is not running, or is held up). */
bool read_report(const nbt::app::Lifecycle& lifecycle, uint64_t now_ms, Report* r) {
  for (int memory = 1; memory >= 0; --memory) {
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
struct ScreenRose {
  Lines* lines;
  int heading;
  bool live;
  lv_point_precise_t ring[rose::kRingPoints], needle[5];

  static bool stroke(lv_obj_t* screen, const lv_point_precise_t* points, unsigned count,
                     unsigned width, uint32_t color) {
    lv_obj_t* path = lv_line_create(screen);
    if (!path) return false;
    lv_obj_set_pos(path, 0, 0);
    lv_obj_set_style_line_color(path, lv_color_hex(color), 0);
    lv_obj_set_style_line_width(path, width, 0);
    lv_obj_set_style_line_rounded(path, true, 0);
    lv_line_set_points(path, points, count);
    return true;
  }

  static int draw(void* context, const nbt::ui::DrawContext& w) {
    namespace d = nbt::ui::draw;
    ScreenRose& v = *static_cast<ScreenRose*>(context);
    const int height = w.bottom - w.top;
    const int radius = height / 2 - d::px(10);
    if (radius < 16) return 0;
    const int cx = w.left + height / 2, cy = w.top + height / 2;
    const rose::Box box = {cx, cy, radius};
    hud::Point marks[rose::kRingPoints];
    if (!rose::ring(box, 0, marks, rose::kRingPoints)) return -1;
    for (unsigned i = 0; i < rose::kRingPoints; ++i) {
      v.ring[i].x = marks[i].x;
      v.ring[i].y = marks[i].y;
    }
    if (!stroke(w.screen, v.ring, rose::kRingPoints, d::px(2), w.colors.muted)) return -1;
    for (int i = 0; i < 8; ++i) {
      const hud::Point p = compass::screen_point(radius * 96 / 100, i * 45);
      const char* name = rose::abbreviation(i);
      const int width = d::text_width(name, w.fonts.line);
      if (!d::label(w.screen, name, w.fonts.line, i == 0 ? 0xff673c : w.colors.foreground,
                    cx + p.x - width / 2, cy + p.y - d::px(9), width + d::px(3))) return -1;
    }
    if (compass::screen_heading(v.heading)) {
      const int angles[] = {0, 144, 180, 216, 0};
      const int lengths[] = {62, 36, 14, 36, 62};
      for (int i = 0; i < 5; ++i) {
        const hud::Point p = compass::screen_point(radius * lengths[i] / 100, v.heading + angles[i]);
        v.needle[i].x = cx + p.x;
        v.needle[i].y = cy + p.y;
      }
      if (!stroke(w.screen, v.needle, 5, d::px(4), v.live ? 0x37c2ff : w.colors.muted)) return -1;
    }
    const int x = w.left + height + d::px(14);
    const Lines& l = *v.lines;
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
  dial.heading = -1;
  dial.lines = &lines;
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
    }
    if (own) compass.step(now);

    if (!filled_at || now - filled_at >= 500) {
      filled_at = now;
      /* A report read while it is written is empty: the last one stays for
       * a few seconds. */
      Report fresh;
      if (own) {
        compass.report(&latest);
        latest_at = now;
      } else if (lifecycle.is_user_mode() && read_report(lifecycle, now, &fresh)) {
        latest = fresh;
        latest_at = now;
      }
      const bool have = latest_at && now - latest_at < 4000;
      Lines next;
      fill_lines(have ? &latest : NULL, !have && now - started_at > 12000, &next);
      const int heading = have ? latest.heading : -1;
      const bool live = have && latest.live;
      if (heading != dial.heading || live != dial.live || memcmp(&lines, &next, sizeof(lines))) ++custom.key;
      lines = next;
      dial.heading = heading;
      dial.live = live;
    }
    page = nbt::ui::Page();
    page.title = compass::tr(compass::T_TITLE);
    page.status = compass::tr(own ? compass::T_ROLE_SCREEN : compass::T_ROLE_SERVICE);
    page.custom = &custom;
    page.hint = nbt::ui::kit::word(nbt::ui::kit::K_HOLD_BACK_HINT);

    bool changed = false;
    lifecycle.tick(now, lines.status, &changed);
    if (changed && own) compass.apply_settings(now);
    if (changed) nbt::app::log_set_debug(!strcmp(lifecycle.settings().get("debug_log", "off"), "on"));
    (void)lifecycle.consume_show_requested();

    window.show(page, now);
    window.wait(own ? 20 : 250);
  }

  if (own) compass.stop();
  window.close();
  lifecycle.close_fds();
  return 0;
}
