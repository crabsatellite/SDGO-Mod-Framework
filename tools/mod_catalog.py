"""Read the bundled mod manifests; classify, validate and select complete features.

Publisher/build tool only. The core and player installers do not need Python.
"""
from __future__ import annotations

import argparse
import configparser
import json
from pathlib import Path, PurePosixPath
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from manager import dependencies as framework_dependencies, distribution

CATEGORIES = {
    "fixes": {"en": "Core fixes", "zh-CN": "基础修复"},
    "gameplay": {"en": "Gameplay extensions", "zh-CN": "玩法扩展"},
    "network": {"en": "Networking and hosting", "zh-CN": "联机与服主工具"},
    "development": {"en": "Developer tools", "zh-CN": "开发诊断"},
}
CHANNELS = {"stable", "beta", "experimental"}
ACTIVATIONS = {"automatic", "room-title", "manual"}
ID = re.compile(r"[a-z][a-z0-9_-]*\Z")
CONFIG_EXTENSIONS = {
    ".ini", ".json", ".toml", ".yaml", ".yml", ".cfg", ".txt", ".tsv",
    # Process-local data compiled from an owner's private reference is authored
    # configuration too. It is preserved at the installation target and is not
    # copied into a public framework stage unless separately declared as data.
    ".bin",
}


def safe_file(name: str) -> str:
    name = name.replace("\\", "/")
    parts = name.split("/")
    if (not name or name.startswith("/") or any(p in {"", ".", ".."} for p in parts)
            or any(c in name for c in ':*?"<>|') or any(ord(c) < 32 for c in name)
            or any(p.endswith((" ", ".")) for p in parts)):
        raise ValueError(f"Unsafe mod-relative file: {name!r}")
    return str(PurePosixPath(name))


def list_value(text: str) -> list[str]:
    return [item.strip() for item in text.split(",") if item.strip()]


def public_payload_files(mod: dict) -> list[str]:
    """Files copied into a public framework package for one Mod.

    config_files only declare target-side preservation. Owner-authored files
    such as profile.bin enter a player package only through the owner's
    explicit export flow, never through this generic release list.
    """
    return [
        f"{mod['id']}.dll",
        "mod.ini",
        *mod["files"],
        *mod.get("runtime_files", []),
    ]


