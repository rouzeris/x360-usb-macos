// SPDX-License-Identifier: GPL-2.0-or-later
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <dlfcn.h>
#include <iostream>
#include <sstream>
using Callback = void (*)(void *);
void event(void *) {}
struct Event {
  unsigned id, type, index, extra;
  double t;
  float value;
  char rest[60];
};
static_assert(sizeof(Event) == 88);
int main() {
  auto lib = dlopen("./Replay.dylib", RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    puts(dlerror());
    return 1;
  }
  auto init = (bool (*)(double, Callback, Callback))dlsym(lib, "Initialize");
  auto tick = (void (*)())dlsym(lib, "Update");
  auto dispose = (bool (*)())dlsym(lib, "Dispose");
  auto send = (void (*)(int, unsigned char *, int))dlsym(lib, "inject");
  auto count = (unsigned (*)())dlsym(lib, "RWController_GetCount");
  auto read = (unsigned (*)(Event *, unsigned))dlsym(
      lib, "RWController_GetElementEvents");
  assert(init && tick && dispose && send && count && read);
  assert(init(0, event, event));
  unsigned char on[] = {8, 128}, off[] = {8, 0};
  send(0, on, 2);
  send(1, on, 2);
  tick();
  assert(count() == 2);
  float actual[2] = {}, expected[2] = {};
  auto check = [&] {
    tick();
    for (int tries = 0; tries < 50; tries++) {
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, .001, false);
      Event e[64];
      auto n = read(e, 64);
      for (unsigned j = 0; j < n; j++) {
        auto &v = e[j];
        assert(v.id < 2);
        if (v.type == 3 && v.index == 0)
          actual[v.id] = v.value;
      }
      if (fabs(actual[0] - expected[0]) < .0001 &&
          fabs(actual[1] - expected[1]) < .0001)
        return;
    }
    fprintf(stderr, "axes %f %f expected %f %f\n", actual[0], actual[1],
            expected[0], expected[1]);
    abort();
  };
  auto input = [&](int i, int x, int y, int rx, int ry, int a, int b, int lt,
                   int rt) {
    unsigned char packet[29] = {0, 1, 0, 240, 0, 19};
    int fields[] = {a, b,      lt, rt,      x,  x >> 8,
                    y, y >> 8, rx, rx >> 8, ry, ry >> 8};
    std::copy_n(fields, 12, packet + 6);
    send(i, packet, 29);
    expected[i] = std::max(-32767, x) / 32767.f;
  };
  std::string line;
  int reports = 0;
  while (std::getline(std::cin, line)) {
    std::istringstream row(line);
    int t, h, x, y, rx, ry, b6, b7, lt, rt;
    std::string type;
    if (!(row >> t >> h >> type >> x >> y >> rx >> ry >> b6 >> b7 >> lt >>
          rt) ||
        type != "input")
      continue;
    assert(h == 1 || h == 2);
    input(h - 1, x, y, rx, ry, b6, b7, lt, rt);
    check();
    reports++;
  }
  assert(reports == 10);
  puts("10 USB reports checked through Rewired");
  input(0, 32767, 0, 0, 0, 0, 0, 0, 0);
  input(1, -32767, 0, 0, 0, 0, 0, 0, 0);
  check();
  double start = CFAbsoluteTimeGetCurrent();
  int i = 0;
  while (CFAbsoluteTimeGetCurrent() - start < 6.0 || i < 10) {
    input(1, -32767, (i++ % 350) * 50, 0, 0, 0, 0, 0, 0);
    check();
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, .016, false);
  }
  fprintf(stderr, "%.2f seconds held across %d updates\n",
          CFAbsoluteTimeGetCurrent() - start, i);
  input(1, 0, 0, 0, 0, 0, 0, 0, 0);
  check();
  input(0, 0, 0, 0, 0, 0, 0, 0, 0);
  check();
  auto axis = (float (*)(int, int))dlsym(lib, "axisForTest");
  assert(axis);
  for (int r = 0; r < 3; r++) {
    input(0, 0, 0, 0, 0, 4, 0, r == 1 ? 0 : 255, r == 1 ? 255 : 0);
    input(1, 0, 0, 0, 0, 8, 0, r == 0 ? 255 : 0, r == 0 ? 0 : 255);
    check();
    assert(axis(0, 0) == -1 && axis(1, 0) == 1);
    assert(axis(0, 1) == (r != 1) && axis(0, 2) == (r == 1));
    assert(axis(1, 1) == (r == 0) && axis(1, 2) == (r != 0));
    input(0, 0, 0, 0, 0, 0, 0, 0, 0);
    check();
    assert(!axis(0, 0) && !axis(0, 1) && !axis(0, 2) && axis(1, 0) == 1 &&
           axis(1, 1) + axis(1, 2) == 1);
    input(1, 0, 0, 0, 0, 0, 0, 0, 0);
    check();
    assert(!axis(1, 0) && !axis(1, 1) && !axis(1, 2));
  }
  puts("D-pad release, paired LT, paired RT and mixed triggers passed on "
       "snapshots");
  send(0, off, 2);
  tick();
  assert(count() == 1);
  send(1, off, 2);
  tick();
  assert(!count());
  assert(dispose());
  puts("Long hold, independent releases and disconnects passed");
}
