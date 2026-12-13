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

#include "base/util.h"

namespace mozc {
namespace win32 {
namespace tsf {

bool TipVoiceInputController::IsValidText(const std::string& text) {
  if (text.empty() || text.size() > kMaxTextBytes ||
      !Util::IsValidUtf8(text)) {
    return false;
  }
  for (const char32_t codepoint : Util::Utf8ToUtf32(text)) {
    // Voice text is inserted into an editor. Control characters, including
    // NUL, CR/LF, tab, and C1 controls, are not valid composition input for
    // this prototype even when they are valid Unicode scalar values.
    if (codepoint < 0x20 || (codepoint >= 0x7f && codepoint <= 0x9f)) {
      return false;
    }
  }
  return true;
}

TipVoiceInputDecision TipVoiceInputController::Reject(
    TipVoiceInputRejectReason reason, const TipVoiceInputEvent& event) const {
  TipVoiceInputDecision decision;
  decision.reject_reason = reason;
  decision.generation = event.generation;
  decision.sequence = event.sequence;
  return decision;
}

TipVoiceInputDecision TipVoiceInputController::Accept(
    bool begin_session, bool update_composition, bool request_conversion,
    const TipVoiceInputEvent& event) const {
  TipVoiceInputDecision decision;
  decision.accepted = true;
  decision.begin_session = begin_session;
  decision.update_composition = update_composition;
  decision.request_conversion = request_conversion;
  decision.reject_reason = TipVoiceInputRejectReason::kNone;
  decision.generation = event.generation;
  decision.sequence = event.sequence;
  decision.text = event.text;
  return decision;
}

TipVoiceInputDecision TipVoiceInputController::HandleEvent(
    const TipVoiceInputEvent& event) {
  if (event.generation == 0) {
    Invalidate();
    return Reject(TipVoiceInputRejectReason::kInvalidEvent, event);
  }

  switch (event.type) {
    case TipVoiceInputEventType::kBegin:
      if (event.sequence != 0 || !event.text.empty()) {
        Invalidate();
        return Reject(TipVoiceInputRejectReason::kInvalidEvent, event);
      }
      if (state_ != TipVoiceInputControllerState::kIdle) {
        return Reject(TipVoiceInputRejectReason::kBusy, event);
      }
      state_ = TipVoiceInputControllerState::kComposing;
      generation_ = event.generation;
      next_sequence_ = 1;
      has_voice_composition_ = false;
      return Accept(true, false, false, event);

    case TipVoiceInputEventType::kPartial:
    case TipVoiceInputEventType::kFinal: {
      if (state_ != TipVoiceInputControllerState::kComposing) {
        return Reject(TipVoiceInputRejectReason::kNoActiveGeneration, event);
      }
      if (event.generation != generation_) {
        return Reject(TipVoiceInputRejectReason::kStaleGeneration, event);
      }
      if (event.sequence != next_sequence_) {
        return Reject(TipVoiceInputRejectReason::kUnexpectedSequence, event);
      }
      if (!IsValidText(event.text)) {
        Invalidate();
        return Reject(TipVoiceInputRejectReason::kInvalidText, event);
      }
      const bool is_final = event.type == TipVoiceInputEventType::kFinal;
      ++next_sequence_;
      has_voice_composition_ = true;
      if (is_final) {
        state_ = TipVoiceInputControllerState::kReview;
      }
      return Accept(false, true, is_final, event);
    }

    case TipVoiceInputEventType::kCancel:
    case TipVoiceInputEventType::kError:
      if (state_ == TipVoiceInputControllerState::kIdle) {
        return Reject(TipVoiceInputRejectReason::kNoActiveGeneration, event);
      }
      if (event.generation != generation_) {
        return Reject(TipVoiceInputRejectReason::kStaleGeneration, event);
      }
      if (!event.text.empty()) {
        Invalidate();
        return Reject(TipVoiceInputRejectReason::kInvalidEvent, event);
      }
      if (event.sequence != next_sequence_) {
        return Reject(TipVoiceInputRejectReason::kUnexpectedSequence, event);
      }
      Invalidate();
      {
        TipVoiceInputDecision decision = Accept(false, false, false, event);
        decision.cancel_session = true;
        return decision;
      }
  }
  Invalidate();
  return Reject(TipVoiceInputRejectReason::kInvalidEvent, event);
}

void TipVoiceInputController::InvalidateForPhysicalInput() {
  Invalidate();
}

void TipVoiceInputController::Invalidate() {
  state_ = TipVoiceInputControllerState::kIdle;
  generation_ = 0;
  next_sequence_ = 1;
  has_voice_composition_ = false;
}

void TipVoiceInputController::Reset() { Invalidate(); }

bool TipVoiceInputController::IsGenerationCurrent(uint64_t generation) const {
  return generation != 0 && generation == generation_ &&
         state_ != TipVoiceInputControllerState::kIdle;
}

bool TipVoiceInputController::HasVoiceComposition() const {
  return has_voice_composition_;
}

}  // namespace tsf
}  // namespace win32
}  // namespace mozc