def read_catalog(root: Path, *, check_build: bool = True) -> dict:
    root = root.resolve()
    mods = []
    manifests=list((root / "mods").glob("*/mod.ini"))
    # Process-specific providers can share one native Mod identity. Their
    # programs still belong to the framework; only compiled owner data differs.
    variants=[p for role in ('client','server') for p in (root/'mods').glob('*/'+role+'.ini')
              if not(p.parent/'mod.ini').exists()and(p.parent/'manager.json').is_file()]
    for path in sorted(manifests+variants):
        parser = configparser.ConfigParser(interpolation=None)
        parser.read_string(path.read_text(encoding="utf-8-sig"))
        cfg = parser["mod"]
        mod_id = cfg["id"]
        feature = cfg["feature"]
        category = cfg["category"]
        channel = cfg["channel"]
        activation = cfg["activation"]
        scope = cfg["distribution"]
        toolkit = cfg.get("toolkit", "")
        if not ID.fullmatch(mod_id) or mod_id != path.parent.name or not ID.fullmatch(feature):
            raise ValueError(f"Invalid mod/feature id in {path}")
        if (category not in CATEGORIES or channel not in CHANNELS or activation not in ACTIVATIONS
                or scope != distribution.PUBLIC):
            raise ValueError(f"Invalid category/channel/activation in {path}")
        manager_path = path.parent / "manager.json"
        manager_raw = manager_path.read_bytes() if manager_path.is_file() else None
        distribution.require_public(path.read_bytes(), manager_raw)
        registration = distribution.manager_json(manager_raw)
        framework_dependencies.validate(registration)
        if toolkit not in {"", "frp"}:
            raise ValueError(f"Unknown package toolkit in {path}")
        dll = cfg.get("dll", f"{mod_id}.dll")
        if dll != f"{mod_id}.dll":
            raise ValueError(f"Bundled mod DLL must be {mod_id}.dll")
        targets = set()
        for host in list_value(cfg.get("hosts", "")):
            stem = host.split("-", 1)[0]
            if stem not in {"GOnline", "BattleServer", "AgentServer", "WorldServer"}:
                raise ValueError(f"Unknown install target in {path}: {host}")
            targets.add({"GOnline": "client", "BattleServer": "server", "AgentServer": "server", "WorldServer": "server"}[stem])
        if len(targets) != 1:
            raise ValueError(f"A bundled mod needs exactly one install target: {path}")
        files = [safe_file(name) for name in list_value(cfg.get("files", ""))]
        if (path.parent / "manager.json").is_file() and "manager.json" not in files:
            files.append("manager.json")
        runtime_files = [safe_file(name) for name in list_value(cfg.get("runtime_files", ""))]
        if (len(set(runtime_files)) != len(runtime_files) or set(runtime_files) & set(files)
                or any(Path(name).suffix.lower() != ".exe" for name in runtime_files)):
            raise ValueError(f"Invalid generated runtime tools in {path}")
        configs = [safe_file(name) for name in list_value(cfg.get("config_files", ""))]
        if len(set(files)) != len(files) or any(Path(name).name.lower() in {"mod.ini", dll.lower()} for name in files):
            raise ValueError(f"Duplicate/reserved payload files in {path}")
        for name in files:
            payload = (path.parent / name).resolve()
            if not payload.is_relative_to(path.parent.resolve()) or not payload.is_file():
                raise ValueError(f"Missing or external mod payload: {name}")
        for name in configs:
            # An optional owner-supplied equirectangular image is a display
            # setting. It is never an executable or a public programme asset.
            panorama = mod_id == "native_display" and name == "sky.png" and name not in files
            if (Path(name).suffix.lower() not in CONFIG_EXTENSIONS and not panorama) or Path(name).name.lower() == "mod.ini":
                raise ValueError(f"Not a user config file: {name}")
        enabled = cfg.getint("enabled", fallback=1)
        if enabled not in {0, 1}:
            raise ValueError(f"Invalid enabled default in {path}")
        if category == "development" and enabled:
            raise ValueError(f"Developer diagnostics must start disabled: {mod_id}")
        guide = root / "docs" / f"{feature}.md"
        if not guide.is_file():
            raise ValueError(f"Missing feature guide: {guide.name}")
        mods.append({"id": mod_id, "feature": feature, "category": category,
                     "distribution": scope,
                     "channel": channel, "activation": activation,
                     "toolkit": toolkit,
                     "hosts": list_value(cfg.get("hosts", "")), "version": cfg.get("version", "0"),
                     "target": next(iter(targets)), "enabled_by_default": bool(enabled),
                     "files": files, "runtime_files": runtime_files, "config_files": configs,
                     "dependencies": registration.get("dependencies", {}),
                     "provides": registration.get("provides", {}),
                     "guide": f"docs/{feature}.md",**({'manifest':path.name}if path.name!='mod.ini'else{})})
    if not mods:
        raise ValueError("No bundled mod manifests found")
    category_order = {key: i for i, key in enumerate(CATEGORIES)}
    mods.sort(key=lambda item: (category_order[item["category"]], item["feature"], item["id"]))
    if check_build:
        cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
        built = set(re.findall(r"\bsdgo_add_mod\(([a-z][a-z0-9_]*)\b", cmake))
        built.update(p.parent.name for p in variants if 'mods/'+p.parent.name+'/${role}.cpp'in cmake)
        declared = {mod["id"] for mod in mods}
        if built != declared:
            raise ValueError(f"Build/catalog mismatch: built-only={sorted(built-declared)}, manifest-only={sorted(declared-built)}")
        by_id = {mod["id"]: mod for mod in mods}
        for identity, arguments in re.findall(r"\bsdgo_add_mod\(([a-z][a-z0-9_]*)\s+([^)]*)\)", cmake):
            payload = re.search(r"\bFILES\s+(.*?)(?=\b(?:LIBS|SOURCES|DESCRIPTION)\b|$)", arguments, re.S)
            if payload:
                missing = set(payload.group(1).split()) - set(by_id[identity]["files"])
                if missing:
                    raise ValueError(f"Build payload missing from manifest: {identity}: {sorted(missing)}")
    features = {}
    for mod in mods:
        old = features.setdefault(mod["feature"], {"category": mod["category"], "channel": mod["channel"],
                                                   "distribution": mod["distribution"],
                                                   "activation": mod["activation"], "toolkit": mod["toolkit"], "mods": [], "guide": mod["guide"]})
        if any(old[key] != mod[key] for key in ("category", "channel", "activation", "toolkit", "distribution")):
            raise ValueError(f"Feature metadata disagrees: {mod['feature']}")
        if mod['id']not in old['mods']:old["mods"].append(mod["id"])
    catalog = {"schema_version": 1, "categories": CATEGORIES, "features": features, "mods": mods}
    validate_readmes(root, catalog)
    return catalog


