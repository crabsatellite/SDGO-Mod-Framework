#pragma once

#include <windows.h>

#include <cstdio>
#include <cstdint>
#include <cstring>

#include "hangar_navigation.h"
#include "native_actions.h"
#include "sdgo/capsule_multipull_protocol.h"

class CapsuleMatrixActions {
public:
    enum Mode : uint32_t {
        kNone = 0,
        kFixed = 1,
        kCoin = 2,
        kCustom = 3,
        kActivity = 4,
        kMultipullFixed = 5,
        kMultipullCoin = 6,
        kMultipullActivity = 7,
    };

    struct Config {
        using Capture = int (*)(const wchar_t*);
        Capture capture = nullptr;
        bool (*pointer)(void*,void*,bool) = nullptr;
        bool repeat = false, blocked = false, preview = false;
        unsigned expected_count = 10, expected_repeat_count = 10;
        Mode mode = kNone;
        uint32_t machine_id = 0;
        uint32_t coin_machine_id = 0;
        uint32_t expected_price = 0;
    };

    enum Result {
        kWaitingForHangar = 0,
        kWaitingForMachine,
        kWaitingForMachineUi,
        kOpeningCapsuleRoom,
        kSelectingKind,
        kPagingMachines,
        kSelectingMachine,
        kOpeningDialog,
        kWaitingForDialog,
        kSwitchingCoinRadio,
        kSteppingCoinMachine,
        kDialogReady,
        kSubmittingDraw,
        kWaitingForReply,
        kClosingResult,
        kMultipullArming,
        kMultipullSubmitting,
        kMultipullWaitingResults,
        kMultipullClosingResults,
        kComplete,
        kUnbound,
        kMachineServiceMismatch,
        kMachineControlMismatch,
        kMachineDataMismatch,
        kTargetMachineMissing,
        kNavigationMismatch,
        kNativeActionRejected,
        kDialogMismatch,
        kCoinTargetUnreachable,
        kMultipullUnavailable,
        kMultipullRejected,
        kServerRejected,
        kTransportRejected,
        kResultControlMismatch,
        kNativeFault,
    };

    bool Bind(
        const SdgoApi* api,
        SdgoMod* mod,
        NativeActions* native,
        HangarNavigation* navigation,
        const Config& config)
    {
        if (!api || !api->Symbol || !api->HookCode || !mod || !native || !navigation ||
            config.mode == kNone || !config.machine_id)
            return false;
        if ((config.mode == kCoin || config.mode == kMultipullCoin) && !config.coin_machine_id)
            return false;
        if (active_ && active_ != this)
            return false;

        api_ = api;
        mod_ = mod;
        native_ = native;
        navigation_ = navigation;
        config_ = config;

        serviceManagedPointer_ = Symbol<void*>("flow.service_managed_pointer");
        serviceFindByName_ = Symbol<ServiceFindByNameFn>("flow.service_find_by_name");
        nativeWStringCtor_ = Symbol<NativeWStringCtorFn>("flow.native_wstring_ctor");
        nativeWStringDtor_ = Symbol<NativeWStringDtorFn>("flow.native_wstring_dtor");
        nativeUiFindControl_ = Symbol<NativeUiFindControlFn>("flow.native_ui_find_control");
        machineVtable_ = Symbol<void*>("flow.capsule_machine_vtable");
        machineCallback_ = Symbol<UiCallbackFn>("flow.capsule_machine_callback");
        buyingVtable_ = Symbol<void*>("flow.onboarding_buying_vtable");
        buyAction_ = Symbol<UiCallbackFn>("flow.capsule_buy_action");
        activityDialogVtable_ = Symbol<void*>("flow.capsule_activity_dialog_vtable");
        activityDialogClone_ = Symbol<DialogCloneFn>("flow.capsule_activity_dialog_clone");
        activityBuyAction_ = Symbol<UiCallbackFn>("flow.capsule_activity_buy_action");
        customBuyVtable_ = Symbol<void*>("test.capsule.custom_buy_vtable");
        customBuyCallback_ = Symbol<UiCallbackFn>("test.capsule.custom_buy_callback");
        customBuyClone_ = Symbol<DialogCloneFn>("test.capsule.custom_buy_clone");
        customMgrVtable_ = Symbol<void*>("test.capsule.custom_mgr_vtable");
        capsuleBuyingVtable_ = Symbol<void*>("flow.capsule_buying_vtable");
        resultCallback_ = Symbol<UiCallbackFn>("flow.capsule_result_callback");
        replyDispatch_ = Symbol<ReplyDispatchFn>("flow.capsule_reply_dispatch");

        if (!serviceManagedPointer_ || !serviceFindByName_ || !nativeWStringCtor_ ||
            !nativeWStringDtor_ || !nativeUiFindControl_ || !machineVtable_ ||
            !machineCallback_ || !buyingVtable_ || !buyAction_ ||
            !activityDialogVtable_ || !activityDialogClone_ || !activityBuyAction_ ||
            !customBuyVtable_ || !customBuyCallback_ || !customBuyClone_ ||
            !customMgrVtable_ || !capsuleBuyingVtable_ || !resultCallback_ ||
            !replyDispatch_)
            return false;

        active_ = this;
        if (!api_->HookCode(
                mod_,
                "flow.capsule_activity_dialog_clone",
                reinterpret_cast<void*>(&ObserveActivityDialogClone),
                reinterpret_cast<void**>(&activityDialogClone_)) ||
            !api_->HookCode(
                mod_,
                "test.capsule.custom_buy_clone",
                reinterpret_cast<void*>(&ObserveCustomDialogClone),
                reinterpret_cast<void**>(&customBuyClone_)) ||
            !api_->HookCode(
                mod_,
                "flow.capsule_reply_dispatch",
                reinterpret_cast<void*>(&ObserveReplyDispatch),
                reinterpret_cast<void**>(&replyDispatch_))) {
            active_ = nullptr;
            return false;
        }

        capsuleRoomInvoked_ = false;
        customSelectInvoked_ = false;
        dropInvoked_ = false;
        coinRadioClicked_ = false;
        coinSteps_ = 0;
        lastCoinDirection_ = 0;
        lastCoinMachine_ = 0;
        drawAttempted_ = false;
        resultCloseAttempted_ = false;
        multipullArmClicked_ = false;
        checkedBack_ = repeated_ = false;
        repeatInput_ = 0;
        purchaseFrame_ = confirmFrame_ = resultFrame_ = 0;
        purchasePainted_ = confirmPainted_ = resultPainted_ = false;
        multipullConfirmClicked_ = false;
        multipullCloseClicked_ = false;
        multipullBaselineSeq_ = 0;
        multipullFn_ = nullptr;
        giftExtStateFn_ = nullptr;
        requestSeqBefore_ = 0;
        InterlockedExchangePointer(&liveActivityDialog_, nullptr);
        InterlockedExchangePointer(&liveCustomDialog_, nullptr);
        InterlockedExchange(&ackSequence_, 0);
        InterlockedExchange(&ackOpcode_, 0);
        InterlockedExchange(&failSequence_, 0);
        InterlockedExchange(&failOpcode_, 0);
        InterlockedExchange(&failStatus_, 0);
        bound_ = true;
        return true;
    }

