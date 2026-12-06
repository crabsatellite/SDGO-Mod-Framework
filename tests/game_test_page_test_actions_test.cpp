// OFFLINE-ONLY page adapter state-machine tests.
//
// The injected functions model only the public observer/action ABI. This test
// never starts GOnline, loads a Mod, sends a packet, writes UI/game data or
// claims gameplay evidence.

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../mods/game_test_client/page_test_actions.h"

namespace
{
int g_failures = 0;
constexpr const char* kRunId =
    "12345678-1234-1234-1234-123456789abc";
uint64_t g_runHash = 0;
SdgoHangarGameTestSnapshotV1 g_snapshot = {};
std::vector<SdgoHangarGameTestUnitV1> g_units;
std::vector<std::string> g_messages;
std::array<uint32_t, 9> g_actionCalls = {};
uint32_t g_gbRemoved = 0;
uint32_t g_itemRemoved = 0;
bool g_exchange = false;
bool g_itemPending = false;
bool g_gbSubmitPending = false;
bool g_sortPending = false;
bool g_snapshotCallFails = false;
bool g_unitPageMismatch = false;
bool g_rejectOpen = false;
bool g_acceptEmptyConfirm = false;
uint32_t g_storageSnapshotCalls = 0;
uint32_t g_storageActionCalls = 0;

void Check(bool condition, const char* message)
{
    if (condition) {
        std::printf("PASS: %s\n", message);
        return;
    }
    std::fprintf(stderr, "FAIL: %s\n", message);
    ++g_failures;
}

void __cdecl Observe(const char* message)
{
    g_messages.emplace_back(
        message ? message : "");
}

void __cdecl AssertUnused(int, const char*)
{
}

SdgoGameTestContextV1 Context(
    const char* role = "client")
{
    SdgoGameTestContextV1 context = {};
    context.size = sizeof(context);
    context.version = SDGO_GAME_TEST_VERSION;
    context.run_id = kRunId;
    context.role = role;
    context.case_id = "module.hangar.fixture";
    context.Assert = &AssertUnused;
    context.Observe = &Observe;
    return context;
}

SdgoHangarGameTestUnitV1 Unit(
    uint64_t uid,
    uint32_t unit,
    uint16_t slot,
    uint32_t protection = 0)
{
    SdgoHangarGameTestUnitV1 value = {};
    value.uid = uid;
    value.unit_id = unit;
    value.slot = slot;
    value.level = 1;
    value.flags =
        SDGO_HANGAR_GAME_TEST_UNIT_FULL_READY;
    value.protection_flags = protection;
    return value;
}

void ResetFixture(
    uint32_t gbRemoved = 0,
    uint32_t itemRemoved = 0)
{
    g_runHash =
        sdgo::game_test_page_observer::
            ClientRunHash(
                kRunId,
                std::strlen(kRunId),
                "client",
                6);
    g_units = {
        Unit(101, 10, 1),
        Unit(102, 20, 3),
        Unit(
            103,
            30,
            5,
            SDGO_HANGAR_GAME_TEST_PROTECTED_ACTIVE),
    };
    g_snapshot = {};
    g_snapshot.size = sizeof(g_snapshot);
    g_snapshot.version =
        SDGO_GAME_TEST_PAGE_OBSERVER_VERSION;
    g_snapshot.run_hash = g_runHash;
    g_snapshot.session = 0x1122334455667788ULL;
    g_snapshot.process_id =
        GetCurrentProcessId();
    g_snapshot.ui_thread_id =
        GetCurrentThreadId();
    g_snapshot.loaded = 1;
    g_snapshot.visible = 1;
    g_snapshot.generation = 7;
    g_snapshot.capacity = 120;
    g_snapshot.active_slot = 5;
    g_snapshot.keep_copies = 2;
    g_snapshot.include_high_level = 0;
    g_snapshot.unit_count =
        static_cast<uint32_t>(g_units.size());
    g_snapshot.runner_state =
        SDGO_HANGAR_GAME_TEST_RUNNER_IDLE;
    g_messages.clear();
    g_actionCalls.fill(0);
    g_gbRemoved = gbRemoved;
    g_itemRemoved = itemRemoved;
    g_exchange = false;
    g_itemPending = false;
    g_gbSubmitPending = false;
    g_sortPending = false;
    g_snapshotCallFails = false;
    g_unitPageMismatch = false;
    g_rejectOpen = false;
    g_acceptEmptyConfirm = false;
    g_storageSnapshotCalls = 0;
    g_storageActionCalls = 0;
}

int __cdecl FakeHangarSnapshot(
    SdgoHangarGameTestSnapshotV1* output)
{
    if (g_snapshotCallFails ||
        !output ||
        output->size < sizeof(*output) ||
        output->version !=
            SDGO_GAME_TEST_PAGE_OBSERVER_VERSION)
        return 0;
    *output = g_snapshot;
    return 1;
}

int __cdecl FakeHangarUnits(
    uint64_t runHash,
    uint32_t offset,
    SdgoHangarGameTestUnitV1* output,
    uint32_t elementSize,
    uint32_t capacity)
{
    if (runHash != g_runHash ||
        !output ||
        elementSize != sizeof(*output) ||
        !capacity ||
        offset >= g_units.size())
        return 0;
    const uint32_t count =
        static_cast<uint32_t>(
            std::min<size_t>(
                capacity,
                g_units.size() - offset));
    for (uint32_t i = 0; i < count; ++i)
        output[i] = g_units[offset + i];
    return g_unitPageMismatch
        ? static_cast<int>(count - 1)
        : static_cast<int>(count);
}

int __cdecl FakeHangarAction(
    uint64_t runHash,
    uint32_t action)
{
    if (runHash != g_runHash ||
        action >= g_actionCalls.size())
        return 0;
    ++g_actionCalls[action];
    switch (action) {
    case SDGO_HANGAR_GAME_TEST_ACTION_SORT:
        if (g_exchange || g_snapshot.busy)
            return 0;
        g_snapshot.busy = 1;
        g_snapshot.live_state =
            SDGO_HANGAR_GAME_TEST_LIVE_AWAIT_ACK;
        g_sortPending = true;
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_OPEN:
        if (g_exchange || g_rejectOpen)
            return 0;
        g_exchange = true;
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_GB:
        if (!g_exchange)
            return 0;
        g_snapshot.preview_removed =
            g_gbRemoved;
        g_snapshot.busy = 0;
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_ITEM:
        if (!g_exchange)
            return 0;
        g_itemPending = true;
        g_snapshot.busy = 1;
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_CONFIRM:
        if (!g_exchange ||
            (!g_snapshot.preview_removed &&
             !g_acceptEmptyConfirm))
            return 0;
        if (!g_snapshot.armed) {
            g_snapshot.armed = 1;
        } else {
            g_snapshot.armed = 0;
            g_snapshot.busy = 1;
            g_snapshot.live_state =
                SDGO_HANGAR_GAME_TEST_LIVE_AWAIT_ACK;
            g_gbSubmitPending = true;
        }
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_CANCEL:
        if (!g_exchange)
            return 0;
        g_exchange = false;
        g_snapshot.busy = 0;
        g_snapshot.armed = 0;
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_TOGGLE_KEEP:
        if (!g_exchange || g_snapshot.busy)
            return 0;
        g_snapshot.keep_copies =
            (g_snapshot.keep_copies == 2) ? 1 : (g_snapshot.keep_copies == 1) ? 3 : 2;
        g_snapshot.armed = 0;
        break;
    case SDGO_HANGAR_GAME_TEST_ACTION_TOGGLE_HIGH_LEVEL:
        if (!g_exchange || g_snapshot.busy)
            return 0;
        g_snapshot.include_high_level = g_snapshot.include_high_level ? 0 : 1;
        g_snapshot.armed = 0;
        break;
    default:
        return 0;
    }
    ++g_snapshot.action_sequence;
    g_snapshot.last_action = action;
    return 1;
}

void CompleteGbSubmission()
{
    Check(
        g_gbSubmitPending,
        "GB completion follows the explicitly armed second confirmation");
    g_gbSubmitPending = false;
    g_exchange = false;
    // The Mod's live refresh: the previewed duplicate (101) left the cache.
    g_units.erase(g_units.begin());
    g_snapshot.unit_count =
        static_cast<uint32_t>(g_units.size());
    g_snapshot.busy = 0;
    g_snapshot.needs_relog = 0;
    g_snapshot.live_state =
        SDGO_HANGAR_GAME_TEST_LIVE_IDLE;
    ++g_snapshot.live_generation;
    g_snapshot.live_result =
        SDGO_HANGAR_GAME_TEST_LIVE_RESULT_REFRESHED;
}

void CompleteSort(uint32_t result)
{
    Check(
        g_sortPending,
        "sort completion follows the accepted original sort action");
    g_sortPending = false;
    if (result ==
        SDGO_HANGAR_GAME_TEST_LIVE_RESULT_REFRESHED) {
        // Server order: the active unit 103 first, then 102, then 101.
        g_units = {
            Unit(103, 30, 1, SDGO_HANGAR_GAME_TEST_PROTECTED_ACTIVE),
            Unit(102, 20, 2),
            Unit(101, 10, 3),
        };
        g_snapshot.active_slot = 1;
    } else {
        g_snapshot.needs_relog = 1;
    }
    g_snapshot.busy = 0;
    g_snapshot.live_state =
        SDGO_HANGAR_GAME_TEST_LIVE_IDLE;
    ++g_snapshot.live_generation;
    g_snapshot.live_result = result;
}

int __cdecl FakeStorageSnapshot(
    SdgoStorageGameTestSnapshotV1*)
{
    ++g_storageSnapshotCalls;
    return 0;
}

int __cdecl FakeStorageAction(
    uint64_t,
    uint32_t)
{
    ++g_storageActionCalls;
    return 0;
}

void CompleteItemPreview()
{
    Check(
        g_itemPending,
        "item preview completion follows an accepted item action");
    g_itemPending = false;
    g_snapshot.busy = 0;
    g_snapshot.preview_removed =
        g_itemRemoved;
    ++g_snapshot.reply_sequence;
}

PageTestActions::Exports AllExports()
{
    PageTestActions::Exports exports = {};
    exports.hangar_snapshot =
        &FakeHangarSnapshot;
    exports.hangar_units =
        &FakeHangarUnits;
    exports.hangar_action =
        &FakeHangarAction;
    exports.storage_snapshot =
        &FakeStorageSnapshot;
    exports.storage_action =
        &FakeStorageAction;
    return exports;
}

void RunToItemAccepted(
    PageTestActions& pages,
    const SdgoGameTestContextV1& context,
    bool expectGbConfirmRejection)
{
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kActionAccepted,
        "preview opens through the exported native action");
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kPreviewStepDone,
        "open acceptance receives a separate done receipt");
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kActionAccepted,
        "GB preview action is accepted separately");
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kPreviewStepDone,
        "GB preview completion is observed separately");
    if (expectGbConfirmRejection) {
        Check(
            pages.PollHangarPreview(&context) ==
                PageTestActions::kConfirmRejected,
            "zero-removal GB preview proves native Confirm is disabled");
    }
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kActionAccepted,
        "item preview action is accepted without invoking exchange");
}

