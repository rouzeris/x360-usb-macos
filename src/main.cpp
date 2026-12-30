// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
extern int PlayerMain(int, const char **);
int main(int argc, const char **argv) {
  auto *plugin = dlopen("@executable_path/../PlugIns/" ADAPTER_PATH,
                        RTLD_NOW | RTLD_LOCAL);
  if (!plugin) {
    fprintf(stderr, "TwoPads load error %s\n", dlerror());
    return 2;
  }
  auto prepare = (bool (*)())dlsym(plugin, "TwoPadsPrepare");
  auto finish = (void (*)())dlsym(plugin, "TwoPadsFinish");
  if (!prepare || !finish) {
    fprintf(stderr, "TwoPads wrong adapter\n");
    return 2;
  }
  if (argc == 2 && !strcmp(argv[1], "--check-plugin"))
    return 0;
  if (!prepare()) {
    finish();
    return 3;
  }
  // Unity changes the working directory to the directory containing the .app.
  // Hold this receiver connection across normal Steam startup.
  auto *api = dlopen("@executable_path/../PlugIns/steam_api.bundle/Contents/"
                     "MacOS/libsteam_api.dylib",
                     RTLD_NOW | RTLD_LOCAL);
  auto running =
      api ? (bool (*)())dlsym(api, "SteamAPI_IsSteamRunning") : nullptr;
  if (!running) {
    fprintf(stderr, "TwoPads missing Steam client API\n");
    finish();
    return 4;
  }
  if (!running()) {
    fprintf(stderr, "Launching Steam after USB acquisition\n");
    if (system("/usr/bin/open -g /Applications/Steam.app") != 0) {
      finish();
      return 5;
    }
  }
  for (int i = 0; i < 180 && !running(); i++)
    usleep(500000);
  if (!running()) {
    fprintf(stderr, "TwoPads Steam startup timed out\n");
    finish();
    return 6;
  }
  sleep(4);
  fprintf(stderr, "Steam client ready, launching Unity\n");
  int result = PlayerMain(argc, argv);
  finish();
  return result;
}
