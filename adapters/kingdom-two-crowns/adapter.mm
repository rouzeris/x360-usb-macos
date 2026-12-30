// SPDX-License-Identifier: GPL-2.0-or-later
#include "receiver.hpp"
#import <GameController/GameController.h>
#include <chrono>
#include <dlfcn.h>
#include <string>
namespace {
using Callback = void (*)(void *);
struct Native {
  bool (*initialize)(double, Callback, Callback) = nullptr;
  void (*update)() = nullptr;
  bool (*dispose)() = nullptr;
  void *handle = nullptr;
  bool load() {
    if (!handle) {
      Dl_info self{};
      if (!dladdr((void *)&worker, &self))
        return false;
      std::string path(self.dli_fname);
      path.resize(path.rfind('/') + 1);
      handle = dlopen((path + "Original.dylib").c_str(),
                      RTLD_LOCAL | RTLD_NOW | RTLD_FIRST);
      if (!handle) {
        fprintf(stderr, "TwoPads unable to load Rewired: %s\n", dlerror());
        return false;
      }
      initialize = (decltype(initialize))dlsym(handle, "Initialize");
      update = (decltype(update))dlsym(handle, "Update");
      dispose = (decltype(dispose))dlsym(handle, "Dispose");
    }
    return initialize && update && dispose;
  }
} native;
GCController *controllers[4];
bool active = false;
void apply(GCExtendedGamepad *g, const GamepadState &p) {
  auto axis = [](int v) { return std::max(-32767, v) / 32767.f; };
  [g.leftThumbstick setValueForXAxis:axis(p.stickLeftX)
                               yAxis:axis(p.stickLeftY)];
  [g.rightThumbstick setValueForXAxis:axis(p.stickRightX)
                                yAxis:axis(p.stickRightY)];
  [g.dpad setValueForXAxis:p.dpadRight - p.dpadLeft
                     yAxis:p.dpadUp - p.dpadDown];
  [g.leftTrigger setValue:p.triggerLeft / 1023.f];
  [g.rightTrigger setValue:p.triggerRight / 1023.f];
  [g.buttonA setValue:p.a];
  [g.buttonB setValue:p.b];
  [g.buttonX setValue:p.x];
  [g.buttonY setValue:p.y];
  [g.leftShoulder setValue:p.bumperLeft];
  [g.rightShoulder setValue:p.bumperRight];
  [g.leftThumbstickButton setValue:p.thumbLeft];
  [g.rightThumbstickButton setValue:p.thumbRight];
  [g.buttonMenu setValue:p.start];
  [g.buttonOptions setValue:p.select];
}
void syncControllers() {
  // Keep the receiver mutex out of application callbacks.
  Pad frame[4];
  {
    std::lock_guard guard(lock);
    std::copy_n(pads, 4, frame);
  }
  auto center = [NSNotificationCenter defaultCenter];
  for (int i = 0; i < 4; i++) {
    if (frame[i].online && !controllers[i]) {
      controllers[i] = [GCController controllerWithExtendedGamepad];
      controllers[i].playerIndex = (GCControllerPlayerIndex)i;
      [center postNotificationName:GCControllerDidConnectNotification
                            object:controllers[i]];
      fprintf(stderr, "TwoPads slot %d connected\n", i + 1);
    } else if (!frame[i].online && controllers[i]) {
      [center postNotificationName:GCControllerDidDisconnectNotification
                            object:controllers[i]];
      controllers[i] = nil;
      fprintf(stderr, "TwoPads slot %d disconnected\n", i + 1);
    }
  }
  native.update();
  for (int i = 0; i < 4; i++)
    if (controllers[i])
      apply(controllers[i].extendedGamepad, frame[i].state);
}
} // namespace
API bool Initialize(double time, Callback add, Callback remove) {
  if (!native.load() || !native.initialize(time, add, remove))
    return false;
  active = true;
#ifndef REPLAY_ONLY
  if (done)
    startReceiver();
  fprintf(stderr, "Adapter registered with Rewired\n");
#endif
  return true;
}
API void Update() {
  @autoreleasepool {
    if (active)
      syncControllers();
  }
}
API bool Dispose() {
  if (!active)
    return false;
  active = false;
  stopReceiver();
  @autoreleasepool {
    syncControllers();
  }
  return native.dispose();
}
#ifdef REPLAY_ONLY
API float axisForTest(int slot, int axis) {
  auto g = controllers[slot].extendedGamepad;
  switch (axis) {
  case 0:
    return g.dpad.xAxis.value;
  case 1:
    return g.leftTrigger.value;
  case 2:
    return g.rightTrigger.value;
  default:
    return g.leftThumbstick.xAxis.value;
  }
}
API void inject(int i, unsigned char *p, int n) { acceptPacket(i, p, n); }
#endif