void TestMissingAndIdentityFailures()
{
    ResetFixture();
    auto context = Context();

    PageTestActions missing;
    missing.Bind(PageTestActions::Exports{});
    Check(
        missing.PollHangarRead(&context) ==
            PageTestActions::kHangarUnavailable,
        "missing hangar ABI is unavailable rather than pass");
    Check(
        missing.PollStorageBinding(&context) ==
            PageTestActions::kStorageUnavailable,
        "missing storage ABI is unavailable rather than pass");

    PageTestActions pages;
    pages.Bind(AllExports());
    auto server = Context("server");
    Check(
        pages.PollHangarRead(&server) ==
            PageTestActions::kInvalidContext,
        "non-client context cannot bind page actions");

    g_snapshot.loaded = 0;
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kWaitingSnapshot,
        "not-yet-loaded native page remains waiting");
    g_snapshot.loaded = 1;

    g_snapshot.process_id ^= 1;
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kProcessMismatch,
        "snapshot PID must match the actual GameTest process");
    g_snapshot.process_id =
        GetCurrentProcessId();
    g_snapshot.ui_thread_id ^= 1;
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kThreadMismatch,
        "snapshot UI thread must match the polling main thread");
    g_snapshot.ui_thread_id =
        GetCurrentThreadId();
    g_snapshot.run_hash ^= 1;
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kRunMismatch,
        "snapshot run hash must match the current case");
    g_snapshot.run_hash = g_runHash;
    g_unitPageMismatch = true;
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kUnitPageMismatch,
        "unit page count must exactly match snapshot unit count");
}

