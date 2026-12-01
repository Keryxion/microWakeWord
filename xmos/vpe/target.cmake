set(app example_voice_pe_microwakeword)
option(VPE_RAW_MIC_RETURN "Return synchronized raw microphones in I2S slots 0 and 1" OFF)
option(VPE_ASR_BEAMFORM "Accept runtime post-AEC ASR FIR profiles" ON)
set(version_patch 0)
if(VPE_RAW_MIC_RETURN)
    math(EXPR version_patch "${version_patch}+1")
endif()
if(NOT VPE_ASR_BEAMFORM)
    math(EXPR version_patch "${version_patch}+2")
endif()
set(defs ${FFVA_INT_COMPILE_DEFINITIONS})
list(FILTER defs EXCLUDE REGEX "^appconfI2S_AUDIO_SAMPLE_RATE=")
add_subdirectory(${MICROWAKEWORD_ROOT}/modules/asr/microwakeword mww)
target_compile_definitions(mww_asr_replay PRIVATE MWW_UPLOAD_REPLAY=1)
# The board VNR model links an older TFLM with the same public C symbols.
foreach(symbol TfLiteTypeGetName TfLiteDelegateCreate TfLiteFloatArrayGetSizeInBytes
        TfLiteIntArrayEqual TfLiteIntArrayEqualsArray TfLiteIntArrayGetSizeInBytes)
    target_compile_definitions(mww_inference PRIVATE ${symbol}=mww_${symbol})
endforeach()
foreach(tile 0 1)
    set(target tile${tile}_${app})
    add_executable(${target} EXCLUDE_FROM_ALL ${APP_SOURCES}
        ${MICROWAKEWORD_ROOT}/xmos/i2s_24k.c)
    target_include_directories(${target} PRIVATE ${APP_INCLUDES} ${MICROWAKEWORD_ROOT}/xmos/vpe)
    target_compile_definitions(${target} PRIVATE ${defs} THIS_XCORE_TILE=${tile}
        VOICE_PE_MWW=1 appconfI2S_AUDIO_SAMPLE_RATE=24000 APP_VERSION_MINOR=5 APP_VERSION_PATCH=${version_patch}
        VPE_RAW_MIC_RETURN=$<BOOL:${VPE_RAW_MIC_RETURN}> VPE_ASR_BEAMFORM=$<BOOL:${VPE_ASR_BEAMFORM}>)
    target_compile_options(${target} PRIVATE ${APP_COMPILER_FLAGS})
    target_link_options(${target} PRIVATE ${APP_LINK_OPTIONS})
    target_link_libraries(${target} PRIVATE ${APP_COMMON_LINK_LIBRARIES}
        sln_voice::app::ffva::nc_voice_kit sln_voice::app::ffva::ap::fixed_delay)
    if(tile EQUAL 1)
        if(VPE_ASR_BEAMFORM)
            target_sources(${target} PRIVATE ${MICROWAKEWORD_ROOT}/xmos/vpe/beamform.c)
        endif()
        target_sources(${target} PRIVATE ${MICROWAKEWORD_ROOT}/xmos/vpe/detector.c
            ${MICROWAKEWORD_ROOT}/xmos/vpe/model_receiver.c
            ${SOLUTION_VOICE_ROOT_PATH}/modules/asr/device_memory.c)
        target_link_libraries(${target} PRIVATE asr_microwakeword)
    endif()
endforeach()
merge_binaries(${app} tile0_${app} tile1_${app} 1)
create_upgrade_img_target(${app} ${XTC_VERSION_MAJOR} ${XTC_VERSION_MINOR})
