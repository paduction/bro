import BroKit
import SwiftUI

/// The first launch's tour (the prototype's): welcome, four animated
/// screens (Spaces, favorites, search, blocker), the end, which offers the
/// mini tutorials. Seen once; the settings replay it.
struct Onboarding: View {
  /// Done; true: the mini tutorials next.
  let finish: (Bool) -> Void
  /// 0: welcome, 1…4: the screens, 5: the end.
  /// `-bro-onboarding-step N` starts there (checking a screen).
  @State private var step: Int = {
    let arguments = ProcessInfo.processInfo.arguments
    guard let i = arguments.firstIndex(of: "-bro-onboarding-step"), i + 1 < arguments.count
    else { return 0 }
    return Int(arguments[i + 1]) ?? 0
  }()

  static let seenKey = "bro.onboarding.seen"
  static let blue = Color(red: 0, green: 0x57 / 255, blue: 1)
  static let text2 = Color(red: 0xB9 / 255, green: 0xBC / 255, blue: 0xD3 / 255)

  var body: some View {
    ZStack {
      RadialGradient(
        stops: [
          .init(color: Color(red: 0x17 / 255, green: 0x21 / 255, blue: 0x5A / 255), location: 0),
          .init(color: Color(red: 0x0A / 255, green: 0x0E / 255, blue: 0x28 / 255), location: 0.55),
          .init(color: Color(red: 0x07 / 255, green: 0x0A / 255, blue: 0x1C / 255), location: 1),
        ],
        center: .top, startRadius: 0, endRadius: 760)
        .ignoresSafeArea()
      switch step {
      case 0: welcome
      case 5: end
      default: screen
      }
    }
    .foregroundStyle(Color(red: 0xF3 / 255, green: 0xF4 / 255, blue: 0xFB / 255))
    .environment(\.colorScheme, .dark)
  }

  // MARK: - Welcome, end

  private var welcome: some View {
    VStack(spacing: 0) {
      Spacer()
      TraceLogo()
        .frame(width: 104, height: 112)
        .padding(.bottom, 40)
      // After the logo has formed, as on the Mac.
      Text("Bienvenue dans Bro")
        .fixedSize(horizontal: false, vertical: true)
        .font(.custom("Sora", size: 34).weight(.bold))
        .tracking(-0.85)
        .appear(.up, delay: 1.9, duration: 0.9)
      Text("Une minute pour découvrir l’essentiel.")
        .fixedSize(horizontal: false, vertical: true)
        .font(.custom("Sora", size: 16))
        .foregroundStyle(Self.text2)
        .padding(.top, 14)
        .appear(.up, delay: 2.1, duration: 0.9)
      Spacer()
      Spacer()
      primary(String(localized: "Commencer"), arrow: true) { go(1) }
        .appear(.up, delay: 2.35, duration: 0.9)
    }
    .multilineTextAlignment(.center)
    .padding(.horizontal, 32)
  }

  private var end: some View {
    VStack(spacing: 0) {
      Spacer()
      Image("BroGlyph")
        .resizable()
        .aspectRatio(contentMode: .fit)
        .frame(width: 96)
        .shadow(color: Color(red: 0.36, green: 0.49, blue: 1).opacity(0.45), radius: 20, y: 20)
        .padding(.bottom, 36)
        .appear(.pop)
        .floating()
      Text("C’est parti")
        .fixedSize(horizontal: false, vertical: true)
        .font(.custom("Sora", size: 34).weight(.bold))
        .tracking(-0.85)
        .appear(.up, delay: 0.2)
      Text("Bro est prêt. Six mini tutos vous montrent les gestes, en quelques secondes chacun.")
        .fixedSize(horizontal: false, vertical: true)
        .font(.custom("Sora", size: 16))
        .foregroundStyle(Self.text2)
        .padding(.top, 14)
        .appear(.up, delay: 0.35)
      Spacer()
      Spacer()
      primary(String(localized: "Voir les mini tutos"), arrow: true) { done(tutorials: true) }
        .appear(.up, delay: 0.5)
      Button { done(tutorials: false) } label: {
        Text("Ouvrir Bro")
          .font(.custom("Sora", size: 15).weight(.semibold))
          .foregroundStyle(Self.text2)
          .frame(maxWidth: .infinity, minHeight: 52)
          .contentShape(.rect)
      }
      .padding(.bottom, 8)
      .appear(.up, delay: 0.5)
    }
    .multilineTextAlignment(.center)
    .padding(.horizontal, 24)
  }

