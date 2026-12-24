#!/bin/bash
set -e

echo "Installing Moonpie dependencies..."

# Install system dependencies
if command -v apt-get &> /dev/null; then
sudo apt-get update
sudo apt-get install -y cmake clang libcurl4-openssl-dev libarchive-dev libyaml-cpp-dev
elif command -v brew &> /dev/null; then
brew install cmake llvm curl libarchive yaml-cpp
fi

# Download Hedley.h
echo "Downloading Hedley.h..."
curl -o include/moonpie/portable/hedley.h \
https://raw.githubusercontent.com/nemequ/hedley/master/hedley.h

echo "Installation complete!"
