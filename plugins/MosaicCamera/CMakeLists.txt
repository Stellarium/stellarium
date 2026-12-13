# This is the cmake config file for the MosaicCamera
#ADD_DEFINITIONS(-DBUILD_DYNAMIC_PLUGIN=0)
ADD_DEFINITIONS(-DMOSAICCAMERA_PLUGIN_LICENSE="GNU GPLv2 or later")
# This plugin uses PACKAGE_VERSION from StelVersion.hpp, so no define for plugin version.

ADD_SUBDIRECTORY( src )
