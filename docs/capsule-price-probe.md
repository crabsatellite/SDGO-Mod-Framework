# Capsule list price probe (Experimental)

[简体中文](capsule-price-probe.zh-CN.md) · [Back to the feature index](../README.md)

Read-only **Experimental** developer diagnostic that logs how the fixed capsule machine list populates and displays its eight slot price labels. Disabled by default.

| mod | host | part |
|---|---|---|
| `capsule_price_probe` | client | the whole feature |

## Installation and controls

Do not enable this probe for normal play. When troubleshooting capsule price display:

1. In SDGO Mod Manager, click **`显示开发信息`** (Show developer info).
2. Open **`游戏功能`** (Game features) and toggle **`扭蛋价格探针`** on (this probe has no extra parameters).
3. Restart the client, open the fixed capsule machine page, and flip through pages.
4. Toggle **`扭蛋价格探针`** back off and restart once finished.

The production price fix lives in `capsule_catalog`, whose compiler clears only the eight known default price strings in `uirs/1161.uir` so the native text cache builds each slot's first label cleanly. This probe is for evidence collection only and does not modify text, currency, SQL, resource files, or account state.

## Sample log output

Events are written to `sdgo\logs\sdgo.log` whenever the capsule UI object or zero-based page changes (capped at 64 events per process lifetime):

```text
capsule_price_probe: capsule-price-probe event=1 ui=03A1B200 page_zero=0 page=1/5 slots=8 text_capture=guarded-static-text-setter
capsule_price_probe: capsule-price-probe slot=0 grid=101 machine=1 gp=1200 point_control=04102100 point_field=readable point_visible=1 pay_control=04102340 pay_field=readable pay_visible=1 text=1200
```

Each slot line reports the grid ID, machine ID, native GP value, price/pay-type control pointers and visibility (`1`/`0`), and the captured price string (`text=unknown` if any validation guard rejects it).

## Technical details

`capsule_price_probe` hooks `capsule.fixed.refresh_slot_grid` (`CapsuleMachineUI::RefreshSlotGrid`) and `ui.static_text.set_text` (`CUIStaticText::SetText`). During an active refresh on the calling thread, the setter hook captures the 32-bit MSVC `std::wstring` argument only when the control matches one of the UI's eight `PointStatic` slots, carries the `CUIStaticText` vtable, and is called from the exact price return-site RVA (`0x0039EA54`).

All object, vector (`page_count * 8` records of size `0x3FB`, max 4096), control, visibility, and string reads use `VirtualQuery` committed-readable checks and guarded copies; captured strings are restricted to 1–32 UTF-16 code units containing digits, commas, ASCII whitespace, or `GB`/`GP`. See the [probe contract](../mods/capsule_price_probe/README.md) for exact native offsets, symbol details, and standalone unit tests.
