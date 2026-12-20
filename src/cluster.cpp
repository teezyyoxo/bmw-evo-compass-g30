// SPDX-License-Identifier: MPL-2.0
#include "cluster.hpp"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace cluster {
namespace {

const uint64_t kSendGapMs = 11;        /* between two calls: under the bridge's 100 a second */
const uint64_t kAnswerMs = 1500;       /* an unanswered call is given up after this */
const uint64_t kMeasureAnswerMs = 400; /* a size question about a handle the cluster may not have */
const uint64_t kYieldMs = 12000;       /* silent this long after another client's last call */
const uint64_t kSilentMs = 10000;
const uint64_t kRemeasureMs = 15000;
const unsigned kSilentRounds = 3;
const int kRedrawDegrees = 2;
const int kStepDegrees = 15;

bool is_ring_node(uint16_t address) { return address >= 0x0100 && address <= 0x0FFF; }

}  // namespace

const char* state_name(State state) {
  switch (state) {
    case kOff: return "off";
    case kNoLink: return "no MOST link";
    case kNoTerminal: return "no cluster terminal";
    case kMeasuring: return "measuring";
    case kNoLayout: return "layout unknown";
    case kYielding: return "navigation draws";
    case kSilent: return "cluster silent";
    case kDrawing: return "drawing";
  }
  return "?";
}

Engine::Engine() { memset(static_cast<void*>(this), 0, sizeof(*this)); }

void Engine::init(Port* port, LogFn log, void* context) {
  memset(static_cast<void*>(this), 0, sizeof(*this));
  port_ = port;
  log_ = log;
  log_context_ = context;
  config_ = Config();
  state_ = kNoLink;
  chinese_ok_ = true;
  drawn_ = -1000;
  text_heading_ = -1000;
}

