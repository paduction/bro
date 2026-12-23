import XCTest

/// The Tabs view's gestures, on the demo data (`-bro-demo`).
final class TabsViewTests: XCTestCase {
  var app: XCUIApplication!
  /// The tests look for the French texts, whatever the simulator speaks.
  /// And without the gestures' sounds: the Mac would play them.
  private static let french = ["-AppleLanguages", "(fr)", "-AppleLocale", "fr_FR",
                               "-bro.sounds", "NO"]

  override func setUp() {
    continueAfterFailure = false
    app = XCUIApplication()
    app.launchArguments = ["-bro-demo"] + Self.french
    app.launch()
  }

  private func openTabs() {
    let button = app.buttons["Onglets"]
    XCTAssertTrue(button.waitForExistence(timeout: 10))
    button.tap()
    XCTAssertTrue(app.staticTexts["Épinglés"].waitForExistence(timeout: 5))
  }

  /// The row of a tab or pinned site, by its title.
  private func row(_ title: String) -> XCUIElement {
    app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", title))
      .firstMatch
  }

  /// The match on screen (the neighbor Spaces' pages, and the actions
  /// behind each row, have the same texts), nearest to `y` if given.
  private func onScreen(_ query: XCUIElementQuery, near y: CGFloat? = nil) -> XCUIElement? {
    let screen = app.frame
    let shown = query.allElementsBoundByIndex.filter {
      $0.exists && screen.contains(CGPoint(x: $0.frame.midX, y: $0.frame.midY))
    }
    guard let y else { return shown.first }
    return shown.min { abs($0.frame.midY - y) < abs($1.frame.midY - y) }
  }

  /// A sideways swipe on the shown Space's « Épinglés » title (the neighbor
  /// Spaces' pages are there too, off screen).
  private func swipePage(left: Bool) {
    let title = onScreen(app.staticTexts.matching(identifier: "Épinglés"))
    XCTAssertNotNil(title)
    guard let frame = title?.frame else { return }
    let origin = app.coordinate(withNormalizedOffset: .zero)
    let from = origin.withOffset(CGVector(dx: app.frame.midX, dy: frame.midY))
    let to = from.withOffset(CGVector(dx: left ? -200 : 200, dy: 0))
    from.press(forDuration: 0.05, thenDragTo: to, withVelocity: 1000,
               thenHoldForDuration: 0)
  }

  func testSwipeChangesSpace() {
    openTabs()
    XCTAssertTrue(app.staticTexts["Perso"].exists)
    swipePage(left: true)
    XCTAssertTrue(app.staticTexts["Travail"].waitForExistence(timeout: 3))
    XCTAssertTrue(row("Refonte du cache").isHittable)
    swipePage(left: false)
    XCTAssertTrue(app.staticTexts["Perso"].waitForExistence(timeout: 3))
    XCTAssertTrue(row("Numerama").isHittable)
  }

  /// The Tabs view's search, by its Space, dragged by `dx`, `dy` points.
  private func dragSearch(_ space: String, _ dx: CGFloat, _ dy: CGFloat,
                          hold: TimeInterval = 0.2) {
    let search = app.buttons["Rechercher dans \(space)"]
    XCTAssertTrue(search.waitForExistence(timeout: 5))
    let from = search.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
    from.press(forDuration: 0.05, thenDragTo: from.withOffset(CGVector(dx: dx, dy: dy)),
               withVelocity: 250, thenHoldForDuration: hold)
  }

  /// The search, dragged sideways, changes Space with its pages; too short,
  /// it stays; and it still takes a tap.
  func testSwipeSearchChangesSpace() {
    openTabs()
    dragSearch("Perso", -40, 0)
    XCTAssertTrue(app.buttons["Rechercher dans Perso"].waitForExistence(timeout: 2))
    XCTAssertFalse(app.textFields.firstMatch.waitForExistence(timeout: 1), "Not a tap")
    dragSearch("Perso", -150, 0)
    XCTAssertTrue(app.buttons["Rechercher dans Travail"].waitForExistence(timeout: 3))
    XCTAssertTrue(row("Refonte du cache").isHittable)
    dragSearch("Travail", 150, 0)
    XCTAssertTrue(app.buttons["Rechercher dans Perso"].waitForExistence(timeout: 3))
    XCTAssertTrue(row("Numerama").isHittable)
    app.buttons["Rechercher dans Perso"].tap()
    XCTAssertTrue(app.textFields.firstMatch.waitForExistence(timeout: 5))
  }

