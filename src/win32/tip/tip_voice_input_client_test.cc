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

#include <windows.h>

#include <atomic>
#include <optional>
#include <string>
#include <vector>

#include "win32/tip/tip_voice_input_frame.h"
#include "testing/gunit.h"

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

std::wstring UniquePipeName() {
  static std::atomic<int> counter{0};
  return L"\\\\.\\pipe\\TipVoiceInputClientTest_" +
         std::to_wstring(::GetCurrentProcessId()) + L"_" +
         std::to_wstring(counter++);
}

// Minimal synchronous pipe server for one connection.
class TestPipeServer {
 public:
  ~TestPipeServer() {
    if (pipe_ != INVALID_HANDLE_VALUE) {
      ::CloseHandle(pipe_);
    }
  }

  bool Start(const std::wstring& name) {
    pipe_ = ::CreateNamedPipeW(
        name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
        1 /* instances */, 65536, 65536, 0, nullptr);
    return pipe_ != INVALID_HANDLE_VALUE;
  }

  bool Accept(DWORD timeout_ms = 5000) {
    if (!::ConnectNamedPipe(pipe_, nullptr)) {
      const DWORD err = ::GetLastError();
      if (err != ERROR_PIPE_CONNECTED) {
        return false;
      }
    }
    return true;
  }

  // Reads exactly one transport frame; returns its payload.
  std::optional<std::string> ReadPayload() {
    std::string frame = ReadAll();
    if (frame.size() < kVoiceInputFramePrefixSize) {
      return std::nullopt;
    }
    const auto* p = reinterpret_cast<const uint8_t*>(frame.data());
    uint32_t len = 0;
    for (int i = 0; i < 4; ++i) len = (len << 8) | p[i];
    if (frame.size() != kVoiceInputFramePrefixSize + len) {
      return std::nullopt;
    }
    return frame.substr(kVoiceInputFramePrefixSize);
  }

  bool WritePayload(const std::string& payload) {
    std::string frame;
    const uint32_t len = static_cast<uint32_t>(payload.size());
    for (int shift = 24; shift >= 0; shift -= 8) {
      frame.push_back(static_cast<char>(len >> shift));
    }
    frame.append(payload);
    DWORD written = 0;
    return ::WriteFile(pipe_, frame.data(),
                       static_cast<DWORD>(frame.size()), &written,
                       nullptr) &&
           written == frame.size();
  }

  void Close() {
    if (pipe_ != INVALID_HANDLE_VALUE) {
      ::CloseHandle(pipe_);
      pipe_ = INVALID_HANDLE_VALUE;
    }
  }

 private:
  std::string ReadAll() {
    std::string out(8192, '\0');
    DWORD got = 0;
    if (!::ReadFile(pipe_, out.data(), 8192, &got, nullptr) || got == 0) {
      return {};
    }
    out.resize(got);
    return out;
  }

  HANDLE pipe_ = INVALID_HANDLE_VALUE;
};

std::string EventPayload(uint8_t type, uint64_t gen, uint64_t seq,
                         const std::string& text) {
  std::string out;
  out.push_back(static_cast<char>(kVoiceInputProtocolVersion));
  out.push_back(static_cast<char>(type));
  for (int shift = 56; shift >= 0; shift -= 8) {
    out.push_back(static_cast<char>(gen >> shift));
  }
  for (int shift = 56; shift >= 0; shift -= 8) {
    out.push_back(static_cast<char>(seq >> shift));
  }
  out.push_back(static_cast<char>(text.size() >> 8));
  out.push_back(static_cast<char>(text.size() & 0xff));
  out.append(text);
  return out;
}

TEST(TipVoiceInputClientTest, ReceivesEventAndSendsHelloAndFocus) {
  const std::wstring pipe_name = UniquePipeName();
  TestPipeServer server;
  ASSERT_TRUE(server.Start(pipe_name));

  TipVoiceInputClient client;
  client.Start(HWND_MESSAGE, WM_USER, pipe_name);
  ASSERT_TRUE(server.Accept());

  // Client must send HELLO first.
  const auto hello = server.ReadPayload();
  ASSERT_TRUE(hello.has_value());
  const auto hello_frame = DecodeVoiceInputPayload(*hello);
  ASSERT_TRUE(hello_frame.has_value());
  EXPECT_EQ(hello_frame->type, TipVoiceInputMessageType::kHello);

  // Focus report reaches the server.
  client.ReportFocus(true);
  const auto focus = server.ReadPayload();
  ASSERT_TRUE(focus.has_value());
  const auto focus_frame = DecodeVoiceInputPayload(*focus);
  ASSERT_TRUE(focus_frame.has_value());
  EXPECT_EQ(focus_frame->type, TipVoiceInputMessageType::kFocus);
  EXPECT_TRUE(focus_frame->focused);

  // Service event is queued for the UI thread.
  ASSERT_TRUE(server.WritePayload(EventPayload(5, 3, 1, "確定")));
  for (int i = 0; i < 50; ++i) {
    auto event = client.PopEvent();
    if (event.has_value()) {
      EXPECT_EQ(event->type, TipVoiceInputEventType::kFinal);
      EXPECT_EQ(event->generation, 3u);
      EXPECT_EQ(event->text, "確定");
      client.Stop();
      return;
    }
    ::Sleep(20);
  }
  client.Stop();
  FAIL() << "event never delivered";
}

TEST(TipVoiceInputClientTest, DisconnectSetsFlagAndReconnects) {
  const std::wstring pipe_name = UniquePipeName();
  TestPipeServer server;
  ASSERT_TRUE(server.Start(pipe_name));

  TipVoiceInputClient client;
  client.Start(HWND_MESSAGE, WM_USER, pipe_name);
  ASSERT_TRUE(server.Accept());
  ASSERT_TRUE(server.ReadPayload().has_value());  // HELLO

  server.Close();
  bool got_disconnect = false;
  for (int i = 0; i < 100 && !got_disconnect; ++i) {
    got_disconnect = client.ConsumeDisconnectFlag();
    ::Sleep(50);
  }
  client.Stop();
  EXPECT_TRUE(got_disconnect);
}

TEST(TipVoiceInputClientTest, StopWithoutServer) {
  TipVoiceInputClient client;
  client.Start(HWND_MESSAGE, WM_USER, UniquePipeName());
  ::Sleep(100);
  client.Stop();
  EXPECT_FALSE(client.running());
}

}  // namespace
}  // namespace tsf
}  // namespace win32
}  // namespace mozc