    int Poll(const SdgoGameTestContextV1* context)
    {
        const Result r = Step(context);
        if (context && (!loggedLast_ || lastResult_ != r)) {
            char msg[512]{};
            if ((r == kMachineControlMismatch || r == kResultControlMismatch || r == kDialogMismatch) && lastControlDiag_[0]) {
                sprintf_s(
                    msg,
                    "capsule matrix mode=%u machine=%u coin=%u state=%s (%s) ack=%u/0x%04X fail=%u/0x%04X(%u) coinSteps=%u",
                    static_cast<unsigned>(config_.mode),
                    config_.machine_id,
                    config_.coin_machine_id,
                    ResultName(r),
                    lastControlDiag_,
                    static_cast<unsigned>(InterlockedCompareExchange(&ackSequence_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&ackOpcode_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&failSequence_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&failOpcode_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&failStatus_, 0, 0)),
                    coinSteps_);
            } else {
                sprintf_s(
                    msg,
                    "capsule matrix mode=%u machine=%u coin=%u state=%s ack=%u/0x%04X fail=%u/0x%04X(%u) coinSteps=%u",
                    static_cast<unsigned>(config_.mode),
                    config_.machine_id,
                    config_.coin_machine_id,
                    ResultName(r),
                    static_cast<unsigned>(InterlockedCompareExchange(&ackSequence_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&ackOpcode_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&failSequence_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&failOpcode_, 0, 0)),
                    static_cast<unsigned>(InterlockedCompareExchange(&failStatus_, 0, 0)),
                    coinSteps_);
            }
            context->Observe(msg);
            lastResult_ = r;
            loggedLast_ = true;
        }
        if (r == kComplete) {
            if (context)
                context->Assert(1, "capsule matrix draw completed end-to-end with native UI and server ACK");
            return SDGO_GAME_TEST_PASS;
        }
        if (r >= kUnbound)
            return SDGO_GAME_TEST_FAIL;
        return SDGO_GAME_TEST_WAIT;
    }

    static const char* ModeName(Mode mode)
    {
        switch (mode) {
        case kFixed: return "fixed";
        case kCoin: return "coin";
        case kCustom: return "custom";
        case kActivity: return "activity";
        case kMultipullFixed: return "multipull_fixed";
        case kMultipullCoin: return "multipull_coin";
        case kMultipullActivity: return "multipull_activity";
        default: return "unknown";
        }
    }

    static const char* ResultName(Result r)
    {
        switch (r) {
        case kWaitingForHangar: return "waiting_for_hangar";
        case kWaitingForMachine: return "waiting_for_machine";
        case kWaitingForMachineUi: return "waiting_for_machine_ui";
        case kOpeningCapsuleRoom: return "opening_capsule_room";
        case kSelectingKind: return "selecting_kind";
        case kPagingMachines: return "paging_machines";
        case kSelectingMachine: return "selecting_machine";
        case kOpeningDialog: return "opening_dialog";
        case kWaitingForDialog: return "waiting_for_dialog";
        case kSwitchingCoinRadio: return "switching_coin_radio";
        case kSteppingCoinMachine: return "stepping_coin_machine";
        case kDialogReady: return "dialog_ready";
        case kSubmittingDraw: return "submitting_draw";
        case kWaitingForReply: return "waiting_for_reply";
        case kClosingResult: return "closing_result";
        case kMultipullArming: return "multipull_arming";
        case kMultipullSubmitting: return "multipull_submitting";
        case kMultipullWaitingResults: return "multipull_waiting_results";
        case kMultipullClosingResults: return "multipull_closing_results";
        case kComplete: return "complete";
        case kUnbound: return "unbound";
        case kMachineServiceMismatch: return "machine_service_mismatch";
        case kMachineControlMismatch: return "machine_control_mismatch";
        case kMachineDataMismatch: return "machine_data_mismatch";
        case kTargetMachineMissing: return "target_machine_missing";
        case kNavigationMismatch: return "navigation_mismatch";
        case kNativeActionRejected: return "native_action_rejected";
        case kDialogMismatch: return "dialog_mismatch";
        case kCoinTargetUnreachable: return "coin_target_unreachable";
        case kMultipullUnavailable: return "multipull_unavailable";
        case kMultipullRejected: return "multipull_rejected";
        case kServerRejected: return "server_rejected";
        case kTransportRejected: return "transport_rejected";
        case kResultControlMismatch: return "result_control_mismatch";
        case kNativeFault: return "native_fault";
        default: return "unknown";
        }
    }

private:
    static constexpr size_t kMachineRoot = 0x60;
    static constexpr size_t kFixedBegin = 0x64;
    static constexpr size_t kFixedEnd = 0x68;
    static constexpr size_t kFixedCapacity = 0x6C;
    static constexpr size_t kCurrentPage = 0x78;
    static constexpr size_t kPageCount = 0x7C;
    static constexpr size_t kSelectedIndex = 0x80;
    static constexpr size_t kSelectedSlot = 0x84;
    static constexpr size_t kPointTiles = 0x94;
    static constexpr size_t kEventTiles = 0xB4;
    static constexpr size_t kFixedRadio = 0xD4;
    static constexpr size_t kCustomRadio = 0xD8;
    static constexpr size_t kActivityRadio = 0xDC;
    static constexpr size_t kMachineType = 0x1A0;
    static constexpr size_t kActivityBegin = 0x1A4;
    static constexpr size_t kActivityEnd = 0x1A8;
    static constexpr size_t kActivityCapacity = 0x1AC;
    static constexpr size_t kCustomBegin = 0x1C4;
    static constexpr size_t kCustomEnd = 0x1C8;
    static constexpr size_t kCustomCapacity = 0x1CC;
    static constexpr size_t kFixedPageCount = 0x1D4;
    static constexpr size_t kCustomPageCount = 0x1D8;
    static constexpr size_t kActivityPageCount = 0x1DC;

    static constexpr size_t kFixedStride = 0x3FB;
    static constexpr size_t kActivityStride = 0xB3;
    static constexpr size_t kCustomStride = 0xE7;
    static constexpr size_t kRowMachineId = 5;
    static constexpr size_t kActivityEventTileOffset = 10;

    static constexpr size_t kBuyingMachineId = 0x50;
    static constexpr size_t kBuyingCoinRowPtr = 0x5C;
    static constexpr size_t kBuyingCurrencyMode = 0x60;
    static constexpr size_t kBuyingCoinRadio = 0x64;
    static constexpr size_t kBuyingPointRadio = 0x6C;
    static constexpr size_t kBuyingAddBtn = 0x74;
    static constexpr size_t kBuyingSubBtn = 0x78;

    static constexpr size_t kActivityDialogMachineId = 0x50;
    static constexpr size_t kActivityDialogType = 0x60;
    static constexpr size_t kActivityDialogRecord = 0x90;
    static constexpr uint32_t kActivityDialogTypeValue = 3;
    static constexpr size_t kCustomDialogMachineId = 0x54;
    static constexpr size_t kCustomDialogNameLen = 0x98;
    static constexpr size_t kCustomMgrMachineId = 0x3DC;
    static constexpr size_t kCustomMgrSlotRequired = 0x3EC;
    static constexpr size_t kCustomMgrSelectedUnits = 0x3FC;

    static constexpr size_t kResultMachineState = 0x48;
    static constexpr uint16_t kResultStateOpened = 2;
    static constexpr uint16_t kResultStateClosed = 4;

    static constexpr size_t kControlName = 0x118;
    static constexpr size_t kControlVisible = 0x162;
    static constexpr size_t kControlEnabled = 0x167;

    static constexpr uint32_t kIconControlKind = 1;
    static constexpr uint32_t kButtonControlKind = 4;
    static constexpr uint32_t kRadioControlKind = 12;
    static constexpr uint32_t kButtonEvent = 0x101;
    static constexpr uint32_t kRadioEvent = 0x301;
    static constexpr uint32_t kResultClickEvent = 0x0801;
    static constexpr uint32_t kCapsuleRoomRadioOffset = 0x4C;

    static constexpr uint16_t kFixedAckOpcode = 0x0907;
    static constexpr uint16_t kFixedFailOpcode = 0x09F9;
    static constexpr uint16_t kCoinAckOpcode = 0x099B;
    static constexpr uint16_t kCoinFailOpcode = 0x04B6;
    static constexpr uint16_t kCustomAckOpcode = 0x08BE;
    static constexpr uint16_t kCustomFailOpcode = 0x07CC;
    static constexpr uint16_t kActivityAckOpcode = 0x09C6;
    static constexpr uint16_t kActivityFailOpcode = 0x04E1;