  /// Pulled up, the search opens a new tab; let go too soon, nothing.
  func testPullSearchUpOpensANewTab() {
    openTabs()
    dragSearch("Perso", 0, -50)
    XCTAssertFalse(app.textFields.firstMatch.waitForExistence(timeout: 1.5))
    dragSearch("Perso", 0, -150, hold: 1)
    let field = app.textFields.firstMatch
    XCTAssertTrue(field.waitForExistence(timeout: 5))
    field.typeText("bro\n")
    XCTAssertTrue(app.staticTexts["Perso · 8/12"].waitForExistence(timeout: 5))
  }

  /// The eye, left of « … »: the open tabs only, then all again.
  func testEyeShowsOpenTabsOnly() {
    openTabs()
    let eye = app.buttons["Afficher seulement les onglets ouverts"]
    XCTAssertTrue(eye.waitForExistence(timeout: 3))
    let menu = app.buttons.matching(identifier: "Menu").firstMatch
    XCTAssertLessThan(eye.frame.maxX, menu.frame.minX)
    XCTAssertEqual(eye.frame.midY, menu.frame.midY, accuracy: 1)
    XCTAssertTrue(row("Banque").isHittable)
    eye.tap()
    XCTAssertTrue(row("Banque").waitForNonExistence(timeout: 3))
    app.buttons["Afficher tous les onglets"].tap()
    XCTAssertTrue(row("Banque").waitForExistence(timeout: 3))
  }

  func testSwipeRightMakesAFavorite() {
    openTabs()
    let tab = row("Numerama")
    XCTAssertTrue(tab.waitForExistence(timeout: 3))
    tab.swipeRight(velocity: .slow)
    // The message leaves the Space's name alone.
    let message = app.staticTexts["Ajouté aux favoris"]
    XCTAssertTrue(message.waitForExistence(timeout: 2))
    // Read at once: it goes away.
    let shown = message.frame
    let name = onScreen(app.staticTexts.matching(identifier: "Perso"))
    XCTAssertNotNil(name)
    XCTAssertFalse(shown.intersects(name?.frame ?? shown))
    XCTAssertGreaterThan(shown.minY, app.frame.midY)
    // Its tile joins the grid, its row leaves the day's tabs.
    XCTAssertTrue(app.buttons["Numerama"].waitForExistence(timeout: 3))
    XCTAssertTrue(app.staticTexts["Épinglés"].exists, "Still in the Tabs view")
  }

  func testSwipeLeftThenClose() {
    openTabs()
    let tab = row("Numerama")
    XCTAssertTrue(tab.waitForExistence(timeout: 3))
    tab.swipeLeft(velocity: .slow)
    let y = tab.frame.midY
    XCTAssertTrue(app.buttons["Fermer"].firstMatch.waitForExistence(timeout: 3))
    let close = onScreen(app.buttons.matching(identifier: "Fermer"), near: y)
    XCTAssertNotNil(close)
    close?.tap()
    XCTAssertTrue(tab.waitForNonExistence(timeout: 3))
    XCTAssertTrue(app.staticTexts["Épinglés"].exists, "Still in the Tabs view")
  }

  func testLongPressDropsOnPinned() {
    openTabs()
    let tab = row("Numerama")
    let banque = row("Banque")
    XCTAssertTrue(tab.waitForExistence(timeout: 3))
    drag(tab, to: banque)
    // Dropped on Épinglés: the row is now above « Aujourd’hui ».
    XCTAssertTrue(row("Numerama").waitForExistence(timeout: 3))
    let today = onScreen(app.staticTexts.matching(identifier: "Aujourd’hui"))
    XCTAssertNotNil(today)
    XCTAssertLessThan(row("Numerama").frame.minY, today?.frame.minY ?? 0)
  }

  /// A long press on `from` then a drag to `to` (screen points taken
  /// before: rows move while dragging); `top`: to its upper quarter.
  private func drag(_ from: XCUIElement, to: XCUIElement, top: Bool = false) {
    let origin = app.coordinate(withNormalizedOffset: .zero)
    let start = origin.withOffset(CGVector(dx: from.frame.midX, dy: from.frame.midY))
    let y = top ? to.frame.minY + to.frame.height / 4 : to.frame.midY
    let end = origin.withOffset(CGVector(dx: to.frame.midX, dy: y))
    start.press(forDuration: 0.8, thenDragTo: end, withVelocity: 300,
                thenHoldForDuration: 0.3)
  }

  /// Whether the row `above` ends up above `below` (rows slide into place).
  private func waitAbove(_ above: String, _ below: String) -> Bool {
    let deadline = Date().addingTimeInterval(3)
    repeat {
      if row(above).frame.minY < row(below).frame.minY { return true }
      RunLoop.current.run(until: Date().addingTimeInterval(0.1))
    } while Date() < deadline
    return false
  }

