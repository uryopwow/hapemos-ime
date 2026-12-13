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

#ifndef MOZC_WIN32_TIP_TIP_VOICE_INPUT_CONTROLLER_H_
#define MOZC_WIN32_TIP_TIP_VOICE_INPUT_CONTROLLER_H_

#include <cstddef>
#include <cstdint>
#include <string>

namespace mozc {
namespace win32 {
namespace tsf {

enum class TipVoiceInputEventType {
  kBegin,
  kPartial,
  kFinal,
  kCancel,
  kError,
};

struct TipVoiceInputEvent {
  TipVoiceInputEventType type = TipVoiceInputEventType::kCancel;
  uint64_t generation = 0;
  uint64_t sequence = 0;
  std::string text;
};

enum class TipVoiceInputControllerState {
  kIdle,
  kComposing,
  kReview,
};

enum class TipVoiceInputRejectReason {
  kNone,
  kInvalidEvent,
  kInvalidText,
  kBusy,
  kNoActiveGeneration,
  kStaleGeneration,
  kUnexpectedSequence,
  kPrivacyBlocked,
  kContextBlocked,
  kScheduleFailed,
};

struct TipVoiceInputDecision {
  bool accepted = false;
  bool begin_session = false;
  bool update_composition = false;
  bool request_conversion = false;
  bool cancel_session = false;
  TipVoiceInputRejectReason reject_reason =
      TipVoiceInputRejectReason::kInvalidEvent;
  uint64_t generation = 0;
  uint64_t sequence = 0;
  std::string text;
};

// Generation/sequence state machine for voice-originated composition events.
// This class deliberately contains no TSF, IPC, logging, or ASR dependency.
class TipVoiceInputController {
 public:
  static constexpr size_t kMaxTextBytes = 4096;

  TipVoiceInputController() = default;
  TipVoiceInputController(const TipVoiceInputController&) = delete;
  TipVoiceInputController& operator=(const TipVoiceInputController&) = delete;

  TipVoiceInputDecision HandleEvent(const TipVoiceInputEvent& event);
  void InvalidateForPhysicalInput();
  void Invalidate();
  void Reset();

  bool IsGenerationCurrent(uint64_t generation) const;
  bool HasVoiceComposition() const;
  TipVoiceInputControllerState state() const { return state_; }
  uint64_t generation() const { return generation_; }
  uint64_t next_sequence() const { return next_sequence_; }

  static bool IsValidText(const std::string& text);

 private:
  TipVoiceInputDecision Reject(TipVoiceInputRejectReason reason,
                               const TipVoiceInputEvent& event) const;
  TipVoiceInputDecision Accept(bool begin_session, bool update_composition,
                               bool request_conversion,
                               const TipVoiceInputEvent& event) const;

  TipVoiceInputControllerState state_ = TipVoiceInputControllerState::kIdle;
  uint64_t generation_ = 0;
  uint64_t next_sequence_ = 1;
  bool has_voice_composition_ = false;
};

}  // namespace tsf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_TIP_TIP_VOICE_INPUT_CONTROLLER_H_
