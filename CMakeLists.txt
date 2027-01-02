cmake_minimum_required(VERSION 3.21)
project(FurCAM VERSION 0.121.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network Qml)

# Clipper2: 2D poligon ofset ve kesişim (cep, kontur, kaba işleme)
include(FetchContent)
set(CLIPPER2_UTILS OFF CACHE BOOL "" FORCE)
set(CLIPPER2_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CLIPPER2_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(Clipper2
  GIT_REPOSITORY https://github.com/AngusJohnson/Clipper2.git
  GIT_TAG Clipper2_1.5.4
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR CPP)
FetchContent_MakeAvailable(Clipper2)

# Manifold: katı çıkarma (torna simülasyonunda C ekseni frezenin kaldırdığı hacim)
set(MANIFOLD_CROSS_SECTION OFF CACHE BOOL "" FORCE)
set(MANIFOLD_TEST OFF CACHE BOOL "" FORCE)
set(MANIFOLD_PAR OFF CACHE BOOL "" FORCE)
FetchContent_Declare(manifold
  GIT_REPOSITORY https://github.com/elalish/manifold.git
  GIT_TAG v3.5.5
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(manifold)

if(MSVC)
  add_compile_options(/utf-8 /W3)
else()
  add_compile_options(-Wall -Wextra)
endif()

# Çekirdek: arayüzden bağımsız geometri ve veri kodu (testlerde de kullanılır)
add_library(furcamcore STATIC
  src/Mesh.cpp
  src/Stock.cpp
  src/StockBody.cpp
  src/PartLayout.cpp
  src/Tool.cpp
  src/TestParts.cpp
  src/Geometry2D.cpp
  src/HeightMap.cpp
  src/Material.cpp
  src/Operations.cpp
  src/PostM80.cpp
  src/PostTemplate.cpp
  src/Trial.cpp
  src/JobArchive.cpp
  src/ZipFile.cpp
  src/NcReader.cpp
  src/NcTrack.cpp
  src/NcTrack.h
  src/PathFit.cpp
  src/Simulation.cpp
  src/RotarySim.cpp
  src/SimSurface.cpp
  src/RotaryPocket.cpp
  src/RotaryContact.cpp
  src/ToolMesh.cpp
  src/MeshBuild.cpp
  src/MeshBuild.h
  src/MachineParts.cpp
  src/MachineModel.cpp
  src/MachineModel.h
  src/MachineBody.cpp
  src/MachineBody.h
  src/MillMachine.h
  src/ProjectIO.cpp
  src/CadImport.cpp
  src/CadImport.h
  src/Snap.cpp
  src/Measure.cpp
  src/UpdateInfo.cpp
  src/ToolLife.cpp
  src/Costing.cpp
  src/NcDiff.cpp
  src/Sketch.cpp
  src/Sketch.h
  src/DraftCheck.cpp
  src/MoldParts.cpp
  src/DraftCheck.h
  src/SolidModel.cpp
  src/TechDraw.cpp
  src/TechDraw.h
  src/SolidModel.h
  src/Adaptive.cpp
  src/Checks.cpp
  src/Features.cpp
  src/Strategies.cpp
  src/Undercut.cpp
  src/PathEdit.cpp src/HoldingTabs.cpp src/ToolFromModel.cpp src/LatheSpecial.cpp
  src/Roughing.cpp
  src/PathOptions.cpp
  src/PathTransform.cpp
  src/WireEdm.cpp
  src/WireDbFind.cpp
  src/WireDbFind.h
  src/WireClamp.cpp
  src/WireProgram.cpp
  src/WireSim.cpp
  src/WireSimNc.cpp
  src/WireStep.cpp
  src/StrategyRules.cpp
  src/ImageRelief.cpp
  src/ImageRelief.h
  src/LeadLink.cpp
  src/RoughExtras.cpp
  src/Facing.cpp
  src/Lathe.cpp
  src/LatheMill.cpp
  src/LathePost.cpp
  src/Lathe3D.cpp
  src/LatheMilled.cpp
  src/LatheFeatures.cpp
  src/LatheStrategy.cpp
  src/LatheStrategy.h
  src/LatheProject.cpp
  src/OpMemory.cpp
  src/SafeFile.cpp
  src/Backup.cpp
  src/FeatureMatch.cpp
  src/SurfaceSelect.cpp
  src/OpMemory.h
  src/OpMemoryMill.h
  src/OpMemoryLathe.h
  src/Thumbnail.cpp
  src/Thumbnail.h
  src/LatheProject.h
  src/DwgImport.cpp
  src/DwgImport.h
  src/Lathe.h
  src/Roughing.h
  src/Strategies.h
  src/Mesh.h
  src/Parallel.h
  src/Stock.h
  src/Tool.h
  src/TestParts.h
)
target_include_directories(furcamcore PUBLIC src)
target_link_libraries(furcamcore PUBLIC Qt6::Core Qt6::Gui Clipper2)
target_link_libraries(furcamcore PRIVATE manifold)

# STEP / IGES okuma: OpenCASCADE (Windows'ta vcpkg, Linux'ta libocct-*-dev). Yoksa yalnız STL/DXF açılır.
option(FURCAM_WITH_OCCT "STEP/IGES okuma için OpenCASCADE kullan" ON)
if(FURCAM_WITH_OCCT)
  find_package(OpenCASCADE CONFIG QUIET)
endif()
if(OpenCASCADE_FOUND)
  if(TARGET TKDESTEP)   # OCCT 7.8 ve sonrası
    set(FURCAM_OCCT_LIBS TKDESTEP TKDEIGES TKXSBase TKHLR TKFillet TKOffset TKBool TKShHealing TKMesh TKBO TKPrim TKTopAlgo TKGeomAlgo TKGeomBase TKBRep TKG3d TKMath TKernel)
  else()
    set(FURCAM_OCCT_LIBS TKSTEP TKIGES TKXSBase TKHLR TKFillet TKOffset TKBool TKShHealing TKMesh TKBO TKPrim TKTopAlgo TKGeomAlgo TKGeomBase TKBRep TKG3d TKMath TKernel)
  endif()
  target_link_libraries(furcamcore PUBLIC ${FURCAM_OCCT_LIBS})
  target_include_directories(furcamcore PRIVATE ${OpenCASCADE_INCLUDE_DIR})
  target_compile_definitions(furcamcore PUBLIC FURCAM_HAVE_OCCT)
  message(STATUS "STEP/IGES: OpenCASCADE ${OpenCASCADE_VERSION}")
else()
  message(WARNING "OpenCASCADE bulunamadı: STEP/IGES açma kapalı")
endif()

# Arayüz kodu: programlar (FurCam, Freze, Torna, Tel Erozyon) bunu paylaşır
add_library(furcamui STATIC
  src/OpDialogBase.h
  src/OpDialogFactory.cpp
  src/EcDialog.cpp
  src/EcDialog.h
  src/FacingDialog.cpp
  src/FacingDialog.h
  src/RoughDialog.cpp
  src/EcSub.cpp
  src/FloorDialog.cpp
  src/FloorDialog.h
  src/SlotDialog.cpp
  src/WireContour.cpp
  src/WireContour.h
  src/WirePick.cpp
  src/WirePick.h
  src/WireDialog.cpp
  src/WireDialog.h
  src/StrategyDialog.cpp
  src/StrategyDialog.h
  src/MainWindowStrategy.cpp
  src/MainWindowTools.cpp
  src/MainWindowFixture.cpp
  src/PartLayoutDialog.cpp
  src/FixtureDialog.cpp
  src/MainWindowExtras.cpp
  src/LatheExtras.cpp
  src/LatheAutoDialog.cpp
  src/LatheAutoDialog.h
  src/OpMemoryDialogs.cpp
  src/OpMemoryDialogs.h
  src/SetupSheet.cpp
  src/SetupSheet.h
  src/ToolNumberDialog.cpp
  src/ToolNumberDialog.h
  src/SlotDialog.h
  src/ChamferDialog.cpp
  src/ChamferDialog.h
  src/EngraveDialog.cpp
  src/EngraveDialog.h
  src/ParallelDialog.cpp
  src/ParallelDialog.h
  src/ScallopDialog.cpp
  src/ScallopDialog.h
  src/DrillDialog.cpp
  src/DrillDialog.h
  src/EcSub.h
  src/ZLevelDialog.cpp
  src/ZLevelDialog.h
  src/RotaryDialog.cpp
  src/UndercutDialog.cpp
  src/Updater.cpp
  src/PathEditDialog.cpp
  src/RotaryDialog.h
  src/RoughDialog.h
  src/CrashGuard.cpp
  src/CrashGuard.h
  src/MainWindow.cpp
  src/MainWindowSetup.cpp
  src/MainWindowRibbon.cpp
  src/MainWindowSim.cpp
  src/MainWindowStage.cpp
  src/MillSim.h
  src/MainWindowProject.cpp
  src/MainWindowModel.cpp
  src/MainWindowRevise.cpp
  src/MainWindowFaces.cpp
  src/MainWindowBackground.cpp
  src/PostTemplateDialog.cpp
  src/TrialDialog.cpp
  src/DxfNotice.cpp
  src/JobArchiveDialog.cpp
  src/BugReport.cpp
  src/Guide.cpp
  src/FaceBar.cpp
  src/CycleTime.cpp
  src/MainWindowSave.cpp
  src/MainWindowRelief.cpp
  src/MainWindowEdit.cpp
  src/MainWindowPanels.cpp
  src/PhotoReliefDialog.cpp
  src/PhotoReliefDialog.h
  src/Art.cpp
  src/Art.h
  src/OpListDelegate.cpp
  src/OpListDelegate.h
  src/ViewCard.cpp
  src/OpShell.cpp
  src/OpForm.cpp
  src/OpForm.h
  src/OpShell.h
  src/ViewCard.h
  src/DialogCheck.cpp
  src/DialogUndo.cpp
  src/DialogUndo.h
  src/DialogCheck.h
  src/MachineControl.cpp
  src/MachineControl.h
  src/MachineStage.cpp
  src/MachineStage.h
  src/SimUi.cpp
  src/SimUi.h
  src/NcPanel.cpp
  src/NcPanel.h
  src/NcCheckDialog.cpp
  src/NcSaveCheck.cpp
  src/BackupMenu.cpp
  src/NcCompareDialog.cpp
  src/WireSimDialog.cpp
  src/WireStage.cpp
  src/WireGauges.cpp
  src/WireResumeDialog.cpp src/WireResumeDialog.h
  src/CostDialog.cpp
  src/ToolLifeDialog.cpp
  src/NcCheckDialog.h
  src/FixtureDialog.h
  src/Ribbon.cpp
  src/Ribbon.h
  src/RibbonIcons.cpp
  src/RibbonIcons.h
  src/Theme.cpp
  src/Theme.h
  src/FeatureDialogs.cpp
  src/FeatureDialogs.h
  src/Pictograms.cpp
  src/Pictograms.h
  src/Viewer.cpp
  src/ModelView.cpp
  src/ModelView.h
  src/ModelCheck.cpp
  src/TechDrawDialog.cpp
  src/TechDrawDialog.h
  src/ModelShell.cpp
  src/ModelWorkspace.cpp
  src/ModelWorkspace.h
  src/ToolLibraryDialog.cpp
  src/ToolEditDialog.cpp
  src/ToolEditDialog.h
  src/ToolPictures.cpp
  src/ToolPictures.h
  src/OperationDialog.cpp
  src/OpPictures.cpp
  src/OpPictures.h
  src/LatheWorkspace.cpp
  src/LatheStage.cpp
  src/LatheSim.h
  src/LatheWorkspace.h
  src/LatheDialogs.cpp
  src/LatheDialogs.h
  src/LatheToolStore.cpp
  src/LatheFeatureDialog.cpp
  src/TornaWindow.cpp
  src/TornaWindow.h
  src/TelWindow.cpp
  src/TelWindow.h
  src/Launcher.cpp
  src/Launcher.h
  src/RecentFiles.h
  src/ProjectGuard.cpp
  src/ProjectGuard.h
  src/MainWindow.h
  src/Viewer.h
  src/ToolLibraryDialog.h
  src/OperationDialog.h
)
target_link_libraries(furcamui PUBLIC furcamcore Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Network Qt6::Qml)
target_compile_definitions(furcamui PUBLIC FURCAM_VERSION="${PROJECT_VERSION}")
if(WIN32)
  target_link_libraries(furcamui PUBLIC dbghelp)  # CrashGuard
endif()

# Programlar: tek kurulum hepsini kurar (installer/FurCAM.iss)
add_executable(FurCamFreze WIN32 src/main.cpp resources/furcam.qrc resources/kaplama.qrc resources/tezgah-freze.qrc)
add_executable(FurCamTorna WIN32 src/TornaMain.cpp resources/furcam.qrc resources/kaplama.qrc resources/tezgah-torna.qrc)
add_executable(FurCamTel WIN32 src/TelMain.cpp resources/furcam.qrc resources/kaplama.qrc resources/tezgah-tel.qrc)
# Gömülü koşul tablosu: dosya varsa programa girer. Depo ve sürümler herkese açıkken dosya depoya KONMAZ (.gitignore).
if(EXISTS ${CMAKE_SOURCE_DIR}/resources/ozel/tel-kosul-sodick.csv)
  qt_add_resources(FurCamTel ozel PREFIX /ozel BASE resources/ozel FILES resources/ozel/tel-kosul-sodick.csv)
endif()
# Tek kısayol: başlangıç ekranı, seçilen programı (Freze / Torna / Tel Erozyon) açar
add_executable(FurCam WIN32 src/FurCamMain.cpp resources/furcam.qrc)
# Windows: exe dosyasının ikonu (Gezgin, masaüstü kısayolu, görev çubuğu)
if(WIN32)
  target_sources(FurCamFreze PRIVATE resources/furcam.rc)
  target_sources(FurCamTorna PRIVATE resources/furcam-torna.rc)
  target_sources(FurCamTel PRIVATE resources/furcam.rc)
  target_sources(FurCam PRIVATE resources/furcam.rc)
endif()
foreach(app FurCam FurCamFreze FurCamTorna FurCamTel)
  target_link_libraries(${app} PRIVATE furcamui)
  if(MSVC)
    # Çökme raporunda fonksiyon adı için sembol bilgisi (PDB): programı yavaşlatmaz
    target_compile_options(${app} PRIVATE /Zi)
    target_link_options(${app} PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    target_link_libraries(${app} PRIVATE dbghelp)
  endif()
endforeach()
if(MSVC)
  target_compile_options(furcamui PRIVATE /Zi)
  target_compile_options(furcamcore PRIVATE /Zi)
endif()

# Windows masaüstü / Gezgin parça önizlemesi: bağımsız küçük DLL (statik CRT), resmi FurCam.exe çizer
if(WIN32)
  add_library(FurCamOnizleme SHARED src/shell/ThumbnailProvider.cpp src/shell/FurCamOnizleme.def)
  set_target_properties(FurCamOnizleme PROPERTIES AUTOMOC OFF AUTORCC OFF PREFIX "" MSVC_RUNTIME_LIBRARY "MultiThreaded")
  target_link_libraries(FurCamOnizleme PRIVATE ole32 shell32 shlwapi gdi32)
endif()

# Testler
enable_testing()
add_executable(furcam_tests tests/test_core.cpp)
target_link_libraries(furcam_tests PRIVATE furcamcore)
if(OpenCASCADE_FOUND)
  target_link_libraries(furcam_tests PRIVATE TKPrim TKBO)  # testte STEP/IGES kutu üretmek için
  target_include_directories(furcam_tests PRIVATE ${OpenCASCADE_INCLUDE_DIR})
endif()
add_test(NAME furcam_tests COMMAND furcam_tests)
# Örnek parçaların NC kodu önceki sürümle aynı mı (tests/data/nc-ozet.txt)
add_executable(furcam_golden_tests tests/test_golden.cpp)
target_link_libraries(furcam_golden_tests PRIVATE furcamcore)
target_compile_definitions(furcam_golden_tests PRIVATE FURCAM_GOLDEN="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/nc-ozet.txt")
add_test(NAME furcam_golden_tests COMMAND furcam_golden_tests)
# Modelleme bölümü (çizim çözücüsü, katı model)
add_executable(furcam_model_tests tests/test_model.cpp)
target_link_libraries(furcam_model_tests PRIVATE furcamcore)
target_compile_definitions(furcam_model_tests PRIVATE FURCAM_TEST_FONT="${CMAKE_CURRENT_SOURCE_DIR}/resources/yazi/FurCamSans-Regular.ttf")
add_test(NAME furcam_model_tests COMMAND furcam_model_tests)
# Tezgah gövdeleri ve kumandalar
add_executable(furcam_machine_tests tests/test_machine.cpp resources/tezgah-freze.qrc resources/tezgah-torna.qrc resources/tezgah-tel.qrc)
target_link_libraries(furcam_machine_tests PRIVATE furcamui)
add_test(NAME furcam_machine_tests COMMAND furcam_machine_tests)

install(TARGETS FurCam FurCamFreze FurCamTorna FurCamTel RUNTIME DESTINATION .)

# Hız ölçümü (tools/bench): freze işlemlerinin hesap süreleri
add_executable(furcam_bench tools/bench/bench.cpp)
target_link_libraries(furcam_bench PRIVATE furcamcore)
if(OpenCASCADE_FOUND)
  target_link_libraries(furcam_bench PRIVATE TKPrim TKBO)
  target_include_directories(furcam_bench PRIVATE ${OpenCASCADE_INCLUDE_DIR})
endif()
