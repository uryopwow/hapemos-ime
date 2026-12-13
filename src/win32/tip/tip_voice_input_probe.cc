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

#include <windows.h>

#include <inputscope.h>
#include <msctf.h>
#include <objbase.h>
#include <olectl.h>
#include <textstor.h>
#include <wil/com.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <cwchar>
#include <string>
#include <thread>
#include <vector>

#include "base/util.h"
#include "base/win32/scoped_com.h"
#include "client/client.h"
#include "win32/base/tsf_profile.h"
#include "win32/tip/tip_dll_module.h"
#include "win32/tip/tip_status.h"

namespace {

constexpr TsViewCookie kViewCookie = 1;

// GUID_PROP_INPUTSCOPE. Defined locally to match tip_range_util.cc without
// requiring INITGUID in this translation unit.
constexpr GUID kGuidPropInputscope = {
    0x1713dd5a,
    0x68e7,
    0x4a5b,
    {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};

class TextStore final : public ITextStoreACP,
                        public ITfContextOwnerCompositionSink,
                        public ITfInputScope {
 public:
  TextStore() = default;

  TextStore(const TextStore &) = delete;
  TextStore &operator=(const TextStore &) = delete;

  bool sink_advised() const { return sink_ != nullptr; }
  bool composition_started() const { return composition_started_; }
  bool composition_updated() const { return composition_updated_; }
  bool composition_ended() const { return composition_ended_; }
  const std::wstring &text() const { return text_; }

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void **object) override {
    if (object == nullptr) {
      return E_POINTER;
    }
    *object = nullptr;

    if (::IsEqualIID(riid, IID_IUnknown) ||
        ::IsEqualIID(riid, IID_ITextStoreACP)) {
      *object = static_cast<ITextStoreACP *>(this);
    } else if (::IsEqualIID(riid, IID_ITfContextOwnerCompositionSink)) {
      *object = static_cast<ITfContextOwnerCompositionSink *>(this);
    } else if (::IsEqualIID(riid, IID_ITfInputScope)) {
      *object = static_cast<ITfInputScope *>(this);
    } else {
      return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
  }

  STDMETHODIMP_(ULONG) AddRef() override {
    return ++ref_count_;
  }

  STDMETHODIMP_(ULONG) Release() override {
    const ULONG result = --ref_count_;
    if (result == 0) {
      delete this;
    }
    return result;
  }

  // ITextStoreACP
  STDMETHODIMP AdviseSink(REFIID riid, IUnknown *unknown,
                          DWORD mask) override {
    if (!::IsEqualIID(riid, IID_ITextStoreACPSink) || unknown == nullptr) {
      return E_INVALIDARG;
    }

    ITextStoreACPSink *new_sink = nullptr;
    const HRESULT hr =
        unknown->QueryInterface(IID_PPV_ARGS(&new_sink));
    if (FAILED(hr) || new_sink == nullptr) {
      return E_NOINTERFACE;
    }

    if (sink_ != nullptr && sink_ != new_sink) {
      new_sink->Release();
      return CONNECT_E_ADVISELIMIT;
    }

    if (sink_ == nullptr) {
      sink_ = new_sink;
    } else {
      new_sink->Release();
    }
    sink_mask_ = mask;
    return S_OK;
  }

  STDMETHODIMP UnadviseSink(IUnknown *unknown) override {
    if (unknown == nullptr) {
      return E_INVALIDARG;
    }
    if (sink_ == nullptr) {
      return CONNECT_E_NOCONNECTION;
    }

    IUnknown *sink_identity = nullptr;
    IUnknown *unknown_identity = nullptr;
    HRESULT hr1 = sink_->QueryInterface(IID_PPV_ARGS(&sink_identity));
    HRESULT hr2 = unknown->QueryInterface(IID_PPV_ARGS(&unknown_identity));

    const bool same =
        SUCCEEDED(hr1) && SUCCEEDED(hr2) &&
        sink_identity == unknown_identity;

    if (sink_identity != nullptr) {
      sink_identity->Release();
    }
    if (unknown_identity != nullptr) {
      unknown_identity->Release();
    }

    if (!same) {
      return CONNECT_E_NOCONNECTION;
    }

    sink_->Release();
    sink_ = nullptr;
    sink_mask_ = 0;
    return S_OK;
  }

  STDMETHODIMP RequestLock(DWORD lock_flags,
                           HRESULT *session_result) override {
    if (session_result == nullptr) {
      return E_POINTER;
    }
    if (sink_ == nullptr) {
      return E_UNEXPECTED;
    }

    const DWORD requested =
        ((lock_flags & TS_LF_READWRITE) == TS_LF_READWRITE)
            ? TS_LF_READWRITE
            : TS_LF_READ;

    if (lock_type_ != 0) {
      if ((lock_flags & TS_LF_SYNC) != 0) {
        *session_result = TS_E_SYNCHRONOUS;
        return S_OK;
      }

      if (requested == TS_LF_READWRITE && lock_type_ != TS_LF_READWRITE) {
        pending_lock_ = TS_LF_READWRITE;
      } else if (pending_lock_ == 0) {
        pending_lock_ = requested;
      }
      *session_result = TS_S_ASYNC;
      return S_OK;
    }

    GrantLock(requested, session_result);

    if (pending_lock_ != 0) {
      const DWORD pending = pending_lock_;
      pending_lock_ = 0;
      HRESULT ignored = S_OK;
      GrantLock(pending, &ignored);
    }

    return S_OK;
  }

  STDMETHODIMP GetStatus(TS_STATUS *status) override {
    if (status == nullptr) {
      return E_POINTER;
    }
    status->dwDynamicFlags = 0;
    status->dwStaticFlags = TS_SS_NOHIDDENTEXT;
    return S_OK;
  }

  STDMETHODIMP QueryInsert(LONG start, LONG end, ULONG cch,
                           LONG *result_start,
                           LONG *result_end) override {
    if (result_start == nullptr || result_end == nullptr) {
      return E_POINTER;
    }
    if (!ValidRange(start, end)) {
      return TS_E_INVALIDPOS;
    }
    *result_start = start;
    *result_end = start + static_cast<LONG>(cch);
    return S_OK;
  }

  STDMETHODIMP GetSelection(ULONG index, ULONG count,
                            TS_SELECTION_ACP *selection,
                            ULONG *fetched) override {
    if (!HasReadLock()) {
      return TS_E_NOLOCK;
    }
    if (selection == nullptr || fetched == nullptr || count == 0) {
      return E_INVALIDARG;
    }
    if (index != TS_DEFAULT_SELECTION && index != 0) {
      *fetched = 0;
      return S_OK;
    }

    selection[0].acpStart = selection_start_;
    selection[0].acpEnd = selection_end_;
    selection[0].style.ase = TS_AE_END;
    selection[0].style.fInterimChar = FALSE;
    *fetched = 1;
    return S_OK;
  }

  STDMETHODIMP SetSelection(ULONG count,
                            const TS_SELECTION_ACP *selection) override {
    if (!HasWriteLock()) {
      return TS_E_NOLOCK;
    }
    if (selection == nullptr || count != 1) {
      return E_INVALIDARG;
    }
    if (!ValidRange(selection[0].acpStart, selection[0].acpEnd)) {
      return TS_E_INVALIDPOS;
    }

    selection_start_ = selection[0].acpStart;
    selection_end_ = selection[0].acpEnd;
    return S_OK;
  }

  STDMETHODIMP GetText(LONG start, LONG end,
                       WCHAR *plain, ULONG plain_capacity,
                       ULONG *plain_count,
                       TS_RUNINFO *run_info, ULONG run_capacity,
                       ULONG *run_count, LONG *next) override {
    if (!HasReadLock()) {
      return TS_E_NOLOCK;
    }
    if (plain_count == nullptr || run_count == nullptr || next == nullptr) {
      return E_POINTER;
    }

    const LONG text_size = static_cast<LONG>(text_.size());
    if (end == -1) {
      end = text_size;
    }
    if (!ValidRange(start, end)) {
      return TS_E_INVALIDPOS;
    }

    const ULONG available = static_cast<ULONG>(end - start);
    ULONG copied = 0;
    if (plain != nullptr && plain_capacity > 0) {
      copied = std::min(available, plain_capacity);
      if (copied > 0) {
        std::wmemcpy(plain, text_.data() + start, copied);
      }
    }
    *plain_count = copied;

    if (run_info != nullptr && run_capacity > 0 && available > 0) {
      run_info[0].uCount = available;
      run_info[0].type = TS_RT_PLAIN;
      *run_count = 1;
    } else {
      *run_count = 0;
    }

    *next = (plain != nullptr && plain_capacity > 0)
                ? start + static_cast<LONG>(copied)
                : end;
    return S_OK;
  }

  STDMETHODIMP SetText(DWORD flags, LONG start, LONG end,
                       const WCHAR *new_text, ULONG cch,
                       TS_TEXTCHANGE *change) override {
    if (!HasWriteLock()) {
      return TS_E_NOLOCK;
    }
    if (change == nullptr || (new_text == nullptr && cch != 0)) {
      return E_INVALIDARG;
    }
    if (!ValidRange(start, end)) {
      return TS_E_INVALIDPOS;
    }

    ReplaceRange(start, end, new_text, cch, change);
    return S_OK;
  }

  STDMETHODIMP GetFormattedText(LONG start, LONG end,
                                IDataObject **data_object) override {
    if (data_object != nullptr) {
      *data_object = nullptr;
    }
    return E_NOTIMPL;
  }

  STDMETHODIMP GetEmbedded(LONG position, REFGUID service,
                           REFIID riid, IUnknown **object) override {
    if (object != nullptr) {
      *object = nullptr;
    }
    return E_NOTIMPL;
  }

  STDMETHODIMP QueryInsertEmbedded(const GUID *service,
                                   const FORMATETC *format,
                                   BOOL *insertable) override {
    if (insertable == nullptr) {
      return E_POINTER;
    }
    *insertable = FALSE;
    return S_OK;
  }

  STDMETHODIMP InsertEmbedded(DWORD flags, LONG start, LONG end,
                              IDataObject *data_object,
                              TS_TEXTCHANGE *change) override {
    return E_NOTIMPL;
  }

  STDMETHODIMP InsertTextAtSelection(DWORD flags,
                                     const WCHAR *new_text, ULONG cch,
                                     LONG *start, LONG *end,
                                     TS_TEXTCHANGE *change) override {
    if ((new_text == nullptr && cch != 0)) {
      return E_INVALIDARG;
    }

    const LONG old_start = selection_start_;
    const LONG old_end = selection_end_;
    const LONG new_end = old_start + static_cast<LONG>(cch);

    if ((flags & TS_IAS_NOQUERY) == 0) {
      if (start == nullptr || end == nullptr) {
        return E_POINTER;
      }
      *start = old_start;
      *end = new_end;
    }

    if ((flags & TS_IAS_QUERYONLY) != 0) {
      return S_OK;
    }

    if (!HasWriteLock()) {
      return TS_E_NOLOCK;
    }
    if (change == nullptr) {
      return E_POINTER;
    }

    ReplaceRange(old_start, old_end, new_text, cch, change);
    return S_OK;
  }

  STDMETHODIMP InsertEmbeddedAtSelection(DWORD flags,
                                         IDataObject *data_object,
                                         LONG *start, LONG *end,
                                         TS_TEXTCHANGE *change) override {
    return E_NOTIMPL;
  }

  STDMETHODIMP RequestSupportedAttrs(DWORD flags, ULONG count,
                                     const TS_ATTRID *attrs) override {
    if (attrs == nullptr && count != 0) {
      return E_POINTER;
    }
    input_scope_attr_supported_ = false;
    for (ULONG i = 0; i < count; ++i) {
      if (::IsEqualGUID(kGuidPropInputscope, attrs[i])) {
        input_scope_attr_supported_ = true;
      }
    }
    return S_OK;
  }

  STDMETHODIMP RequestAttrsAtPosition(LONG position, ULONG count,
                                      const TS_ATTRID *attrs,
                                      DWORD flags) override {
    if (attrs == nullptr && count != 0) {
      return E_POINTER;
    }
    for (ULONG i = 0; i < count; ++i) {
      if (::IsEqualGUID(kGuidPropInputscope, attrs[i])) {
        input_scope_attr_supported_ = true;
      }
    }
    return S_OK;
  }

  STDMETHODIMP RequestAttrsTransitioningAtPosition(
      LONG position, ULONG count, const TS_ATTRID *attrs,
      DWORD flags) override {
    return S_OK;
  }

  STDMETHODIMP FindNextAttrTransition(
      LONG start, LONG halt, ULONG count, const TS_ATTRID *attrs,
      DWORD flags, LONG *next, BOOL *found,
      LONG *found_offset) override {
    if (next == nullptr || found == nullptr || found_offset == nullptr) {
      return E_POINTER;
    }
    *next = halt;
    *found = FALSE;
    *found_offset = 0;
    return S_OK;
  }

  STDMETHODIMP RetrieveRequestedAttrs(ULONG count,
                                      TS_ATTRVAL *attrs,
                                      ULONG *fetched) override {
    if (fetched == nullptr || (attrs == nullptr && count != 0)) {
      return E_POINTER;
    }
    *fetched = 0;
    if (count == 0 || !input_scope_attr_supported_) {
      return S_OK;
    }

    attrs[0].idAttr = kGuidPropInputscope;
    attrs[0].dwOverlapId = 0;
    ::VariantInit(&attrs[0].varValue);
    attrs[0].varValue.vt = VT_UNKNOWN;
    attrs[0].varValue.punkVal = static_cast<ITfInputScope*>(this);
    AddRef();
    *fetched = 1;
    return S_OK;
  }

  STDMETHODIMP GetEndACP(LONG *end) override {
    if (!HasReadLock()) {
      return TS_E_NOLOCK;
    }
    if (end == nullptr) {
      return E_POINTER;
    }
    *end = static_cast<LONG>(text_.size());
    return S_OK;
  }

  STDMETHODIMP GetActiveView(TsViewCookie *view) override {
    if (view == nullptr) {
      return E_POINTER;
    }
    *view = kViewCookie;
    return S_OK;
  }

  STDMETHODIMP GetACPFromPoint(TsViewCookie view, const POINT *point,
                               DWORD flags, LONG *position) override {
    if (!HasReadLock()) {
      return TS_E_NOLOCK;
    }
    return TS_E_NOLAYOUT;
  }

  STDMETHODIMP GetTextExt(TsViewCookie view, LONG start, LONG end,
                          RECT *rect, BOOL *clipped) override {
    if (!HasReadLock()) {
      return TS_E_NOLOCK;
    }
    if (rect == nullptr || clipped == nullptr) {
      return E_POINTER;
    }
    ::SetRectEmpty(rect);
    *clipped = FALSE;
    return TS_E_NOLAYOUT;
  }

  STDMETHODIMP GetScreenExt(TsViewCookie view, RECT *rect) override {
    if (rect == nullptr) {
      return E_POINTER;
    }
    ::SetRectEmpty(rect);
    return S_OK;
  }

  STDMETHODIMP GetWnd(TsViewCookie view, HWND *window) override {
    if (window == nullptr) {
      return E_POINTER;
    }
    *window = nullptr;
    return S_OK;
  }

  // ITfInputScope
  STDMETHODIMP GetInputScopes(InputScope **input_scopes,
                              UINT *count) override {
    if (input_scopes == nullptr || count == nullptr) {
      return E_POINTER;
    }
    auto* scopes = static_cast<InputScope *>(
        ::CoTaskMemAlloc(sizeof(InputScope)));
    if (scopes == nullptr) {
      return E_OUTOFMEMORY;
    }
    scopes[0] = IS_DEFAULT;
    *input_scopes = scopes;
    *count = 1;
    return S_OK;
  }

  STDMETHODIMP GetPhrase(BSTR **phrases, UINT *count) override {
    if (phrases == nullptr || count == nullptr) {
      return E_POINTER;
    }
    *phrases = nullptr;
    *count = 0;
    return S_OK;
  }

  STDMETHODIMP GetRegularExpression(BSTR *regexp) override {
    if (regexp == nullptr) {
      return E_POINTER;
    }
    *regexp = nullptr;
    return S_OK;
  }

  STDMETHODIMP GetSRGS(BSTR *srgs) override {
    if (srgs == nullptr) {
      return E_POINTER;
    }
    *srgs = nullptr;
    return S_OK;
  }

  STDMETHODIMP GetXML(BSTR *xml) override {
    if (xml == nullptr) {
      return E_POINTER;
    }
    *xml = nullptr;
    return S_OK;
  }

  // ITfContextOwnerCompositionSink
  STDMETHODIMP OnStartComposition(ITfCompositionView *composition,
                                  BOOL *ok) override {
    if (ok == nullptr) {
      return E_POINTER;
    }
    composition_started_ = true;
    composition_ended_ = false;
    *ok = TRUE;
    return S_OK;
  }

  STDMETHODIMP OnUpdateComposition(ITfCompositionView *composition,
                                   ITfRange *new_range) override {
    composition_updated_ = true;
    return S_OK;
  }

  STDMETHODIMP OnEndComposition(ITfCompositionView *composition) override {
    composition_ended_ = true;
    return S_OK;
  }

 private:
  ~TextStore() {
    if (sink_ != nullptr) {
      sink_->Release();
      sink_ = nullptr;
    }
  }

  bool HasReadLock() const {
    return lock_type_ == TS_LF_READ || lock_type_ == TS_LF_READWRITE;
  }

  bool HasWriteLock() const {
    return lock_type_ == TS_LF_READWRITE;
  }

  bool ValidRange(LONG start, LONG end) const {
    const LONG size = static_cast<LONG>(text_.size());
    return start >= 0 && end >= start && end <= size;
  }

  void GrantLock(DWORD lock_type, HRESULT *session_result) {
    lock_type_ = lock_type;
    *session_result = sink_->OnLockGranted(lock_type);
    lock_type_ = 0;
  }

  void ReplaceRange(LONG start, LONG end,
                    const WCHAR *new_text, ULONG cch,
                    TS_TEXTCHANGE *change) {
    const std::wstring replacement =
        (new_text == nullptr || cch == 0)
            ? std::wstring()
            : std::wstring(new_text, new_text + cch);

    text_.replace(static_cast<size_t>(start),
                  static_cast<size_t>(end - start), replacement);

    change->acpStart = start;
    change->acpOldEnd = end;
    change->acpNewEnd = start + static_cast<LONG>(cch);

    selection_start_ = change->acpNewEnd;
    selection_end_ = change->acpNewEnd;
  }

  std::atomic<ULONG> ref_count_{1};
  ITextStoreACPSink *sink_ = nullptr;
  DWORD sink_mask_ = 0;
  DWORD lock_type_ = 0;
  DWORD pending_lock_ = 0;

  std::wstring text_;
  LONG selection_start_ = 0;
  LONG selection_end_ = 0;

  bool composition_started_ = false;
  bool composition_updated_ = false;
  bool composition_ended_ = false;
  bool input_scope_attr_supported_ = false;
};

void PumpMessages(std::chrono::milliseconds duration) {
  const auto deadline = std::chrono::steady_clock::now() + duration;
  MSG message = {};
  while (std::chrono::steady_clock::now() < deadline) {
    while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&message);
      ::DispatchMessageW(&message);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}


void PrintHr(const wchar_t *name, HRESULT hr) {
  std::wprintf(L"%ls=0x%08lX\n", name,
               static_cast<unsigned long>(hr));
}

class CompositionOwnerProbe final : public ITfEditSession {
 public:
  explicit CompositionOwnerProbe(ITfContext *context) : context_(context) {
    if (context_ != nullptr) {
      context_->AddRef();
    }
  }

  CompositionOwnerProbe(const CompositionOwnerProbe &) = delete;
  CompositionOwnerProbe &operator=(const CompositionOwnerProbe &) = delete;

  STDMETHODIMP QueryInterface(REFIID riid, void **object) override {
    if (object == nullptr) {
      return E_POINTER;
    }
    *object = nullptr;
    if (::IsEqualIID(riid, IID_IUnknown) ||
        ::IsEqualIID(riid, IID_ITfEditSession)) {
      *object = static_cast<ITfEditSession *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }

  STDMETHODIMP_(ULONG) AddRef() override { return ++ref_count_; }

  STDMETHODIMP_(ULONG) Release() override {
    const ULONG result = --ref_count_;
    if (result == 0) {
      delete this;
    }
    return result;
  }

  STDMETHODIMP DoEditSession(TfEditCookie edit_cookie) override {
    if (context_ == nullptr) {
      return E_FAIL;
    }
    wil::com_ptr_nothrow<ITfContextComposition> context_composition;
    if (FAILED(context_->QueryInterface(IID_PPV_ARGS(&context_composition))) ||
        context_composition == nullptr) {
      return E_FAIL;
    }
    wil::com_ptr_nothrow<IEnumITfCompositionView> compositions;
    if (FAILED(context_composition->FindComposition(
            edit_cookie, nullptr, &compositions)) ||
        compositions == nullptr) {
      return E_FAIL;
    }
    while (true) {
      wil::com_ptr_nothrow<ITfCompositionView> composition;
      ULONG fetched = 0;
      const HRESULT next_hr = compositions->Next(1, &composition, &fetched);
      if (FAILED(next_hr)) {
        return next_hr;
      }
      if (next_hr != S_OK || fetched == 0 || composition == nullptr) {
        break;
      }
      ++composition_count_;
      GUID owner_clsid = GUID_NULL;
      if (SUCCEEDED(composition->GetOwnerClsid(&owner_clsid)) &&
          ::IsEqualCLSID(owner_clsid,
                         mozc::win32::TsfProfile::GetTextServiceGuid())) {
        mozc_owner_clsid_observed_ = true;
      }
    }
    succeeded_ = true;
    return S_OK;
  }

  bool succeeded() const { return succeeded_; }
  int composition_count() const { return composition_count_; }
  bool mozc_owner_clsid_observed() const {
    return mozc_owner_clsid_observed_;
  }

 private:
  ~CompositionOwnerProbe() {
    if (context_ != nullptr) {
      context_->Release();
    }
  }

  std::atomic<ULONG> ref_count_{1};
  ITfContext *context_ = nullptr;
  bool succeeded_ = false;
  int composition_count_ = 0;
  bool mozc_owner_clsid_observed_ = false;
};

}  // namespace

#include "win32/tip/tip_private_context.h"
#include "win32/tip/tip_text_service.h"
#include "win32/tip/tip_voice_input_bridge.h"
#include "win32/tip/tip_voice_input_controller.h"

namespace {

using mozc::win32::tsf::TipDllModule;
using mozc::win32::tsf::TipPrivateContext;
using mozc::win32::tsf::TipTextService;
using mozc::win32::tsf::TipTextServiceFactory;
using mozc::win32::tsf::TipVoiceInputEvent;
using mozc::win32::tsf::TipVoiceInputEventType;

// Process-local COM class object used only by this probe. Registering it with
// CoRegisterClassObject does not install or modify a system COM/TSF
// registration. It lets TSF activate this probe build as the already
// registered Mozc profile inside this process, which is necessary because a
// purely manual ActivateEx call is not a formal text-service activation.
class ProbeTipClassFactory final : public IClassFactory {
 public:
  ProbeTipClassFactory() = default;
  ProbeTipClassFactory(const ProbeTipClassFactory&) = delete;
  ProbeTipClassFactory& operator=(const ProbeTipClassFactory&) = delete;

  STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
    if (object == nullptr) {
      return E_POINTER;
    }
    *object = nullptr;
    if (::IsEqualIID(riid, IID_IUnknown) ||
        ::IsEqualIID(riid, IID_IClassFactory)) {
      *object = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }

  STDMETHODIMP_(ULONG) AddRef() override { return ++ref_count_; }

  STDMETHODIMP_(ULONG) Release() override {
    const ULONG result = --ref_count_;
    if (result == 0) {
      delete this;
    }
    return result;
  }

  STDMETHODIMP CreateInstance(IUnknown* unknown, REFIID interface_id,
                              void** object) override {
    if (object == nullptr) {
      return E_POINTER;
    }
    *object = nullptr;
    if (unknown != nullptr) {
      return CLASS_E_NOAGGREGATION;
    }
    wil::com_ptr_nothrow<TipTextService> service =
        TipTextServiceFactory::Create();
    if (service == nullptr) {
      return E_FAIL;
    }
    const HRESULT hr = service->QueryInterface(interface_id, object);
    if (SUCCEEDED(hr)) {
      service_ = service;
    }
    return hr;
  }

  STDMETHODIMP LockServer(BOOL lock) override { return S_OK; }

  wil::com_ptr_nothrow<TipTextService> service() const { return service_; }

 private:
  ~ProbeTipClassFactory() = default;

  std::atomic<ULONG> ref_count_{1};
  wil::com_ptr_nothrow<TipTextService> service_;
};

class ProbeTipClassRegistration final {
 public:
  ProbeTipClassRegistration() : factory_(new ProbeTipClassFactory()) {
    hr_ = ::CoRegisterClassObject(
        mozc::win32::TsfProfile::GetTextServiceGuid(), factory_,
        CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &cookie_);
    if (FAILED(hr_)) {
      factory_->Release();
      factory_ = nullptr;
    }
  }

  ProbeTipClassRegistration(const ProbeTipClassRegistration&) = delete;
  ProbeTipClassRegistration& operator=(const ProbeTipClassRegistration&) =
      delete;

  ~ProbeTipClassRegistration() {
    if (SUCCEEDED(hr_)) {
      ::CoRevokeClassObject(cookie_);
    }
    if (factory_ != nullptr) {
      factory_->Release();
    }
  }

  HRESULT hr() const { return hr_; }
  ProbeTipClassFactory* factory() const { return factory_; }

 private:
  ProbeTipClassFactory* factory_ = nullptr;
  DWORD cookie_ = 0;
  HRESULT hr_ = E_FAIL;
};

HRESULT ActivateMozcProfileForProcess() {
  ITfInputProcessorProfiles* profiles = nullptr;
  HRESULT hr = ::TF_CreateInputProcessorProfiles(&profiles);
  if (FAILED(hr) || profiles == nullptr) {
    if (profiles != nullptr) {
      profiles->Release();
    }
    return FAILED(hr) ? hr : E_FAIL;
  }

  ITfInputProcessorProfileMgr* profile_mgr = nullptr;
  hr = profiles->QueryInterface(IID_PPV_ARGS(&profile_mgr));
  profiles->Release();
  if (FAILED(hr) || profile_mgr == nullptr) {
    if (profile_mgr != nullptr) {
      profile_mgr->Release();
    }
    return FAILED(hr) ? hr : E_NOINTERFACE;
  }

  // Unlike the smoke helper, do not use TF_IPPMF_FORSESSION and do not update
  // the user's enabled-profile registry state. The activation is scoped to
  // this probe process and disappears with it.
  hr = profile_mgr->ActivateProfile(
      TF_PROFILETYPE_INPUTPROCESSOR,
      mozc::win32::TsfProfile::GetLangId(),
      mozc::win32::TsfProfile::GetTextServiceGuid(),
      mozc::win32::TsfProfile::GetProfileGuid(), nullptr,
      TF_IPPMF_FORPROCESS);
  profile_mgr->Release();
  return hr;
}

void PrintBool(const wchar_t* name, bool value) {
  std::wprintf(L"%ls=%ls\n", name, value ? L"true" : L"false");
}

const wchar_t* VoiceRejectReasonName(
    mozc::win32::tsf::TipVoiceInputRejectReason reason) {
  using mozc::win32::tsf::TipVoiceInputRejectReason;
  switch (reason) {
    case TipVoiceInputRejectReason::kNone:
      return L"none";
    case TipVoiceInputRejectReason::kInvalidEvent:
      return L"invalid_event";
    case TipVoiceInputRejectReason::kInvalidText:
      return L"invalid_text";
    case TipVoiceInputRejectReason::kBusy:
      return L"busy";
    case TipVoiceInputRejectReason::kNoActiveGeneration:
      return L"no_active_generation";
    case TipVoiceInputRejectReason::kStaleGeneration:
      return L"stale_generation";
    case TipVoiceInputRejectReason::kUnexpectedSequence:
      return L"unexpected_sequence";
    case TipVoiceInputRejectReason::kPrivacyBlocked:
      return L"privacy_blocked";
    case TipVoiceInputRejectReason::kContextBlocked:
      return L"context_blocked";
    case TipVoiceInputRejectReason::kScheduleFailed:
      return L"schedule_failed";
  }
  return L"unknown";
}

void PrintVoiceDecision(const wchar_t* name,
                        const mozc::win32::tsf::TipVoiceInputDecision&
                            decision) {
  std::wprintf(L"%ls_reject_reason=%ls\n", name,
               VoiceRejectReasonName(decision.reject_reason));
}

TipVoiceInputEvent MakeEvent(TipVoiceInputEventType type, uint64_t generation,
                             uint64_t sequence, const char* text = "") {
  TipVoiceInputEvent event;
  event.type = type;
  event.generation = generation;
  event.sequence = sequence;
  event.text = text;
  return event;
}

// Scripted conversion backend used only inside this probe binary. The build
// tree has no installed mozc_server endpoint, and this gate explicitly forbids
// installing or registering a modified TIP. This backend therefore exercises
// the TIP/TSF edit-session path without claiming converter correctness.
class ScriptedProbeClient final : public mozc::client::ClientInterface {
 public:
  void SetIPCClientFactory(
      mozc::IPCClientFactoryInterface* client_factory) override {}
  void SetServerLauncher(
      std::unique_ptr<mozc::client::ServerLauncherInterface> server_launcher)
      override {}
  bool IsValidRunLevel() const override { return true; }
  bool EnsureConnection() override { return true; }
  bool EnsureSession() override { return true; }
  bool CheckVersionOrRestartServer() override { return true; }

  void Reset() override {
    composition_text_.clear();
    conversion_active_ = false;
  }

  bool PingServer() const override { return true; }
  bool NoOperation() override { return true; }
  void EnableCascadingWindow(bool enable) override {}
  void set_timeout(absl::Duration timeout) override {}
  void set_suppress_error_dialog(bool suppress) override {}
  bool IsDirectModeCommand(const mozc::commands::KeyEvent& key) const override {
    return false;
  }
  bool SetConfig(const mozc::config::Config& config) override { return true; }
  bool ClearUserHistory() override { return true; }
  bool ClearUserPrediction() override { return true; }
  bool ClearUnusedUserPrediction() override { return true; }
  bool Shutdown() override { return true; }
  bool SyncData() override { return true; }
  bool Reload() override { return true; }
  bool Cleanup() override { return true; }
  bool LaunchTool(absl::string_view mode,
                  absl::string_view extra_arg) override {
    return false;
  }
  bool LaunchToolWithProtoBuf(const mozc::commands::Output& output) override {
    return false;
  }
  bool OpenBrowser(absl::string_view url) override { return false; }

  bool TestSendKeyWithContext(const mozc::commands::KeyEvent& key,
                              const mozc::commands::Context& context,
                              mozc::commands::Output* output) override {
    return SendKeyWithContext(key, context, output);
  }

  void set_client_capability(
      const mozc::commands::Capability& capability) override {}

  bool GetConfig(mozc::config::Config* config) override {
    if (config == nullptr) {
      return false;
    }
    config->Clear();
    return true;
  }

  bool SendCommandWithContext(
      const mozc::commands::SessionCommand& command,
      const mozc::commands::Context& context,
      mozc::commands::Output* output) override {
    if (output == nullptr) {
      return false;
    }
    output->Clear();
    output->set_consumed(true);

    switch (command.type()) {
      case mozc::commands::SessionCommand::TURN_ON_IME:
        conversion_active_ = false;
        return true;
      case mozc::commands::SessionCommand::UPDATE_COMPOSITION: {
        if (command.composition_events_size() != 1) {
          return false;
        }
        composition_text_ =
            command.composition_events(0).composition_string();
        conversion_active_ = false;
        FillPreedit(output, composition_text_, false);
        return true;
      }
      case mozc::commands::SessionCommand::REVERT:
        composition_text_.clear();
        conversion_active_ = false;
        return true;
      default:
        return false;
    }
  }

  bool SendKeyWithContext(const mozc::commands::KeyEvent& key,
                          const mozc::commands::Context& context,
                          mozc::commands::Output* output) override {
    if (output == nullptr || composition_text_.empty() ||
        !key.has_special_key() ||
        key.special_key() != mozc::commands::KeyEvent::SPACE) {
      return false;
    }
    output->Clear();
    output->set_consumed(true);
    conversion_active_ = true;
    const std::string converted = ConvertedText(composition_text_);
    FillPreedit(output, converted, true);

    auto* window = output->mutable_candidate_window();
    window->set_focused_index(0);
    window->set_size(1);
    window->set_position(0);
    window->set_category(mozc::commands::CONVERSION);
    auto* candidate = window->add_candidate();
    candidate->set_index(0);
    candidate->set_id(0);
    candidate->set_value(converted);
    return true;
  }

 private:
  static std::string ConvertedText(const std::string& text) {
    if (text == "かんじ") {
      return "感じ";
    }
    return text;
  }

  static void FillPreedit(mozc::commands::Output* output,
                          const std::string& text, bool conversion) {
    auto* preedit = output->mutable_preedit();
    const size_t length = mozc::Util::CharsLen(text);
    preedit->set_cursor(length);
    auto* segment = preedit->add_segment();
    segment->set_annotation(conversion
                                ? mozc::commands::Preedit::Segment::HIGHLIGHT
                                : mozc::commands::Preedit::Segment::UNDERLINE);
    segment->set_value(text);
    segment->set_value_length(length);
    segment->set_key(text);
    if (conversion) {
      preedit->set_highlighted_position(0);
      preedit->set_transliteration_scope(
          mozc::commands::Preedit::TRANSLITERATION_SCOPE_WHOLE);
    }
  }

  std::string composition_text_;
  bool conversion_active_ = false;
};

class ScriptedProbeClientFactory final
    : public mozc::client::ClientFactoryInterface {
 public:
  std::unique_ptr<mozc::client::ClientInterface> NewClient() override {
    return std::make_unique<ScriptedProbeClient>();
  }
};

class TipModuleLifetime final {
 public:
  TipModuleLifetime()
      : module_handle_(::GetModuleHandleW(nullptr)),
        initialized_(module_handle_ != nullptr &&
                     TipTextServiceFactory::OnDllProcessAttach(
                         module_handle_, true)) {
    if (initialized_) {
      TipDllModule::set_module_handle(module_handle_);
    }
  }

  TipModuleLifetime(const TipModuleLifetime&) = delete;
  TipModuleLifetime& operator=(const TipModuleLifetime&) = delete;

  ~TipModuleLifetime() {
    if (initialized_) {
      TipTextServiceFactory::OnDllProcessDetach(module_handle_, true);
      TipDllModule::set_module_handle(nullptr);
    }
  }

  bool initialized() const { return initialized_; }

 private:
  HINSTANCE module_handle_;
  bool initialized_;
};

}  // namespace

int wmain() {
  std::wprintf(L"probe_mode=process_scoped_profile_synthetic_host\n");

  mozc::ScopedCOMInitializer com_initializer;
  HRESULT hr = com_initializer.error_code();
  PrintHr(L"CoInitialize", hr);
  if (FAILED(hr)) {
    return 10;
  }

  ScriptedProbeClientFactory client_factory;
  mozc::client::ClientFactory::SetClientFactory(&client_factory);
  PrintBool(L"scripted_conversion_backend", true);

  TipModuleLifetime tip_module_lifetime;
  if (!tip_module_lifetime.initialized()) {
    std::wprintf(L"TipModuleAttach=FAIL\n");
    return 15;
  }

  ProbeTipClassRegistration tip_class_registration;
  hr = tip_class_registration.hr();
  PrintHr(L"CoRegisterClassObject_ProbeTip", hr);
  if (FAILED(hr)) {
    return 17;
  }

  ITfThreadMgr* thread_mgr = nullptr;
  hr = ::CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&thread_mgr));
  PrintHr(L"CoCreateInstance_ThreadMgr", hr);
  if (FAILED(hr) || thread_mgr == nullptr) {
    return 20;
  }