  private func done(tutorials: Bool) {
    UserDefaults.standard.set(true, forKey: Self.seenKey)
    finish(tutorials)
  }

  // MARK: - The four screens

  private var screen: some View {
    VStack(spacing: 0) {
      HStack {
        Spacer()
        Button { go(5) } label: {
          Text("Passer")
            .font(.custom("Sora", size: 14).weight(.medium))
            .foregroundStyle(Color(red: 0x90 / 255, green: 0x95 / 255, blue: 0xB2 / 255))
            .padding(.horizontal, 14)
            .frame(height: 34)
        }
      }
      .padding(.trailing, 16)
      ZStack {
        Ellipse()
          .fill(RadialGradient(colors: [Color(red: 0.36, green: 0.49, blue: 1).opacity(0.28), .clear],
                               center: .center, startRadius: 0, endRadius: 190))
          .padding(.horizontal, 20)
          .padding(.vertical, -20)
        // Smaller when the screen is short or the text large: the texts
        // below are never cut.
        GeometryReader { geometry in
          Group {
            switch step {
            case 1: SpacesDemo()
            case 2: FavoritesDemo()
            case 3: SearchDemo()
            default: ShieldDemo()
            }
          }
          .scaleEffect(min(1, geometry.size.height / 380))
          .frame(width: geometry.size.width, height: geometry.size.height)
        }
        .id(step)
        .transition(.opacity)
      }
      .frame(minHeight: 200, maxHeight: 380)
      .padding(.top, 12)
      VStack(alignment: .leading, spacing: 12) {
        let (kicker, title, text) = Self.texts[step - 1]
        Text(kicker)
          .font(.custom("Sora", size: 12).weight(.semibold))
          .tracking(3.4)
          .textCase(.uppercase)
          .foregroundStyle(Color(red: 0xA9 / 255, green: 0xB8 / 255, blue: 1))
        Text(title)
          .font(.custom("Sora", size: 28).weight(.bold))
          .tracking(-0.7)
          .fixedSize(horizontal: false, vertical: true)
        Text(text)
          .font(.custom("Sora", size: 15))
          .lineSpacing(5)
          .foregroundStyle(Self.text2)
          .fixedSize(horizontal: false, vertical: true)
      }
      .id("text\(step)")
      .appear(.up, duration: 0.6)
      .frame(maxWidth: .infinity, alignment: .leading)
      .padding(.horizontal, 28)
      .padding(.top, 26)
      // What's left after the demo has had its share.
      Spacer(minLength: 0).layoutPriority(-1)
      HStack(spacing: 6) {
        ForEach(1...4, id: \.self) { i in
          Capsule()
            .fill(i == step ? .white : i < step ? .white.opacity(0.5) : .white.opacity(0.18))
            .frame(width: i == step ? 28 : 12, height: 4)
            .padding(.vertical, 8)
            .onTapGesture { go(i) }
        }
      }
      .animation(.timingCurve(0.2, 0, 0, 1, duration: 0.3), value: step)
      .padding(.bottom, 12)
      primary(step == 4 ? String(localized: "Terminer") : String(localized: "Continuer"),
              arrow: true) { go(step + 1) }
        .padding(.horizontal, 24)
    }
    .contentShape(.rect)
    .gesture(DragGesture(minimumDistance: 30).onEnded { value in
      if value.translation.width < -50 { go(step + 1) }
      if value.translation.width > 50, step > 1 { go(step - 1) }
    })
  }

  static let texts: [(String, String, String)] = [
    (String(localized: "Spaces"), String(localized: "Un Space par contexte"),
     String(localized: "Séparez perso, travail et projets. Dans la vue Onglets, glissez l’écran vers la gauche ou la droite pour changer de Space : la couleur suit.")),
    (String(localized: "Boutons"), String(localized: "Vos sites favoris en boutons"),
     String(localized: "Ils restent en haut de la vue Onglets, dans tous les Spaces, et affichent leurs notifications.")),
    (String(localized: "Recherche"), String(localized: "Une seule recherche"),
     String(localized: "Touchez l’adresse : onglets de tous les Spaces, historique et actions, au même endroit. Un onglet déjà ouvert est rouvert, pas dupliqué.")),
    (String(localized: "Anti-pub"), String(localized: "Pubs et traqueurs bloqués"),
     String(localized: "Le bouclier compte ce qui est bloqué sur la page. Touchez-le pour faire une exception sur un site.")),
  ]

