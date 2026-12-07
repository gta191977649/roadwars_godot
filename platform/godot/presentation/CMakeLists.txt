# Host-side presentation policy. No game rule or simulation owner depends on this target.
# CPU contracts remain testable without loading the Godot engine.
add_library(roadwars_presentation STATIC
  visual_geometry.cpp vehicle_lod.cpp runtime.cpp race_presentation.cpp race_frontend.cpp race_frontend_equipment.cpp
  cockpit_frontend.cpp chrome_mapping.cpp frontend_canvas.cpp frontend_scene.cpp
  frontend_video.cpp frontend_presentation.cpp)
target_link_libraries(roadwars_presentation PUBLIC roadwars_core)
target_include_directories(roadwars_presentation PUBLIC ${PROJECT_SOURCE_DIR})
set_target_properties(roadwars_presentation PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_options(roadwars_presentation PRIVATE /W4 /fp:strict)
else()
  target_compile_options(roadwars_presentation PRIVATE -Wall -Wextra -Wpedantic
    -fno-fast-math -ffp-contract=off)
endif()
