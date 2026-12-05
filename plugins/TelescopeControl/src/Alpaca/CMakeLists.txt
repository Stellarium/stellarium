set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)

add_library(TelescopeControl_Alpaca STATIC
    AlpacaDevice.hpp
    AlpacaDevice.cpp
    AlpacaDiscovery.hpp
    AlpacaDiscovery.cpp
    TelescopeClientAlpaca.hpp
    TelescopeClientAlpaca.cpp
    TelescopeClientAlpacaWidget.hpp
    TelescopeClientAlpacaWidget.cpp
    )

target_link_libraries(TelescopeControl_Alpaca
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::OpenGL
    TelescopeControl_common
    )

target_include_directories(TelescopeControl_Alpaca INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

IF(ENABLE_TESTING)
    add_subdirectory(test)
ENDIF(ENABLE_TESTING)

SET_TARGET_PROPERTIES(TelescopeControl_Alpaca PROPERTIES FOLDER "plugins/TelescopeControl")