  /// A tab of the day dropped on the top of another goes before it; a second
  /// drag right after the drop is not lost (the « Déposer sur » panel, as it
  /// slid away, took it).
  func testReorderToday() {
    openTabs()
    XCTAssertTrue(row("Numerama").waitForExistence(timeout: 3))
    XCTAssertTrue(waitAbove("Apple", "Numerama"))
    drag(row("Numerama"), to: row("Apple"), top: true)
    XCTAssertTrue(waitAbove("Numerama", "Apple"))
    drag(row("Apple"), to: row("Numerama"), top: true)
    XCTAssertTrue(waitAbove("Apple", "Numerama"))
  }

  func testPinnedDropsOnToday() {
    openTabs()
    let banque = row("Banque")
    // The first tab of the day: « Déposer sur », coming up, covers the
    // ones under it.
    let apple = row("Apple")
    XCTAssertTrue(banque.waitForExistence(timeout: 3))
    drag(banque, to: apple, top: true)
    // Now a tab of the day: under « Aujourd’hui ».
    let today = onScreen(app.staticTexts.matching(identifier: "Aujourd’hui"))
    XCTAssertNotNil(today)
    XCTAssertTrue(row("Banque").waitForExistence(timeout: 3))
    XCTAssertGreaterThan(row("Banque").frame.minY, today?.frame.maxY ?? .infinity)
  }

  func testFavoriteDropsOnPinned() {
    openTabs()
    let favorite = app.buttons["WhatsApp"]
    XCTAssertTrue(favorite.waitForExistence(timeout: 3))
    drag(favorite, to: row("Banque"))
    // Out of the grid, into Épinglés (above « Aujourd’hui »).
    XCTAssertTrue(row("WhatsApp").waitForExistence(timeout: 3))
    let today = onScreen(app.staticTexts.matching(identifier: "Aujourd’hui"))
    XCTAssertLessThan(row("WhatsApp").frame.minY, today?.frame.minY ?? 0)
    XCTAssertNotNil(onScreen(app.staticTexts.matching(identifier: "Épinglés")),
                    "Still in the Tabs view, not opened")
  }

  func testFavoriteDropsOnToday() {
    openTabs()
    let favorite = app.buttons["WhatsApp"]
    XCTAssertTrue(favorite.waitForExistence(timeout: 3))
    drag(favorite, to: row("Numerama"))
    let today = onScreen(app.staticTexts.matching(identifier: "Aujourd’hui"))
    XCTAssertTrue(row("WhatsApp").waitForExistence(timeout: 3))
    XCTAssertGreaterThan(row("WhatsApp").frame.minY, today?.frame.maxY ?? .infinity)
  }

  /// Scrolling a long list (100 more tabs in each Space): the time lost to
  /// hitches while it scrolls on its own.
  /// With many tabs, a swipe up scrolls the list (it stalled).
  func testScrollingManyTabs() {
    app.terminate()
    app.launchArguments = ["-bro-demo", "-bro-demo-tabs", "100"] + Self.french
    app.launch()
    openTabs()
    let tab = row("Numerama")
    XCTAssertTrue(tab.waitForExistence(timeout: 3))
    let top = tab.frame.minY
    app.swipeUp(velocity: .slow)
    XCTAssertLessThan(tab.frame.minY, top - 150)
    for _ in 0..<4 { app.swipeUp(velocity: .fast) }
    XCTAssertFalse(tab.exists && tab.frame.maxY > 0)
    for _ in 0..<8 { app.swipeDown(velocity: .fast) }
    XCTAssertEqual(tab.frame.minY, top, accuracy: 2)
  }

  /// ↵ searches what was typed, even when an open tab has that title.
  func testReturnSearches() {
    openTabs()
    app.buttons["Nouvel onglet"].tap()
    let field = app.textFields.firstMatch
    XCTAssertTrue(field.waitForExistence(timeout: 5))
    field.typeText("Numerama")
    // The open tab is found…
    XCTAssertTrue(row("Numerama").waitForExistence(timeout: 3))
    let shot = XCTAttachment(screenshot: app.screenshot())
    shot.name = "search"
    shot.lifetime = .keepAlways
    add(shot)
    field.typeText("\n")
    // …but ↵ goes to the engine's results.
    let address = app.buttons["Adresse"]
    XCTAssertTrue(address.waitForExistence(timeout: 5))
    address.tap()
    XCTAssertTrue(field.waitForExistence(timeout: 5))
    let value = field.value as? String ?? ""
    XCTAssertTrue(value.contains("google."), value)
  }