  TfClientId client_id = TF_CLIENTID_NULL;
  hr = thread_mgr->Activate(&client_id);
  PrintHr(L"ThreadMgr_Activate", hr);
  if (FAILED(hr) || client_id == TF_CLIENTID_NULL) {
    thread_mgr->Release();
    return 30;
  }

  hr = ActivateMozcProfileForProcess();
  PrintHr(L"ActivateProfile_ForProcess", hr);
  if (FAILED(hr)) {
    thread_mgr->Deactivate();
    thread_mgr->Release();
    return 35;
  }

  ITfDocumentMgr* document_mgr = nullptr;
  hr = thread_mgr->CreateDocumentMgr(&document_mgr);
  PrintHr(L"CreateDocumentMgr", hr);
  if (FAILED(hr) || document_mgr == nullptr) {
    thread_mgr->Deactivate();
    thread_mgr->Release();
    return 70;
  }

  TextStore* store = new TextStore();
  ITfContext* context = nullptr;
  TfEditCookie edit_cookie = 0;
  hr = document_mgr->CreateContext(
      client_id, 0, static_cast<ITextStoreACP*>(store), &context,
      &edit_cookie);
  PrintHr(L"CreateContext", hr);
  if (FAILED(hr) || context == nullptr) {
    store->Release();
    document_mgr->Release();
    thread_mgr->Deactivate();
    thread_mgr->Release();
    return 80;
  }

