// Copyright 2026, Mozc contributors.
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//     * Redistributions of source code must retain the above copyright notice,
// this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above copyright
// notice, this list of conditions and the following disclaimer in the
// documentation and/or other materials provided with the distribution.
//     * Neither the name of Google Inc. nor the names of its contributors may
// be used to endorse or promote products derived from this software without
// specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.

#ifndef MOZC_WIN32_TIP_TIP_VOICE_INPUT_CLIENT_H_
#define MOZC_WIN32_TIP_TIP_VOICE_INPUT_CLIENT_H_

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "win32/tip/tip_voice_input_controller.h"
#include "win32/tip/tip_voice_input_frame.h"

namespace mozc {
namespace win32 {
namespace tsf {

// Named-pipe client that outbound-connects the TIP to the local Hapemos
// voice service, reads wire-protocol v1 frames, and queues them for
// delivery on the TSF UI thread via a posted window message.
// DR: docs/dr/voice-ipc-bridge.md
//
// Threading model:
//  - A single worker thread owns all pipe I/O (connect retry with
//    backoff, HELLO/FOCUS writes, frame reads).
//  - Decoded service events are pushed to a bounded queue and the
//    deliver_window is notified with PostMessage(deliver_message).
//  - The UI thread drains the queue with PopEvent() and applies them
//    through TipTextService::HandleVoiceInputEvent.
//  - Pipe loss poisons the stream; the worker reconnects and sets the
//    disconnect flag so the UI thread can invalidate stale voice state.
//
// This class never logs transcript text and never exposes a listening
// endpoint.
class TipVoiceInputClient {
 public:
  static constexpr wchar_t kDefaultPipeName[] =
      L"\\\\.\\pipe\\HapemosVoiceInput";
  // Bound queued undelivered events; excess is dropped (fail safe: the
  // service owns generation ordering, dropped events look stale).
  static constexpr size_t kMaxPendingEvents = 64;

  TipVoiceInputClient() = default;
  TipVoiceInputClient(const TipVoiceInputClient&) = delete;
  TipVoiceInputClient& operator=(const TipVoiceInputClient&) = delete;
  ~TipVoiceInputClient();

  // Starts the worker thread. deliver_window must outlive the client and
  // receive deliver_message on the TSF UI thread.
  void Start(HWND deliver_window, UINT deliver_message,
             const std::wstring& pipe_name = kDefaultPipeName);
  void Stop();
  bool running() const { return running_.load(); }

  // UI thread: drains one queued service event.
  std::optional<TipVoiceInputEvent> PopEvent();

  // UI thread: returns true once after a pipe disconnect was observed,
  // so the caller can invalidate in-progress voice composition.
  bool ConsumeDisconnectFlag();

  // UI thread: queue a FOCUS report for the worker to send.
  void ReportFocus(bool focused);

 private:
  void WorkerMain(std::wstring pipe_name);
  bool ConnectAndServe(const std::wstring& pipe_name);
  void EnqueueEvent(const TipVoiceInputEvent& event);

  HWND deliver_window_ = nullptr;
  UINT deliver_message_ = 0;

  std::thread worker_;
  std::atomic<bool> running_{false};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> disconnect_observed_{false};

  std::mutex queue_mutex_;
  std::deque<TipVoiceInputEvent> pending_events_;

  std::mutex send_mutex_;
  std::deque<std::string> pending_sends_;
};

}  // namespace tsf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_TIP_TIP_VOICE_INPUT_CLIENT_H_
