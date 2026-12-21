"""Builds BroSync's static library for Bro Mac (scripts/build-brosync.sh),
with Xcode's Swift compatibility libraries next to it (the Swift code asks
for them when linked), and a depfile: ninja builds it again when a Swift
file of the package changes."""

import glob
import os
import shutil
import subprocess
import sys


def main(output, depfile):
    here = os.path.dirname(os.path.realpath(__file__))
    root = os.path.normpath(os.path.join(here, '..', '..', '..'))
    package = os.path.join(root, 'ios', 'Packages', 'BroKit')
    subprocess.check_call(
        [os.path.join(root, 'scripts', 'build-brosync.sh'),
         os.path.abspath(output)])
    swiftc = subprocess.check_output(['xcrun', '-f', 'swiftc'], text=True).strip()
    toolchain = os.path.join(os.path.dirname(os.path.dirname(swiftc)),
                             'lib', 'swift', 'macosx')
    for library in glob.glob(os.path.join(toolchain, 'libswiftCompatibility*.a')):
        shutil.copy2(library, os.path.dirname(os.path.abspath(output)))
    sources = [os.path.join(package, 'Package.swift')] + sorted(
        glob.glob(os.path.join(package, 'Sources', '**', '*.swift'), recursive=True))
    with open(depfile, 'w') as f:
        f.write(output + ': ' + ' '.join(sources) + '\n')


if __name__ == '__main__':
    main(*sys.argv[1:])
