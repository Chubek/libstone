require "./xenusynth/api"
require "./xenusynth/cli"

XenuSynth::Blocks.install!
XenuSynth::CLI.run(ARGV)
