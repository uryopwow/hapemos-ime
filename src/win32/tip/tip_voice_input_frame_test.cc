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

#include <optional>
#include <string>

#include "testing/gunit.h"

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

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

std::string Wrap(const std::string& payload) {
  std::string out;
  const uint32_t len = static_cast<uint32_t>(payload.size());
  for (int shift = 24; shift >= 0; shift -= 8) {
    out.push_back(static_cast<char>(len >> shift));
  }
  out.append(payload);
  return out;
}

TEST(TipVoiceInputFrameTest, DecodeEventTypes) {
  for (uint8_t t = 3; t <= 7; ++t) {
    const auto frame = DecodeVoiceInputPayload(
        EventPayload(t, 7, 42, "こんにちは"));
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->generation, 7u);
    EXPECT_EQ(frame->sequence, 42u);
    EXPECT_EQ(frame->text, "こんにちは");
  }
}

TEST(TipVoiceInputFrameTest, DecodeRejectsMalformed) {
  EXPECT_FALSE(DecodeVoiceInputPayload("").has_value());
  EXPECT_FALSE(DecodeVoiceInputPayload(std::string(5, 'x')).has_value());
  // bad version
  std::string bad_ver = EventPayload(5, 1, 1, "a");
  bad_ver[0] = '\x99';
  EXPECT_FALSE(DecodeVoiceInputPayload(bad_ver).has_value());
  // unknown type
  EXPECT_FALSE(
      DecodeVoiceInputPayload(EventPayload(99, 1, 1, "")).has_value());
  // trailing garbage
  const std::string trailed = EventPayload(5, 1, 1, "あ") + "junk";
  EXPECT_FALSE(DecodeVoiceInputPayload(trailed).has_value());
  // declared text_len exceeds bound
  std::string too_long = EventPayload(5, 1, 1, "");
  too_long[kVoiceInputHeaderSize] = '\x10';
  too_long[kVoiceInputHeaderSize + 1] = '\x01';  // 4097 bytes
  EXPECT_FALSE(DecodeVoiceInputPayload(too_long).has_value());
  // bad utf-8
  std::string bad_utf;
  bad_utf.push_back(static_cast<char>(kVoiceInputProtocolVersion));
  bad_utf.push_back(static_cast<char>(5));
  for (int i = 0; i < 16; ++i) bad_utf.push_back('\0');
  bad_utf.push_back('\0');
  bad_utf.push_back('\x02');
  bad_utf.push_back('\xff');
  bad_utf.push_back('\xfe');
  EXPECT_FALSE(DecodeVoiceInputPayload(bad_utf).has_value());
}

TEST(TipVoiceInputFrameTest, DecodeFocus) {
  const auto frame = DecodeVoiceInputPayload(EncodeVoiceFocus(true));
  ASSERT_TRUE(frame.has_value());
  EXPECT_EQ(frame->type, TipVoiceInputMessageType::kFocus);
  EXPECT_TRUE(frame->focused);
}

TEST(TipVoiceInputFrameTest, FrameToEventMapping) {
  struct Case {
    uint8_t wire;
    TipVoiceInputEventType want;
  };
  const Case cases[] = {
      {3, TipVoiceInputEventType::kBegin},
      {4, TipVoiceInputEventType::kPartial},
      {5, TipVoiceInputEventType::kFinal},
      {6, TipVoiceInputEventType::kCancel},
      {7, TipVoiceInputEventType::kError},
  };
  for (const auto& c : cases) {
    const auto frame = DecodeVoiceInputPayload(
        EventPayload(c.wire, 9, 3, "txt"));
    const auto event = VoiceInputFrameToEvent(*frame);
    ASSERT_TRUE(event.has_value());
    EXPECT_EQ(event->type, c.want);
    EXPECT_EQ(event->generation, 9u);
    EXPECT_EQ(event->sequence, 3u);
    EXPECT_EQ(event->text, "txt");
  }
  // HELLO/FOCUS are not controller events
  const auto hello =
      DecodeVoiceInputPayload(EventPayload(1, 0, 0, ""));
  EXPECT_FALSE(VoiceInputFrameToEvent(*hello).has_value());
}

TEST(TipVoiceInputFrameReaderTest, FullFrame) {
  TipVoiceInputFrameReader reader;
  const std::string wire =
      Wrap(EventPayload(5, 4, 1, "テスト"));
  ASSERT_TRUE(reader.Feed(wire));
  const auto frame = reader.Next();
  ASSERT_TRUE(frame.has_value());
  EXPECT_EQ(frame->type, TipVoiceInputMessageType::kFinal);
  EXPECT_EQ(frame->text, "テスト");
  EXPECT_FALSE(reader.Next().has_value());
}

TEST(TipVoiceInputFrameReaderTest, SplitFeed) {
  TipVoiceInputFrameReader reader;
  const std::string wire = Wrap(EventPayload(3, 1, 1, ""));
  for (char c : wire) {
    ASSERT_TRUE(reader.Feed(std::string_view(&c, 1)));
  }
  ASSERT_TRUE(reader.Next().has_value());
}

TEST(TipVoiceInputFrameReaderTest, TwoFramesOneFeed) {
  TipVoiceInputFrameReader reader;
  const std::string wire = Wrap(EventPayload(3, 1, 1, "")) +
                           Wrap(EventPayload(5, 1, 2, "x"));
  ASSERT_TRUE(reader.Feed(wire));
  EXPECT_EQ(reader.Next()->type, TipVoiceInputMessageType::kBegin);
  EXPECT_EQ(reader.Next()->type, TipVoiceInputMessageType::kFinal);
}

TEST(TipVoiceInputFrameReaderTest, PoisonOnBadLengthAndPayload) {
  TipVoiceInputFrameReader reader;
  // oversize length
  std::string bad_len;
  bad_len.append("\xff\xff\xff\xff", 4);
  EXPECT_TRUE(reader.Feed(bad_len));
  EXPECT_FALSE(reader.Next().has_value());
  EXPECT_TRUE(reader.poisoned());
  EXPECT_FALSE(reader.Feed("x"));

  // malformed payload poisons too
  reader.Reset();
  EXPECT_TRUE(reader.Feed(Wrap("not-a-payload")));
  EXPECT_FALSE(reader.Next().has_value());
  EXPECT_TRUE(reader.poisoned());
}

}  // namespace
}  // namespace tsf
}  // namespace win32
}  // namespace mozc
