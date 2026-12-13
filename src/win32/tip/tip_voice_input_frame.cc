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

#include "win32/tip/tip_voice_input_frame.h"

#include "base/util.h"

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

uint16_t ReadBe16(const char* p) {
  return static_cast<uint16_t>((static_cast<uint8_t>(p[0]) << 8) |
                               static_cast<uint8_t>(p[1]));
}

uint32_t ReadBe32(const char* p) {
  return (static_cast<uint32_t>(static_cast<uint8_t>(p[0])) << 24) |
         (static_cast<uint32_t>(static_cast<uint8_t>(p[1])) << 16) |
         (static_cast<uint32_t>(static_cast<uint8_t>(p[2])) << 8) |
         static_cast<uint32_t>(static_cast<uint8_t>(p[3]));
}

uint64_t ReadBe64(const char* p) {
  return (static_cast<uint64_t>(ReadBe32(p)) << 32) | ReadBe32(p + 4);
}

void AppendBe16(std::string* out, uint16_t v) {
  out->push_back(static_cast<char>(v >> 8));
  out->push_back(static_cast<char>(v & 0xff));
}

void AppendBe64(std::string* out, uint64_t v) {
  for (int shift = 56; shift >= 0; shift -= 8) {
    out->push_back(static_cast<char>(v >> shift));
  }
}

bool IsEventType(uint8_t type) {
  return type >= static_cast<uint8_t>(TipVoiceInputMessageType::kBegin) &&
         type <= static_cast<uint8_t>(TipVoiceInputMessageType::kError);
}

bool IsTextTailType(uint8_t type) {
  return type == static_cast<uint8_t>(TipVoiceInputMessageType::kHello) ||
         IsEventType(type);
}

}  // namespace

std::optional<TipVoiceInputFrame> DecodeVoiceInputPayload(
    std::string_view payload) {
  if (payload.size() < kVoiceInputHeaderSize ||
      payload.size() > kVoiceInputMaxPayload) {
    return std::nullopt;
  }
  const uint8_t version = static_cast<uint8_t>(payload[0]);
  const uint8_t type = static_cast<uint8_t>(payload[1]);
  if (version != kVoiceInputProtocolVersion) {
    return std::nullopt;
  }
  TipVoiceInputFrame frame;
  frame.generation = ReadBe64(payload.data() + 2);
  frame.sequence = ReadBe64(payload.data() + 10);
  const std::string_view tail = payload.substr(kVoiceInputHeaderSize);
  if (type == static_cast<uint8_t>(TipVoiceInputMessageType::kFocus)) {
    if (tail.size() != 1) {
      return std::nullopt;
    }
    frame.type = TipVoiceInputMessageType::kFocus;
    frame.focused = static_cast<uint8_t>(tail[0]) != 0;
    return frame;
  }
  if (!IsTextTailType(type)) {
    return std::nullopt;
  }
  if (tail.size() < 2) {
    return std::nullopt;
  }
  const uint16_t text_len = ReadBe16(tail.data());
  if (text_len > kVoiceInputMaxText ||
      tail.size() != 2u + text_len) {
    return std::nullopt;
  }
  const std::string text(tail.substr(2));
  if (!Util::IsValidUtf8(text)) {
    return std::nullopt;
  }
  frame.type = static_cast<TipVoiceInputMessageType>(type);
  frame.text = std::move(text);
  return frame;
}

std::string EncodeVoiceHello() {
  std::string out;
  out.reserve(kVoiceInputHeaderSize + 2);
  out.push_back(static_cast<char>(kVoiceInputProtocolVersion));
  out.push_back(static_cast<char>(TipVoiceInputMessageType::kHello));
  AppendBe64(&out, 0);
  AppendBe64(&out, 0);
  AppendBe16(&out, 0);
  return out;
}

std::string EncodeVoiceFocus(bool focused) {
  std::string out;
  out.reserve(kVoiceInputHeaderSize + 1);
  out.push_back(static_cast<char>(kVoiceInputProtocolVersion));
  out.push_back(static_cast<char>(TipVoiceInputMessageType::kFocus));
  AppendBe64(&out, 0);
  AppendBe64(&out, 0);
  out.push_back(static_cast<char>(focused ? 1 : 0));
  return out;
}

std::optional<TipVoiceInputEvent> VoiceInputFrameToEvent(
    const TipVoiceInputFrame& frame) {
  TipVoiceInputEvent event;
  event.generation = frame.generation;
  event.sequence = frame.sequence;
  event.text = frame.text;
  switch (frame.type) {
    case TipVoiceInputMessageType::kBegin:
      event.type = TipVoiceInputEventType::kBegin;
      return event;
    case TipVoiceInputMessageType::kPartial:
      event.type = TipVoiceInputEventType::kPartial;
      return event;
    case TipVoiceInputMessageType::kFinal:
      event.type = TipVoiceInputEventType::kFinal;
      return event;
    case TipVoiceInputMessageType::kCancel:
      event.type = TipVoiceInputEventType::kCancel;
      return event;
    case TipVoiceInputMessageType::kError:
      event.type = TipVoiceInputEventType::kError;
      return event;
    default:
      return std::nullopt;
  }
}

bool TipVoiceInputFrameReader::Feed(std::string_view bytes) {
  if (poisoned_) {
    return false;
  }
  if (buffer_.size() + bytes.size() > kVoiceInputMaxPayload * 4) {
    // Bound memory growth: an endless partial frame starves the reader.
    poisoned_ = true;
    return false;
  }
  buffer_.append(bytes.data(), bytes.size());
  return true;
}

std::optional<TipVoiceInputFrame> TipVoiceInputFrameReader::Next() {
  if (poisoned_ || buffer_.size() < kVoiceInputFramePrefixSize) {
    return std::nullopt;
  }
  const uint32_t len = ReadBe32(buffer_.data());
  if (len == 0 || len > kVoiceInputMaxPayload) {
    poisoned_ = true;
    return std::nullopt;
  }
  if (buffer_.size() < kVoiceInputFramePrefixSize + len) {
    return std::nullopt;
  }
  const std::string_view payload(
      buffer_.data() + kVoiceInputFramePrefixSize, len);
  const auto frame = DecodeVoiceInputPayload(payload);
  buffer_.erase(0, kVoiceInputFramePrefixSize + len);
  if (!frame.has_value()) {
    // Malformed payload: poison the stream instead of resyncing,
    // fail closed like the service side.
    poisoned_ = true;
    return std::nullopt;
  }
  return frame;
}

void TipVoiceInputFrameReader::Reset() {
  buffer_.clear();
  poisoned_ = false;
}

}  // namespace tsf
}  // namespace win32
}  // namespace mozc
