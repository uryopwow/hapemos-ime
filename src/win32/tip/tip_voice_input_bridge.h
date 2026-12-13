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

#ifndef MOZC_WIN32_TIP_TIP_VOICE_INPUT_BRIDGE_H_
#define MOZC_WIN32_TIP_TIP_VOICE_INPUT_BRIDGE_H_

#include <inputscope.h>
#include <msctf.h>

#include <string>
#include <vector>

#include "protocol/commands.pb.h"
#include "win32/tip/tip_voice_input_controller.h"

namespace mozc {
namespace client {
class ClientInterface;
}  // namespace client

namespace win32 {
namespace tsf {

class TipTextService;

// Applies validated voice events through the normal Mozc session-command and
// TSF output-rendering path. This class is internal to the TIP; it is not a
// COM interface, IPC endpoint, or production input trigger.
class TipVoiceInputBridge {
 public:
  TipVoiceInputBridge() = default;
  TipVoiceInputBridge(const TipVoiceInputBridge&) = delete;
  TipVoiceInputBridge& operator=(const TipVoiceInputBridge&) = delete;

  TipVoiceInputDecision HandleEvent(TipTextService* text_service,
                                    ITfContext* context,
                                    client::ClientInterface* client,
                                    const TipVoiceInputEvent& event);

  void InvalidateForPhysicalInput();
  void Invalidate();

  bool IsGenerationCurrent(uint64_t generation) const;
  bool HasVoiceComposition() const;
  TipVoiceInputControllerState state() const;

  static commands::SessionCommand MakeUpdateCompositionCommand(
      const std::string& text);
  static commands::KeyEvent MakeConversionKeyEvent();
  static bool IsInputScopeAllowed(
      const std::vector<InputScope>& input_scopes);
  static bool IsConfigAllowed(bool get_config_succeeded, bool incognito_mode);

 private:
  TipVoiceInputController controller_;
};

}  // namespace tsf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_TIP_TIP_VOICE_INPUT_BRIDGE_H_