void TestNegativePreviewAndCancel()
{
    ResetFixture(0, 0);
    auto context = Context();
    PageTestActions pages;
    pages.Bind(AllExports());

    Check(
        pages.PollStorageBinding(&context) ==
            PageTestActions::kStorageReady,
        "storage readiness checks bindings only");
    Check(
        !g_storageSnapshotCalls &&
            !g_storageActionCalls,
        "storage readiness performs no navigation or action");
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "hangar read captures a real ABI snapshot");
    Check(
        pages.BeforeUnits().size() == 3 &&
            pages.BeforeUnits()[0].uid == 101 &&
            pages.BeforeUnits()[0].unit_id == 10 &&
            pages.BeforeUnits()[0].slot == 1,
        "read preserves exact unit UID, ID and slot records");

    RunToItemAccepted(pages, context, true);
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kWaitingAction,
        "item preview waits while the real page reports busy");
    CompleteItemPreview();
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kPreviewStepDone,
        "item preview completes only after busy clears");
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kConfirmRejected,
        "zero-removal item preview proves native Confirm is disabled");
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kPreviewReady,
        "negative preview reaches reviewable ready state");

    const auto preview = pages.State();
    Check(
        preview.scope ==
                PageTestActions::
                    kScopeProtectedOrNoDuplicateNegative &&
            preview.gb_preview_removed == 0 &&
            preview.item_preview_removed == 0 &&
            preview.confirm_rejections == 2,
        "negative scope is limited to protected or no-duplicate state");
    Check(
        g_actionCalls[
            SDGO_HANGAR_GAME_TEST_ACTION_CONFIRM] == 2 &&
            g_snapshot.action_sequence == 3,
        "rejected Confirm probes never increment action sequence");

    const auto& receipts = pages.Receipts();
    const auto openAccepted =
        std::find_if(
            receipts.begin(),
            receipts.end(),
            [](const PageTestActions::SourceReceipt& receipt) {
                return receipt.step ==
                           PageTestActions::kStepOpen &&
                       receipt.accepted &&
                       !receipt.done;
            });
    const auto openDone =
        std::find_if(
            receipts.begin(),
            receipts.end(),
            [](const PageTestActions::SourceReceipt& receipt) {
                return receipt.step ==
                           PageTestActions::kStepOpen &&
                       receipt.accepted &&
                       receipt.done;
            });
    Check(
        openAccepted != receipts.end() &&
            openDone != receipts.end() &&
            openAccepted->sequence <
                openDone->sequence,
        "accepted and done are separate ordered source receipts");

    Check(
        pages.PollHangarCancel(&context) ==
            PageTestActions::kCancelAccepted,
        "cancel enters the real action export");
    Check(
        pages.PollHangarCancel(&context) ==
            PageTestActions::kWaitingAction,
        "cancel completion is observed separately");
    Check(
        pages.PollHangarCancel(&context) ==
            PageTestActions::kCancelled,
        "hidden Cancel probe confirms the preview page closed");
    const auto cancelled = pages.State();
    Check(
        cancelled.layout_unchanged &&
            cancelled.active_slot_unchanged &&
            pages.CurrentUnits()[0].uid == 101 &&
            pages.CurrentUnits()[0].slot == 1,
        "cancel preserves exact units and active slot");
    Check(
        !g_messages.empty(),
        "each source transition is published through context Observe");
}