    using ServiceFindByNameFn = void*(__thiscall*)(void*, const void*);
    using NativeWStringCtorFn = void*(__thiscall*)(void*, const wchar_t*);
    using NativeWStringDtorFn = void(__thiscall*)(void*);
    using NativeUiFindControlFn = void*(__thiscall*)(void*, const void*, uint32_t);
    using FindChildFn = void*(__thiscall*)(void*, const void*);
    using UiCallbackFn = uint32_t(__stdcall*)(void*, uint32_t, const void*, void*);
    using DialogCloneFn = void*(__thiscall*)(void*);
    using ReplyDispatchFn = int(__thiscall*)(void*, int, int, int, int, void*);
    using MultipullSnapshot = sdgo::capsule_multipull::SdgoCapsuleMultipullSnapshotV1;
    using MultipullGetSnapshotFn = int(__cdecl*)(MultipullSnapshot*);
    using GiftExtStateFn = int(__cdecl*)();

    struct MachineScan {
        uint32_t index = 0;
        uint32_t page = 0;
        uint32_t slot = 0;
        bool event_tile = false;
    };

    bool IsMultipull() const
    {
        return config_.mode == kMultipullFixed ||
               config_.mode == kMultipullCoin ||
               config_.mode == kMultipullActivity;
    }

    bool IsActivityMode() const
    {
        return config_.mode == kActivity || config_.mode == kMultipullActivity;
    }

    bool IsCoinMode() const
    {
        return config_.mode == kCoin || config_.mode == kMultipullCoin;
    }

    bool IsCustomMode() const
    {
        return config_.mode == kCustom;
    }

    uint32_t ExpectedMachineType() const
    {
        if (IsActivityMode())
            return 2;
        if (IsCustomMode())
            return 3;
        return 1;
    }

    Result Step(const SdgoGameTestContextV1* context)
    {
        if (!bound_ || !native_ || !navigation_)
            return kUnbound;

        if (!capsuleRoomInvoked_) {
            const auto hangar = navigation_->EnsureHangar();
            if (hangar >= HangarNavigation::kDownmenuServiceMismatch)
                return kNavigationMismatch;
            if (hangar != HangarNavigation::kReady)
                return kWaitingForHangar;
            const auto clicked = navigation_->ClickBottomRadio(
                L"CapsuleRoomRadio",
                kCapsuleRoomRadioOffset);
            if (clicked >= HangarNavigation::kDownmenuServiceMismatch)
                return kNavigationMismatch;
            if (clicked != HangarNavigation::kReady)
                return kWaitingForHangar;
            capsuleRoomInvoked_ = true;
            return kOpeningCapsuleRoom;
        }

        __try {
            void* machine = nullptr;
            const int svc = ResolveService(L"roommgr", machineVtable_, &machine);
            if (svc == 0)
                return kWaitingForMachine;
            if (svc < 0)
                return kMachineServiceMismatch;

            auto* bytes = static_cast<uint8_t*>(machine);
            void* root = *reinterpret_cast<void**>(bytes + kMachineRoot);
            if (!root)
                return kWaitingForMachineUi;

            if (IsMultipull() && multipullConfirmClicked_) {
                return PollMultipullResults(context, machine, root);
            }
            if (!IsMultipull() && drawAttempted_) {
                return PollSingleDrawCompletion(context);
            }

            void* dialog = nullptr;
            const Result dlgReady = EnsureDialogOpen(machine, bytes, root, &dialog);
            if (dlgReady != kDialogReady)
                return dlgReady;

            if (IsMultipull())
                return StepMultipull(context, dialog);
            return StepSingleDraw(dialog);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return kNativeFault;
        }
    }

