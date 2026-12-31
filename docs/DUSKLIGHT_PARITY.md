# Dusklight parity: New 3DS

This is a source and feature-surface audit, not a claim that open PRs are merged or that every code path has been played. Baseline: the 3DS port at fc614866, [Dusklight v2.0.2](https://github.com/TwilitRealm/dusklight/tree/b245c6bef8b4a370afb2453104a585dd41c97676), and [Randomizer v1.0.5](https://github.com/TwilitRealm/dusklight-randomizer/tree/275ed8740969f9f418d187f3a333f558cd399874). Comparison includes PRs #31, #32, #34–86 and #88–92.

## Coverage and decisions

The [desktop settings declaration](https://github.com/TwilitRealm/dusklight/blob/b245c6bef8b4a370afb2453104a585dd41c97676/src/dusk/settings.h#L172-L359) has 146 persistent members (arrays counted once). 51 have named 3DS adaptations on the review branches under Source/include/helpers/options. The two additional review options, infinite Epona stamina (#72) and hit-stop control (#81), are not named members in that pinned declaration. Compare the port's [controls](GAME_DATA.md) and Source/platforms/3ds/runtime/player_options.hpp.

- **Native controls (8):** Aspect ratio, FPS, 30/60, stereo/mono, volume, aiming and C-stick inversion. See GAME_DATA.md; the available values differ.
- **Adapted, not one-to-one (13):** Console-selected language, touch transformation and map, interpolation at 60, shadow modes, shared sensitivity sliders, disc conversion and regional GCI cards. No desktop file picker or interchangeable render backends.
- **Not exposed: sound and image (23):** No matching user control. Rendering an effect is different from tuning or replacing it.
- **Not exposed: game, controls and tooling (31):** No equivalent desktop toggle, binding editor or service in the reviewed options. A fixed binding is not remapping.
- **Host or peripheral specific (20):** Window, mouse, desktop presence, controller LEDs and desktop launcher/update infrastructure.

Prioritize autosave with independent recovery tests, separate gyro axes and calibration, and accessible HUD sizing. Do not enable the desktop autosave call directly: Source/src/d/d_s_play.cpp excludes the 3DS, and a write must respect card ownership and the native save path. Do not count desktop-only blocks merely because they remain in Source/src.

## Systems outside persistent settings

| System | Coverage and gap |
| --- | --- |
| Renderer | Native PICA, stereo and two-screen companion. Not Aurora desktop backend selection, HQ texture replacement, graphics tuner or arbitrary internal resolutions. |
| Input and audio | New 3DS buttons, gyro, speaker and headphone paths. No desktop multi-controller assignment, mouse aim, Discord, LiveSplit or per-bus mixer UI. |
| Tools | Native diagnostics and frame reports are not the desktop console, editor, save manager, achievement backend, or transient terrain/collider and trigger overlays. Turbo, move-Link and state sharing are not interchangeable with the native input display. |
| Mod system | No desktop DLL loader, mod catalogue, drop installer or automatic mod updates. The optional randomizer is compiled from separate pinned inputs. |
| Disc and saves | GameCube PAL and USA revision 0 only. No Wii input. Check [game data](GAME_DATA.md) for language, conversion and save requirements. |
| Randomizer generation | #31 binds the solver, seed codec, hooks, progressive grants, messages and stages; #91 integrates generation. The editor reads the 83-rule schema, starting inventory, excluded checks and mixed pools. #88 adds profiles, #89 exchanges permalinks plus the spoiler preference. Not desktop plandomizer file management. |
| Randomizer play | #90 shows 623 flag-backed checks and 24 equipment milestones, including unshuffled checks. #92 previews resolved models using disc resources. Neither implies desktop replacement artwork, logic filtering or an entrance notebook. |
| Evidence | Review reports distinguish ARM builds, PAL emulator coverage and synthetic USA fixtures. Neither reachability search nor isolated room boots establish a completed playthrough or hardware compatibility. |

Desktop systems compared: src/dusk/ui, autosave.cpp, game_mode.cpp, livesplit.cpp, mod_loader.hpp, save_manager.cpp, texture_replacements.cpp and trigger_viewer.cpp. Randomizer sources: generator/data/settings_list.yaml, generator/logic, src/ui/rando_config.cpp, src/ui/tracker.cpp and src/session.cpp.

## Persistent control inventory

Review numbers identify candidate implementations, not exact platform equivalence.

| Group | Desktop field | New 3DS disposition |
| --- | --- | --- |
| Video | `enableFullscreen` | Host or peripheral specific |
| Video | `enableVsync` | Host or peripheral specific |
| Video | `lockAspectRatio` | Native controls |
| Video | `enableFpsOverlay` | Native controls |
| Video | `fpsOverlayCorner` | Not exposed: sound and image |
| Video | `maxFrameRate` | Native controls |
| Video | `rememberWindowSize` | Host or peripheral specific |
| Video | `lastWindowWidth` | Host or peripheral specific |
| Video | `lastWindowHeight` | Host or peripheral specific |
| Video | `uiScale` | Not exposed: sound and image |
| Audio | `outputMode` | Native controls |
| Audio | `masterVolume` | Native controls |
| Audio | `mainMusicVolume` | Not exposed: sound and image |
| Audio | `subMusicVolume` | Not exposed: sound and image |
| Audio | `soundEffectsVolume` | Not exposed: sound and image |
| Audio | `fanfareVolume` | Not exposed: sound and image |
| Audio | `enableReverb` | Not exposed: sound and image |
| Audio | `menuSounds` | Not exposed: sound and image |
| Game | `language` | Adapted, not one-to-one |
| Game | `enableQuickTransform` | Adapted, not one-to-one |
| Game | `hideTvSettingsScreen` | Not exposed: game, controls and tooling |
| Game | `biggerWallets` | Review #39 |
| Game | `noReturnRupees` | Review #40 |
| Game | `disableRupeeCutscenes` | Review #41 |
| Game | `fastTransitions` | Review #36 |
| Game | `noSwordRecoil` | Review #59 |
| Game | `damageMultiplier` | Review #64 |
| Game | `noHeartDrops` | Review #61 |
| Game | `instantDeath` | Review #62 |
| Game | `fastClimbing` | Review #44 |
| Game | `noMissClimbing` | Review #45 |
| Game | `fastTears` | Review #43 |
| Game | `no2ndFishForCat` | Review #42 |
| Game | `buttonFishing` | Review #50 |
| Game | `instantSaves` | Review #35 |
| Game | `instantText` | Review #34 |
| Game | `holdToMash` | Review #49 |
| Game | `sunsSong` | Review #82 |
| Game | `autoSave` | Not exposed: game, controls and tooling |
| Game | `enhancedMapMenus` | Adapted, not one-to-one |
| Game | `aimingReticle` | Review #51 |
| Game | `enableMirrorMode` | Not exposed: sound and image |
| Game | `minimalHUD` | Review #85 |
| Game | `hudScale` | Not exposed: sound and image |
| Game | `pauseOnFocusLost` | Host or peripheral specific |
| Game | `enableLinkDollRotation` | Not exposed: sound and image |
| Game | `enableAchievementToasts` | Not exposed: game, controls and tooling |
| Game | `enableControllerToasts` | Not exposed: game, controls and tooling |
| Game | `enableDiscordPresence` | Host or peripheral specific |
| Game | `menuScalingMode` | Not exposed: sound and image |
| Game | `bloomMode` | Not exposed: sound and image |
| Game | `bloomMultiplier` | Not exposed: sound and image |
| Game | `depthOfFieldMode` | Not exposed: sound and image |
| Game | `disableWaterRefraction` | Not exposed: sound and image |
| Game | `enableTextureReplacements` | Not exposed: sound and image |
| Game | `enableFrameInterpolation` | Adapted, not one-to-one |
| Game | `internalResolutionScale` | Not exposed: sound and image |
| Game | `shadowResolutionMultiplier` | Adapted, not one-to-one |
| Game | `resampler` | Not exposed: sound and image |
| Game | `enableMapBackground` | Not exposed: sound and image |
| Game | `disableCutscenePillarboxing` | Not exposed: sound and image |
| Game | `disableLetterboxing` | Not exposed: sound and image |
| Game | `enableHighQualityMinimapTextures` | Not exposed: sound and image |
| Game | `noLowHpSound` | Review #37 |
| Game | `midnasLamentNonStop` | Review #38 |
| Game | `enableGyroAim` | Native controls |
| Game | `enableGyroRollgoal` | Review #53 |
| Game | `gyroSensitivityX` | Adapted, not one-to-one |
| Game | `gyroSensitivityY` | Adapted, not one-to-one |
| Game | `gyroSensitivityRollgoal` | Not exposed: game, controls and tooling |
| Game | `gyroSmoothing` | Not exposed: game, controls and tooling |
| Game | `gyroDeadband` | Not exposed: game, controls and tooling |
| Game | `gyroInvertPitch` | Not exposed: game, controls and tooling |
| Game | `gyroInvertYaw` | Not exposed: game, controls and tooling |
| Game | `enableMouseCamera` | Host or peripheral specific |
| Game | `enableMouseAim` | Host or peripheral specific |
| Game | `mouseAimSensitivity` | Host or peripheral specific |
| Game | `mouseCameraSensitivity` | Host or peripheral specific |
| Game | `invertMouseY` | Host or peripheral specific |
| Game | `freeCamera` | Review #52 |
| Game | `enableTouchControls` | Adapted, not one-to-one |
| Game | `touchTargeting` | Not exposed: game, controls and tooling |
| Game | `enableMenuPointer` | Not exposed: game, controls and tooling |
| Game | `touchControlsLayout` | Not exposed: game, controls and tooling |
| Game | `invertCameraXAxis` | Native controls |
| Game | `invertCameraYAxis` | Native controls |
| Game | `invertFirstPersonXAxis` | Review #56 |
| Game | `invertFirstPersonYAxis` | Review #57 |
| Game | `invertAirSwimX` | Review #54 |
| Game | `invertAirSwimY` | Review #55 |
| Game | `freeCameraXSensitivity` | Adapted, not one-to-one |
| Game | `freeCameraYSensitivity` | Adapted, not one-to-one |
| Game | `touchCameraXSensitivity` | Not exposed: game, controls and tooling |
| Game | `touchCameraYSensitivity` | Not exposed: game, controls and tooling |
| Game | `debugFlyCam` | Not exposed: game, controls and tooling |
| Game | `debugFlyCamLockEvents` | Not exposed: game, controls and tooling |
| Game | `allowBackgroundInput` | Host or peripheral specific |
| Game | `enableLED` | Host or peripheral specific |
| Game | `swapDirectSelect` | Review #84 |
| Game | `infiniteHearts` | Review #65 |
| Game | `infiniteArrows` | Review #66 |
| Game | `infiniteSeeds` | Review #67 |
| Game | `infiniteBombs` | Review #68 |
| Game | `infiniteOil` | Review #69 |
| Game | `infiniteOxygen` | Review #70 |
| Game | `infiniteRupees` | Review #71 |
| Game | `enableIndefiniteItemDrops` | Review #77 |
| Game | `moonJump` | Review #83 |
| Game | `superClawshot` | Review #73 |
| Game | `alwaysGreatspin` | Review #74 |
| Game | `enableFastIronBoots` | Review #47 |
| Game | `canTransformAnywhere` | Review #75 |
| Game | `fastRoll` | Review #46 |
| Game | `fastSpinner` | Review #48 |
| Game | `armorRupeeDrain` | Review #78 |
| Game | `invincibleEnemies` | Review #76 |
| Game | `easyQuickSpin` | Review #60 |
| Game | `restoreWiiGlitches` | Review #63 |
| Game | `enableTurboKeybind` | Not exposed: game, controls and tooling |
| Game | `enableResetKeybind` | Not exposed: game, controls and tooling |
| Game | `speedrunMode` | Not exposed: game, controls and tooling |
| Game | `liveSplitEnabled` | Not exposed: game, controls and tooling |
| Game | `showSpeedrunRTATimer` | Review #79 |
| Game | `recordingMode` | Review #86 |
| Game | `removeQuestMapMarkers` | Review #58 |
| Game | `showInputViewer` | Review #80 |
| Game | `showInputViewerGyro` | Not exposed: game, controls and tooling |
| Game | `enableMoveLinkCombo` | Not exposed: game, controls and tooling |
| Game | `enableTeleportCombo` | Not exposed: game, controls and tooling |
| Game | `lastSelectedGameModeId` | Not exposed: game, controls and tooling |
| Backend | `isoPath` | Adapted, not one-to-one |
| Backend | `isoVerification` | Adapted, not one-to-one |
| Backend | `graphicsBackend` | Host or peripheral specific |
| Backend | `skipPreLaunchUI` | Host or peripheral specific |
| Backend | `showPipelineCompilation` | Host or peripheral specific |
| Backend | `wasPresetChosen` | Host or peripheral specific |
| Backend | `checkForUpdates` | Host or peripheral specific |
| Backend | `checkForModUpdates` | Host or peripheral specific |
| Backend | `cardFileType` | Adapted, not one-to-one |
| Backend | `enableAdvancedSettings` | Not exposed: game, controls and tooling |
| Bindings | `firstPersonCamera` | Not exposed: game, controls and tooling |
| Bindings | `callMidna` | Not exposed: game, controls and tooling |
| Bindings | `openMapScreen` | Not exposed: game, controls and tooling |
| Bindings | `toggleMinimap` | Not exposed: game, controls and tooling |
| Bindings | `openDusklightMenu` | Not exposed: game, controls and tooling |
| Bindings | `turboSpeedButton` | Not exposed: game, controls and tooling |
