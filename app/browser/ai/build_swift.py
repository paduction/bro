#!/usr/bin/env python3
"""Compiles a one-file Swift tool for the Mac (bro-ai), as Chromium has no
Swift toolchain of its own: Xcode's swiftc, for the build's CPU."""

import argparse
import subprocess
import sys


def main():
  parser = argparse.ArgumentParser()
  parser.add_argument('--source', required=True)
  parser.add_argument('--output', required=True)
  parser.add_argument('--cpu', default='arm64')
  parser.add_argument('--min-macos', default='13.0')
  args = parser.parse_args()
  arch = 'x86_64' if args.cpu == 'x64' else 'arm64'
  return subprocess.call([
      'xcrun', '--sdk', 'macosx', 'swiftc', '-O', '-target',
      f'{arch}-apple-macos{args.min_macos}', args.source, '-o', args.output
  ])


if __name__ == '__main__':
  sys.exit(main())
