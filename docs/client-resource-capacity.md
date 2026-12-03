# Client resource capacity

[简体中文](client-resource-capacity.zh-CN.md) · [Back to the feature index](../README.md)

Large custom maps and multi-part archives can exceed the default 32-bit client's 2 GiB memory limit or the legacy 128 MiB single-archive loader. SDGO Mod Manager provides two complementary features to handle them: **4GB Large Address Aware (`LAA`)** for 32-bit memory headroom on 64-bit Windows, and the **64-bit live resource worker (`resource_worker`)** for streaming large map archives.

## Enabling 4GB Large Address Aware (4 GiB address space)

By default, **`4GB 大内存支持 (LAA)`** (4GB Large Address Aware) is shown only for DIY-managed clients (clients that follow a server owner's runtime package inherit their LAA state from that package). To reveal and toggle **`4GB 大内存支持 (LAA)`**:

1. In Manager's left sidebar, click **`更新`** (Updates), go to **`服主自制（DIY）与玩家更新包发布`** (Owner DIY & player update publishing), select your client directory, choose **`服主 DIY`** (Owner DIY) and click **`保存模式`** (Save mode) — or click **`切换为服主 DIY`** if shown.
2. Return to **`游戏功能`** (Game features) and select that client in the top **`当前目录`** (Current Directory) dropdown.
3. **Close the game client completely**, then click **`4GB 大内存支持 (LAA)`** in the top summary bar and confirm.
4. Manager checks the registered 32-bit executable's full original SHA-256 digest before toggling the PE LAA flag (letting it use up to 4 GiB of virtual address space on 64-bit Windows). Click **`4GB 大内存支持 (LAA)`** again later to restore the original executable bytes.

## 64-bit live resource worker & large map ZIPs

- **When it is required**: New map publications whose native archives exceed **128 MiB** automatically declare `resource_worker >= 1.0.0` and `map_catalog >= 0.8.0` and require a matching 64-bit Mod Manager on the player's machine. Manager alerts you on compilation and checks this requirement before installation. Keep **`64 位资源后台`** (`resource_worker`) enabled in your client profile when distributing large maps.
- **Compiling & installing large map ZIPs**: Map compilation and import run inside the 64-bit Manager. In **`地图与任务导入`** (Map and mission import), click **`编译全部启用的地图`** to build a publication, or click **`从磁盘安装地图 ZIP`** (Install map ZIP from disk) to stage and install an existing archive from disk while the client is closed (supporting up to **32 native archive parts** and **2 GiB** total archive data). Restart the client after installation and apply the matching server plan.

| Component | Relationship |
| --- | --- |
| **`地图与任务导入`** (`map_catalog`) | Automatically launches the 64-bit worker when mounting marked map packages; smaller/older packages keep their existing loading path. |
| **64-bit Mod Manager (`resource_worker`)** | Runs the session worker from the game directory to validate, decompress, and cache individual map resources on demand during play. |
| **Capsule, Unit, and Operator catalogs** | Share the native resource broker when active; their own archives keep their existing loading paths and remain independent of maps. |
| **Map server policy & LAA** | Separate concerns: new maps still require their server plan, and **`4GB 大内存支持 (LAA)`** can be toggled independently of `resource_worker`. |

## Technical details

- **PE LAA toggle**: Toggling **`4GB 大内存支持 (LAA)`** verifies the host executable's exact registered baseline digest before flipping `IMAGE_FILE_LARGE_ADDRESS_AWARE` (`0x0020`) in the PE file header (`Characteristics`), avoiding blind patching of modified binaries.
- **Worker lifecycle & session fallback**: The 64-bit worker process starts on demand when a marked map package is mounted. If the worker fails to launch, the client leaves that package unregistered. If the worker disconnects mid-session after a map is already mounted, the client can still read the exact sealed original entries for the remainder of that session. Native per-resource, model, and GPU limits continue to apply.
