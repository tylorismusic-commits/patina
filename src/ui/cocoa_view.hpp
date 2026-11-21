// Patina — Cocoa view host
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <memory>

namespace patina {

class Shared;
struct PanelState;
class Panel;

// Hosts the cairo Panel inside an NSView.  Patina's panel draws straight from
// Shared/PanelState, so there is no value-sync callback: the view just ticks
// the panel and repaints.  The optional pre-tick hook lets the editor apply
// deferred UI resets (state loads) on the drawing thread.
class CocoaView {
public:
  CocoaView();
  ~CocoaView();
  CocoaView(const CocoaView&) = delete;
  CocoaView& operator=(const CocoaView&) = delete;

  void setContent(Panel* panel, Shared* shared, PanelState* state);
  void setPreTick(std::function<void()> hook);
  void attach(void* parentNsView);
  void detach();
  void resize(int width, int height);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace patina
