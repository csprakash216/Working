Unga property code `H5B_Media` folder kooda mattum thaan connect aagum. Matha folders unga code-a direct-aa paakkaathu.

**Folder architecture (CustomMediaPlayer_v2)**

```
CustomMediaPlayer/
├── WebKit_Integration/        ← WebKit-kulla pogum (LGPL patch)
│   ├── webkitgtk-2.35.1-brs-media-v2.patch
│   └── Source/WebCore/platform/
│       ├── BRSMedia.cmake
│       └── graphics/brs/
│           ├── BRSMediaEngineRegistration.cpp   engine register, supportsType
│           ├── BRSMediaPlayerPrivate.h/.cpp     MediaPlayerPrivateInterface
│           ├── BRSMediaSourcePrivate.h/.cpp     MediaSourcePrivate
│           ├── BRSSourceBufferPrivate.h/.cpp    SourceBufferPrivate
│           ├── BRSMediaTrackPrivate.h           audio/video tracks
│           └── BRSMediaMainThreadRelay.h/.cpp   RunLoop::main() dispatch
│
├── BRS_Media/                 ← libbrs_media.so (C++14)
│   ├── include/  BRSMediaLibrary.h, BRSMediaPlayerController.h,
│   │             BRSMediaSourceController.h, BRSMediaTypes.h
│   ├── src/      BRSMediaLibrary.cpp, BRSMediaPlayerController.cpp,
│   │             BRSMediaSourceController.cpp, BRSCallbackContext.h
│   └── debug/    brs_debug.*
│
├── H5B_Media/                 ← libh5b_media.so (C99)  ★ property code connect point
│   ├── include/
│   │   ├── CustomMediaBackendInterface.h   ★ contract: CustomMediaBackendOps (37 slots + callbacks)
│   │   ├── ProprietaryMediaMapping.h       ★ Option B: MAP lines (neenga edit pannalaam)
│   │   └── h5b_media.h                     BRS-ku C ABI v2
│   ├── src/
│   │   ├── h5b_backend_binding.c   ★ unga table-a edukkum (get_ops / MAP / dlopen)
│   │   ├── h5b_media_system.c        supports_type, get_supported_mime_types call
│   │   ├── h5b_media_player.c        player_* slots call + player callbacks receive
│   │   ├── h5b_media_source.c        media_source_*, source_buffer_* call + append/remove callbacks
│   │   └── h5b_object_registry.c     handles, guards
│   └── debug/    h5b_debug.*
│
├── tests/          test_middleware_double.c (TEST-ONLY, ship pannakoodaathu)
└── documentation/  .md docs + Word document
```

**Unga property code side (PropertyMediaBridge_Demo)**

```
your_property_code/
├── your existing classes          Player, MediaSource, SourceBuffer, client interfaces (maaraathu)
└── PropertyMediaBridge.cpp        ★ connection layer (demo zip-la irundhu copy)
    ├── PlayerBridge          : PlayerClient        → player_* slots + player callbacks
    ├── MediaSourceBridge                           → media_source_* slots
    ├── SourceBufferBridge    : SourceBufferClient  → source_buffer_* slots + append/remove callbacks
    └── custom_media_backend_get_ops()              ← H5B idhai thaan theadum
```

**Connection chain (file-by-file)**

| Direction | H5B file / function | Unga side |
|---|---|---|
| Table edukkurathu | `h5b_backend_binding.c` → `h5bBindBackend()` | `custom_media_backend_get_ops()` in `PropertyMediaBridge.cpp` |
| Capability | `h5b_media_system.c` → `supports_type`, `get_supported_mime_types` | `supportsType()` → unga `Capabilities` class |
| Player calls | `h5b_media_player.c` → `player_create`, `player_play`, `player_seek`, … | `PlayerBridge` → unga `Player` class |
| MSE calls | `h5b_media_source.c` → `media_source_*`, `source_buffer_append`, … | `MediaSourceBridge` / `SourceBufferBridge` → unga classes |
| Player events | `h5b_media_player.c` callbacks (eg. `h5bPlayerCurrentTimeChanged`) | unga `PlayerClient` event → `PlayerBridge` → `m_callbacks.time_changed(user_data, …)` |
| MSE events | `h5b_media_source.c` callbacks (eg. `h5bAppendCompleted`) | unga `SourceBufferClient` event → `SourceBufferBridge` → `m_callbacks.append_completed(…)` |

