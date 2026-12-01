get_filename_component(port_root "${CMAKE_CURRENT_LIST_DIR}/../../.." REALPATH)
set(features "${port_root}/xmos/third_party/features")
set(tf "${port_root}/xmos/third_party/tflm")
set(lite "${tf}/tensorflow/lite")
set(micro "${lite}/micro")
set(front "${features}/tensorflow/lite/experimental/microfrontend/lib")

# Compile only the reference kernels required by Arya, independently of the
# XMOS VNR model's generated runtime.
add_library(mww_inference STATIC EXCLUDE_FROM_ALL src/runtime.cc src/pointwise.cc)
target_link_libraries(mww_inference PRIVATE lib_xcore_math)
target_compile_definitions(mww_inference PRIVATE NDEBUG TF_LITE_STATIC_MEMORY TF_LITE_STRIP_ERROR_STRINGS
    FLATBUFFERS_LOCALE_INDEPENDENT=0 TF_LITE_DISABLE_X86_NEON tflite=mww_tflite)
target_compile_options(mww_inference PRIVATE -Os -std=c++11 -fno-exceptions -fno-rtti -mcmodel=large)
target_include_directories(mww_inference PRIVATE src/xtc ${tf} ${tf}/third_party/flatbuffers/include
    ${tf}/third_party/gemmlowp ${tf}/third_party/ruy)
foreach(source debug_log flatbuffer_utils memory_helpers micro_allocation_info micro_allocator
    micro_context micro_interpreter_context micro_interpreter_graph micro_interpreter micro_log
    micro_op_resolver micro_profiler micro_resource_variable micro_time micro_utils)
    target_sources(mww_inference PRIVATE "${micro}/${source}.cc")
endforeach()
foreach(kernel assign_variable call_once concatenation conv conv_common depthwise_conv depthwise_conv_common
    fully_connected fully_connected_common logistic logistic_common quantize quantize_common read_variable
    reshape reshape_common split_v strided_slice strided_slice_common var_handle kernel_util micro_tensor_utils)
    target_sources(mww_inference PRIVATE "${micro}/kernels/${kernel}.cc")
endforeach()
foreach(source kernels/kernel_util core/c/common core/api/flatbuffer_conversions core/api/tensor_utils
    kernels/internal/common kernels/internal/quantization_util kernels/internal/portable_tensor_utils
    kernels/internal/tensor_utils kernels/internal/tensor_ctypes kernels/internal/reference/portable_tensor_utils
    kernels/internal/reference/comparisons micro/memory_planner/greedy_memory_planner
    micro/memory_planner/linear_memory_planner micro/arena_allocator/non_persistent_arena_buffer_allocator
    micro/arena_allocator/persistent_arena_buffer_allocator micro/arena_allocator/single_arena_buffer_allocator)
    target_sources(mww_inference PRIVATE "${lite}/${source}.cc")
endforeach()
file(GLOB bridge "${micro}/tflite_bridge/*.cc")
target_sources(mww_inference PRIVATE ${bridge}
    ${tf}/tensorflow/compiler/mlir/lite/core/api/error_reporter.cc
    ${tf}/tensorflow/compiler/mlir/lite/schema/schema_utils.cc)

add_library(asr_microwakeword INTERFACE)
add_library(sln_voice::app::asr::microwakeword ALIAS asr_microwakeword)
set(model "${CMAKE_CURRENT_LIST_DIR}/model/arya-microwakeword.tflite")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${model}")
file(READ "${model}" binary HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," binary "${binary}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/arya_model.c" CONTENT
    "const unsigned char mww_arya_model[] __attribute__((aligned(8))) = {${binary}};\n")
target_sources(asr_microwakeword INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/arya_model.c
    ${CMAKE_CURRENT_LIST_DIR}/src/microwakeword_port.c ${CMAKE_CURRENT_LIST_DIR}/src/frontend.c
    ${CMAKE_CURRENT_LIST_DIR}/src/fft.c)
foreach(source window frontend filterbank log_lut log_scale noise_reduction pcan_gain_control)
    target_sources(asr_microwakeword INTERFACE "${front}/${source}.cc")
endforeach()
target_include_directories(asr_microwakeword INTERFACE ${features} ${CMAKE_CURRENT_LIST_DIR}/src)
target_link_libraries(asr_microwakeword INTERFACE mww_inference lib_xcore_math)

target_include_directories(asr_microwakeword INTERFACE ${SOLUTION_VOICE_ROOT_PATH}/modules/asr)
find_file(mww_devmem_source device_memory.c REQUIRED NO_DEFAULT_PATH PATHS
    ${SOLUTION_VOICE_ROOT_PATH}/modules/asr/device_memory ${SOLUTION_VOICE_ROOT_PATH}/modules/asr)
add_executable(mww_asr_replay EXCLUDE_FROM_ALL ${port_root}/xmos/asr_replay.c ${mww_devmem_source})
target_compile_options(mww_asr_replay PRIVATE -target=XCORE-AI-EXPLORER -Os -mcmodel=large)
target_link_options(mww_asr_replay PRIVATE -target=XCORE-AI-EXPLORER -mcmodel=large)
target_link_libraries(mww_asr_replay PRIVATE asr_microwakeword)