  private func go(_ next: Int) {
    withAnimation(.easeOut(duration: 0.25)) { step = max(0, min(5, next)) }
  }

  private func primary(_ label: String, arrow: Bool, action: @escaping () -> Void)
    -> some View
  {
    Button(action: action) {
      HStack(spacing: 10) {
        Text(label).font(.custom("Sora", size: 16).weight(.semibold))
        if arrow { Image(systemName: "arrow.right").font(.system(size: 15, weight: .semibold)) }
      }
      .foregroundStyle(.white)
      .frame(maxWidth: .infinity, minHeight: 56)
      .background(Self.blue, in: .capsule)
      .shadow(color: Self.blue.opacity(0.45), radius: 15, y: 10)
    }
    .buttonStyle(.plain)
    .padding(.bottom, 18)
  }
}

// MARK: - Animations

private struct Appear: ViewModifier {
  enum Kind { case up, pop }
  let kind: Kind
  let delay: Double
  let duration: Double
  @State private var shown = false

  func body(content: Content) -> some View {
    content
      .opacity(shown ? 1 : 0)
      .offset(y: kind == .up && !shown ? 14 : 0)
      .blur(radius: kind == .up && !shown ? 6 : 0)
      .scaleEffect(kind == .pop && !shown ? 0.4 : 1)
      .onAppear {
        withAnimation(kind == .pop
          ? .spring(response: duration * 0.7, dampingFraction: 0.55).delay(delay)
          : .timingCurve(0.22, 1, 0.36, 1, duration: duration).delay(delay)) {
          shown = true
        }
      }
  }
}

/// The logo drawing itself (the Mac's welcome, app/onboarding): its two
/// shapes' outlines are traced, the fill comes in, the outlines go.
private struct TraceLogo: View {
  static let pill = SVGPath("M0 405.11C0 317.357 70.4885 246.219 157.44 246.219H367.761C454.05 246.219 524 317.418 524 404.501C524 492.254 453.512 564 366.56 564H48.0734C21.5232 564 0 542.279 0 515.484V405.11Z")
  static let wave = SVGPath("M0.042252 157.679C0.0414687 70.5954 69.9921 0 156.281 0H339.814C402.398 0 453.133 51.2016 453.133 114.362C453.133 172.56 416.355 224.106 361.908 243.28C264.094 277.727 222.55 296.289 162.246 343.252C85.9298 402.684 41.0715 474.852 5.46552 537.316C4.89919 538.31 1.19573 528.826 0.0455032 519.123L0.042252 157.679Z")
  static let pillGradient = gradient((566.064, 277.755), (211.069, 136.343), [
    (0, Color(red: 0xF8 / 255, green: 0xE9 / 255, blue: 1)),
    (0.24, Color(red: 0xEB / 255, green: 0xC7 / 255, blue: 0xF9 / 255)),
    (1, Color(red: 0x11 / 255, green: 0x51 / 255, blue: 0xF4 / 255)),
  ])
  static let waveGradient = gradient((401.413, 231.058), (19.5168, 83.6329), [
    (0, Color(red: 0xEB / 255, green: 0xC7 / 255, blue: 0xF9 / 255)),
    (1, Color(red: 0x11 / 255, green: 0x51 / 255, blue: 0xF4 / 255)),
  ])
  static let sheen = gradient((453.092, 110.374), (134.679, 105.222), [
    (0, .white), (1, Color(white: 0.6, opacity: 0)),
  ])

  struct Frame {
    var pill = 0.0, wave = 0.0, fill = 0.0, outline = 1.0
  }

  @State private var started = false

