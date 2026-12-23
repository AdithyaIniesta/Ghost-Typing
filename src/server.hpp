#pragma once
#include <memory>
#include <string>

#include "session.hpp"

struct ServerOptions {
  int port = 0;  // 0 picks a free port
  bool open_browser = true;
};

// Serves the interface to this computer only and runs until the window closes
// or the person quits. `session` may be null: the start screen is shown.
int run_server(Store& store, std::unique_ptr<Session> session, const ServerOptions& options);
