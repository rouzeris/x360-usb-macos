// SPDX-License-Identifier: GPL-2.0-or-later
#include "adapter.cpp"
#include <cassert>
#include <cstring>
#include <dlfcn.h>
#include <iostream>
#include <sstream>

Frame readFrame(int h) {
  int16_t *p = nullptr;
  assert(InControl_GetDeviceState(h, &p));
  Frame f;
  std::copy_n(p, 21, f.begin());
  return f;
}
int main() {
  // Load the shipped binary and check its public surface without starting USB.
  auto lib = dlopen("./InControlNative", RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    fprintf(stderr, "%s\n", dlerror());
    return 1;
  }
  auto events = (decltype(&InControl_GetDeviceEvents))dlsym(
      lib, "InControl_GetDeviceEvents");
  auto stop = (decltype(&InControl_Stop))dlsym(lib, "InControl_Stop");
  uint32_t *e;
  assert(events && stop && events(&e) == 0);
  stop();
  stop();
  dlclose(lib);
  unsigned char on[] = {8, 128}, off[] = {8, 0};
  for (int i = 0; i < 2; i++)
    acceptPacket(i, on, 2);
  assert(InControl_GetDeviceEvents(&e) == 4 && e[0] == 2 && e[1] == 1 &&
         e[2] == 2 && e[3] == 0);
  Info a, b;
  assert(InControl_GetDeviceInfo(1, &a) && InControl_GetDeviceInfo(2, &b) &&
         strcmp(a.serial, b.serial));
  int count = 0, opposing = 0, released = 0, press[2] = {}, lift[2] = {};
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream row(line);
    int t, h, x, y, rx, ry, b6, b7, lt, rt;
    std::string type;
    if (!(row >> t >> h >> type >> x >> y >> rx >> ry >> b6 >> b7 >> lt >>
          rt) ||
        type != "input")
      continue;
    assert(h == 1 || h == 2);
    unsigned char packet[29] = {0, 1, 0, 240, 0, 19};
    int fields[] = {b6, b7,     lt, rt,      x,  x >> 8,
                    y,  y >> 8, rx, rx >> 8, ry, ry >> 8};
    std::copy_n(fields, 12, packet + 6);
    Frame other = readFrame(3 - h), before = readFrame(h);
    acceptPacket(h - 1, packet, 29);
    auto now = readFrame(h);
    assert(other == readFrame(3 - h) && now[15] == std::max(x, -32767) &&
           now[16] == -std::max(y, -32767));
    assert((now[11] > 0) == bool(b7 & 16));
    press[h - 1] += now[11] > before[11];
    lift[h - 1] += now[11] < before[11];
    opposing += now[15] * other[15] < -20000 * 20000;
    released += abs(now[15]) < 10000 && abs(before[15]) >= 10000 &&
                abs(other[15]) > 20000;
    count++;
  }
  printf("%d reports, %d opposing snapshots, %d independent releases\n", count,
         opposing, released);
  assert(count == 10 && opposing && released);
  for (int i = 0; i < 2; i++)
    assert(press[i] == 1 && lift[i] == 1);
  unsigned char p[29] = {0, 1, 0, 240, 0, 19, 4, 32, 255, 0, 0, 128, 255, 127};
  acceptPacket(0, p, 29);
  auto f = readFrame(1);
  assert(f[2] > 0 && f[12] > 0 && f[15] == -32767 && f[16] == -32767 &&
         f[19] == 32767 && f[20] == -32767);
  acceptPacket(0, p, 9);
  assert(f == readFrame(1));
  acceptPacket(1, off, 2);
  int16_t *ptr;
  assert(!InControl_GetDeviceState(2, &ptr) && f == readFrame(1));
  assert(InControl_GetDeviceEvents(&e) == 3 && !e[0] && e[1] == 1 && e[2] == 2);
  acceptPacket(1, on, 2);
  assert(readFrame(2) == encode({}));
  assert(InControl_GetDeviceEvents(&e) == 3 && e[0] == 1 && e[1] == 2 && !e[2]);
  InControl_Stop();
  puts("Replay passed");
}