  var body: some View {
    GeometryReader { geometry in
      let line = 9 * geometry.size.width / 524
      let stroke = StrokeStyle(lineWidth: line, lineCap: .round, lineJoin: .round)
      ZStack {}
        .frame(width: geometry.size.width, height: geometry.size.height)
        .keyframeAnimator(initialValue: Frame(), trigger: started) { _, frame in
          ZStack {
            ZStack {
              Self.pill.fill(Self.pillGradient)
              Self.wave.fill(Self.waveGradient)
              Self.wave.fill(Self.sheen).opacity(0.4)
            }
            .shadow(color: Color(red: 0.36, green: 0.49, blue: 1).opacity(0.45), radius: 20, y: 20)
            .opacity(frame.fill)
            ZStack {
              Self.pill.trim(from: 0, to: frame.pill).stroke(Self.pillGradient, style: stroke)
              Self.wave.trim(from: 0, to: frame.wave).stroke(Self.waveGradient, style: stroke)
            }
            .opacity(frame.outline)
          }
        } keyframes: { _ in
          let draw = UnitCurve.bezier(startControlPoint: UnitPoint(x: 0.65, y: 0),
                                      endControlPoint: UnitPoint(x: 0.35, y: 1))
          KeyframeTrack(\.pill) {
            LinearKeyframe(1, duration: 1.35, timingCurve: draw)
          }
          KeyframeTrack(\.wave) {
            LinearKeyframe(0, duration: 0.25)
            LinearKeyframe(1, duration: 1.35, timingCurve: draw)
          }
          KeyframeTrack(\.fill) {
            LinearKeyframe(0, duration: 1.25)
            LinearKeyframe(1, duration: 0.7, timingCurve: .easeOut)
          }
          KeyframeTrack(\.outline) {
            LinearKeyframe(1, duration: 1.75)
            LinearKeyframe(0, duration: 0.5, timingCurve: .easeIn)
          }
        }
    }
    .aspectRatio(524 / 564, contentMode: .fit)
    .onAppear { started = true }
    .accessibilityHidden(true)
  }

  /// An SVG gradient (user space on the 524 × 564 logo) as SwiftUI's.
  private static func gradient(_ from: (Double, Double), _ to: (Double, Double),
                               _ stops: [(Double, Color)]) -> LinearGradient {
    LinearGradient(stops: stops.map { .init(color: $0.1, location: $0.0) },
                   startPoint: UnitPoint(x: from.0 / 524, y: from.1 / 564),
                   endPoint: UnitPoint(x: to.0 / 524, y: to.1 / 564))
  }
}

/// An SVG path (absolute M, L, H, V, C, Z), scaled from the logo's 524 × 564
/// box to the frame.
private struct SVGPath: Shape {
  private let path: Path

  init(_ data: String) {
    var tokens: [String] = []
    var number = ""
    for character in data {
      if character.isLetter && character != "e" {
        if !number.isEmpty { tokens.append(number); number = "" }
        tokens.append(String(character))
      } else if character == " " || character == "," {
        if !number.isEmpty { tokens.append(number); number = "" }
      } else if character == "-", !number.isEmpty, number.last != "e" {
        tokens.append(number)
        number = "-"
      } else {
        number.append(character)
      }
    }
    if !number.isEmpty { tokens.append(number) }
    var path = Path()
    var index = 0
    var command = "M"
    var current = CGPoint.zero
    func next() -> CGFloat {
      defer { index += 1 }
      return CGFloat(Double(tokens[index]) ?? 0)
    }
    while index < tokens.count {
      if let first = tokens[index].first, first.isLetter {
        command = tokens[index]
        index += 1
        if command == "Z" { path.closeSubpath(); continue }
      }
      switch command {
      case "M": current = CGPoint(x: next(), y: next()); path.move(to: current); command = "L"
      case "L": current = CGPoint(x: next(), y: next()); path.addLine(to: current)
      case "H": current.x = next(); path.addLine(to: current)
      case "V": current.y = next(); path.addLine(to: current)
      case "C":
        let c1 = CGPoint(x: next(), y: next()), c2 = CGPoint(x: next(), y: next())
        current = CGPoint(x: next(), y: next())
        path.addCurve(to: current, control1: c1, control2: c2)
      default: index += 1
      }
    }
    self.path = path
  }

  func path(in rect: CGRect) -> Path {
    path.applying(CGAffineTransform(translationX: rect.minX, y: rect.minY)
      .scaledBy(x: rect.width / 524, y: rect.height / 564))
  }
}

private struct Floating: ViewModifier {
  @State private var up = false

  func body(content: Content) -> some View {
    content
      .offset(y: up ? -8 : 0)
      .onAppear {
        withAnimation(.easeInOut(duration: 2.5).repeatForever().delay(0.7)) { up = true }
      }
  }
}

