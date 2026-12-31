# Distribution construction kernels

149 new headers plus an extension to existing contentstore. These are bounded C11 primitives. Each manual describes the supported profile. The bounded native profiles and integration extensions are described below; they do not constitute a complete distribution/package manager.

- [mulib-archive-stream](mulib-archive-stream.md)
- [mulib-cpio-stream](mulib-cpio-stream.md)
- [mulib-cpio-legacy](mulib-cpio-legacy.md)
- [mulib-cpio-fs](mulib-cpio-fs.md)
- [mulib-cpio-extract](mulib-cpio-extract.md)
- [mulib-cpio-hardlink](mulib-cpio-hardlink.md)
- [mulib-pax](mulib-pax.md)
- [mulib-gnutar](mulib-gnutar.md)
- [mulib-lz4](mulib-lz4.md)
- [mulib-archive-detect](mulib-archive-detect.md)
- [mulib-fstree](mulib-fstree.md)
- [mulib-fsmetadata](mulib-fsmetadata.md)
- [mulib-fsmanifest](mulib-fsmanifest.md)
- [mulib-fsdiff](mulib-fsdiff.md)
- [mulib-fsmerge](mulib-fsmerge.md)
- [mulib-fshardlink](mulib-fshardlink.md)
- [mulib-fsxattr](mulib-fsxattr.md)
- [mulib-fsacl](mulib-fsacl.md)
- [mulib-fsnormalize](mulib-fsnormalize.md)
- [mulib-fspathsafe](mulib-fspathsafe.md)
- [mulib-pkgmeta](mulib-pkgmeta.md)
- [mulib-pkgmanifest](mulib-pkgmanifest.md)
- [mulib-pkgarchive](mulib-pkgarchive.md)
- [mulib-pkgversion](mulib-pkgversion.md)
- [mulib-pkgarch](mulib-pkgarch.md)
- [mulib-pkgrel](mulib-pkgrel.md)
- [mulib-deb](mulib-deb.md)
- [mulib-rpm](mulib-rpm.md)
- [mulib-apk-package](mulib-apk-package.md)
- [mulib-pacman-package](mulib-pacman-package.md)
- [mulib-pkguniverse](mulib-pkguniverse.md)
- [mulib-pkgconstraint](mulib-pkgconstraint.md)
- [mulib-pkgprovides](mulib-pkgprovides.md)
- [mulib-pkgconflict](mulib-pkgconflict.md)
- [mulib-pkgcnf](mulib-pkgcnf.md)
- [mulib-cdcl](mulib-cdcl.md)
- [mulib-maxsat](mulib-maxsat.md)
- [mulib-pkgorder](mulib-pkgorder.md)
- [mulib-mountgraph](mulib-mountgraph.md)
- [mulib-servicegraph](mulib-servicegraph.md)
- [mulib-bootstrap](mulib-bootstrap.md)
- [mulib-kbuild](mulib-kbuild.md)
- [mulib-depmod](mulib-depmod.md)
- [mulib-pkgexplain](mulib-pkgexplain.md)
- [mulib-pkgautoremove](mulib-pkgautoremove.md)
- [mulib-storegc](mulib-storegc.md)
- [mulib-elfclosure](mulib-elfclosure.md)
- [mulib-initramfs-modules](mulib-initramfs-modules.md)
- [mulib-modprobe](mulib-modprobe.md)
- [mulib-pkgdb](mulib-pkgdb.md)
- [mulib-pkgownership](mulib-pkgownership.md)
- [mulib-pkgtransaction](mulib-pkgtransaction.md)
- [mulib-servicestate](mulib-servicestate.md)
- [mulib-pkgstage](mulib-pkgstage.md)
- [mulib-pkgrollback](mulib-pkgrollback.md)
- [mulib-pkgconfigmerge](mulib-pkgconfigmerge.md)
- [mulib-pkgtrigger](mulib-pkgtrigger.md)
- [mulib-pkgverify](mulib-pkgverify.md)
- [mulib-sourceverify](mulib-sourceverify.md)
- [mulib-reprobuild](mulib-reprobuild.md)
- [mulib-buildcache](mulib-buildcache.md)
- [mulib-pkgcache](mulib-pkgcache.md)
- [mulib-repodiff](mulib-repodiff.md)
- [mulib-pkgdelta](mulib-pkgdelta.md)
- [mulib-repoindex](mulib-repoindex.md)
- [mulib-repometa](mulib-repometa.md)
- [mulib-repoexpire](mulib-repoexpire.md)
- [mulib-reposnapshot](mulib-reposnapshot.md)
- [mulib-repomirror](mulib-repomirror.md)
- [mulib-repofetch](mulib-repofetch.md)
- [mulib-repotrust](mulib-repotrust.md)
- [mulib-buildrecipe](mulib-buildrecipe.md)
- [mulib-sourcefetch](mulib-sourcefetch.md)
- [mulib-patchapply](mulib-patchapply.md)
- [mulib-buildenv](mulib-buildenv.md)
- [mulib-buildsandbox](mulib-buildsandbox.md)
- [mulib-destdir](mulib-destdir.md)
- [mulib-pkgsplit](mulib-pkgsplit.md)
- [mulib-buildprovenance](mulib-buildprovenance.md)
- [mulib-targettriple](mulib-targettriple.md)
- [mulib-targetabi](mulib-targetabi.md)
- [mulib-sysroot](mulib-sysroot.md)
- [mulib-toolchain](mulib-toolchain.md)
- [mulib-toolchainprobe](mulib-toolchainprobe.md)
- [mulib-crossenv](mulib-crossenv.md)
- [mulib-kconfig](mulib-kconfig.md)
- [mulib-bootstrap-cycle](mulib-bootstrap-cycle.md)
- [mulib-elfinterp](mulib-elfinterp.md)
- [mulib-elfneeded](mulib-elfneeded.md)
- [mulib-elfsoname](mulib-elfsoname.md)
- [mulib-elfrunpath](mulib-elfrunpath.md)
- [mulib-elfabi](mulib-elfabi.md)
- [mulib-ldcache](mulib-ldcache.md)
- [mulib-ldconfig](mulib-ldconfig.md)
- [mulib-shebang](mulib-shebang.md)
- [mulib-pkgautodeps](mulib-pkgautodeps.md)
- [mulib-ext2](mulib-ext2.md)
- [mulib-ext4](mulib-ext4.md)
- [mulib-squashfs](mulib-squashfs.md)
- [mulib-erofs](mulib-erofs.md)
- [mulib-iso9660](mulib-iso9660.md)
- [mulib-qcow2](mulib-qcow2.md)
- [mulib-fat12](mulib-fat12.md)
- [mulib-fat16](mulib-fat16.md)
- [mulib-fat32](mulib-fat32.md)
- [mulib-rockridge](mulib-rockridge.md)
- [mulib-joliet](mulib-joliet.md)
- [mulib-mbr](mulib-mbr.md)
- [mulib-gpt](mulib-gpt.md)
- [mulib-partition](mulib-partition.md)
- [mulib-disklayout](mulib-disklayout.md)
- [mulib-loopplan](mulib-loopplan.md)
- [mulib-diskimage](mulib-diskimage.md)
- [mulib-sparseimage](mulib-sparseimage.md)
- [mulib-eltorito](mulib-eltorito.md)
- [mulib-isohybrid](mulib-isohybrid.md)
- [mulib-initramfs-spec](mulib-initramfs-spec.md)
- [mulib-initramfs-stream](mulib-initramfs-stream.md)
- [mulib-initramfs-concat](mulib-initramfs-concat.md)
- [mulib-initramfs-firmware](mulib-initramfs-firmware.md)
- [mulib-firmware](mulib-firmware.md)
- [mulib-kcmdline](mulib-kcmdline.md)
- [mulib-rootdiscover](mulib-rootdiscover.md)
- [mulib-switchroot](mulib-switchroot.md)
- [mulib-overlayfs](mulib-overlayfs.md)
- [mulib-bootentry](mulib-bootentry.md)
- [mulib-restartpolicy](mulib-restartpolicy.md)
- [mulib-readiness](mulib-readiness.md)
- [mulib-socketactivation](mulib-socketactivation.md)
- [mulib-fstab](mulib-fstab.md)
- [mulib-tmpfiles](mulib-tmpfiles.md)
- [mulib-sysusers](mulib-sysusers.md)
- [mulib-shutdown](mulib-shutdown.md)
- [mulib-kmodule](mulib-kmodule.md)
- [mulib-modinfo](mulib-modinfo.md)
- [mulib-modalias](mulib-modalias.md)
- [mulib-uevent](mulib-uevent.md)
- [mulib-devrules](mulib-devrules.md)
- [mulib-devnode](mulib-devnode.md)
- [mulib-hwprofile](mulib-hwprofile.md)
- [mulib-sourceepoch](mulib-sourceepoch.md)
- [mulib-sbom](mulib-sbom.md)
- [mulib-spdx](mulib-spdx.md)
- [mulib-licenseaudit](mulib-licenseaudit.md)
- [mulib-rootfscheck](mulib-rootfscheck.md)
- [mulib-bootcheck](mulib-bootcheck.md)
- [mulib-pkgtest](mulib-pkgtest.md)
- [mulib-imagecompare](mulib-imagecompare.md)
- [mulib-distrotest](mulib-distrotest.md)

