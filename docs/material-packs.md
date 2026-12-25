# Material pack format

[中文](material-packs.zh-CN.md)

A material pack gives game textures sharper colour, relief, roughness and metalness. Only the battle lighting samples it. Game textures and archives are not modified, and removing the pack restores the original look.

## Location

Each pack is one folder under `sdgo/mods/native_display/materials/`. When several packs cover the same texture, the first folder name in order is used.

```text
sdgo/mods/native_display/materials/
  my-pack/
    0123456789abcdef.color.dds
    0123456789abcdef.surface.dds
```

## Files

The first 16 characters are the texture fingerprint in lowercase hexadecimal. Either file may be provided alone.

| File | Format | Content |
|---|---|---|
| `fingerprint.color.dds` | BC1 (DXT1) or BC3 (DXT5) | Sharper colour with the same UV layout as the original |
| `fingerprint.surface.dds` | BC3 (DXT5) | A = normal X, G = normal Y (positive down), R = roughness, B = metalness |

- Width and height are powers of two from 4 to 4096 and may exceed the original.
- Include a full mipmap chain. A file may be at most 24 MB.
- Keep the overall colour close to the original. Cut-outs always follow the original transparency.

## Finding fingerprints

1. In Manager, enable battle lighting and refined materials, and set the diagnostic capture count to 1 or more.
2. Enter the map. The log lists every texture it sees as `materials: texture fingerprint WxH format=code`. A trailing `unit` means it is used on a unit, `scene` on scenery, and `refined` that a material already matches.

The fingerprint covers the width, height, format and top-level pixels. See `FingerprintPixels` in `mods/native_display/lighting/materials.cpp`.

Damaged or unsupported files are skipped and named in the log.

Share only artwork you have the right to distribute.