void TestCandidatePreviewNeverConfirms()
{
    ResetFixture(2, 1);
    auto context = Context();
    PageTestActions pages;
    pages.Bind(AllExports());
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "candidate case captures baseline");
    RunToItemAccepted(pages, context, false);
    CompleteItemPreview();
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kPreviewStepDone,
        "candidate item preview completes without exchange");
    Check(
        pages.PollHangarPreview(&context) ==
            PageTestActions::kPreviewReady,
        "candidate preview stops for review");
    const auto state = pages.State();
    Check(
        state.scope ==
                PageTestActions::
                    kScopePreviewCandidatesPresent &&
            state.gb_preview_removed == 2 &&
            state.item_preview_removed == 1,
        "candidate scope records actual preview counts");
    Check(
        !g_actionCalls[
            SDGO_HANGAR_GAME_TEST_ACTION_CONFIRM] &&
            !g_actionCalls[
                SDGO_HANGAR_GAME_TEST_ACTION_SORT],
        "eligible previews never call Confirm or Sort");
    Check(
        pages.PollHangarCancel(&context) ==
                PageTestActions::kCancelAccepted &&
            pages.PollHangarCancel(&context) ==
                PageTestActions::kWaitingAction &&
            pages.PollHangarCancel(&context) ==
                PageTestActions::kCancelled,
        "candidate preview is cancelled without exchange");
    Check(
        pages.State().layout_unchanged &&
            pages.State().active_slot_unchanged,
        "candidate cancellation preserves unit layout and active slot");
}

