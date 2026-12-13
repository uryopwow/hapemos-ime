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

#ifndef MOZC_WIN32_TIP_TIP_VOICE_INPUT_FRAME_H_
#define MOZC_WIN32_TIP_TIP_VOICE_INPUT_FRAME_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "win32/tip/tip_voice_input_controller.h"

namespace mozc {
namespace win32 {
namespace tsf {

// Wire protocol v1 shared with the Hapemos voice service.
// DR: docs/dr/voice-ipc-bridge.md
//
// transport frame: [u32 BE payload_len][payload]
//   (identical to multiprocessing.Connection pipe framing; the TIP reads
//    raw named-pipe bytes)
// payload: [u8 version=1][u8 type][u64 BE gen][u64 BE seq][tail]
//   tail by type:
//     HELLO / BEGIN / CANCEL / ERROR / PARTIAL / FINAL:
//         u16 BE text_len + utf-8 text (usually empty for HELLO/BEGIN/CANCEL)
//     FOCUS: u8 focused (0/1)
//
// Treat every payload as data, not authority: malformed input fails closed.

enum class TipVoiceInputMessageType : uint8_t {
  kHello = 1,    // TIP -> service
  kFocus = 2,    // TIP -> service, tail = u8 focused
  kBegin = 3,    // service -> TIP
  kPartial = 4,  // service -> TIP
  kFinal = 5,    // service -> TIP
  kCancel = 6,   // service -> TIP
  kError = 7,    // service -> TIP
};

constexpr uint8_t kVoiceInputProtocolVersion = 1;
constexpr size_t kVoiceInputMaxPayload = 64 * 1024;
constexpr size_t kVoiceInputMaxText =
    TipVoiceInputController::kMaxTextBytes;
constexpr size_t kVoiceInputHeaderSize = 18;  // ver+type+gen+seq
constexpr size_t kVoiceInputFramePrefixSize = 4;  // BE u32 length

struct TipVoiceInputFrame {
  TipVoiceInputMessageType type = TipVoiceInputMessageType::kHello;
  uint64_t generation = 0;
  uint64_t sequence = 0;
  std::string text;   // event/hello payloads
  bool focused = false;  // kFocus payload
};

// Decodes one payload (without the 4-byte length prefix).
// Returns std::nullopt on any malformed input.
std::optional<TipVoiceInputFrame> DecodeVoiceInputPayload(
    std::string_view payload);

// Encodes service-bound payloads (no length prefix).
std::string EncodeVoiceHello();
std::string EncodeVoiceFocus(bool focused);

// Maps a service event frame to a controller event.
// Returns std::nullopt for non-event types (kHello/kFocus) or if the
// message type has no TipVoiceInputEventType counterpart.
std::optional<TipVoiceInputEvent> VoiceInputFrameToEvent(
    const TipVoiceInputFrame& frame);

// Streaming decoder for the length-prefixed wire format.
// Feed bytes; drains complete frames. If an oversize length prefix is
// seen, the stream is poisoned and further feeds fail closed.
class TipVoiceInputFrameReader {
 public:
  // Appends bytes. Returns false once the stream is poisoned.
  bool Feed(std::string_view bytes);

  // Extracts one complete frame if available.
  std::optional<TipVoiceInputFrame> Next();

  bool poisoned() const { return poisoned_; }
  void Reset();

 private:
  std::string buffer_;
  bool poisoned_ = false;
};

}  // namespace tsf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_TIP_TIP_VOICE_INPUT_FRAME_H_
