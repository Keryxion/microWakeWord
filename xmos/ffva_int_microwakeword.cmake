set(app example_ffva_int_microwakeword)
set(mww_definitions ${FFVA_INT_COMPILE_DEFINITIONS})
list(FILTER mww_definitions EXCLUDE REGEX "^appconfI2S_AUDIO_SAMPLE_RATE=")
foreach(tile 0 1)
    set(target tile${tile}_${app})
    add_executable(${target} EXCLUDE_FROM_ALL ${APP_SOURCES} ${CMAKE_CURRENT_LIST_DIR}/i2s_24k.c)
    target_include_directories(${target} PRIVATE ${APP_INCLUDES})
    target_compile_definitions(${target} PRIVATE ${mww_definitions} appconfI2S_AUDIO_SAMPLE_RATE=24000
        THIS_XCORE_TILE=${tile} ASR_MICROWAKEWORD=1 appconfINTENT_ENABLED=1
        appconfINTENT_RAW_OUTPUT=1 appconfAUDIO_PLAYBACK_ENABLED=0 appconfI2C_DFU_ENABLED=0)
    target_compile_options(${target} PRIVATE ${APP_COMPILER_FLAGS})
    target_link_options(${target} PRIVATE ${APP_LINK_OPTIONS})
    target_link_libraries(${target} PRIVATE ${APP_COMMON_LINK_LIBRARIES}
        sln_voice::app::ffva::xk_voice_l71 sln_voice::app::ffva::ap::adec
        sln_voice::app::asr::gpio_ctrl sln_voice::app::asr::intent_engine
        sln_voice::app::asr::intent_handler sln_voice::app::asr::device_memory)
    if(tile EQUAL 0)
        target_link_libraries(${target} PRIVATE sln_voice::app::asr::microwakeword)
    endif()
endforeach()
merge_binaries(${app} tile0_${app} tile1_${app} 1)