void TestExplicitGbCommitRequiresTwoConfirmsAndRelog()
{
    ResetFixture(1, 0);
    auto context = Context();
    PageTestActions pages;
    pages.Bind(AllExports());
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "explicit GB case captures the exact pre-transaction inventory");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kActionAccepted,
        "explicit GB case opens through the native action");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kPreviewStepDone,
        "explicit GB open has a separate completion receipt");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kActionAccepted,
        "explicit GB case requests the server-backed preview");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kPreviewStepDone,
        "explicit GB preview observes an eligible duplicate");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kActionAccepted,
        "first native Confirm arms the reviewed GB preview");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kPreviewStepDone &&
            g_snapshot.armed,
        "arming is observed before a transaction can be submitted");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kActionAccepted &&
            g_gbSubmitPending,
        "second native Confirm starts the real GB submission path");
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kWaitingAction,
        "GB submission remains pending until the Mod finishes its native sends");
    CompleteGbSubmission();
    Check(
        pages.PollHangarCommitGB(&context) ==
            PageTestActions::kGbCommittedLive,
        "GB submission passes after the server's answers and the live hangar refresh");
    const auto state = pages.State();
    Check(
        state.scope ==
                PageTestActions::
                    kScopeGbCommittedLive &&
            state.gb_preview_removed == 1 &&
            state.removed_after_refresh == 1 &&
            state.active_uid_kept &&
            !state.snapshot.needs_relog &&
            state.snapshot.visible &&
            !state.snapshot.busy,
        "explicit GB receipt removes exactly the reviewed duplicate live and keeps the active unit");
    Check(
        g_actionCalls[
            SDGO_HANGAR_GAME_TEST_ACTION_CONFIRM] == 2 &&
            state.snapshot.action_sequence == 4,
        "explicit GB scope performs exactly the two original Confirm actions");
    Check(
        pages.BeforeUnits().size() ==
                pages.CurrentUnits().size() + 1 &&
            pages.BeforeUnits()[2].protection_flags ==
                SDGO_HANGAR_GAME_TEST_PROTECTED_ACTIVE,
        "the refreshed cache lost one unit against the protected-unit baseline");

    ResetFixture(0, 0);
    PageTestActions empty;
    empty.Bind(AllExports());
    Check(
        empty.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "empty explicit GB case captures the baseline");
    Check(
        empty.PollHangarCommitGB(&context) ==
                PageTestActions::kActionAccepted &&
            empty.PollHangarCommitGB(&context) ==
                PageTestActions::kPreviewStepDone &&
            empty.PollHangarCommitGB(&context) ==
                PageTestActions::kActionAccepted &&
            empty.PollHangarCommitGB(&context) ==
                PageTestActions::kGbCandidateMissing,
        "explicit GB scope fails closed when no removable duplicate is previewed");
    Check(
        !g_actionCalls[
            SDGO_HANGAR_GAME_TEST_ACTION_CONFIRM],
        "missing duplicate candidates never reach either Confirm action");
}

void TestSortRefreshesLive()
{
    ResetFixture();
    auto context = Context();
    PageTestActions pages;
    pages.Bind(AllExports());
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "sort case captures the pre-sort inventory");
    Check(
        pages.PollHangarSort(&context) ==
                PageTestActions::kActionAccepted &&
            g_actionCalls[SDGO_HANGAR_GAME_TEST_ACTION_SORT] == 1,
        "sort case issues exactly one original sort action");
    Check(
        pages.PollHangarSort(&context) ==
            PageTestActions::kWaitingAction,
        "sort waits while the Mod waits for the server and reloads pages");
    CompleteSort(SDGO_HANGAR_GAME_TEST_LIVE_RESULT_REFRESHED);
    Check(
        pages.PollHangarSort(&context) ==
            PageTestActions::kSortRefreshed,
        "sort passes once the live refresh delivered the server order");
    const auto state = pages.State();
    Check(
        state.scope ==
                PageTestActions::kScopeSortRefreshed &&
            state.slots_contiguous &&
            state.active_uid_kept &&
            state.current_unit_count == 3 &&
            !state.snapshot.needs_relog,
        "the refreshed hangar holds the same units in slots 1..N with the active unit kept");
    Check(
        pages.PollHangarSort(&context) ==
                PageTestActions::kSortRefreshed &&
            g_actionCalls[SDGO_HANGAR_GAME_TEST_ACTION_SORT] == 1,
        "a finished sort case never sorts again");
    Check(
        pages.PollHangarCommitGB(&context) ==
                PageTestActions::kActionAccepted &&
            pages.PollHangarCommitGB(&context) ==
                PageTestActions::kPreviewStepDone,
        "a GB case after the sort starts from the refreshed server order");

    ResetFixture();
    PageTestActions failed;
    failed.Bind(AllExports());
    failed.PollHangarRead(&context);
    failed.PollHangarSort(&context);
    CompleteSort(SDGO_HANGAR_GAME_TEST_LIVE_RESULT_UNKNOWN);
    Check(
        failed.PollHangarSort(&context) ==
            PageTestActions::kLiveRefreshFailed,
        "an unconfirmed or incomplete refresh fails the sort case");
}

