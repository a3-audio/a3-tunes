# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.22)
project(a3-tunes VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE adds its optimisation flags only for Release; the 3D preview (an IEM
# decoder per block) glitches on an unoptimised build, so Release is the default.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ccache, when it is installed: every target created below (JUCE modules, the subprojects added with
# add_subdirectory, the tests) picks the launcher up from these variables. A tree that already sets
# its own launcher, or a machine without ccache, is left alone.
option(A3TUNES_CCACHE "Compile through ccache when it is found" ON)
if(A3TUNES_CCACHE)
  find_program(A3TUNES_CCACHE_PROGRAM ccache)
  if(A3TUNES_CCACHE_PROGRAM)
    foreach(lang C CXX)
      if(NOT CMAKE_${lang}_COMPILER_LAUNCHER)
        set(CMAKE_${lang}_COMPILER_LAUNCHER ${A3TUNES_CCACHE_PROGRAM})
      endif()
    endforeach()
  endif()
endif()

find_package(JUCE CONFIG REQUIRED)
find_package(GTest REQUIRED)

# The GUI (a3tunes-gui) shares the one JUCE module library with the CLI; OFF builds the CLI alone,
# without the GUI modules and their system libraries.
option(A3TUNES_GUI "Build the GUI a3tunes-gui and its tests" ON)

# One JUCE module library for the program; the format library and the analysis compile against it.
# juce_cryptography: SHA-256 of uploads and stems, the separation contract's checksums.
# Modules are PRIVATE: a juce:: target would hand its module .cpp files to every consumer.
add_library(a3tunes-juce STATIC)
target_link_libraries(a3tunes-juce
    PRIVATE juce::juce_core juce::juce_audio_basics juce::juce_audio_formats juce::juce_dsp juce::juce_cryptography
            juce::juce_recommended_config_flags)
target_compile_definitions(a3tunes-juce PUBLIC
    JUCE_STANDALONE_APPLICATION=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
if(A3TUNES_GUI)
    # juce_audio_processors, juce_gui_extra, juce_opengl and juce_osc: the IEM nodes of the 3D preview
    # (a3-library's a3-spatial) are plug-ins, compiled with their editors as a3-library compiles them.
    target_link_libraries(a3tunes-juce
        PRIVATE juce::juce_gui_basics juce::juce_graphics juce::juce_events juce::juce_audio_devices
                juce::juce_audio_processors juce::juce_gui_extra juce::juce_opengl juce::juce_osc)
    # Audio goes out through pipewire-jack (JUCE loads libjack at run time), never pipewire-pulse.
    # JUCE_MODAL_LOOPS_PERMITTED is IEM's global definition; it changes module code, so it has to be on
    # the library that compiles the modules (as in a3-library and StemDeck). Tunes' own dialogs stay async.
    target_compile_definitions(a3tunes-juce PUBLIC JUCE_JACK=1 JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
target_compile_definitions(a3tunes-juce INTERFACE $<TARGET_PROPERTY:a3tunes-juce,COMPILE_DEFINITIONS>)
target_include_directories(a3tunes-juce INTERFACE $<TARGET_PROPERTY:a3tunes-juce,INCLUDE_DIRECTORIES>)

# Submodules, added in this order so the analysis links our a3t-read instead of building its own.
foreach(sub a3-mkv-format a3-analysis)
    if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/${sub}/CMakeLists.txt)
        message(FATAL_ERROR "third_party/${sub} is not initialised: git submodule update --init third_party/${sub} (not --recursive)")
    endif()
endforeach()
set(A3T_LIBRARY_ONLY ON)
set(A3T_JUCE_TARGET a3tunes-juce)
add_subdirectory(third_party/a3-mkv-format a3-mkv-format EXCLUDE_FROM_ALL)

# The GUI's 3D preview plays the stems through a3-library's spatial engine (a3-spatial: DeckSpatial
# over the IEM nodes), so the GUI build adds the a3-library a3-analysis pins, on our JUCE, before
# a3-analysis: a3-analysis then shares its a3-spatial-law and a3-spatial-view (one copy of each in the
# program). That a3-library needs its IEM submodule and libjack's headers (pkg-config jack). The CLI
# alone does without: a3-analysis then compiles a3-library's gain laws itself (no IEM needed).
set(A3TUNES_LIBRARY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/a3-analysis/third_party/a3-library)
if(A3TUNES_GUI)
    if(NOT EXISTS ${A3TUNES_LIBRARY_DIR}/third_party/IEMPluginSuite/MultiEncoder/Source/PluginProcessor.cpp)
        message(FATAL_ERROR "third_party/a3-analysis/third_party/a3-library/third_party/IEMPluginSuite is not initialised (the GUI's 3D preview needs it; -DA3TUNES_GUI=OFF builds the CLI without)")
    endif()
    set(A3_LIBRARY_ONLY ON)
    set(A3_LIBRARY_JUCE_TARGET a3tunes-juce)
    add_subdirectory(${A3TUNES_LIBRARY_DIR} a3-library EXCLUDE_FROM_ALL)
endif()

# Without a3-library added above, a3-analysis compiles a3-library's gain laws itself, so that
# submodule must be present (its own IEM submodule is not needed).
set(A3_ANALYSIS_ONLY ON)
# The event editor's widgets (a3-analysis-ui: EventPanel, directionsAt) with the GUI only.
set(A3_ANALYSIS_GUI ${A3TUNES_GUI})
set(A3_ANALYSIS_JUCE_TARGET a3tunes-juce)
add_subdirectory(third_party/a3-analysis a3-analysis EXCLUDE_FROM_ALL)

# The GUI plays through two decks of the deck engine a3-deck (StemDeck's player, key lock, spatial
# ports and host as a library), the submodule third_party/a3-deck; A3TUNES_DECK_DIR names another
# checkout of it. It needs a3-library's a3-spatial and a3-analysis (added above, on our JUCE) and
# Rubber Band (pkg-config rubberband, librubberband-dev) for the key lock.
if(A3TUNES_GUI)
    set(A3TUNES_DECK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/a3-deck
        CACHE PATH "The deck engine a3-deck (default: the submodule third_party/a3-deck)")
    if(NOT EXISTS ${A3TUNES_DECK_DIR}/CMakeLists.txt OR NOT EXISTS ${A3TUNES_DECK_DIR}/DeckHost.h)
        message(FATAL_ERROR "The deck engine a3-deck is not at '${A3TUNES_DECK_DIR}': git submodule update --init third_party/a3-deck")
    endif()
    set(A3_DECK_JUCE_TARGET a3tunes-juce)
    add_subdirectory(${A3TUNES_DECK_DIR} a3-deck EXCLUDE_FROM_ALL)
endif()

# Waveform peaks from audio files and from an .a3mkv's own tracks: read-only, shared by the CLI and
# the GUI, so the GUI computes a missing waveform with add-waveform's code and links no writer.
add_library(a3tunes-waveform STATIC src/InputAudio.cpp src/WaveformPeaks.cpp src/A3mkvWaveform.cpp)
target_include_directories(a3tunes-waveform PUBLIC src)
target_link_libraries(a3tunes-waveform PUBLIC a3tunes-juce a3t-read)

# The separation service is reached over HTTPS through libcurl's own handle (Plan 13.6 D: JUCE's
# curl backend exposes no handle, so JUCE_USE_CURL stays 0). Only this library links curl.
find_package(PkgConfig REQUIRED)
pkg_check_modules(A3TUNES_CURL IMPORTED_TARGET libcurl)
if(NOT A3TUNES_CURL_FOUND)
    message(FATAL_ERROR "libcurl not found by pkg-config: install libcurl4-openssl-dev (A3 Tunes talks HTTPS to the separation service through it)")
endif()
add_library(a3tunes-http STATIC src/HttpTransport.cpp src/CurlHttpTransport.cpp)
target_include_directories(a3tunes-http PUBLIC src)
target_link_libraries(a3tunes-http PRIVATE PkgConfig::A3TUNES_CURL)

# The separation service's client (Plan 13.6 D: token, client, cost) is part of core: prepare
# separates through it, and it builds on core's own types (Separator.h's job and result, the
# owner-only files). So every program linking core links libcurl through a3tunes-http.
add_library(a3tunes-core STATIC src/Options.cpp src/OwnerOnlyFile.cpp src/ModalToken.cpp src/TokenCommand.cpp src/ToolRunner.cpp src/Separator.cpp
    src/InputTags.cpp src/AddWaveform.cpp src/EnrichLibrary.cpp src/AddSections.cpp src/Rephase.cpp src/EventsBatch.cpp src/EventsStats.cpp src/Analysis.cpp src/PreparedEvents.cpp src/Prepare.cpp
    src/Enrichment.cpp src/DiscogsToken.cpp src/SeparationToken.cpp src/SeparationCost.cpp src/SeparationService.cpp src/SeparationServer.cpp src/ServerCommand.cpp
    src/OneUpload.cpp src/AnalyzeResult.cpp src/AnalyzeStore.cpp src/AnalyzeCommand.cpp src/EventRulesV5.cpp src/AnalyzeCues.cpp src/AnalyzeFinish.cpp
    src/AnalyzeKey.cpp src/AnalyzeOnGrid.cpp src/CueRoles.cpp src/ColourDifference.cpp src/EnrichSet.cpp src/ui/Tags.cpp
    src/SetWrite.cpp src/FoldSidecar.cpp src/LevelsInFile.cpp src/FoldLevels.cpp src/NewA3mkv.cpp)
target_include_directories(a3tunes-core PUBLIC src)
target_link_libraries(a3tunes-core PUBLIC a3tunes-juce a3tunes-waveform a3tunes-http a3t a3-analysis)

add_executable(a3tunes src/Main.cpp)
target_link_libraries(a3tunes PRIVATE a3tunes-core a3t-read)
# Fallback place of tools/setup-separator-venv.sh while a3tunes runs from its build tree; a package
# build turns it off, so an installed binary never looks into the tree it was built from.
option(A3TUNES_SOURCE_TOOLS "Let a3tunes fall back to this source tree's tools/ (dev builds)" ON)
if(A3TUNES_SOURCE_TOOLS)
    target_compile_definitions(a3tunes PRIVATE A3TUNES_SOURCE_TOOLS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tools")
endif()

# The window's tab model: pure C++ (no JUCE), so the CLI's runner tests it and it can move to a3-library.
add_library(a3tunes-tabs STATIC src/ui/TabModel.cpp)
target_include_directories(a3tunes-tabs PUBLIC src)

# The STEM and GRID pages' models (TrackEdit, BeatGridEdit): pure on a3t's model, so the CLI's runner tests them.
add_library(a3tunes-edits STATIC src/ui/BeatGridEdit.cpp src/ui/TrackEdit.cpp src/ui/LookupTake.cpp src/ui/TagEdits.cpp)
target_include_directories(a3tunes-edits PUBLIC src)
target_link_libraries(a3tunes-edits PUBLIC a3t-read a3tunes-core)

enable_testing()
add_executable(a3tunes-tests third_party/a3-mkv-format/a3t/tests/TestCacheDir.cpp tests/OptionsTest.cpp tests/TabModelTest.cpp tests/TagsTest.cpp tests/TagEditsTest.cpp tests/BeatGridEditTest.cpp tests/TrackEditTest.cpp tests/AnalysisSmokeTest.cpp tests/ModalTokenTest.cpp tests/ToolRunnerTest.cpp tests/SeparatorTest.cpp
    tests/WaveformPeaksTest.cpp tests/AddWaveformTest.cpp tests/EnrichLibraryTest.cpp tests/AddSectionsTest.cpp tests/RephaseTest.cpp tests/AnalysisTest.cpp tests/PreparedEventsTest.cpp tests/InputTagsTest.cpp tests/PrepareTest.cpp tests/EventsBatchTest.cpp tests/EventsStatsTest.cpp tests/EndToEndTest.cpp
    tests/HttpTransportTest.cpp tests/FakeSeparationServer.cpp tests/TlsTestServer.cpp
    tests/SeparationTokenTest.cpp tests/SeparationCostTest.cpp tests/SeparationServiceTest.cpp tests/SeparationClientTest.cpp
    tests/EnrichmentTest.cpp tests/DiscogsTokenTest.cpp tests/LookupTakeTest.cpp tests/SeparationSocketTest.cpp tests/SimSeparationService.cpp tests/SeparationServerTest.cpp
    tests/AnalyzeResultTest.cpp tests/AnalyzeClientTest.cpp tests/AnalyzeCommandTest.cpp tests/EventRulesV5Test.cpp tests/AnalyzeCuesTest.cpp
    tests/AnalyzeOnGridTest.cpp tests/CueRolesTest.cpp tests/EnrichSetTest.cpp tests/AnalyzeKeyTest.cpp tests/FoldSidecarTest.cpp tests/LevelsInFileTest.cpp tests/NewA3mkvTest.cpp)
target_include_directories(a3tunes-tests PRIVATE tests)
target_link_libraries(a3tunes-tests PRIVATE a3tunes-core a3tunes-tabs a3tunes-edits a3-analysis a3t-read GTest::gtest_main)
target_compile_definitions(a3tunes-tests PRIVATE A3T_FAKE_TOOLS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fake-tools"
    A3TUNES_PATH="$<TARGET_FILE:a3tunes>"
    A3TUNES_TEST_DISK_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    A3TUNES_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
# The dry-run contract test runs the program itself.
add_dependencies(a3tunes-tests a3tunes)
add_test(NAME a3tunes-tests COMMAND a3tunes-tests)

if(A3TUNES_GUI)
    add_library(a3tunes-ui STATIC src/ui/GuiOptions.cpp src/ui/MainWindow.cpp src/ui/LoadedTrack.cpp src/ui/HandoverLevels.cpp
        src/ui/StripModel.cpp src/ui/WaveformStrip.cpp src/ui/TrackAudio.cpp src/ui/PlaybackEngine.cpp
        src/ui/LibraryIndex.cpp src/ui/LibraryColumns.cpp src/ui/LibraryList.cpp src/ui/TagChip.cpp src/ui/TagFilterPanel.cpp src/ui/TagsPage.cpp src/ui/HoldKey.cpp src/ui/OnScreenKeyboard.cpp src/ui/TagEditor.cpp src/ui/EditorSession.cpp src/ui/TransportBar.cpp
        src/ui/SaveEvents.cpp src/ui/SpatialPreview.cpp src/ui/ShotKeys.cpp src/ui/DroppedFile.cpp
        src/ui/Settings.cpp src/ui/HeadphoneEq.cpp src/ui/SettingsWindow.cpp src/ui/SeparationSettings.cpp src/ui/DropDecision.cpp
        src/ui/OriginalOnlyBar.cpp src/ui/LibraryPlacement.cpp src/ui/SeparationQueue.cpp src/ui/AnalyzeJob.cpp
        src/ui/SpeakerLayouts.cpp src/ui/SpeakerDecoder.cpp src/ui/ZoneOutputs.cpp src/ui/ZoneClients.cpp src/ui/ZoneRender.cpp
        src/ui/ZoneChapter.cpp src/ui/PhonesEq.cpp
        src/ui/LengthTile.cpp
        src/ui/LayoutEditor.cpp src/ui/TabBar.cpp src/ui/TrackPageBar.cpp src/ui/StemPage.cpp src/ui/GridView.cpp src/ui/GridPage.cpp src/ui/CuePage.cpp src/ui/TrackPages.cpp src/ui/GearKey.cpp src/ui/PhonesKey.cpp src/ui/LibraryDivider.cpp src/ui/DeckSets.cpp src/ui/DeckEngine.cpp src/ui/DeckTransport.cpp src/ui/DeckHeader.cpp
        src/ui/HotCues.cpp src/ui/LoopModel.cpp src/ui/LoopBand.cpp src/ui/HotCuePads.cpp src/ui/Mixer.cpp src/ui/MixerPanel.cpp src/ui/DeskMeter.cpp src/ui/VolumeTile.cpp src/ui/ModeSwitch.cpp src/ui/DeskLook.cpp src/ui/OutputLevels.cpp src/ui/AudioBlock.cpp src/ui/DualView.cpp src/ui/SphereBlobs.cpp src/ui/DeckDome.cpp src/ui/DeckOverview.cpp src/ui/CueFlag.cpp
        src/ui/DeckLoads.cpp src/ui/PlayLayoutSwitch.cpp src/ui/StemLanes.cpp src/ui/ShiftKey.cpp src/ui/Quantize.cpp src/ui/QuantizeKeys.cpp src/ui/EditPage.cpp src/ui/LibraryNeighbour.cpp src/ui/ShotSettings.cpp src/ui/EditFlow.cpp src/ui/EventDrag.cpp src/ui/EventTile.cpp src/ui/StartTile.cpp src/ui/NextTile.cpp src/ui/ShotDefaults.cpp src/ui/TempoModel.cpp src/ui/DeckTempoRow.cpp src/ui/SyncFollower.cpp src/ui/DeckSync.cpp src/ui/MasterState.cpp src/ui/TunesAutoDj.cpp)
    target_include_directories(a3tunes-ui PUBLIC src)
    target_sources(a3tunes-ui PRIVATE src/ui/WidthTile.cpp src/ui/WidthPair.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/ShotStart.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/KeyFace.cpp src/ui/Surface.cpp src/ui/TunesLook.cpp src/ui/TunesLookControls.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/ListRow.cpp src/ui/RowHover.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/InvertedCopy.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/DeckCommands.cpp src/ui/DeckLamps.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/JumpTile.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/DeckTime.cpp src/ui/DecksChapter.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/AmbisonicChapter.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/DropPlan.cpp)
    target_sources(a3tunes-ui PRIVATE src/ui/NewA3mkvJob.cpp src/ui/NewA3mkvDialog.cpp)
    # a3-analysis: the event editing core (EventDocument, PathRecorder, SphereRec) and the editor's panel
    # (a3-analysis-ui); a3t: the writer, for saving the events (SaveEvents); a3-library: the sphere views
    # (a3-spatial-view) and the 3D preview's engine (a3-spatial).
    # The speaker output (15.4b) reads Core's layouts and decodes them with a3-library's zone reader and
    # decoder (a3-iem, through a3-spatial); it plays on JACK ports of its own (15.4c) through a3-library's
    # JackOutput (a3-jack-output, StemDeck's client; it links libjack, which pipewire-jack provides).
    # The layout editor (15.4d) hosts IEM's AllRADecoder editor (a3::AllRadDesigner, in a3-iem, which
    # a3-library already compiles for the zone files): no target and no dependency of its own.
    # The phones' headphone curve (PhonesEq) convolves IEM BinauralDecoder's EQ responses, the binary data
    # a3-library already builds for its BinauralDecoder node (a3-iem-BinauralEQs, EQData.h).
    # The desk (Mixer) is Core's channel DSP from a3-library's a3-strip (DeckStrip, ChannelStrip, the laws).
    # a3tunes-core: prepare's limits (DroppedFile), the token's store and the model sets (Settings);
    # through it libcurl, which the GUI's separation (13.6h, 15.3) talks over.
    target_link_libraries(a3tunes-ui PUBLIC a3tunes-juce a3tunes-waveform a3tunes-core a3tunes-tabs a3tunes-edits a3-analysis a3-analysis-ui
        a3t-read a3t a3-spatial-view a3-spatial a3-jack-output a3-deck a3-strip a3-iem-BinauralEQs)

    add_executable(a3tunes-gui src/gui/GuiMain.cpp)
    target_link_libraries(a3tunes-gui PRIVATE a3tunes-ui)

    # Components need a display: test.sh points DISPLAY at the Xvfb when none is set.
    add_executable(a3tunes-gui-tests third_party/a3-mkv-format/a3t/tests/TestCacheDir.cpp tests/ui/UiTestMain.cpp tests/ui/DocPicturesTest.cpp tests/ui/GuiOptionsTest.cpp tests/ui/MainWindowTest.cpp
        tests/ui/LoadedTrackTest.cpp
        tests/ui/StripModelTest.cpp tests/ui/WaveformStripTest.cpp
        tests/ui/TrackAudioTest.cpp tests/ui/PlaybackEngineTest.cpp
        tests/ui/LibraryIndexTest.cpp tests/ui/LibraryColumnsTest.cpp tests/ui/LibraryListTest.cpp tests/ui/TagsPageTest.cpp tests/ui/TagEditorTest.cpp
        tests/ui/EditorSessionTest.cpp tests/ui/TransportBarTest.cpp tests/ui/MainWindowFlowTest.cpp
        tests/ui/EditorStyleFromPaletteTest.cpp
        tests/ui/SphereRecTest.cpp tests/ui/SaveEventsTest.cpp tests/ui/SaveTrackEditTest.cpp tests/ui/StemPageTest.cpp tests/ui/GridPageTest.cpp tests/ui/TrackPagesTest.cpp tests/ui/SidecarFoldTest.cpp
        tests/ui/AllocationCounter.cpp tests/ui/SpatialPreviewTest.cpp tests/ui/ShotKeysTest.cpp
        tests/ui/DroppedFileTest.cpp tests/ui/SettingsTest.cpp tests/ui/HeadphoneEqTest.cpp tests/ui/SettingsWindowTest.cpp
        tests/ui/DropDecisionTest.cpp tests/ui/DropTest.cpp tests/ui/SeparationSettingsTest.cpp
        tests/ui/LibraryPlacementTest.cpp tests/ui/SeparationQueueTest.cpp tests/ui/OriginalOnlyBarTest.cpp
        tests/ui/GuiSeparationTest.cpp tests/ui/GuiAnalyzeTest.cpp tests/SimSeparationService.cpp tests/FakeSeparationServer.cpp
        tests/ui/SpeakerLayoutsTest.cpp tests/ui/SpeakerDecoderTest.cpp tests/ui/SpeakerPreviewTest.cpp
        tests/ui/ZoneOutputsTest.cpp tests/ui/ZoneClientsTest.cpp tests/ui/ZoneRenderTest.cpp tests/ui/ZoneChapterTest.cpp
        tests/ui/PhonesEqTest.cpp tests/ui/LayoutEditorTest.cpp
        tests/ui/TabBarTest.cpp tests/ui/DeckLinkTest.cpp tests/ui/DeckSetsTest.cpp tests/ui/DeckEngineTest.cpp tests/ui/DeckTransportTest.cpp tests/ui/DeckEditorTest.cpp
        tests/ui/DeckHeaderTest.cpp tests/ui/TwoDecksFlowTest.cpp
        tests/ui/HotCuesTest.cpp tests/ui/LoopModelTest.cpp tests/ui/LoopFlowTest.cpp tests/ui/PlayheadCueTest.cpp tests/ui/CuePageTest.cpp tests/ui/HotCuePadsTest.cpp tests/ui/HotCuesFlowTest.cpp
        tests/ui/MixerTest.cpp tests/ui/MixerPanelTest.cpp tests/ui/PhonesKeyTest.cpp tests/ui/DeskMeterTest.cpp tests/ui/VolumeTileTest.cpp tests/ui/MeterHoldTest.cpp tests/ui/OutputLevelsTest.cpp tests/ui/AudioBlockTest.cpp tests/ui/DualViewTest.cpp tests/ui/SphereBlobsTest.cpp tests/ui/DeckOverviewTest.cpp tests/ui/CueFlagTest.cpp
        tests/ui/EditorEventsTest.cpp tests/ui/DeckLoadsTest.cpp tests/ui/PlayBrowserTest.cpp tests/ui/LibraryDividerTest.cpp tests/ui/StemLanesTest.cpp tests/ui/TempoModelTest.cpp tests/ui/DeckTempoRowTest.cpp tests/ui/TempoFlowTest.cpp tests/ui/SyncFollowerTest.cpp tests/ui/DeckSyncTest.cpp tests/ui/MasterStateTest.cpp tests/ui/TunesAutoDjTest.cpp tests/ui/AutoDjFlowTest.cpp tests/ui/ShiftStateTest.cpp tests/ui/ShiftKeyTest.cpp tests/ui/QuantizeTest.cpp tests/ui/QuantizeKeysTest.cpp tests/ui/EditPageTest.cpp tests/ui/LibraryNeighbourTest.cpp tests/ui/ShotDefaultsTest.cpp tests/ui/EditFlowTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/WorkflowTilesTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/EventDragTest.cpp tests/ui/EventHandlesTest.cpp tests/ui/EventHandlesFlowTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/ShotSettingsTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/DeckCommandsTest.cpp tests/ui/CuePlayFlowTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/PitchBendTest.cpp tests/ui/PitchBendFlowTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/BeatJumpTest.cpp tests/ui/JumpTileTest.cpp tests/ui/BeatJumpFlowTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/DeckTimeTest.cpp tests/ui/EndWarningFlowTest.cpp tests/ui/LoadLockTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/WidthTileTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/TailMemoryTest.cpp tests/ui/DeckDomeTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/ShotStartTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/InvertedCopyTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/ListRowTest.cpp tests/ui/ListSelectorTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/DropPlanTest.cpp tests/ui/GuiDropFolderTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/NewA3mkvDialogTest.cpp tests/ui/DeskKnobTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/AmbisonicOrderTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/SelfPaintedKeysTest.cpp)
    target_sources(a3tunes-gui-tests PRIVATE tests/ui/PaletteTest.cpp tests/ui/KeyFaceTest.cpp tests/ui/SurfaceTest.cpp tests/ui/TunesLookTest.cpp tests/ui/TunesLookControlsTest.cpp tests/ui/TunesLookPagesTest.cpp)
    # PrivateJackServer.h (a private jackd for the JACK client's tests) from a3-library's tests, last,
    # so none of its other headers stands in for one of ours.
    target_include_directories(a3tunes-gui-tests PRIVATE tests/ui tests)
    target_include_directories(a3tunes-gui-tests AFTER PRIVATE ${A3TUNES_LIBRARY_DIR}/tests)
    target_compile_definitions(a3tunes-gui-tests PRIVATE A3TUNES_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    # libavformat (already needed by a3t) lets the save test compare the audio packets themselves.
    target_link_libraries(a3tunes-gui-tests PRIVATE a3tunes-ui a3t GTest::gtest avformat avcodec avutil)
    add_test(NAME a3tunes-gui-tests COMMAND a3tunes-gui-tests)
endif()
