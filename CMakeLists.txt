# Mimimum CMake version
cmake_minimum_required(VERSION 3.24.0)

# =========================
# Project Configuration
# =========================
project(
    # Must match folder name
    ImprovedCameraAPITest
    DESCRIPTION "Example consumer and test harness for the ImprovedCameraSE modder API"
    VERSION     1.0.0.0
    LANGUAGES   CXX
)

# =========================
# Metadata / Licensing
# =========================
set(PROJECT_AUTHOR  "TwistedModding")
set(PROJECT_YEAR    "(C) 2026")
set(PROJECT_LICENSE "(MIT)")

# =========================
# CMake Module Path
# =========================
list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

# =========================
# Project Modules
# =========================
include(utility_config)
include(project_config)

# =========================
# CommonLibSSE Variant
# =========================
set(COMMONLIB_VARIANT "vs2022-ng")

# =========================
# Submodules / Dependencies
# =========================
include(submodule_config)
