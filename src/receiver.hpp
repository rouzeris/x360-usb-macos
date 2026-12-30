#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
#include "x360/protocol.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <libusb.h>
#include <mutex>
#include <thread>

namespace {
struct Pad {
  bool online = false, announced = false;
  GamepadState state{};
};
Pad pads[4];
std::mutex lock, lifecycle;
std::atomic<bool> done{true}, ready{false};

void acceptPacket(int index, const unsigned char *data, int n) {
  std::lock_guard guard(lock);
  auto &pad = pads[index];
  if (X360::classify(data, n) == X360::Kind::Presence) {
    pad.online = X360::present(data);
    if (!pad.online)
      pad.state = {};
  } else if (X360::parseInput(data, n, pad.state))
    pad.online = true;
}

struct Slot {
  int id = 0, iface = 0, in = 0, out = 0;
  bool pending = false, lit = false;
  unsigned char buf[32]{};
  libusb_transfer *tr = nullptr;
};
static void LIBUSB_CALL receive(libusb_transfer *tr) {
  auto &s = *static_cast<Slot *>(tr->user_data);
  s.pending = false;
  if (tr->status == LIBUSB_TRANSFER_COMPLETED)
    acceptPacket(s.id - 1, tr->buffer, tr->actual_length);
  else if (tr->status != LIBUSB_TRANSFER_CANCELLED) {
    fprintf(stderr, "slot %d USB status %d\n", s.id, tr->status);
    done = 1;
  }
  if (!done) {
    s.pending = libusb_submit_transfer(tr) == 0;
    if (!s.pending)
      done = 1;
  }
}

void check(int rc, const char *op) {
  if (rc < 0) {
    fprintf(stderr, "TwoPads %s: %s\n", op, libusb_error_name(rc));
    throw rc;
  }
}
void run() {
  libusb_context *ctx = nullptr;
  libusb_device_handle *h = nullptr;
  libusb_config_descriptor *cfg = nullptr;
  Slot slots[4];
  int count = 0;
  try {
    check(libusb_init_context(&ctx, nullptr, 0), "init");
    h = libusb_open_device_with_vid_pid(ctx, 0x045e, 0x0719);
    if (!h)
      check(LIBUSB_ERROR_NO_DEVICE, "receiver unavailable");
    check(libusb_get_config_descriptor(libusb_get_device(h), 0, &cfg),
          "descriptor");
    int active = 0;
    check(libusb_get_configuration(h, &active), "get configuration");
    if (active != cfg->bConfigurationValue)
      check(LIBUSB_ERROR_NOT_FOUND, "inactive configuration");
    for (int i = 0; i < cfg->bNumInterfaces && count < 4; i++) {
      if (!cfg->interface[i].num_altsetting)
        continue;
      auto &a = cfg->interface[i].altsetting[0];
      if (a.bInterfaceClass != 255 || a.bInterfaceSubClass != 93 ||
          a.bInterfaceProtocol != 129)
        continue;
      auto &s = slots[count];
      s.id = count + 1;
      s.iface = a.bInterfaceNumber;
      for (int j = 0; j < a.bNumEndpoints; j++) {
        auto &ep = a.endpoint[j];
        if ((ep.bmAttributes & 3) != 3)
          continue;
        (ep.bEndpointAddress & 128 ? s.in : s.out) = ep.bEndpointAddress;
      }
      if (!s.in || !s.out)
        check(LIBUSB_ERROR_NOT_FOUND, "endpoints");
      check(libusb_claim_interface(h, s.iface),
            "receiver in use, leaving owner alone");
      count++;
    }
    if (count != 4)
      check(LIBUSB_ERROR_NOT_FOUND, "expected four slots");
    for (int i = 0; i < count; i++) {
      auto &s = slots[i];
      s.tr = libusb_alloc_transfer(0);
      if (!s.tr)
        check(LIBUSB_ERROR_NO_MEM, "transfer");
      libusb_fill_interrupt_transfer(s.tr, h, s.in, s.buf, 32, receive, &s, 0);
      check(libusb_submit_transfer(s.tr), "start");
      s.pending = true;
      auto q = X360::presenceQuery();
      int bytes = 0;
      int rc =
          libusb_interrupt_transfer(h, s.out, q.data(), q.size(), &bytes, 500);
      check(rc, "presence");
    }
    ready = true;
    fprintf(stderr, "TwoPads ready, four USB slots open\n");
  } catch (int) {
    done = true;
  }
  if (cfg)
    libusb_free_config_descriptor(cfg);
  auto pump = [&] {
    timeval timeout{0, 50000};
    int rc = libusb_handle_events_timeout(ctx, &timeout);
    if (rc < 0 && rc != LIBUSB_ERROR_INTERRUPTED)
      done = 1;
  };
  while (!done) {
    pump();
    // Write outside the libusb callback. A synchronous transfer can dispatch
    // more input.
    for (int i = 0; i < count && !done; i++) {
      bool online;
      {
        std::lock_guard guard(lock);
        online = pads[i].online;
      }
      auto &slot = slots[i];
      if (!online) {
        slot.lit = false;
        continue;
      }
      if (slot.lit)
        continue;
      slot.lit = true;
      auto ring = X360::ringLight(i);
      int bytes = 0;
      int result = libusb_interrupt_transfer(h, slot.out, ring.data(),
                                             ring.size(), &bytes, 150);
      if (result < 0)
        fprintf(stderr, "Ring light %d failed: %s\n", i + 1,
                libusb_error_name(result));
    }
  }
  done = 1;
  ready = false;
  for (auto &s : slots)
    if (s.pending)
      libusb_cancel_transfer(s.tr);
  while (std::any_of(slots, slots + count,
                     [](const Slot &s) { return s.pending; }))
    pump();
  for (int i = 0; i < count; i++) {
    auto &s = slots[i];
    if (s.tr)
      libusb_free_transfer(s.tr);
    libusb_release_interface(h, s.iface);
  }
  if (h)
    libusb_close(h);
  if (ctx)
    libusb_exit(ctx);
  std::lock_guard guard(lock);
  for (auto &p : pads) {
    p.online = false;
    p.state = {};
  }
}
struct Worker {
  std::thread thread;
  void stop() {
    done = true;
    if (thread.joinable())
      thread.join();
    std::lock_guard guard(lock);
    for (auto &p : pads)
      p = {};
  }
  ~Worker() { stop(); }
} worker;
[[maybe_unused]] void startReceiver() {
  std::lock_guard guard(lifecycle);
  worker.stop();
  ready = false;
  done = false;
  try {
    worker.thread = std::thread(run);
  } catch (...) {
    done = true;
    fprintf(stderr, "TwoPads cannot start worker\n");
  }
}
void stopReceiver() {
  std::lock_guard guard(lifecycle);
  worker.stop();
}
} // namespace

#define API extern "C" __attribute__((visibility("default")))
#ifndef REPLAY_ONLY
API bool TwoPadsPrepare() {

  if (done)
    startReceiver();
  for (int i = 0; i < 400 && !done && !ready; i++)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  return ready && !done;
}
API void TwoPadsFinish() { stopReceiver(); }
#endif