## Additive extensions to existing kernels

The original APIs and implementation switches remain intact.

| Module | Added interface / scope |
|---|---|
| cpio | Validate complete regular-file inode/link groups, report offending index. |
| initramfs | Emit aligned newc members preserving inode identity, plus injected compression sink. |
| archive | Write short-name USTAR links, device/FIFO headers, and validated PAX records. Legacy reader is unchanged. |
| rootfs | Transactional import of regular files and directories from FSIR; nonrepresentable metadata remains external. |
| rootfsbuilder | Caller-supplied image backend and logical output rollback. |
| rootfs-buildspec | Predicate-filtered transactional recipe application. |
| pkgplan | Bounded alternative-provider/version selection and conflicts; no optimization. |
| semver | Full prerelease/build identifier parsing and precedence with bounded unsigned major/minor/patch. |
| sat | Deletion-minimal assumption cores using repeated solves. |
| buildgraph | Bootstrap phase and build/host-tool target edge validation. |
| buildstate | Provenance-keyed content-store retrieval through caller-supplied index. |
| initsys | Readiness deadlines, restart timing, injected activation callbacks; caller drives policy. |
| bootvm | Incremental serial milestone recognition and deadline handling. |
| bootmgr | Persistent selection/attempt accounting through a storage callback. |
| vfs | Read-only FSIR metadata projection. |
| zstd | Incremental independent-frame encoding and framed decoding through sinks. Not partial-frame decoding. |
| contentstore | Verified object length query. |