    Result EnsureDialogOpen(void* machine, uint8_t* bytes, void* root, void** outDialog)
    {
        *outDialog = nullptr;

        if (dropInvoked_) {
            if (IsCustomMode()) {
                void* cc = InterlockedCompareExchangePointer(&liveCustomDialog_, nullptr, nullptr);
                if (!cc) {
                    const int svc = ResolveService(L"buying", customBuyVtable_, &cc);
                    if (svc < 0) {
                        sprintf_s(lastControlDiag_, "custom svc mismatch cc=%p vt=%p", cc, cc ? *reinterpret_cast<void**>(cc) : nullptr);
                        return kDialogMismatch;
                    }
                }
                if (!cc)
                    return kWaitingForDialog;
                if (*reinterpret_cast<void**>(cc) != customBuyVtable_) {
                    sprintf_s(lastControlDiag_, "custom vt mismatch cc=%p vt=%p", cc, *reinterpret_cast<void**>(cc));
                    return kDialogMismatch;
                }
                const auto* cBytes = static_cast<const uint8_t*>(cc);
                const uint32_t nameLen = *reinterpret_cast<const uint32_t*>(cBytes + kCustomDialogNameLen);
                if (nameLen == 0)
                    return kWaitingForDialog;
                const uint32_t mid = *reinterpret_cast<const uint32_t*>(cBytes + kCustomDialogMachineId);
                if (mid != config_.machine_id) {
                    sprintf_s(lastControlDiag_, "custom mid mismatch cc=%p mid=%u nameLen=%u", cc, mid, nameLen);
                    return kDialogMismatch;
                }
                *outDialog = cc;
                return kDialogReady;
            }
            if (IsActivityMode()) {
                void* dlg = InterlockedCompareExchangePointer(&liveActivityDialog_, nullptr, nullptr);
                if (!dlg)
                    return kWaitingForDialog;
                if (*reinterpret_cast<void**>(dlg) != activityDialogVtable_)
                    return kDialogMismatch;
                auto* dBytes = static_cast<uint8_t*>(dlg);
                const uint32_t dlgType = *reinterpret_cast<uint32_t*>(dBytes + kActivityDialogType);
                const void* dlgRec = *reinterpret_cast<const void* const*>(dBytes + kActivityDialogRecord);
                if (dlgType == 0 || !dlgRec)
                    return kWaitingForDialog;
                if (dlgType != kActivityDialogTypeValue ||
                    *reinterpret_cast<uint32_t*>(dBytes + kActivityDialogMachineId) != config_.machine_id)
                    return kDialogMismatch;
                *outDialog = dlg;
                return kDialogReady;
            }
            void* buying = nullptr;
            const int svc = ResolveService(L"buying", buyingVtable_, &buying);
            if (svc == 0)
                return kWaitingForDialog;
            if (svc < 0)
                return kDialogMismatch;
            auto* bBytes = static_cast<uint8_t*>(buying);
            if (*reinterpret_cast<uint32_t*>(bBytes + kBuyingMachineId) != config_.machine_id)
                return kDialogMismatch;
            if (IsCoinMode()) {
                const uint32_t curMode = *reinterpret_cast<uint32_t*>(bBytes + kBuyingCurrencyMode);
                if (curMode != 1 && curMode != 3) {
                    if (coinRadioClicked_)
                        return kCoinTargetUnreachable;
                    auto* radio = *reinterpret_cast<uint8_t**>(bBytes + kBuyingCoinRadio);
                    void* buyRoot = FindNamedChild(buying, L"f_buy_dlg");
                    if (buyRoot && static_cast<uint8_t*>(buyRoot)[kControlVisible] && radio &&
                        !radio[kControlVisible]) {
                        auto* pointRadio = *reinterpret_cast<uint8_t**>(bBytes + kBuyingPointRadio);
                        if (pointRadio && pointRadio[kControlVisible])
                            return kCoinTargetUnreachable;
                    }
                    const Result chk = WaitOrValidateControl(
                        "MachineCoinRadio0", buyRoot, radio, L"MachineCoinRadio0",
                        kRadioControlKind, kWaitingForDialog, kMachineControlMismatch);
                    if (chk != kComplete)
                        return chk;
                    coinRadioClicked_ = true;
                    buyAction_(buying, kRadioEvent, radio + kControlName, radio);
                    const uint32_t afterMode = *reinterpret_cast<uint32_t*>(bBytes + kBuyingCurrencyMode);
                    if (afterMode != 1 && afterMode != 3)
                        return kCoinTargetUnreachable;
                    return kSwitchingCoinRadio;
                }
                const auto* coinRow = *reinterpret_cast<const uint8_t* const*>(bBytes + kBuyingCoinRowPtr);
                if (!coinRow)
                    return kCoinTargetUnreachable;
                const uint32_t currentCoinId = *reinterpret_cast<const uint32_t*>(coinRow + kRowMachineId);
                if (currentCoinId != config_.coin_machine_id) {
                    if (coinSteps_ >= 64)
                        return kCoinTargetUnreachable;
                    if (lastCoinDirection_ != 0 && currentCoinId == lastCoinMachine_)
                        return kCoinTargetUnreachable;
                    void* buyRoot = FindNamedChild(buying, L"f_buy_dlg");
                    const bool goAdd = currentCoinId < config_.coin_machine_id;
                    auto* btn = *reinterpret_cast<uint8_t**>(
                        bBytes + (goAdd ? kBuyingAddBtn : kBuyingSubBtn));
                    const wchar_t* btnName = goAdd ? L"AddBtn" : L"subtractBtn";
                    const Result chk = WaitOrValidateControl(
                        goAdd ? "AddBtn" : "subtractBtn", buyRoot, btn, btnName,
                        kButtonControlKind, kWaitingForDialog, kMachineControlMismatch);
                    if (chk != kComplete)
                        return chk;
                    lastCoinMachine_ = currentCoinId;
                    lastCoinDirection_ = goAdd ? 1 : -1;
                    ++coinSteps_;
                    buyAction_(buying, kButtonEvent, btn + kControlName, btn);
                    return kSteppingCoinMachine;
                }
            }
            *outDialog = buying;
            return kDialogReady;
        }

        const uint32_t targetKind = ExpectedMachineType();
        if (*reinterpret_cast<uint32_t*>(bytes + kMachineType) != targetKind) {
            const size_t radioOff =
                targetKind == 2 ? kActivityRadio : (targetKind == 3 ? kCustomRadio : kFixedRadio);
            const wchar_t* radioName =
                targetKind == 2 ? L"MachineRadio2" : (targetKind == 3 ? L"MachineRadio1" : L"MachineRadio0");
            void* radio = *reinterpret_cast<void**>(bytes + radioOff);
            if (!ValidateControl(root, radio, radioName, kRadioControlKind, true))
                return kMachineControlMismatch;
            machineCallback_(machine, kRadioEvent, static_cast<uint8_t*>(radio) + kControlName, radio);
            if (*reinterpret_cast<uint32_t*>(bytes + kMachineType) != targetKind)
                return kNativeActionRejected;
            return kSelectingKind;
        }

        MachineScan scan{};
        const int scanRes = ScanTargetMachine(bytes, targetKind, &scan);
        if (scanRes == 0)
            return kWaitingForMachineUi;
        if (scanRes == -1)
            return kMachineDataMismatch;
        if (scanRes == -2)
            return kTargetMachineMissing;

        const uint32_t curPage = *reinterpret_cast<uint32_t*>(bytes + kCurrentPage);
        if (curPage != scan.page) {
            const bool goRight = curPage < scan.page;
            const wchar_t* btnName = goRight ? L"CapsuleRightBtn" : L"CapsuleLeftBtn";
            void* btn = FindControl(root, btnName, kButtonControlKind);
            if (!ValidateControl(root, btn, btnName, kButtonControlKind, true))
                return kMachineControlMismatch;
            machineCallback_(machine, kButtonEvent, static_cast<uint8_t*>(btn) + kControlName, btn);
            const uint32_t afterPage = *reinterpret_cast<uint32_t*>(bytes + kCurrentPage);
            if (afterPage != (goRight ? curPage + 1 : curPage - 1))
                return kNativeActionRejected;
            return kPagingMachines;
        }

        const uint32_t selectedIdx = *reinterpret_cast<uint32_t*>(bytes + kSelectedIndex);
        const uint32_t selectedSlot = *reinterpret_cast<uint32_t*>(bytes + kSelectedSlot);
        if (selectedIdx != scan.index || selectedSlot != scan.slot) {
            void* tile = nullptr;
            if (targetKind == 2) {
                const size_t tilesOff = scan.event_tile ? kEventTiles : kPointTiles;
                tile = *reinterpret_cast<void**>(bytes + tilesOff + scan.slot * sizeof(void*));
                wchar_t tileName[32]{};
                swprintf_s(
                    tileName,
                    scan.event_tile ? L"EventMachineRadio%u" : L"PointMachineRadio%u",
                    scan.slot);
                if (!ValidateControl(root, tile, tileName, kRadioControlKind, true))
                    return kMachineControlMismatch;
            } else {
                void* point = *reinterpret_cast<void**>(bytes + kPointTiles + scan.slot * sizeof(void*));
                void* evt = *reinterpret_cast<void**>(bytes + kEventTiles + scan.slot * sizeof(void*));
                wchar_t pointName[32]{};
                wchar_t eventName[32]{};
                swprintf_s(pointName, L"PointMachineRadio%u", scan.slot);
                swprintf_s(eventName, L"EventMachineRadio%u", scan.slot);
                const bool pointReady = ValidateControl(root, point, pointName, kRadioControlKind, true);
                const bool eventReady = ValidateControl(root, evt, eventName, kRadioControlKind, true);
                if (pointReady == eventReady)
                    return kMachineControlMismatch;
                tile = pointReady ? point : evt;
            }
            machineCallback_(machine, kRadioEvent, static_cast<uint8_t*>(tile) + kControlName, tile);
            if (*reinterpret_cast<uint32_t*>(bytes + kSelectedIndex) != scan.index ||
                *reinterpret_cast<uint32_t*>(bytes + kSelectedSlot) != scan.slot)
                return kNativeActionRejected;
            return kSelectingMachine;
        }

        if (IsCustomMode() && !customSelectInvoked_) {
            void* selectBtn = FindControl(root, L"MachineSelectBtn", kButtonControlKind);
            const Result selChk = WaitOrValidateControl(
                "MachineSelectBtn", root, selectBtn, L"MachineSelectBtn",
                kButtonControlKind, kWaitingForMachineUi, kMachineControlMismatch);
            if (selChk != kComplete)
                return selChk;
            customSelectInvoked_ = true;
            machineCallback_(machine, kButtonEvent, static_cast<uint8_t*>(selectBtn) + kControlName, selectBtn);
            return kSelectingMachine;
        }

        if (IsCustomMode()) {
            void* customMgr = nullptr;
            const int cmSvc = ResolveService(L"custommgr", customMgrVtable_, &customMgr);
            if (cmSvc == 0)
                return kWaitingForMachineUi;
            if (cmSvc < 0)
                return kMachineServiceMismatch;
            const auto* cmBytes = static_cast<const uint8_t*>(customMgr);
            if (*reinterpret_cast<const uint32_t*>(cmBytes + kCustomMgrMachineId) != config_.machine_id)
                return kWaitingForMachineUi;
            bool anyRequired = false;
            for (size_t slot = 0; slot < 6; ++slot) {
                if (cmBytes[kCustomMgrSlotRequired + slot * 2] != 0) {
                    anyRequired = true;
                    if (*reinterpret_cast<const uint32_t*>(cmBytes + kCustomMgrSelectedUnits + slot * 4) == 0)
                        return kWaitingForMachineUi;
                }
            }
            if (!anyRequired)
                return kWaitingForMachineUi;
        }

        void* drop = FindControl(root, L"CapsuleDropBtn", kButtonControlKind);
        const Result dropChk = WaitOrValidateControl(
            "CapsuleDropBtn", root, drop, L"CapsuleDropBtn",
            kButtonControlKind, kWaitingForMachineUi, kMachineControlMismatch);
        if (dropChk != kComplete)
            return dropChk;
        dropInvoked_ = true;
        machineCallback_(machine, kButtonEvent, static_cast<uint8_t*>(drop) + kControlName, drop);
        return kOpeningDialog;
    }

