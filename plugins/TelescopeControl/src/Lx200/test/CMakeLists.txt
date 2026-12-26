set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)

FIND_PACKAGE(Qt${QT_VERSION_MAJOR} COMPONENTS Test REQUIRED)

add_executable(testTelescopeControl_Lx200 testTelescopeControl_Lx200.cpp testTelescopeControl_Lx200.hpp)
target_link_libraries(testTelescopeControl_Lx200 Qt${QT_VERSION_MAJOR}::Test TelescopeControl_Lx200 stelMain)
add_test(testTelescopeControl_Lx200 testTelescopeControl_Lx200)
SET_TARGET_PROPERTIES(testTelescopeControl_Lx200 PROPERTIES FOLDER "plugins/TelescopeControl/test")
