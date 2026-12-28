# The Opus decoder, from the checkout tools/fetch.sh makes: whole numbers only, and none of the encoder.
# Sets OPUS_SRC, to be compiled beside core/music_opus.c, its only user.
if(NOT OPUS_DIR)
  get_filename_component(OPUS_DIR ${CMAKE_CURRENT_LIST_DIR}/../.deps/opus ABSOLUTE)
endif()
if(NOT EXISTS ${OPUS_DIR}/include/opus.h)
  message(FATAL_ERROR "Run tools/fetch.sh first: no opus in ${OPUS_DIR}")
endif()
set(OPUS_SRC)
foreach(name opus opus_decoder extensions)
  list(APPEND OPUS_SRC ${OPUS_DIR}/src/${name}.c)
endforeach()
foreach(name bands celt celt_decoder cwrs entcode entdec entenc kiss_fft laplace mathops mdct modes celt_lpc quant_bands rate vq pitch)
  list(APPEND OPUS_SRC ${OPUS_DIR}/celt/${name}.c)
endforeach()
foreach(name CNG code_signs init_decoder decode_core decode_frame decode_parameters decode_indices decode_pulses decoder_set_fs dec_API
        gain_quant interpolate NLSF_decode NLSF_unpack NLSF_stabilize NLSF2A NLSF_VQ_weights_laroia PLC shell_coder tables_gain tables_LTP
        tables_NLSF_CB_NB_MB tables_NLSF_CB_WB tables_other tables_pitch_lag tables_pulses_per_block bwexpander bwexpander_32 decode_pitch
        LPC_analysis_filter LPC_inv_pred_gain table_LSF_cos stereo_MS_to_LR stereo_decode_pred sum_sqr_shift sort pitch_est_tables resampler
        resampler_private_AR2 resampler_private_down_FIR resampler_private_IIR_FIR resampler_private_up2_HQ resampler_rom lin2log log2lin
        LPC_fit)
  list(APPEND OPUS_SRC ${OPUS_DIR}/silk/${name}.c)
endforeach()
set_source_files_properties(${OPUS_SRC} PROPERTIES
  INCLUDE_DIRECTORIES "${OPUS_DIR}/include;${OPUS_DIR}/celt;${OPUS_DIR}/silk;${OPUS_DIR}/silk/fixed;${OPUS_DIR}/src;${OPUS_DIR}"
  COMPILE_DEFINITIONS "OPUS_BUILD;FIXED_POINT;DISABLE_FLOAT_API;VAR_ARRAYS;PACKAGE_VERSION=\"1.5.2\"" COMPILE_OPTIONS "-w;-O2")
get_filename_component(OPUS_USER ${CMAKE_CURRENT_LIST_DIR}/../core/music_opus.c ABSOLUTE)
set_source_files_properties(${OPUS_USER} PROPERTIES INCLUDE_DIRECTORIES ${OPUS_DIR}/include)
