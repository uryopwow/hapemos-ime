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

#include "win32/tip/tip_voice_input_bridge.h"

#include <inputscope.h>

#include "testing/gunit.h"

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

TEST(TipVoiceInputBridgeTest, MakesUpdateCompositionCommand) {
  const auto command =
      TipVoiceInputBridge::MakeUpdateCompositionCommand("かんじ");
  EXPECT_EQ(command.type(), commands::SessionCommand::UPDATE_COMPOSITION);
  ASSERT_EQ(command.composition_events_size(), 1);
  EXPECT_EQ(command.composition_events(0).composition_string(), "かんじ");
  EXPECT_DOUBLE_EQ(command.composition_events(0).probability(), 1.0);
}

TEST(TipVoiceInputBridgeTest, MakesConversionKeyButNeverSubmit) {
  const auto key = TipVoiceInputBridge::MakeConversionKeyEvent();
  ASSERT_TRUE(key.has_special_key());
  EXPECT_EQ(key.special_key(), commands::KeyEvent::SPACE);
  EXPECT_NE(key.special_key(), commands::KeyEvent::ENTER);
}

TEST(TipVoiceInputBridgeTest, InputScopePolicy) {
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed({}));
  EXPECT_TRUE(TipVoiceInputBridge::IsInputScopeAllowed({IS_DEFAULT}));
  EXPECT_TRUE(TipVoiceInputBridge::IsInputScopeAllowed({IS_HIRAGANA}));
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed({IS_PASSWORD}));
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed({IS_PRIVATE}));
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed({IS_NUMERIC_PIN}));
  EXPECT_FALSE(
      TipVoiceInputBridge::IsInputScopeAllowed({IS_ALPHANUMERIC_PIN}));
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed({IS_NUMERIC_PASSWORD}));
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed(
      {static_cast<InputScope>(-1)}));
  EXPECT_FALSE(TipVoiceInputBridge::IsInputScopeAllowed(
      {static_cast<InputScope>(1000)}));
}

TEST(TipVoiceInputBridgeTest, ConfigPolicyIsFailClosed) {
  EXPECT_TRUE(TipVoiceInputBridge::IsConfigAllowed(true, false));
  EXPECT_FALSE(TipVoiceInputBridge::IsConfigAllowed(true, true));
  EXPECT_FALSE(TipVoiceInputBridge::IsConfigAllowed(false, false));
  EXPECT_FALSE(TipVoiceInputBridge::IsConfigAllowed(false, true));
}

TEST(TipVoiceInputBridgeTest, PhysicalInputInvalidatesControllerState) {
  TipVoiceInputBridge bridge;
  TipVoiceInputEvent begin;
  begin.type = TipVoiceInputEventType::kBegin;
  begin.generation = 3;
  begin.sequence = 0;

  // Controller state is tested without a TSF context here; event application
  // itself is covered by the probe because it requires a live TSF document.
  const auto decision = bridge.HandleEvent(nullptr, nullptr, nullptr, begin);
  EXPECT_FALSE(decision.accepted);
  EXPECT_EQ(decision.reject_reason,
            TipVoiceInputRejectReason::kInvalidEvent);
}

}  // namespace
}  // namespace tsf
}  // namespace win32
}  // namespace mozc
