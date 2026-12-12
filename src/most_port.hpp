// SPDX-License-Identifier: MPL-2.0
/* The application's end of NBT Manager's MOST bridge (capability `most`,
 * the datagram socket NBT_MOST_FD; the manager's docs/most-bridge.md): calls
 * to the cluster's terminal go out as SEND records, the link's state, the
 * registry and the messages the package may receive come in. */
#ifndef COMPASS_MOST_PORT_HPP
#define COMPASS_MOST_PORT_HPP

#include <stdint.h>

#include "cluster.hpp"

class MostPort : public cluster::Port {
 public:
  MostPort();
  /* From NBT_MOST_FD; false when the capability was not granted. */
  bool open();
  int fd() const { return fd_; }
  bool send(const hud::Cmd& cmd);

  /* What came besides the cluster's messages. */
  struct Seen {
    bool heading; /* the car's heading arrived */
    int degrees;  /* clockwise from north */
  };
  /* Reads everything waiting and hands it to `engine`. */
  void pump(cluster::Engine* engine, uint64_t now_ms, Seen* seen);

 private:
  int fd_;
  uint32_t request_;
  unsigned result_logs_;
  bool second_terminal_;
};

#endif
