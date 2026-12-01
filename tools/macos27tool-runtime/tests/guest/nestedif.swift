import AppKit
import SwiftUI

// A ViewBuilder `if` around two `if`s whose second is a Text with a Bool environment (ControlCenter's
// shape): the body is Optional<TupleContent<Pack{Optional<MC<_TextBaselineRelativeSpacer, _FrameLayout>>,
// Optional<MC<Text, EKWM<Bool>>>}>>. Both nils are the extra inhabitants of a pointer word in Text: the
// inner one 0 on either side, the outer one 1 on arm64 against 2 on x86_64. Native SwiftUI reading the
// guest's outer nil as present unwraps the inner Optional's zeros to a NULL key path
// (swift_setAtWritableKeyPath). Each step prints what SwiftUI laid out, so every line must equal native.
struct Row: View {
    let outer: Bool, inner: Bool
    var body: some View {
        VStack(spacing: 0) {
            Text("label")
            if outer {
                if inner { _TextBaselineRelativeSpacer(minLength: 2).frame(height: 3) }
                if inner { Text("detail").environment(\.isEnabled, true) }
            }
        }
    }
}

@main struct NestedIf {
    @MainActor static func main() {
        let host = NSHostingView(rootView: Row(outer: false, inner: false))
        host.frame = NSRect(x: 0, y: 0, width: 240, height: 120)
        for (o, i) in [(false, false), (true, false), (true, true), (false, true), (false, false), (true, true)] {
            host.rootView = Row(outer: o, inner: i)
            host.layoutSubtreeIfNeeded()
            let s = host.fittingSize
            print("outer \(o) inner \(i): fitting \(Int(s.width.rounded()))x\(Int(s.height.rounded()))")
        }
        print("nestedif done")
    }
}