void TestUnsafeAndDriftFailures()
{
    ResetFixture();
    auto context = Context();
    PageTestActions rejected;
    rejected.Bind(AllExports());
    Check(
        rejected.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "rejected-action case captures baseline");
    g_rejectOpen = true;
    Check(
        rejected.PollHangarPreview(&context) ==
            PageTestActions::kActionRejected,
        "expected page action rejection is a failure, not wait or pass");

    ResetFixture();
    PageTestActions unsafe;
    unsafe.Bind(AllExports());
    Check(
        unsafe.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "unsafe-confirm case captures baseline");
    RunToItemAccepted(unsafe, context, true);
    CompleteItemPreview();
    Check(
        unsafe.PollHangarPreview(&context) ==
            PageTestActions::kPreviewStepDone,
        "unsafe-confirm fixture reaches item preview");
    g_acceptEmptyConfirm = true;
    Check(
        unsafe.PollHangarPreview(&context) ==
            PageTestActions::kUnsafeConfirmAccepted,
        "accepted zero-removal Confirm fails closed");

    ResetFixture();
    PageTestActions drift;
    drift.Bind(AllExports());
    Check(
        drift.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "drift case captures baseline");
    Check(
        drift.PollHangarPreview(&context) ==
            PageTestActions::kActionAccepted,
        "drift case accepts Open");
    g_units[0].slot = 2;
    Check(
        drift.PollHangarPreview(&context) ==
            PageTestActions::kInventoryChanged,
        "unit UID/ID/slot drift aborts the page scenario");
}

void TestOptionTogglesAndConfirm()
{
    ResetFixture(2, 0);
    auto context = Context();
    PageTestActions pages;
    pages.Bind(AllExports());
    Check(
        pages.PollHangarRead(&context) ==
            PageTestActions::kReadReady,
        "option toggle test captures baseline");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kActionAccepted, "options opens dialog");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kPreviewStepDone, "options open completes");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kActionAccepted, "options toggles keep");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kPreviewStepDone, "options keep=1 observed");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kActionAccepted, "options toggles high level");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kPreviewStepDone, "options high_level=1 observed");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kActionAccepted, "options previews GB");
    Check(pages.PollHangarOptionsOpen(&context) == PageTestActions::kOptionsOpened, "options preview ready with keep=1 high_level=1");
    Check(pages.PollHangarOptionsClose(&context) == PageTestActions::kActionAccepted, "options close issues Cancel");
    Check(pages.PollHangarOptionsClose(&context) == PageTestActions::kOptionsClosed, "options close completes cleanly");
    Check(pages.PollHangarCommitGB(&context) == PageTestActions::kActionAccepted, "post-options GB opens cleanly");
    Check(pages.PollHangarCommitGB(&context) == PageTestActions::kPreviewStepDone, "post-options GB open done");
    Check(pages.PollHangarCommitGB(&context) == PageTestActions::kActionAccepted, "post-options GB preview requested");
    Check(pages.PollHangarCommitGB(&context) == PageTestActions::kPreviewStepDone, "post-options GB preview observed");
}
}

int main()
{
    static_assert(
        sizeof(void*) == 4,
        "page GameTest fixture requires Win32 ABI");
    TestMissingAndIdentityFailures();
    TestNegativePreviewAndCancel();
    TestCandidatePreviewNeverConfirms();
    TestExplicitGbCommitRequiresTwoConfirmsAndRelog();
    TestSortRefreshesLive();
    TestUnsafeAndDriftFailures();
    TestOptionTogglesAndConfirm();
    if (g_failures) {
        std::fprintf(
            stderr,
            "%d page action checks failed\n",
            g_failures);
        return 1;
    }
    std::printf(
        "PAGE TEST ACTIONS OFFLINE FIXTURE PASSED: ABI binding, identity gates, read/preview/disabled-confirm/cancel receipts, sealed double-confirm GB submission, candidate safety and storage binding-only scope\n");
    return 0;
}