  hr = document_mgr->Push(context);
  PrintHr(L"DocumentMgr_Push", hr);
  if (FAILED(hr)) {
    context->Release();
    store->Release();
    document_mgr->Release();
    thread_mgr->Deactivate();
    thread_mgr->Release();
    return 90;
  }

  hr = thread_mgr->SetFocus(document_mgr);
  PrintHr(L"ThreadMgr_SetFocus", hr);
  PumpMessages(std::chrono::milliseconds(750));

  wil::com_ptr_nothrow<TipTextService> service =
      tip_class_registration.factory()->service();
  PrintBool(L"probe_class_factory_service_observed", service != nullptr);
  if (service == nullptr) {
    document_mgr->Pop(TF_POPF_ALL);
    context->Release();
    store->Release();
    document_mgr->Release();
    thread_mgr->Deactivate();
    thread_mgr->Release();
    return 95;
  }

  PrintBool(L"private_context_exists_before_events",
            service->GetPrivateContext(context) != nullptr);
  const auto begin_decision = service->HandleVoiceInputEvent(
      context, MakeEvent(TipVoiceInputEventType::kBegin, 1, 0));
  const bool begin_accepted = begin_decision.accepted;
  PumpMessages(std::chrono::milliseconds(150));
  const auto partial_decision = service->HandleVoiceInputEvent(
      context,
      MakeEvent(TipVoiceInputEventType::kPartial, 1, 1, "かん"));
  const bool partial_accepted = partial_decision.accepted;
  PumpMessages(std::chrono::milliseconds(500));
  const auto final_decision = service->HandleVoiceInputEvent(
      context,
      MakeEvent(TipVoiceInputEventType::kFinal, 1, 2, "かんじ"));
  const bool final_accepted = final_decision.accepted;
  PumpMessages(std::chrono::milliseconds(1000));
  const auto stale_decision = service->HandleVoiceInputEvent(
      context,
      MakeEvent(TipVoiceInputEventType::kPartial, 1, 3, "かんじ"));
  const bool stale_accepted = stale_decision.accepted;

