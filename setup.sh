#!/usr/bin/env bash
#
# Basic setup script for the antomata project.
#
# This script installs the compilers and tools needed to build
# and run the C++23 implementation on Debian/Ubuntu systems.
#
# Usage:
#   bash setup.sh
#
# You may need to run this script with sudo privileges.

set -euo pipefail

echo "Updating package lists..."
sudo apt-get update -y

echo "Installing build essentials and CMake..."
sudo apt-get install -y build-essential cmake

# Optionally install a recent GCC or Clang if the default compiler
# does not support C++23.  Uncomment the following lines if needed.
# echo "Installing GCC-12..."
# sudo apt-get install -y g++-12
# sudo update-alternatives --install /usr/bin/g++ g++ /usr/bin/g++-12 120 \
#                            --slave /usr/bin/gcc gcc /usr/bin/gcc-12

echo "Setup complete.  You can now configure and build the project using CMake."
