# MiniRISC target entry point.
#
# The canonical implementation is `src/xenusynth/plugins/minirisc.cr` so that
# `xenusynth build` bundles the emitter and reference interpreter with the
# generated frontend. This shim lets a host load the target from the
# repository's top-level `plugins/` directory.
require "../src/xenusynth/api"
