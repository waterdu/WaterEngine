if(NOT DEFINED RUNNER OR NOT DEFINED TEMPLATE_DIR OR NOT DEFINED WORK)
  message(FATAL_ERROR "RUNNER, TEMPLATE_DIR and WORK are required")
endif()
file(MAKE_DIRECTORY "${WORK}/project")
file(COPY "${TEMPLATE_DIR}/assets" "${TEMPLATE_DIR}/scripts" "${TEMPLATE_DIR}/game.json" DESTINATION "${WORK}/project")
file(READ "${TEMPLATE_DIR}/presentation.json" BASE)
function(try_render case tail result needle)
  string(REPLACE "\"lit\": {" "\"lit\": {${tail}," manifest "${BASE}")
  file(WRITE "${WORK}/project/presentation.json" "${manifest}")
  execute_process(COMMAND "${RUNNER}" --game "${WORK}/project" --headless --ticks 3
    --save-dir "${WORK}/save-${case}" RESULT_VARIABLE status OUTPUT_VARIABLE log ERROR_VARIABLE err)
  if((result STREQUAL "ok" AND NOT status EQUAL 0) OR (result STREQUAL "reject" AND status EQUAL 0)
      OR NOT "${log}${err}" MATCHES "${needle}")
    message(FATAL_ERROR "Bad camera occlusion parser contract (${case}): ${log}${err}")
  endif()
endfunction()

try_render(valid [=["camera":{"seat_follow":{},"occlusion":{"nodes":["Pillar1","Pillar2"]}}]=]
  ok "WATERENGINE_GAME_OK")
try_render(disabled [=["camera":{"occlusion":{"enabled":false}}]=]
  ok "WATERENGINE_GAME_OK")
try_render(observer [=["camera":{"seat_follow":{"seat":2},"occlusion":{"nodes":["Pillar"]}}]=]
  reject "camera.occlusion.*local seat-1")
try_render(duplicate [=["camera":{"seat_follow":{},"occlusion":{"nodes":["Pillar","Pillar"]}}]=]
  reject "occlusion.nodes.*invalid or duplicate")
try_render(height [=["camera":{"seat_follow":{},"occlusion":{"nodes":["Pillar"],"heights_cm":[25,270,120]}}]=]
  reject "occlusion.heights_cm.*ordered")
try_render(bad_delay [=["camera":{"seat_follow":{},"occlusion":{"nodes":["Pillar"],"restore_ms":10}}]=]
  reject "occlusion.restore_ms")

try_render(smooth_zoom [=["camera":{"seat_follow":{"zoom_smooth_ms":100}}]=]
  ok "WATERENGINE_GAME_OK")
try_render(excess_smoothing [=["camera":{"seat_follow":{"zoom_smooth_ms":501}}]=]
  reject "seat_follow.zoom_smooth_ms")