  const auto has_conversion_candidates = [&]() {
    TipPrivateContext* private_context = service->GetPrivateContext(context);
    return private_context != nullptr &&
           private_context->last_output().has_candidate_window() &&
           private_context->last_output().candidate_window().size() > 0;
  };
  const bool review_candidates_after_partial_final =
      has_conversion_candidates();

  CompositionOwnerProbe *owner_probe = new CompositionOwnerProbe(context);
  HRESULT owner_edit_session_result = S_OK;
  const HRESULT owner_request_hr = context->RequestEditSession(
      service->GetClientID(), owner_probe, TF_ES_SYNC | TF_ES_READ,
      &owner_edit_session_result);
  const bool owner_probe_succeeded =
      SUCCEEDED(owner_request_hr) && SUCCEEDED(owner_edit_session_result) &&
      owner_probe->succeeded();
  const int owner_probe_composition_count =
      owner_probe_succeeded ? owner_probe->composition_count() : 0;
  const bool mozc_owner_clsid_observed =
      owner_probe_succeeded && owner_probe->mozc_owner_clsid_observed();
  owner_probe->Release();

  // A final event can also be the first text event of a generation. Keep this
  // as a fallback diagnostic when the primary partial→final scenario fails;
  // after a successful final the generation is intentionally still in review
  // and a new generation must be rejected as busy.
  mozc::win32::tsf::TipVoiceInputDecision direct_final_begin_decision;
  mozc::win32::tsf::TipVoiceInputDecision direct_final_decision;
  const bool direct_final_diagnostic_run = !final_accepted;
  bool direct_final_candidates_observed = false;
  if (direct_final_diagnostic_run) {
    direct_final_begin_decision = service->HandleVoiceInputEvent(
        context, MakeEvent(TipVoiceInputEventType::kBegin, 2, 0));
    direct_final_decision = service->HandleVoiceInputEvent(
        context,
        MakeEvent(TipVoiceInputEventType::kFinal, 2, 1, "かんじ"));
    PumpMessages(std::chrono::milliseconds(500));
    direct_final_candidates_observed = has_conversion_candidates();
  }

