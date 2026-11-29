# CMakeLists.txt for the TimeNavigator plugin
ADD_DEFINITIONS(-DTIMENAVIGATOR_PLUGIN_LICENSE="GNU GPLv2 or later")
# This plugin uses PACKAGE_VERSION from StelVersion.hpp, so no define for plugin version.

ADD_SUBDIRECTORY(src)
