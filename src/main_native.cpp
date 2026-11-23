// Native interop binari. Ishlatish:
//   program --state <papka> [--auto-confirm=accept|reject]
// stdin/stdout: COBS kadrlari (docs/protocol-v0.2.md). stderr: tashxis log'i ("PAIR CODE ####").
#include <stdio.h>
#include <string.h>
#include "device.h"
#include "native_hal.h"

using namespace kalit;
using namespace kalit::native;

int main(int argc, char** argv) {
  std::string state = "./state";
  Press press = Press::Short;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) state = argv[++i];
    else if (strcmp(argv[i], "--auto-confirm=accept") == 0) press = Press::Short;
    else if (strcmp(argv[i], "--auto-confirm=reject") == 0) press = Press::Long;
    else {
      fprintf(stderr, "usage: %s --state <dir> [--auto-confirm=accept|reject]\n", argv[0]);
      return 2;
    }
  }
  StdioLink link;
  OsRng rng;
  FileStore store(state);
  SteadyClock clock;
  AutoButton button(clock, press);
  NullLed led;
  StderrLog log;
  Device device(link, rng, store, button, clock, led, log);
  device.begin();
  log.line("KALIT READY");
  while (!link.eof) device.loop();
  return 0;
}
