import SwiftUI

/// The prototype's bottom sheet: a rounded card above the home indicator,
/// over a dimmed page.
struct BroSheet<Content: View>: View {
  var onDismiss: () -> Void
  var spacing: CGFloat = 14
  @ViewBuilder var content: Content

  var body: some View {
    ZStack(alignment: .bottom) {
      Color.black.opacity(0.22)
        .background(.ultraThinMaterial.opacity(0.3))
        .ignoresSafeArea()
        .onTapGesture(perform: onDismiss)
        .transition(.opacity)
      VStack(spacing: spacing) {
        Capsule()
          .fill(Theme.fg3.opacity(0.5))
          .frame(width: 36, height: 5)
        content
      }
      .padding(.top, 10)
      .padding(.horizontal, 16)
      .padding(.bottom, 28)
      .frame(maxWidth: .infinity)
      .background(Theme.group, in: .rect(cornerRadius: 46))
      .shadow(color: .black.opacity(0.18), radius: 20, y: -10)
      .padding(8)
      .transition(.move(edge: .bottom))
      .gesture(
        DragGesture().onEnded { value in
          if value.translation.height > 80 { onDismiss() }
        })
    }
    .ignoresSafeArea(.container, edges: .bottom)
  }
}

/// A sheet's title row: an icon, a title and a subtitle, a close button.
struct SheetHeader<Icon: View>: View {
  let title: String
  var subtitle: String?
  var onClose: () -> Void
  @ViewBuilder var icon: Icon

  var body: some View {
    HStack(spacing: 12) {
      icon
      VStack(alignment: .leading, spacing: 2) {
        Text(title)
          .font(.system(size: 18, weight: .semibold))
          .lineLimit(1)
        if let subtitle {
          Text(subtitle)
            .font(.system(size: 14))
            .foregroundStyle(Theme.fg2)
            .lineLimit(1)
        }
      }
      .frame(maxWidth: .infinity, alignment: .leading)
      CloseButton(action: onClose)
    }
    .padding(.horizontal, 4)
    .padding(.top, 4)
  }
}

struct CloseButton: View {
  let action: () -> Void

  var body: some View {
    Button(action: action) {
      Image(systemName: "xmark")
        .font(.system(size: 13, weight: .bold))
        .foregroundStyle(Theme.fg2)
        .frame(width: 32, height: 32)
        .background(Theme.field, in: .circle)
    }
    .accessibilityLabel(Text("Fermer"))
  }
}

/// A sheet's top row: Annuler, the title, the action.
struct EditorHeader: View {
  let title: String
  let action: String
  let canSave: Bool
  let accent: Color
  let onCancel: () -> Void
  let onSave: () -> Void

  var body: some View {
    ZStack {
      Text(title).font(.system(size: 17, weight: .semibold))
      HStack {
        Button(String(localized: "Annuler"), action: onCancel)
          .font(.system(size: 17))
          .foregroundStyle(accent)
        Spacer()
        Button(action, action: onSave)
          .font(.system(size: 17, weight: .semibold))
          .foregroundStyle(canSave ? accent : Theme.fg3)
          .disabled(!canSave)
      }
    }
    .padding(.horizontal, 4)
  }
}

/// A group of rows on a cell-colored card.
struct Card<Content: View>: View {
  var radius: CGFloat = 22
  @ViewBuilder var content: Content

  var body: some View {
    VStack(spacing: 0) { content }
      .background(Theme.cell, in: .rect(cornerRadius: radius))
      .clipShape(.rect(cornerRadius: radius))
  }
}

/// A row of a card: an icon, a label, maybe a value; 52 pt high.
struct CardRow<Trailing: View>: View {
  var icon: String?
  /// A drawn icon (the private mask) in the SF icon's place.
  var customIcon: AnyView?
  let label: String
  var color: Color = Theme.fg
  var action: (() -> Void)?
  @ViewBuilder var trailing: Trailing

  var body: some View {
    let row = HStack(spacing: 12) {
      if let customIcon {
        customIcon.frame(width: 20)
      } else if let icon {
        Image(systemName: icon)
          .font(.system(size: 17))
          .frame(width: 20)
      }
      Text(label)
        .font(.system(size: 16))
        .frame(maxWidth: .infinity, alignment: .leading)
      trailing
    }
    .foregroundStyle(color)
    .padding(.horizontal, 16)
    .frame(height: 52)
    .contentShape(.rect)
    if let action {
      Button(action: action) { row }.buttonStyle(.pressHighlight)
    } else {
      row
    }
  }
}

extension CardRow where Trailing == EmptyView {
  init(icon: String? = nil, customIcon: AnyView? = nil, label: String,
       color: Color = Theme.fg, action: (() -> Void)? = nil) {
    self.init(icon: icon, customIcon: customIcon, label: label, color: color,
              action: action) {
      EmptyView()
    }
  }
}

/// A hairline between rows, from `inset`.
struct Hairline: View {
  var inset: CGFloat = 0

  var body: some View {
    Theme.hair.frame(height: 0.5).padding(.leading, inset)
  }
}

