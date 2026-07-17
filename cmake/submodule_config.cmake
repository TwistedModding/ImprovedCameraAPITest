#################################################
# CommonLibSSE
#################################################
if(COMMONLIB_VARIANT STREQUAL "vs2022-ng")
	include(submodule/CommonLibSSE/ng-alandtse_config)
else()
	message(FATAL_ERROR "Unsupported COMMONLIB_VARIANT: ${COMMONLIB_VARIANT}")
endif()

# Xbyak - A JIT assembler for x86/x64 architectures (required by CommonLibSSE)
include(submodule/xbyak_config)
