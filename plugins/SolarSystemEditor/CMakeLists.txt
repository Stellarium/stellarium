# This is the cmake config file for the Solar System Editor plugin
ADD_DEFINITIONS(-DSOLARSYSTEMEDITOR_PLUGIN_LICENSE="GNU GPLv2 or later")
# This plugin uses PACKAGE_VERSION from StelVersion.hpp, so no define for plugin version.

ADD_SUBDIRECTORY( src )


