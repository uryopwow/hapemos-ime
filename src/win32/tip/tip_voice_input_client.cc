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

#include "win32/tip/tip_voice_input_client.h"

#include <utility>

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

constexpr DWORD kReconnectBackoffMs = 3000;
constexpr DWORD kReadPollMs = 200;
constexpr size_t kReadChunkSize = 4096;

// Wraps the transport frame: BE u32 length + payload.
std::string WrapFrame(const std::string& payload) {
  std::string out;
  const uint32_t len = static_cast<uint32_t>(payload.size());
  out.reserve(kVoiceInputFramePrefixSize + len);
  for (int shift = 24; shift >= 0; shift -= 8) {
    out.push_back(static_cast<char>(len >> shift));
  }
  out.append(payload);
  return out;
}

}  // namespace

TipVoiceInputClient::~TipVoiceInputClient() { Stop(); }

void TipVoiceInputClient::Start(HWND deliver_window, UINT deliver_message,
                                const std::wstring& pipe_name) {
  if (running_.exchange(true)) {
    return;
  }
  deliver_window_ = deliver_window;
  deliver_message_ = deliver_message;
  stop_requested_ = false;
  worker_ = std::thread(&TipVoiceInputClient::WorkerMain, this, pipe_name);
}

void TipVoiceInputClient::Stop() {
  stop_requested_ = true;
  if (worker_.joinable()) {
    worker_.join();
  }
  running_ = false;
}

std::optional<TipVoiceInputEvent> TipVoiceInputClient::PopEvent() {
  std::lock_guard<std::mutex> lock(queue_mutex_);
  if (pending_events_.empty()) {
    return std::nullopt;
  }
  TipVoiceInputEvent event = std::move(pending_events_.front());
  pending_events_.pop_front();
  return event;
}

bool TipVoiceInputClient::ConsumeDisconnectFlag() {
  return disconnect_observed_.exchange(false);
}

void TipVoiceInputClient::ReportFocus(bool focused) {
  std::lock_guard<std::mutex> lock(send_mutex_);
  // Keep only the latest focus report: intermediate states are stale
  // before the worker can send them.
  pending_sends_.clear();
  pending_sends_.push_back(EncodeVoiceFocus(focused));
}

void TipVoiceInputClient::EnqueueEvent(const TipVoiceInputEvent& event) {
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    if (pending_events_.size() >= kMaxPendingEvents) {
      pending_events_.pop_front();
    }
    pending_events_.push_back(event);
  }
  if (::IsWindow(deliver_window_)) {
    ::PostMessageW(deliver_window_, deliver_message_, 0, 0);
  }
}

void TipVoiceInputClient::WorkerMain(std::wstring pipe_name) {
  while (!stop_requested_.load()) {
    if (!ConnectAndServe(pipe_name)) {
      // connect/read failure or poisoned stream
      disconnect_observed_ = true;
      for (DWORD elapsed = 0;
           elapsed < kReconnectBackoffMs && !stop_requested_.load();
           elapsed += 50) {
        ::Sleep(50);
      }
    }
  }
}

bool TipVoiceInputClient::ConnectAndServe(const std::wstring& pipe_name) {
  // Bounded connect wait: WaitNamedPipe then CreateFile once.
  ::WaitNamedPipeW(pipe_name.c_str(), 2000);
  HANDLE pipe = ::CreateFileW(pipe_name.c_str(),
                              GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD pipe_mode = PIPE_READMODE_MESSAGE;
  ::SetNamedPipeHandleState(pipe, &pipe_mode, nullptr, nullptr);

  OVERLAPPED read_ovl = {};
  OVERLAPPED write_ovl = {};
  read_ovl.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  write_ovl.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bool ok = (read_ovl.hEvent != nullptr && write_ovl.hEvent != nullptr);

  auto send_payload = [&](const std::string& payload) -> bool {
    const std::string frame = WrapFrame(payload);
    ::ResetEvent(write_ovl.hEvent);
    DWORD written = 0;
    BOOL result = ::WriteFile(pipe, frame.data(),
                              static_cast<DWORD>(frame.size()), &written,
                              &write_ovl);
    if (!result && ::GetLastError() == ERROR_IO_PENDING) {
      result = ::GetOverlappedResult(pipe, &write_ovl, &written,
                                     TRUE /* wait */);
    }
    return result && written == frame.size();
  };

  // Initial handshake: HELLO then any queued FOCUS.
  if (ok && !send_payload(EncodeVoiceHello())) {
    ok = false;
  }

  TipVoiceInputFrameReader reader;
  std::string read_buf(kReadChunkSize, '\0');
  while (ok && !stop_requested_.load()) {
    // Flush pending sends (FOCUS reports).
    for (;;) {
      std::string payload;
      {
        std::lock_guard<std::mutex> lock(send_mutex_);
        if (pending_sends_.empty()) {
          break;
        }
        payload = std::move(pending_sends_.front());
        pending_sends_.pop_front();
      }
      if (!send_payload(payload)) {
        ok = false;
        break;
      }
    }
    if (!ok) {
      break;
    }

    ::ResetEvent(read_ovl.hEvent);
    DWORD read_len = 0;
    BOOL read_result = ::ReadFile(pipe, read_buf.data(),
                                  static_cast<DWORD>(read_buf.size()),
                                  &read_len, &read_ovl);
    if (!read_result && ::GetLastError() == ERROR_IO_PENDING) {
      const DWORD wait =
          ::WaitForSingleObject(read_ovl.hEvent, kReadPollMs);
      if (wait == WAIT_TIMEOUT) {
        ::CancelIo(pipe);
        ::GetOverlappedResult(pipe, &read_ovl, &read_len, TRUE);
        continue;
      }
      read_result = ::GetOverlappedResult(pipe, &read_ovl, &read_len,
                                          FALSE);
    }
    if (!read_result || read_len == 0) {
      break;  // disconnected
    }
    if (!reader.Feed(std::string_view(read_buf.data(), read_len))) {
      break;  // poisoned stream
    }
    while (auto frame = reader.Next()) {
      auto event = VoiceInputFrameToEvent(*frame);
      if (event.has_value()) {
        EnqueueEvent(*event);
      }
      // Non-event frames (HELLO/FOCUS echo) are ignored: the service
      // never sends them in v1.
    }
  }

  if (read_ovl.hEvent) {
    ::CloseHandle(read_ovl.hEvent);
  }
  if (write_ovl.hEvent) {
    ::CloseHandle(write_ovl.hEvent);
  }
  ::CloseHandle(pipe);
  // Normal shutdown is not a disconnect; every other exit is.
  return stop_requested_.load();
}

}  // namespace tsf
}  // namespace win32
}  // namespace mozc