  PrintBool(L"begin_accepted", begin_accepted);
  PrintVoiceDecision(L"begin", begin_decision);
  PrintBool(L"partial_accepted", partial_accepted);
  PrintVoiceDecision(L"partial", partial_decision);
  PrintBool(L"final_accepted", final_accepted);
  PrintVoiceDecision(L"final", final_decision);
  PrintVoiceDecision(L"stale", stale_decision);
  PrintBool(L"stale_partial_rejected", !stale_accepted);
  PrintBool(L"direct_final_diagnostic_run", direct_final_diagnostic_run);
  if (direct_final_diagnostic_run) {
    PrintVoiceDecision(L"direct_final_begin", direct_final_begin_decision);
    PrintBool(L"direct_final_accepted", direct_final_decision.accepted);
    PrintVoiceDecision(L"direct_final", direct_final_decision);
    PrintBool(L"direct_final_candidates_observed",
              direct_final_candidates_observed);
  }
  PrintBool(L"composition_started", store->composition_started());
  PrintBool(L"composition_updated", store->composition_updated());
  PrintBool(L"composition_ended", store->composition_ended());
  PrintBool(L"owner_probe_succeeded", owner_probe_succeeded);
  std::wprintf(L"owner_probe_composition_count=%d\n",
               owner_probe_composition_count);
  PrintBool(L"mozc_owner_clsid_observed", mozc_owner_clsid_observed);
  std::wprintf(L"text_length=%zu\n", store->text().size());

