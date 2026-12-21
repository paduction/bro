// The Dock's images of the icons one can choose (Réglages de Bro › Apparence ›
// Icône de Bro), from the 1024 px PNGs exported from the Figma file
// ("Logo/Icône au choix"; the same drawings as icons/*.svg):
//
//   swift app/branding/dock-icons.swift <exported PNGs> app/dock_tile/icons
//
// Each drawing is cut to the shape macOS gives its icons and put on its
// grid: 824 of 1024, centered. No shadow: the logo never has one ("verre" has a
// glow of its own colors, in its drawing).
import AppKit
import SwiftUI

let size = 512
let body = CGFloat(size) * 824 / 1024
// Measured against the system's own icons (macOS 26).
let radius = body * (CommandLine.arguments.count > 3 ? Double(CommandLine.arguments[3])! : 0.2637)
let source = URL(fileURLWithPath: CommandLine.arguments[1])
let target = URL(fileURLWithPath: CommandLine.arguments[2])

for file in try FileManager.default.contentsOfDirectory(
  at: source, includingPropertiesForKeys: nil) where file.pathExtension == "png" {
  let image = NSImage(contentsOf: file)!
    .cgImage(forProposedRect: nil, context: nil, hints: nil)!
  let context = CGContext(
    data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0,
    space: CGColorSpace(name: CGColorSpace.sRGB)!,
    bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
  context.interpolationQuality = .high
  let origin = (CGFloat(size) - body) / 2
  let box = CGRect(x: origin, y: origin, width: body, height: body)
  context.addPath(
    RoundedRectangle(cornerRadius: radius, style: .continuous).path(in: box).cgPath)
  context.clip()
  context.draw(image, in: box)
  let data = NSBitmapImageRep(cgImage: context.makeImage()!)
    .representation(using: .png, properties: [:])!
  try data.write(to: target.appendingPathComponent(file.lastPathComponent))
}
