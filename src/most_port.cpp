// SPDX-License-Identifier: MPL-2.0
#include "most_port.hpp"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "nbt/app/log.hpp"
#include "nbt/most_wire.h"

namespace {

const uint8_t kNavInfoFBlock = 0xCD, kNavInfoInst = 0x01;
const uint16_t kHeadingFkt = 0x203; /* GPSPositionExtension: byte 0 the heading */
const uint16_t kTerminalKey = 0x8200, kSecondTerminalKey = 0x8202;

}  // namespace

MostPort::MostPort() : fd_(-1), request_(0), result_logs_(0), second_terminal_(false) {}

bool MostPort::open() {
  const char* text = getenv("NBT_MOST_FD");
  if (!text || !*text) return false;
  char* end = NULL;
  const long fd = strtol(text, &end, 10);
  if (*end || fd < 3 || fd > 1023) return false;
  const int flags = fcntl(static_cast<int>(fd), F_GETFL);
  if (flags < 0) return false;
  (void)fcntl(static_cast<int>(fd), F_SETFL, flags | O_NONBLOCK);
  fd_ = static_cast<int>(fd);
  return true;
}

bool MostPort::send(const hud::Cmd& cmd) {
  if (fd_ < 0) return false;
  nbt_most_wire_message m;
  memset(&m, 0, sizeof(m));
  m.fblock = hud::kFBlock;
  m.inst = 0;
  m.fkt = cmd.fkt;
  m.op = hud::kOpStartResultAck;
  m.request = ++request_;
  m.data = cmd.data;
  m.length = cmd.len;
  uint8_t record[NBT_MOST_WIRE_HEADER + sizeof(cmd.data)];
  const long size = nbt_most_wire_encode_message(NBT_MOST_WIRE_SEND, &m, record, sizeof(record));
  if (size < 0) return false;
  return ::send(fd_, record, static_cast<size_t>(size), 0) == static_cast<ssize_t>(size);
}

void MostPort::pump(cluster::Engine* engine, uint64_t now_ms, Seen* seen) {
  seen->heading = false;
  if (fd_ < 0) return;
  static uint8_t record[NBT_MOST_WIRE_RECORD_MAX];
  static nbt_most_wire_entry entries[NBT_MOST_WIRE_REGISTRY_MAX];
  for (int reads = 0; reads < 64; ++reads) {
    const ssize_t got = recv(fd_, record, sizeof(record), 0);
    if (got < 0) {
      if (errno == EINTR) continue;
      return; /* nothing waits (or the bridge is gone: the heartbeat will say) */
    }
    if (got == 0) return;
    const size_t length = static_cast<size_t>(got);
    switch (nbt_most_wire_type(record, length)) {
      case NBT_MOST_WIRE_STATE: {
        nbt_most_wire_state state;
        if (nbt_most_wire_decode_state(record, length, &state)) break;
        engine->on_link(state.link == NBT_MOST_LINK_UP, state.address, now_ms);
        break;
      }
      case NBT_MOST_WIRE_REGISTRY: {
        const long count = nbt_most_wire_decode_registry(record, length, entries, NBT_MOST_WIRE_REGISTRY_MAX);
        if (count < 0) break;
        uint16_t host = 0;
        bool second = false;
        for (long i = 0; i < count && i < static_cast<long>(NBT_MOST_WIRE_REGISTRY_MAX); ++i) {
          if (entries[i].key == kTerminalKey && !host) host = entries[i].address;
          if (entries[i].key == kSecondTerminalKey) second = true;
        }
        if (second != second_terminal_) {
          second_terminal_ = second;
          nbt::app::log_info("the registry %s a second terminal 82/02", second ? "lists" : "no longer lists");
        }
        engine->on_terminal(host, now_ms);
        break;
      }
      case NBT_MOST_WIRE_MESSAGE: {
        nbt_most_wire_message m;
        if (nbt_most_wire_decode_message(record, length, &m)) break;
        if (m.fblock == kNavInfoFBlock && m.inst == kNavInfoInst && m.fkt == kHeadingFkt) {
          /* 360/256 degrees a unit, anticlockwise from north; 255: none. */
          if (m.op == hud::kOpStatus && m.length >= 7 && m.data[0] != 255) {
            seen->heading = true;
            seen->degrees = ((256 - m.data[0]) % 256) * 360 / 256;
          }
          break;
        }
        cluster::Message message;
        message.src = m.src;
        message.dst = m.dst;
        message.fblock = m.fblock;
        message.inst = m.inst;
        message.op = m.op;
        message.fkt = m.fkt;
        message.data = m.data;
        message.len = m.length;
        if (nbt::app::log_debug_enabled() && m.fblock == hud::kFBlock) {
          char hex[3 * 16 + 1];
          size_t at = 0;
          for (size_t i = 0; i < m.length && i < 16; ++i) {
            static const char kDigits[] = "0123456789abcdef";
            hex[at++] = kDigits[m.data[i] >> 4];
            hex[at++] = kDigits[m.data[i] & 15];
            hex[at++] = ' ';
          }
          hex[at] = 0;
          nbt::app::log_debug("82/%02x %04x>%04x fkt %03x op %x len %u: %s", m.inst, m.src, m.dst, m.fkt, m.op,
                              static_cast<unsigned>(m.length), hex);
        }
        engine->on_message(message, now_ms);
        break;
      }
      case NBT_MOST_WIRE_RESULT: {
        nbt_most_wire_result result;
        if (nbt_most_wire_decode_result(record, length, &result)) break;
        if (result.code != NBT_MOST_SENT) {
          if (result_logs_ < 20) {
            ++result_logs_;
            nbt::app::log_info("the bridge did not send a call: code %u", result.code);
          }
          engine->on_send_failed(now_ms);
        }
        break;
      }
      default:
        break;
    }
  }
}