    int ScanTargetMachine(const uint8_t* bytes, uint32_t kind, MachineScan* out) const
    {
        const size_t beginOff = kind == 2 ? kActivityBegin : (kind == 3 ? kCustomBegin : kFixedBegin);
        const size_t endOff = kind == 2 ? kActivityEnd : (kind == 3 ? kCustomEnd : kFixedEnd);
        const size_t capOff = kind == 2 ? kActivityCapacity : (kind == 3 ? kCustomCapacity : kFixedCapacity);
        const size_t stride = kind == 2 ? kActivityStride : (kind == 3 ? kCustomStride : kFixedStride);
        const size_t pageCountOff = kind == 2 ? kActivityPageCount : (kind == 3 ? kCustomPageCount : kFixedPageCount);

        const auto begin = reinterpret_cast<uintptr_t>(*reinterpret_cast<void* const*>(bytes + beginOff));
        const auto end = reinterpret_cast<uintptr_t>(*reinterpret_cast<void* const*>(bytes + endOff));
        const auto cap = reinterpret_cast<uintptr_t>(*reinterpret_cast<void* const*>(bytes + capOff));
        if (!begin || !end || !cap)
            return 0;
        if (end < begin || cap < end)
            return -1;
        const uintptr_t total = end - begin;
        if (!total)
            return 0;
        if (total % stride != 0)
            return -1;
        const uint32_t count = static_cast<uint32_t>(total / stride);
        if (!count || count > 4096)
            return -1;

        uint32_t matches = 0;
        for (uint32_t idx = 0; idx < count; ++idx) {
            const auto* row = reinterpret_cast<const uint8_t*>(begin + static_cast<uintptr_t>(idx) * stride);
            const uint32_t mid = ReadU32(row + kRowMachineId);
            if (mid != config_.machine_id)
                continue;
            ++matches;
            out->index = idx;
            out->page = idx / 8;
            out->slot = idx % 8;
            out->event_tile = (kind == 2) ? (row[kActivityEventTileOffset] != 0) : false;
        }
        if (matches != 1)
            return -2;
        const uint32_t pages = *reinterpret_cast<const uint32_t*>(bytes + pageCountOff);
        if (!pages || out->page >= pages)
            return -1;
        return 1;
    }

    Result StepSingleDraw(void* dialog)
    {
        if (IsCustomMode()) {
            void* root = *reinterpret_cast<void**>(static_cast<uint8_t*>(dialog) + 0x50);
            void* btn = FindControl(root, L"ExchangeBtn", kButtonControlKind);
            const Result chk = WaitOrValidateControl(
                "ExchangeBtn", root, btn, L"ExchangeBtn",
                kButtonControlKind, kWaitingForDialog, kMachineControlMismatch);
            if (chk != kComplete)
                return chk;
            requestSeqBefore_ = native_->TransportState().send_sequence;
            drawAttempted_ = true;
            customBuyCallback_(dialog, kButtonEvent, static_cast<uint8_t*>(btn) + kControlName, btn);
        } else {
            void* root = FindNamedChild(dialog, L"f_buy_dlg");
            void* btn = FindControl(root, L"BuyBtn", kButtonControlKind);
            const Result chk = WaitOrValidateControl(
                "BuyBtn", root, btn, L"BuyBtn",
                kButtonControlKind, kWaitingForDialog, kMachineControlMismatch);
            if (chk != kComplete)
                return chk;
            requestSeqBefore_ = native_->TransportState().send_sequence;
            drawAttempted_ = true;
            if (IsActivityMode())
                activityBuyAction_(dialog, kButtonEvent, static_cast<uint8_t*>(btn) + kControlName, btn);
            else
                buyAction_(dialog, kButtonEvent, static_cast<uint8_t*>(btn) + kControlName, btn);
        }
        if (!IsCustomMode() && native_->TransportState().send_sequence == requestSeqBefore_)
            return kTransportRejected;
        return kSubmittingDraw;
    }

    Result PollSingleDrawCompletion(const SdgoGameTestContextV1* context)
    {
        if (InterlockedCompareExchange(&failSequence_, 0, 0) > 0)
            return kServerRejected;
        if (InterlockedCompareExchange(&ackSequence_, 0, 0) == 0)
            return kWaitingForReply;

        void* service = nullptr;
        const int svc = ResolveService(L"machine", capsuleBuyingVtable_, &service);
        if (svc < 0)
            return kMachineServiceMismatch;
        if (svc == 0) {
            if (resultCloseAttempted_)
                return kComplete;
            return kWaitingForReply;
        }
        auto* sBytes = static_cast<uint8_t*>(service);
        const uint16_t state = *reinterpret_cast<const uint16_t*>(sBytes + kResultMachineState);
        if (resultCloseAttempted_) {
            if (state == kResultStateClosed)
                return kComplete;
            return kClosingResult;
        }
        if (state != kResultStateOpened)
            return kWaitingForReply;

        void* root = FindNamedChild(service, L"machine");
        if (!root)
            return kWaitingForReply;
        void* click = FindControl(root, L"CapsuleClick", kIconControlKind);
        if (!ValidateControl(root, click, L"CapsuleClick", kIconControlKind, false))
            return kResultControlMismatch;
        auto* clickBytes = static_cast<uint8_t*>(click);
        if (!clickBytes[kControlVisible] || !clickBytes[kControlEnabled])
            return kWaitingForReply;

        resultCloseAttempted_ = true;
        resultCallback_(service, kResultClickEvent, clickBytes + kControlName, click);
        if (context) {
            char msg[160]{};
            sprintf_s(msg, "capsule single draw clicked CapsuleClick after ack=0x%04X",
                      static_cast<unsigned>(InterlockedCompareExchange(&ackOpcode_, 0, 0)));
            context->Observe(msg);
        }
        if (*reinterpret_cast<const uint16_t*>(sBytes + kResultMachineState) == kResultStateClosed)
            return kComplete;
        return kClosingResult;
    }

    bool QueryMultipullSnapshot(MultipullSnapshot* out)
    {
        if (!multipullFn_) {
            const HMODULE mod = GetModuleHandleW(L"capsule_multipull_client.dll");
            if (!mod)
                return false;
            multipullFn_ = reinterpret_cast<MultipullGetSnapshotFn>(
                GetProcAddress(mod, "SdgoCapsuleMultipullClientGetSnapshotV1"));
            if (!multipullFn_)
                return false;
        }
        std::memset(out, 0, sizeof(*out));
        out->size = sizeof(*out);
        out->version = sdgo::capsule_multipull::kMultipullObserverVersion;
        return multipullFn_(out) != 0 &&
               out->version == sdgo::capsule_multipull::kMultipullObserverVersion;
    }

    int QueryGiftExtensionState()
    {
        if (!giftExtStateFn_) {
            const HMODULE gift = GetModuleHandleW(L"friend_unit_gift_client.dll");
            if (gift) {
                giftExtStateFn_ = reinterpret_cast<GiftExtStateFn>(
                    GetProcAddress(gift, "SdgoFriendUnitGiftClientExtensionStateV1"));
            }
        }
        return giftExtStateFn_ ? giftExtStateFn_() : 1;
    }