  /// The bar's site name dragged by `dx`, `dy` points.
  private func dragBar(_ dx: CGFloat, _ dy: CGFloat, hold: TimeInterval = 0.2) {
    let address = app.buttons["Adresse"]
    XCTAssertTrue(address.waitForExistence(timeout: 10))
    let from = address.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
    from.press(forDuration: 0.05, thenDragTo: from.withOffset(CGVector(dx: dx, dy: dy)),
               withVelocity: 250, thenHoldForDuration: hold)
  }

  /// Pulled up far enough, the bar opens a new tab; the page stays open.
  func testPullUpOpensANewTab() {
    dragBar(0, -150, hold: 1)
    let field = app.textFields.firstMatch
    XCTAssertTrue(field.waitForExistence(timeout: 5))
    XCTAssertTrue(app.staticTexts["Onglets · Perso"].waitForExistence(timeout: 3))
    field.typeText("bro\n")
    XCTAssertTrue(app.buttons["Adresse"].waitForExistence(timeout: 5))
    // One page more than the demo's 11.
    XCTAssertTrue(app.staticTexts["Perso · 8/12"].waitForExistence(timeout: 5))
  }

  /// Let go too soon, nothing opens and the bar still works.
  func testShortPullOpensNothing() {
    dragBar(0, -50)
    XCTAssertFalse(app.staticTexts["Onglets · Perso"].waitForExistence(timeout: 1.5))
    XCTAssertTrue(app.staticTexts["Perso · 8/11"].exists)
    // Cancelled after a pull: the next tap edits the shown address.
    app.buttons["Adresse"].tap()
    XCTAssertTrue(app.textFields.firstMatch.waitForExistence(timeout: 5))
  }

  /// A short drag sideways neither changes tab nor taps.
  func testShortSwipeOnBar() {
    dragBar(-40, 0)
    XCTAssertFalse(app.textFields.firstMatch.waitForExistence(timeout: 1.5))
    XCTAssertTrue(app.staticTexts["Perso · 8/11"].exists)
  }

  /// Sideways, even a little upward, the bar still changes tab.
  func testSwipeBarChangesTab() {
    dragBar(-160, -60)
    XCTAssertTrue(app.staticTexts["Perso · 9/11"].waitForExistence(timeout: 5))
    // Not any text field: the page may have its own.
    XCTAssertFalse(app.staticTexts["Onglets · Perso"].exists)
  }

  // MARK: - Mini tutorials

  /// From the settings, each plays; the last one's "Essayer" goes to the
  /// Tabs view, where its gesture is made.
  func testTutorials() {
    app.terminate()
    app.launchArguments = ["-bro-demo", "-bro-open", "settings:tutorials"] + Self.french
    app.launch()
    let titles = ["Changer d’onglet", "Ouvrir un nouvel onglet", "Ajouter un bouton",
                  "Changer la taille d’un bouton", "Changer de Space",
                  "Mettre un onglet en favori"]
    let first = app.buttons[titles[0]]
    XCTAssertTrue(first.waitForExistence(timeout: 10))
    first.tap()
    for title in titles {
      // The sheet's title; the list's rows are buttons.
      XCTAssertTrue(app.staticTexts[title].firstMatch.waitForExistence(timeout: 3), title)
      if title != titles.last { app.buttons["Suivant"].tap() }
    }
    app.buttons["Essayer"].tap()
    XCTAssertTrue(app.staticTexts["Épinglés"].waitForExistence(timeout: 5))
  }

  // MARK: - Languages

  /// Neither French nor English: English. Counts agree with their words.
  func testEnglish() {
    app.terminate()
    app.launchArguments = ["-bro-demo", "-bro-open", "tabs",
                           "-AppleLanguages", "(de)", "-AppleLocale", "de_DE"]
    app.launch()
    XCTAssertTrue(app.staticTexts["Pinned"].waitForExistence(timeout: 10))
    app.buttons["Clear"].firstMatch.tap()
    XCTAssertTrue(closed("^[0-9]+ tabs closed in Perso$").waitForExistence(timeout: 3))
  }

  func testFrenchCounts() {
    openTabs()
    app.buttons["Nettoyer"].firstMatch.tap()
    XCTAssertTrue(closed("^[0-9]+ onglets fermés dans Perso$").waitForExistence(timeout: 3))
  }

  private func closed(_ pattern: String) -> XCUIElement {
    app.staticTexts.matching(NSPredicate(format: "label MATCHES %@", pattern)).firstMatch
  }