extension View {
  fileprivate func appear(_ kind: Appear.Kind, delay: Double = 0, duration: Double = 0.8)
    -> some View
  {
    modifier(Appear(kind: kind, delay: delay, duration: duration))
  }

  fileprivate func floating() -> some View { modifier(Floating()) }
}

// MARK: - Demos (the prototype's, 300 × 360)

private let demoGround = Color(red: 0x16 / 255, green: 0x1C / 255, blue: 0x3D / 255)
private let demoLine = Color(red: 0x23 / 255, green: 0x2A / 255, blue: 0x55 / 255)
private let demoText2 = Color(red: 0x90 / 255, green: 0x95 / 255, blue: 0xB2 / 255)

private struct DemoCard<Content: View>: View {
  @ViewBuilder var content: Content

  var body: some View {
    content
      .frame(width: 300, height: 360)
      .background(demoGround)
      .clipShape(.rect(cornerRadius: 30))
      .overlay(RoundedRectangle(cornerRadius: 30).strokeBorder(.white.opacity(0.07), lineWidth: 1))
      .shadow(color: .black.opacity(0.45), radius: 40, y: 30)
  }
}

private func line(_ width: CGFloat, height: CGFloat = 8) -> some View {
  Capsule().fill(demoLine).frame(width: width, height: height)
}

private func icon(_ host: String, _ size: CGFloat) -> some View {
  SiteIcon(url: URL(string: "https://" + host), size: size, radius: size / 4)
}

/// A loop over `durations` (seconds), the index of the current step.
private struct Loop<Content: View>: View {
  let durations: [Double]
  @ViewBuilder var content: (Int) -> Content
  @State private var index = 0

  var body: some View {
    content(index)
      .task {
        while !Task.isCancelled {
          try? await Task.sleep(for: .seconds(durations[index]))
          withAnimation(.timingCurve(0.22, 1, 0.36, 1, duration: 0.45)) {
            index = (index + 1) % durations.count
          }
        }
      }
  }
}

private struct SpacesDemo: View {
  static let spaces = [(String(localized: "Perso"), 295, "timeout.com"),
                       (String(localized: "Travail"), 250, "github.com"),
                       (String(localized: "Projet client"), 155, "figma.com")]

  var body: some View {
    Loop(durations: [2, 2, 2]) { i in
      let (name, hue, host) = Self.spaces[i]
      let accent = Color(OKLCH.accent(hue: hue))
      DemoCard {
        ZStack(alignment: .top) {
          VStack(alignment: .leading, spacing: 12) {
            RoundedRectangle(cornerRadius: 16).fill(accent.opacity(0.45)).frame(height: 130)
            line(214); line(246); line(160)
          }
          .padding(16)
          .padding(.top, 4)
          VStack(spacing: 10) {
            Spacer()
            HStack(spacing: 7) {
              Circle().fill(accent).frame(width: 8, height: 8)
              Text(name).font(.system(size: 13, weight: .semibold))
            }
            .padding(.horizontal, 12)
            .frame(height: 28)
            .background(.white.opacity(0.08), in: .capsule)
            .id(name)
            .transition(.opacity.combined(with: .offset(y: 14)))
            VStack(spacing: 5) {
              Text(host).font(.system(size: 14, weight: .medium))
              HStack(spacing: 4) {
                ForEach(0..<3, id: \.self) { k in
                  Capsule().fill(k == i ? .white : .white.opacity(0.35))
                    .frame(width: k == i ? 14 : 4, height: 4)
                }
              }
            }
            .frame(maxWidth: .infinity, minHeight: 48)
            .background(accent.mix(with: demoLine, by: 0.7), in: .capsule)
            .padding(.horizontal, 14)
            .padding(.bottom, 22)
          }
          SwipeFinger().id(i)
        }
      }
    }
  }
}

/// A finger sliding left across the bar.
private struct SwipeFinger: View {
  @State private var moved = false

  var body: some View {
    Circle()
      .fill(.white.opacity(0.55))
      .frame(width: 28, height: 28)
      .overlay(Circle().stroke(.white.opacity(0.12), lineWidth: 6))
      .offset(x: moved ? 64 - 110 : 64, y: 360 / 2 - 46)
      .opacity(moved ? 0 : 1)
      .onAppear {
        withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 1.1).delay(0.3)) { moved = true }
      }
  }
}