    uint32_t ExpectedMultipullKind() const
    {
        if (config_.mode == kMultipullCoin)
            return static_cast<uint32_t>(sdgo::capsule_multipull::MachineKind::coin);
        if (config_.mode == kMultipullActivity)
            return static_cast<uint32_t>(sdgo::capsule_multipull::MachineKind::activity);
        return static_cast<uint32_t>(sdgo::capsule_multipull::MachineKind::ordinary);
    }

    uint32_t ExpectedMultipullMachine() const
    {
        return config_.mode == kMultipullCoin ? config_.coin_machine_id : config_.machine_id;
    }

    Result CaptureStep(const wchar_t* name, Result waiting)
    {
        if (!config_.capture) return kComplete;
        const int result = config_.capture(name);
        if (result < 0) return kResultControlMismatch;
        return result ? kComplete : waiting;
    }

    struct ButtonFrame { const wchar_t* name; void* control; bool down = false; };

    template<std::size_t N>
    Result InspectButtons(unsigned& step, void* root, const ButtonFrame (&frames)[N], Result waiting)
    {
        if (!config_.pointer || !config_.capture || step >= N) return kComplete;
        const auto& f = frames[step];
        if (!Usable(f.control) || !config_.pointer(root,f.control,f.down)) return kResultControlMismatch;
        const auto frame = CaptureStep(f.name,waiting);
        if (frame != kComplete) return frame;
        ++step;
        if (step == N && !config_.pointer(nullptr,nullptr,false)) return kResultControlMismatch;
        return waiting;
    }

    static bool Drawn(void* control)
    {
        const auto* data = static_cast<const uint8_t*>(control);
        return data && data[kControlVisible] && data[0x163];
    }

    static bool Usable(void* control)
    {
        return Drawn(control) && static_cast<uint8_t*>(control)[kControlEnabled];
    }

