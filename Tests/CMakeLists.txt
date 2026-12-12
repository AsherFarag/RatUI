ratui_require_dependency(
    NAME           Catch2
    TARGET         Catch2::Catch2WithMain
    FEATURE        "the RatUI test suite"
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        ${RATUI_CATCH2_TAG}
)

file(GLOB_RECURSE RATUI_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
)
list(FILTER RATUI_TEST_SOURCES EXCLUDE REGEX "/Package/") # Standalone find_package() consumer.
list(FILTER RATUI_TEST_SOURCES EXCLUDE REGEX "/Override/") # Built on its own below.
list(FILTER RATUI_TEST_SOURCES EXCLUDE REGEX "/OverrideSignal/") # Built on its own below.

add_executable(RatUI_Tests ${RATUI_TEST_SOURCES})

target_include_directories(RatUI_Tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(RatUI_Tests
    PRIVATE
        RatUI::RatUI
        Catch2::Catch2WithMain
)

# Lets tests find files in the source tree (e.g. the example fonts) whatever directory they run from.
target_compile_definitions(RatUI_Tests PRIVATE RATUI_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# The fetched Catch2 does not add its helper scripts to the module path itself.
if(DEFINED Catch2_SOURCE_DIR AND EXISTS "${Catch2_SOURCE_DIR}/extras/Catch.cmake")
    list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
endif()

include(Catch)
catch_discover_tests(RatUI_Tests)

# Compiles the core headers with user overrides (Override/RatUICallbackImpl.h, Override/RatUIMemoryImpl.h), so the
# override paths keep building. It only uses header code, so it doesn't link the library built with the defaults.
add_executable(RatUI_OverrideTests ${CMAKE_CURRENT_SOURCE_DIR}/Override/TestOverride.cpp)
target_include_directories(RatUI_OverrideTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Override ${PROJECT_SOURCE_DIR}/Include)
target_compile_features(RatUI_OverrideTests PRIVATE cxx_std_20)
add_test(NAME RatUI.Overrides COMMAND RatUI_OverrideTests)

# RatUI's own code (widgets, animation, Observable) against the smallest user Signal (OverrideSignal/RatUISignalImpl.h),
# which has only Connect and Emit. Widgets.cpp only compiles the widget headers; nothing in it is linked.
add_executable(RatUI_SignalOverrideTests
    ${CMAKE_CURRENT_SOURCE_DIR}/OverrideSignal/TestSignalOverride.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/OverrideSignal/Widgets.cpp
)
target_include_directories(RatUI_SignalOverrideTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/OverrideSignal ${PROJECT_SOURCE_DIR}/Include)
target_compile_features(RatUI_SignalOverrideTests PRIVATE cxx_std_20)
add_test(NAME RatUI.SignalOverride COMMAND RatUI_SignalOverrideTests)
