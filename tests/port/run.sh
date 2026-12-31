#!/bin/bash
# The port finder picks the Pocket Arcade board, never another ESP32 on USB. No board needed.
set -e
cd "$(dirname "$0")"
python3 test.py
