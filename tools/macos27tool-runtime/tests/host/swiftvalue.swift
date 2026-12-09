import Foundation
// m27's Swift value walk (src/swiftvalue/Recipe.c collect_empty_patches_detail, Common.c leaves) over
// native x86_64 values of the shape a published SwiftUI view value has: an enum whose empty cases
// live in a pointer's extra inhabitants (NSObject??, so m27 walks the value) beside other Optionals.
// Prints one line per case: "walk", the patch count, or "refused" with the unresolved type.
final class Box { let n: Int; init(_ n: Int) { self.n = n } }
typealias Affected = NSObject??                         // two empty cases in an ObjC reference's extra inhabitants
struct WithAnyObject { var e: Affected; var object: AnyObject? }
struct WithNSObject { var e: Affected; var object: NSObject? }
struct WithNested { var e: Affected; var object: AnyObject?? }
enum Trend { case up, down }                            // no payload: Optional's nil is the byte 2
struct WithTrend { var e: Affected; var trend: Trend? }
struct WithURL { var e: Affected; var url: URL? }        // URL: one field, any _URLProtocol (class-bound, one witness table)
struct Err: Error {}
struct WithError { var e: Affected; var err: Error? }
struct WithNestedError { var e: Affected; var err: Error?? }
let sampleErr: Error = Err()
// (String?, String?)? is AppStoreKit.ProductTopLockup.expandedOfferTitles' result: its nil is String's second
// extra inhabitant (word 1 = 2 on x86_64, 1 on arm64), so a value holding one needs a patch for the guest.
typealias Titles = (title: String?, subtitle: String?)
struct WithTitles { var e: Affected; var titles: Titles? }
struct WithStringOpt { var e: Affected; var s: String?? }

typealias Walk = @convention(c) (UnsafeRawPointer, UnsafeRawPointer, UnsafeMutableRawPointer, UInt32,
                                 UnsafeMutablePointer<UnsafeRawPointer?>) -> Int32
guard let lib = dlopen(CommandLine.arguments[1], RTLD_NOW), let sym = dlsym(lib, "m27_sv_collect_empty_patches_detail") else {
    print("no libm27 walker"); exit(2)
}
let walk = unsafeBitCast(sym, to: Walk.self)
let patches = UnsafeMutableRawPointer.allocate(byteCount: 64 * 40, alignment: 8)   // empty_patch: 40 bytes

func run<T>(_ name: String, _ value: T) {
    var v = value
    var unresolved: UnsafeRawPointer? = nil
    let type = unsafeBitCast(T.self as Any.Type, to: UnsafeRawPointer.self)
    let n = withUnsafePointer(to: &v) { walk(type, UnsafeRawPointer($0), patches, 64, &unresolved) }
    if n >= 0 { print(name, "walk", n) }
    else { print(name, "refused", unresolved.map { String(describing: unsafeBitCast($0, to: Any.Type.self)) } ?? "?") }
}
for (label, e) in [("payload", Affected.some(.some(NSObject()))), ("inner nil", .some(nil)), ("outer nil", nil)] {
    run("AnyObject? nil, \(label)", WithAnyObject(e: e, object: nil))
    run("AnyObject? NSObject, \(label)", WithAnyObject(e: e, object: NSObject()))
    run("AnyObject? Swift object, \(label)", WithAnyObject(e: e, object: Box(2)))
    run("AnyObject? tagged NSNumber, \(label)", WithAnyObject(e: e, object: NSNumber(value: 5)))
    run("NSObject? (control), \(label)", WithNSObject(e: e, object: NSObject()))
    run("AnyObject??, \(label)", WithNested(e: e, object: .some(nil)))
    for (t, v) in [("nil", Trend?.none), ("up", .up), ("down", .down)] { run("Trend? \(t), \(label)", WithTrend(e: e, trend: v)) }
    run("URL? nil, \(label)", WithURL(e: e, url: nil))
    run("URL? live, \(label)", WithURL(e: e, url: URL(string: "https://www.apple.com/news")))
    run("Error? nil, \(label)", WithError(e: e, err: nil))
    run("Error? err, \(label)", WithError(e: e, err: sampleErr))
    run("Error?? outer nil, \(label)", WithNestedError(e: e, err: nil))
    run("Error?? inner nil, \(label)", WithNestedError(e: e, err: .some(nil)))
    run("Error?? err, \(label)", WithNestedError(e: e, err: .some(sampleErr)))
    run("Titles? nil, \(label)", WithTitles(e: e, titles: nil))
    run("Titles? nils, \(label)", WithTitles(e: e, titles: (nil, nil)))
    run("Titles? live, \(label)", WithTitles(e: e, titles: ("Get", "In-App Purchases")))
    run("String?? outer nil, \(label)", WithStringOpt(e: e, s: nil))
    run("String?? inner nil, \(label)", WithStringOpt(e: e, s: .some(nil)))
}

// A native-made Any whose value is out of line (a box) and holds a native nil, as native code makes it in
// storage m27 destroys (swiftvalue.c storage_value): the walk of a value for native code certifies it, a
// box it may not rewrite holding the encoding native code reads. Before, any nil whose arm64 encoding
// differs refused the box, so such storage aborted at its destruction.
typealias Values = @convention(c) (UnsafeRawPointer, UnsafeRawPointer, UnsafeMutableRawPointer, UInt32,
                                   UnsafeMutablePointer<UnsafeRawPointer?>, Int32, UnsafeRawPointer?,
                                   UnsafeMutablePointer<UInt32>) -> Int32
if let vs = dlsym(lib, "m27_sv_collect_value_patches") {
    let values = unsafeBitCast(vs, to: Values.self)
    for (label, inner) in [("outer nil", Optional<Optional<Box>>.none), ("inner nil", .some(nil))] {
        var any: Any = (inner, 1, 2, 3)
        var unresolved: UnsafeRawPointer? = nil
        var passes: UInt32 = 0
        let n = withUnsafePointer(to: &any) {
            values(unsafeBitCast(Any.self, to: UnsafeRawPointer.self), UnsafeRawPointer($0), patches, 64, &unresolved, 1, nil, &passes)
        }
        print("boxed Any native \(label)", n >= 0 ? "walk \(n)" : "refused flags \(passes)")
    }
    var errOptNil: Error?? = nil
    var errUnresolved: UnsafeRawPointer? = nil
    var errPasses: UInt32 = 0
    let errN = withUnsafePointer(to: &errOptNil) {
        values(unsafeBitCast(Error??.self, to: UnsafeRawPointer.self), UnsafeRawPointer($0), patches, 64, &errUnresolved, 0, nil, &errPasses)
    }
    print("Error?? native outer nil walk \(errN)")
    // a native function's result as the getter returns it, walked for the guest: its nil needs one patch
    for (label, t) in [("nil", Titles?.none), ("nils", .some((nil, nil))), ("live", .some(("Get", nil)))] {
        var v = t
        var u: UnsafeRawPointer? = nil
        var ps: UInt32 = 0
        let n = withUnsafePointer(to: &v) {
            values(unsafeBitCast(Titles?.self, to: UnsafeRawPointer.self), UnsafeRawPointer($0), patches, 64, &u, 0, nil, &ps)
        }
        print("Titles? native \(label)", n >= 0 ? "walk \(n)" : "refused flags \(ps)")
    }
} else { print("boxed Any: no libm27 value walk") }
