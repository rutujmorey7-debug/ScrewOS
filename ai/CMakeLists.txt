# SCREW AI: offline inference (llama.cpp), conversations, model management. Qt-free.
#
# llama.cpp is optional at build time:
#   cmake -DSCREW_LLAMA_DIR=/path/to/llama.cpp ...   (a source tree already built with -DBUILD_SHARED_LIBS=OFF in <dir>/build)
# Without it the library still builds (conversations, model manager) and llamaBackendAvailable() is false.
set(SCREW_LLAMA_DIR "" CACHE PATH "Path to a built llama.cpp source tree (build output in <dir>/build)")

set(_ai_sources src/conversation.cpp src/model_manager.cpp src/text_filter.cpp src/tools.cpp src/agent.cpp src/sandbox.cpp src/aid.cpp)
if(SCREW_LLAMA_DIR AND EXISTS "${SCREW_LLAMA_DIR}/build/src/libllama.a")
  list(APPEND _ai_sources src/llama_engine.cpp)
  set(_have_llama ON)
else()
  list(APPEND _ai_sources src/stub_engine.cpp)
  set(_have_llama OFF)
endif()

add_library(screw_ai STATIC ${_ai_sources})
add_library(screw::ai ALIAS screw_ai)
target_include_directories(screw_ai PUBLIC include)
target_link_libraries(screw_ai PUBLIC screw::core)
set_target_properties(screw_ai PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_ai)

if(_have_llama)
  message(STATUS "SCREW AI: llama.cpp backend enabled (${SCREW_LLAMA_DIR})")
  # llama.cpp headers are third-party: include them as SYSTEM so our -Werror does not apply to them.
  target_include_directories(screw_ai SYSTEM PRIVATE
    "${SCREW_LLAMA_DIR}/include" "${SCREW_LLAMA_DIR}/ggml/include")
  target_link_libraries(screw_ai PUBLIC
    "${SCREW_LLAMA_DIR}/build/src/libllama.a"
    "${SCREW_LLAMA_DIR}/build/ggml/src/libggml.a"
    "${SCREW_LLAMA_DIR}/build/ggml/src/libggml-cpu.a"
    "${SCREW_LLAMA_DIR}/build/ggml/src/libggml-base.a"
    pthread dl m)
  target_compile_definitions(screw_ai PUBLIC SCREW_HAVE_LLAMA=1)
else()
  message(STATUS "SCREW AI: llama.cpp not configured; inference backend disabled (set SCREW_LLAMA_DIR)")
endif()

add_executable(screw-ai cli/screw_ai.cpp)
target_link_libraries(screw-ai PRIVATE screw::ai)
screw_target_warnings(screw-ai)
install(TARGETS screw-ai RUNTIME DESTINATION bin)

add_executable(screw-aid daemon/screw_aid.cpp)
target_link_libraries(screw-aid PRIVATE screw::ai)
screw_target_warnings(screw-aid)
install(TARGETS screw-aid RUNTIME DESTINATION sbin)
install(FILES ${CMAKE_SOURCE_DIR}/packaging/systemd/screw-aid.service DESTINATION lib/systemd/system)
install(FILES ${CMAKE_SOURCE_DIR}/packaging/systemd/screw-aid.sysusers DESTINATION lib/sysusers.d RENAME screw-aid.conf)
install(FILES ${CMAKE_SOURCE_DIR}/packaging/systemd/aid.conf DESTINATION share/screw-os/examples)
