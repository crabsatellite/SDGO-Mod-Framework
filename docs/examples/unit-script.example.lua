-- Neutral example custom unit script for the SDGO Mod Framework (SDGS v1).
-- Attach this script to a pair of unit IDs (base_id, overdrive_id) via owner/units/unit_scripts.py.
-- Runs inside a sandboxed Lua 5.4 VM with strict memory and per-callback instruction budgets.

local BASE_FORM = 99001
local OVERDRIVE_FORM = 99002
local TRIGGER_SLOT = 3
local OVERDRIVE_MS = 15000
local COOLDOWN_MS = 10000

return {
    on_spawn = function(ctx)
        ctx.state.overdrive_until = nil
        ctx.state.cooldown_until = nil
    end,

    on_can_transform = function(ctx, ev)
        -- Block ordinary manual transform key; transitions are driven by script timers.
        if ev.is_manual then
            return false
        end
        return true
    end,

    on_weapon_fire = function(ctx, ev)
        if ctx:side() == "client" and ev.slot == TRIGGER_SLOT then
            local u = ctx:get_unit()
            local now = ctx:now_ms()
            if u and u.unit_id == BASE_FORM and (not ctx.state.cooldown_until or now >= ctx.state.cooldown_until) then
                ctx:request_form(OVERDRIVE_FORM)
            end
        end
    end,

    on_form_change = function(ctx, ev)
        local now = ctx:now_ms()
        if ev.to_unit_id == OVERDRIVE_FORM then
            ctx.state.overdrive_until = now + OVERDRIVE_MS
        elseif ev.from_unit_id == OVERDRIVE_FORM and ev.to_unit_id == BASE_FORM then
            ctx.state.overdrive_until = nil
            ctx.state.cooldown_until = now + COOLDOWN_MS
            if ctx:side() == "client" then
                ctx:set_slot_blocked(TRIGGER_SLOT, true)
                ctx:set_slot_reload(TRIGGER_SLOT, 0, math.floor(COOLDOWN_MS / 1000 * 60))
            end
        end
    end,

    on_tick = function(ctx, _dt)
        local now = ctx:now_ms()
        if ctx:side() == "server" and ctx.state.overdrive_until and now >= ctx.state.overdrive_until then
            ctx.state.overdrive_until = nil
            ctx:request_form(BASE_FORM)
        end
        if ctx:side() == "client" and ctx.state.cooldown_until and now >= ctx.state.cooldown_until then
            ctx.state.cooldown_until = nil
            ctx:set_slot_blocked(TRIGGER_SLOT, false)
        end
    end,
}
