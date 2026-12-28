# The engines that only fit boards with room to spare (the tablet) and the PC build:
# foil_cores(<name of the variable for their sources>)
# Each core is seen only by its own engine, and every name it shares with the world gets the
# core's prefix (foil_names.h, made by tools/core_names.py), since they all call things `cpu`.
function(foil_cores out)
  set(root ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..)
  set(all ${root}/core/engines/keep.c)
  macro(core name place engine)
    file(GLOB sources CONFIGURE_DEPENDS ${ARGN})
    # Outside code is built as its authors wrote it; our own files keep every warning.
    set_source_files_properties(${sources} PROPERTIES INCLUDE_DIRECTORIES "${core_${name}_dirs}" COMPILE_DEFINITIONS "${core_${name}_defs}"
      COMPILE_OPTIONS "-include;${place}/foil_names.h;-w;${core_${name}_opts}")
    set_source_files_properties(${engine} PROPERTIES INCLUDE_DIRECTORIES "${core_${name}_dirs}"
      COMPILE_DEFINITIONS "${core_${name}_defs}" COMPILE_OPTIONS "-include;${place}/foil_names.h")
    list(APPEND all ${sources} ${engine})
  endmacro()

  set(t ${root}/third_party)
  set(core_gba_dirs ${t}/gpsp)
  set(core_gba_defs GBA_M4A_HLE GBA_BIOS_HLE GBA_SOUND_FREQUENCY=32000 BUFFER_SIZE=4096)
  set(core_gba_opts -fno-strict-aliasing)
  core(gba ${t}/gpsp ${root}/core/engines/engine_gba.c ${t}/gpsp/*.c ${t}/gpsp/*.cc)

  # These two are free for non-commercial use only, so they are not in this repository. Where their own
  # checkout lies in third_party/private they are built in, and core/engine.h sees that too.
  set(p ${t}/private)
  if(EXISTS ${p}/engine_snes.c)
    set(core_snes_dirs ${p}/snes9x ${root}/core/engines)
    set(core_snes_defs RIGHTSHIFT_IS_SAR FAST_LSB_WORD_ACCESS NO_ZERO_LUT)
    set(core_snes_opts -fno-strict-aliasing -fwrapv)
    core(snes ${p}/snes9x ${p}/engine_snes.c ${p}/snes9x/*.c)
  endif()
  if(EXISTS ${p}/engine_sms.c)
    set(core_sms_dirs ${p}/smsplus ${root}/core/engines)
    set(core_sms_opts -fno-strict-aliasing -fwrapv)
    core(sms ${p}/smsplus ${p}/engine_sms.c ${p}/smsplus/*.c ${p}/smsplus/cpu/*.c ${p}/smsplus/sound/*.c)
  endif()

  set(core_pce_dirs ${t}/pce-go)
  set(core_pce_opts -fno-strict-aliasing -fwrapv -I${root}/core -I${root}/core/engines)
  core(pce ${t}/pce-go ${root}/core/engines/engine_pce.c ${t}/pce-go/*.c)

  set(core_lynx_dirs ${t}/handy)
  set(core_lynx_opts -fno-strict-aliasing -fwrapv $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)
  core(lynx ${t}/handy ${root}/core/engines/engine_lynx.c ${t}/handy/*.cpp)

  set(${out} ${all} PARENT_SCOPE)
endfunction()