  const bool conversion_candidates_observed =
      review_candidates_after_partial_final;
  PrintBool(L"conversion_candidates_observed",
            conversion_candidates_observed);

  int result = 0;
  if (!begin_accepted || !partial_accepted || !final_accepted) {
    std::wprintf(L"gate_voice_events=FAIL\n");
    result = 100;
  } else {
    std::wprintf(L"gate_voice_events=PASS\n");
  }
  if (stale_accepted) {
    std::wprintf(L"gate_stale_partial=FAIL\n");
    result = 110;
  } else {
    std::wprintf(L"gate_stale_partial=PASS\n");
  }
  if (!store->composition_started() || !store->composition_updated()) {
    std::wprintf(L"gate_composition_observed=FAIL\n");
    result = 120;
  } else {
    std::wprintf(L"gate_composition_observed=PASS\n");
  }
  if (!conversion_candidates_observed) {
    std::wprintf(L"gate_review_candidates=FAIL\n");
    result = 125;
  } else {
    std::wprintf(L"gate_review_candidates=PASS\n");
  }
  if (store->composition_ended()) {
    std::wprintf(L"gate_non_submit=FAIL\n");
    result = 130;
  } else {
    std::wprintf(L"gate_non_submit=PASS\n");
  }
  std::wprintf(L"TIP_VOICE_INPUT_PROBE=%ls\n",
               result == 0 ? L"PASS" : L"FAIL");

  document_mgr->Pop(TF_POPF_ALL);
  context->Release();
  store->Release();
  document_mgr->Release();
  thread_mgr->Deactivate();
  thread_mgr->Release();
  return result;
}