def validate_readmes(root: Path, catalog: dict) -> None:
    """Check complete feature entries independently of editorial README sections."""
    for filename in ("README.md", "README.zh-CN.md"):
        text = (root / filename).read_text(encoding="utf-8")
        rows = [line for line in text.splitlines()
                if line.lstrip().startswith("|") and "<!-- catalog" in line]
        used_rows = set()
        for feature, info in catalog["features"].items():
            guides = {f"docs/{feature}.md", f"docs/{feature}.zh-CN.md"}
            matches = [i for i, line in enumerate(rows)
                       if any(f"]({guide})" in line for guide in guides)]
            if len(matches) != 1 or matches[0] in used_rows:
                raise ValueError(f"README feature/mods mismatch: {feature} in {filename}")
            index = matches[0]
            row = rows[index]
            marker = re.search(r"<!-- catalog: (.*?) -->", row)
            mods = re.findall(r"`([^`]+)`", marker.group(1)) if marker else []
            if len(mods) != len(info["mods"]) or set(mods) != set(info["mods"]):
                raise ValueError(f"README feature/mods mismatch: {feature} in {filename}")
            used_rows.add(index)
            if info["channel"] != "stable" and info["channel"] not in row.lower():
                raise ValueError(f"Missing README release channel for {feature}: {filename}")
            if info["channel"] == "stable" and re.search(r"\b(?:beta|experimental)\b", row, re.I):
                raise ValueError(f"Stale README release channel for {feature}: {filename}")
        if len(used_rows) != len(rows):
            raise ValueError(f"Unknown README catalog entry: {filename}")


def _dependency_candidates(mod: dict, rule: dict, candidates: list[tuple[int, dict]]) -> list[tuple[int, dict]]:
    """Resolve the same host/role scope that the Manager enforces at runtime."""
    scope = rule.get("scope", "host")
    if scope == "host":
        hosts = set(mod["hosts"])
        return [(index, candidate) for index, candidate in candidates
                if hosts.intersection(candidate["hosts"])]
    if scope == "client":
        return [(index, candidate) for index, candidate in candidates
                if candidate["target"] == "client"]
    host_prefix = {"battle": "BattleServer", "agent": "AgentServer", "world": "WorldServer"}[scope]
    return [(index, candidate) for index, candidate in candidates
            if any(host.split("-", 1)[0] == host_prefix for host in candidate["hosts"])]


def _compatible_dependency(candidate: dict, rule: dict) -> bool:
    if "minimum" in rule and framework_dependencies.version(candidate["version"]) < framework_dependencies.version(rule["minimum"]):
        return False
    capability = rule.get("capability")
    return not capability or candidate.get("provides", {}).get(capability, 0) == rule.get("capability_version", 1)