The extension APIs do not create or alter host boot entries, mount devices, or execute package hooks implicitly. The embedding application owns live host policy, repository-specific key provisioning, and durable package operations.

Build the standalone smoke tests using C11, including `millstone/tests/test-distro-amendments.c`. The latter also exercises the existing implementations for CPIO, SAT, SemVer, Zstd, archives and in-memory rootfs.

## Native image, package and runtime hardening

- ext4 / EROFS / SquashFS: deterministic native writers for a bounded root tree, also exposed through `mulib_rootfsbuilder_native`. No external image programs are invoked. See the format-specific restrictions.
- DEB: strict ar parsing and native package serialization. RPM: typed dual-header and payload parsing and serialization; no RPM signing or complete package-build policy.
- CDCL: first-UIP learning, nonchronological backjumping and explicit budgets.
- Repository trust: SHA-256 payload binding, threshold Ed25519 verification and atomic POSIX anti-rollback state.
- Package transaction: checksummed WAL, reverse intent recovery, fsync-backed append and torn-tail recovery. Actual package file operations are injected and must be durable/idempotent.
- Boot test: optional POSIX argv runner captures serial milestones and enforces a monotonic timeout and capture quota, reaping the child. Direct kernel boot or raw scratch BIOS/UEFI disk supported; caller supplies emulator and boot artifacts.

Reproduce the local integration checks from the repository root:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Wno-misleading-indentation \
  -I millstone/kernels millstone/tests/test-distro-hardening.c -lcrypto -o /tmp/test-distro-hardening
/tmp/test-distro-hardening /tmp/mulib-image
dpkg-deb --info /tmp/mulib-image.deb
dpkg-deb --contents /tmp/mulib-image.deb
file /tmp/mulib-image.ext4 /tmp/mulib-image.erofs /tmp/mulib-image.squashfs
```

The test exercises SAT against an independent exhaustive oracle, RPM typed header round trips, layout/contents of the three images, real Ed25519 signatures, persistent role state, interrupted journal recovery and supervised child success/timeout. On the development host dpkg-deb inspected the generated DEB and file recognized the native headers. Full external filesystem checkers, an RPM command-line implementation, and QEMU were unavailable. Those are required for broader interoperability and actual Linux boot validation.