  // MARK: - An update's news

  private static let news = "Quoi de neuf dans Bro"

  /// Another start: the saved state, not the demo's, without iCloud.
  private func relaunch(_ arguments: [String]) {
    app.terminate()
    app.launchArguments = ["-bro.sync.enabled", "NO", "-bro-open", "https://example.com"]
      + Self.french + arguments
    app.launch()
  }

  /// After an update, the news comes over the page, every missed version's;
  /// closed, the page is there at once.
  func testNewsAfterAnUpdate() {
    relaunch(["-bro.onboarding.seen", "YES", "-bro.news.seen", "0"])
    XCTAssertTrue(app.staticTexts[Self.news].waitForExistence(timeout: 10))
    XCTAssertTrue(newsItem("Mini tutos animés").exists)
    XCTAssertTrue(newsItem("Un nouvel onglet en un geste").exists)
    app.buttons["Continuer"].tap()
    XCTAssertTrue(app.staticTexts[Self.news].waitForNonExistence(timeout: 3))
    dragBar(0, -150)
    XCTAssertTrue(app.textFields.firstMatch.waitForExistence(timeout: 5))
  }

  private func newsItem(_ title: String) -> XCUIElement { row(title) }

  /// The version before was seen: only the new one's; the tutorials play
  /// from there.
  func testNewsSinceTheLastVersion() {
    relaunch(["-bro.onboarding.seen", "YES", "-bro.news.seen", "1"])
    XCTAssertTrue(app.staticTexts[Self.news].waitForExistence(timeout: 10))
    XCTAssertTrue(newsItem("Mini tutos animés").exists)
    XCTAssertFalse(newsItem("Un nouvel onglet en un geste").exists)
    app.buttons["Voir les mini tutos"].tap()
    XCTAssertTrue(app.staticTexts["Changer d’onglet"].waitForExistence(timeout: 3))
  }

  /// The tour's end offers the tutorials; nothing covers them.
  func testTourThenTutorials() {
    relaunch(["-bro-onboarding", "-bro-onboarding-step", "5"])
    let offer = app.buttons["Voir les mini tutos"]
    XCTAssertTrue(offer.waitForExistence(timeout: 10))
    sleep(1)
    offer.tap()
    XCTAssertTrue(app.staticTexts["Changer d’onglet"].waitForExistence(timeout: 5))
    XCTAssertTrue(app.staticTexts["1 sur 6"].exists)
    app.buttons["Suivant"].tap()
    XCTAssertTrue(app.staticTexts["Ouvrir un nouvel onglet"].waitForExistence(timeout: 3))
  }

  /// Seen already: nothing more.
  func testNewsOnlyOnce() {
    relaunch(["-bro.onboarding.seen", "YES", "-bro.news.seen", "999"])
    XCTAssertTrue(app.buttons["Adresse"].waitForExistence(timeout: 10))
    XCTAssertFalse(app.staticTexts[Self.news].waitForExistence(timeout: 4))
  }

  /// A new install has its tour, not the news.
  func testNoNewsOnANewInstall() {
    relaunch(["-bro.onboarding.seen", "NO", "-bro.news.seen", "0"])
    XCTAssertTrue(app.staticTexts["Bienvenue dans Bro"].waitForExistence(timeout: 10))
    XCTAssertFalse(app.staticTexts[Self.news].waitForExistence(timeout: 4))
  }

  /// Before the first page, the search field offers nothing to freeze or
  /// clear, and leaving it shows the Tabs view, never an empty screen.
  func testNoEmptyScreenBeforeTheFirstPage() {
    app.terminate()
    app.launchArguments = ["-bro-demo", "-bro-demo-empty"] + Self.french
    app.launch()
    let show = app.buttons["Afficher les onglets"]
    XCTAssertTrue(show.waitForExistence(timeout: 10))
    XCTAssertFalse(app.buttons["Geler les onglets inactifs"].exists)
    XCTAssertFalse(app.buttons["Nettoyer les onglets du jour"].exists)
    show.tap()
    XCTAssertTrue(app.staticTexts["Épinglés"].waitForExistence(timeout: 5))
  }

  func testTapOpensATab() {
    openTabs()
    let tab = row("Numerama")
    XCTAssertTrue(tab.waitForExistence(timeout: 3))
    tab.tap()
    XCTAssertTrue(app.buttons["Adresse"].waitForExistence(timeout: 5))
    XCTAssertTrue(app.staticTexts["Perso · 9/11"].waitForExistence(timeout: 5))
  }
}
