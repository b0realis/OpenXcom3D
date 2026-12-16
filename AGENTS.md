# Project name

Use **OpenXcom3D** in full and **Oxce3D** as its official short name. Preserve the existing mod ID, launchers, paths, build flags and environment variables.

# Commit identity

The owner requires all commits to use `b0realis <44667343+b0realis@users.noreply.github.com>` for both author and committer. Configure this identity locally in the repository and verify both fields before pushing. Never use an inferred personal name or machine email.

# Engine changes

Keep `src/FirstPerson/` and `mod/OpenXcom3D/` in sync with their added-file sections in `openxcom3d.patch`. `OpenXcom/` is the local patched engine checkout; do not discard its changes as unrelated work. Validate the patch against the pinned engine and keep the source mirrors identical.

For a local optimized Apple silicon package, use `OX3D_TARGET=apple-m4 sh tools/macos/build_apple_silicon.sh`. This includes the five game launchers. Use a distinct `OX3D_BUILD_TAG` when a package for that commit already exists. Original game and third-party mod data are not bundled by the build script.