private struct FavoritesDemo: View {
  static let favorites = ["mail.google.com", "calendar.google.com", "youtube.com",
                          "web.whatsapp.com", "notion.so"]
  static let rows: [(String, CGFloat)] = [("timeout.com", 0.7), ("youtube.com", 0.58),
                                          ("fr.wikipedia.org", 0.76), ("meteofrance.com", 0.5)]

  var body: some View {
    Loop(durations: [1.1, 1.3, 2.4]) { i in
      DemoCard {
        VStack(alignment: .leading, spacing: 18) {
          HStack(spacing: 7) {
            ForEach(Array(Self.favorites.enumerated()), id: \.offset) { k, host in
              let badge = k == 0 && i >= 1 ? 3 : k == 3 && i >= 2 ? 2 : 0
              icon(host, 22)
                .frame(maxWidth: .infinity, minHeight: 50)
                .background(.white.opacity(0.08), in: .rect(cornerRadius: 15))
                .overlay(alignment: .topTrailing) {
                  if badge > 0 {
                    Text("\(badge)")
                      .font(.system(size: 11, weight: .semibold))
                      .frame(minWidth: 18, minHeight: 18)
                      .background(Color(OKLCH(0.6, 0.2, 25)), in: .capsule)
                      .offset(x: 4, y: -4)
                      .transition(.scale(scale: 0.4).combined(with: .opacity))
                  }
                }
            }
          }
          Text("Aujourd’hui").font(.system(size: 12, weight: .semibold)).foregroundStyle(demoText2)
          VStack(spacing: 0) {
            ForEach(Self.rows, id: \.0) { host, w in
              HStack(spacing: 12) {
                icon(host, 18)
                line(200 * w)
                Spacer(minLength: 0)
              }
              .padding(.horizontal, 14)
              .frame(height: 44)
            }
          }
          .padding(.vertical, 4)
          .background(.white.opacity(0.05), in: .rect(cornerRadius: 18))
          Spacer(minLength: 0)
        }
        .padding(18)
      }
    }
  }
}

private struct SearchDemo: View {
  static let typed = "lisb"
  static let results: [(host: String, title: AttributedString, place: String)] = [
    ("timeout.com", found(String(localized: "Les meilleurs cafés de Lisbonne")),
     String(localized: "Perso")),
    ("skyscanner.fr", found(String(localized: "Vols Paris → Lisbonne")),
     String(localized: "Perso · Voyage à Lisbonne")),
    ("carris.pt", found(String(localized: "Lisbonne — réseau de transports")),
     String(localized: "Historique · hier")),
  ]

  /// The title with what is typed in bold ("Lisbonne", "Lisbon").
  private static func found(_ title: String) -> AttributedString {
    var text = AttributedString(title)
    if let range = text.range(of: typed, options: .caseInsensitive) {
      text[range].inlinePresentationIntent = .stronglyEmphasized
    }
    return text
  }

  var body: some View {
    Loop(durations: [0.7, 0.26, 0.26, 0.26, 2.6]) { i in
      DemoCard {
        ZStack(alignment: .top) {
          VStack(spacing: 6) {
            if i >= 3 {
              ForEach(Array(Self.results.enumerated()), id: \.offset) { k, r in
                HStack(spacing: 10) {
                  icon(r.host, 18)
                  VStack(alignment: .leading, spacing: 2) {
                    Text(r.title)
                      .font(.system(size: 13)).lineLimit(1)
                    Text(r.place).font(.system(size: 11)).foregroundStyle(demoText2)
                  }
                  Spacer(minLength: 0)
                }
                .padding(.horizontal, 12)
                .frame(height: 50)
                .background(k == 0 ? Color(red: 124 / 255, green: 108 / 255, blue: 1).opacity(0.22)
                              : .white.opacity(0.05),
                            in: .rect(cornerRadius: 14))
                .transition(.opacity.combined(with: .offset(y: 14)))
              }
            }
          }
          .padding(.horizontal, 14)
          .padding(.top, 16)
          VStack(spacing: 0) {
            Spacer()
            HStack(spacing: 1) {
              Text(String(Self.typed.prefix(i))).font(.system(size: 15))
              Caret()
              Spacer()
            }
            .padding(.horizontal, 16)
            .frame(height: 42)
            .background(.white.opacity(0.1), in: .capsule)
            .overlay(Capsule().strokeBorder(Color(red: 169 / 255, green: 184 / 255, blue: 1).opacity(0.5), lineWidth: 1.5))
            .padding(.horizontal, 14)
            .padding(.bottom, 128 - 116)
            VStack(spacing: 7) {
              ForEach([10, 10, 7], id: \.self) { n in
                HStack(spacing: 5) {
                  ForEach(0..<n, id: \.self) { _ in
                    RoundedRectangle(cornerRadius: 5).fill(.white.opacity(0.13))
                      .frame(width: 22, height: 28)
                  }
                }
              }
            }
            .frame(maxWidth: .infinity, minHeight: 116)
            .background(.white.opacity(0.05))
          }
        }
      }
    }
  }
}