    Result StepMultipull(const SdgoGameTestContextV1* context, void* dialog)
    {
        MultipullSnapshot snap{};
        if (!QueryMultipullSnapshot(&snap))
            return kMultipullUnavailable;
        if (!snap.capability_ready)
            return kWaitingForDialog;
        if (!snap.server_enabled)
            return kMultipullUnavailable;
        if (!snap.dialog_attached)
            return kWaitingForDialog;
        if (snap.dialog_kind != ExpectedMultipullKind() ||
            snap.dialog_machine_id != ExpectedMultipullMachine())
            return kDialogMismatch;

        void* root = FindNamedChild(dialog, L"f_buy_dlg");
        void* tenBtn = FindControl(root, L"ModCapsuleTenBtn", kButtonControlKind);
        void* back = FindControl(root, L"ModTenBackBtn", kButtonControlKind);
        void* buy = FindControl(root, L"BuyBtn", kButtonControlKind);
        void* cancel = FindControl(root, L"CanceleBuyBtn", kButtonControlKind);
        if (!cancel) cancel = FindControl(root, L"CanceleBtn", kButtonControlKind);
        if (config_.blocked) {
            if (!Drawn(tenBtn) || !Drawn(buy) || !Usable(cancel)) return kWaitingForDialog;
            const Result frame = CaptureStep(L"blocked", kWaitingForDialog);
            if (frame != kComplete) return frame;
            if (Usable(tenBtn) || Usable(buy) || snap.busy || snap.armed || snap.draw_sequence) return kMachineControlMismatch;
            auto cancelAction = IsActivityMode() ? activityBuyAction_ : buyAction_;
            cancelAction(dialog, kButtonEvent, static_cast<uint8_t*>(cancel) + kControlName, cancel);
            return kComplete;
        }
        const Result chk = WaitOrValidateControl(
            "ModCapsuleTenBtn", root, tenBtn, L"ModCapsuleTenBtn",
            kButtonControlKind, kWaitingForDialog, kMachineControlMismatch);
        if (chk != kComplete)
            return chk;

        UiCallbackFn cb = IsActivityMode() ? activityBuyAction_ : buyAction_;
        if (!multipullArmClicked_) {
            if (!Usable(buy) || !Usable(cancel) || Drawn(back)) return kMachineControlMismatch;
            if (checkedBack_ || !purchasePainted_) {
                const Result frame = CaptureStep(checkedBack_ ? L"returned" : L"purchase", kDialogReady);
                if (frame != kComplete) return frame;
            }
            purchasePainted_ = true;
            if (!checkedBack_ && config_.pointer) {
                const ButtonFrame buttons[] = {{L"hover-buy",buy},{L"hover-cancel",cancel},
                                               {L"hover-multi",tenBtn},{L"pressed-multi",tenBtn,true}};
                const auto result = InspectButtons(purchaseFrame_,root,buttons,kDialogReady);
                if (result != kComplete) return result;
            }
            multipullBaselineSeq_ = snap.draw_sequence;
            multipullArmClicked_ = true;
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(tenBtn) + kControlName, tenBtn);
            return kMultipullArming;
        }
        if (!snap.armed && !multipullConfirmClicked_)
            return kMultipullArming;
        if (Drawn(buy) || Drawn(cancel) || !Usable(back) || !Usable(tenBtn)) return kMachineControlMismatch;
        if (!checkedBack_) {
            // A stale release on the former single-purchase control cannot
            // start a second transaction, even when delivered directly.
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(buy) + kControlName, buy);
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(cancel) + kControlName, cancel);
            if (!QueryMultipullSnapshot(&snap) || !snap.armed || !snap.dialog_attached ||
                snap.busy || snap.draw_sequence != multipullBaselineSeq_) return kMachineControlMismatch;
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(back) + kControlName, back);
            if (!QueryMultipullSnapshot(&snap) || snap.armed || !snap.dialog_attached ||
                !Usable(buy) || !Usable(cancel)) return kMachineControlMismatch;
            checkedBack_ = true;
            multipullArmClicked_ = false;
            return kMultipullArming;
        }
        if (!confirmPainted_) {
            const Result frame = CaptureStep(L"confirm", kMultipullArming);
            if (frame != kComplete) return frame;
        }
        confirmPainted_ = true;
        const ButtonFrame actions[] = {{L"hover-confirm",tenBtn},{L"hover-back",back}};
        const auto inspected = InspectButtons(confirmFrame_,root,actions,kMultipullArming);
        if (inspected != kComplete) return inspected;
        if (config_.preview) {
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(back) + kControlName, back);
            if (!Usable(cancel)) return kMachineControlMismatch;
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(cancel) + kControlName, cancel);
            return kComplete;
        }
        const int extState = QueryGiftExtensionState();
        if (extState != 1)
            return kMultipullArming;
        cb(dialog, kButtonEvent, static_cast<uint8_t*>(tenBtn) + kControlName, tenBtn);
        MultipullSnapshot after{};
        if (!QueryMultipullSnapshot(&after))
            return kMultipullUnavailable;
        if (!after.busy && after.draw_sequence <= multipullBaselineSeq_) {
            if (context) {
                char msg[256]{};
                sprintf_s(msg,
                          "multipull confirm did not start draw: armed=%u busy=%u seq=%u ext=%d",
                          static_cast<unsigned>(after.armed),
                          static_cast<unsigned>(after.busy),
                          after.draw_sequence,
                          QueryGiftExtensionState());
                context->Observe(msg);
            }
            return kMultipullRejected;
        }
        if (after.busy) {
            if (Usable(back) || Usable(tenBtn) || Usable(buy) || Usable(cancel)) return kMachineControlMismatch;
            cb(dialog, kButtonEvent, static_cast<uint8_t*>(tenBtn) + kControlName, tenBtn);
        }
        multipullConfirmClicked_ = true;
        return kMultipullSubmitting;
    }

    Result PollMultipullResults(const SdgoGameTestContextV1* context, void* machine, void* machineRoot)
    {
        MultipullSnapshot snap{};
        if (!QueryMultipullSnapshot(&snap))
            return kMultipullUnavailable;
        if (!multipullCloseClicked_) {
            if (snap.draw_sequence <= multipullBaselineSeq_ || !snap.draw_completed)
                return kMultipullWaitingResults;
            if (snap.last_result_code != 0 || snap.last_count != (repeated_ ? config_.expected_repeat_count : config_.expected_count) ||
                snap.last_draw_machine_id != ExpectedMultipullMachine()) {
                if (context) {
                    char msg[256]{};
                    sprintf_s(msg, "multipull rejected result=%u count=%u machine=%u expected=%u cost=%u",
                              snap.last_result_code, snap.last_count, snap.last_draw_machine_id,
                              ExpectedMultipullMachine(), snap.last_total_cost);
                    context->Observe(msg);
                }
                return kMultipullRejected;
            }
            if (!snap.results_visible)
                return kMultipullWaitingResults;
            if (snap.draw_sequence != multipullBaselineSeq_ + 1 ||
                (config_.expected_price && snap.last_total_cost != snap.last_count * config_.expected_price))
                return kMultipullRejected;
            if (Drawn(FindNamedChild(machine, L"frame")) || Drawn(FindNamedChild(machine, L"itemframe")) ||
                Usable(FindControl(machineRoot, L"CapsuleDropBtn", 4)))
                return kResultControlMismatch;
            for (unsigned i = 0; i < 10; ++i) {
                wchar_t key[32]{};
                swprintf_s(key, L"ModTenResRow%u", i);
                if (Drawn(FindControl(machineRoot, key, 4)) != (i < snap.last_count)) return kResultControlMismatch;
                swprintf_s(key, L"ModTenFrame%u", i);
                if (Drawn(FindControl(machineRoot, key, 1)) != (i < snap.last_count)) return kResultControlMismatch;
                swprintf_s(key, L"ModTenUnit%u", i);
                if (Drawn(FindControl(machineRoot, key, 1)) != (i < snap.last_count)) return kResultControlMismatch;
            }
            // Rewards may still be arriving. The button must stay steady meanwhile.
            if (config_.repeat && !repeated_ && !Usable(FindControl(machineRoot, L"ModTenResAgainBtn", 4)))
                return kResultControlMismatch;
            if (!resultPainted_ || repeated_) {
                const Result frame = CaptureStep(repeated_ ? L"repeat" : L"results", kMultipullWaitingResults);
                if (frame != kComplete) return frame;
                resultPainted_ = true;
            }
            if (config_.repeat && !repeated_ && config_.pointer) {
                auto* again = FindControl(machineRoot, L"ModTenResAgainBtn", 4);
                auto* close = FindControl(machineRoot, L"ModTenResCloseBtn", 4);
                const ButtonFrame buttons[] = {{L"hover-close", close}, {L"hover-again", again}};
                const auto result = InspectButtons(resultFrame_, machineRoot, buttons, kMultipullWaitingResults);
                if (result != kComplete) return result;
            }
            if (context && (repeated_ || !repeatInput_)) {
                char msg[256]{};
                sprintf_s(msg, "multipull succeeded seq=%u machine=%u count=%u cost=%u remGP=%u remCoin=%u bonusGP=%u",
                          snap.draw_sequence, snap.last_draw_machine_id, snap.last_count,
                          snap.last_total_cost, snap.last_remaining_gp, snap.last_remaining_coin,
                          snap.last_bonus_gp);
                context->Observe(msg);
            }
            void* closeBtn = FindControl(machineRoot, L"ModTenResCloseBtn", kButtonControlKind);
            const Result chk = WaitOrValidateControl(
                "ModTenResCloseBtn", machineRoot, closeBtn, L"ModTenResCloseBtn",
                kButtonControlKind, kMultipullWaitingResults, kResultControlMismatch);
            if (chk != kComplete)
                return chk;
            if (config_.repeat && !repeated_) {
                void* again = FindControl(machineRoot, L"ModTenResAgainBtn", kButtonControlKind);
                if (!Usable(again)) return kResultControlMismatch;
                if (config_.pointer) {
                    if (!config_.pointer(machineRoot, again, repeatInput_ == 1)) return kResultControlMismatch;
                    if (++repeatInput_ < 3) return kMultipullWaitingResults;
                } else {
                    machineCallback_(machine, kButtonEvent, static_cast<uint8_t*>(again) + kControlName, again);
                }
                if (context) context->Observe(QueryGiftExtensionState() == 1
                    ? "multipull repeated while the connection was free"
                    : "multipull repeated while the connection was still busy");
                // An impatient second click must never buy another batch.
                machineCallback_(machine, kButtonEvent, static_cast<uint8_t*>(again) + kControlName, again);
                repeated_ = true;
                multipullBaselineSeq_ = snap.draw_sequence;
                return kMultipullWaitingResults;
            }
            multipullCloseClicked_ = true;
            machineCallback_(machine, kButtonEvent, static_cast<uint8_t*>(closeBtn) + kControlName, closeBtn);
            return kMultipullClosingResults;
        }
        if (snap.results_visible)
            return kMultipullClosingResults;
        if (!Usable(FindControl(machineRoot, L"CapsuleDropBtn", 4)) ||
            Drawn(FindControl(machineRoot, L"ModTenResPanel", 1))) return kResultControlMismatch;
        const Result frame = CaptureStep(L"closed", kMultipullClosingResults);
        if (frame != kComplete) return frame;
        if (context)
            context->Observe("multipull results panel closed cleanly");
        return kComplete;
    }

    template <typename T>
    T Symbol(const char* name) const
    {
        return reinterpret_cast<T>(api_->Symbol(mod_, name));
    }

    int ResolveService(const wchar_t* name, void* expectedVtable, void** output) const
    {
        if (output)
            *output = nullptr;
        if (!serviceManagedPointer_ || !serviceFindByName_ || !nativeWStringCtor_ ||
            !nativeWStringDtor_ || !output)
            return 0;
        void* manager = *reinterpret_cast<void**>(serviceManagedPointer_);
        if (!manager)
            return 0;
        alignas(4) uint8_t descriptor[0x20] = {};
        *reinterpret_cast<uint32_t*>(descriptor) = 1;
        bool constructed = false;
        void* service = nullptr;
        __try {
            constructed = nativeWStringCtor_(descriptor + sizeof(uint32_t), name) != nullptr;
            if (constructed)
                service = serviceFindByName_(manager, descriptor);
        } __finally {
            if (constructed)
                nativeWStringDtor_(descriptor + sizeof(uint32_t));
        }
        if (!service)
            return 0;
        *output = service;
        return *reinterpret_cast<void**>(service) == expectedVtable ? 1 : -1;
    }

    void* FindNamedChild(void* object, const wchar_t* name) const
    {
        if (!object || !name || !nativeWStringCtor_ || !nativeWStringDtor_)
            return nullptr;
        void** vt = *static_cast<void***>(object);
        if (!vt)
            return nullptr;
        const auto findChild = reinterpret_cast<FindChildFn>(vt[0x5C / sizeof(void*)]);
        if (!findChild)
            return nullptr;
        alignas(4) uint8_t nativeName[0x1C] = {};
        bool constructed = false;
        void* child = nullptr;
        __try {
            constructed = nativeWStringCtor_(nativeName, name) != nullptr;
            if (constructed)
                child = findChild(object, nativeName);
        } __finally {
            if (constructed)
                nativeWStringDtor_(nativeName);
        }
        return child;
    }

    void* FindControl(void* root, const wchar_t* name, uint32_t kind) const
    {
        if (!root || !name || !nativeUiFindControl_ || !nativeWStringCtor_ || !nativeWStringDtor_)
            return nullptr;
        alignas(4) uint8_t nativeName[0x1C] = {};
        bool constructed = false;
        void* ctrl = nullptr;
        __try {
            constructed = nativeWStringCtor_(nativeName, name) != nullptr;
            if (constructed)
                ctrl = nativeUiFindControl_(root, nativeName, kind);
        } __finally {
            if (constructed)
                nativeWStringDtor_(nativeName);
        }
        return ctrl;
    }

    void RecordControlDiag(const char* tag, void* root, void* ctrl, void* found)
    {
        unsigned vis = 0;
        unsigned en = 0;
        unsigned len = 0;
        unsigned cap = 0;
        if (ctrl) {
            const auto* cBytes = static_cast<const uint8_t*>(ctrl);
            vis = cBytes[kControlVisible];
            en = cBytes[kControlEnabled];
            len = ReadU32(cBytes + kControlName + 0x10);
            cap = ReadU32(cBytes + kControlName + 0x14);
        }
        sprintf_s(
            lastControlDiag_,
            "%s root=%p ctrl=%p found=%p vis=%u en=%u len=%u cap=%u",
            tag ? tag : "?", root, ctrl, found, vis, en, len, cap);
    }

    Result WaitOrValidateControl(
        const char* tag,
        void* root,
        void* control,
        const wchar_t* name,
        uint32_t kind,
        Result waitResult,
        Result mismatchResult)
    {
        if (!root || !control)
            return waitResult;
        void* found = FindControl(root, name, kind);
        if (found != control || !ControlNameMatches(control, name)) {
            RecordControlDiag(tag, root, control, found);
            return mismatchResult;
        }
        const auto* cBytes = static_cast<const uint8_t*>(control);
        if (!cBytes[kControlVisible] || !cBytes[kControlEnabled])
            return waitResult;
        return kComplete;
    }

    bool ControlNameMatches(const void* control, const wchar_t* name) const
    {
        const auto* stored = static_cast<const uint8_t*>(control) + kControlName;
        const uint32_t len = ReadU32(stored + 0x10);
        const uint32_t cap = ReadU32(stored + 0x14);
        const size_t wanted = wcslen(name);
        if (len != wanted || cap < 7)
            return false;
        const wchar_t* chars = cap >= 8
            ? *reinterpret_cast<const wchar_t* const*>(stored)
            : reinterpret_cast<const wchar_t*>(stored);
        return chars && wcsncmp(chars, name, wanted) == 0 && chars[wanted] == L'\0';
    }

    bool ValidateControl(void* root, void* control, const wchar_t* name, uint32_t kind, bool requireReady) const
    {
        if (!root || !control || !name)
            return false;
        if (FindControl(root, name, kind) != control)
            return false;
        const auto* cBytes = static_cast<const uint8_t*>(control);
        if (requireReady && (!cBytes[kControlVisible] || !cBytes[kControlEnabled]))
            return false;
        return ControlNameMatches(control, name);
    }

    static uint32_t ReadU32(const void* address)
    {
        uint32_t value = 0;
        std::memcpy(&value, address, sizeof(value));
        return value;
    }

    static uint16_t ReadU16(const void* address)
    {
        uint16_t value = 0;
        std::memcpy(&value, address, sizeof(value));
        return value;
    }

    static void* __fastcall ObserveActivityDialogClone(void* self, void*)
    {
        auto* a = active_;
        if (!a || !a->activityDialogClone_)
            return nullptr;
        void* live = a->activityDialogClone_(self);
        if (live)
            InterlockedExchangePointer(&a->liveActivityDialog_, live);
        return live;
    }

    static void* __fastcall ObserveCustomDialogClone(void* self, void*)
    {
        auto* a = active_;
        if (!a || !a->customBuyClone_)
            return nullptr;
        void* live = a->customBuyClone_(self);
        if (live)
            InterlockedExchangePointer(&a->liveCustomDialog_, live);
        return live;
    }

    static int __fastcall ObserveReplyDispatch(void* self, void*, int a, int b, int c, int opcode, void* packet)
    {
        auto* act = active_;
        if (!act || !act->replyDispatch_)
            return 0;
        const uint16_t op = static_cast<uint16_t>(opcode & 0xFFFF);
        const int result = act->replyDispatch_(self, a, b, c, opcode, packet);
        if (op == kFixedAckOpcode || op == kCoinAckOpcode ||
            op == kCustomAckOpcode || op == kActivityAckOpcode) {
            InterlockedExchange(&act->ackOpcode_, op);
            InterlockedIncrement(&act->ackSequence_);
        } else if (op == kFixedFailOpcode || op == kCoinFailOpcode ||
                   op == kCustomFailOpcode || op == kActivityFailOpcode) {
            uint32_t status = 0xFFFFu;
            if (packet) {
                __try {
                    const auto* p = static_cast<const uint8_t*>(packet);
                    status = (op == kCoinFailOpcode) ? ReadU32(p + 6) : ReadU16(p + 6);
                } __except (EXCEPTION_EXECUTE_HANDLER) {
                    status = 0xFFFFu;
                }
            }
            if (status != 0) {
                InterlockedExchange(&act->failOpcode_, op);
                InterlockedExchange(&act->failStatus_, static_cast<LONG>(status));
                InterlockedIncrement(&act->failSequence_);
            }
        }
        return result;
    }

    const SdgoApi* api_ = nullptr;
    SdgoMod* mod_ = nullptr;
    NativeActions* native_ = nullptr;
    HangarNavigation* navigation_ = nullptr;
    Config config_{};
    bool bound_ = false;

    void* serviceManagedPointer_ = nullptr;
    ServiceFindByNameFn serviceFindByName_ = nullptr;
    NativeWStringCtorFn nativeWStringCtor_ = nullptr;
    NativeWStringDtorFn nativeWStringDtor_ = nullptr;
    NativeUiFindControlFn nativeUiFindControl_ = nullptr;
    void* machineVtable_ = nullptr;
    UiCallbackFn machineCallback_ = nullptr;
    void* buyingVtable_ = nullptr;
    UiCallbackFn buyAction_ = nullptr;
    void* activityDialogVtable_ = nullptr;
    DialogCloneFn activityDialogClone_ = nullptr;
    UiCallbackFn activityBuyAction_ = nullptr;
    void* customBuyVtable_ = nullptr;
    UiCallbackFn customBuyCallback_ = nullptr;
    DialogCloneFn customBuyClone_ = nullptr;
    void* customMgrVtable_ = nullptr;
    void* capsuleBuyingVtable_ = nullptr;
    UiCallbackFn resultCallback_ = nullptr;
    ReplyDispatchFn replyDispatch_ = nullptr;
    MultipullGetSnapshotFn multipullFn_ = nullptr;
    GiftExtStateFn giftExtStateFn_ = nullptr;

    bool capsuleRoomInvoked_ = false;
    bool customSelectInvoked_ = false;
    bool dropInvoked_ = false;
    bool coinRadioClicked_ = false;
    uint32_t coinSteps_ = 0;
    int lastCoinDirection_ = 0;
    uint32_t lastCoinMachine_ = 0;
    uint32_t requestSeqBefore_ = 0;
    bool drawAttempted_ = false;
    bool resultCloseAttempted_ = false;
    unsigned repeatInput_ = 0;
    unsigned purchaseFrame_ = 0, confirmFrame_ = 0, resultFrame_ = 0;
    bool purchasePainted_ = false, confirmPainted_ = false, resultPainted_ = false;
    bool multipullArmClicked_ = false;
    bool checkedBack_ = false, repeated_ = false;
    bool multipullConfirmClicked_ = false;
    bool multipullCloseClicked_ = false;
    uint32_t multipullBaselineSeq_ = 0;
    Result lastResult_ = kWaitingForHangar;
    bool loggedLast_ = false;
    char lastControlDiag_[192]{};

    void* volatile liveActivityDialog_ = nullptr;
    void* volatile liveCustomDialog_ = nullptr;
    volatile LONG ackSequence_ = 0;
    volatile LONG ackOpcode_ = 0;
    volatile LONG failSequence_ = 0;
    volatile LONG failOpcode_ = 0;
    volatile LONG failStatus_ = 0;

    static inline CapsuleMatrixActions* active_ = nullptr;
};