**Full call path:**
dl
```
WebCore BRSMediaPlayerPrivate::play()
 → BRS  BRSMediaPlayerController::play()
 → H5B  H5BMediaPlayer_Play()            (h5b_media_player.c)
 → slot ops->player_play                 (CustomMediaBackendInterface.h)
 → unga PropertyMediaBridge.cpp playerPlay()
 → unga Player::play()
```

**Neenga edit panna vendiya files:**
- `PropertyMediaBridge.cpp` (unga code-la), illa Option B use pannina `ProprietaryMediaMapping.h`.
- Unga property `.so`-oda CMake (bridge file add pannurathu).
- Build options: `H5B_BACKEND_LINK_LIBRARIES`, illa manual loading.

`WebKit_Integration`, `BRS_Media`, `H5B_Media/src` files-a maatha vendaam.



[ETV-FREELY][OPAPP] IP-only HbbTV Operator Application middleware (ETSI TS 103 606 V1.2.1, clauses 6.1-6.2)

Summary:
  Add complete C11 middleware for IP-based Operator Application discovery,
  installation and update on the ARM embedded Linux STB.
  Libraries: c-ares (DNS SRV), libcurl multi (HTTPS), libxml2 (XML AIT).

Discovery (6.1.1 - 6.1.5.1):
  - Table 6 triggers only; CICAM / NIT-BAT triggers return UNSUPPORTED_FEATURE.
  - Hardwired FQDN (6.1.3.5), hardwired https AIT URI (6.1.3.6),
    standard DNS SRV hbbtvopapps.org (6.1.3.7).
  - "_hbbtv-ait._tcp." SRV query, RFC 2782 priority/weight order and failover.
  - XML AIT Cache-Control + If-Modified-Since; OpApp params appended verbatim.
  - No broadband request without an operational connection (6.1.1).

XML AIT (6.1.5.1 table 7, 7.3.1):
  - Usage URN, 31-bit decimal version, OtherApp MIME, HTTP/CI transport checks.
  - MinimumApplicationVersion, icons, URLBase + location resolved via curl_url.
  - Secure parsing: NONET, no entities/DTD, DOCTYPE rejected, size bounded.

Package / install (6.1.6 - 6.1.9):
  - Platform selection policy; bilateral-agreement check on orgId.
  - Package GET with Content-Type check; 3 attempts, random 60-600 s retry.
  - Fail-closed platform decrypt (11.3.4.4) / verify (11.3.4.5) callbacks.
  - Extracted tree validation (7.4.2 names, 250-byte paths, no symlinks,
    size limit), index.html + opapp.aitx present, packaged AIT must match.
  - A/B slot commit with atomic metadata switch; first-time failure notify.

Update (6.2, A.2.2.2, 6.1.9.3, 7.1.2):
  - INTR_OPAPP_Update_Request(): immediate (foreground only) or deferred;
    latest request wins; no automatic re-attempt.
  - Discovery_RunForUpdate(): all operator methods, same org/app,
    different version; other method failures ignored on success.
  - opAppUpdateStatus codes: -3, -2, -1, 0..99, 100, 1xxx/2xxx/3xxx.
  - Relaunch with status=updateSuccessful / updateFailed (one-shot).
  - Old version kept until NotifyRestarted(); rollback on boot failure.

Infrastructure:
  - Init/DeInit with staged rollback; eventfd cancellation; busy guard.
  - Compile-time log levels and statistics; allocation leak tracking.
  - Stub layer: NIT, BAT, broadcast AIT, DSM-CC, CICAM, CI Plus AuxFS
    (capability query / diagnostics only, never in the IP path).
  - CMake (native + ARM toolchain file), unit and HTTPS integration tests.
  - docs/: spec analysis, compliance matrix, design and decision documents.

Verification:
  - 0 warnings (-Wall -Wextra -Wshadow -Wformat-security ...), x86-64 GCC.
  - 5092 unit checks + HTTPS integration test pass; Valgrind clean.
  - NOT done: ARM target build/test, real Freely servers/keys, certification.

Spec: ETSI TS 103 606 V1.2.1 (2024-03)