private struct Caret: View {
  @State private var on = true

  var body: some View {
    RoundedRectangle(cornerRadius: 1)
      .fill(Color(red: 169 / 255, green: 184 / 255, blue: 1))
      .frame(width: 2, height: 18)
      .opacity(on ? 1 : 0)
      .onAppear {
        withAnimation(.linear(duration: 0.01).delay(0.5).repeatForever()) { on = false }
      }
  }
}

private struct ShieldDemo: View {
  @State private var n = 0

  var body: some View {
    let a = min(n, 14)
    let t = Int((Double(a) * 9 / 14).rounded())
    DemoCard {
      ZStack(alignment: .top) {
        VStack(alignment: .leading, spacing: 10) {
          line(160, height: 12)
          ad(gone: a >= 5)
          line(246); line(224)
          ad(gone: a >= 11)
          line(188)
        }
        .padding(16)
        .padding(.top, 2)
        VStack(spacing: 0) {
          Spacer()
          HStack(spacing: 8) {
            stat(a, String(localized: "Publicités bloquées"))
            stat(t, String(localized: "Traqueurs bloqués"))
          }
          .padding(.horizontal, 14)
          .padding(.bottom, 14)
          HStack(spacing: 8) {
            Image(systemName: "shield").font(.system(size: 15, weight: .semibold))
            Text("\(a)").font(.system(size: 13, weight: .semibold)).monospacedDigit()
              .frame(minWidth: 18, alignment: .leading)
            Text("timeout.com").font(.system(size: 14, weight: .medium))
              .frame(maxWidth: .infinity)
              .padding(.trailing, 34)
          }
          .foregroundStyle(Color(red: 201 / 255, green: 184 / 255, blue: 1))
          .padding(.horizontal, 16)
          .frame(height: 48)
          .background(Color(OKLCH.accent(hue: 295)).mix(with: demoLine, by: 0.7), in: .capsule)
          .padding(.horizontal, 14)
          .padding(.bottom, 20)
        }
      }
    }
    .task {
      while !Task.isCancelled {
        try? await Task.sleep(for: .milliseconds(n < 14 ? 120 : 100))
        withAnimation(.timingCurve(0.2, 0, 0, 1, duration: 0.35)) {
          n = n >= 40 ? 0 : n + 1
        }
      }
    }
  }

  private func ad(gone: Bool) -> some View {
    Text("publicité")
      .font(.system(size: 10, design: .monospaced))
      .foregroundStyle(Color(red: 201 / 255, green: 163 / 255, blue: 217 / 255))
      .frame(maxWidth: .infinity, minHeight: gone ? 0 : 54)
      .background(Color(red: 0x3A / 255, green: 0x23 / 255, blue: 0x47 / 255))
      .clipShape(.rect(cornerRadius: 12))
      .frame(height: gone ? 0 : 54)
      .opacity(gone ? 0 : 1)
      .padding(.top, gone ? -10 : 0)
  }

  private func stat(_ value: Int, _ label: String) -> some View {
    VStack(alignment: .leading, spacing: 2) {
      Text("\(value)").font(.system(size: 24, weight: .semibold)).monospacedDigit()
      Text(label).font(.system(size: 11)).foregroundStyle(demoText2)
    }
    .padding(.horizontal, 12)
    .padding(.vertical, 10)
    .frame(maxWidth: .infinity, alignment: .leading)
    .background(.white.opacity(0.06), in: .rect(cornerRadius: 16))
  }
}
