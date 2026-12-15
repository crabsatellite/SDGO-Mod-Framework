#include <cmath>
#include <cstdio>
#include <vector>

#include "../mods/damage_numbers/damage_logic.h"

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

bool Near(float a, float b, float eps = 0.001f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace sdgo::damage_numbers;

    // 1. Digit UV mapping for txrs\1535.txr (1..9, 0 layout).
    const auto uv1 = DigitUv(1);
    const auto uv0 = DigitUv(0);
    Check(Near(uv1.u0, 8.0f / 1024.0f) && Near(uv1.u1, 34.0f / 1024.0f), "digit 1 UV bounds");
    Check(Near(uv0.u0, (9 * 48 + 8) / 1024.0f) && Near(uv0.u1, (9 * 48 + 34) / 1024.0f), "digit 0 UV cell 9");
    Check(Near(uv1.v0, 146.0f / 1024.0f) && Near(uv1.v1, 171.0f / 1024.0f), "digit V bounds");

    // 2. Identity view & projection maps origin (0,0,0.5) to center of viewport.
    const float ident[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1,
    };
    float sx = 0.0f, sy = 0.0f;
    Check(ProjectWorldToScreen(0.0f, 0.0f, 0.5f, ident, ident, 0, 0, 1920, 1080, sx, sy) &&
              Near(sx, 960.0f) && Near(sy, 540.0f),
          "projection maps centered point cleanly");
    Check(!ProjectWorldToScreen(0.0f, 0.0f, -0.5f, ident, ident, 0, 0, 1920, 1080, sx, sy),
          "behind-camera point rejected");

    // 3. Tracker classification: enemy normal, enemy heavy, self, ally (disabled/enabled), heal, respawn guard.
    DamageConfig cfg{};
    cfg.durationMs = 850;
    cfg.showSelfDamage = true;
    cfg.showAllyDamage = false;
    cfg.showHealNumbers = true;

    DamageTracker tracker;
    std::vector<UnitSample> frame0 = {
        {10, 10000, 10000, 1, 0, true, true, 0, 0, 0},     // local (team 1)
        {11, 10000, 10000, 1, 0, true, false, 10, 0, 0},   // ally (team 1)
        {20, 12000, 12000, 2, 0, true, false, 30, 0, 0},   // enemy (team 2)
    };
    Check(tracker.Update(frame0, 1000, cfg) == 0, "initial baseline emits no popups");

    std::vector<UnitSample> frame1 = {
        {10, 9400, 10000, 1, 0, true, true, 0, 0, 0},      // self -600 -> emitted (SelfDamage)
        {11, 9000, 10000, 1, 0, true, false, 10, 0, 0},    // ally -1000 -> suppressed while showAllyDamage=false
        {20, 11400, 12000, 2, 0, true, false, 30, 0, 0},   // enemy -600 -> EnemyNormal (<15% and <2500)
    };
    Check(tracker.Update(frame1, 1050, cfg) == 2, "frame1 emits self + enemy damage only");
    Check(tracker.Popups()[0].kind == PopupKind::SelfDamage && tracker.Popups()[0].amount == 600, "self damage popup");
    Check(tracker.Popups()[1].kind == PopupKind::EnemyNormal && tracker.Popups()[1].amount == 600, "enemy normal popup");

    // Heavy hit >= 2500 and heal +400 on enemy
    std::vector<UnitSample> frame2 = {
        {10, 9800, 10000, 1, 0, true, true, 0, 0, 0},      // self heal +400
        {11, 9000, 10000, 1, 0, true, false, 10, 0, 0},
        {20, 8400, 12000, 2, 0, true, false, 30, 0, 0},    // enemy heavy -3000
    };
    Check(tracker.Update(frame2, 1100, cfg) == 2, "frame2 emits heal and heavy enemy hit");
    Check(tracker.Popups()[2].kind == PopupKind::Heal && tracker.Popups()[2].amount == 400, "heal popup");
    Check(tracker.Popups()[3].kind == PopupKind::EnemyHeavy && tracker.Popups()[3].amount == 3000, "heavy enemy popup");

    // Respawn / form-change maxHp shift must not emit bogus damage.
    std::vector<UnitSample> frame3 = {
        {10, 5000, 15000, 1, 0, true, true, 0, 0, 0},
        {20, 100, 12000, 2, 6, true, false, 30, 0, 0},     // hurtState == 6 (respawn) ignored
    };
    Check(tracker.Update(frame3, 1200, cfg) == 0, "respawn/form maxHp change emits no bogus popup");

    // Pruning after durationMs.
    Check(tracker.Update(frame3, 2100, cfg) == 0 && tracker.Popups().empty(), "expired popups pruned");

    // CombineRapidMs merges rapid hits on same unit/kind.
    DamageTracker combiner;
    DamageConfig combineCfg{};
    combineCfg.combineRapidMs = 150;
    combiner.Update({{50, 10000, 10000, 2, 0, true, false, 1, 2, 3}}, 5000, combineCfg);
    combiner.Update({{50, 9500, 10000, 2, 0, true, false, 1, 2, 3}}, 5030, combineCfg);
    combiner.Update({{50, 8800, 10000, 2, 0, true, false, 1, 2, 3}}, 5090, combineCfg);
    Check(combiner.Popups().size() == 1 && combiner.Popups()[0].amount == 1200, "combineRapidMs merges hits cleanly");

    // Lethal blow setting hurtState == 6 on frame where hp drops to 0 must still emit final popup.
    DamageTracker lethalTracker;
    lethalTracker.Update({{99, 800, 10000, 2, 0, true, false, 1, 2, 3}}, 6000, cfg);
    Check(lethalTracker.Update({{99, 0, 10000, 2, 6, true, false, 1, 2, 3}}, 6030, cfg) == 1 &&
          lethalTracker.Popups().size() == 1 && lethalTracker.Popups()[0].amount == 800,
          "lethal hit with same-frame hurtState==6 emits final damage");

    std::printf("%s %u damage_numbers checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