def select_catalog(catalog: dict, profile: str = "full", features: list[str] | None = None) -> dict:
    if profile not in {"full", "base"}:
        raise ValueError(f"Unknown profile: {profile}")
    requested = set(features or [])
    unknown = requested - catalog["features"].keys()
    if unknown:
        raise ValueError(f"Unknown features: {', '.join(sorted(unknown))}")

    indexed = list(enumerate(catalog["mods"]))
    by_id: dict[str, list[tuple[int, dict]]] = {}
    by_feature: dict[str, list[int]] = {}
    for index, mod in indexed:
        by_id.setdefault(mod["id"], []).append((index, mod))
        by_feature.setdefault(mod["feature"], []).append(index)
    selected = {index for index, mod in indexed if (
        (profile == "full" and not requested) or mod["category"] == "fixes" or mod["feature"] in requested)}

    pending = list(selected)
    while pending:
        index = pending.pop()
        mod = catalog["mods"][index]
        for rule in mod.get("dependencies", {}).get("required", []):
            candidates = _dependency_candidates(mod, rule, by_id.get(rule["id"], []))
            compatible = [(candidate_index, candidate) for candidate_index, candidate in candidates
                          if _compatible_dependency(candidate, rule)]
            if not compatible:
                raise ValueError(f"Missing compatible required dependency: {mod['id']} -> {rule['id']}")
            dependency_features = {candidate["feature"] for _, candidate in compatible}
            for dependency_feature in dependency_features:
                for candidate_index in by_feature[dependency_feature]:
                    if candidate_index not in selected:
                        selected.add(candidate_index)
                        pending.append(candidate_index)

    mods = [mod for index, mod in indexed if index in selected]
    selected_features = {mod["feature"] for mod in mods}
    return {**catalog, "profile": "custom" if requested else profile,
            "features": {key: value for key, value in catalog["features"].items() if key in selected_features}, "mods": mods}


def validate_stage(root: Path, stage: Path, catalog: dict) -> None:
    """Check publisher payloads, including their new manifest/config contract."""
    for target, loader in (("client", "d3d9.dll"), ("server", "winmm.dll")):
        for name in (loader, "sdgo/core.dll", "sdgo/sdgo.ini"):
            if not (stage / target / name).is_file():
                raise ValueError(f"Missing staged framework file: {target}/{name}")
    for mod in catalog["mods"]:
        folder = stage / mod["target"] / "sdgo/mods" / mod["id"]
        for name in public_payload_files(mod):
            path = folder / name
            if not path.is_file():
                raise ValueError(f"Missing staged mod payload: {mod['id']}/{name}")
            distribution.require_redistributable(f"{mod['id']}/{name}", path.read_bytes())
            source_name=mod.get('manifest','mod.ini')if name=='mod.ini'else name
            expected=(root / "mods" / mod["id"] / source_name).read_bytes()if name not in mod['runtime_files']and not name.endswith('.dll')else None
            if name=='mod.ini':
                from manager.configuration import render
                expected=render(expected,json.loads((root/'mods'/mod['id']/'manager.json').read_text('utf-8-sig')))
            if expected is not None and path.read_bytes()!=expected:
                raise ValueError(f"Stale staged mod data: {mod['id']}/{name}")
        distribution.require_public(
            (folder / "mod.ini").read_bytes(),
            (folder / "manager.json").read_bytes()
            if (folder / "manager.json").is_file() else None,
        )


def write_catalog(catalog: dict, path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(catalog, ensure_ascii=False, indent=2) + "\n"
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--profile", choices=("full", "base"), default="full")
    parser.add_argument("--features", default="", help="Comma-separated optional feature ids; base fixes are always included")
    parser.add_argument("--stage", type=Path)
    parser.add_argument("--output", type=Path, action="append", default=[])
    args = parser.parse_args()
    try:
        catalog = select_catalog(read_catalog(args.root), args.profile, list_value(args.features))
        if args.stage:
            validate_stage(args.root, args.stage, catalog)
        for path in args.output:
            write_catalog(catalog, path)
        if not args.output:
            # Windows PowerShell 5.1 decodes native stdout using the console
            # code page. ASCII JSON survives that boundary without losing names.
            print(json.dumps(catalog, ensure_ascii=True, indent=2))
        return 0
    except (ValueError, KeyError, configparser.Error, OSError) as error:
        print(f"mod catalog: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
