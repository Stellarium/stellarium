# This is the cmake config file for the Text User Interface plugin
ADD_DEFINITIONS(-DTUI_PLUGIN_LICENSE="GNU GPLv2 or later")
# This plugin uses PACKAGE_VERSION from StelVersion.hpp, so no define for plugin version.

ADD_SUBDIRECTORY( src )

IF(ENABLE_SCRIPT_QML)
     FIND_PACKAGE(Qt${QT_VERSION_MAJOR}Qml REQUIRED)
ENDIF(ENABLE_SCRIPT_QML)
