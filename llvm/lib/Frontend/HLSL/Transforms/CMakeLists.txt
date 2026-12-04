# Analysis already depends on FrontendHLSL, so keep transforms separate.
add_llvm_component_library(LLVMFrontendHLSLTransforms
  ForwardHandleAccesses.cpp

  ADDITIONAL_HEADER_DIRS
  ${LLVM_MAIN_INCLUDE_DIR}/llvm/Frontend/HLSL

  DEPENDS
  intrinsics_gen

  LINK_COMPONENTS
  Analysis
  Core
  Support
  )
