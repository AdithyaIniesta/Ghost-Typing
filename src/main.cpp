#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "platform.hpp"
#include "server.hpp"
#include "session.hpp"

namespace fs = std::filesystem;

namespace {

const char* const kUsage =
    "Ghost Type " GHOST_TYPE_VERSION
    " - type over the code in a Jupyter notebook\n\n"
    "Usage:\n"
    "  ghost_type                                open the start screen\n"
    "  ghost_type <input.ipynb> [output.ipynb]   type a notebook\n\n"
    "The default output is <input>_typed.ipynb, next to the input.\n\n"
    "Options:\n"
    "  --no-browser    print the address instead of opening a window\n"
    "  --port <n>      use this port instead of a free one\n"
    "  --help          show this text\n"
    "  --version       show the version\n";

int parse_port(const std::string& text) {
  try {
    std::size_t used = 0;
    const int port = std::stoi(text, &used);
    if (used == text.size() && port > 0 && port < 65536) return port;
  } catch (const std::exception&) {
  }
  throw std::runtime_error("--port needs a number from 1 to 65535");
}

}  // namespace

int main(int argc, char** argv) {
  platform::prepare_console();
  try {
    ServerOptions options;
    std::vector<std::string> files;
    const std::vector<std::string> arguments = platform::arguments(argc, argv);
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      const std::string& argument = arguments[i];
      if (argument == "--help" || argument == "-h") {
        std::cout << kUsage;
        return EXIT_SUCCESS;
      }
      if (argument == "--version") {
        std::cout << GHOST_TYPE_VERSION << "\n";
        return EXIT_SUCCESS;
      }
      if (argument == "--no-browser") {
        options.open_browser = false;
      } else if (argument == "--port") {
        if (++i == arguments.size()) throw std::runtime_error("--port needs a number from 1 to 65535");
        options.port = parse_port(arguments[i]);
      } else if (argument.rfind("--", 0) == 0) {
        throw std::runtime_error("Unknown option " + argument + ". Run ghost_type --help");
      } else {
        files.push_back(argument);
      }
    }
    if (files.size() > 2) throw std::runtime_error("Give one input and at most one output. Put quotes around paths with spaces");

    Store store(platform::data_folder());
    std::unique_ptr<Session> session;
    if (!files.empty()) {
      const fs::path input = fs::u8path(files[0]);
      const fs::path output = files.size() == 2 ? fs::u8path(files[1]) : Session::default_output(input);
      session = std::make_unique<Session>(input, output, store);
    }
    return run_server(store, std::move(session), options);
  } catch (const std::exception& error) {
    platform::show_error(error.what());
    return EXIT_FAILURE;
  }
}
