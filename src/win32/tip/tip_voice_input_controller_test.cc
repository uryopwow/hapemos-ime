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

#include "win32/tip/tip_voice_input_controller.h"

#include <string>

#include "testing/gunit.h"

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

TipVoiceInputEvent Event(TipVoiceInputEventType type, uint64_t generation,
                         uint64_t sequence, const std::string& text = "") {
  TipVoiceInputEvent event;
  event.type = type;
  event.generation = generation;
  event.sequence = sequence;
  event.text = text;
  return event;
}

TEST(TipVoiceInputControllerTest, PartialFinalReviewSequence) {
  TipVoiceInputController controller;
  const auto begin = controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 7, 0));
  EXPECT_TRUE(begin.accepted);
  EXPECT_TRUE(begin.begin_session);

  const auto partial = controller.HandleEvent(
      Event(TipVoiceInputEventType::kPartial, 7, 1, "かん"));
  EXPECT_TRUE(partial.accepted);
  EXPECT_TRUE(partial.update_composition);
  EXPECT_FALSE(partial.request_conversion);

  const auto final = controller.HandleEvent(
      Event(TipVoiceInputEventType::kFinal, 7, 2, "かんじ"));
  EXPECT_TRUE(final.accepted);
  EXPECT_TRUE(final.update_composition);
  EXPECT_TRUE(final.request_conversion);
  EXPECT_EQ(controller.state(), TipVoiceInputControllerState::kReview);
}

TEST(TipVoiceInputControllerTest, RejectsStaleGenerationAndSequence) {
  TipVoiceInputController controller;
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 7, 0)).accepted);

  const auto stale_generation = controller.HandleEvent(
      Event(TipVoiceInputEventType::kPartial, 8, 1, "かん"));
  EXPECT_FALSE(stale_generation.accepted);
  EXPECT_EQ(stale_generation.reject_reason,
            TipVoiceInputRejectReason::kStaleGeneration);

  const auto stale_sequence = controller.HandleEvent(
      Event(TipVoiceInputEventType::kPartial, 7, 2, "かん"));
  EXPECT_FALSE(stale_sequence.accepted);
  EXPECT_EQ(stale_sequence.reject_reason,
            TipVoiceInputRejectReason::kUnexpectedSequence);
}

TEST(TipVoiceInputControllerTest, PhysicalInputInvalidatesGeneration) {
  TipVoiceInputController controller;
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 7, 0)).accepted);
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kPartial, 7, 1, "かん")).accepted);

  controller.InvalidateForPhysicalInput();
  const auto late_partial = controller.HandleEvent(
      Event(TipVoiceInputEventType::kPartial, 7, 2, "かんじ"));
  EXPECT_FALSE(late_partial.accepted);
  EXPECT_EQ(late_partial.reject_reason,
            TipVoiceInputRejectReason::kNoActiveGeneration);
}

TEST(TipVoiceInputControllerTest, RejectsMalformedTextAndInvalidates) {
  TipVoiceInputController controller;
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 7, 0)).accepted);

  const auto newline = controller.HandleEvent(
      Event(TipVoiceInputEventType::kPartial, 7, 1, "かん\nじ"));
  EXPECT_FALSE(newline.accepted);
  EXPECT_EQ(newline.reject_reason, TipVoiceInputRejectReason::kInvalidText);
  EXPECT_EQ(controller.state(), TipVoiceInputControllerState::kIdle);

  EXPECT_FALSE(TipVoiceInputController::IsValidText(std::string("a\0b", 3)));
  EXPECT_FALSE(TipVoiceInputController::IsValidText("\xff"));
  EXPECT_TRUE(TipVoiceInputController::IsValidText("かんじ"));
}

TEST(TipVoiceInputControllerTest, CancelUsesSequenceAndStopsGeneration) {
  TipVoiceInputController controller;
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 7, 0)).accepted);
  const auto cancel = controller.HandleEvent(
      Event(TipVoiceInputEventType::kCancel, 7, 1));
  EXPECT_TRUE(cancel.accepted);
  EXPECT_TRUE(cancel.cancel_session);
  EXPECT_EQ(controller.state(), TipVoiceInputControllerState::kIdle);
}

TEST(TipVoiceInputControllerTest, BeginIsRejectedWhileReviewing) {
  TipVoiceInputController controller;
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 7, 0)).accepted);
  EXPECT_TRUE(controller.HandleEvent(
      Event(TipVoiceInputEventType::kFinal, 7, 1, "かんじ")).accepted);
  const auto busy = controller.HandleEvent(
      Event(TipVoiceInputEventType::kBegin, 8, 0));
  EXPECT_FALSE(busy.accepted);
  EXPECT_EQ(busy.reject_reason, TipVoiceInputRejectReason::kBusy);
}

}  // namespace
}  // namespace tsf
}  // namespace win32
}  // namespace mozc
