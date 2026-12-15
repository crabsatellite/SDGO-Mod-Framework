#include <cmath>
#include <cstdio>

#include "../mods/motion_echo/echo_rules.h"

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

void Check(bool ok, const char* msg) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", msg);
    }
}

} // namespace

int main() {
    using namespace sdgo::motion_echo;

    EchoConfig cfg{};

    // 1. Trans-Am activation via skill ID
    UnitEchoInput exiaTransAm{};
    exiaTransAm.unitId = 17001;
    exiaTransAm.alive = true;
    exiaTransAm.activeSkillIds[0] = 70071;
    const auto transStyle = EvaluateEchoStyle(exiaTransAm, cfg);
    Check(transStyle.category == EchoCategory::TransAm && transStyle.additive && transStyle.rgb == 0xFF3B6Bu,
          "Trans-Am skill activates red additive echo");

    // 2. F91 MEPE only when alternate form active
    UnitEchoInput f91{};
    f91.unitId = 10050;
    f91.alive = true;
    f91.alternateForm = false;
    Check(EvaluateEchoStyle(f91, cfg).category == EchoCategory::None, "F91 base form produces no MEPE echo");
    f91.alternateForm = true;
    Check(EvaluateEchoStyle(f91, cfg).category == EchoCategory::Mepe, "F91 alternate form activates MEPE echo");

    // 3. G-Gundam Hyper Mode requires unit+skill match
    UnitEchoInput god{};
    god.unitId = 17018;
    god.alive = true;
    god.activeSkillIds[1] = 70068;
    Check(EvaluateEchoStyle(god, cfg).category == EchoCategory::HyperMode, "God Gundam hyper skill activates gold echo");

    // 4. Destiny Wings of Light via alternateForm
    UnitEchoInput destiny{};
    destiny.unitId = 16028;
    destiny.alive = true;
    destiny.alternateForm = true;
    Check(EvaluateEchoStyle(destiny, cfg).category == EchoCategory::WingsOfLight,
          "Destiny alternate form activates Wings of Light echo");

    // 5. Stealth: strictly local player ONLY — remote cloaked enemies NEVER emit ghosts!
    UnitEchoInput remoteStealth{};
    remoteStealth.unitId = 17026;
    remoteStealth.alive = true;
    remoteStealth.isLocal = false;
    remoteStealth.activeSkillIds[0] = 70084;
    Check(EvaluateEchoStyle(remoteStealth, cfg).category == EchoCategory::None,
          "remote stealth unit NEVER emits afterimages");

    UnitEchoInput localStealth = remoteStealth;
    localStealth.isLocal = true;
    Check(EvaluateEchoStyle(localStealth, cfg).category == EchoCategory::LocalStealth,
          "local stealth unit emits violet stealth afterimages");

    // 6. Dead unit emits nothing
    exiaTransAm.alive = false;
    Check(EvaluateEchoStyle(exiaTransAm, cfg).category == EchoCategory::None, "dead unit emits nothing");

    // 7. Capture cadence and displacement threshold
    UnitTrailState trail{1000, 0.0f, 0.0f, 0.0f, true};
    Check(!ShouldCaptureGhost(trail, 2.0f, 0.0f, 0.0f, 1060, cfg), "too little movement skips capture");
    Check(!ShouldCaptureGhost(trail, 20.0f, 0.0f, 0.0f, 1020, cfg), "too short interval skips capture");
    Check(ShouldCaptureGhost(trail, 10.0f, 0.0f, 0.0f, 1050, cfg), "sufficient distance and interval captures");

    // 8. Smooth ease-out alpha decay
    const float a0 = ComputeGhostAlpha(0, cfg, 1.0f);
    const float aHalf = ComputeGhostAlpha(140, cfg, 1.0f);
    const float aEnd = ComputeGhostAlpha(280, cfg, 1.0f);
    Check(std::fabs(a0 - 0.55f) < 0.001f && aHalf < a0 && aHalf > 0.10f && aEnd == 0.0f,
          "ghost alpha decays smoothly from configured opacity to 0");

    // 9. Cumulative mesh group index bounds guard (overflow & OOB index rejection)
    const uint16_t rawIndices[6] = {0, 1, 2, 0, 2, 3};
    uint16_t outIndices[10] = {0xDEADu, 0xDEADu, 0xDEADu, 0xDEADu, 0xDEADu, 0xDEADu, 0xBEEFu, 0xBEEFu, 0xBEEFu, 0xBEEFu};
    const MeshGroup validGroups[2] = {
        {0, 1, 0},
        {3, 1, 1},
    };
    uint32_t written = 0;
    Check(ValidateAndCopyGroupIndices(rawIndices, 6, 4, validGroups, 2, outIndices, 6, written) &&
          written == 6 && outIndices[6] == 0xBEEFu,
          "valid non-overlapping mesh groups copy cleanly within capacity");

    // Overlapping groups claiming more indices than output buffer holds MUST fail cleanly without writing past capacity.
    const MeshGroup overlappingGroups[2] = {
        {0, 2, 0},
        {0, 2, 1},
    };
    uint16_t canaryOut[8] = {0, 0, 0, 0, 0, 0, 0xCAFEu, 0xBABEu};
    written = 99;
    Check(!ValidateAndCopyGroupIndices(rawIndices, 6, 4, overlappingGroups, 2, canaryOut, 6, written) &&
          written == 0 && canaryOut[6] == 0xCAFEu && canaryOut[7] == 0xBABEu,
          "cumulative group overflow fails cleanly without writing past buffer");

    // Sticker groups (material 7..9) are skipped safely.
    const MeshGroup stickerSkip[2] = {
        {0, 2, 8},
        {0, 1, 0},
    };
    Check(ValidateAndCopyGroupIndices(rawIndices, 6, 4, stickerSkip, 2, outIndices, 6, written) && written == 3,
          "sticker layer group skip preserves capacity");

    std::printf("%s %u motion_echo checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
