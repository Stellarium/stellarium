#ifndef STELLARIUM_VERSION_H
#define STELLARIUM_VERSION_H

//! Numeric package version in major.minor.patch form.
extern const char PACKAGE_VERSION[];
//! Major component of the package version.
extern const int STELLARIUM_MAJOR;
//! Minor component of the package version.
extern const int STELLARIUM_MINOR;
//! Patch component of the package version.
extern const int STELLARIUM_PATCH;
//! Public version in major.minor form.
extern const char STELLARIUM_PUBLIC_VERSION[];
//! Public version with a trailing plus sign for snapshots.
extern const char STELLARIUM_BUIDING_VERSION[];

//! Whether the application version includes revision and branch information.
extern const bool STELLARIUM_HAS_REVISION;
//! Short Git revision or a timestamp for snapshots built without Git.
extern const char GIT_REVISION[];
//! Git branch name or "tarball" for snapshots built without Git.
extern const char GIT_BRANCH[];

#endif
