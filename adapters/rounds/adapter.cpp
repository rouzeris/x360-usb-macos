// SPDX-License-Identifier: GPL-2.0-or-later
#include "receiver.hpp"
namespace {
struct Options {
  uint16_t rate;
  int32_t xinput, mfi, sleep;
};
struct Info {
  char name[128], location[128], serial[64];
  uint16_t vendor, product;
  uint32_t version;
  uint16_t driver, transport;
  uint32_t buttons, axes;
};
static_assert(sizeof(Info) == 340 && sizeof(Options) == 16);
using Frame = std::array<int16_t, 21>;
Frame encode(const GamepadState &p) {
  Frame f{};
  bool buttons[] = {p.dpadUp,     p.dpadDown,    p.dpadLeft,  p.dpadRight,
                    p.start,      p.select,      p.thumbLeft, p.thumbRight,
                    p.bumperLeft, p.bumperRight, p.guide,     p.a,
                    p.b,          p.x,           p.y};
  for (int i = 0; i < 15; i++)
    f[i] = buttons[i] ? 32767 : -32767;
  auto axis = [](int v) { return std::max(-32767, v); };
  auto trigger = [](int v) { return (v * 65534 + 511) / 1023 - 32767; };
  f[15] = axis(p.stickLeftX);
  f[16] = -axis(p.stickLeftY);
  f[17] = axis(p.stickRightX);
  f[18] = -axis(p.stickRightY);
  f[19] = trigger(p.triggerLeft);
  f[20] = trigger(p.triggerRight);
  return f;
}

} // namespace

API void InControl_Init(Options) {
  if (done)
    startReceiver();
}
API void InControl_Stop() { stopReceiver(); }
API void InControl_GetVersionInfo(uint32_t *v) {
  v[0] = 1;
  v[1] = v[2] = v[3] = 0;
}
API int InControl_GetDeviceEvents(uint32_t **out) {
  static thread_local uint32_t words[6];
  std::lock_guard guard(lock);
  int n = 0;
  for (bool online : {true, false}) {
    int start = n++;
    words[start] = 0;
    for (int i = 0; i < 4; i++) {
      auto &p = pads[i];
      if (p.online == online && p.announced != online) {
        fprintf(stderr, "TwoPads slot %d %s\n", i + 1,
                online ? "connected" : "disconnected");
        words[n++] = i + 1;
        words[start]++;
        p.announced = online;
      }
    }
  }
  *out = n > 2 ? words : nullptr;
  return n > 2 ? n : 0;
}
API int InControl_GetDeviceInfo(uint32_t h, Info *out) {
  std::lock_guard guard(lock);
  if (h < 1 || h > 4 || !pads[h - 1].online)
    return 0;
  *out = {"Xbox 360 Controller", "", "", 0x045e, 0x028e, 1, 1, 1, 15, 6};
  snprintf(out->location, sizeof(out->location), "Receiver slot %u", h);
  snprintf(out->serial, sizeof(out->serial), "RoundsReceiver-%u", h);
  return 1;
}
API int InControl_GetDeviceState(uint32_t h, int16_t **out) {
  static thread_local Frame frames[4];
  std::lock_guard guard(lock);
  *out = nullptr;
  if (h < 1 || h > 4 || !pads[h - 1].online)
    return 0;
  auto &f = frames[h - 1];
  f = encode(pads[h - 1].state);
  *out = f.data();
  return 1;
}
API void InControl_SetHapticState(uint32_t, uint8_t, uint8_t) {}
API void InControl_SetTriggersHapticState(uint32_t, uint8_t, uint8_t) {}
API void InControl_SetLightFlash(uint32_t, uint8_t, uint8_t) {}
API void InControl_SetLightColor(uint32_t, uint8_t, uint8_t, uint8_t) {}
API uint32_t InControl_GetAnalogGlyphName(uint32_t, uint32_t, void **p) {
  *p = nullptr;
  return 0;
}
API uint32_t InControl_GetButtonGlyphName(uint32_t, uint32_t, void **p) {
  *p = nullptr;
  return 0;
}