/// A pressed row shows the field color.
struct PressHighlight: ButtonStyle {
  func makeBody(configuration: Configuration) -> some View {
    configuration.label
      .background(configuration.isPressed ? Theme.field : .clear, in: .rect)
  }
}

extension ButtonStyle where Self == PressHighlight {
  static var pressHighlight: PressHighlight { PressHighlight() }
}

/// The prototype's centered confirmation: a title, a text, stacked buttons.
struct BroAlert: View {
  struct Choice {
    let label: String
    var role: ButtonRole?
    var bold = false
    let action: () -> Void
  }

  let title: String
  let message: String
  let choices: [Choice]
  let accent: Color

  var body: some View {
    ZStack {
      Color.black.opacity(0.3).ignoresSafeArea()
      VStack(spacing: 0) {
        VStack(spacing: 6) {
          Text(title).font(.system(size: 17, weight: .semibold))
          Text(message)
            .font(.system(size: 14))
            .foregroundStyle(Theme.fg2)
            .lineSpacing(2)
        }
        .multilineTextAlignment(.center)
        .padding(EdgeInsets(top: 20, leading: 18, bottom: 18, trailing: 18))
        ForEach(choices.indices, id: \.self) { i in
          let choice = choices[i]
          Hairline()
          Button(action: choice.action) {
            Text(choice.label)
              .font(.system(size: 17,
                            weight: choice.bold ? .semibold : .regular))
              .foregroundStyle(choice.role == .destructive ? Theme.danger : accent)
              .frame(maxWidth: .infinity, minHeight: 48)
              .contentShape(.rect)
          }
          .buttonStyle(.pressHighlight)
        }
      }
      .frame(width: 286)
      .background(Theme.cell, in: .rect(cornerRadius: 24))
      .clipShape(.rect(cornerRadius: 24))
      .shadow(color: .black.opacity(0.3), radius: 30, y: 20)
    }
    .transition(.opacity)
  }
}

/// The prototype's floating menu: a card of 52 pt rows.
struct PopMenu<Content: View>: View {
  var width: CGFloat = 252
  @ViewBuilder var content: Content

  var body: some View {
    VStack(spacing: 0) { content }
      .frame(width: width)
      .background(Theme.cell, in: .rect(cornerRadius: 22))
      .clipShape(.rect(cornerRadius: 22))
      .shadow(color: .black.opacity(0.25), radius: 25, y: 18)
  }
}

/// A Space chip: its dot and name.
struct SpaceChip: View {
  let name: String
  let color: Color
  var selected = false
  var dimmed = false
  let action: () -> Void

  var body: some View {
    Button(action: action) {
      HStack(spacing: 7) {
        Circle().fill(color).frame(width: 9, height: 9)
        Text(name).font(.system(size: 15))
      }
      .foregroundStyle(Theme.fg)
      .padding(.horizontal, 13)
      .frame(height: 36)
      .background(selected ? Theme.field : .clear, in: .capsule)
      .overlay(Capsule().strokeBorder(Theme.hair, lineWidth: 1))
      .opacity(dimmed ? 0.45 : 1)
    }
    .buttonStyle(.plain)
  }
}

/// The private browsing mask (the prototype's icon).
struct MaskShape: Shape {
  func path(in rect: CGRect) -> Path {
    let s = min(rect.width, rect.height) / 24
    func p(_ x: CGFloat, _ y: CGFloat) -> CGPoint {
      CGPoint(x: rect.minX + x * s, y: rect.minY + y * s)
    }
    var path = Path()
    path.move(to: p(3, 9.5))
    path.addQuadCurve(to: p(5.5, 7), control: p(3, 7))
    path.addLine(to: p(18.5, 7))
    path.addQuadCurve(to: p(21, 9.5), control: p(21, 7))
    path.addCurve(to: p(16, 16), control1: p(21, 13), control2: p(18.8, 16))
    path.addCurve(to: p(12, 14.4), control1: p(14.2, 16), control2: p(13.4, 14.4))
    path.addCurve(to: p(8, 16), control1: p(10.6, 14.4), control2: p(9.8, 16))
    path.addCurve(to: p(3, 9.5), control1: p(5.2, 16), control2: p(3, 13))
    path.closeSubpath()
    return path
  }
}

struct MaskIcon: View {
  var size: CGFloat = 17

  var body: some View {
    ZStack {
      MaskShape().stroke(style: StrokeStyle(lineWidth: size / 12,
                                            lineJoin: .round))
      Circle().frame(width: size * 0.11, height: size * 0.11)
        .offset(x: -size * 0.15, y: -size * 0.04)
      Circle().frame(width: size * 0.11, height: size * 0.11)
        .offset(x: size * 0.15, y: -size * 0.04)
    }
    .frame(width: size, height: size)
  }
}

/// The short confirmation (RootView places it).
struct ToastView: View {
  let text: String

  var body: some View {
    Text(text)
      .font(.system(size: 15, weight: .medium))
      .lineLimit(1)
      .padding(.horizontal, 18)
      .frame(height: 40)
      .glassEffect(.regular, in: .capsule)
  }
}