void Engine::log(bool debug, const char* fmt, ...) {
  if (!log_) return;
  char line[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  log_(log_context_, debug, line);
}

void Engine::reset(State state, uint64_t now_ms) {
  head_ = count_ = 0;
  outstanding_ = 0;
  shown_ = false;
  measuring_ = false;
  silent_rounds_ = 0;
  drawn_ = -1000;
  text_heading_ = -1000;
  last_answer_ = now_ms;
  state_ = state;
}

void Engine::set_config(const Config& config, uint64_t now_ms) {
  const bool was = config_.enabled;
  const bool relayout = config.layout != config_.layout;
  const bool relook = config.chinese != config_.chinese || config.colour != config_.colour ||
                      config.accent != config_.accent || config.north_up != config_.north_up;
  const bool resize = config.large != config_.large || config.line != config_.line || config.dial != config_.dial;
  config_ = config;
  if (!config.enabled) {
    if (was) blank();
    reset(kOff, now_ms);
    return;
  }
  if (config.chinese) chinese_ok_ = true;
  if (!was || relayout) {
    if (was) blank();
    reset(up_ ? (host_ ? kMeasuring : kNoTerminal) : kNoLink, now_ms);
    if (up_ && host_) measure(now_ms);
  } else if (relook || resize) {
    if (resize && handles_.frame) fit();
    shown_ = false; /* drawn again whole, with its texts */
  }
}

void Engine::on_link(bool up, uint16_t self, uint64_t now_ms) {
  if (up == up_ && self == self_) return;
  up_ = up;
  self_ = up ? self : 0;
  log(false, "MOST link %s", up ? "up" : "down");
  if (!config_.enabled) return;
  reset(up ? (host_ ? kMeasuring : kNoTerminal) : kNoLink, now_ms);
  if (up && host_) measure(now_ms);
}

void Engine::on_terminal(uint16_t host, uint64_t now_ms) {
  if (host && !is_ring_node(host)) host = 0;
  if (host == host_) return;
  host_ = host;
  if (host)
    log(false, "cluster terminal 82/00 at device %04x", host);
  else
    log(false, "no device hosts the cluster terminal 82/00");
  if (!config_.enabled || !up_) return;
  reset(host ? kMeasuring : kNoTerminal, now_ms);
  if (host) measure(now_ms);
}

void Engine::on_send_failed(uint64_t now_ms) {
  (void)now_ms;
  ++counters_.failed;
  if (outstanding_ > 0) --outstanding_;
  if (state_ == kDrawing) shown_ = false;
}

void Engine::set_heading(int degrees, bool live) {
  target_ = rose::wrap(degrees);
  have_heading_ = true;
  live_ = live;
}

bool Engine::push(const hud::Cmd& cmd) {
  if (count_ == kQueue) return false;
  queue_[(head_ + count_) % kQueue] = cmd;
  ++count_;
  return true;
}

void Engine::pump(uint64_t now_ms) {
  if (!count_ || outstanding_ >= kWindow) return;
  if (last_send_ && now_ms - last_send_ < kSendGapMs) return;
  const hud::Cmd& cmd = queue_[head_];
  const bool sent = port_ && port_->send(cmd);
  head_ = (head_ + 1) % kQueue;
  --count_;
  last_send_ = now_ms;
  if (!sent) {
    ++counters_.failed;
    return;
  }
  remember(cmd, now_ms);
  ++counters_.sent;
  ++outstanding_;
}

void Engine::measure(uint64_t now_ms) {
  head_ = count_ = 0;
  outstanding_ = 0;
  measuring_ = true;
  state_ = kMeasuring;
  measured_at_ = now_ms;
  last_answer_ = now_ms;
  static const uint16_t kKey[4] = {5, 6, 0x1F, 0x20};
  hud::Cmd cmd;
  for (size_t i = 0; i < 4; ++i) {
    sizes_w_[kKey[i]] = sizes_h_[kKey[i]] = 0;
    hud::get_size(&cmd, kKey[i]);
    push(cmd);
  }
  if (config_.scan && !scanned_) {
    log(false, "asking the size of handles %02x-%02x (setting Scan handles)", kScanFirst, kScanLast);
    for (uint16_t h = kScanFirst; h <= kScanLast; ++h) {
      if (h == 5 || h == 6 || h == 0x1F || h == 0x20) continue;
      hud::get_size(&cmd, h);
      push(cmd);
    }
  }
}

void Engine::fit() {
  dial_box_ = dial::fit(width_ ? width_ : 221, height_ ? height_ : 158, config_.large ? 100 : 85);
  if (layout_ == kLayoutPlane) {
    /* 221 x 158, seen whole on an F30: the large picture fills its height. */
    box_.cx = config_.large ? 110 : 116;
    box_.cy = config_.large ? 82 : 90;
    box_.r = config_.large ? 70 : 50;
  } else if (width_ >= 170 && height_ >= 120) {
    box_.cx = 120; /* the cluster's own field */
    box_.cy = 70;
    box_.r = 50;
  } else if (!width_ || !height_ || (width_ >= 118 && width_ <= 134 && height_ >= 70 && height_ <= 84)) {
    box_.cx = 60; /* the small field (the windscreen display's) */
    box_.cy = 40;
    box_.r = 25;
  } else {
    box_.r = (width_ < height_ ? width_ : height_) * 2 / 5;
    box_.cx = width_ / 2;
    box_.cy = height_ / 2;
  }
}

void Engine::decide(uint64_t now_ms) {
  measuring_ = false;
  if (config_.scan && !scanned_) {
    scanned_ = true;
    unsigned found = 0;
    for (unsigned h = kScanFirst; h <= kScanLast; ++h)
      if (sizes_w_[h] && sizes_h_[h]) ++found;
    log(false, "scan done: %u handles have a size", found);
  }
  const bool classic = (sizes_w_[5] && sizes_h_[5]) || (sizes_w_[6] && sizes_h_[6]);
  const bool plane = sizes_w_[0x1F] && sizes_h_[0x1F];
  Layout layout = config_.layout;
  if (layout == kLayoutAuto) {
    if (sizes_w_[0x1F] == 221 && sizes_h_[0x1F] == 158)
      layout = kLayoutPlane;
    else if (classic)
      layout = kLayoutClassic;
    else if (plane)
      layout = kLayoutPlane;
  }
  if (layout == kLayoutAuto) {
    ++measure_tries_;
    wait_until_ = now_ms + (measure_tries_ < 6 ? 5000u * measure_tries_ : 30000u);
    if (measure_tries_ == 1)
      log(false, "the cluster gave no picture size: nothing is drawn (setting Cluster layout chooses one)");
    state_ = kNoLayout;
    return;
  }
  measure_tries_ = 0;
  layout_ = layout;
  static const Handles kClassic = {1, 2, 3, 4, 5, 6};
  static const Handles kPlane = {0x17, 0x1A, 0x1B, 0x1C, 0x1F, 0x20};
  handles_ = layout == kLayoutPlane ? kPlane : kClassic;
  const uint16_t first = handles_.a, second = handles_.b;
  const uint16_t w = sizes_w_[first] ? sizes_w_[first] : sizes_w_[second];
  const uint16_t h = sizes_h_[first] ? sizes_h_[first] : sizes_h_[second];
  if (w != width_ || h != height_ || state_ != kDrawing) {
    width_ = w;
    height_ = h;
    fit();
    log(false, "layout %s, picture buffer %ux%u: compass at %d,%d radius %d", layout == kLayoutPlane ? "plane" : "classic",
        w, h, box_.cx, box_.cy, box_.r);
  }
  shown_ = false;
  visible_ = handles_.b;
  state_ = kDrawing;
}

void Engine::text(uint16_t handle, const char* value, bool chinese) {
  hud::Cmd cmd;
  const bool ok = (chinese || layout_ != kLayoutPlane) ? hud::set_text_utf16(&cmd, handle, value)
                                                       : hud::set_text_latin(&cmd, handle, value);
  if (ok) push(cmd);
}

void Engine::queue_texts(bool force) {
  const int heading = drawn_ < 0 ? 0 : drawn_;
  if (!force && !texts_stale_ && heading == text_heading_) return;
  const bool chinese = config_.chinese && chinese_ok_;
  if (config_.dial) {
    /* The degrees are in the dial: the top line stays empty, and the
     * direction's name (东北, NE) goes where the degrees were, top right. */
    if (force || texts_stale_) {
      text(handles_.street, "", chinese);
      text(handles_.unit, "", false);
    }
    if (!have_heading_) {
      if (force || texts_stale_) text(handles_.distance, "---", false);
    } else {
      const int sector = rose::sector(heading);
      if (force || texts_stale_ || text_heading_ < 0 || rose::sector(text_heading_) != sector)
        text(handles_.distance, chinese ? rose::name_zh(sector) : rose::abbreviation(sector), chinese);
    }
    text_heading_ = heading;
    texts_stale_ = false;
    return;
  }
  if (!have_heading_) {
    if (force || texts_stale_) {
      text(handles_.street, chinese ? "\xE6\x8C\x87\xE5\x8D\x97\xE9\x92\x88" : "Compass", chinese);
      text(handles_.distance, "---", false);
      text(handles_.unit, "", false);
    }
  } else {
    const int sector = rose::sector(heading);
    const bool moved = force || texts_stale_ || text_heading_ < 0 || rose::sector(text_heading_) != sector;
    if (moved) {
      text(handles_.street, chinese ? rose::name_zh(sector) : rose::name_en(sector), chinese);
      text(handles_.unit, rose::abbreviation(sector), false);
    }
    char degrees[16];
    snprintf(degrees, sizeof(degrees), "%03d", rose::wrap(heading));
    text(handles_.distance, degrees, false);
  }
  text_heading_ = heading;
  texts_stale_ = false;
}

/* The picture's items into the hidden buffer, then the swap. */
void Engine::queue_picture(int heading) {
  const uint16_t target = visible_ == handles_.a ? handles_.b : handles_.a;
  rose::Shape shapes[rose::kMaxShapes];
  const uint8_t dim = config_.colour == 3 ? 4 : 3;
  hud::Cmd cmd;
  uint16_t item = 0;
  size_t n;
  if (config_.dial) {
    dial::Look look;
    look.north_up = config_.north_up;
    look.chinese = config_.chinese;
    look.have_heading = have_heading_;
    look.main = config_.colour;
    look.accent = config_.accent;
    const size_t count = dial::build(dial_box_, heading, look, polys_, dial::kMaxPolys);
    int colour = -1;
    bool width = false;
    for (size_t i = 0; i < count; ++i) {
      const dial::Poly& p = polys_[i];
      if (p.line) {
        if (!width) { /* once, for the ring's lines */
          hud::set_line_width(&cmd, target, config_.line ? config_.line : 4);
          push(cmd);
          width = true;
        }
      } else if (p.colour != colour) {
        colour = p.colour;
        hud::set_fill_color(&cmd, target, p.colour);
        push(cmd);
      }
      if (hud::add_polygon(&cmd, target, item, p.points, p.count, p.line)) {
        push(cmd);
        ++item;
      }
    }
    n = 0;
  } else if (config_.line) {
    /* The ring and its ticks: one line, under the filled shapes. */
    hud::Point points[rose::kRingPoints];
    const size_t count = rose::ring(box_, heading, points, rose::kRingPoints);
    hud::set_line_width(&cmd, target, config_.line);
    push(cmd);
    if (count && hud::add_polygon(&cmd, target, item, points, count, true)) {
      push(cmd);
      ++item;
    }
    n = rose::build_inside(box_, heading, config_.colour, dim, shapes, rose::kMaxShapes);
  } else {
    n = rose::build(box_, heading, config_.colour, dim, shapes, rose::kMaxShapes);
  }
  int colour = -1;
  for (size_t i = 0; i < n; ++i) {
    if (shapes[i].colour != colour) {
      colour = shapes[i].colour;
      hud::set_fill_color(&cmd, target, shapes[i].colour);
      push(cmd);
    }
    if (hud::add_polygon(&cmd, target, item, shapes[i].points, shapes[i].count)) {
      push(cmd);
      ++item;
    }
  }
  hud::switch_visibility(&cmd, visible_, target);
  push(cmd);
  hud::remove_all(&cmd, visible_);
  push(cmd);
  visible_ = target;
  drawn_ = heading;
  ++counters_.frames;
}

/* Everything from nothing: the panel and the texts on, both buffers in a
 * known state, the picture. */
void Engine::queue_show() {
  hud::Cmd cmd;
  hud::set_visibility(&cmd, handles_.frame, true);
  push(cmd);
  hud::set_visibility(&cmd, handles_.street, true);
  push(cmd);
  hud::set_visibility(&cmd, handles_.distance, true);
  push(cmd);
  hud::set_visibility(&cmd, handles_.unit, true);
  push(cmd);
  drawn_ = have_heading_ ? target_ : 0;
  queue_texts(true);
  hud::remove_all(&cmd, handles_.a);
  push(cmd);
  hud::remove_all(&cmd, handles_.b);
  push(cmd);
  hud::set_visibility(&cmd, handles_.a, false);
  push(cmd);
  hud::set_visibility(&cmd, handles_.b, true);
  push(cmd);
  visible_ = handles_.b;
  queue_picture(drawn_);
  shown_ = true;
}

void Engine::blank() {
  if (!port_ || !up_ || !host_ || !handles_.frame || state_ == kYielding) return;
  if (!shown_ && state_ != kDrawing) return;
  head_ = count_ = 0;
  hud::Cmd cmd;
  hud::remove_all(&cmd, handles_.a);
  port_->send(cmd);
  hud::remove_all(&cmd, handles_.b);
  port_->send(cmd);
  const uint16_t texts[3] = {handles_.street, handles_.distance, handles_.unit};
  for (size_t i = 0; i < 3; ++i) {
    const bool ok = layout_ == kLayoutPlane ? hud::set_text_latin(&cmd, texts[i], "") : hud::set_text_utf16(&cmd, texts[i], "");
    if (ok) port_->send(cmd);
  }
  hud::set_visibility(&cmd, handles_.a, false);
  port_->send(cmd);
  hud::set_visibility(&cmd, handles_.b, true); /* as the car's navigation leaves them */
  port_->send(cmd);
  hud::set_visibility(&cmd, handles_.frame, false);
  port_->send(cmd);
  counters_.sent += 8;
  shown_ = false;
  log(false, "compass taken off the cluster");
}

void Engine::sizes_text(char* out, size_t size) const {
  size_t at = 0;
  if (size) out[0] = 0;
  for (unsigned h = kScanFirst; h <= kScanLast;) {
    if (!sizes_w_[h] || !sizes_h_[h]) {
      ++h;
      continue;
    }
    unsigned last = h;
    while (last < kScanLast && sizes_w_[last + 1] == sizes_w_[h] && sizes_h_[last + 1] == sizes_h_[h]) ++last;
    char one[32];
    int n;
    if (last > h)
      n = snprintf(one, sizeof(one), "%s%02x-%02x:%ux%u", at ? " " : "", h, last, static_cast<unsigned>(sizes_w_[h]),
                   static_cast<unsigned>(sizes_h_[h]));
    else
      n = snprintf(one, sizeof(one), "%s%02x:%ux%u", at ? " " : "", h, static_cast<unsigned>(sizes_w_[h]),
                   static_cast<unsigned>(sizes_h_[h]));
    if (n <= 0 || at + static_cast<size_t>(n) >= size) break;
    memcpy(out + at, one, static_cast<size_t>(n) + 1);
    at += static_cast<size_t>(n);
    h = last + 1;
  }
}

void Engine::remember(const hud::Cmd& cmd, uint64_t now_ms) {
  recent_[recent_next_] = cmd;
  recent_at_[recent_next_] = now_ms ? now_ms : 1;
  recent_next_ = (recent_next_ + 1) % kRecent;
}

/* A call of ours as the bridge shows it again: from this client's address,
 * or the same bytes as one sent in the last seconds. */
bool Engine::ours(const Message& m, uint64_t now_ms) const {
  if (self_ && m.src == self_) return true;
  for (size_t i = 0; i < kRecent; ++i) {
    if (!recent_at_[i] || now_ms - recent_at_[i] > 3000) continue;
    if (recent_[i].fkt == m.fkt && recent_[i].len == m.len && !memcmp(recent_[i].data, m.data, m.len)) return true;
  }
  return false;
}

void Engine::on_message(const Message& m, uint64_t now_ms) {
  if (m.fblock == 0x52 && m.fkt == 0xCFF) {
    remeasure_ = true; /* the guidance moved between the cluster and the windscreen display */
    return;
  }
  if (m.fblock != hud::kFBlock || m.inst != 0) return;
  const uint16_t handle = m.len >= 2 ? hud::be16(m.data) : 0;
  const bool answer = m.op == hud::kOpResultAck || m.op == hud::kOpErrorAck || m.op == hud::kOpError;
  if (answer && self_ && m.dst == self_ && m.src == host_) {
    last_answer_ = now_ms;
    silent_rounds_ = 0;
    if (outstanding_ > 0) --outstanding_;
    ++counters_.answered;
    if (m.op != hud::kOpResultAck) {
      ++counters_.refused;
      if (m.fkt == hud::kGetSize) {
        log(true, "no size for a handle (function %03x, op %x)", m.fkt, m.op);
        return;
      }
      if (counters_.refused <= 40)
        log(false, "the cluster refused function %03x (op %x, %u bytes, first %04x)", m.fkt, m.op, static_cast<unsigned>(m.len),
            handle);
      if (m.fkt == hud::kSetText && config_.chinese && chinese_ok_) {
        chinese_ok_ = false;
        texts_stale_ = true;
        log(false, "a text was refused: the direction's name in English from now on");
      }
      return;
    }
    if (m.fkt == hud::kGetSize) {
      uint16_t h = 0, w = 0, ht = 0;
      if (!hud::parse_size(m.data, m.len, &h, &w, &ht)) {
        log(false, "a size answer of %u bytes", static_cast<unsigned>(m.len));
        return;
      }
      if (h <= kScanLast) {
        sizes_w_[h] = w;
        sizes_h_[h] = ht;
      }
      if (w && ht && (measuring_ || w != width_ || ht != height_)) log(false, "handle %02x: %ux%u", h, w, ht);
      if (!measuring_ && state_ == kDrawing && h == handles_.a && w && ht && (w != width_ || ht != height_)) {
        width_ = w;
        height_ = ht;
        fit();
        shown_ = false;
        log(false, "the picture buffer is now %ux%u: compass at %d,%d radius %d", w, ht, box_.cx, box_.cy, box_.r);
      }
    }
    return;
  }
  /* A call to the terminal that is not ours: the car's navigation (or
   * another application) draws. It has the cluster. */
  if (m.op <= 8 && self_ && !ours(m, now_ms) && m.fkt >= 0x200 && m.fkt != hud::kGetSize) {
    if (state_ != kYielding) {
      ++counters_.yields;
      log(false, "another client draws on the cluster (function %03x): waiting", m.fkt);
    }
    if (config_.enabled && up_ && host_) {
      head_ = count_ = 0;
      outstanding_ = 0;
      shown_ = false;
      state_ = kYielding;
    }
    yield_until_ = now_ms + kYieldMs;
  }
}

void Engine::tick(uint64_t now_ms) {
  if (!config_.enabled) {
    state_ = kOff;
    return;
  }
  if (!up_) {
    state_ = kNoLink;
    return;
  }
  if (!host_) {
    state_ = kNoTerminal;
    return;
  }
  if (state_ == kYielding) {
    if (now_ms < yield_until_) return;
    log(false, "the cluster is free again");
    measure(now_ms);
  }
  if (state_ == kSilent || state_ == kNoLayout) {
    if (now_ms < wait_until_) return;
    measure(now_ms);
  }

  /* Calls the cluster did not answer. */
  if (outstanding_ > 0) {
    const uint64_t since = last_answer_ > last_send_ ? last_answer_ : last_send_;
    if (now_ms - since > (measuring_ ? kMeasureAnswerMs : kAnswerMs)) {
      counters_.timeouts += static_cast<uint32_t>(outstanding_);
      outstanding_ = 0;
      if (!measuring_ && ++silent_rounds_ >= kSilentRounds) {
        log(false, "the cluster does not answer: waiting %u s", static_cast<unsigned>(kSilentMs / 1000));
        reset(kSilent, now_ms);
        wait_until_ = now_ms + kSilentMs;
        return;
      }
    }
  }
  pump(now_ms);
  if (count_ || outstanding_) return;

  if (state_ == kMeasuring) {
    decide(now_ms);
    return;
  }
  if (state_ != kDrawing) return;
  if (remeasure_ || now_ms - measured_at_ > kRemeasureMs) {
    remeasure_ = false;
    measured_at_ = now_ms;
    hud::Cmd cmd;
    hud::get_size(&cmd, handles_.a);
    push(cmd);
    return;
  }
  if (!shown_) {
    queue_show();
    return;
  }
  const int goal = have_heading_ ? target_ : 0;
  const int delta = rose::turn(drawn_, goal);
  const int size = delta < 0 ? -delta : delta;
  if (size >= kRedrawDegrees) {
    const int step = size > 120 ? delta : delta > kStepDegrees ? kStepDegrees : delta < -kStepDegrees ? -kStepDegrees : delta;
    queue_picture(rose::wrap(drawn_ + step));
    queue_texts(false);
  } else if (texts_stale_) {
    queue_texts(true);
  }
}

}  // namespace cluster
