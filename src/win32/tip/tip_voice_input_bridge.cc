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

#include <wil/com.h>

#include <memory>
#include <utility>
#include <vector>

#include "base/win32/com.h"
#include "base/win32/com_implements.h"
#include "client/client_interface.h"
#include "protocol/config.pb.h"
#include "win32/tip/tip_composition_util.h"
#include "win32/tip/tip_dll_module.h"
#include "win32/tip/tip_edit_session_impl.h"
#include "win32/tip/tip_private_context.h"
#include "win32/tip/tip_range_util.h"
#include "win32/tip/tip_surrounding_text.h"
#include "win32/tip/tip_text_service.h"

namespace mozc {
namespace win32 {
namespace tsf {
namespace {

using ::mozc::client::ClientInterface;
using ::mozc::commands::KeyEvent;
using ::mozc::commands::Output;
using ::mozc::commands::SessionCommand;

TipVoiceInputDecision RejectBridgeEvent(
    TipVoiceInputRejectReason reason, const TipVoiceInputEvent& event) {
  TipVoiceInputDecision decision;
  decision.reject_reason = reason;
  decision.generation = event.generation;
  decision.sequence = event.sequence;
  return decision;
}

void ChainDelayedCallback(TipTextService* text_service, ITfContext* context,
                          Output* output) {
  if (!output->has_callback() ||
      !output->callback().has_session_command() ||
      !output->callback().session_command().has_type()) {
    return;
  }
  const Output::Callback& callback = output->callback();
  if (callback.has_delay_millisec() && callback.delay_millisec() > 0) {
    text_service->PostDelayedSessionCommand(
        context, callback.session_command(), callback.delay_millisec());
    output->clear_callback();
  }
}

bool InspectVoiceContext(ITfContext* context, TfEditCookie edit_cookie,
                         bool* in_composition, bool* scopes_allowed) {
  if (context == nullptr || in_composition == nullptr ||
      scopes_allowed == nullptr) {
    return false;
  }

  *in_composition =
      TipCompositionUtil::GetCompositionView(context, edit_cookie) != nullptr;

  wil::com_ptr_nothrow<ITfRange> selected_range;
  const HRESULT selection_hr = TipRangeUtil::GetDefaultSelection(
      context, edit_cookie, &selected_range, nullptr);
  if (FAILED(selection_hr)) {
    return false;
  }

  std::vector<InputScope> input_scopes;
  const HRESULT scopes_hr = TipRangeUtil::GetInputScopes(
      selected_range.get(), edit_cookie, &input_scopes);
  if (FAILED(scopes_hr)) {
    return false;
  }
  *scopes_allowed = TipVoiceInputBridge::IsInputScopeAllowed(input_scopes);
  return true;
}

class VoiceContextProbeEditSessionImpl final
    : public TipComImplements<ITfEditSession> {
 public:
  explicit VoiceContextProbeEditSessionImpl(
      wil::com_ptr_nothrow<ITfContext> context)
      : context_(std::move(context)) {}

  STDMETHODIMP DoEditSession(TfEditCookie read_cookie) override {
    bool in_composition = false;
    bool scopes_allowed = false;
    if (!InspectVoiceContext(context_.get(), read_cookie, &in_composition,
                             &scopes_allowed)) {
      return E_FAIL;
    }
    in_composition_ = in_composition;
    scopes_allowed_ = scopes_allowed;
    succeeded_ = true;
    return S_OK;
  }

  bool succeeded() const { return succeeded_; }
  bool in_composition() const { return in_composition_; }
  bool scopes_allowed() const { return scopes_allowed_; }

 private:
  wil::com_ptr_nothrow<ITfContext> context_;
  bool succeeded_ = false;
  bool in_composition_ = false;
  bool scopes_allowed_ = false;
};

bool ProbeVoiceStartContext(TipTextService* text_service, ITfContext* context,
                            bool* context_allowed, bool* in_composition) {
  if (context_allowed == nullptr || in_composition == nullptr) {
    return false;
  }
  *context_allowed = false;
  *in_composition = true;
  auto probe = MakeComPtr<VoiceContextProbeEditSessionImpl>(context);
  HRESULT edit_session_result = S_OK;
  const HRESULT hr = context->RequestEditSession(
      text_service->GetClientID(), probe.get(), TF_ES_SYNC | TF_ES_READ,
      &edit_session_result);
  if (FAILED(hr) || FAILED(edit_session_result) || !probe->succeeded()) {
    return false;
  }
  *in_composition = probe->in_composition();
  *context_allowed = probe->scopes_allowed() && !probe->in_composition();
  return true;
}

class VoiceCommandEditSessionImpl final
    : public TipComImplements<ITfEditSession> {
 public:
  VoiceCommandEditSessionImpl(
      wil::com_ptr_nothrow<TipTextService> text_service,
      wil::com_ptr_nothrow<ITfContext> context,
      const SessionCommand& update_command, uint64_t generation,
      bool first_text_event, bool request_conversion)
      : text_service_(std::move(text_service)),
        context_(std::move(context)),
        update_command_(update_command),
        generation_(generation),
        first_text_event_(first_text_event),
        request_conversion_(request_conversion) {}

  STDMETHODIMP DoEditSession(TfEditCookie write_cookie) override {
    TipPrivateContext* private_context =
        text_service_->GetPrivateContext(context_.get());
    if (private_context == nullptr) {
      return E_FAIL;
    }
    TipVoiceInputBridge* bridge =
        private_context->mutable_voice_input_bridge();
    if (bridge == nullptr || !bridge->IsGenerationCurrent(generation_)) {
      return E_FAIL;
    }

    bool in_composition = false;
    bool scopes_allowed = false;
    if (!InspectVoiceContext(context_.get(), write_cookie, &in_composition,
                             &scopes_allowed) ||
        !scopes_allowed ||
        (first_text_event_ && in_composition) ||
        (!first_text_event_ && !in_composition)) {
      bridge->Invalidate();
      return E_FAIL;
    }

    ClientInterface* client = private_context->GetClient();
    if (client == nullptr) {
      bridge->Invalidate();
      return E_FAIL;
    }

    if (first_text_event_) {
      SessionCommand turn_on;
      turn_on.set_type(SessionCommand::TURN_ON_IME);
      Output turn_on_output;
      if (!client->SendCommand(turn_on, &turn_on_output)) {
        bridge->Invalidate();
        return E_FAIL;
      }
      ChainDelayedCallback(text_service_.get(), context_.get(),
                           &turn_on_output);
      const HRESULT turn_on_result = TipEditSessionImpl::UpdateContext(
          text_service_.get(), context_.get(), write_cookie, turn_on_output);
      if (FAILED(turn_on_result)) {
        bridge->Invalidate();
        return turn_on_result;
      }
    }

    Output update_output;
    if (!client->SendCommand(update_command_, &update_output)) {
      bridge->Invalidate();
      return E_FAIL;
    }
    ChainDelayedCallback(text_service_.get(), context_.get(), &update_output);
    HRESULT result = TipEditSessionImpl::UpdateContext(
        text_service_.get(), context_.get(), write_cookie, update_output);
    if (FAILED(result) || !request_conversion_) {
      if (FAILED(result)) {
        bridge->Invalidate();
      }
      return result;
    }

    Output conversion_output;
    const KeyEvent conversion_key =
        TipVoiceInputBridge::MakeConversionKeyEvent();
    if (!client->SendKey(conversion_key, &conversion_output)) {
      bridge->Invalidate();
      return E_FAIL;
    }
    ChainDelayedCallback(text_service_.get(), context_.get(),
                         &conversion_output);
    result = TipEditSessionImpl::UpdateContext(
        text_service_.get(), context_.get(), write_cookie, conversion_output);
    if (FAILED(result)) {
      bridge->Invalidate();
    }
    return result;
  }

 private:
  wil::com_ptr_nothrow<TipTextService> text_service_;
  wil::com_ptr_nothrow<ITfContext> context_;
  SessionCommand update_command_;
  uint64_t generation_;
  bool first_text_event_;
  bool request_conversion_;
};

class VoiceRevertEditSessionImpl final
    : public TipComImplements<ITfEditSession> {
 public:
  VoiceRevertEditSessionImpl(
      wil::com_ptr_nothrow<TipTextService> text_service,
      wil::com_ptr_nothrow<ITfContext> context,
      bool had_voice_composition)
      : text_service_(std::move(text_service)),
        context_(std::move(context)),
        had_voice_composition_(had_voice_composition) {}

  STDMETHODIMP DoEditSession(TfEditCookie write_cookie) override {
    if (!had_voice_composition_) {
      return S_OK;
    }
    TipPrivateContext* private_context =
        text_service_->GetPrivateContext(context_.get());
    if (private_context == nullptr) {
      return E_FAIL;
    }

    bool in_composition = false;
    bool scopes_allowed = false;
    if (!InspectVoiceContext(context_.get(), write_cookie, &in_composition,
                             &scopes_allowed) ||
        !scopes_allowed) {
      return E_FAIL;
    }
    if (!in_composition) {
      return S_OK;
    }

    ClientInterface* client = private_context->GetClient();
    if (client == nullptr) {
      return E_FAIL;
    }
    SessionCommand revert;
    revert.set_type(SessionCommand::REVERT);
    Output output;
    if (!client->SendCommand(revert, &output)) {
      return E_FAIL;
    }
    ChainDelayedCallback(text_service_.get(), context_.get(), &output);
    return TipEditSessionImpl::UpdateContext(
        text_service_.get(), context_.get(), write_cookie, output);
  }

 private:
  wil::com_ptr_nothrow<TipTextService> text_service_;
  wil::com_ptr_nothrow<ITfContext> context_;
  bool had_voice_composition_;
};

}  // namespace

commands::SessionCommand TipVoiceInputBridge::MakeUpdateCompositionCommand(
    const std::string& text) {
  SessionCommand command;
  command.set_type(SessionCommand::UPDATE_COMPOSITION);
  auto* event = command.add_composition_events();
  event->set_composition_string(text);
  event->set_probability(1.0);
  return command;
}

commands::KeyEvent TipVoiceInputBridge::MakeConversionKeyEvent() {
  KeyEvent key;
  key.set_special_key(KeyEvent::SPACE);
  return key;
}

bool TipVoiceInputBridge::IsInputScopeAllowed(
    const std::vector<InputScope>& input_scopes) {
  // Unlike typing-sound playback, voice injection is text input. An empty or
  // unavailable scope list means the privacy boundary cannot be confirmed, so
  // this prototype fails closed. Explicit sensitive, PIN, malformed, or
  // unknown scopes are also blocked.
  return !input_scopes.empty() &&
         !TipSurroundingTextUtil::BlocksTypingSound(input_scopes);
}

bool TipVoiceInputBridge::IsConfigAllowed(bool get_config_succeeded,
                                          bool incognito_mode) {
  return get_config_succeeded && !incognito_mode;
}

TipVoiceInputDecision TipVoiceInputBridge::HandleEvent(
    TipTextService* text_service, ITfContext* context,
    ClientInterface* client, const TipVoiceInputEvent& event) {
  if (text_service == nullptr || context == nullptr || client == nullptr) {
    return RejectBridgeEvent(TipVoiceInputRejectReason::kInvalidEvent, event);
  }

  const bool needs_privacy_check =
      event.type == TipVoiceInputEventType::kBegin ||
      event.type == TipVoiceInputEventType::kPartial ||
      event.type == TipVoiceInputEventType::kFinal;
  if (needs_privacy_check) {
    config::Config config;
    const bool get_config_succeeded = client->GetConfig(&config);
    if (!IsConfigAllowed(get_config_succeeded, config.incognito_mode())) {
      Invalidate();
      return RejectBridgeEvent(TipVoiceInputRejectReason::kPrivacyBlocked,
                               event);
    }
  }

  if (event.type == TipVoiceInputEventType::kBegin) {
    bool context_allowed = false;
    bool in_composition = true;
    if (!ProbeVoiceStartContext(text_service, context, &context_allowed,
                                &in_composition)) {
      return RejectBridgeEvent(TipVoiceInputRejectReason::kScheduleFailed,
                               event);
    }
    if (controller_.state() != TipVoiceInputControllerState::kIdle &&
        !in_composition) {
      // Mouse-driven candidate selection or cancellation does not pass through
      // the physical key handler. Once TSF confirms that the review composition
      // is gone, the old generation is complete and must not block a new one.
      Invalidate();
    }
    if (controller_.state() == TipVoiceInputControllerState::kIdle &&
        !context_allowed) {
      return RejectBridgeEvent(TipVoiceInputRejectReason::kContextBlocked,
                               event);
    }
  }

  const bool had_voice_composition = controller_.HasVoiceComposition();
  TipVoiceInputDecision decision = controller_.HandleEvent(event);
  if (!decision.accepted) {
    return decision;
  }

  if (decision.cancel_session) {
    auto edit_session = MakeComPtr<VoiceRevertEditSessionImpl>(
        text_service, context, had_voice_composition);
    HRESULT edit_session_result = S_OK;
    const HRESULT hr = context->RequestEditSession(
        text_service->GetClientID(), edit_session.get(),
        TF_ES_SYNC | TF_ES_READWRITE, &edit_session_result);
    if (FAILED(hr) || FAILED(edit_session_result)) {
      return RejectBridgeEvent(TipVoiceInputRejectReason::kScheduleFailed,
                               event);
    }
    return decision;
  }

  if (!decision.update_composition) {
    return decision;
  }

  const SessionCommand update_command =
      MakeUpdateCompositionCommand(decision.text);
  auto edit_session = MakeComPtr<VoiceCommandEditSessionImpl>(
      text_service, context, update_command, decision.generation,
      decision.sequence == 1, decision.request_conversion);

  HRESULT edit_session_result = S_OK;
  // The prototype has no external listener and is invoked only from the TIP
  // UI thread/probe. Require a synchronous edit session so partial and final
  // commands cannot overtake each other; if the host cannot grant one, fail
  // closed rather than risking stale composition replacement.
  const HRESULT hr = context->RequestEditSession(
      text_service->GetClientID(), edit_session.get(),
      TF_ES_SYNC | TF_ES_READWRITE, &edit_session_result);
  if (FAILED(hr) || FAILED(edit_session_result)) {
    Invalidate();
    return RejectBridgeEvent(TipVoiceInputRejectReason::kScheduleFailed,
                             event);
  }
  return decision;
}

void TipVoiceInputBridge::InvalidateForPhysicalInput() {
  controller_.InvalidateForPhysicalInput();
}

void TipVoiceInputBridge::Invalidate() { controller_.Invalidate(); }

bool TipVoiceInputBridge::IsGenerationCurrent(uint64_t generation) const {
  return controller_.IsGenerationCurrent(generation);
}

bool TipVoiceInputBridge::HasVoiceComposition() const {
  return controller_.HasVoiceComposition();
}

TipVoiceInputControllerState TipVoiceInputBridge::state() const {
  return controller_.state();
}

}  // namespace tsf
}  // namespace win32
}  // namespace mozc
