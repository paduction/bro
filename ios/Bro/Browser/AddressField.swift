import SwiftUI
import UIKit

/// The search field's text field. UIKit's: it selects the address without
/// the Cut/Copy/Paste menu that SwiftUI's shows (and that would take the next
/// tap to close), as Safari does.
struct AddressField: UIViewRepresentable {
  @Binding var text: String
  let placeholder: String
  var tint: UIColor? = nil
  /// The keyboard waits that long: loading (a third of a second the first
  /// time), it would freeze the screen's opening.
  var focusDelay: Double = 0
  let onSubmit: () -> Void

  func makeUIView(context: Context) -> UITextField {
    let field = UITextField()
    field.placeholder = placeholder
    field.font = .systemFont(ofSize: 17)
    field.keyboardType = .webSearch
    field.returnKeyType = .go
    field.autocapitalizationType = .none
    field.autocorrectionType = .no
    field.spellCheckingType = .no
    field.clearButtonMode = .whileEditing
    field.textContentType = .URL
    field.delegate = context.coordinator
    field.addTarget(
      context.coordinator, action: #selector(Coordinator.changed(_:)),
      for: .editingChanged)
    field.setContentHuggingPriority(.defaultLow, for: .horizontal)
    field.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    field.text = text
    field.tintColor = tint
    // Once in the window: the focus, then everything selected.
    DispatchQueue.main.asyncAfter(deadline: .now() + focusDelay) {
      // Cancelled meanwhile.
      guard field.window != nil else { return }
      field.becomeFirstResponder()
      field.selectedTextRange = field.textRange(
        from: field.beginningOfDocument, to: field.endOfDocument)
    }
    return field
  }

  func updateUIView(_ field: UITextField, context: Context) {
    context.coordinator.parent = self
    if field.text != text {
      field.text = text
    }
  }

  /// Gone with the focus: its selection handles and menu would stay on the
  /// page, and the next tap would only close them.
  static func dismantleUIView(_ field: UITextField, coordinator: Coordinator) {
    field.resignFirstResponder()
  }

  func makeCoordinator() -> Coordinator { Coordinator(parent: self) }

  final class Coordinator: NSObject, UITextFieldDelegate {
    var parent: AddressField

    init(parent: AddressField) { self.parent = parent }

    @objc func changed(_ field: UITextField) {
      parent.text = field.text ?? ""
    }

    func textFieldShouldReturn(_ field: UITextField) -> Bool {
      field.resignFirstResponder()
      parent.onSubmit()
      return false
    }
  }
}
